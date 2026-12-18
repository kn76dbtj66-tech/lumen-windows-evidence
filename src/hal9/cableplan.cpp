// LUMEN hal9 cable implementation. Inventory arithmetic only: no device
// opened, no cable tested, nothing transmitted (AGENTS.md S39).
#include "lumen/hal9/cableplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

namespace lumen::hal9 {
namespace {

hal2::Issue issue(hal2::Severity sev, const char* code, std::string msg, std::string ctx) {
    return {sev, code, std::move(msg), std::move(ctx)};
}
std::string fmt2(const char* pattern, double a, double b) {
    char buf[192];
    std::snprintf(buf, sizeof buf, pattern, a, b);
    return buf;
}
constexpr double kEps = 1e-9;

}  // namespace

const char* cableKindName(CableKind k) {
    switch (k) {
        case CableKind::Dmx: return "dmx";
        case CableKind::Ethernet: return "ethernet";
        case CableKind::Power: return "power";
        case CableKind::Fibre: return "fibre";
        case CableKind::Usb: return "usb";
    }
    return "?";
}
double runLimitM(CableKind k) {
    switch (k) {
        case CableKind::Dmx: return 300.0;      // segment heuristic
        case CableKind::Ethernet: return 100.0; // copper channel heuristic
        case CableKind::Usb: return 5.0;
        case CableKind::Power: return 0.0;      // voltage-drop modelled in powerplan
        case CableKind::Fibre: return 0.0;      // optic-dependent, not modelled
    }
    return 0.0;
}
const char* connectorName(Connector c) {
    switch (c) {
        case Connector::Xlr5: return "xlr5";
        case Connector::Xlr3: return "xlr3";
        case Connector::Rj45: return "rj45";
        case Connector::Ethercon: return "ethercon";
        case Connector::True1: return "true1";
        case Connector::Powercon: return "powercon";
        case Connector::UsbC: return "usb-c";
        case Connector::FibreLc: return "fibre-lc";
        case Connector::FibreSc: return "fibre-sc";
    }
    return "?";
}
bool adapterExists(Connector a, Connector b) {
    if (a == b) return true;
    auto pair = [](Connector x, Connector y, Connector p, Connector q) {
        return (x == p && y == q) || (x == q && y == p);
    };
    return pair(a, b, Connector::Xlr5, Connector::Xlr3) ||
           pair(a, b, Connector::Rj45, Connector::Ethercon) ||
           pair(a, b, Connector::FibreLc, Connector::FibreSc) ||
           pair(a, b, Connector::True1, Connector::Powercon);
}
const char* cableConditionName(CableCondition c) {
    switch (c) {
        case CableCondition::Good: return "good";
        case CableCondition::Worn: return "worn";
        case CableCondition::Damaged: return "damaged";
    }
    return "?";
}

bool connectorsMatch(const CableStock& stock, const CableDemand& demand,
                     bool allowAdapters, int* adaptersNeeded) {
    // Try both end orientations; count ends that differ but are adaptable.
    auto orientation = [&](Connector s1, Connector s2, int& adapters) {
        adapters = 0;
        for (auto [s, d] : {std::pair{s1, demand.endA}, std::pair{s2, demand.endB}}) {
            if (s == d) continue;
            if (allowAdapters && adapterExists(s, d)) { ++adapters; continue; }
            return false;
        }
        return true;
    };
    int a1 = 0, a2 = 0;
    const bool ok1 = orientation(stock.endA, stock.endB, a1);
    const bool ok2 = orientation(stock.endB, stock.endA, a2);
    if (!ok1 && !ok2) return false;
    if (adaptersNeeded) *adaptersNeeded = ok1 && ok2 ? std::min(a1, a2) : (ok1 ? a1 : a2);
    return true;
}

CutPlan planCuts(const std::vector<double>& cutsM, double reelLengthM, double kerfM) {
    CutPlan plan;
    if (!(reelLengthM > 0.0) || !std::isfinite(reelLengthM)) {
        plan.unplaced = cutsM;
        return plan;
    }
    const double kerf = std::max(0.0, std::isfinite(kerfM) ? kerfM : 0.0);
    std::vector<double> cuts;
    for (double c : cutsM) {
        if (!std::isfinite(c) || c <= 0.0 || c + kerf > reelLengthM + kEps)
            plan.unplaced.push_back(c);
        else
            cuts.push_back(c);
    }
    std::sort(cuts.begin(), cuts.end(), [](double a, double b) { return a > b; });
    std::vector<double> remaining;  // per reel
    double placedLength = 0.0;
    for (double c : cuts) {
        bool placed = false;
        for (std::size_t i = 0; i < remaining.size(); ++i) {
            if (c + kerf <= remaining[i] + kEps) {
                remaining[i] -= c + kerf;
                plan.reels[i].push_back(c);
                placed = true;
                break;
            }
        }
        if (!placed) {
            plan.reels.push_back({c});
            remaining.push_back(reelLengthM - c - kerf);
        }
        placedLength += c;
    }
    for (double r : remaining) plan.wasteM += r;
    const double used = static_cast<double>(plan.reels.size()) * reelLengthM;
    plan.utilisation = used > 0.0 ? placedLength / used : 0.0;
    return plan;
}

RunEvaluation evaluateRun(CableKind kind, double lengthM) {
    RunEvaluation e;
    e.limitM = runLimitM(kind);
    const double len = std::isfinite(lengthM) ? lengthM : 0.0;
    if (len < 0.0)
        e.issues.push_back(issue(hal2::Severity::Error, "cable.bad-length",
                                 "run length must be >= 0", cableKindName(kind)));
    if (e.limitM > 0.0 && len > e.limitM) {
        e.withinLimit = false;
        e.repeatersNeeded = static_cast<int>(std::ceil(len / e.limitM)) - 1;
        e.issues.push_back(issue(hal2::Severity::Error, "cable.run-too-long",
            fmt2("run %.0f m exceeds %.0f m planning limit; add repeater/splitter or fibre",
                 len, e.limitM), cableKindName(kind)));
    } else if (e.limitM > 0.0 && len > 0.9 * e.limitM) {
        e.issues.push_back(issue(hal2::Severity::Warning, "cable.run-near-limit",
            fmt2("run %.0f m is near the %.0f m planning limit", len, e.limitM),
            cableKindName(kind)));
    }
    return e;
}

bool CablePlan::addStock(const CableStock& s, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (!hal2::isValidId(s.id)) return fail("invalid stock id");
    for (const auto& x : stock_) if (x.id == s.id) return fail("duplicate stock id");
    stock_.push_back(s);
    return true;
}
bool CablePlan::addDemand(const CableDemand& d, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (!hal2::isValidId(d.id)) return fail("invalid demand id");
    for (const auto& x : demands_) if (x.id == d.id) return fail("duplicate demand id");
    demands_.push_back(d);
    return true;
}
bool CablePlan::removeStock(const std::string& id) {
    const auto before = stock_.size();
    std::erase_if(stock_, [&](const CableStock& s) { return s.id == id; });
    return stock_.size() != before;
}
bool CablePlan::removeDemand(const std::string& id) {
    const auto before = demands_.size();
    std::erase_if(demands_, [&](const CableDemand& d) { return d.id == id; });
    return demands_.size() != before;
}

AllocationResult CablePlan::allocate(bool allowAdapters) const {
    AllocationResult result;
    std::map<std::string, int> remaining;
    for (const auto& s : stock_) remaining[s.id] = std::max(0, s.quantity);

    std::vector<const CableDemand*> order;
    for (const auto& d : demands_) order.push_back(&d);
    std::sort(order.begin(), order.end(), [](const CableDemand* a, const CableDemand* b) {
        if (a->critical != b->critical) return a->critical > b->critical;
        return a->id < b->id;
    });

    for (const CableDemand* d : order) {
        int need = std::max(0, d->quantity);
        result.demandedCables += need;
        // Candidate stock, best fit: shortest sufficient, fewest adapters,
        // good before worn, then id. Deterministic.
        struct Cand { const CableStock* s; int adapters; };
        std::vector<Cand> cands;
        for (const auto& s : stock_) {
            if (s.kind != d->kind) continue;
            if (s.condition == CableCondition::Damaged) continue;
            if (d->critical && s.condition == CableCondition::Worn) continue;
            if (s.lengthM + kEps < d->minLengthM) continue;
            int adapters = 0;
            if (!connectorsMatch(s, *d, allowAdapters, &adapters)) continue;
            cands.push_back({&s, adapters});
        }
        std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
            if (a.s->lengthM != b.s->lengthM) return a.s->lengthM < b.s->lengthM;
            if (a.adapters != b.adapters) return a.adapters < b.adapters;
            if (a.s->condition != b.s->condition) return a.s->condition < b.s->condition;
            return a.s->id < b.s->id;
        });
        for (const auto& cand : cands) {
            if (need == 0) break;
            const int take = std::min(need, remaining[cand.s->id]);
            if (take <= 0) continue;
            remaining[cand.s->id] -= take;
            need -= take;
            result.allocatedCables += take;
            result.adaptersTotal += take * cand.adapters;
            result.totalSlackM += take * (cand.s->lengthM - d->minLengthM);
            result.lines.push_back({d->id, cand.s->id, take, cand.s->lengthM,
                                    cand.s->lengthM - d->minLengthM, cand.adapters,
                                    cand.s->condition == CableCondition::Worn});
        }
        if (need > 0) result.unmetDemandIds.push_back(d->id);
    }
    std::sort(result.unmetDemandIds.begin(), result.unmetDemandIds.end());
    return result;
}

int CablePlan::applyAllocation(const AllocationResult& result) {
    int removed = 0;
    for (const auto& line : result.lines) {
        for (auto& s : stock_) {
            if (s.id != line.stockId) continue;
            const int take = std::min(std::max(0, s.quantity), std::max(0, line.quantity));
            s.quantity -= take;
            removed += take;
        }
    }
    return removed;
}

int CablePlan::usableCables(CableKind kind) const {
    int total = 0;
    for (const auto& s : stock_)
        if (s.kind == kind && s.condition != CableCondition::Damaged)
            total += std::max(0, s.quantity);
    return total;
}

std::optional<double> CablePlan::spareRatio(CableKind kind, bool allowAdapters) const {
    const AllocationResult alloc = allocate(allowAdapters);
    std::map<std::string, CableKind> kindOf;
    for (const auto& s : stock_) kindOf[s.id] = s.kind;
    int allocated = 0;
    for (const auto& line : alloc.lines)
        if (kindOf[line.stockId] == kind) allocated += line.quantity;
    if (allocated == 0) return std::nullopt;
    const int spare = usableCables(kind) - allocated;
    return static_cast<double>(spare) / static_cast<double>(allocated);
}

std::vector<hal2::Issue> CablePlan::validate(bool allowAdapters) const {
    std::vector<hal2::Issue> out;
    for (const auto& s : stock_) {
        if (s.quantity < 0)
            out.push_back(issue(hal2::Severity::Error, "cable.bad-quantity",
                                "stock quantity must be >= 0", s.id));
        if (!std::isfinite(s.lengthM) || s.lengthM <= 0.0)
            out.push_back(issue(hal2::Severity::Error, "cable.bad-length",
                                "stock length must be positive", s.id));
        if (s.condition == CableCondition::Damaged && s.quantity > 0)
            out.push_back(issue(hal2::Severity::Warning, "cable.damaged-in-stock",
                                "damaged cables counted in stock; repair or retire", s.id));
        if (!s.tested && s.quantity > 0)
            out.push_back(issue(hal2::Severity::Warning, "cable.untested-stock",
                                "stock not marked tested", s.id));
        auto run = evaluateRun(s.kind, s.lengthM);
        for (auto& i : run.issues) { i.context = s.id; out.push_back(i); }
    }
    for (const auto& d : demands_) {
        if (d.quantity < 1)
            out.push_back(issue(hal2::Severity::Error, "cable.bad-demand-quantity",
                                "demand quantity must be >= 1", d.id));
        if (!std::isfinite(d.minLengthM) || d.minLengthM <= 0.0)
            out.push_back(issue(hal2::Severity::Error, "cable.bad-demand-length",
                                "demand length must be positive", d.id));
        auto run = evaluateRun(d.kind, d.minLengthM);
        for (auto& i : run.issues) { i.context = d.id; out.push_back(i); }
    }
    const AllocationResult alloc = allocate(allowAdapters);
    for (const auto& id : alloc.unmetDemandIds)
        out.push_back(issue(hal2::Severity::Error, "cable.demand-unmet",
                            "not enough usable stock to meet demand '" + id + "'", id));
    for (const auto& line : alloc.lines) {
        if (line.wornStock)
            out.push_back(issue(hal2::Severity::Info, "cable.worn-allocated",
                                "worn stock allocated to non-critical demand '" +
                                    line.demandId + "'", line.stockId));
        if (line.adaptersNeeded > 0)
            out.push_back(issue(hal2::Severity::Info, "cable.adapter-needed",
                "demand '" + line.demandId + "' needs " +
                    std::to_string(line.adaptersNeeded) +
                    " adapter(s) per cable from '" + line.stockId + "'",
                line.demandId));
    }
    for (CableKind kind : {CableKind::Dmx, CableKind::Ethernet, CableKind::Power,
                           CableKind::Fibre, CableKind::Usb}) {
        if (auto ratio = spareRatio(kind, allowAdapters); ratio && *ratio < 0.2)
            out.push_back(issue(hal2::Severity::Warning, "cable.low-spares",
                fmt2("spare ratio %.0f%% for this kind is below the 20%% planning floor (%.2f)",
                     100.0 * *ratio, *ratio), cableKindName(kind)));
    }
    return out;
}

std::string CablePlan::summary(bool allowAdapters) const {
    const AllocationResult alloc = allocate(allowAdapters);
    std::string s = "Cable plan: " + std::to_string(stock_.size()) + " stock lines, " +
                    std::to_string(demands_.size()) + " demands\n";
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "  allocated %d/%d cables, %d adapters, %.1f m total slack, %s\n",
                  alloc.allocatedCables, alloc.demandedCables, alloc.adaptersTotal,
                  alloc.totalSlackM, alloc.fullyMet() ? "all demands met" : "SHORTFALL");
    s += buf;
    for (const auto& line : alloc.lines) {
        std::snprintf(buf, sizeof buf, "  %s <- %s x%d (%.0f m, slack %.1f m%s)\n",
                      line.demandId.c_str(), line.stockId.c_str(), line.quantity,
                      line.stockLengthM, line.slackM, line.wornStock ? ", worn" : "");
        s += buf;
    }
    for (const auto& id : alloc.unmetDemandIds) s += "  UNMET: " + id + "\n";
    return s;
}

std::string CablePlan::toCsv() const {
    std::string s = "stock,kind,end_a,end_b,length_m,quantity,condition,tested\n";
    char buf[256];
    for (const auto& x : stock_) {
        std::snprintf(buf, sizeof buf, "%s,%s,%s,%s,%.1f,%d,%s,%s\n", x.id.c_str(),
                      cableKindName(x.kind), connectorName(x.endA), connectorName(x.endB),
                      x.lengthM, x.quantity, cableConditionName(x.condition),
                      x.tested ? "yes" : "no");
        s += buf;
    }
    return s;
}

}  // namespace lumen::hal9

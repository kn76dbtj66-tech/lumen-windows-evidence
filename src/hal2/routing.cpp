// LUMEN hal2 universe routing matrix. Advisory planning only: no frame is
// sent and no output is enabled from here (see routing.hpp).
#include "lumen/hal2/routing.hpp"

#include <algorithm>
#include <map>
#include <set>

namespace lumen::hal2 {
namespace {

bool fail(std::string* e, const std::string& msg) {
    if (e) *e = msg;
    return false;
}
Issue err(const char* code, std::string msg, std::string ctx = {}) {
    return {Severity::Error, code, std::move(msg), std::move(ctx)};
}
Issue warn(const char* code, std::string msg, std::string ctx = {}) {
    return {Severity::Warning, code, std::move(msg), std::move(ctx)};
}
Issue info(const char* code, std::string msg, std::string ctx = {}) {
    return {Severity::Info, code, std::move(msg), std::move(ctx)};
}
std::string uctx(int universe) { return "U" + std::to_string(universe); }

const AdapterEndpoint* findEndpoint(const std::vector<AdapterEndpoint>& endpoints,
                                    const std::string& id) {
    for (const AdapterEndpoint& e : endpoints)
        if (e.adapterId == id) return &e;
    return nullptr;
}

// Role rank for plan ordering: primaries first, then backups, then mirrors.
int roleRank(RouteRole r) {
    switch (r) {
        case RouteRole::Primary: return 0;
        case RouteRole::Backup: return 1;
        case RouteRole::Mirror: return 2;
    }
    return 3;
}

bool routeBetter(const Route& a, const Route& b) {
    if (roleRank(a.role) != roleRank(b.role)) return roleRank(a.role) < roleRank(b.role);
    if (a.priority != b.priority) return a.priority > b.priority;
    if (a.adapterId != b.adapterId) return a.adapterId < b.adapterId;
    return a.address < b.address;
}

}  // namespace

const char* routeRoleName(RouteRole r) {
    switch (r) {
        case RouteRole::Primary: return "primary";
        case RouteRole::Backup: return "backup";
        case RouteRole::Mirror: return "mirror";
    }
    return "unknown";
}

std::pair<int, int> addressRangeFor(hal::AdapterKind k, int universeCount) {
    using K = hal::AdapterKind;
    switch (k) {
        case K::ArtNet: return {0, 32767};       // 15-bit Port-Address
        case K::Sacn: return {1, 63999};         // E1.31 universe
        case K::VirtualDemo: return {0, 255};    // demo slots
        default: return {0, std::max(0, universeCount - 1)};  // physical ports
    }
}

bool addressInRange(hal::AdapterKind k, int universeCount, int address) {
    const auto [lo, hi] = addressRangeFor(k, universeCount);
    return address >= lo && address <= hi;
}

std::string describeAddress(hal::AdapterKind k, int address) {
    using K = hal::AdapterKind;
    switch (k) {
        case K::ArtNet: {
            const int net = (address >> 8) & 0x7F;
            const int sub = (address >> 4) & 0x0F;
            const int uni = address & 0x0F;
            return "Net " + std::to_string(net) + " / Sub " + std::to_string(sub) +
                   " / Uni " + std::to_string(uni) + " (" + std::to_string(address) + ")";
        }
        case K::Sacn: return "sACN U" + std::to_string(address);
        case K::VirtualDemo: return "Slot " + std::to_string(address);
        default: return "Port " + std::to_string(address + 1);  // 1-based for humans
    }
}

std::vector<RouteDecision> FailoverPlan::activeFor(int logicalUniverse) const {
    std::vector<RouteDecision> out;
    for (const RouteDecision& d : decisions)
        if (d.active && d.route.logicalUniverse == logicalUniverse) out.push_back(d);
    return out;
}

bool RoutingMatrix::addRoute(Route route, std::string* error) {
    if (route.logicalUniverse < 1)
        return fail(error, "logicalUniverse must be >= 1");
    if (trim(route.adapterId).empty())
        return fail(error, "route adapterId must not be empty");
    for (const Route& existing : routes_) {
        if (existing.logicalUniverse == route.logicalUniverse &&
            existing.adapterId == route.adapterId &&
            existing.address == route.address && existing.role == route.role)
            return fail(error, "duplicate route for " + uctx(route.logicalUniverse) +
                                   " on " + route.adapterId);
    }
    routes_.push_back(std::move(route));
    return true;
}

bool RoutingMatrix::removeRoute(const Route& route) {
    const auto it = std::find(routes_.begin(), routes_.end(), route);
    if (it == routes_.end()) return false;
    routes_.erase(it);
    return true;
}

std::size_t RoutingMatrix::removeAdapterRoutes(const std::string& adapterId) {
    const std::size_t before = routes_.size();
    routes_.erase(std::remove_if(routes_.begin(), routes_.end(),
                                 [&](const Route& r) { return r.adapterId == adapterId; }),
                  routes_.end());
    return before - routes_.size();
}

int RoutingMatrix::routeRange(int firstUniverse, int count, const std::string& adapterId,
                              int firstAddress, RouteRole role, std::string* error) {
    if (count < 1) {
        fail(error, "count must be >= 1");
        return 0;
    }
    // Build and validate every leg first: the range is atomic.
    std::vector<Route> legs;
    for (int i = 0; i < count; ++i) {
        Route r;
        r.logicalUniverse = firstUniverse + i;
        r.adapterId = adapterId;
        r.address = firstAddress + i;
        r.role = role;
        legs.push_back(r);
    }
    RoutingMatrix probe = *this;
    for (const Route& leg : legs) {
        if (!probe.addRoute(leg, error)) return 0;
    }
    routes_ = std::move(probe.routes_);
    return count;
}

std::vector<Route> RoutingMatrix::routesFor(int logicalUniverse) const {
    std::vector<Route> out;
    for (const Route& r : routes_)
        if (r.logicalUniverse == logicalUniverse) out.push_back(r);
    std::sort(out.begin(), out.end(), routeBetter);
    return out;
}

std::vector<Route> RoutingMatrix::routesForAdapter(const std::string& adapterId) const {
    std::vector<Route> out;
    for (const Route& r : routes_)
        if (r.adapterId == adapterId) out.push_back(r);
    std::sort(out.begin(), out.end(), [](const Route& a, const Route& b) {
        if (a.logicalUniverse != b.logicalUniverse)
            return a.logicalUniverse < b.logicalUniverse;
        return a.address < b.address;
    });
    return out;
}

std::vector<int> RoutingMatrix::universes() const {
    std::set<int> seen;
    for (const Route& r : routes_) seen.insert(r.logicalUniverse);
    return {seen.begin(), seen.end()};
}

std::vector<std::string> RoutingMatrix::adaptersUsed() const {
    std::set<std::string> seen;
    for (const Route& r : routes_) seen.insert(r.adapterId);
    return {seen.begin(), seen.end()};
}

std::vector<Issue> RoutingMatrix::validate(
    const std::vector<AdapterEndpoint>& endpoints) const {
    std::vector<Issue> out;

    // One physical output claimed by two logical universes: both would fight
    // over the same wire. (Same universe mirrored to many outputs is fine.)
    std::map<std::pair<std::string, int>, int> claimOwner;
    for (const Route& r : routes_) {
        if (!r.enabled) continue;
        const auto key = std::make_pair(r.adapterId, r.address);
        const auto [it, inserted] = claimOwner.emplace(key, r.logicalUniverse);
        if (!inserted && it->second != r.logicalUniverse)
            out.push_back(err("route-output-conflict",
                              "output " + r.adapterId + "@" + std::to_string(r.address) +
                                  " is claimed by both " + uctx(it->second) + " and " +
                                  uctx(r.logicalUniverse),
                              r.adapterId));
    }

    for (const Route& r : routes_) {
        const AdapterEndpoint* ep = findEndpoint(endpoints, r.adapterId);
        if (!ep) {
            out.push_back(err("route-unknown-adapter",
                              uctx(r.logicalUniverse) + " routes to unknown adapter " +
                                  r.adapterId,
                              r.adapterId));
            continue;
        }
        if (!addressInRange(ep->kind, ep->universeCount, r.address)) {
            const auto [lo, hi] = addressRangeFor(ep->kind, ep->universeCount);
            out.push_back(err("route-address-range",
                              uctx(r.logicalUniverse) + " address " +
                                  std::to_string(r.address) + " outside " +
                                  std::to_string(lo) + ".." + std::to_string(hi) + " for " +
                                  r.adapterId,
                              r.adapterId));
        }
        if (r.enabled && !ep->connected)
            out.push_back(warn("route-adapter-disconnected",
                               uctx(r.logicalUniverse) + " " + routeRoleName(r.role) +
                                   " adapter " + r.adapterId + " is disconnected",
                               r.adapterId));
        if (r.enabled && ep->connected && !ep->outputEnabled)
            out.push_back(info("route-awaiting-enable",
                               uctx(r.logicalUniverse) + " on " + r.adapterId +
                                   " is routed but output is OFF (explicit enable required)",
                               r.adapterId));
    }

    for (int universe : universes()) {
        const std::vector<Route> rs = routesFor(universe);
        int primaries = 0, backups = 0;
        std::set<int> primaryPriorities;
        bool primaryTie = false;
        for (const Route& r : rs) {
            if (!r.enabled) continue;
            if (r.role == RouteRole::Primary) {
                ++primaries;
                if (!primaryPriorities.insert(r.priority).second) primaryTie = true;
            }
            if (r.role == RouteRole::Backup) ++backups;
        }
        if (primaries == 0 && backups > 0)
            out.push_back(warn("route-backup-without-primary",
                               uctx(universe) + " has a backup but no primary",
                               uctx(universe)));
        if (primaryTie)
            out.push_back(warn("route-primary-tie",
                               uctx(universe) +
                                   " has primaries with equal priority; plan picks "
                                   "deterministically, set priorities to be explicit",
                               uctx(universe)));
        if (primaries == 0 && backups == 0 &&
            std::any_of(rs.begin(), rs.end(),
                        [](const Route& r) { return r.enabled; }))
            out.push_back(info("route-mirror-only",
                               uctx(universe) + " is carried by mirror route(s) only",
                               uctx(universe)));
    }
    return out;
}

FailoverPlan RoutingMatrix::plan(const std::vector<AdapterEndpoint>& endpoints) const {
    FailoverPlan result;
    for (int universe : universes()) {
        const std::vector<Route> rs = routesFor(universe);  // best first
        bool carrierChosen = false;   // a primary/backup is carrying
        bool anyActive = false;
        bool hasStandby = false;      // enabled backup/mirror exists
        bool allAwaitingEnable = true;
        std::vector<RouteDecision> decisions;

        for (const Route& r : rs) {
            RouteDecision d;
            d.route = r;
            const AdapterEndpoint* ep = findEndpoint(endpoints, r.adapterId);
            if (!r.enabled) {
                d.reason = "route disabled";
            } else if (!ep) {
                d.reason = "unknown adapter";
            } else if (!ep->connected) {
                d.reason = "adapter disconnected";
            } else if (r.role == RouteRole::Mirror) {
                d.active = true;
                d.reason = "mirror carries in parallel";
            } else if (!carrierChosen) {
                d.active = true;
                carrierChosen = true;
                d.reason = r.role == RouteRole::Primary
                               ? "primary carries"
                               : "backup promoted (no connected primary)";
            } else {
                d.reason = "standby (another route carries)";
            }
            if (r.enabled && r.role != RouteRole::Primary) hasStandby = true;
            if (d.active) {
                anyActive = true;
                d.awaitingEnable = ep && !ep->outputEnabled;
                if (!d.awaitingEnable) allAwaitingEnable = false;
                if (d.awaitingEnable) d.reason += "; output OFF, awaiting explicit enable";
            }
            decisions.push_back(std::move(d));
        }

        if (!anyActive) result.uncoveredUniverses.push_back(universe);
        else {
            if (!hasStandby) result.singlePointOfFailure.push_back(universe);
            if (allAwaitingEnable) result.awaitingEnableUniverses.push_back(universe);
        }
        for (RouteDecision& d : decisions) result.decisions.push_back(std::move(d));
    }
    return result;
}

CoverageSummary RoutingMatrix::coverage(
    const std::vector<AdapterEndpoint>& endpoints) const {
    const FailoverPlan p = plan(endpoints);
    CoverageSummary s;
    s.universes = universes().size();
    s.uncovered = p.uncoveredUniverses.size();
    s.covered = s.universes - s.uncovered;
    s.redundant = s.covered - p.singlePointOfFailure.size();
    s.awaitingEnable = p.awaitingEnableUniverses.size();
    s.routes = routes_.size();
    s.activeRoutes = static_cast<std::size_t>(std::count_if(
        p.decisions.begin(), p.decisions.end(),
        [](const RouteDecision& d) { return d.active; }));
    return s;
}

std::string RoutingMatrix::toTextGrid() const {
    const std::vector<std::string> adapters = adaptersUsed();
    const std::vector<int> unis = universes();
    if (adapters.empty() || unis.empty()) return "(no routes)\n";
    std::string out = "universe";
    for (const std::string& a : adapters) out += " | " + a;
    out += '\n';
    for (int universe : unis) {
        out += uctx(universe);
        for (const std::string& a : adapters) {
            out += " | ";
            std::string cell;
            for (const Route& r : routes_) {
                if (r.logicalUniverse != universe || r.adapterId != a) continue;
                if (!cell.empty()) cell += ',';
                cell += r.role == RouteRole::Primary ? 'P'
                        : r.role == RouteRole::Backup ? 'B' : 'M';
                cell += '@' + std::to_string(r.address);
                if (!r.enabled) cell += '!';
            }
            out += cell.empty() ? "-" : cell;
        }
        out += '\n';
    }
    return out;
}

std::vector<hal::UniverseMapping> RoutingMatrix::toUniverseMappings() const {
    std::vector<hal::UniverseMapping> out;
    for (const Route& r : routes_)
        if (r.enabled) out.push_back({r.logicalUniverse, r.adapterId, r.address});
    return out;
}

}  // namespace lumen::hal2

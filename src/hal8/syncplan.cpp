// LUMEN hal8 syncplan implementation. Planning only: no socket, no PTP/sACN
// domain joined, no clock disciplined, nothing transmitted (S39).
#include "lumen/hal8/syncplan.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <tuple>

namespace lumen::hal8 {
namespace {

hal2::Issue issue(hal2::Severity sev, const char* code, std::string msg, std::string ctx) {
    return {sev, code, std::move(msg), std::move(ctx)};
}
std::string fmt(const char* pattern, double a) {
    char buf[160];
    std::snprintf(buf, sizeof buf, pattern, a);
    return buf;
}
bool nearFps(double fps, double target) { return std::fabs(fps - target) < 0.01; }

}  // namespace

const char* syncKindName(SyncKind k) {
    switch (k) {
        case SyncKind::Internal: return "internal";
        case SyncKind::Ntp: return "ntp";
        case SyncKind::Ptp: return "ptp";
        case SyncKind::Ltc: return "ltc";
        case SyncKind::Mtc: return "mtc";
        case SyncKind::ArtNetTimeCode: return "artnet-timecode";
        case SyncKind::SacnSync: return "sacn-sync";
        case SyncKind::Gps: return "gps";
    }
    return "?";
}
std::int64_t typicalOffsetNs(SyncKind k) {
    switch (k) {
        case SyncKind::Gps: return 100;
        case SyncKind::Ptp: return 1'000;
        case SyncKind::SacnSync: return 1'000'000;      // frame-aligned, ~1 ms
        case SyncKind::ArtNetTimeCode: return 5'000'000;
        case SyncKind::Ntp: return 10'000'000;          // LAN NTP estimate
        case SyncKind::Ltc: return 20'000'000;          // ~half a 25 fps frame
        case SyncKind::Mtc: return 20'000'000;
        case SyncKind::Internal: return 100'000'000;    // free-running, nominal
    }
    return 0;
}

bool beatsInElection(const ClockNode& a, const ClockNode& b) {
    const auto keyA = std::tie(a.priority1, a.clockClass, a.accuracyNs, a.priority2, a.id);
    const auto keyB = std::tie(b.priority1, b.clockClass, b.accuracyNs, b.priority2, b.id);
    return keyA < keyB;
}

double driftMs(double ppm, double durationSec) {
    return ppm * 1e-6 * durationSec * 1000.0;
}
std::optional<double> holdoverSec(double ppm, double budgetMs) {
    if (ppm == 0.0 || budgetMs < 0.0) return std::nullopt;
    return budgetMs / (std::fabs(ppm) * 1e-3);  // ms of drift per second
}
double requiredPpm(double budgetMs, double durationSec) {
    if (durationSec <= 0.0) return 0.0;
    return budgetMs / (durationSec * 1e-3);
}

bool isSupportedFps(double fps) {
    return nearFps(fps, 24.0) || nearFps(fps, 25.0) || nearFps(fps, 29.97) ||
           nearFps(fps, 30.0);
}
std::optional<std::int64_t> timecodeToFrames(int hh, int mm, int ss, int ff, double fps) {
    if (!isSupportedFps(fps) || hh < 0 || hh > 23 || mm < 0 || mm > 59 ||
        ss < 0 || ss > 59 || ff < 0)
        return std::nullopt;
    if (nearFps(fps, 29.97)) {
        if (ff > 29) return std::nullopt;
        if (mm % 10 != 0 && ss == 0 && ff < 2) return std::nullopt;  // dropped labels
        const std::int64_t totalMinutes = 60LL * hh + mm;
        return 30LL * 3600 * hh + 30LL * 60 * mm + 30LL * ss + ff -
               2 * (totalMinutes - totalMinutes / 10);
    }
    const int nominal = static_cast<int>(std::lround(fps));
    if (ff >= nominal) return std::nullopt;
    return (static_cast<std::int64_t>(hh) * 3600 + mm * 60 + ss) * nominal + ff;
}
std::optional<std::string> framesToTimecode(std::int64_t frames, double fps) {
    if (!isSupportedFps(fps) || frames < 0) return std::nullopt;
    std::int64_t label = frames;
    int nominal = static_cast<int>(std::lround(fps));
    if (nearFps(fps, 29.97)) {
        nominal = 30;
        // Standard drop-frame label reconstruction.
        const std::int64_t d = frames / 17982;       // 10-minute blocks
        const std::int64_t m = frames % 17982;
        label = frames + 18 * d + (m >= 2 ? 2 * ((m - 2) / 1798) : 0);
    }
    const std::int64_t ff = label % nominal;
    const std::int64_t totalSec = label / nominal;
    const std::int64_t ss = totalSec % 60;
    const std::int64_t mm = (totalSec / 60) % 60;
    const std::int64_t hh = totalSec / 3600;
    if (hh > 23) return std::nullopt;
    char buf[32];
    std::snprintf(buf, sizeof buf, "%02d:%02d:%02d:%02d",
                  static_cast<int>(hh), static_cast<int>(mm),
                  static_cast<int>(ss), static_cast<int>(ff));
    return std::string(buf);
}
double framesToMs(std::int64_t frames, double fps) {
    if (fps <= 0.0) return 0.0;
    const double realFps = nearFps(fps, 29.97) ? 30000.0 / 1001.0 : fps;
    return static_cast<double>(frames) * 1000.0 / realFps;
}

OffsetBudget evaluateOffsetBudget(const std::vector<OffsetComponent>& components,
                                  std::int64_t budgetNs) {
    OffsetBudget out;
    long double squares = 0.0L;
    std::int64_t largest = -1;
    for (const auto& c : components) {
        const std::int64_t mag = c.offsetNs < 0 ? -c.offsetNs : c.offsetNs;
        out.worstCaseNs += mag;
        squares += static_cast<long double>(mag) * mag;
        if (mag > largest) { largest = mag; out.dominant = c.name; }
    }
    out.rssNs = static_cast<std::int64_t>(std::sqrt(static_cast<double>(squares)));
    out.withinBudget = out.worstCaseNs <= budgetNs;
    return out;
}

bool SyncPlan::addNode(const ClockNode& node, std::string* error) {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (!hal2::isValidId(node.id)) return fail("invalid node id");
    if (find(node.id)) return fail("duplicate node id");
    nodes_.push_back(node);
    return true;
}
bool SyncPlan::removeNode(const std::string& id) {
    const auto it = std::remove_if(nodes_.begin(), nodes_.end(),
                                   [&](const ClockNode& n) { return n.id == id; });
    if (it == nodes_.end()) return false;
    nodes_.erase(it, nodes_.end());
    return true;
}
const ClockNode* SyncPlan::find(const std::string& id) const {
    for (const auto& n : nodes_) if (n.id == id) return &n;
    return nullptr;
}
std::vector<int> SyncPlan::domains() const {
    std::set<int> seen;
    for (const auto& n : nodes_) seen.insert(n.domain);
    return {seen.begin(), seen.end()};
}

ElectionResult SyncPlan::electGrandmaster(int domain) const {
    ElectionResult out;
    std::vector<const ClockNode*> candidates;
    for (const auto& n : nodes_)
        if (n.domain == domain && n.grandmasterCandidate) candidates.push_back(&n);
    std::sort(candidates.begin(), candidates.end(),
              [](const ClockNode* a, const ClockNode* b) { return beatsInElection(*a, *b); });
    for (const auto* c : candidates) out.ranking.push_back(c->id);
    if (candidates.empty()) {
        out.issues.push_back(issue(hal2::Severity::Error, "sync.no-grandmaster-candidate",
            "domain " + std::to_string(domain) +
            " has no grandmaster candidate; nodes free-run", ""));
    } else {
        out.grandmasterId = candidates.front()->id;
        if (candidates.size() > 1 &&
            candidates[0]->priority1 == candidates[1]->priority1 &&
            candidates[0]->clockClass == candidates[1]->clockClass &&
            candidates[0]->accuracyNs == candidates[1]->accuracyNs &&
            candidates[0]->priority2 == candidates[1]->priority2)
            out.issues.push_back(issue(hal2::Severity::Warning, "sync.election-tiebreak-by-id",
                "top candidates tie on all BMCA fields; winner decided by id only -- "
                "set distinct priority1/priority2 for a deliberate master/backup order",
                candidates.front()->id));
    }
    return out;
}

std::vector<hal2::Issue> SyncPlan::validate() const {
    std::vector<hal2::Issue> out;
    if (nodes_.empty())
        out.push_back(issue(hal2::Severity::Warning, "sync.empty-plan",
                            "no clock nodes planned", ""));
    for (const auto& n : nodes_) {
        if (n.priority1 < 0 || n.priority1 > 255 || n.priority2 < 0 || n.priority2 > 255)
            out.push_back(issue(hal2::Severity::Error, "sync.bad-priority",
                                "priority1/priority2 outside 0..255", n.id));
        if (n.clockClass < 0 || n.clockClass > 255)
            out.push_back(issue(hal2::Severity::Error, "sync.bad-clock-class",
                                "clockClass outside 0..255", n.id));
        if (n.oscillatorPpm < 0.0)
            out.push_back(issue(hal2::Severity::Error, "sync.bad-ppm",
                                "oscillatorPpm must be >= 0", n.id));
        if (n.syncUniverse < 0 || n.syncUniverse > 63999)
            out.push_back(issue(hal2::Severity::Error, "sync.bad-sync-universe",
                                "sACN sync universe outside 0..63999 (0 = none)", n.id));
        if (n.timecodeFps != 0.0 && !isSupportedFps(n.timecodeFps))
            out.push_back(issue(hal2::Severity::Error, "sync.unsupported-fps",
                                "timecode fps must be 24, 25, 29.97 or 30", n.id));
        if (n.forcedGrandmaster && !n.grandmasterCandidate)
            out.push_back(issue(hal2::Severity::Warning, "sync.forced-not-candidate",
                "node is pinned as grandmaster but not marked a candidate", n.id));
    }
    for (const int domain : domains()) {
        auto election = electGrandmaster(domain);
        out.insert(out.end(), election.issues.begin(), election.issues.end());
        std::vector<std::string> forced;
        for (const auto& n : nodes_)
            if (n.domain == domain && n.forcedGrandmaster) forced.push_back(n.id);
        if (forced.size() > 1)
            out.push_back(issue(hal2::Severity::Error, "sync.multiple-forced-grandmasters",
                "domain " + std::to_string(domain) + " pins " +
                std::to_string(forced.size()) + " grandmasters (" +
                hal2::join(forced, ", ") + "); exactly one may lead", forced.front()));
        else if (forced.size() == 1 && election.grandmasterId &&
                 *election.grandmasterId != forced.front())
            out.push_back(issue(hal2::Severity::Warning, "sync.forced-would-lose-election",
                "pinned grandmaster " + forced.front() + " would lose the election to " +
                *election.grandmasterId + "; adjust priorities or unpin", forced.front()));
    }
    // One sACN sync universe must belong to one domain only.
    std::map<int, int> universeDomain;
    for (const auto& n : nodes_) {
        if (n.syncUniverse == 0) continue;
        const auto [it, inserted] = universeDomain.emplace(n.syncUniverse, n.domain);
        if (!inserted && it->second != n.domain)
            out.push_back(issue(hal2::Severity::Error, "sync.sync-universe-shared-across-domains",
                "sACN sync universe " + std::to_string(n.syncUniverse) +
                " claimed by domains " + std::to_string(it->second) + " and " +
                std::to_string(n.domain), n.id));
    }
    // Mixed timecode frame rates in one plan.
    std::set<double> rates;
    for (const auto& n : nodes_) if (n.timecodeFps != 0.0) rates.insert(n.timecodeFps);
    if (rates.size() > 1) {
        std::vector<std::string> labels;
        for (const double r : rates) labels.push_back(fmt("%.2f", r));
        out.push_back(issue(hal2::Severity::Warning, "sync.mixed-timecode-rates",
            "mixed timecode frame rates (" + hal2::join(labels, ", ") +
            " fps); cues will drift apart unless converted", ""));
    }
    return out;
}

ShowSyncReport SyncPlan::evaluateShow(double durationSec, double budgetMs) const {
    ShowSyncReport out;
    out.withinBudget = true;
    for (const auto& n : nodes_) {
        const double drift = std::fabs(driftMs(n.oscillatorPpm, durationSec));
        if (drift > out.worstDriftMs || out.worstNodeId.empty()) {
            out.worstDriftMs = drift;
            out.worstNodeId = n.id;
        }
        if (drift > budgetMs) {
            out.withinBudget = false;
            const auto hold = holdoverSec(n.oscillatorPpm, budgetMs);
            out.issues.push_back(issue(hal2::Severity::Warning, "sync.holdover-insufficient",
                "node drifts " + fmt("%.1f", drift) + " ms over the show if sync is lost "
                "(budget " + fmt("%.1f", budgetMs) + " ms, holdover " +
                (hold ? fmt("%.0f", *hold) + " s" : std::string("unbounded")) +
                "); needs <= " + fmt("%.2f", requiredPpm(budgetMs, durationSec)) +
                " ppm or a redundant sync source", n.id));
        }
    }
    if (nodes_.empty()) out.withinBudget = false;
    return out;
}

std::string SyncPlan::summary() const {
    std::string s = "Sync plan: " + std::to_string(nodes_.size()) + " node(s)";
    for (const int domain : domains()) {
        const auto e = electGrandmaster(domain);
        s += "\n  domain " + std::to_string(domain) + " grandmaster: " +
             (e.grandmasterId ? *e.grandmasterId : std::string("(none)")) +
             " ranking [" + hal2::join(e.ranking, " > ") + "]";
    }
    s += "\n";
    return s;
}

}  // namespace lumen::hal8

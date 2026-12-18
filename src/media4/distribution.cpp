// LUMEN media4 — distribution/timecode implementation. Demo/virtual only.
#include "lumen/media4/distribution.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>

namespace lumen::media4 {
namespace {
std::string fmt(double v, int prec = 2) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", prec, v);
    return buf;
}
} // namespace

// ---- timecode ---------------------------------------------------------------
double tcFps(TcRate r) {
    switch (r) {
    case TcRate::Fps24: return 24;
    case TcRate::Fps25: return 25;
    case TcRate::Fps30: return 30;
    case TcRate::Fps2997Drop: return 30000.0 / 1001;
    case TcRate::Fps5994Drop: return 60000.0 / 1001;
    case TcRate::Fps50: return 50;
    case TcRate::Fps60: return 60;
    }
    return 25;
}
int tcNominalFps(TcRate r) {
    switch (r) {
    case TcRate::Fps24: return 24;
    case TcRate::Fps25: return 25;
    case TcRate::Fps30: case TcRate::Fps2997Drop: return 30;
    case TcRate::Fps50: return 50;
    case TcRate::Fps60: case TcRate::Fps5994Drop: return 60;
    }
    return 25;
}
bool tcIsDrop(TcRate r) {
    return r == TcRate::Fps2997Drop || r == TcRate::Fps5994Drop;
}
std::string toString(TcRate r) {
    switch (r) {
    case TcRate::Fps24: return "24";
    case TcRate::Fps25: return "25";
    case TcRate::Fps30: return "30";
    case TcRate::Fps2997Drop: return "29.97DF";
    case TcRate::Fps5994Drop: return "59.94DF";
    case TcRate::Fps50: return "50";
    case TcRate::Fps60: return "60";
    }
    return "25";
}
bool Timecode::valid() const {
    if (hours < 0 || hours > 23 || minutes < 0 || minutes > 59 ||
        seconds < 0 || seconds > 59 || frames < 0 ||
        frames >= tcNominalFps(rate))
        return false;
    // Dropped labels do not exist: at the start of minutes not divisible
    // by 10, the first 2 (29.97) or 4 (59.94) frame numbers are skipped.
    if (tcIsDrop(rate) && seconds == 0 && minutes % 10 != 0) {
        int dropped = rate == TcRate::Fps2997Drop ? 2 : 4;
        if (frames < dropped) return false;
    }
    return true;
}
std::int64_t Timecode::toFrameCount() const {
    std::int64_t nominal = tcNominalFps(rate);
    std::int64_t totalMinutes = hours * 60 + minutes;
    std::int64_t count = ((hours * 3600 + minutes * 60 + seconds) * nominal) +
                         frames;
    if (tcIsDrop(rate)) {
        std::int64_t droppedPerMinute = rate == TcRate::Fps2997Drop ? 2 : 4;
        count -= droppedPerMinute * (totalMinutes - totalMinutes / 10);
    }
    return count;
}
Timecode Timecode::fromFrameCount(std::int64_t frames, TcRate rate) {
    Timecode tc;
    tc.rate = rate;
    std::int64_t nominal = tcNominalFps(rate);
    std::int64_t dayFrames =
        std::int64_t(24 * 3600) * nominal -
        (tcIsDrop(rate)
             ? (rate == TcRate::Fps2997Drop ? 2 : 4) * (24 * 60 - 24 * 6)
             : 0);
    frames %= dayFrames;
    if (frames < 0) frames += dayFrames;
    std::int64_t label = frames;
    if (tcIsDrop(rate)) {
        // Standard drop-frame label reconstruction.
        std::int64_t drop = rate == TcRate::Fps2997Drop ? 2 : 4;
        std::int64_t framesPer10Min = nominal * 600 - drop * 9;
        std::int64_t framesPerMin = nominal * 60 - drop;
        std::int64_t d = frames / framesPer10Min;
        std::int64_t m = frames % framesPer10Min;
        if (m >= drop) {
            std::int64_t extra = (m - drop) / framesPerMin;
            label = frames + drop * 9 * d + drop * extra;
        } else {
            label = frames + drop * 9 * d;
        }
    }
    tc.frames = int(label % nominal);
    std::int64_t totalSec = label / nominal;
    tc.seconds = int(totalSec % 60);
    tc.minutes = int((totalSec / 60) % 60);
    tc.hours = int(totalSec / 3600) % 24;
    return tc;
}
std::string Timecode::format() const {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%02d:%02d:%02d%c%02d", hours, minutes,
                  seconds, tcIsDrop(rate) ? ';' : ':', frames);
    return buf;
}
std::optional<Timecode> Timecode::parse(const std::string& s, TcRate rate) {
    int h, m, sec, f;
    char sep1, sep2, sep3;
    if (std::sscanf(s.c_str(), "%d%c%d%c%d%c%d", &h, &sep1, &m, &sep2, &sec,
                    &sep3, &f) != 7)
        return std::nullopt;
    if (sep1 != ':' || sep2 != ':' || (sep3 != ':' && sep3 != ';'))
        return std::nullopt;
    Timecode tc;
    tc.hours = h; tc.minutes = m; tc.seconds = sec; tc.frames = f;
    tc.rate = rate;
    if (!tc.valid()) return std::nullopt;
    return tc;
}
Timecode Timecode::addFrames(std::int64_t n) const {
    return fromFrameCount(toFrameCount() + n, rate);
}
double Timecode::toSeconds() const {
    return double(toFrameCount()) / tcFps(rate);
}
Timecode Timecode::fromSeconds(double sec, TcRate rate) {
    return fromFrameCount(
        static_cast<std::int64_t>(std::llround(sec * tcFps(rate))), rate);
}
std::int64_t tcDistanceFrames(const Timecode& a, const Timecode& b) {
    return b.toFrameCount() - a.toFrameCount();
}

// ---- clock sync -------------------------------------------------------------
double projectedOffsetMs(const SyncNode& node, double elapsedSec) {
    // driftPpm: microseconds gained per second = ppm * 1e-3 ms/s.
    return node.clockOffsetMs + node.driftPpm * 1e-3 * elapsedSec;
}
SyncPlan planSync(const SyncNode& node, double showFps, double maxSlewPpm) {
    SyncPlan plan;
    plan.nodeId = node.id;
    plan.offsetNowMs = node.clockOffsetMs;
    plan.offsetInOneHourMs = projectedOffsetMs(node, 3600);
    double frameMs = showFps > 0 ? 1000.0 / showFps : 40;
    plan.frameError = node.clockOffsetMs / frameMs;
    plan.withinOneFrame = std::abs(node.clockOffsetMs) <= frameMs;
    double absOff = std::abs(node.clockOffsetMs);
    if (std::abs(node.driftPpm) > 1000) {
        plan.strategy = "resync";
    } else if (absOff <= 1.0) {
        plan.strategy = "none";
    } else if (absOff <= frameMs * 2) {
        plan.strategy = "slew";
        double slewRateMsPerSec = std::max(maxSlewPpm, 1.0) * 1e-3;
        plan.slewSeconds = absOff / slewRateMsPerSec;
    } else {
        plan.strategy = "step";
    }
    std::ostringstream os;
    os << node.id << ": offset " << fmt(node.clockOffsetMs, 1) << " ms ("
       << fmt(plan.frameError, 2) << " frames @ " << fmt(showFps, 0)
       << " fps), drift " << fmt(node.driftPpm, 0) << " ppm -> "
       << fmt(plan.offsetInOneHourMs, 1) << " ms in 1h; strategy "
       << plan.strategy;
    if (plan.strategy == "slew")
        os << " over " << fmt(plan.slewSeconds, 0) << "s";
    if (plan.strategy == "step")
        os << " (apply between cues, never mid-playback)";
    if (plan.strategy == "resync")
        os << " (drift too high: check node clock hardware)";
    plan.summary = os.str();
    return plan;
}
double ensembleSpreadMs(const std::vector<SyncNode>& nodes) {
    if (nodes.size() < 2) return 0;
    double mn = nodes[0].clockOffsetMs, mx = mn;
    for (const auto& n : nodes) {
        mn = std::min(mn, n.clockOffsetMs);
        mx = std::max(mx, n.clockOffsetMs);
    }
    return mx - mn;
}

// ---- packages ---------------------------------------------------------------
std::int64_t ContentPackage::totalBytes() const {
    std::int64_t total = 0;
    for (const auto& a : assets) total += a.bytes;
    return total;
}
const PackageAsset* ContentPackage::find(const std::string& assetId) const {
    for (const auto& a : assets) if (a.assetId == assetId) return &a;
    return nullptr;
}
std::optional<std::uint64_t>
NodeContent::checksumOf(const std::string& assetId) const {
    for (const auto& [id, sum] : checksums)
        if (id == assetId) return sum;
    return std::nullopt;
}
namespace {
ReplicationPlan planDelta(const ContentPackage& pkg, const NodeContent& node,
                          const SyncNode& link, bool rollback) {
    ReplicationPlan plan;
    plan.nodeId = node.nodeId;
    plan.fromVersion = node.installedVersion;
    plan.toVersion = pkg.version;
    std::vector<const PackageAsset*> sorted;
    for (const auto& a : pkg.assets) sorted.push_back(&a);
    std::sort(sorted.begin(), sorted.end(),
              [](const PackageAsset* a, const PackageAsset* b) {
                  if (a->priority != b->priority)
                      return a->priority > b->priority;
                  return a->assetId < b->assetId;
              });
    std::set<std::string> inPackage;
    for (const PackageAsset* a : sorted) {
        inPackage.insert(a->assetId);
        auto have = node.checksumOf(a->assetId);
        if (!have) {
            plan.transfers.push_back(
                {a->assetId, a->bytes, rollback ? "rollback" : "missing"});
        } else if (*have != a->checksum) {
            plan.transfers.push_back(
                {a->assetId, a->bytes, rollback ? "rollback" : "changed"});
        } else {
            plan.alreadyCurrent.push_back(a->assetId);
        }
    }
    for (const auto& [id, sum] : node.checksums) {
        (void)sum;
        if (!inPackage.count(id)) plan.staleExtra.push_back(id);
    }
    for (const auto& t : plan.transfers) plan.transferBytes += t.bytes;
    double effectiveMbps = std::max(link.bandwidthMbps, 0.1) * 0.85;
    plan.etaSec = double(plan.transferBytes) * 8 / (effectiveMbps * 1e6);
    double freeBytes = link.storageFreeGB * 1e9;
    plan.fitsStorage = double(plan.transferBytes) <= freeBytes;
    plan.upToDate = plan.transfers.empty() &&
                    node.installedVersion == pkg.version;
    std::ostringstream os;
    os << node.nodeId << ": v" << plan.fromVersion << " -> v" << plan.toVersion
       << ", " << plan.transfers.size() << " transfer(s), "
       << fmt(double(plan.transferBytes) / 1e6, 1) << " MB, ETA "
       << fmt(plan.etaSec, 1) << "s @ " << fmt(link.bandwidthMbps, 0)
       << " Mbit/s";
    if (!plan.fitsStorage) os << " [DOES NOT FIT STORAGE]";
    if (plan.upToDate) os << " [up to date]";
    plan.summary = os.str();
    return plan;
}
} // namespace
ReplicationPlan planReplication(const ContentPackage& pkg,
                                const NodeContent& node, const SyncNode& link) {
    return planDelta(pkg, node, link, false);
}
ReplicationPlan planRollback(const ContentPackage& previous,
                             const NodeContent& node, const SyncNode& link) {
    return planDelta(previous, node, link, true);
}
std::vector<std::string> verifyNode(const ContentPackage& pkg,
                                    const NodeContent& node) {
    std::vector<std::string> bad;
    for (const auto& a : pkg.assets) {
        auto have = node.checksumOf(a.assetId);
        if (!have || *have != a.checksum) bad.push_back(a.assetId);
    }
    std::sort(bad.begin(), bad.end());
    return bad;
}
RolloutPlan planRollout(const ContentPackage& pkg,
                        const std::vector<NodeContent>& nodes,
                        const std::vector<SyncNode>& links,
                        std::size_t waveSize) {
    RolloutPlan plan;
    waveSize = std::max<std::size_t>(waveSize, 1);
    std::map<std::string, const SyncNode*> linkById;
    for (const auto& l : links) linkById[l.id] = &l;
    std::vector<const NodeContent*> need;
    for (const auto& n : nodes) {
        auto it = linkById.find(n.nodeId);
        SyncNode fallback;
        fallback.id = n.nodeId;
        const SyncNode& link = it != linkById.end() ? *it->second : fallback;
        auto rep = planReplication(pkg, n, link);
        plan.totalTransferBytes += rep.transferBytes;
        plan.slowestEtaSec = std::max(plan.slowestEtaSec, rep.etaSec);
        if (!rep.upToDate) need.push_back(&n);
    }
    if (!need.empty()) {
        RolloutWave canary;
        canary.name = "canary";
        canary.nodeIds.push_back(need[0]->nodeId);
        canary.gateHealthShare = 1.0;
        plan.waves.push_back(std::move(canary));
        std::size_t idx = 1;
        int waveNo = 2;
        while (idx < need.size()) {
            RolloutWave wave;
            wave.name = "wave-" + std::to_string(waveNo++);
            wave.gateHealthShare = 0.9;
            for (std::size_t k = 0; k < waveSize && idx < need.size();
                 ++k, ++idx)
                wave.nodeIds.push_back(need[idx]->nodeId);
            plan.waves.push_back(std::move(wave));
        }
    }
    std::ostringstream os;
    os << "rollout of " << pkg.id << " v" << pkg.version << ": "
       << need.size() << " node(s) to update in " << plan.waves.size()
       << " wave(s), " << fmt(double(plan.totalTransferBytes) / 1e6, 1)
       << " MB total, slowest node ETA " << fmt(plan.slowestEtaSec, 1) << "s";
    plan.summary = os.str();
    return plan;
}
ReadinessReport checkReadiness(const ContentPackage& pkg,
                               const std::vector<NodeContent>& nodes,
                               const std::vector<SyncNode>& links,
                               double showFps) {
    ReadinessReport report;
    report.nodesTotal = nodes.size();
    std::map<std::string, const SyncNode*> linkById;
    for (const auto& l : links) linkById[l.id] = &l;
    for (const auto& n : nodes) {
        bool nodeReady = true;
        if (n.installedVersion != pkg.version) {
            report.issues.push_back({n.nodeId, "version",
                                     "on v" +
                                         std::to_string(n.installedVersion) +
                                         ", show needs v" +
                                         std::to_string(pkg.version),
                                     true});
            nodeReady = false;
        }
        for (const auto& badId : verifyNode(pkg, n)) {
            bool missing = !n.checksumOf(badId).has_value();
            report.issues.push_back(
                {n.nodeId, missing ? "missing" : "changed",
                 "asset " + badId + (missing ? " missing" : " checksum differs"),
                 true});
            nodeReady = false;
        }
        auto it = linkById.find(n.nodeId);
        if (it != linkById.end()) {
            const SyncNode& link = *it->second;
            if (link.storageFreeGB < 1.0) {
                report.issues.push_back({n.nodeId, "storage",
                                         "less than 1 GB free", false});
            }
            auto sync = planSync(link, showFps);
            if (!sync.withinOneFrame) {
                report.issues.push_back({n.nodeId, "sync",
                                         "clock offset " +
                                             fmt(link.clockOffsetMs, 1) +
                                             " ms exceeds one frame",
                                         true});
                nodeReady = false;
            }
        }
        if (nodeReady) ++report.nodesReady;
    }
    report.ready = report.nodesReady == report.nodesTotal &&
                   report.nodesTotal > 0;
    std::ostringstream os;
    os << "readiness: " << report.nodesReady << "/" << report.nodesTotal
       << " node(s) ready for " << pkg.id << " v" << pkg.version
       << (report.ready ? " — GO" : " — NO-GO");
    report.summary = os.str();
    return report;
}

} // namespace lumen::media4

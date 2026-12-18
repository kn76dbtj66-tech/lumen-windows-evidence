#pragma once
// LUMEN media4 — timecode, multi-node clock sync and content distribution
// planning for virtual media servers: SMPTE timecode math (incl. drop
// frame), clock offset/drift correction plans, package replication plans
// (delta transfers, ETA, verification, rollback) and staged rollouts with
// readiness gates. Planning/simulation only: no network traffic, no file
// transfer, no physical output (demo/virtual only).
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media4 {

// ---- SMPTE timecode ---------------------------------------------------------
enum class TcRate { Fps24, Fps25, Fps30, Fps2997Drop, Fps5994Drop, Fps50, Fps60 };
double tcFps(TcRate r);            // real frames per second (29.970...)
int tcNominalFps(TcRate r);        // label rate (30 for 29.97 drop)
bool tcIsDrop(TcRate r);
std::string toString(TcRate r);

struct Timecode {
    int hours = 0, minutes = 0, seconds = 0, frames = 0;
    TcRate rate = TcRate::Fps25;
    [[nodiscard]] bool valid() const;
    [[nodiscard]] std::int64_t toFrameCount() const; // frames since 00:00:00:00
    static Timecode fromFrameCount(std::int64_t frames, TcRate rate);
    // "HH:MM:SS:FF" (drop-frame uses ';' before FF when formatting).
    [[nodiscard]] std::string format() const;
    static std::optional<Timecode> parse(const std::string& s, TcRate rate);
    [[nodiscard]] Timecode addFrames(std::int64_t n) const; // wraps at 24h
    [[nodiscard]] double toSeconds() const; // real elapsed seconds
    static Timecode fromSeconds(double sec, TcRate rate);
    bool operator==(const Timecode& o) const {
        return hours == o.hours && minutes == o.minutes &&
               seconds == o.seconds && frames == o.frames && rate == o.rate;
    }
};
// Signed frame distance a->b (no 24h wrap interpretation).
std::int64_t tcDistanceFrames(const Timecode& a, const Timecode& b);

// ---- clock sync planning ----------------------------------------------------
struct SyncNode {
    std::string id, name;
    double clockOffsetMs = 0;  // node clock minus master clock, now
    double driftPpm = 0;       // parts per million fast (+) / slow (-)
    double latencyMs = 0;      // one-way network latency estimate
    double bandwidthMbps = 100;
    double storageFreeGB = 100;
};
struct SyncPlan {
    std::string nodeId;
    double offsetNowMs = 0;
    double offsetInOneHourMs = 0;
    double frameError = 0;        // offset in frames at the show fps
    bool withinOneFrame = false;
    std::string strategy;         // "none" | "slew" | "step" | "resync"
    double slewSeconds = 0;       // time to slew at maxSlewPpm
    std::string summary;
};
// Plan how to discipline a node clock: tiny offsets slew, large ones step
// (only safe between cues), extreme drift needs a resync/maintenance flag.
SyncPlan planSync(const SyncNode& node, double showFps = 25,
                  double maxSlewPpm = 500);
// Worst absolute pairwise offset across nodes, in ms (ensemble tightness).
double ensembleSpreadMs(const std::vector<SyncNode>& nodes);
// Projected offset of a node after elapsedSec without correction.
double projectedOffsetMs(const SyncNode& node, double elapsedSec);

// ---- content packages & replication -----------------------------------------
struct PackageAsset {
    std::string assetId;
    std::uint64_t checksum = 0;
    std::int64_t bytes = 0;
    int priority = 0; // higher transfers first (show-critical first)
};
struct ContentPackage {
    std::string id;
    int version = 1;
    std::vector<PackageAsset> assets;
    [[nodiscard]] std::int64_t totalBytes() const;
    [[nodiscard]] const PackageAsset* find(const std::string& assetId) const;
};
// What a node currently holds: assetId -> checksum (absent = not present).
struct NodeContent {
    std::string nodeId;
    int installedVersion = 0; // 0 = nothing installed
    std::vector<std::pair<std::string, std::uint64_t>> checksums;
    [[nodiscard]] std::optional<std::uint64_t>
    checksumOf(const std::string& assetId) const;
};

struct TransferItem {
    std::string assetId;
    std::int64_t bytes = 0;
    std::string reason; // "missing" | "changed" | "rollback"
};
struct ReplicationPlan {
    std::string nodeId;
    int fromVersion = 0, toVersion = 0;
    std::vector<TransferItem> transfers; // priority order
    std::vector<std::string> alreadyCurrent;
    std::vector<std::string> staleExtra; // on node, not in package
    std::int64_t transferBytes = 0;
    double etaSec = 0;                   // at node bandwidth, 85% efficiency
    bool fitsStorage = true;
    bool upToDate = false;
    std::string summary;
};
ReplicationPlan planReplication(const ContentPackage& pkg,
                                const NodeContent& node,
                                const SyncNode& link);
// Verify a node against a package after transfer: list of mismatching ids.
std::vector<std::string> verifyNode(const ContentPackage& pkg,
                                    const NodeContent& node);
// Plan returning a node to an older package version (same delta logic,
// reasons tagged "rollback").
ReplicationPlan planRollback(const ContentPackage& previous,
                             const NodeContent& node, const SyncNode& link);

// ---- staged rollout & readiness ---------------------------------------------
struct RolloutWave {
    std::string name;                 // "canary", "wave-2", ...
    std::vector<std::string> nodeIds;
    double gateHealthShare = 1.0;     // share that must verify to proceed
};
struct RolloutPlan {
    std::vector<RolloutWave> waves;
    std::int64_t totalTransferBytes = 0;
    double slowestEtaSec = 0;
    std::string summary;
};
// Split nodes into a canary wave then even waves of at most waveSize.
RolloutPlan planRollout(const ContentPackage& pkg,
                        const std::vector<NodeContent>& nodes,
                        const std::vector<SyncNode>& links,
                        std::size_t waveSize = 4);

struct ReadinessIssue {
    std::string nodeId, code, message; // code: version|missing|changed|storage|sync
    bool blocking = true;
};
struct ReadinessReport {
    bool ready = false;
    std::size_t nodesReady = 0, nodesTotal = 0;
    std::vector<ReadinessIssue> issues;
    std::string summary;
};
// Show readiness: every node on the package version with verified content,
// enough storage headroom, and clock within one frame at showFps.
ReadinessReport checkReadiness(const ContentPackage& pkg,
                               const std::vector<NodeContent>& nodes,
                               const std::vector<SyncNode>& links,
                               double showFps = 25);

} // namespace lumen::media4

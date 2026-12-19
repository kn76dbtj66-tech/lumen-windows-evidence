#pragma once
// Receive engine: datagrams in -> virtual DMX monitor out. LISTEN-ONLY:
// received values land in an in-memory monitor (for display / AI read /
// diagnostics) and are never forwarded to any output. Implements sACN
// source-priority arbitration, sequence windows, stream termination,
// preview exclusion, sync-universe hold/apply, Art-Net multi-source merge
// (latest / HTP), per-universe management, discovery feeding and bounded
// event/statistics reporting. All clocks injected (nowMs).
#include "lumen/net2/packet.hpp"

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace lumen::net2 {

enum class ArtNetMergeMode { Latest, Htp }; // Art-Net multi-source behaviour

struct ReceiverConfig {
    std::int64_t sourceTimeoutMs = 2500; // E1.31 network data-loss timeout
    std::int64_t syncHoldTimeoutMs = 2500;
    ArtNetMergeMode artNetMerge = ArtNetMergeMode::Latest;
    std::size_t maxUniverses = 1024;        // DoS bounds
    std::size_t maxSourcesPerUniverse = 16;
    // Per-universe management: empty set = accept all. Keys are the
    // universeKey() strings ("artnet:0:0:1" / "sacn:1").
    std::set<std::string> enabledUniverses;
    bool acceptPreviewIntoMonitor = false; // spec: preview must not drive
    std::string toText() const;
    Result fromText(const std::string& text); // strict key=value
};

std::string universeKey(Protocol p, std::uint32_t universeOrPortAddress15);

struct SourceState {
    std::string id; // "sacn:<cid>" or "artnet:<ip>"
    Protocol protocol = Protocol::Sacn;
    std::string name;
    Ipv4 ip{};
    std::uint8_t priority = kSacnDefaultPriority; // sACN; Art-Net = 100
    std::uint8_t lastSequence = 0;
    bool hasSequence = false;
    std::int64_t firstSeenMs = 0, lastSeenMs = 0;
    std::uint64_t frames = 0, duplicates = 0, outOfOrder = 0;
    bool preview = false;
    bool winning = false;  // currently drives the monitor
    bool shadowed = false; // active but losing arbitration/merge
};

struct MonitorUniverse {
    std::string key;
    Protocol protocol = Protocol::Sacn;
    std::uint32_t universe = 0; // sACN universe or Art-Net 15-bit address
    std::array<std::uint8_t, 512> slots{};
    std::uint16_t slotCount = 0;
    std::string winningSourceId;
    std::uint8_t winningPriority = 0;
    std::int64_t lastUpdateMs = 0;
    std::uint64_t framesApplied = 0;
    std::uint32_t lastChangedSlots = 0;
    bool stale(std::int64_t nowMs, std::int64_t timeoutMs) const {
        return framesApplied == 0 || nowMs - lastUpdateMs > timeoutMs;
    }
    std::uint8_t slot(std::size_t i) const { return i < 512 ? slots[i] : 0; }
};

enum class ReceiveEventKind {
    SourceAppeared, SourceLost, WinnerChanged, PriorityChanged,
    StreamTerminated, SyncHeld, SyncApplied, SyncExpired,
    DiscoveryUpdated, MalformedDatagram, UniverseDisabled,
};
const char* receiveEventName(ReceiveEventKind k);
struct ReceiveEvent {
    ReceiveEventKind kind;
    std::string universeKey;
    std::string sourceId;
    std::string detail;
    std::int64_t atMs = 0;
};

struct ReceiverStats {
    std::uint64_t datagrams = 0, bytes = 0;
    std::uint64_t artDmx = 0, artPollReply = 0;
    std::uint64_t sacnData = 0, sacnDiscovery = 0, sacnSync = 0;
    std::uint64_t malformed = 0, unsupported = 0, unknownProtocol = 0;
    std::uint64_t framesApplied = 0, framesShadowed = 0;
    std::uint64_t duplicates = 0, outOfOrder = 0;
    std::uint64_t previewExcluded = 0, nonDmxStartCode = 0;
    std::uint64_t universeDisabledDrops = 0, capacityDrops = 0;
    std::uint64_t discoveryRejected = 0;
    std::map<std::string, std::uint64_t> malformedByError;
};

enum class IngestKind {
    AppliedToMonitor, Shadowed, HeldForSync, DiscoveryOnly, SyncOnly,
    PreviewExcluded, Terminated, Dropped, Malformed,
};
struct IngestOutcome {
    IngestKind kind = IngestKind::Malformed;
    ParseError parseError = ParseError::None;
    std::string detail;
    std::string universeKey;
    std::string sourceId;
};

class ReceiveEngine {
public:
    explicit ReceiveEngine(ReceiverConfig config = {})
        : config_(std::move(config)) {}

    const ReceiverConfig& config() const { return config_; }
    // Config changes are validated, undoable intents (AI apply hook).
    Result applyConfig(const ReceiverConfig& next, const std::string& why);
    bool undoConfig();
    std::size_t configUndoDepth() const { return undoStack_.size(); }

    IngestOutcome ingest(std::span<const std::uint8_t> datagram, Ipv4 senderIp,
                         std::uint16_t senderPort, std::int64_t nowMs);
    // Expire sources past timeout, release expired sync holds, expire
    // discovery. Call periodically; returns events produced.
    std::vector<ReceiveEvent> tick(std::int64_t nowMs);

    const MonitorUniverse* monitor(const std::string& key) const;
    std::vector<MonitorUniverse> monitors() const; // sorted by key
    std::vector<SourceState> sources(const std::string& key) const;
    const DiscoveryRegistry& discovery() const { return discovery_; }
    const ReceiverStats& stats() const { return stats_; }
    std::vector<ReceiveEvent> drainEvents();

    // AI hooks: read / suggest / explain (apply = applyConfig above).
    std::string explainState(std::int64_t nowMs) const;
    std::vector<std::string> suggestions(std::int64_t nowMs) const;
    std::string monitorCsv(const std::string& key) const; // export

private:
    struct Source {
        SourceState state;
        std::vector<std::uint8_t> lastSlots; // for HTP merge
        std::optional<std::vector<std::uint8_t>> pendingSyncSlots;
        std::int64_t pendingSinceMs = 0;
        std::uint16_t pendingSyncUniverse = 0;
    };
    struct Universe {
        MonitorUniverse mon;
        std::map<std::string, Source> sources; // by source id
    };
    void emit(ReceiveEventKind k, std::string ukey, std::string sid,
              std::string detail, std::int64_t nowMs);
    Universe* universeFor(Protocol p, std::uint32_t u, bool create);
    bool sequenceAccept(Source& s, std::uint8_t seq, bool seqDisabled,
                        IngestOutcome& out);
    void recomputeWinner(Universe& u, std::int64_t nowMs,
                         const std::string& cause);
    void applyFrame(Universe& u, Source& s,
                    const std::vector<std::uint8_t>& slots,
                    std::int64_t nowMs);
    IngestOutcome ingestArtDmx(const ArtDmxPacket& p, Ipv4 ip,
                               std::int64_t nowMs);
    IngestOutcome ingestSacnData(const SacnDataPacket& p, Ipv4 ip,
                                 std::int64_t nowMs);
    void noteSacnSourceForDiscovery(const Cid& cid, const std::string& name,
                                    Ipv4 ip, std::uint8_t priority,
                                    std::uint16_t universe, bool preview,
                                    std::int64_t nowMs);
    ReceiverConfig config_;
    std::vector<ReceiverConfig> undoStack_;
    std::map<std::string, Universe> universes_;
    DiscoveryRegistry discovery_;
    ReceiverStats stats_;
    std::vector<ReceiveEvent> events_;
    // sACN discovery page assembly per CID
    struct DiscoveryAssembly {
        std::string name;
        Ipv4 ip{};
        std::uint8_t lastPage = 0;
        std::map<std::uint8_t, std::vector<std::uint16_t>> pages;
        std::int64_t updatedMs = 0;
    };
    std::map<std::string, DiscoveryAssembly> assemblies_;
    std::map<std::string, std::set<std::uint16_t>> knownSacnUniverses_;
};

} // namespace lumen::net2

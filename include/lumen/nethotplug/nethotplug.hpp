#pragma once
// S39.03 network adapter/node hot-plug & rediscovery (SIMULATED discovery).
// Injected Art-Net/sACN-style node announcements + virtual clock only.
// NO sockets, NO network I/O, NO Art-Net/sACN transmit, NO RDM, NO laser.
// Output-enable is always OFF and is never auto-enabled on (re)discovery.
#include <cstdint>
#include <deque>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::nethotplug {

enum class Protocol { ArtNet, Sacn };
enum class NodeState { Online, Stale, Expired };
enum class MatchKind { New, ByMac, ByIpAndName, Refresh };

enum class Error {
    None, InvalidIp, InvalidMac, InvalidName, InvalidUniverse,
    InvalidFirmware, InvalidProtocol, NonFinite, OutOfOrder,
    DuplicateIp, ConflictingIdentity, UnknownNode, MappingConflict,
    InvalidConfig, CapacityExceeded, BackoffActive
};
const char* toString(Error e) noexcept;
const char* toString(NodeState s) noexcept;
const char* toString(Protocol p) noexcept;

// Normalisation/validation helpers (pure, no I/O).
std::optional<std::string> normalizeMac(const std::string& mac);  // aa:bb:...
bool isValidIpv4(const std::string& ip);
std::string trim(const std::string& s);

struct Announcement {
    std::string ip;
    std::string mac;            // any common separator, any case
    std::string shortName;      // Art-Net style, <= 18 chars
    std::string longName;       // <= 64 chars, may be empty
    std::string firmware;       // non-empty, <= 32 chars
    std::vector<int> universes; // announced port universes
    Protocol protocol{Protocol::ArtNet};
};

struct Config {
    double announceTimeoutSec{10.0};   // silence -> Stale
    double staleGraceSec{5.0};         // Stale -> Expired (tombstone kept)
    double tombstoneRetentionSec{3600.0};  // Expired -> purged (mapping lost)
    double backoffBaseSec{1.0};        // rediscovery probe backoff
    double backoffMaxSec{30.0};
    double backoffMultiplier{2.0};
    std::size_t maxNodes{256};
    std::size_t maxUniversesPerNode{16};
    std::size_t eventRingCapacity{128};
};

struct Node {
    std::uint64_t id{};
    std::string ip, mac, shortName, longName, firmware;
    Protocol protocol{Protocol::ArtNet};
    NodeState state{NodeState::Online};
    std::vector<int> announcedUniverses;
    // announced universe -> logical universe; preserved across
    // stale/expired/rediscovery (incl. IP or MAC change via ip+name match).
    std::map<int, int> mapping;
    double firstSeen{}, lastSeen{}, staleSince{-1.0}, expiredAt{-1.0};
    std::uint64_t announceCount{};
    std::uint64_t rediscoveries{};
    std::uint64_t conflicts{};
    bool universeConflict{false};  // an announced universe is claimed elsewhere
    bool outputEnabled{false};     // safety: always false in demo/SIM
    int probeAttempts{};
    double nextProbeAt{-1.0};      // virtual time, -1 = not scheduled
};

enum class EventKind {
    Discovered, Refreshed, Rediscovered, IdentityUpdated, WentStale,
    Expired, Purged, DuplicateIp, ConflictingIdentity, UniverseConflict,
    MappingAssigned, MappingPreserved, ProbeDue, BackoffDeferred, ErrorEvent
};
const char* toString(EventKind k) noexcept;

struct Event {
    double at{};
    EventKind kind{EventKind::Discovered};
    std::uint64_t nodeId{};
    std::string detail;
};

// Registry diff produced by announce()/tick() (ids, deterministic order).
struct RegistryDiff {
    std::vector<std::uint64_t> added, updated, rediscovered;
    std::vector<std::uint64_t> wentStale, expired, purged, conflicts;
    std::vector<std::uint64_t> probesDue;
    bool empty() const {
        return added.empty() && updated.empty() && rediscovered.empty() &&
               wentStale.empty() && expired.empty() && purged.empty() &&
               conflicts.empty() && probesDue.empty();
    }
};

struct AnnounceResult {
    Error error{Error::None};
    std::uint64_t nodeId{};
    MatchKind match{MatchKind::New};
    RegistryDiff diff;
};

struct Diagnostics {
    std::size_t online{}, stale{}, expired{}, total{};
    std::uint64_t announces{}, accepted{}, rejected{}, errors{};
    std::uint64_t discovered{}, rediscoveredByMac{}, rediscoveredByIpName{};
    std::uint64_t expiries{}, purges{}, duplicateIp{}, identityConflicts{};
    std::uint64_t universeConflicts{}, probesDue{}, backoffDeferred{};
    std::uint64_t eventsDropped{};
    bool outputEnabled{false};  // always false (demo guard)
    Error lastError{Error::None};
};

class NodeRegistry {
public:
    explicit NodeRegistry(Config config = {});
    Error setConfig(const Config& config);
    const Config& config() const noexcept { return config_; }

    // Inject one simulated announcement at virtual time nowSec (monotonic).
    AnnounceResult announce(const Announcement& a, double nowSec);
    // Advance virtual clock: stale/expiry/purge transitions + probe schedule.
    Error tick(double nowSec, RegistryDiff& diff);
    // Manual rediscovery scan request, subject to global exponential backoff.
    // On success returns probe targets (expired/stale node ids) in `targets`.
    Error requestRediscovery(double nowSec, std::vector<std::uint64_t>& targets);
    double nextScanAllowedAt() const noexcept { return nextScanAt_; }
    int scanBackoffLevel() const noexcept { return scanLevel_; }

    // Universe mapping (logical 0..32767). Preserved across rediscovery.
    Error assignMapping(std::uint64_t nodeId, int announced, int logical);
    Error unassignMapping(std::uint64_t nodeId, int announced);
    std::optional<int> logicalFor(std::uint64_t nodeId, int announced) const;

    std::vector<Node> nodes() const;                 // sorted by id
    std::optional<Node> node(std::uint64_t id) const;
    std::optional<Node> findByMac(const std::string& mac) const;
    const std::deque<Event>& events() const noexcept { return events_; }
    Diagnostics diagnostics() const;
    double now() const noexcept { return now_; }
    Error lastError() const noexcept { return lastError_; }
    void clear();  // reset registry, clock, counters (config kept)

    // Pure snapshot diff (added/removed/changed ids) for UI/tests.
    static void diffSnapshots(const std::vector<Node>& before,
                              const std::vector<Node>& after,
                              std::vector<std::uint64_t>& added,
                              std::vector<std::uint64_t>& removed,
                              std::vector<std::uint64_t>& changed);

private:
    Error fail(Error e, double at, const std::string& detail);
    Error checkClock(double nowSec);
    void log(double at, EventKind kind, std::uint64_t id, std::string detail);
    Node* find(std::uint64_t id);
    const Node* find(std::uint64_t id) const;
    bool logicalTaken(int logical, std::uint64_t exceptId) const;
    void autoMap(Node& n, double at, RegistryDiff& diff);
    void refreshUniverseConflicts();

    Config config_{};
    std::vector<Node> nodes_;
    std::deque<Event> events_;
    std::uint64_t nextId_{1};
    double now_{0.0};
    bool haveClock_{false};
    double nextScanAt_{0.0};
    int scanLevel_{0};
    Diagnostics counters_{};  // cumulative fields; sizes recomputed on read
    Error lastError_{Error::None};
};

}  // namespace lumen::nethotplug

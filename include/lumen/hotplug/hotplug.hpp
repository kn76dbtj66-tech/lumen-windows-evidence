#pragma once
// S39.02 USB hot-plug detection & reconnect (no show interruption).
// SIMULATED virtual device bus only: enumeration snapshots are injected by
// the caller, time is a virtual clock. No real USB access, no libusb, no
// port opened, no DMX/RDM transmit ever. Output-enable is a modelled flag,
// default OFF, explicit-only, and NEVER auto-enabled on (re)connect; the
// demo/UI layer keeps it OFF. Physical output stays BLOCKED (SAFETY.md).
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::hotplug {

enum class Error {
    None = 0, InvalidConfig, InvalidDevice, DuplicateSerial, DuplicatePort,
    UnknownDevice, InvalidUniverse, UniverseConflict, InvalidTime,
    CapacityExceeded, NotConnected, InvalidPolicy, InvalidState
};
const char* toString(Error e);

enum class FailSafePolicy { HoldLastLook = 0, Blackout = 1 };
enum class SlotState { Empty, PendingAttach, Connected, PendingDetach, Lost, Failed };
const char* toString(SlotState s);
enum class EventType {
    AttachPending, Attached, DetachPending, Detached, Reconnected,
    ReconnectScheduled, ReconnectAttempt, ReconnectFailed, FlapSuppressed,
    FailSafeEngaged, FailSafeCleared, OutputEnableChanged, UniverseMapped,
    PolicyChanged, Quarantined
};
const char* toString(EventType t);

struct DeviceIdentity {
    std::uint16_t vid = 0, pid = 0;
    std::string serial;    // stable identity, preferred reconnect key
    std::string portPath;  // e.g. "1-2.1" (bus-port topology path)
    std::string product;
    bool operator==(const DeviceIdentity&) const = default;
};
struct EnumeratedDevice { DeviceIdentity id; };

struct Config {
    double attachDebounceSec = 0.30;   // stable-present time before attach
    double detachDebounceSec = 0.50;   // grace before loss is declared
    double reconnectBaseBackoffSec = 1.0;
    double reconnectMaxBackoffSec = 8.0;
    int maxReconnectAttempts = 5;
    double flapWindowSec = 5.0;
    int maxFlapsInWindow = 4;          // beyond: quarantine (longer debounce)
    std::size_t maxDevices = 16;
    std::size_t eventLogCapacity = 128;
    FailSafePolicy policy = FailSafePolicy::HoldLastLook;
};

struct Slot {
    DeviceIdentity id;                 // last known identity
    SlotState state = SlotState::Empty;
    std::vector<int> universes;        // preserved across reconnect
    bool outputEnabled = false;        // explicit only; never auto
    bool failSafeActive = false;
    std::string failSafeLook = "none"; // "hold-last-look" | "blackout" | "none"
    int reconnectAttempts = 0;
    double nextRetryAt = -1.0;
    double stateSince = 0.0;
    int flapCount = 0;
    double lastFlapAt = -1.0;
    bool quarantined = false;
    bool everConnected = false;
};

struct Event {
    double t = 0.0;
    EventType type = EventType::Attached;
    std::string serial, portPath, detail;
};

struct Counters {
    std::uint64_t snapshots = 0, attaches = 0, detaches = 0, reconnects = 0,
        flapsSuppressed = 0, failSafeEngagements = 0, reconnectAttempts = 0,
        reconnectFailures = 0, errors = 0, eventsDropped = 0;
};

class HotplugManager {
public:
    explicit HotplugManager(Config cfg = {});
    Error configure(const Config& cfg);
    const Config& config() const { return cfg_; }

    // Inject one enumeration snapshot of the virtual bus at virtual time now.
    Error ingestSnapshot(const std::vector<EnumeratedDevice>& snap, double now);
    // Advance virtual clock: debounce expiry + reconnect backoff attempts.
    Error tick(double now);

    // Pre-map universes by serial (preferred) or port path; creates a known
    // slot if absent so mapping survives before first plug / across replug.
    Error assignUniverses(const std::string& key, const std::vector<int>& universes);
    // Explicit operator action only. Requires Connected. Never called by
    // ingest/tick; reconnect always lands with outputEnabled == false.
    Error setOutputEnabled(const std::string& key, bool on);
    Error setPolicy(FailSafePolicy p);
    // Manual recovery from Failed (attempts reset; device must reappear).
    Error resetFailed(const std::string& key);

    const std::vector<Slot>& slots() const { return slots_; }
    const Slot* find(const std::string& key) const;  // by serial, else port
    std::size_t connectedCount() const;
    const std::vector<Event>& events() const { return events_; }  // ring, oldest first
    Counters counters() const { return counters_; }
    double now() const { return lastNow_; }

private:
    Error advance(double now);          // timers, using last snapshot presence
    void log(double t, EventType type, const Slot& s, std::string detail = {});
    Slot* matchSlot(const DeviceIdentity& id, bool& bySerial);
    bool presentInLast(const Slot& s) const;
    void declareLost(Slot& s, double now);
    void declareConnected(Slot& s, double now, bool reconnect);
    double attachDebounceFor(const Slot& s) const;
    Error fail(Error e) { ++counters_.errors; return e; }

    Config cfg_;
    std::vector<Slot> slots_;
    std::vector<EnumeratedDevice> lastSnap_;
    std::vector<Event> events_;
    Counters counters_;
    double lastNow_ = 0.0;
    bool haveTime_ = false;
};

}  // namespace lumen::hotplug

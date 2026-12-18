#pragma once
// LUMEN hal4 -- hot-plug registry diff + virtual loopback self-test
// (S39.02 USB hot-plug, S39.03 network hot-plug/rediscovery,
//  S39.25 loopback self-test & cable/line diagnostics).
//
// SAFETY (AGENTS.md S39 / SAFETY.md): virtual adapters ONLY. Enumeration
// snapshots describe USB/network devices (stable key, VID/PID or IP,
// endpoint), but every adapter created here is forced to
// hal::AdapterKind::VirtualDemo over an in-memory hal::MockTransport:
// no USB enumeration, no socket, no serial port, no physical TX, no RDM.
// Output enable defaults OFF, is never restored after a disconnect, and
// is only turned on by an explicit operator call (setOutputEnabled) or,
// for the loopback test on a virtual adapter, an explicit opt-in flag
// that restores OFF afterwards. Disconnect of an enabled adapter runs
// the hal fail-safe blackout (zero frame) before going dark.
// All timestamps are caller-supplied milliseconds; no wall clock is read.
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal/hal.hpp"

namespace lumen::hal4 {

enum class BusKind { Usb, Network, Virtual };
[[nodiscard]] const char* busKindName(BusKind b);

struct DesiredMapping {
    int logicalUniverse = 1;  // console universe, >= 1
    int address = 0;          // virtual slot on the adapter
    bool operator==(const DesiredMapping&) const = default;
};

// One device as an OS/network enumeration snapshot would report it.
// stableKey is identity across replug/rediscovery (USB serial-based key,
// network node UUID/MAC-based key): endpoint may change, key must not.
struct EnumeratedAdapter {
    std::string stableKey;
    BusKind bus = BusKind::Virtual;
    hal::AdapterKind claimedKind = hal::AdapterKind::VirtualDemo;  // display only
    std::string name;
    std::string endpoint;  // USB port path (COM3, /dev/ttyUSB0) or node IP
    std::string serial;
    std::uint16_t vid = 0, pid = 0;  // USB only
    int universeCount = 1;
    // Empty = keep whatever mappings the registry already has for this key
    // (patch survives unplug/replug). Non-empty = sync mappings to exactly
    // this set for this adapter.
    std::vector<DesiredMapping> desiredMappings;
    // Node/device replacement: move all universe mappings from this key to
    // the new adapter (only when the old key is absent/disconnected).
    std::string replacesKey;
};

struct HotPlugConfig {
    // A device missing from snapshots for less than this is treated as a
    // flap (enumeration glitch): it stays connected, no blackout. 0 =
    // removal is immediate (fail-safe blackout in the same call).
    std::int64_t removalGraceMs = 0;
    std::size_t maxAdapters = 64;
};

struct HotPlugDiff {
    bool accepted = false;  // false = snapshot rejected whole, no mutation
    std::vector<std::string> added;           // first time seen (output OFF)
    std::vector<std::string> reconnected;     // known key back (output OFF)
    std::vector<std::string> removed;         // gone (fail-safe blackout ran)
    std::vector<std::string> changed;         // same key, endpoint/name/etc.
    std::vector<std::string> unchanged;
    std::vector<std::string> pendingRemoval;  // missing, inside grace window
    std::vector<std::string> flapSuppressed;  // back inside grace, untouched
    std::vector<std::string> blackoutSentTo;  // zero frame verified in mock
    std::vector<std::string> remapped;        // "U<n> <old> -> <new> @<addr>"
    std::vector<int> universesAtRisk;  // had an enabled carrier, now none
    std::vector<std::string> issues;
    int mappingsApplied = 0;
    int mappingsRemoved = 0;
};

struct HotPlugDeviceState {
    std::string stableKey;
    BusKind bus = BusKind::Virtual;
    hal::AdapterKind claimedKind = hal::AdapterKind::VirtualDemo;
    std::string name, endpoint, serial;
    bool present = false;        // in the latest accepted snapshot
    bool connected = false;
    bool outputEnabled = false;  // virtual only; default OFF
    bool pendingRemoval = false;
    int reconnects = 0;
    int generation = 0;  // increments on every (re)plug
    std::int64_t lastSeenMs = -1;
    std::vector<DesiredMapping> mappings;
};

class HotPlugManager {
public:
    explicit HotPlugManager(HotPlugConfig config = {}) : config_(config) {}

    // Diff one enumeration snapshot against the registry and apply it
    // atomically: an invalid snapshot (empty/duplicate key, bad mapping,
    // over capacity) is rejected whole with issues, nothing mutates.
    // Surviving adapters are never disconnected or re-enabled by a diff,
    // so a show on other universes/adapters is not interrupted.
    HotPlugDiff applyEnumeration(const std::vector<EnumeratedAdapter>& snapshot,
                                 std::int64_t nowMs);
    // Expire grace-window removals without a new snapshot.
    HotPlugDiff tick(std::int64_t nowMs);

    // Explicit operator enable/disable (the only way output turns on).
    bool setOutputEnabled(const std::string& stableKey, bool on,
                          std::int64_t nowMs, std::string* error = nullptr);
    // Fan a logical universe out to mapped, enabled virtual adapters.
    int sendUniverse(int logicalUniverse, const hal::DmxFrame& frame,
                     std::int64_t nowMs);
    [[nodiscard]] int enabledCarriers(int logicalUniverse) const;

    [[nodiscard]] std::vector<HotPlugDeviceState> states() const;
    [[nodiscard]] std::optional<HotPlugDeviceState> state(
        const std::string& stableKey) const;
    [[nodiscard]] hal::AdapterRegistry& registry() { return registry_; }
    [[nodiscard]] const hal::MockTransport* transportFor(
        const std::string& stableKey) const;
    [[nodiscard]] std::string reportText() const;  // diagnostics export

private:
    struct Entry {
        EnumeratedAdapter last;  // latest enumeration data
        std::unique_ptr<hal::MockTransport> transport;
        bool present = false;
        std::optional<std::int64_t> missingSinceMs;
        int reconnects = 0;
        int generation = 0;
        std::int64_t lastSeenMs = -1;
    };
    void expireRemovals(std::int64_t nowMs, HotPlugDiff& diff);
    void removeEntry(const std::string& key, std::int64_t nowMs,
                     HotPlugDiff& diff);
    std::vector<int> atRiskUniverses(
        const std::map<int, int>& carriersBefore) const;
    std::map<int, int> carrierSnapshot() const;

    HotPlugConfig config_;
    hal::AdapterRegistry registry_;
    std::map<std::string, Entry> entries_;
};

// --- Virtual loopback self-test (S39.25) -----------------------------------
// Sends deterministic patterns through a virtual adapter and compares the
// driver's readback frame byte-exactly: proves encode -> transport ->
// readback integrity and detects stuck/flipped channels (the virtual
// analogue of cable/line faults). It never enables output implicitly:
// with output OFF and no explicit opt-in the verdict is Blocked.
enum class LoopbackVerdict { Pass, Fail, Blocked };
[[nodiscard]] const char* loopbackVerdictName(LoopbackVerdict v);

struct LoopbackOptions {
    // Operator explicitly allows turning the VIRTUAL adapter on for the
    // test; it is restored OFF (after a zero frame) when the test ends.
    bool explicitVirtualEnable = false;
    std::uint32_t seed = 0x4C554D45u;  // deterministic pseudo-random pattern
    std::int64_t frameIntervalMs = 25;
};

struct LoopbackPatternResult {
    std::string name;
    bool sent = false;
    int mismatchedBytes = 0;
    int firstMismatchChannel = -1;  // 0-based, -1 = none
};

struct LoopbackResult {
    LoopbackVerdict verdict = LoopbackVerdict::Blocked;
    std::string reason;  // stable code, e.g. "output-off", "mismatch"
    std::vector<LoopbackPatternResult> patterns;
    int framesSent = 0;
    int mismatchedBytes = 0;
    std::vector<int> stuckChannels;  // 0-based channels wrong in >=2 patterns
    bool blackoutVerified = false;   // final zero frame read back as zeros
    bool outputRestoredOff = false;  // true when test enabled it / it was off
    std::size_t transportActions = 0;
    std::size_t bytesRecorded = 0;
};

// faultHook (tests/diagnostics simulation only) may corrupt the readback
// copy to prove mismatch/stuck-channel detection; production passes none.
using LoopbackFaultHook =
    std::function<void(hal::DmxFrame& readback, int patternIndex)>;
[[nodiscard]] LoopbackResult runVirtualLoopbackSelfTest(
    HotPlugManager& manager, const std::string& stableKey, int address,
    std::int64_t nowMs, const LoopbackOptions& options = {},
    const LoopbackFaultHook& faultHook = {});

}  // namespace lumen::hal4

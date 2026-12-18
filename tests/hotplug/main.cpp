// S39.02 hotplug core tests: simulated virtual bus + virtual clock only.
// No USB, no libusb, no TX. Self-contained CHECK harness.
#include "lumen/hotplug/hotplug.hpp"
#include <cmath>
#include <cstdio>
#include <limits>
using namespace lumen::hotplug;
static int checks = 0, failures = 0;
#define CHECK(e) do { ++checks; if (!(e)) { ++failures; \
    std::printf("FAIL line %d: %s\n", __LINE__, #e); } } while (false)

static EnumeratedDevice dev(const char* serial, const char* port,
                            std::uint16_t vid = 0x0403, std::uint16_t pid = 0x6001) {
    return EnumeratedDevice{DeviceIdentity{vid, pid, serial, port, "SIM adapter"}};
}
static bool hasEvent(const HotplugManager& m, EventType t) {
    for (auto& e : m.events()) if (e.type == t) return true;
    return false;
}

int main() {
    // --- attach with debounce, output default OFF ---
    {
        HotplugManager m;
        CHECK(m.ingestSnapshot({dev("A", "1-2.1")}, 0.0) == Error::None);
        CHECK(m.connectedCount() == 0);  // still debouncing
        CHECK(m.find("A")->state == SlotState::PendingAttach);
        CHECK(m.tick(0.29) == Error::None);
        CHECK(m.connectedCount() == 0);
        CHECK(m.tick(0.30) == Error::None);
        CHECK(m.connectedCount() == 1);
        CHECK(m.find("A")->outputEnabled == false);  // default OFF
        CHECK(m.counters().attaches == 1);
        CHECK(hasEvent(m, EventType::Attached));
        // explicit enable (modelled flag) then loss forces OFF + hold-last-look
        CHECK(m.assignUniverses("A", {1, 2}) == Error::None);
        CHECK(m.setOutputEnabled("A", true) == Error::None);
        CHECK(m.find("A")->outputEnabled);
        CHECK(m.ingestSnapshot({}, 1.0) == Error::None);
        CHECK(m.find("A")->state == SlotState::PendingDetach);
        CHECK(m.tick(1.49) == Error::None);
        CHECK(m.find("A")->state == SlotState::PendingDetach);
        CHECK(m.tick(1.50) == Error::None);
        const Slot* a = m.find("A");
        CHECK(a->state == SlotState::Lost);
        CHECK(a->outputEnabled == false);
        CHECK(a->failSafeActive && a->failSafeLook == "hold-last-look");
        CHECK(m.counters().detaches == 1 && m.counters().failSafeEngagements == 1);
        CHECK(hasEvent(m, EventType::FailSafeEngaged));
        // enabling while lost is refused
        CHECK(m.setOutputEnabled("A", true) == Error::NotConnected);
        // reconnect by serial on a DIFFERENT port: mapping preserved, OFF
        CHECK(m.ingestSnapshot({dev("A", "1-4.2")}, 2.0) == Error::None);
        CHECK(m.tick(2.30) == Error::None);
        a = m.find("A");
        CHECK(a->state == SlotState::Connected);
        CHECK(a->id.portPath == "1-4.2");
        CHECK(a->universes.size() == 2 && a->universes[0] == 1 && a->universes[1] == 2);
        CHECK(a->outputEnabled == false);  // never auto-enabled on reconnect
        CHECK(!a->failSafeActive && a->failSafeLook == "none");
        CHECK(m.counters().reconnects == 1);
        CHECK(hasEvent(m, EventType::Reconnected));
        CHECK(hasEvent(m, EventType::FailSafeCleared));
    }
    // --- flap inside detach grace: no interruption, no fail-safe ---
    {
        HotplugManager m;
        m.ingestSnapshot({dev("B", "1-1")}, 0.0);
        m.tick(0.3);
        m.ingestSnapshot({}, 1.0);                    // dropout starts
        m.ingestSnapshot({dev("B", "1-1")}, 1.2);     // back inside grace
        CHECK(m.find("B")->state == SlotState::Connected);
        CHECK(m.counters().flapsSuppressed == 1);
        CHECK(m.counters().detaches == 0);
        CHECK(!m.find("B")->failSafeActive);
        m.tick(3.0);
        CHECK(m.find("B")->state == SlotState::Connected);
    }
    // --- flap before attach debounce: never attaches ---
    {
        HotplugManager m;
        m.ingestSnapshot({dev("C", "1-1")}, 0.0);
        m.ingestSnapshot({}, 0.1);
        CHECK(m.find("C") == nullptr);
        CHECK(m.counters().attaches == 0);
        CHECK(m.counters().flapsSuppressed == 1);
    }
    // --- blackout policy declared + policy switch updates active look ---
    {
        Config c; c.policy = FailSafePolicy::Blackout;
        HotplugManager m(c);
        m.ingestSnapshot({dev("D", "1-1")}, 0.0); m.tick(0.3);
        m.ingestSnapshot({}, 1.0); m.tick(1.5);
        CHECK(m.find("D")->failSafeLook == "blackout");
        CHECK(m.setPolicy(FailSafePolicy::HoldLastLook) == Error::None);
        CHECK(m.find("D")->failSafeLook == "hold-last-look");
        CHECK(hasEvent(m, EventType::PolicyChanged));
    }
    // --- reconnect backoff, max attempts, Failed, manual reset, revive ---
    {
        Config c; c.maxReconnectAttempts = 3;
        c.reconnectBaseBackoffSec = 1.0; c.reconnectMaxBackoffSec = 8.0;
        HotplugManager m(c);
        m.ingestSnapshot({dev("E", "1-1")}, 0.0); m.tick(0.3);
        m.assignUniverses("E", {7});
        m.ingestSnapshot({}, 1.0); m.tick(1.5);       // lost, retry at 2.5
        CHECK(m.find("E")->nextRetryAt == 2.5);
        m.tick(2.5);                                  // attempt 1, next +2
        CHECK(m.find("E")->reconnectAttempts == 1);
        CHECK(m.find("E")->nextRetryAt == 4.5);
        m.tick(4.5);                                  // attempt 2, next +4
        CHECK(m.find("E")->nextRetryAt == 8.5);
        m.tick(8.5);                                  // attempt 3 = max
        CHECK(m.find("E")->state == SlotState::Failed);
        CHECK(m.counters().reconnectAttempts == 3);
        CHECK(m.counters().reconnectFailures == 1);
        CHECK(m.find("E")->failSafeActive);           // fail-safe held
        CHECK(m.resetFailed("E") == Error::None);
        CHECK(m.find("E")->state == SlotState::Lost);
        CHECK(m.resetFailed("E") == Error::InvalidState);
        // device reappears: reconnects, mapping + OFF preserved
        m.ingestSnapshot({dev("E", "1-9")}, 9.0); m.tick(9.3);
        CHECK(m.find("E")->state == SlotState::Connected);
        CHECK(m.find("E")->universes.size() == 1 && m.find("E")->universes[0] == 7);
        CHECK(!m.find("E")->outputEnabled);
    }
    // --- reconnect by port when serial absent (vid/pid must match) ---
    {
        HotplugManager m;
        m.ingestSnapshot({dev("", "1-3")}, 0.0); m.tick(0.3);
        m.assignUniverses("1-3", {3});
        m.ingestSnapshot({}, 1.0); m.tick(1.5);
        m.ingestSnapshot({dev("", "1-3", 0x1234, 0x5678)}, 2.0);  // other device
        m.tick(2.3);
        CHECK(m.connectedCount() == 1);
        CHECK(m.counters().reconnects == 0);          // treated as new
        CHECK(m.slots().size() == 2);  // old slot kept, mapping not stolen
    }
    // --- pre-mapping before first plug survives attach + replug ---
    {
        HotplugManager m;
        CHECK(m.assignUniverses("F", {5, 6}) == Error::None);
        CHECK(m.find("F")->state == SlotState::Empty);
        m.ingestSnapshot({dev("F", "1-1")}, 0.0); m.tick(0.3);
        CHECK(m.find("F")->universes.size() == 2);
        m.ingestSnapshot({}, 1.0); m.tick(1.5);
        m.ingestSnapshot({dev("F", "2-1")}, 2.0); m.tick(2.3);
        CHECK(m.find("F")->universes.size() == 2);
        CHECK(m.counters().reconnects == 1);
    }
    // --- typed errors: duplicates, invalid device/time/universe/conflict ---
    {
        HotplugManager m;
        CHECK(m.ingestSnapshot({dev("G", "1-1"), dev("G", "1-2")}, 0.0) ==
              Error::DuplicateSerial);
        CHECK(m.ingestSnapshot({dev("G", "1-1"), dev("H", "1-1")}, 0.0) ==
              Error::DuplicatePort);
        CHECK(m.ingestSnapshot({dev("", "")}, 0.0) == Error::InvalidDevice);
        CHECK(m.ingestSnapshot({dev("G", "1-1", 0, 0)}, 0.0) == Error::InvalidDevice);
        CHECK(m.slots().empty());                     // rejected = no mutation
        CHECK(m.ingestSnapshot({dev("G", "1-1")}, 1.0) == Error::None);
        CHECK(m.tick(0.5) == Error::InvalidTime);     // clock never goes back
        CHECK(m.tick(std::numeric_limits<double>::quiet_NaN()) == Error::InvalidTime);
        CHECK(m.assignUniverses("G", {0}) == Error::InvalidUniverse);
        CHECK(m.assignUniverses("G", {32769}) == Error::InvalidUniverse);
        CHECK(m.assignUniverses("G", {4, 4}) == Error::InvalidUniverse);
        CHECK(m.assignUniverses("G", {4}) == Error::None);
        CHECK(m.assignUniverses("H", {4}) == Error::UniverseConflict);
        CHECK(m.setOutputEnabled("ZZZ", true) == Error::UnknownDevice);
        CHECK(m.counters().errors >= 8);
        Config bad; bad.maxReconnectAttempts = 0;
        CHECK(m.configure(bad) == Error::InvalidConfig);
        Config bad2; bad2.reconnectMaxBackoffSec = 0.5;  // < base
        CHECK(m.configure(bad2) == Error::InvalidConfig);
    }
    // --- capacity + event ring bound ---
    {
        Config c; c.maxDevices = 2; c.eventLogCapacity = 8;
        c.attachDebounceSec = 0; c.detachDebounceSec = 0;
        HotplugManager m(c);
        CHECK(m.ingestSnapshot({dev("I", "1-1"), dev("J", "1-2"), dev("K", "1-3")}, 0.0) ==
              Error::CapacityExceeded);
        CHECK(m.ingestSnapshot({dev("I", "1-1"), dev("J", "1-2")}, 0.0) == Error::None);
        CHECK(m.connectedCount() == 2);               // zero debounce settles
        for (int i = 1; i <= 6; ++i) {                // churn to overflow ring
            m.ingestSnapshot({}, i * 1.0);
            m.ingestSnapshot({dev("I", "1-1"), dev("J", "1-2")}, i * 1.0 + 0.5);
        }
        CHECK(m.events().size() <= 8);
        CHECK(m.counters().eventsDropped > 0);
        CHECK(m.counters().snapshots == 13);
    }
    // --- quarantine: repeated flapping lengthens attach debounce ---
    {
        Config c; c.maxFlapsInWindow = 2;
        HotplugManager m(c);
        double t = 0.0;
        for (int i = 0; i < 3; ++i) {                 // 3 pre-attach flaps
            m.ingestSnapshot({dev("L", "1-1")}, t);
            // keep slot alive via pre-mapping so flap count persists
            if (i == 0) m.assignUniverses("L", {9});
            m.ingestSnapshot({}, t + 0.1);
            t += 0.2;
        }
        CHECK(m.counters().flapsSuppressed == 3);
        CHECK(m.find("L")->quarantined);
        CHECK(hasEvent(m, EventType::Quarantined));
        m.ingestSnapshot({dev("L", "1-1")}, t);
        m.tick(t + 0.3);                              // normal debounce: not yet
        CHECK(m.find("L")->state == SlotState::PendingAttach);
        m.tick(t + 1.2);                              // x4 debounce: connected
        CHECK(m.find("L")->state == SlotState::Connected);
        CHECK(!m.find("L")->quarantined);
    }
    // --- two adapters independent: one lost, other keeps show running ---
    {
        HotplugManager m;
        m.ingestSnapshot({dev("M", "1-1"), dev("N", "1-2")}, 0.0); m.tick(0.3);
        m.assignUniverses("M", {1}); m.assignUniverses("N", {2});
        m.ingestSnapshot({dev("N", "1-2")}, 1.0); m.tick(1.5);
        CHECK(m.connectedCount() == 1);
        CHECK(m.find("N")->state == SlotState::Connected);
        CHECK(!m.find("N")->failSafeActive);
        CHECK(m.find("M")->failSafeActive);
    }
    std::printf("PASS %d/%d\n", checks - failures, checks);
    return failures ? 1 : 0;
}

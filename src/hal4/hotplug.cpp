// LUMEN hal4 hot-plug diff + virtual loopback self-test. See hotplug.hpp.
// Virtual adapters only: claimed USB/network identity is metadata; the
// driver is always VirtualDemo over MockTransport. No physical TX/RDM.
#include "lumen/hal4/hotplug.hpp"

#include <algorithm>
#include <set>
#include <sstream>

namespace lumen::hal4 {
namespace {

bool sameIdentity(const EnumeratedAdapter& a, const EnumeratedAdapter& b) {
    return a.bus == b.bus && a.claimedKind == b.claimedKind &&
           a.name == b.name && a.endpoint == b.endpoint &&
           a.serial == b.serial && a.vid == b.vid && a.pid == b.pid &&
           a.universeCount == b.universeCount;
}

hal::DeviceDescriptor virtualDescriptor(const EnumeratedAdapter& e) {
    hal::DeviceDescriptor d;
    d.id = e.stableKey;
    d.kind = hal::AdapterKind::VirtualDemo;  // forced: never a real driver
    d.name = e.name.empty() ? e.stableKey : e.name;
    d.manufacturer = "LUMEN virtual (hot-plug simulation)";
    d.vid = e.vid;
    d.pid = e.pid;
    d.serial = e.serial;
    d.portPath = e.bus == BusKind::Network ? "" : e.endpoint;
    d.ipAddress = e.bus == BusKind::Network ? e.endpoint : "";
    d.universeCount = std::max(1, e.universeCount);
    d.supportsRdm = false;  // no RDM, ever, in this layer
    return d;
}

bool lastActionAllZero(const hal::MockTransport& t) {
    if (t.actions().empty()) return false;
    const auto& a = t.actions().back();
    return a.kind == hal::OutgoingAction::Kind::Bytes && !a.data.empty() &&
           std::all_of(a.data.begin(), a.data.end(),
                       [](std::uint8_t v) { return v == 0; });
}

}  // namespace

const char* busKindName(BusKind b) {
    switch (b) {
        case BusKind::Usb: return "usb";
        case BusKind::Network: return "network";
        case BusKind::Virtual: return "virtual";
    }
    return "virtual";
}

const char* loopbackVerdictName(LoopbackVerdict v) {
    switch (v) {
        case LoopbackVerdict::Pass: return "pass";
        case LoopbackVerdict::Fail: return "fail";
        case LoopbackVerdict::Blocked: return "blocked";
    }
    return "blocked";
}

std::map<int, int> HotPlugManager::carrierSnapshot() const {
    std::map<int, int> out;
    for (const auto& m : registry_.mappings()) out[m.logicalUniverse] =
        enabledCarriers(m.logicalUniverse);
    return out;
}

std::vector<int> HotPlugManager::atRiskUniverses(
    const std::map<int, int>& before) const {
    std::vector<int> out;
    for (const auto& [u, carriers] : before)
        if (carriers > 0 && enabledCarriers(u) == 0) out.push_back(u);
    return out;
}

int HotPlugManager::enabledCarriers(int logicalUniverse) const {
    int n = 0;
    for (const auto& m : registry_.mappingsFor(logicalUniverse)) {
        const auto it = entries_.find(m.adapterId);
        if (it == entries_.end() || !it->second.present) continue;
        // const_cast: registry find() is non-const; read-only use here.
        auto* a = const_cast<hal::AdapterRegistry&>(registry_).find(m.adapterId);
        if (a && a->connected() && a->outputEnabled()) ++n;
    }
    return n;
}

void HotPlugManager::removeEntry(const std::string& key, std::int64_t nowMs,
                                 HotPlugDiff& diff) {
    Entry& e = entries_.at(key);
    auto* a = registry_.find(key);
    const bool wasEnabled = a && a->connected() && a->outputEnabled();
    const auto blackoutsBefore =
        a ? a->diagnostics().failSafeBlackouts : std::uint64_t{0};
    registry_.simulateUnplug(key, nowMs);  // fail-safe blackout + output OFF
    e.present = false;
    e.missingSinceMs.reset();
    diff.removed.push_back(key);
    if (wasEnabled && a &&
        a->diagnostics().failSafeBlackouts > blackoutsBefore &&
        e.transport && lastActionAllZero(*e.transport))
        diff.blackoutSentTo.push_back(key);
}

void HotPlugManager::expireRemovals(std::int64_t nowMs, HotPlugDiff& diff) {
    for (auto& [key, e] : entries_) {
        if (!e.present || !e.missingSinceMs) continue;
        if (nowMs - *e.missingSinceMs >= config_.removalGraceMs)
            removeEntry(key, nowMs, diff);
        else
            diff.pendingRemoval.push_back(key);
    }
}

HotPlugDiff HotPlugManager::tick(std::int64_t nowMs) {
    HotPlugDiff diff;
    diff.accepted = true;
    const auto before = carrierSnapshot();
    expireRemovals(nowMs, diff);
    diff.universesAtRisk = atRiskUniverses(before);
    return diff;
}

HotPlugDiff HotPlugManager::applyEnumeration(
    const std::vector<EnumeratedAdapter>& snapshot, std::int64_t nowMs) {
    HotPlugDiff diff;
    // --- validate whole snapshot first: reject atomically, no mutation ---
    if (snapshot.size() > config_.maxAdapters)
        diff.issues.push_back("snapshot exceeds maxAdapters");
    std::set<std::string> keys;
    for (const auto& e : snapshot) {
        if (e.stableKey.empty()) diff.issues.push_back("empty stableKey");
        else if (!keys.insert(e.stableKey).second)
            diff.issues.push_back("duplicate stableKey: " + e.stableKey);
        if (e.replacesKey == e.stableKey && !e.replacesKey.empty())
            diff.issues.push_back("adapter replaces itself: " + e.stableKey);
        if (e.universeCount < 1)
            diff.issues.push_back("universeCount < 1: " + e.stableKey);
        std::set<std::pair<int, int>> seen;
        for (const auto& m : e.desiredMappings) {
            if (m.logicalUniverse < 1 || m.address < 0)
                diff.issues.push_back("bad desired mapping: " + e.stableKey);
            if (!seen.insert({m.logicalUniverse, m.address}).second)
                diff.issues.push_back("duplicate desired mapping: " +
                                      e.stableKey);
        }
    }
    if (!diff.issues.empty()) return diff;  // accepted=false
    diff.accepted = true;
    const auto carriersBefore = carrierSnapshot();

    // --- additions / reconnects / changes (survivors untouched) ---
    for (const auto& e : snapshot) {
        auto it = entries_.find(e.stableKey);
        const bool known = it != entries_.end();
        if (!known) {
            Entry entry;
            entry.transport = std::make_unique<hal::MockTransport>();
            it = entries_.emplace(e.stableKey, std::move(entry)).first;
        }
        Entry& entry = it->second;
        const bool wasPresent = entry.present;
        const bool flap = wasPresent && entry.missingSinceMs.has_value();
        if (!wasPresent) {
            std::string err;
            auto* a = registry_.simulatePlug(virtualDescriptor(e),
                                             *entry.transport, nowMs, &err);
            if (!a) { diff.issues.push_back("plug failed: " + err); continue; }
            ++entry.generation;
            if (known) { ++entry.reconnects; diff.reconnected.push_back(e.stableKey); }
            else diff.added.push_back(e.stableKey);
            // Output is OFF here by construction; never auto-restored.
        } else if (flap) {
            diff.flapSuppressed.push_back(e.stableKey);
        } else if (!sameIdentity(entry.last, e)) {
            // Endpoint/name change (USB replug to another port, network
            // node rediscovered at a new IP): metadata only, the adapter
            // stays connected/enabled, mappings keep carrying the show.
            diff.changed.push_back(e.stableKey);
        } else {
            diff.unchanged.push_back(e.stableKey);
        }
        entry.present = true;
        entry.missingSinceMs.reset();
        entry.lastSeenMs = nowMs;
        entry.last = e;

        // --- universe remap from a replaced device ---
        if (!e.replacesKey.empty() && entries_.count(e.replacesKey)) {
            const bool oldGone = !keys.count(e.replacesKey) ||
                                 !entries_.at(e.replacesKey).present;
            if (!oldGone) {
                diff.issues.push_back("replacesKey still present, remap "
                                      "skipped: " + e.replacesKey);
            } else {
                std::vector<hal::UniverseMapping> move;
                for (const auto& m : registry_.mappings())
                    if (m.adapterId == e.replacesKey) move.push_back(m);
                for (const auto& m : move) {
                    registry_.removeMapping(m);
                    hal::UniverseMapping nm{m.logicalUniverse, e.stableKey,
                                            m.address};
                    std::string err;
                    if (registry_.addMapping(nm, &err)) {
                        diff.remapped.push_back(
                            "U" + std::to_string(m.logicalUniverse) + " " +
                            e.replacesKey + " -> " + e.stableKey + " @" +
                            std::to_string(m.address));
                        ++diff.mappingsApplied;
                    }
                }
            }
        }

        // --- desired mapping sync (empty = keep existing patch) ---
        if (!e.desiredMappings.empty()) {
            std::vector<hal::UniverseMapping> current;
            for (const auto& m : registry_.mappings())
                if (m.adapterId == e.stableKey) current.push_back(m);
            for (const auto& m : current) {
                const DesiredMapping dm{m.logicalUniverse, m.address};
                if (std::find(e.desiredMappings.begin(),
                              e.desiredMappings.end(), dm) ==
                    e.desiredMappings.end()) {
                    registry_.removeMapping(m);
                    ++diff.mappingsRemoved;
                }
            }
            for (const auto& dm : e.desiredMappings) {
                std::string err;
                if (registry_.addMapping(
                        {dm.logicalUniverse, e.stableKey, dm.address}, &err))
                    ++diff.mappingsApplied;
                // duplicate = already mapped, not an error
            }
        }
    }

    // --- removals (grace-aware; fail-safe blackout on expiry) ---
    for (auto& [key, entry] : entries_) {
        if (!entry.present || keys.count(key)) continue;
        if (!entry.missingSinceMs) entry.missingSinceMs = nowMs;
    }
    expireRemovals(nowMs, diff);

    diff.universesAtRisk = atRiskUniverses(carriersBefore);
    return diff;
}

bool HotPlugManager::setOutputEnabled(const std::string& stableKey, bool on,
                                      std::int64_t nowMs, std::string* error) {
    if (!entries_.count(stableKey)) {
        if (error) *error = "unknown adapter";
        return false;
    }
    return registry_.setOutputEnabled(stableKey, on, nowMs, error);
}

int HotPlugManager::sendUniverse(int logicalUniverse,
                                 const hal::DmxFrame& frame,
                                 std::int64_t nowMs) {
    registry_.tick(nowMs);  // output-loop heartbeat feeds the watchdog
    return registry_.sendUniverse(logicalUniverse, frame, nowMs);
}

const hal::MockTransport* HotPlugManager::transportFor(
    const std::string& stableKey) const {
    const auto it = entries_.find(stableKey);
    return it == entries_.end() ? nullptr : it->second.transport.get();
}

std::vector<HotPlugDeviceState> HotPlugManager::states() const {
    std::vector<HotPlugDeviceState> out;
    for (const auto& [key, e] : entries_) {
        HotPlugDeviceState s;
        s.stableKey = key;
        s.bus = e.last.bus;
        s.claimedKind = e.last.claimedKind;
        s.name = e.last.name;
        s.endpoint = e.last.endpoint;
        s.serial = e.last.serial;
        s.present = e.present;
        s.pendingRemoval = e.missingSinceMs.has_value();
        s.reconnects = e.reconnects;
        s.generation = e.generation;
        s.lastSeenMs = e.lastSeenMs;
        auto* a = const_cast<hal::AdapterRegistry&>(registry_).find(key);
        s.connected = a && a->connected();
        s.outputEnabled = a && a->outputEnabled();
        for (const auto& m : registry_.mappings())
            if (m.adapterId == key)
                s.mappings.push_back({m.logicalUniverse, m.address});
        out.push_back(std::move(s));
    }
    return out;
}

std::optional<HotPlugDeviceState> HotPlugManager::state(
    const std::string& stableKey) const {
    for (auto& s : states())
        if (s.stableKey == stableKey) return s;
    return std::nullopt;
}

std::string HotPlugManager::reportText() const {
    std::ostringstream os;
    os << "LUMEN hot-plug registry (virtual adapters only, output default "
          "OFF, no physical TX/RDM)\n";
    for (const auto& s : states()) {
        os << "- " << s.stableKey << " [" << busKindName(s.bus) << "/"
           << hal::adapterKindName(s.claimedKind) << "] " << s.endpoint
           << (s.present ? " present" : " absent")
           << (s.connected ? " connected" : " disconnected")
           << (s.outputEnabled ? " output=ON(virtual)" : " output=OFF")
           << " reconnects=" << s.reconnects
           << " generation=" << s.generation << " universes:";
        for (const auto& m : s.mappings)
            os << " U" << m.logicalUniverse << "@" << m.address;
        os << "\n";
    }
    return os.str();
}

// --- loopback ---------------------------------------------------------------
namespace {
std::vector<std::pair<std::string, hal::DmxFrame>> loopbackPatterns(
    std::uint32_t seed) {
    std::vector<std::pair<std::string, hal::DmxFrame>> out;
    hal::DmxFrame f{};
    f.fill(0);   out.emplace_back("all-zero", f);
    f.fill(255); out.emplace_back("all-255", f);
    for (int i = 0; i < 512; ++i) f[i] = std::uint8_t(i & 0xFF);
    out.emplace_back("ramp", f);
    for (int i = 0; i < 512; ++i) f[i] = (i % 2) ? 0x55 : 0xAA;
    out.emplace_back("checker-aa55", f);
    f.fill(0);
    for (int i = 0; i < 512; i += 64) f[i] = 255;  // walking markers
    out.emplace_back("walking-markers", f);
    std::uint32_t x = seed ? seed : 1;
    for (int i = 0; i < 512; ++i) {  // deterministic LCG
        x = x * 1664525u + 1013904223u;
        f[i] = std::uint8_t(x >> 24);
    }
    out.emplace_back("pseudo-random", f);
    f.fill(0);   out.emplace_back("final-blackout", f);
    return out;
}
}  // namespace

LoopbackResult runVirtualLoopbackSelfTest(HotPlugManager& manager,
                                          const std::string& stableKey,
                                          int address, std::int64_t nowMs,
                                          const LoopbackOptions& options,
                                          const LoopbackFaultHook& faultHook) {
    LoopbackResult r;
    auto& registry = manager.registry();
    hal::Adapter* a = registry.find(stableKey);
    const auto st = manager.state(stableKey);
    if (!a || !st || !st->present || !a->connected()) {
        r.reason = "adapter-not-connected";
        return r;
    }
    if (a->descriptor().kind != hal::AdapterKind::VirtualDemo) {
        r.reason = "not-virtual";  // never self-test a physical path here
        return r;
    }
    if (registry.guard().blackout() || registry.guard().grandMaster() < 1.0 ||
        registry.guard().watchdogLatched()) {
        r.reason = "safety-guard-active";  // patterns would be scaled/zeroed
        return r;
    }
    const bool wasEnabled = a->outputEnabled();
    if (!wasEnabled && !options.explicitVirtualEnable) {
        r.reason = "output-off";  // never enable implicitly
        r.outputRestoredOff = true;
        return r;
    }
    std::string err;
    if (!wasEnabled &&
        !manager.setOutputEnabled(stableKey, true, nowMs, &err)) {
        r.reason = "enable-failed: " + err;
        return r;
    }
    registry.guard().feedWatchdog(nowMs);

    auto* driver = dynamic_cast<hal::VirtualDemoDriver*>(&a->driver());
    std::map<int, int> badInPatterns;
    const auto patterns = loopbackPatterns(options.seed);
    for (std::size_t i = 0; i < patterns.size(); ++i) {
        const auto& [name, frame] = patterns[i];
        LoopbackPatternResult pr;
        pr.name = name;
        const std::int64_t at =
            nowMs + std::int64_t(i) * std::max<std::int64_t>(1, options.frameIntervalMs);
        registry.guard().feedWatchdog(at);
        pr.sent = a->sendUniverse(address, frame, at, &err) ==
                  hal::Adapter::SendResult::Sent;
        if (pr.sent) {
            ++r.framesSent;
            hal::DmxFrame readback{};
            bool have = false;
            if (driver) {
                const auto it = driver->lastFrames().find(address);
                if (it != driver->lastFrames().end()) {
                    readback = it->second;
                    have = true;
                }
            }
            if (have && faultHook) faultHook(readback, int(i));
            if (!have) {
                pr.mismatchedBytes = 512;
            } else {
                for (int ch = 0; ch < 512; ++ch)
                    if (readback[ch] != frame[ch]) {
                        ++pr.mismatchedBytes;
                        ++badInPatterns[ch];
                        if (pr.firstMismatchChannel < 0)
                            pr.firstMismatchChannel = ch;
                    }
            }
            if (name == "final-blackout")
                r.blackoutVerified = have && pr.mismatchedBytes == 0;
        }
        r.mismatchedBytes += pr.mismatchedBytes;
        r.patterns.push_back(pr);
    }
    for (const auto& [ch, n] : badInPatterns)
        if (n >= 2) r.stuckChannels.push_back(ch);

    if (!wasEnabled) {  // restore OFF (registry sends zero frame first)
        manager.setOutputEnabled(stableKey, false,
                                 nowMs + std::int64_t(patterns.size()) *
                                             std::max<std::int64_t>(1, options.frameIntervalMs),
                                 &err);
    }
    r.outputRestoredOff = !a->outputEnabled();
    if (const auto* t = manager.transportFor(stableKey)) {
        r.transportActions = t->actions().size();
        r.bytesRecorded = t->bytesSent();
    }
    const bool allSent = std::all_of(
        r.patterns.begin(), r.patterns.end(),
        [](const LoopbackPatternResult& p) { return p.sent; });
    if (allSent && r.mismatchedBytes == 0 && r.blackoutVerified) {
        r.verdict = LoopbackVerdict::Pass;
        r.reason = "ok";
    } else {
        r.verdict = LoopbackVerdict::Fail;
        r.reason = !allSent ? "send-failed" : "mismatch";
    }
    return r;
}

}  // namespace lumen::hal4

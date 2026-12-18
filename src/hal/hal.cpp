// LUMEN DMX adapter HAL implementation. See hal.hpp for the safety model:
// output default OFF, explicit per-adapter enable, grand master/blackout/
// watchdog gating, fail-safe blackout on disconnect, real transmit only
// behind LUMEN_HAL_ENABLE_REAL_TRANSMIT + explicit user confirmation.
#include "lumen/hal/hal.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

#ifdef LUMEN_HAL_ENABLE_REAL_TRANSMIT
#  ifdef _WIN32
#    include <winsock2.h>
#    include <ws2tcpip.h>
#  else
#    include <arpa/inet.h>
#    include <netinet/in.h>
#    include <sys/socket.h>
#    include <unistd.h>
#  endif
#endif

namespace lumen::hal {
namespace {
bool fail(std::string* e, const char* msg) { if (e) *e = msg; return false; }
std::string lowered(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
bool contains(const std::string& hay, const char* needle) {
    return hay.find(needle) != std::string::npos;
}
std::size_t actionBytes(const OutgoingAction& a) {
    return a.kind == OutgoingAction::Kind::UsbControl ? a.control.data.size() : a.data.size();
}
}  // namespace

const char* adapterKindName(AdapterKind k) {
    switch (k) {
        case AdapterKind::VirtualDemo: return "Virtual demo";
        case AdapterKind::EnttecOpen: return "Enttec Open DMX";
        case AdapterKind::EnttecPro: return "Enttec DMX USB Pro";
        case AdapterKind::EnttecProMk2: return "Enttec DMX USB Pro Mk2";
        case AdapterKind::Udmx: return "uDMX";
        case AdapterKind::GenericSerial: return "Generic serial DMX512";
        case AdapterKind::FtdiGeneric: return "FTDI generic DMX";
        case AdapterKind::ArtNet: return "Art-Net";
        case AdapterKind::Sacn: return "sACN (E1.31)";
    }
    return "unknown";
}

Identification identifyDevice(std::uint16_t vid, std::uint16_t pid,
                              const std::string& productString) {
    const std::string p = lowered(productString);
    if (vid == kUdmxVid && pid == kUdmxPid)
        return {AdapterKind::Udmx, 0.99, false, "uDMX VID/PID 16C0:05DC"};
    if (contains(p, "udmx"))
        return {AdapterKind::Udmx, 0.9, false, "product string names uDMX"};
    if (contains(p, "enttec")) {
        if (contains(p, "mk2") || contains(p, "mk ii"))
            return {AdapterKind::EnttecProMk2, 0.95, false, "Enttec Pro Mk2 product string"};
        if (contains(p, "pro"))
            return {AdapterKind::EnttecPro, 0.95, false, "Enttec DMX USB Pro product string"};
        if (contains(p, "open"))
            return {AdapterKind::EnttecOpen, 0.95, false, "Enttec Open DMX product string"};
        return {AdapterKind::EnttecPro, 0.6, true,
                "Enttec device, model unclear: confirm Open vs Pro"};
    }
    if (contains(p, "dmxking") || contains(p, "ultradmx"))
        return {AdapterKind::FtdiGeneric, 0.8, true,
                "FTDI-based DMX interface: confirm protocol (Open-style assumed)"};
    if (vid == kFtdiVid) {
        // Enttec Open/Pro, DMXKing and many clones all sit behind FTDI
        // VID/PID; the chip alone cannot tell them apart.
        return {AdapterKind::FtdiGeneric, 0.5, true,
                "FTDI serial device: could be Enttec Open/Pro or generic; user must confirm"};
    }
    if (vid != 0)
        return {AdapterKind::GenericSerial, 0.3, true,
                "unknown USB device: generic serial DMX512 candidate, user must confirm"};
    return {AdapterKind::VirtualDemo, 0.0, true, "no USB identity"};
}

// --- transports --------------------------------------------------------------
bool MockTransport::execute(const OutgoingAction& action) {
    if (failing_ || failNext_ > 0) {
        if (failNext_ > 0) --failNext_;
        error_ = "mock transport failure (injected)";
        return false;
    }
    actions_.push_back(action);
    return true;
}
std::size_t MockTransport::bytesSent() const {
    std::size_t n = 0;
    for (const auto& a : actions_) n += actionBytes(a);
    return n;
}

RealUdpTransport::~RealUdpTransport() {
#ifdef LUMEN_HAL_ENABLE_REAL_TRANSMIT
    if (socket_ >= 0) {
#  ifdef _WIN32
        closesocket(SOCKET(socket_));
#  else
        ::close(socket_);
#  endif
    }
#endif
}
bool RealUdpTransport::execute(const OutgoingAction& action) {
    if (action.kind != OutgoingAction::Kind::Udp) {
        error_ = "real UDP transport only carries UDP actions";
        return false;
    }
    if (!confirmed_) {
        error_ = "real transmit not confirmed by user";
        return false;
    }
#ifndef LUMEN_HAL_ENABLE_REAL_TRANSMIT
    error_ = "real transmit not compiled in (demo mode; "
             "LUMEN_HAL_ENABLE_REAL_TRANSMIT off)";
    return false;
#else
    if (socket_ < 0) {
#  ifdef _WIN32
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { error_ = "WSAStartup failed"; return false; }
#  endif
        const int s = int(::socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP));
        if (s < 0) { error_ = "UDP socket creation failed"; return false; }
        int yes = 1;
        ::setsockopt(s, SOL_SOCKET, SO_BROADCAST,
                     reinterpret_cast<const char*>(&yes), sizeof yes);
        socket_ = s;
    }
    sockaddr_in dest{};
    dest.sin_family = AF_INET;
    dest.sin_port = htons(action.destPort);
    const std::string ip = action.destAddress.empty() ? "255.255.255.255" : action.destAddress;
    if (::inet_pton(AF_INET, ip.c_str(), &dest.sin_addr) != 1) {
        error_ = "invalid destination IP: " + ip;
        return false;
    }
    const auto sent = ::sendto(socket_,
                               reinterpret_cast<const char*>(action.data.data()),
                               int(action.data.size()), 0,
                               reinterpret_cast<sockaddr*>(&dest), sizeof dest);
    if (sent != int(action.data.size())) { error_ = "UDP sendto failed"; return false; }
    return true;
#endif
}

// --- safety guard ------------------------------------------------------------
void SafetyGuard::setGrandMaster(double v01) {
    grandMaster_ = std::clamp(v01, 0.0, 1.0);
}
bool SafetyGuard::watchdogTripped(std::int64_t nowMs) const {
    if (tripped_) return true;
    if (!fed_) return true;  // never fed: output loop not running, stay dark
    return nowMs - lastFeedMs_ > watchdogTimeoutMs_;
}
DmxFrame SafetyGuard::apply(const DmxFrame& frame, std::int64_t nowMs) const {
    DmxFrame out{};
    if (blackout_ || watchdogTripped(nowMs)) return out;  // zeros
    for (int i = 0; i < kDmxChannels; ++i)
        out[i] = std::uint8_t(std::lround(frame[i] * grandMaster_));
    return out;
}

// --- drivers -----------------------------------------------------------------
bool IDriver::validateAddress(int address, const DeviceDescriptor& desc,
                              std::string* error) const {
    if (address < 0 || address >= std::max(1, desc.universeCount))
        return fail(error, "physical port index out of range for this adapter");
    return true;
}
std::optional<std::vector<OutgoingAction>> VirtualDemoDriver::encodeUniverse(
    int address, const DmxFrame& frame, std::string*) {
    last_[address] = frame;
    return std::vector<OutgoingAction>{OutgoingAction::bytes(Bytes(frame.begin(), frame.end()))};
}
std::optional<std::vector<OutgoingAction>> EnttecOpenDriver::encodeUniverse(
    int, const DmxFrame& frame, std::string* error) {
    if (!timing_.validate(error)) return std::nullopt;
    return std::vector<OutgoingAction>{
        OutgoingAction::lineBreak(timing_.breakUs, timing_.mabUs),
        OutgoingAction::bytes(enttecOpenFrame(frame))};
}
std::optional<std::vector<OutgoingAction>> EnttecProDriver::encodeUniverse(
    int, const DmxFrame& frame, std::string*) {
    // NOTE: Mk2 second-port selection needs widget configuration beyond the
    // classic label-6 message; untested on hardware, see report limits.
    return std::vector<OutgoingAction>{OutgoingAction::bytes(enttecProSendDmx(frame))};
}
std::optional<std::vector<OutgoingAction>> UdmxDriver::encodeUniverse(
    int, const DmxFrame& frame, std::string* error) {
    auto t = udmxSetChannelRange(0, std::span<const std::uint8_t>(frame.data(), frame.size()), error);
    if (!t) return std::nullopt;
    return std::vector<OutgoingAction>{OutgoingAction::usb(*t)};
}
std::optional<std::vector<OutgoingAction>> GenericSerialDriver::encodeUniverse(
    int, const DmxFrame& frame, std::string* error) {
    if (!timing_.validate(error)) return std::nullopt;
    return std::vector<OutgoingAction>{
        OutgoingAction::lineBreak(timing_.breakUs, timing_.mabUs),
        OutgoingAction::bytes(enttecOpenFrame(frame))};
}
bool ArtNetDriver::validateAddress(int address, const DeviceDescriptor&, std::string* error) const {
    if (address < 0 || address > 0x7FFF)
        return fail(error, "Art-Net Port-Address must be 0..32767");
    return true;
}
std::optional<std::vector<OutgoingAction>> ArtNetDriver::encodeUniverse(
    int address, const DmxFrame& frame, std::string* error) {
    ArtDmx p;
    sequence_ = sequence_ >= 255 ? 1 : std::uint8_t(sequence_ + 1);
    p.sequence = sequence_;
    p.portAddress = std::uint16_t(address);
    p.data.assign(frame.begin(), frame.end());
    auto bytes = artDmxEncode(p, error);
    if (!bytes) return std::nullopt;
    return std::vector<OutgoingAction>{OutgoingAction::udp(dest_, kArtNetPort, *bytes)};
}
bool SacnDriver::validateAddress(int address, const DeviceDescriptor&, std::string* error) const {
    if (address < 1 || address > 63999)
        return fail(error, "sACN universe must be 1..63999");
    return true;
}
std::optional<std::vector<OutgoingAction>> SacnDriver::encodeUniverse(
    int address, const DmxFrame& frame, std::string* error) {
    SacnData p;
    p.cid = cid_;
    p.sourceName = sourceName_;
    p.priority = priority_;
    p.syncAddress = syncAddress_;
    p.sequence = sequenceByUniverse_[address]++;
    p.options = syncAddress_ ? kSacnOptionForceSync : 0;
    p.universe = std::uint16_t(address);
    p.data.assign(frame.begin(), frame.end());
    auto bytes = sacnEncode(p, error);
    if (!bytes) return std::nullopt;
    const std::string dest = unicastDest_.empty() ? sacnMulticastAddress(p.universe) : unicastDest_;
    return std::vector<OutgoingAction>{OutgoingAction::udp(dest, kSacnPort, *bytes)};
}
std::optional<OutgoingAction> SacnDriver::encodeTerminated(int universe, std::string* error) {
    SacnData p;
    p.cid = cid_; p.sourceName = sourceName_; p.priority = priority_;
    p.sequence = sequenceByUniverse_[universe]++;
    p.options = kSacnOptionStreamTerminated;
    p.universe = std::uint16_t(universe);
    p.data.assign(kDmxChannels, 0);
    auto bytes = sacnEncode(p, error);
    if (!bytes) return std::nullopt;
    const std::string dest = unicastDest_.empty() ? sacnMulticastAddress(p.universe) : unicastDest_;
    return OutgoingAction::udp(dest, kSacnPort, *bytes);
}
std::optional<OutgoingAction> SacnDriver::encodeSync(std::string* error) {
    if (!syncAddress_) { fail(error, "no sACN sync address configured"); return std::nullopt; }
    SacnSync p;
    p.cid = cid_;
    p.sequence = sequenceByUniverse_[syncAddress_]++;
    p.syncAddress = syncAddress_;
    auto bytes = sacnSyncEncode(p, error);
    if (!bytes) return std::nullopt;
    return OutgoingAction::udp(sacnMulticastAddress(syncAddress_), kSacnPort, *bytes);
}
std::optional<OutgoingAction> SacnDriver::encodeDiscovery(
    const std::vector<std::uint16_t>& universes, std::string* error) {
    SacnDiscovery p;
    p.cid = cid_; p.sourceName = sourceName_; p.universes = universes;
    auto bytes = sacnDiscoveryEncode(p, error);
    if (!bytes) return std::nullopt;
    return OutgoingAction::udp(sacnMulticastAddress(kSacnDiscoveryUniverse), kSacnPort, *bytes);
}

// --- adapter -----------------------------------------------------------------
bool Adapter::setOutputEnabled(bool on, std::string* error) {
    if (on && !connected_) return fail(error, "cannot enable output on disconnected adapter");
    enabled_ = on;
    diag_.outputEnabled = on;
    return true;
}
bool Adapter::executeActions(const std::vector<OutgoingAction>& actions, std::int64_t nowMs) {
    for (const auto& a : actions) {
        if (!transport_.execute(a)) {
            ++diag_.transportErrors;
            diag_.lastError = transport_.error();
            // Dead transport: fail safe. Output forced OFF; reconnecting
            // must never resume output without a fresh explicit enable.
            connected_ = false;
            enabled_ = false;
            diag_.connected = false;
            diag_.outputEnabled = false;
            return false;
        }
        diag_.bytesSent += actionBytes(a);
    }
    diag_.lastFrameMs = nowMs;
    return true;
}
Adapter::SendResult Adapter::sendUniverse(int address, const DmxFrame& frame,
                                          std::int64_t nowMs, std::string* error) {
    if (!enabled_) { ++diag_.framesDroppedDisabled; fail(error, "output not enabled"); return SendResult::DroppedDisabled; }
    if (!connected_) { ++diag_.framesDroppedDisconnected; fail(error, "adapter disconnected"); return SendResult::DroppedDisconnected; }
    if (!guard_->outputAllowed(nowMs)) {
        ++diag_.framesDroppedWatchdog;
        fail(error, "watchdog tripped: fail-safe blackout");
        return SendResult::DroppedWatchdog;
    }
    if (!driver_->validateAddress(address, descriptor_, error)) return SendResult::InvalidAddress;
    auto actions = driver_->encodeUniverse(address, guard_->apply(frame, nowMs), error);
    if (!actions) return SendResult::InvalidAddress;
    if (!executeActions(*actions, nowMs)) { fail(error, diag_.lastError.c_str()); return SendResult::TransportError; }
    ++diag_.framesSent;
    return SendResult::Sent;
}
bool Adapter::sendBlackoutFrame(int address, std::int64_t nowMs) {
    if (!connected_ || !enabled_) return false;
    std::string err;
    if (!driver_->validateAddress(address, descriptor_, &err)) return false;
    auto actions = driver_->encodeUniverse(address, DmxFrame{}, &err);
    if (!actions) return false;
    if (!executeActions(*actions, nowMs)) return false;
    ++diag_.framesSent;
    return true;
}
void Adapter::disconnect(std::int64_t nowMs, const std::vector<int>& mappedAddresses) {
    if (connected_ && enabled_) {
        // Fail-safe blackout on disconnect: actively drive fixtures dark
        // before the link goes away, on every mapped address.
        const std::vector<int> addresses = mappedAddresses.empty()
            ? std::vector<int>{descriptor_.kind == AdapterKind::Sacn ? 1 : 0}
            : mappedAddresses;
        bool any = false;
        for (int a : addresses) any = sendBlackoutFrame(a, nowMs) || any;
        if (any) ++diag_.failSafeBlackouts;
    }
    connected_ = false;
    enabled_ = false;
    diag_.connected = false;
    diag_.outputEnabled = false;
}

DeviceDescriptor virtualDemoDescriptor() {
    DeviceDescriptor d;
    d.id = "virtual:demo";
    d.kind = AdapterKind::VirtualDemo;
    d.name = "Virtual demo adapter";
    d.manufacturer = "LUMEN";
    d.universeCount = 256;
    return d;
}
std::unique_ptr<Adapter> createAdapter(DeviceDescriptor descriptor, ITransport& transport) {
    std::unique_ptr<IDriver> driver;
    switch (descriptor.kind) {
        case AdapterKind::VirtualDemo: driver = std::make_unique<VirtualDemoDriver>(); break;
        case AdapterKind::EnttecOpen: driver = std::make_unique<EnttecOpenDriver>(); break;
        case AdapterKind::EnttecPro: driver = std::make_unique<EnttecProDriver>(false); break;
        case AdapterKind::EnttecProMk2: driver = std::make_unique<EnttecProDriver>(true); break;
        case AdapterKind::Udmx: driver = std::make_unique<UdmxDriver>(); break;
        case AdapterKind::GenericSerial: driver = std::make_unique<GenericSerialDriver>(); break;
        case AdapterKind::FtdiGeneric: driver = std::make_unique<GenericSerialDriver>(DmxSerialTiming{}, true); break;
        case AdapterKind::ArtNet: driver = std::make_unique<ArtNetDriver>(descriptor.ipAddress); break;
        case AdapterKind::Sacn: {
            std::array<std::uint8_t, 16> cid{};
            for (std::size_t i = 0; i < descriptor.id.size(); ++i)
                cid[i % 16] = std::uint8_t(cid[i % 16] * 31 + descriptor.id[i]);
            driver = std::make_unique<SacnDriver>(cid, "LUMEN", 100, descriptor.ipAddress);
            break;
        }
    }
    return std::make_unique<Adapter>(std::move(descriptor), std::move(driver), transport);
}

// --- registry ----------------------------------------------------------------
void AdapterRegistry::emit(HotPlugEvent e) {
    events_.push_back(e);
    for (auto& h : handlers_) h(e);
}
std::vector<HotPlugEvent> AdapterRegistry::pollEvents() {
    auto out = std::move(events_);
    events_.clear();
    return out;
}
bool AdapterRegistry::registerAdapter(std::unique_ptr<Adapter> adapter, std::string* error) {
    if (!adapter) return fail(error, "null adapter");
    const std::string id = adapter->descriptor().id;
    if (id.empty()) return fail(error, "adapter id empty");
    if (adapters_.count(id)) return fail(error, "adapter id already registered");
    adapter->attachGuard(&guard_);
    adapters_[id] = std::move(adapter);
    return true;
}
Adapter* AdapterRegistry::simulatePlug(DeviceDescriptor descriptor, ITransport& transport,
                                       std::int64_t nowMs, std::string* error) {
    const std::string id = descriptor.id;
    if (auto* existing = find(id)) {
        existing->connect();  // re-plug: connected again, output stays OFF
        emit({HotPlugEvent::Type::Plugged, id, nowMs, "reconnected, output OFF"});
        return existing;
    }
    auto adapter = createAdapter(std::move(descriptor), transport);
    Adapter* raw = adapter.get();
    if (!registerAdapter(std::move(adapter), error)) return nullptr;
    emit({HotPlugEvent::Type::Plugged, id, nowMs, "output OFF until explicit enable"});
    return raw;
}
std::vector<int> AdapterRegistry::mappedAddressesFor(const std::string& adapterId) const {
    std::vector<int> out;
    for (const auto& m : mappings_)
        if (m.adapterId == adapterId) out.push_back(m.address);
    return out;
}
bool AdapterRegistry::simulateUnplug(const std::string& adapterId, std::int64_t nowMs) {
    Adapter* a = find(adapterId);
    if (!a) return false;
    a->disconnect(nowMs, mappedAddressesFor(adapterId));  // fail-safe blackout
    emit({HotPlugEvent::Type::Unplugged, adapterId, nowMs, "fail-safe blackout, output OFF"});
    return true;
}
bool AdapterRegistry::removeAdapter(const std::string& adapterId, std::int64_t nowMs) {
    if (!simulateUnplug(adapterId, nowMs)) return false;
    mappings_.erase(std::remove_if(mappings_.begin(), mappings_.end(),
                                   [&](const UniverseMapping& m) { return m.adapterId == adapterId; }),
                    mappings_.end());
    adapters_.erase(adapterId);
    return true;
}
Adapter* AdapterRegistry::find(const std::string& adapterId) {
    auto it = adapters_.find(adapterId);
    return it == adapters_.end() ? nullptr : it->second.get();
}
std::vector<std::string> AdapterRegistry::adapterIds() const {
    std::vector<std::string> ids;
    for (const auto& [id, a] : adapters_) ids.push_back(id);
    return ids;
}
bool AdapterRegistry::setOutputEnabled(const std::string& adapterId, bool on,
                                       std::int64_t nowMs, std::string* error) {
    Adapter* a = find(adapterId);
    if (!a) return fail(error, "unknown adapter");
    if (!on && a->outputEnabled()) {
        // Going dark deliberately: zero frame first, then disable.
        for (int addr : mappedAddressesFor(adapterId)) a->sendBlackoutFrame(addr, nowMs);
    }
    if (!a->setOutputEnabled(on, error)) return false;
    emit({on ? HotPlugEvent::Type::OutputEnabled : HotPlugEvent::Type::OutputDisabled,
          adapterId, nowMs, on ? "explicit user enable" : "disabled by user"});
    return true;
}
bool AdapterRegistry::addMapping(UniverseMapping mapping, std::string* error) {
    if (mapping.logicalUniverse < 1) return fail(error, "logical universe must be >= 1");
    Adapter* a = find(mapping.adapterId);
    if (!a) return fail(error, "mapping to unknown adapter");
    if (!a->driver().validateAddress(mapping.address, a->descriptor(), error)) return false;
    for (const auto& m : mappings_)
        if (m == mapping) return fail(error, "duplicate universe mapping");
    mappings_.push_back(std::move(mapping));
    return true;
}
bool AdapterRegistry::removeMapping(const UniverseMapping& mapping) {
    auto it = std::find(mappings_.begin(), mappings_.end(), mapping);
    if (it == mappings_.end()) return false;
    mappings_.erase(it);
    return true;
}
std::vector<UniverseMapping> AdapterRegistry::mappingsFor(int logicalUniverse) const {
    std::vector<UniverseMapping> out;
    for (const auto& m : mappings_)
        if (m.logicalUniverse == logicalUniverse) out.push_back(m);
    return out;
}
bool AdapterRegistry::tick(std::int64_t nowMs) {
    if (!guard_.watchdogFed() && !guard_.watchdogLatched()) {
        guard_.feedWatchdog(nowMs);  // first heartbeat arms the watchdog
        return true;
    }
    if (!guard_.watchdogLatched() && guard_.watchdogTripped(nowMs) &&
        !watchdogTripAnnounced_) {
        guard_.latchWatchdogTrip();
        watchdogTripAnnounced_ = true;
        for (auto& [id, a] : adapters_)
            for (int addr : mappedAddressesFor(id)) a->sendBlackoutFrame(addr, nowMs);
        emit({HotPlugEvent::Type::WatchdogTripped, "", nowMs,
              "output loop stalled: fail-safe blackout latched"});
        return false;
    }
    if (guard_.watchdogLatched()) return false;
    watchdogTripAnnounced_ = false;
    guard_.feedWatchdog(nowMs);
    return true;
}
int AdapterRegistry::sendUniverse(int logicalUniverse, const DmxFrame& frame,
                                  std::int64_t nowMs) {
    int sent = 0;
    for (const auto& m : mappingsFor(logicalUniverse)) {
        Adapter* a = find(m.adapterId);
        if (!a) continue;
        const auto before = a->diagnostics().transportErrors;
        if (a->sendUniverse(m.address, frame, nowMs) == Adapter::SendResult::Sent) ++sent;
        if (a->diagnostics().transportErrors > before)
            emit({HotPlugEvent::Type::TransportError, m.adapterId, nowMs,
                  a->diagnostics().lastError});
    }
    return sent;
}
void AdapterRegistry::blackoutAll(std::int64_t nowMs) {
    guard_.setBlackout(true);
    for (auto& [id, a] : adapters_)
        for (int addr : mappedAddressesFor(id)) a->sendBlackoutFrame(addr, nowMs);
}
AdapterRegistry::AggregateDiagnostics AdapterRegistry::diagnostics() const {
    AggregateDiagnostics d;
    d.adapters = adapters_.size();
    d.blackout = guard_.blackout();
    d.watchdogLatched = guard_.watchdogLatched();
    d.grandMaster = guard_.grandMaster();
    for (const auto& [id, a] : adapters_) {
        const auto& ad = a->diagnostics();
        d.connected += ad.connected ? 1 : 0;
        d.outputEnabled += ad.outputEnabled ? 1 : 0;
        d.framesSent += ad.framesSent;
        d.framesDropped += ad.framesDroppedDisabled + ad.framesDroppedWatchdog +
                           ad.framesDroppedDisconnected;
        d.transportErrors += ad.transportErrors;
        d.failSafeBlackouts += ad.failSafeBlackouts;
    }
    return d;
}

}  // namespace lumen::hal

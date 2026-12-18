#pragma once
// LUMEN DMX adapter HAL: any-adapter hardware abstraction.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): virtual demo adapter is the default.
// Physical transmit is BLOCKED in default builds: the real UDP transport is
// compiled in only with LUMEN_HAL_ENABLE_REAL_TRANSMIT and additionally
// refuses to send unless constructed with explicit user confirmation.
// Every adapter starts with output DISABLED; enabling is an explicit
// per-adapter user action and is never restored implicitly after a
// disconnect/hot-unplug. Grand master, blackout, watchdog and fail-safe
// blackout on disconnect gate every frame (SafetyGuard).
//
// All drivers emit abstract OutgoingActions over an ITransport, so tests run
// entirely against in-memory mock transports: no hardware required.
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "lumen/hal/protocols.hpp"

namespace lumen::hal {

enum class AdapterKind {
    VirtualDemo,
    EnttecOpen,
    EnttecPro,
    EnttecProMk2,   // Pro message protocol, two ports (port in descriptor)
    Udmx,
    GenericSerial,
    FtdiGeneric,
    ArtNet,
    Sacn,
};
[[nodiscard]] const char* adapterKindName(AdapterKind k);

struct DeviceDescriptor {
    std::string id;                 // stable unique id, e.g. "enttec-pro:EN123456"
    AdapterKind kind = AdapterKind::VirtualDemo;
    std::string name;
    std::string manufacturer;
    std::uint16_t vid = 0;
    std::uint16_t pid = 0;
    std::string serial;
    std::string portPath;           // COM3 / /dev/ttyUSB0 / usb bus path
    std::string ipAddress;          // Art-Net / sACN unicast target ("" = broadcast/multicast)
    int universeCount = 1;          // physical ports on the device
    bool supportsRdm = false;
};

// Identify a USB device from VID/PID + product string. FTDI-based DMX
// interfaces share VID/PID, so those return requiresManualConfirm unless the
// product string names the device. Unknown devices still map to a generic
// serial candidate (any-adapter target) with manual confirmation required.
struct Identification {
    AdapterKind kind = AdapterKind::GenericSerial;
    double confidence = 0.0;        // 0..1
    bool requiresManualConfirm = true;
    std::string reason;
};
[[nodiscard]] Identification identifyDevice(std::uint16_t vid, std::uint16_t pid,
                                            const std::string& productString);

// ---------------------------------------------------------------------------
// Transport abstraction. Drivers produce actions; transports execute them.
// ---------------------------------------------------------------------------
struct OutgoingAction {
    enum class Kind { Bytes, Break, Udp, UsbControl } kind = Kind::Bytes;
    Bytes data;                     // Bytes / Udp payload
    int breakUs = 0;                // Break: line break duration
    int mabUs = 0;                  // Break: mark-after-break duration
    std::string destAddress;        // Udp destination ("" = broadcast)
    std::uint16_t destPort = 0;     // Udp destination port
    UsbControlTransfer control;     // UsbControl payload
    static OutgoingAction bytes(Bytes b) { OutgoingAction a; a.kind = Kind::Bytes; a.data = std::move(b); return a; }
    static OutgoingAction lineBreak(int breakUs, int mabUs) {
        OutgoingAction a; a.kind = Kind::Break; a.breakUs = breakUs; a.mabUs = mabUs; return a;
    }
    static OutgoingAction udp(std::string dest, std::uint16_t port, Bytes b) {
        OutgoingAction a; a.kind = Kind::Udp; a.destAddress = std::move(dest);
        a.destPort = port; a.data = std::move(b); return a;
    }
    static OutgoingAction usb(UsbControlTransfer c) {
        OutgoingAction a; a.kind = Kind::UsbControl; a.control = std::move(c); return a;
    }
};

class ITransport {
public:
    virtual ~ITransport() = default;
    // Execute one action. On false, error() describes why. A failed write is
    // treated by Adapter as a disconnect (fail-safe path).
    virtual bool execute(const OutgoingAction& action) = 0;
    [[nodiscard]] virtual std::string error() const { return {}; }
    [[nodiscard]] virtual bool isRealHardware() const { return false; }
};

// In-memory recording transport for tests and the virtual demo adapter.
class MockTransport : public ITransport {
public:
    bool execute(const OutgoingAction& action) override;
    [[nodiscard]] std::string error() const override { return error_; }
    void failNext(int count = 1) { failNext_ = count; }  // fault injection
    void setFailing(bool on) { failing_ = on; }
    [[nodiscard]] const std::vector<OutgoingAction>& actions() const { return actions_; }
    void clear() { actions_.clear(); }
    [[nodiscard]] std::size_t bytesSent() const;
private:
    std::vector<OutgoingAction> actions_;
    std::string error_;
    int failNext_ = 0;
    bool failing_ = false;
};

// Real UDP transport (Art-Net / sACN). Double-gated: compiled in only with
// LUMEN_HAL_ENABLE_REAL_TRANSMIT, and refuses unless the user explicitly
// confirmed real transmission at construction. Default build: always fails
// with a clear error, sends nothing.
class RealUdpTransport : public ITransport {
public:
    explicit RealUdpTransport(bool userConfirmedRealTransmit)
        : confirmed_(userConfirmedRealTransmit) {}
    ~RealUdpTransport() override;
    bool execute(const OutgoingAction& action) override;
    [[nodiscard]] std::string error() const override { return error_; }
    [[nodiscard]] bool isRealHardware() const override { return true; }
    [[nodiscard]] static constexpr bool compiledIn() {
#ifdef LUMEN_HAL_ENABLE_REAL_TRANSMIT
        return true;
#else
        return false;
#endif
    }
private:
    bool confirmed_ = false;
    std::string error_;
    int socket_ = -1;  // POSIX fd / Winsock SOCKET, opened lazily (guarded code)
};

// ---------------------------------------------------------------------------
// Safety guard: grand master + blackout + watchdog, applied to every frame.
// ---------------------------------------------------------------------------
class SafetyGuard {
public:
    void setGrandMaster(double v01);                 // clamped 0..1
    [[nodiscard]] double grandMaster() const { return grandMaster_; }
    void setBlackout(bool on) { blackout_ = on; }
    [[nodiscard]] bool blackout() const { return blackout_; }

    // Watchdog: the application must feed() from its output loop. If it
    // stops (hang/crash of the render path), output fails safe to blackout
    // and stays latched until an explicit resetWatchdog() by the operator.
    void setWatchdogTimeoutMs(std::int64_t ms) { watchdogTimeoutMs_ = ms; }
    [[nodiscard]] std::int64_t watchdogTimeoutMs() const { return watchdogTimeoutMs_; }
    void feedWatchdog(std::int64_t nowMs) { lastFeedMs_ = nowMs; fed_ = true; }
    [[nodiscard]] bool watchdogFed() const { return fed_; }
    [[nodiscard]] bool watchdogTripped(std::int64_t nowMs) const;
    void latchWatchdogTrip() { tripped_ = true; }
    [[nodiscard]] bool watchdogLatched() const { return tripped_; }
    void resetWatchdog(std::int64_t nowMs) { tripped_ = false; feedWatchdog(nowMs); }

    // True when frames may leave at all (blackout still sends zeros so
    // fixtures actively go dark instead of holding the last look).
    [[nodiscard]] bool outputAllowed(std::int64_t nowMs) const { return !watchdogTripped(nowMs); }
    // Apply grand master / blackout / watchdog to a frame.
    [[nodiscard]] DmxFrame apply(const DmxFrame& frame, std::int64_t nowMs) const;
private:
    double grandMaster_ = 1.0;
    bool blackout_ = false;
    std::int64_t watchdogTimeoutMs_ = 1000;
    std::int64_t lastFeedMs_ = 0;
    bool fed_ = false;
    bool tripped_ = false;
};

// ---------------------------------------------------------------------------
// Drivers: encode one universe frame into transport actions.
// `address` meaning per kind: USB/serial = physical port index,
// Art-Net = 15-bit Port-Address, sACN = universe 1..63999, virtual = slot.
// ---------------------------------------------------------------------------
class IDriver {
public:
    virtual ~IDriver() = default;
    [[nodiscard]] virtual AdapterKind kind() const = 0;
    [[nodiscard]] virtual bool validateAddress(int address, const DeviceDescriptor& desc,
                                               std::string* error) const;
    [[nodiscard]] virtual std::optional<std::vector<OutgoingAction>>
    encodeUniverse(int address, const DmxFrame& frame, std::string* error) = 0;
};

class VirtualDemoDriver : public IDriver {
public:
    [[nodiscard]] AdapterKind kind() const override { return AdapterKind::VirtualDemo; }
    [[nodiscard]] std::optional<std::vector<OutgoingAction>>
    encodeUniverse(int address, const DmxFrame& frame, std::string* error) override;
    [[nodiscard]] const std::map<int, DmxFrame>& lastFrames() const { return last_; }
private:
    std::map<int, DmxFrame> last_;
};

class EnttecOpenDriver : public IDriver {
public:
    explicit EnttecOpenDriver(DmxSerialTiming timing = {}, FtdiConfig ftdi = {})
        : timing_(timing), ftdi_(ftdi) {}
    [[nodiscard]] AdapterKind kind() const override { return AdapterKind::EnttecOpen; }
    [[nodiscard]] std::optional<std::vector<OutgoingAction>>
    encodeUniverse(int address, const DmxFrame& frame, std::string* error) override;
    [[nodiscard]] const FtdiConfig& ftdiConfig() const { return ftdi_; }
private:
    DmxSerialTiming timing_;
    FtdiConfig ftdi_;
};

class EnttecProDriver : public IDriver {
public:
    explicit EnttecProDriver(bool mk2 = false) : mk2_(mk2) {}
    [[nodiscard]] AdapterKind kind() const override {
        return mk2_ ? AdapterKind::EnttecProMk2 : AdapterKind::EnttecPro;
    }
    [[nodiscard]] std::optional<std::vector<OutgoingAction>>
    encodeUniverse(int address, const DmxFrame& frame, std::string* error) override;
    // RDM over the Pro widget (labels 7/11); caller gates on enable/safety.
    [[nodiscard]] OutgoingAction encodeRdm(std::span<const std::uint8_t> rdmPacket) const {
        return OutgoingAction::bytes(enttecProSendRdm(rdmPacket));
    }
    [[nodiscard]] OutgoingAction encodeRdmDiscovery(std::span<const std::uint8_t> rdmPacket) const {
        return OutgoingAction::bytes(enttecProSendRdmDiscovery(rdmPacket));
    }
private:
    bool mk2_;
};

class UdmxDriver : public IDriver {
public:
    [[nodiscard]] AdapterKind kind() const override { return AdapterKind::Udmx; }
    [[nodiscard]] std::optional<std::vector<OutgoingAction>>
    encodeUniverse(int address, const DmxFrame& frame, std::string* error) override;
};

class GenericSerialDriver : public IDriver {
public:
    explicit GenericSerialDriver(DmxSerialTiming timing = {}, bool ftdi = false)
        : timing_(timing), ftdi_(ftdi) {}
    [[nodiscard]] AdapterKind kind() const override {
        return ftdi_ ? AdapterKind::FtdiGeneric : AdapterKind::GenericSerial;
    }
    [[nodiscard]] std::optional<std::vector<OutgoingAction>>
    encodeUniverse(int address, const DmxFrame& frame, std::string* error) override;
    [[nodiscard]] const DmxSerialTiming& timing() const { return timing_; }
private:
    DmxSerialTiming timing_;
    bool ftdi_;
};

class ArtNetDriver : public IDriver {
public:
    explicit ArtNetDriver(std::string destAddress = "") : dest_(std::move(destAddress)) {}
    [[nodiscard]] AdapterKind kind() const override { return AdapterKind::ArtNet; }
    [[nodiscard]] bool validateAddress(int address, const DeviceDescriptor& desc,
                                       std::string* error) const override;
    [[nodiscard]] std::optional<std::vector<OutgoingAction>>
    encodeUniverse(int address, const DmxFrame& frame, std::string* error) override;
    [[nodiscard]] OutgoingAction encodePoll(const ArtPoll& p = {}) const {
        return OutgoingAction::udp(dest_, kArtNetPort, artPollEncode(p));
    }
    [[nodiscard]] OutgoingAction encodeSync() const {
        return OutgoingAction::udp(dest_, kArtNetPort, artSyncEncode());
    }
private:
    std::string dest_;
    std::uint8_t sequence_ = 0;  // rolling 1..255, 0 reserved = disabled
};

class SacnDriver : public IDriver {
public:
    SacnDriver(std::array<std::uint8_t, 16> cid, std::string sourceName,
               std::uint8_t priority = 100, std::string unicastDest = "")
        : cid_(cid), sourceName_(std::move(sourceName)), priority_(priority),
          unicastDest_(std::move(unicastDest)) {}
    [[nodiscard]] AdapterKind kind() const override { return AdapterKind::Sacn; }
    [[nodiscard]] bool validateAddress(int address, const DeviceDescriptor& desc,
                                       std::string* error) const override;
    [[nodiscard]] std::optional<std::vector<OutgoingAction>>
    encodeUniverse(int address, const DmxFrame& frame, std::string* error) override;
    void setPriority(std::uint8_t p) { priority_ = p > 200 ? 200 : p; }
    void setSyncAddress(std::uint16_t a) { syncAddress_ = a; }
    // Stream-terminated packet: sent on disable/disconnect so receivers
    // release this source instead of holding the last look.
    [[nodiscard]] std::optional<OutgoingAction> encodeTerminated(int universe, std::string* error);
    [[nodiscard]] std::optional<OutgoingAction> encodeSync(std::string* error);
    [[nodiscard]] std::optional<OutgoingAction> encodeDiscovery(
        const std::vector<std::uint16_t>& universes, std::string* error);
private:
    std::array<std::uint8_t, 16> cid_;
    std::string sourceName_;
    std::uint8_t priority_;
    std::string unicastDest_;
    std::uint16_t syncAddress_ = 0;
    std::map<int, std::uint8_t> sequenceByUniverse_;
};

// ---------------------------------------------------------------------------
// Adapter: descriptor + driver + transport + enable gate + diagnostics.
// ---------------------------------------------------------------------------
struct AdapterDiagnostics {
    bool connected = false;
    bool outputEnabled = false;
    std::uint64_t framesSent = 0;
    std::uint64_t framesDroppedDisabled = 0;   // enable gate held
    std::uint64_t framesDroppedWatchdog = 0;
    std::uint64_t framesDroppedDisconnected = 0;
    std::uint64_t bytesSent = 0;
    std::uint64_t transportErrors = 0;
    std::uint64_t failSafeBlackouts = 0;
    std::int64_t lastFrameMs = -1;
    std::string lastError;
};

class Adapter {
public:
    Adapter(DeviceDescriptor descriptor, std::unique_ptr<IDriver> driver, ITransport& transport)
        : descriptor_(std::move(descriptor)), driver_(std::move(driver)), transport_(transport) {
        diag_.connected = connected_;
    }
    Adapter(const Adapter&) = delete;
    Adapter& operator=(const Adapter&) = delete;

    [[nodiscard]] const DeviceDescriptor& descriptor() const { return descriptor_; }
    [[nodiscard]] IDriver& driver() { return *driver_; }
    [[nodiscard]] bool connected() const { return connected_; }
    [[nodiscard]] bool outputEnabled() const { return enabled_; }
    [[nodiscard]] const AdapterDiagnostics& diagnostics() const { return diag_; }
    [[nodiscard]] SafetyGuard& guard() { return *guard_; }
    void attachGuard(SafetyGuard* shared) { guard_ = shared ? shared : &ownGuard_; }

    // Hot-plug lifecycle. connect() never enables output.
    void connect() { connected_ = true; diag_.connected = true; }
    // Fail-safe: best-effort all-zero frame (when enabled), then disconnect
    // and force output OFF so a reconnect cannot resume output implicitly.
    void disconnect(std::int64_t nowMs, const std::vector<int>& mappedAddresses = {});
    // Explicit user enable. Fails when disconnected. Default is OFF.
    bool setOutputEnabled(bool on, std::string* error = nullptr);

    enum class SendResult { Sent, DroppedDisabled, DroppedDisconnected,
                            DroppedWatchdog, InvalidAddress, TransportError };
    SendResult sendUniverse(int address, const DmxFrame& frame, std::int64_t nowMs,
                            std::string* error = nullptr);
    // Unconditional zero frame through the driver (fail-safe/blackout path);
    // still requires connected + enabled, bypasses grand master only.
    bool sendBlackoutFrame(int address, std::int64_t nowMs);
private:
    bool executeActions(const std::vector<OutgoingAction>& actions, std::int64_t nowMs);
    DeviceDescriptor descriptor_;
    std::unique_ptr<IDriver> driver_;
    ITransport& transport_;
    SafetyGuard ownGuard_;
    SafetyGuard* guard_ = &ownGuard_;
    bool connected_ = true;
    bool enabled_ = false;   // DEFAULT OFF, always
    AdapterDiagnostics diag_;
};

// Factory: driver matching descriptor.kind. Art-Net/sACN use descriptor IP.
[[nodiscard]] std::unique_ptr<Adapter> createAdapter(DeviceDescriptor descriptor,
                                                     ITransport& transport);
[[nodiscard]] DeviceDescriptor virtualDemoDescriptor();

// ---------------------------------------------------------------------------
// Registry: adapters, hot-plug events, universe mapping, shared safety.
// ---------------------------------------------------------------------------
struct UniverseMapping {
    int logicalUniverse = 1;        // console universe, >= 1
    std::string adapterId;
    int address = 0;                // meaning per adapter kind (see IDriver)
    bool operator==(const UniverseMapping&) const = default;
};

struct HotPlugEvent {
    enum class Type { Plugged, Unplugged, OutputEnabled, OutputDisabled,
                      WatchdogTripped, TransportError } type;
    std::string adapterId;
    std::int64_t atMs = 0;
    std::string detail;
};

class AdapterRegistry {
public:
    using EventHandler = std::function<void(const HotPlugEvent&)>;
    void onEvent(EventHandler h) { handlers_.push_back(std::move(h)); }
    [[nodiscard]] std::vector<HotPlugEvent> pollEvents();  // drains the queue

    bool registerAdapter(std::unique_ptr<Adapter> adapter, std::string* error = nullptr);
    // Simulated/real hot-plug: create + register + event. Output stays OFF.
    Adapter* simulatePlug(DeviceDescriptor descriptor, ITransport& transport,
                          std::int64_t nowMs, std::string* error = nullptr);
    // Fail-safe disconnect + event; adapter stays registered for diagnostics.
    bool simulateUnplug(const std::string& adapterId, std::int64_t nowMs);
    bool removeAdapter(const std::string& adapterId, std::int64_t nowMs);

    [[nodiscard]] Adapter* find(const std::string& adapterId);
    [[nodiscard]] std::vector<std::string> adapterIds() const;
    [[nodiscard]] std::size_t adapterCount() const { return adapters_.size(); }

    // Explicit per-adapter enable (the only way output turns on).
    bool setOutputEnabled(const std::string& adapterId, bool on, std::int64_t nowMs,
                          std::string* error = nullptr);

    bool addMapping(UniverseMapping mapping, std::string* error = nullptr);
    bool removeMapping(const UniverseMapping& mapping);
    [[nodiscard]] const std::vector<UniverseMapping>& mappings() const { return mappings_; }
    [[nodiscard]] std::vector<UniverseMapping> mappingsFor(int logicalUniverse) const;

    [[nodiscard]] SafetyGuard& guard() { return guard_; }
    // Output loop heartbeat: feed watchdog; on trip, latch + blackout all
    // enabled adapters once + event. Returns false when watchdog tripped.
    bool tick(std::int64_t nowMs);
    // Fan one logical universe out to every mapped adapter.
    // Returns how many adapters actually sent.
    int sendUniverse(int logicalUniverse, const DmxFrame& frame, std::int64_t nowMs);
    // Instant blackout: latch guard blackout + zero frame to enabled adapters.
    void blackoutAll(std::int64_t nowMs);
    void clearBlackout() { guard_.setBlackout(false); }

    struct AggregateDiagnostics {
        std::size_t adapters = 0;
        std::size_t connected = 0;
        std::size_t outputEnabled = 0;
        std::uint64_t framesSent = 0;
        std::uint64_t framesDropped = 0;
        std::uint64_t transportErrors = 0;
        std::uint64_t failSafeBlackouts = 0;
        bool blackout = false;
        bool watchdogLatched = false;
        double grandMaster = 1.0;
    };
    [[nodiscard]] AggregateDiagnostics diagnostics() const;
private:
    void emit(HotPlugEvent e);
    std::vector<int> mappedAddressesFor(const std::string& adapterId) const;
    std::map<std::string, std::unique_ptr<Adapter>> adapters_;
    std::vector<UniverseMapping> mappings_;
    std::vector<HotPlugEvent> events_;
    std::vector<EventHandler> handlers_;
    SafetyGuard guard_;
    bool watchdogTripAnnounced_ = false;
};

}  // namespace lumen::hal

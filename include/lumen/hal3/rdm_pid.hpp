#pragma once
// LUMEN hal3 -- RDM PID model (ANSI E1.20 / E1.37-1), depth layer.
//
// hal::rdmEncode/Decode move packets; this module models what the PIDs
// mean: a catalog with command-class support, parameter-data shapes and
// value ranges, typed codecs for the common payloads, packet-vs-model
// validation with the NACK reason a responder should return, and a
// MockRdmDevice that answers GET/SET from an in-memory parameter store.
//
// SAFETY: model + mock only. No RDM packet is transmitted; the mock
// responder is a pure function from request packet to response packet.
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "lumen/hal/protocols.hpp"
#include "lumen/hal2/common.hpp"

namespace lumen::hal3 {

// Parameter-data value shape, for UI editors and validation.
enum class PidDataType {
    None,          // no parameter data (e.g. RECORD_SENSORS set)
    Bool,          // 1 byte 0/1
    UInt8, UInt16, UInt32,
    Int16,
    Label,         // ASCII, <= 32 bytes, no NUL padding on the wire
    Enum8,         // 1 byte from a small value set
    Struct,        // fixed multi-field layout (DEVICE_INFO, SENSOR_VALUE)
    PidList,       // list of uint16 PIDs (SUPPORTED_PARAMETERS)
    Opaque,        // manufacturer-specific / not modelled
};
[[nodiscard]] const char* pidDataTypeName(PidDataType t);

enum class PidRange {
    Discovery,          // 0x0001..0x000F
    Network,            // 0x0010..0x004F (E1.37-2 etc.)
    Core,               // 0x0050..0x00FF status/config
    DmxSetup,           // 0x0100..0x01FF slot/personality area
    Sensors,            // 0x0200..0x02FF
    PowerLamp,          // 0x0300..0x04FF
    Display,            // 0x0500..0x05FF
    Configuration,      // 0x0600..0x06FF
    Control,            // 0x1000..0x10FF identify/reset/preset
    ManufacturerSpecific,  // 0x8000..0xFFDF
    Reserved,           // everything else (ESTA reserved / future)
};
[[nodiscard]] PidRange pidRangeOf(std::uint16_t pid);
[[nodiscard]] const char* pidRangeName(PidRange r);

struct PidDescriptor {
    std::uint16_t pid = 0;
    std::string name;                  // "DMX_START_ADDRESS"
    bool getSupported = false;
    bool setSupported = false;
    bool discovery = false;            // DISC_* command class instead
    bool subDeviceAllowed = false;     // sub-device != 0 may address it
    bool broadcastSetAllowed = false;  // SET to broadcast UID is legal
    PidDataType dataType = PidDataType::Opaque;
    // Parameter-data lengths; -1 = variable / not modelled. For GET the
    // request is usually empty (or a selector byte) and the response
    // carries the value; for SET the request carries the value.
    int getRequestPd = 0;
    int getResponsePd = -1;
    int setRequestPd = -1;
    std::int64_t minValue = 0;         // numeric range when dataType is
    std::int64_t maxValue = 0;         //   Bool/UInt*/Enum8 and max > min
    std::string unit;                  // "hours", "address", "" ...
    std::string description;           // single line
};

[[nodiscard]] std::vector<PidDescriptor> rdmPidCatalog();
[[nodiscard]] std::optional<PidDescriptor> rdmPidDescriptor(std::uint16_t pid);
[[nodiscard]] std::optional<PidDescriptor> rdmPidByName(const std::string& name);

// NACK reasons (E1.20 Table A-17), the value in a NACK response PD.
enum class NackReason : std::uint16_t {
    UnknownPid = 0x0000,
    FormatError = 0x0001,
    HardwareFault = 0x0002,
    ProxyReject = 0x0003,
    WriteProtect = 0x0004,
    UnsupportedCommandClass = 0x0005,
    DataOutOfRange = 0x0006,
    BufferFull = 0x0007,
    PacketSizeUnsupported = 0x0008,
    SubDeviceOutOfRange = 0x0009,
    ProxyBufferFull = 0x000A,
};
[[nodiscard]] const char* nackReasonName(NackReason r);

// Validate a command packet against the PID model. Returns issues; when
// the packet should be NACKed, *nack (if given) receives the reason.
// Unknown manufacturer-specific PIDs are a warning, not an error: a
// controller may legitimately probe them. Response packets are checked
// for shape only (command class / PD length where modelled).
[[nodiscard]] std::vector<hal2::Issue> validateRdmPacket(
    const hal::RdmPacket& p, std::optional<NackReason>* nack = nullptr);

// --- typed payload codecs --------------------------------------------------
// All multi-byte fields big-endian on the wire (E1.20). Decoders return
// nullopt on wrong length / out-of-range instead of guessing.
struct RdmDeviceInfo {
    std::uint16_t protocolVersion = 0x0100;  // E1.20 version, e.g. 0x0100
    std::uint16_t deviceModelId = 0;
    std::uint16_t productCategory = 0;
    std::uint32_t softwareVersionId = 0;
    std::uint16_t dmxFootprint = 0;          // slots used; 0 = no DMX footprint
    std::uint8_t currentPersonality = 1;
    std::uint8_t personalityCount = 1;
    std::uint16_t dmxStartAddress = 1;       // 1..512, 0xFFFF = no address
    std::uint16_t subDeviceCount = 0;
    std::uint8_t sensorCount = 0;
    bool operator==(const RdmDeviceInfo&) const = default;
};
[[nodiscard]] hal::Bytes encodeDeviceInfo(const RdmDeviceInfo& info);
[[nodiscard]] std::optional<RdmDeviceInfo> decodeDeviceInfo(std::span<const std::uint8_t> pd);

struct RdmPersonality {
    std::uint8_t current = 1;
    std::uint8_t count = 1;
    bool operator==(const RdmPersonality&) const = default;
};
[[nodiscard]] hal::Bytes encodePersonality(const RdmPersonality& p);
[[nodiscard]] std::optional<RdmPersonality> decodePersonality(std::span<const std::uint8_t> pd);

[[nodiscard]] std::optional<hal::Bytes> encodeStartAddress(int address);  // 1..512
[[nodiscard]] std::optional<int> decodeStartAddress(std::span<const std::uint8_t> pd);
[[nodiscard]] hal::Bytes encodeBool(bool v);
[[nodiscard]] std::optional<bool> decodeBool(std::span<const std::uint8_t> pd);
[[nodiscard]] std::optional<hal::Bytes> encodeLabel(const std::string& label);  // <=32 ASCII
[[nodiscard]] std::optional<std::string> decodeLabel(std::span<const std::uint8_t> pd);
[[nodiscard]] hal::Bytes encodeSupportedParameters(std::span<const std::uint16_t> pids);
[[nodiscard]] std::optional<std::vector<std::uint16_t>> decodeSupportedParameters(
    std::span<const std::uint8_t> pd);

struct RdmSensorValue {
    std::uint8_t sensor = 0;
    std::int16_t present = 0;
    std::int16_t lowest = 0;
    std::int16_t highest = 0;
    std::int16_t recorded = 0;
    bool operator==(const RdmSensorValue&) const = default;
};
[[nodiscard]] hal::Bytes encodeSensorValue(const RdmSensorValue& v);
[[nodiscard]] std::optional<RdmSensorValue> decodeSensorValue(std::span<const std::uint8_t> pd);

struct RdmRealTimeClock {
    int year = 2026;                   // wire: uint16 year, then 6 bytes
    int month = 1, day = 1, hour = 0, minute = 0, second = 0;
    bool operator==(const RdmRealTimeClock&) const = default;
};
[[nodiscard]] std::optional<hal::Bytes> encodeRealTimeClock(const RdmRealTimeClock& c);
[[nodiscard]] std::optional<RdmRealTimeClock> decodeRealTimeClock(
    std::span<const std::uint8_t> pd);

// Generic numeric PD helpers for UInt8/16/32 PIDs (hours, cycles, ...).
[[nodiscard]] hal::Bytes encodeUInt(std::uint32_t v, int bytes);
[[nodiscard]] std::optional<std::uint32_t> decodeUInt(std::span<const std::uint8_t> pd);

// --- mock responder --------------------------------------------------------
// In-memory RDM device: identity + parameter store. handle() takes a
// request packet and returns the response packet (ACK with PD, or NACK
// with reason), or nullopt when a real device would stay silent
// (broadcast GET, packet addressed elsewhere, discovery handled by
// hal::RdmDiscovery instead). SETs mutate the store; IDENTIFY_DEVICE,
// DMX_START_ADDRESS, DEVICE_LABEL, personalities etc. round-trip.
class MockRdmDevice {
public:
    MockRdmDevice(hal::RdmUid uid, RdmDeviceInfo info);
    std::optional<hal::RdmPacket> handle(const hal::RdmPacket& request);

    void setLabel(std::string label) { label_ = std::move(label); }
    void setManufacturerLabel(std::string s) { manufacturerLabel_ = std::move(s); }
    void setModelDescription(std::string s) { modelDescription_ = std::move(s); }
    void setSoftwareVersionLabel(std::string s) { softwareLabel_ = std::move(s); }
    void setSensorValue(RdmSensorValue v) { sensor_ = v; }
    void setWriteProtected(bool on) { writeProtected_ = on; }

    [[nodiscard]] hal::RdmUid uid() const { return uid_; }
    [[nodiscard]] const RdmDeviceInfo& info() const { return info_; }
    [[nodiscard]] bool identify() const { return identify_; }
    [[nodiscard]] const std::string& label() const { return label_; }
    [[nodiscard]] std::vector<std::uint16_t> supportedPids() const;
    [[nodiscard]] std::uint64_t requestsHandled() const { return handled_; }
    [[nodiscard]] std::uint64_t nacksSent() const { return nacks_; }

private:
    hal::RdmUid uid_;
    RdmDeviceInfo info_;
    std::string label_ = "LUMEN mock fixture";
    std::string manufacturerLabel_ = "LUMEN";
    std::string modelDescription_ = "Mock RDM device";
    std::string softwareLabel_ = "mock 1.0";
    RdmSensorValue sensor_{};
    bool identify_ = false;
    bool writeProtected_ = false;
    std::uint32_t deviceHours_ = 0;
    std::uint32_t powerCycles_ = 1;
    std::uint64_t handled_ = 0;
    std::uint64_t nacks_ = 0;
};

}  // namespace lumen::hal3

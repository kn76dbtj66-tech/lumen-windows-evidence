// LUMEN hal3 -- RDM PID catalog, typed codecs, validation, mock responder.
// Model/mock only; no packet is transmitted.
#include "lumen/hal3/rdm_pid.hpp"

#include <algorithm>
#include <tuple>

namespace lumen::hal3 {
namespace {
using hal::RdmCommandClass;
using hal2::Issue;
using hal2::Severity;
Issue err(const char* code, std::string msg) { return {Severity::Error, code, std::move(msg), ""}; }
Issue warn(const char* code, std::string msg) { return {Severity::Warning, code, std::move(msg), ""}; }

void put16(hal::Bytes& b, std::uint16_t v) {
    b.push_back(std::uint8_t(v >> 8));
    b.push_back(std::uint8_t(v & 0xFF));
}
void put32(hal::Bytes& b, std::uint32_t v) {
    put16(b, std::uint16_t(v >> 16));
    put16(b, std::uint16_t(v & 0xFFFF));
}
std::uint16_t get16(std::span<const std::uint8_t> pd, std::size_t at) {
    return std::uint16_t((std::uint16_t(pd[at]) << 8) | pd[at + 1]);
}
std::uint32_t get32(std::span<const std::uint8_t> pd, std::size_t at) {
    return (std::uint32_t(get16(pd, at)) << 16) | get16(pd, at + 2);
}

PidDescriptor pid(std::uint16_t id, const char* name, bool get, bool set,
                  PidDataType type, int getRespPd, int setPd, const char* desc) {
    PidDescriptor d;
    d.pid = id;
    d.name = name;
    d.getSupported = get;
    d.setSupported = set;
    d.dataType = type;
    d.getResponsePd = getRespPd;
    d.setRequestPd = setPd;
    d.description = desc;
    return d;
}
}  // namespace

const char* pidDataTypeName(PidDataType t) {
    switch (t) {
        case PidDataType::None: return "none";
        case PidDataType::Bool: return "bool";
        case PidDataType::UInt8: return "uint8";
        case PidDataType::UInt16: return "uint16";
        case PidDataType::UInt32: return "uint32";
        case PidDataType::Int16: return "int16";
        case PidDataType::Label: return "label";
        case PidDataType::Enum8: return "enum8";
        case PidDataType::Struct: return "struct";
        case PidDataType::PidList: return "pid-list";
        case PidDataType::Opaque: return "opaque";
    }
    return "opaque";
}

PidRange pidRangeOf(std::uint16_t p) {
    if (p >= 0x8000 && p <= 0xFFDF) return PidRange::ManufacturerSpecific;
    if (p >= 0x0001 && p <= 0x000F) return PidRange::Discovery;
    if (p >= 0x0010 && p <= 0x004F) return PidRange::Network;
    if (p >= 0x0050 && p <= 0x00FF) return PidRange::Core;
    if (p >= 0x0100 && p <= 0x01FF) return PidRange::DmxSetup;
    if (p >= 0x0200 && p <= 0x02FF) return PidRange::Sensors;
    if (p >= 0x0300 && p <= 0x04FF) return PidRange::PowerLamp;
    if (p >= 0x0500 && p <= 0x05FF) return PidRange::Display;
    if (p >= 0x0600 && p <= 0x06FF) return PidRange::Configuration;
    if (p >= 0x1000 && p <= 0x10FF) return PidRange::Control;
    return PidRange::Reserved;
}

const char* pidRangeName(PidRange r) {
    switch (r) {
        case PidRange::Discovery: return "discovery";
        case PidRange::Network: return "network";
        case PidRange::Core: return "core";
        case PidRange::DmxSetup: return "dmx-setup";
        case PidRange::Sensors: return "sensors";
        case PidRange::PowerLamp: return "power-lamp";
        case PidRange::Display: return "display";
        case PidRange::Configuration: return "configuration";
        case PidRange::Control: return "control";
        case PidRange::ManufacturerSpecific: return "manufacturer-specific";
        case PidRange::Reserved: return "reserved";
    }
    return "reserved";
}

std::vector<PidDescriptor> rdmPidCatalog() {
    using T = PidDataType;
    std::vector<PidDescriptor> out;
    auto add = [&](PidDescriptor d) { out.push_back(std::move(d)); };

    // Discovery (DISC command class, broadcast-oriented).
    for (auto [id, name, pd, desc] : std::vector<std::tuple<std::uint16_t, const char*, int, const char*>>{
             {0x0001, "DISC_UNIQUE_BRANCH", 12, "Binary-search discovery over a UID range."},
             {0x0002, "DISC_MUTE", 0, "Mute a responder during discovery."},
             {0x0003, "DISC_UN_MUTE", 0, "Un-mute responders (broadcast allowed)."}}) {
        PidDescriptor d = pid(id, name, false, false, T::Opaque, -1, -1, desc);
        d.discovery = true;
        d.getRequestPd = pd;
        d.broadcastSetAllowed = (id == 0x0003);
        add(d);
    }

    // Core status / configuration (E1.20).
    add(pid(0x0050, "SUPPORTED_PARAMETERS", true, false, T::PidList, -1, -1,
            "PIDs the device supports beyond the mandatory set."));
    { auto d = pid(0x0051, "PARAMETER_DESCRIPTION", true, false, T::Struct, 20, -1,
                   "Self-description of one PID (selector: PID in request).");
      d.getRequestPd = 2; add(d); }
    add(pid(0x0060, "DEVICE_INFO", true, false, T::Struct, 19, -1,
            "Model, category, footprint, personality, start address, sensors."));
    add(pid(0x0070, "PRODUCT_DETAIL_ID_LIST", true, false, T::Opaque, -1, -1,
            "Product detail IDs describing the fixture type."));
    add(pid(0x0080, "DEVICE_MODEL_DESCRIPTION", true, false, T::Label, -1, -1,
            "Model name, up to 32 ASCII chars."));
    add(pid(0x0081, "MANUFACTURER_LABEL", true, false, T::Label, -1, -1,
            "Manufacturer name, up to 32 ASCII chars."));
    add(pid(0x0082, "DEVICE_LABEL", true, true, T::Label, -1, -1,
            "User-assigned device label, up to 32 ASCII chars."));
    { auto d = pid(0x0090, "FACTORY_DEFAULTS", true, true, T::Bool, 1, 0,
                   "GET: defaults in use? SET (empty PD): restore defaults.");
      d.broadcastSetAllowed = true; add(d); }
    add(pid(0x00A0, "LANGUAGE_CAPABILITIES", true, false, T::Opaque, -1, -1,
            "Supported language codes (pairs of ASCII)."));
    add(pid(0x00A1, "LANGUAGE", true, true, T::Opaque, 2, 2, "Active language code."));
    add(pid(0x00C0, "SOFTWARE_VERSION_LABEL", true, false, T::Label, -1, -1,
            "Firmware version as text."));
    add(pid(0x00C1, "BOOT_SOFTWARE_VERSION_ID", true, false, T::UInt32, 4, -1,
            "Bootloader version ID."));
    add(pid(0x00C2, "BOOT_SOFTWARE_VERSION_LABEL", true, false, T::Label, -1, -1,
            "Bootloader version as text."));
    { auto d = pid(0x00E0, "DMX_PERSONALITY", true, true, T::Struct, 2, 1,
                   "GET: current + count. SET: personality number.");
      d.minValue = 1; d.maxValue = 255; add(d); }
    { auto d = pid(0x00E1, "DMX_PERSONALITY_DESCRIPTION", true, false, T::Struct, -1, -1,
                   "Footprint + name for one personality (selector byte).");
      d.getRequestPd = 1; add(d); }
    { auto d = pid(0x00F0, "DMX_START_ADDRESS", true, true, T::UInt16, 2, 2,
                   "DMX start address 1..512 (0xFFFF = none).");
      d.minValue = 1; d.maxValue = 512; d.unit = "address";
      d.broadcastSetAllowed = true; add(d); }

    // DMX slot setup.
    add(pid(0x0120, "SLOT_INFO", true, false, T::Opaque, -1, -1,
            "Per-slot type/category list for the active personality."));
    { auto d = pid(0x0121, "SLOT_DESCRIPTION", true, false, T::Struct, -1, -1,
                   "Name of one slot (selector: slot offset).");
      d.getRequestPd = 2; add(d); }
    add(pid(0x0122, "DEFAULT_SLOT_VALUE", true, false, T::Opaque, -1, -1,
            "Default value per slot for the active personality."));

    // Sensors.
    { auto d = pid(0x0200, "SENSOR_DEFINITION", true, false, T::Struct, -1, -1,
                   "Type/unit/range of one sensor (selector byte).");
      d.getRequestPd = 1; d.subDeviceAllowed = true; add(d); }
    { auto d = pid(0x0201, "SENSOR_VALUE", true, true, T::Struct, 9, 1,
                   "Present/lowest/highest/recorded; SET resets extremes.");
      d.getRequestPd = 1; d.subDeviceAllowed = true; add(d); }
    { auto d = pid(0x0202, "RECORD_SENSORS", false, true, T::None, -1, 0,
                   "Record current sensor values.");
      d.subDeviceAllowed = true; d.broadcastSetAllowed = true; add(d); }

    // Power / lamp.
    auto hours = [&](std::uint16_t id, const char* name, bool set, const char* desc) {
        auto d = pid(id, name, true, set, T::UInt32, 4, set ? 4 : -1, desc);
        d.unit = "hours";
        add(d);
    };
    hours(0x0400, "DEVICE_HOURS", true, "Total powered hours.");
    hours(0x0401, "LAMP_HOURS", true, "Lamp-on hours.");
    { auto d = pid(0x0402, "LAMP_STRIKES", true, true, T::UInt32, 4, 4, "Lamp strike count.");
      d.unit = "strikes"; add(d); }
    { auto d = pid(0x0403, "LAMP_STATE", true, true, T::Enum8, 1, 1,
                   "0=off 1=on 2=strike 3=standby (device-dependent).");
      d.minValue = 0; d.maxValue = 3; add(d); }
    { auto d = pid(0x0404, "LAMP_ON_MODE", true, true, T::Enum8, 1, 1,
                   "Lamp strike behaviour at power-up.");
      d.minValue = 0; d.maxValue = 3; add(d); }
    { auto d = pid(0x0405, "DEVICE_POWER_CYCLES", true, true, T::UInt32, 4, 4,
                   "Power cycle count.");
      d.unit = "cycles"; add(d); }

    // Display.
    { auto d = pid(0x0500, "DISPLAY_INVERT", true, true, T::Enum8, 1, 1,
                   "0=normal 1=inverted 2=auto.");
      d.minValue = 0; d.maxValue = 2; add(d); }
    { auto d = pid(0x0501, "DISPLAY_LEVEL", true, true, T::UInt8, 1, 1,
                   "Display brightness 0..255.");
      d.minValue = 0; d.maxValue = 255; add(d); }

    // Configuration.
    auto invert = [&](std::uint16_t id, const char* name, const char* desc) {
        add(pid(id, name, true, true, T::Bool, 1, 1, desc));
    };
    invert(0x0600, "PAN_INVERT", "Invert pan direction.");
    invert(0x0601, "TILT_INVERT", "Invert tilt direction.");
    invert(0x0602, "PAN_TILT_SWAP", "Swap pan/tilt axes.");
    add(pid(0x0603, "REAL_TIME_CLOCK", true, true, T::Struct, 7, 7,
            "Year (uint16) + month/day/hour/minute/second."));

    // Control.
    { auto d = pid(0x1000, "IDENTIFY_DEVICE", true, true, T::Bool, 1, 1,
                   "Blink/flash the fixture for identification.");
      d.broadcastSetAllowed = true; add(d); }
    { auto d = pid(0x1001, "RESET_DEVICE", false, true, T::Enum8, -1, 1,
                   "1=warm reset, 0xFF=cold reset.");
      d.broadcastSetAllowed = true; add(d); }
    { auto d = pid(0x1010, "POWER_STATE", true, true, T::Enum8, 1, 1,
                   "E1.37-1 power state (full/low/standby/off).");
      d.minValue = 0; d.maxValue = 4; add(d); }
    { auto d = pid(0x1020, "PERFORM_SELFTEST", true, true, T::Enum8, 1, 1,
                   "Run a built-in self test.");
      d.subDeviceAllowed = true; add(d); }
    { auto d = pid(0x1021, "SELF_TEST_DESCRIPTION", true, false, T::Struct, -1, -1,
                   "Name of one self test (selector byte).");
      d.getRequestPd = 1; d.subDeviceAllowed = true; add(d); }
    { auto d = pid(0x1030, "CAPTURE_PRESET", false, true, T::Struct, -1, 3,
                   "Capture current look into a preset slot.");
      d.subDeviceAllowed = true; add(d); }
    { auto d = pid(0x1031, "PRESET_PLAYBACK", true, true, T::Struct, 3, 3,
                   "Play back a captured preset.");
      d.subDeviceAllowed = true; add(d); }
    { auto d = pid(0x1040, "IDENTIFY_MODE", true, true, T::Enum8, 1, 1,
                   "E1.37-1 identify mode (quiet/loud).");
      d.minValue = 0; d.maxValue = 1; add(d); }

    std::sort(out.begin(), out.end(),
              [](const PidDescriptor& a, const PidDescriptor& b) { return a.pid < b.pid; });
    return out;
}

std::optional<PidDescriptor> rdmPidDescriptor(std::uint16_t p) {
    for (const auto& d : rdmPidCatalog())
        if (d.pid == p) return d;
    return std::nullopt;
}

std::optional<PidDescriptor> rdmPidByName(const std::string& name) {
    const std::string wanted = hal2::toLower(hal2::trim(name));
    for (const auto& d : rdmPidCatalog())
        if (hal2::toLower(d.name) == wanted) return d;
    return std::nullopt;
}

const char* nackReasonName(NackReason r) {
    switch (r) {
        case NackReason::UnknownPid: return "unknown-pid";
        case NackReason::FormatError: return "format-error";
        case NackReason::HardwareFault: return "hardware-fault";
        case NackReason::ProxyReject: return "proxy-reject";
        case NackReason::WriteProtect: return "write-protect";
        case NackReason::UnsupportedCommandClass: return "unsupported-command-class";
        case NackReason::DataOutOfRange: return "data-out-of-range";
        case NackReason::BufferFull: return "buffer-full";
        case NackReason::PacketSizeUnsupported: return "packet-size-unsupported";
        case NackReason::SubDeviceOutOfRange: return "sub-device-out-of-range";
        case NackReason::ProxyBufferFull: return "proxy-buffer-full";
    }
    return "unknown-pid";
}

std::vector<hal2::Issue> validateRdmPacket(const hal::RdmPacket& p,
                                           std::optional<NackReason>* nack) {
    std::vector<Issue> issues;
    auto fail = [&](const char* code, std::string msg, NackReason reason) {
        issues.push_back(err(code, std::move(msg)));
        if (nack && !nack->has_value()) *nack = reason;
    };
    if (p.parameterData.size() > 231)
        fail("rdm-pd-size", "parameter data exceeds 231 bytes",
             NackReason::PacketSizeUnsupported);

    const bool isCommand = p.commandClass == RdmCommandClass::GetCommand ||
                           p.commandClass == RdmCommandClass::SetCommand ||
                           p.commandClass == RdmCommandClass::DiscoveryCommand;
    const auto desc = rdmPidDescriptor(p.pid);
    if (!desc) {
        if (pidRangeOf(p.pid) == PidRange::ManufacturerSpecific) {
            issues.push_back(warn("rdm-manufacturer-pid",
                                  "manufacturer-specific PID not in catalog"));
        } else if (isCommand) {
            fail("rdm-unknown-pid", "PID not in E1.20/E1.37 catalog", NackReason::UnknownPid);
        } else {
            issues.push_back(warn("rdm-unknown-pid", "response for unknown PID"));
        }
        return issues;
    }

    if (desc->discovery) {
        if (p.commandClass != RdmCommandClass::DiscoveryCommand &&
            p.commandClass != RdmCommandClass::DiscoveryResponse)
            fail("rdm-command-class", desc->name + " uses the discovery command class",
                 NackReason::UnsupportedCommandClass);
        if (p.commandClass == RdmCommandClass::DiscoveryCommand &&
            int(p.parameterData.size()) != desc->getRequestPd)
            fail("rdm-pd-size", desc->name + " PD must be " +
                                    std::to_string(desc->getRequestPd) + " bytes",
                 NackReason::FormatError);
        return issues;
    }

    switch (p.commandClass) {
        case RdmCommandClass::GetCommand:
            if (!desc->getSupported)
                fail("rdm-command-class", desc->name + " does not support GET",
                     NackReason::UnsupportedCommandClass);
            if (int(p.parameterData.size()) != desc->getRequestPd)
                fail("rdm-pd-size", desc->name + " GET request PD must be " +
                                        std::to_string(desc->getRequestPd) + " bytes",
                     NackReason::FormatError);
            if (p.destination.isBroadcast())
                issues.push_back(warn("rdm-broadcast-get",
                                      "broadcast GET: responders must stay silent"));
            break;
        case RdmCommandClass::SetCommand: {
            if (!desc->setSupported)
                fail("rdm-command-class", desc->name + " does not support SET",
                     NackReason::UnsupportedCommandClass);
            if (desc->setRequestPd >= 0 && int(p.parameterData.size()) != desc->setRequestPd)
                fail("rdm-pd-size", desc->name + " SET PD must be " +
                                        std::to_string(desc->setRequestPd) + " bytes",
                     NackReason::FormatError);
            if (desc->dataType == PidDataType::Label && p.parameterData.size() > 32)
                fail("rdm-label-size", "label exceeds 32 bytes", NackReason::FormatError);
            if (desc->dataType == PidDataType::Bool && p.parameterData.size() == 1 &&
                p.parameterData[0] > 1)
                fail("rdm-bool", "bool PD must be 0 or 1", NackReason::DataOutOfRange);
            if (desc->maxValue > desc->minValue &&
                (desc->dataType == PidDataType::UInt8 ||
                 desc->dataType == PidDataType::UInt16 ||
                 desc->dataType == PidDataType::Enum8) &&
                !p.parameterData.empty()) {
                const auto v = decodeUInt(p.parameterData);
                if (v && (std::int64_t(*v) < desc->minValue ||
                          std::int64_t(*v) > desc->maxValue))
                    fail("rdm-value-range",
                         desc->name + " value outside " + std::to_string(desc->minValue) +
                             ".." + std::to_string(desc->maxValue),
                         NackReason::DataOutOfRange);
            }
            if (p.destination.isBroadcast() && !desc->broadcastSetAllowed)
                issues.push_back(warn("rdm-broadcast-set",
                                      desc->name + " broadcast SET is not standard"));
            break;
        }
        case RdmCommandClass::GetResponse:
            if (desc->getResponsePd >= 0 &&
                int(p.parameterData.size()) != desc->getResponsePd &&
                p.portIdOrResponseType == hal::kRdmResponseAck)
                issues.push_back(warn("rdm-pd-size",
                                      desc->name + " GET response PD size differs from model"));
            break;
        default:
            break;
    }
    if (p.subDevice != 0 && !desc->subDeviceAllowed && p.subDevice != 0xFFFF)
        fail("rdm-sub-device", desc->name + " does not accept sub-devices",
             NackReason::SubDeviceOutOfRange);
    return issues;
}

// --- typed codecs -----------------------------------------------------------

hal::Bytes encodeDeviceInfo(const RdmDeviceInfo& info) {
    hal::Bytes b;
    b.reserve(19);
    put16(b, info.protocolVersion);
    put16(b, info.deviceModelId);
    put16(b, info.productCategory);
    put32(b, info.softwareVersionId);
    put16(b, info.dmxFootprint);
    b.push_back(info.currentPersonality);
    b.push_back(info.personalityCount);
    put16(b, info.dmxStartAddress);
    put16(b, info.subDeviceCount);
    b.push_back(info.sensorCount);
    return b;
}

std::optional<RdmDeviceInfo> decodeDeviceInfo(std::span<const std::uint8_t> pd) {
    if (pd.size() != 19) return std::nullopt;
    RdmDeviceInfo info;
    info.protocolVersion = get16(pd, 0);
    info.deviceModelId = get16(pd, 2);
    info.productCategory = get16(pd, 4);
    info.softwareVersionId = get32(pd, 6);
    info.dmxFootprint = get16(pd, 10);
    info.currentPersonality = pd[12];
    info.personalityCount = pd[13];
    info.dmxStartAddress = get16(pd, 14);
    info.subDeviceCount = get16(pd, 16);
    info.sensorCount = pd[18];
    return info;
}

hal::Bytes encodePersonality(const RdmPersonality& p) {
    return {p.current, p.count};
}
std::optional<RdmPersonality> decodePersonality(std::span<const std::uint8_t> pd) {
    if (pd.size() != 2 || pd[0] == 0 || pd[1] == 0 || pd[0] > pd[1]) return std::nullopt;
    return RdmPersonality{pd[0], pd[1]};
}

std::optional<hal::Bytes> encodeStartAddress(int address) {
    if (address < 1 || address > 512) return std::nullopt;
    hal::Bytes b;
    put16(b, std::uint16_t(address));
    return b;
}
std::optional<int> decodeStartAddress(std::span<const std::uint8_t> pd) {
    if (pd.size() != 2) return std::nullopt;
    const int v = get16(pd, 0);
    if (v < 1 || v > 512) return std::nullopt;
    return v;
}

hal::Bytes encodeBool(bool v) { return {std::uint8_t(v ? 1 : 0)}; }
std::optional<bool> decodeBool(std::span<const std::uint8_t> pd) {
    if (pd.size() != 1 || pd[0] > 1) return std::nullopt;
    return pd[0] != 0;
}

std::optional<hal::Bytes> encodeLabel(const std::string& label) {
    if (label.size() > 32) return std::nullopt;
    for (char c : label)
        if (c < 0x20 || c > 0x7E) return std::nullopt;  // printable ASCII only
    return hal::Bytes(label.begin(), label.end());
}
std::optional<std::string> decodeLabel(std::span<const std::uint8_t> pd) {
    if (pd.size() > 32) return std::nullopt;
    std::string out;
    for (std::uint8_t c : pd) {
        if (c == 0) break;  // tolerate NUL padding from real devices
        if (c < 0x20 || c > 0x7E) return std::nullopt;
        out.push_back(char(c));
    }
    return out;
}

hal::Bytes encodeSupportedParameters(std::span<const std::uint16_t> pids) {
    hal::Bytes b;
    for (std::uint16_t p : pids) put16(b, p);
    return b;
}
std::optional<std::vector<std::uint16_t>> decodeSupportedParameters(
    std::span<const std::uint8_t> pd) {
    if (pd.size() % 2 != 0) return std::nullopt;
    std::vector<std::uint16_t> out;
    for (std::size_t i = 0; i < pd.size(); i += 2) out.push_back(get16(pd, i));
    return out;
}

hal::Bytes encodeSensorValue(const RdmSensorValue& v) {
    hal::Bytes b;
    b.push_back(v.sensor);
    put16(b, std::uint16_t(v.present));
    put16(b, std::uint16_t(v.lowest));
    put16(b, std::uint16_t(v.highest));
    put16(b, std::uint16_t(v.recorded));
    return b;
}
std::optional<RdmSensorValue> decodeSensorValue(std::span<const std::uint8_t> pd) {
    if (pd.size() != 9) return std::nullopt;
    RdmSensorValue v;
    v.sensor = pd[0];
    v.present = std::int16_t(get16(pd, 1));
    v.lowest = std::int16_t(get16(pd, 3));
    v.highest = std::int16_t(get16(pd, 5));
    v.recorded = std::int16_t(get16(pd, 7));
    return v;
}

std::optional<hal::Bytes> encodeRealTimeClock(const RdmRealTimeClock& c) {
    if (c.year < 0 || c.year > 0xFFFF || c.month < 1 || c.month > 12 || c.day < 1 ||
        c.day > 31 || c.hour < 0 || c.hour > 23 || c.minute < 0 || c.minute > 59 ||
        c.second < 0 || c.second > 59)
        return std::nullopt;
    hal::Bytes b;
    put16(b, std::uint16_t(c.year));
    b.push_back(std::uint8_t(c.month));
    b.push_back(std::uint8_t(c.day));
    b.push_back(std::uint8_t(c.hour));
    b.push_back(std::uint8_t(c.minute));
    b.push_back(std::uint8_t(c.second));
    return b;
}
std::optional<RdmRealTimeClock> decodeRealTimeClock(std::span<const std::uint8_t> pd) {
    if (pd.size() != 7) return std::nullopt;
    RdmRealTimeClock c{get16(pd, 0), pd[2], pd[3], pd[4], pd[5], pd[6]};
    if (!encodeRealTimeClock(c)) return std::nullopt;
    return c;
}

hal::Bytes encodeUInt(std::uint32_t v, int bytes) {
    hal::Bytes b;
    for (int i = bytes - 1; i >= 0; --i) b.push_back(std::uint8_t(v >> (8 * i)));
    return b;
}
std::optional<std::uint32_t> decodeUInt(std::span<const std::uint8_t> pd) {
    if (pd.empty() || pd.size() > 4) return std::nullopt;
    std::uint32_t v = 0;
    for (std::uint8_t c : pd) v = (v << 8) | c;
    return v;
}

// --- mock responder ---------------------------------------------------------

MockRdmDevice::MockRdmDevice(hal::RdmUid uid, RdmDeviceInfo info) : uid_(uid), info_(info) {}

std::vector<std::uint16_t> MockRdmDevice::supportedPids() const {
    return {0x0050, 0x0060, 0x0080, 0x0081, 0x0082, 0x00C0, 0x00E0, 0x00F0,
            0x0201, 0x0400, 0x0405, 0x1000};
}

std::optional<hal::RdmPacket> MockRdmDevice::handle(const hal::RdmPacket& request) {
    const bool broadcast = request.destination.isBroadcast();
    if (!broadcast && !(request.destination == uid_)) return std::nullopt;
    if (request.commandClass == RdmCommandClass::DiscoveryCommand) return std::nullopt;
    if (request.commandClass != RdmCommandClass::GetCommand &&
        request.commandClass != RdmCommandClass::SetCommand)
        return std::nullopt;
    if (broadcast && request.commandClass == RdmCommandClass::GetCommand)
        return std::nullopt;  // broadcast GET: silence, per E1.20

    ++handled_;
    hal::RdmPacket response;
    response.destination = request.source;
    response.source = uid_;
    response.transaction = request.transaction;
    response.subDevice = request.subDevice;
    response.pid = request.pid;
    response.commandClass = request.commandClass == RdmCommandClass::GetCommand
                                ? RdmCommandClass::GetResponse
                                : RdmCommandClass::SetResponse;
    // Broadcast SETs are applied but never answered (E1.20).
    auto ack = [&](hal::Bytes pd) -> std::optional<hal::RdmPacket> {
        if (broadcast) return std::nullopt;
        response.portIdOrResponseType = hal::kRdmResponseAck;
        response.parameterData = std::move(pd);
        return response;
    };
    auto nack = [&](NackReason reason) -> std::optional<hal::RdmPacket> {
        if (broadcast) return std::nullopt;
        ++nacks_;
        response.portIdOrResponseType = hal::kRdmResponseNackReason;
        response.parameterData.clear();
        put16(response.parameterData, std::uint16_t(reason));
        return std::optional<hal::RdmPacket>(response);
    };

    std::optional<NackReason> modelNack;
    (void)validateRdmPacket(request, &modelNack);
    if (modelNack) return nack(*modelNack);
    const bool supported = [&] {
        const auto pids = supportedPids();
        return std::find(pids.begin(), pids.end(), request.pid) != pids.end();
    }();
    if (!supported) return nack(NackReason::UnknownPid);
    if (request.commandClass == RdmCommandClass::SetCommand && writeProtected_ &&
        request.pid != 0x1000)
        return nack(NackReason::WriteProtect);

    const bool isGet = request.commandClass == RdmCommandClass::GetCommand;
    switch (request.pid) {
        case 0x0050: {
            const auto pids = supportedPids();
            return ack(encodeSupportedParameters(pids));
        }
        case 0x0060: return ack(encodeDeviceInfo(info_));
        case 0x0080: return ack(*encodeLabel(modelDescription_));
        case 0x0081: return ack(*encodeLabel(manufacturerLabel_));
        case 0x0082:
            if (isGet) return ack(*encodeLabel(label_));
            if (const auto v = decodeLabel(request.parameterData)) label_ = *v;
            else return nack(NackReason::FormatError);
            return ack({});
        case 0x00C0: return ack(*encodeLabel(softwareLabel_));
        case 0x00E0:
            if (isGet)
                return ack(encodePersonality({info_.currentPersonality, info_.personalityCount}));
            if (request.parameterData[0] < 1 ||
                request.parameterData[0] > info_.personalityCount)
                return nack(NackReason::DataOutOfRange);
            info_.currentPersonality = request.parameterData[0];
            return ack({});
        case 0x00F0:
            if (isGet) return ack(*encodeStartAddress(info_.dmxStartAddress));
            info_.dmxStartAddress = std::uint16_t(*decodeStartAddress(request.parameterData));
            return ack({});
        case 0x0201:
            if (isGet) {
                RdmSensorValue v = sensor_;
                v.sensor = request.parameterData.empty() ? 0 : request.parameterData[0];
                return ack(encodeSensorValue(v));
            }
            sensor_.lowest = sensor_.highest = sensor_.present;
            return ack({});
        case 0x0400:
            if (isGet) return ack(encodeUInt(deviceHours_, 4));
            deviceHours_ = *decodeUInt(request.parameterData);
            return ack({});
        case 0x0405:
            if (isGet) return ack(encodeUInt(powerCycles_, 4));
            powerCycles_ = *decodeUInt(request.parameterData);
            return ack({});
        case 0x1000:
            if (isGet) return ack(encodeBool(identify_));
            identify_ = *decodeBool(request.parameterData);
            return ack({});
        default:
            return nack(NackReason::UnknownPid);
    }
}

}  // namespace lumen::hal3

// LUMEN hal3 -- USB adapter profile catalog, matching, hot-plug diff.
// Mock/planning only: no enumeration, no port opening, no output.
#include "lumen/hal3/usb_profiles.hpp"

#include <algorithm>
#include <cstdio>
#include <map>

namespace lumen::hal3 {
namespace {

using hal::AdapterKind;
using hal2::Issue;
using hal2::Severity;

Issue err(const char* code, std::string msg) { return {Severity::Error, code, std::move(msg), ""}; }
Issue warn(const char* code, std::string msg) { return {Severity::Warning, code, std::move(msg), ""}; }

std::string hex4(std::uint16_t v) {
    char buf[8];
    std::snprintf(buf, sizeof buf, "%04x", v);
    return buf;
}

UsbAdapterProfile base(std::string id, std::string name, AdapterKind kind) {
    UsbAdapterProfile p;
    p.id = std::move(id);
    p.name = std::move(name);
    p.kind = kind;
    return p;
}

}  // namespace

const char* usbTransportClassName(UsbTransportClass t) {
    switch (t) {
        case UsbTransportClass::FtdiVcp: return "ftdi-vcp";
        case UsbTransportClass::CdcAcm: return "cdc-acm";
        case UsbTransportClass::VendorControl: return "vendor-control";
        case UsbTransportClass::VendorBulk: return "vendor-bulk";
        case UsbTransportClass::UnknownSerial: return "unknown-serial";
    }
    return "unknown-serial";
}

const char* osKindName(OsKind os) {
    switch (os) {
        case OsKind::Windows: return "windows";
        case OsKind::Linux: return "linux";
        case OsKind::MacOS: return "macos";
        case OsKind::RaspberryPiOs: return "raspberry-pi-os";
    }
    return "linux";
}

std::vector<UsbAdapterProfile> usbAdapterCatalog() {
    std::vector<UsbAdapterProfile> out;

    // Enttec family: all behind FTDI 0403:6001, separated only by the
    // product string (and, for Mk2, a second port). vidPidIsShared caps
    // match confidence until a hint names the model.
    {
        auto p = base("enttec-open", "Enttec Open DMX USB", AdapterKind::EnttecOpen);
        p.vid = hal::kFtdiVid; p.pid = hal::kFtdiFt232Pid; p.vidPidIsShared = true;
        p.productHints = {"enttec open", "open dmx"};
        p.manufacturerHints = {"enttec"};
        p.transport = UsbTransportClass::FtdiVcp;
        p.ports = 1; p.supportsRdm = false; p.supportsBreak = true;
        p.maxBaud = 3000000; p.defaultBaud = 250000; p.latencyTimerMs = 1;
        p.windowsDriver = "FTDI VCP (CDM)";
        p.linuxDriver = "ftdi_sio (in-tree)";
        p.macosDriver = "FTDI VCP / AppleUSBFTDI";
        p.notes = "Host generates break + 250k 8N2 framing; no RDM (receive path unbuffered).";
        out.push_back(p);
    }
    {
        auto p = base("enttec-pro", "Enttec DMX USB Pro", AdapterKind::EnttecPro);
        p.vid = hal::kFtdiVid; p.pid = hal::kFtdiFt232Pid; p.vidPidIsShared = true;
        p.productHints = {"dmx usb pro", "enttec pro"};
        p.manufacturerHints = {"enttec"};
        p.transport = UsbTransportClass::FtdiVcp;
        p.ports = 1; p.supportsRdm = true; p.supportsBreak = true;
        p.maxBaud = 3000000; p.defaultBaud = 115200; p.latencyTimerMs = 1;
        p.windowsDriver = "FTDI VCP (CDM)";
        p.linuxDriver = "ftdi_sio (in-tree)";
        p.macosDriver = "FTDI VCP / AppleUSBFTDI";
        p.notes = "Widget regenerates DMX timing; host speaks 0x7E label protocol.";
        out.push_back(p);
    }
    {
        auto p = base("enttec-pro-mk2", "Enttec DMX USB Pro Mk2", AdapterKind::EnttecProMk2);
        p.vid = hal::kFtdiVid; p.pid = hal::kFtdiFt232Pid; p.vidPidIsShared = true;
        p.productHints = {"pro mk2", "pro mk ii", "mk2"};
        p.manufacturerHints = {"enttec"};
        p.transport = UsbTransportClass::FtdiVcp;
        p.ports = 2; p.supportsRdm = true; p.supportsBreak = true;
        p.maxBaud = 3000000; p.defaultBaud = 115200; p.latencyTimerMs = 1;
        p.windowsDriver = "FTDI VCP (CDM)";
        p.linuxDriver = "ftdi_sio (in-tree)";
        p.macosDriver = "FTDI VCP / AppleUSBFTDI";
        p.notes = "Two DMX ports; second port needs widget port assignment.";
        out.push_back(p);
    }
    {
        auto p = base("udmx", "uDMX (Anyma)", AdapterKind::Udmx);
        p.vid = hal::kUdmxVid; p.pid = hal::kUdmxPid; p.vidPidIsShared = false;
        p.productHints = {"udmx"};
        p.transport = UsbTransportClass::VendorControl;
        p.ports = 1; p.supportsRdm = false; p.supportsBreak = true;
        p.maxBaud = 0; p.defaultBaud = 0; p.latencyTimerMs = -1;
        p.endpointPacketBytes = 8;  // low-speed control endpoint
        p.windowsDriver = "WinUSB / libusb-win32 (Zadig)";
        p.linuxDriver = "libusb (udev rule for access)";
        p.macosDriver = "libusb";
        p.notes = "Vendor control transfers set channels; widget clocks DMX out.";
        out.push_back(p);
    }
    {
        auto p = base("ftdi-generic", "Generic FTDI serial DMX", AdapterKind::FtdiGeneric);
        p.vid = hal::kFtdiVid; p.pid = 0; p.vidPidIsShared = true;
        p.manufacturerHints = {"ftdi", "future technology"};
        p.transport = UsbTransportClass::FtdiVcp;
        p.ports = 1; p.supportsRdm = false; p.supportsBreak = true;
        p.maxBaud = 3000000; p.defaultBaud = 250000; p.latencyTimerMs = 1;
        p.windowsDriver = "FTDI VCP (CDM)";
        p.linuxDriver = "ftdi_sio (in-tree)";
        p.macosDriver = "FTDI VCP / AppleUSBFTDI";
        p.notes = "Any FT232-class widget; assume Open-style framing until confirmed.";
        out.push_back(p);
    }
    // Generic USB-serial bridges commonly found in DIY DMX interfaces.
    // Exact VID/PID for the bridge chip, but the DMX protocol behind it
    // is unknown, hence shared/manual-confirm semantics.
    struct Bridge { const char* id; const char* name; std::uint16_t vid; std::uint16_t pid;
                    const char* hint; const char* win; const char* lin; const char* mac; };
    const Bridge bridges[] = {
        {"ch340-generic", "Generic CH340 serial DMX", 0x1A86, 0x7523, "ch340",
         "WCH CH340 driver", "ch341 (in-tree)", "WCH CH34x driver"},
        {"cp210x-generic", "Generic CP210x serial DMX", 0x10C4, 0xEA60, "cp210",
         "Silicon Labs CP210x VCP", "cp210x (in-tree)", "Silicon Labs VCP"},
        {"pl2303-generic", "Generic PL2303 serial DMX", 0x067B, 0x2303, "pl2303",
         "Prolific PL2303 driver", "pl2303 (in-tree)", "Prolific driver"},
    };
    for (const Bridge& b : bridges) {
        auto p = base(b.id, b.name, AdapterKind::GenericSerial);
        p.vid = b.vid; p.pid = b.pid; p.vidPidIsShared = true;
        p.productHints = {b.hint};
        p.transport = UsbTransportClass::UnknownSerial;
        p.ports = 1; p.supportsRdm = false; p.supportsBreak = true;
        p.maxBaud = 1000000; p.defaultBaud = 250000; p.latencyTimerMs = -1;
        p.windowsDriver = b.win; p.linuxDriver = b.lin; p.macosDriver = b.mac;
        p.notes = "Bridge chip identified; DMX framing behind it must be confirmed.";
        out.push_back(p);
    }
    {
        auto p = base("cdc-acm-generic", "Generic CDC-ACM serial DMX", AdapterKind::GenericSerial);
        p.vid = 0; p.pid = 0; p.vidPidIsShared = true;
        p.transport = UsbTransportClass::CdcAcm;
        p.ports = 1; p.supportsRdm = false; p.supportsBreak = true;
        p.maxBaud = 4000000; p.defaultBaud = 250000; p.latencyTimerMs = -1;
        p.windowsDriver = "usbser.sys (in-box, INF may be needed)";
        p.linuxDriver = "cdc_acm (in-tree)";
        p.macosDriver = "AppleUSBCDCACM (in-box)";
        p.notes = "Matched by CDC interface class, not VID/PID.";
        out.push_back(p);
    }
    return out;
}

std::optional<UsbAdapterProfile> usbProfileById(const std::string& id) {
    for (const auto& p : usbAdapterCatalog())
        if (p.id == id) return p;
    return std::nullopt;
}

std::vector<UsbAdapterProfile> usbProfilesForKind(hal::AdapterKind k) {
    std::vector<UsbAdapterProfile> out;
    for (const auto& p : usbAdapterCatalog())
        if (p.kind == k) out.push_back(p);
    return out;
}

std::vector<hal2::Issue> validateUsbProfile(const UsbAdapterProfile& p) {
    std::vector<Issue> issues;
    if (!hal2::isValidId(p.id))
        issues.push_back(err("usb-profile-id", "profile id must be lowercase id chars, 1..64"));
    if (hal2::trim(p.name).empty())
        issues.push_back(err("usb-profile-name", "profile name is empty"));
    if (p.name.find('\n') != std::string::npos || p.notes.find('\n') != std::string::npos)
        issues.push_back(err("usb-profile-multiline", "name/notes must be single line"));
    if (p.ports < 1 || p.ports > 8)
        issues.push_back(err("usb-profile-ports", "ports must be 1..8"));
    if (p.maxBaud < 0 || p.defaultBaud < 0)
        issues.push_back(err("usb-profile-baud", "baud values must not be negative"));
    if (p.maxBaud > 0 && p.defaultBaud > p.maxBaud)
        issues.push_back(err("usb-profile-baud", "default baud exceeds max baud"));
    if (p.transport == UsbTransportClass::VendorControl && p.defaultBaud != 0)
        issues.push_back(warn("usb-profile-baud", "vendor-control transport has no baud rate"));
    if (p.latencyTimerMs >= 0 && p.transport != UsbTransportClass::FtdiVcp)
        issues.push_back(err("usb-profile-latency", "latency timer only exists on FTDI VCP"));
    if (p.latencyTimerMs > 255)
        issues.push_back(err("usb-profile-latency", "FTDI latency timer is 1..255 ms"));
    if (p.supportsRdm && p.transport == UsbTransportClass::VendorControl)
        issues.push_back(err("usb-profile-rdm", "vendor-control widgets cannot carry RDM replies"));
    const int pkt = p.endpointPacketBytes;
    if (pkt != 8 && pkt != 16 && pkt != 32 && pkt != 64 && pkt != 512 && pkt != 1024)
        issues.push_back(err("usb-profile-packet", "endpoint packet size is not a USB size"));
    if (p.vid == 0 && p.transport != UsbTransportClass::CdcAcm)
        issues.push_back(warn("usb-profile-vid", "no VID: profile can only match by hints/class"));
    for (const std::string& h : p.productHints)
        if (h != hal2::toLower(h) || h.empty())
            issues.push_back(err("usb-profile-hint", "product hints must be lowercase, non-empty"));
    return issues;
}

std::string usbStableKey(const MockUsbDevice& d) {
    std::string key = hex4(d.vid) + ":" + hex4(d.pid) + ":";
    if (!d.serial.empty()) return key + "serial:" + d.serial;
    if (!d.path.empty()) return key + "path:" + d.path;
    return key + "bus:" + std::to_string(d.bus) + "/" + std::to_string(d.address);
}

std::vector<ProfileMatch> matchUsbProfiles(const MockUsbDevice& d) {
    std::vector<ProfileMatch> out;
    if (d.vid == 0 && d.interfaceClass < 0) return out;  // no USB identity at all
    const std::string product = hal2::toLower(d.product);
    const std::string maker = hal2::toLower(d.manufacturer);
    for (const UsbAdapterProfile& p : usbAdapterCatalog()) {
        ProfileMatch m;
        m.profileId = p.id;
        m.kind = p.kind;
        bool productHit = false, makerHit = false;
        for (const std::string& h : p.productHints)
            if (!product.empty() && product.find(h) != std::string::npos) productHit = true;
        for (const std::string& h : p.manufacturerHints)
            if (!maker.empty() && maker.find(h) != std::string::npos) makerHit = true;

        const bool vidHit = p.vid != 0 && p.vid == d.vid;
        const bool pidHit = vidHit && (p.pid == 0 || p.pid == d.pid);
        const bool cdcHit = p.transport == UsbTransportClass::CdcAcm &&
                            (d.interfaceClass == 0x02 || d.interfaceClass == 0x0A);

        if (pidHit && !p.vidPidIsShared) {
            m.score += 90;
            m.reasons.push_back("exact VID/PID " + hex4(d.vid) + ":" + hex4(d.pid));
        } else if (pidHit) {
            m.score += 40;
            m.reasons.push_back("shared VID/PID " + hex4(d.vid) + ":" + hex4(d.pid) +
                                " (model not determined by IDs alone)");
        } else if (vidHit) {
            m.score += 15;
            m.reasons.push_back("vendor VID matches, PID differs");
        }
        if (cdcHit) {
            m.score += 45;
            m.reasons.push_back("CDC-ACM interface class");
        }
        // A "Mk2" qualifier names the two-port model specifically: it
        // must not also count as a hit for the base Pro/Open profiles
        // whose hints are substrings of the Mk2 product string.
        const bool mk2Product = product.find("mk2") != std::string::npos ||
                                product.find("mk ii") != std::string::npos;
        if (mk2Product && productHit && p.id != "enttec-pro-mk2" &&
            (p.kind == AdapterKind::EnttecPro || p.kind == AdapterKind::EnttecOpen))
            productHit = false;
        if (productHit) {
            m.score += 45;
            m.reasons.push_back("product string names this model");
        }
        if (makerHit) {
            m.score += 10;
            m.reasons.push_back("manufacturer string matches");
        }
        if (m.score == 0) continue;
        if (m.score > 100) m.score = 100;
        // Manual confirmation unless evidence is decisive: exact VID/PID,
        // or shared IDs plus a product string naming the model.
        m.requiresManualConfirm = !(m.score >= 85 && (productHit || !p.vidPidIsShared));
        if (m.requiresManualConfirm)
            m.reasons.push_back("manual confirmation required before use");
        out.push_back(std::move(m));
    }
    std::sort(out.begin(), out.end(), [](const ProfileMatch& a, const ProfileMatch& b) {
        return a.score != b.score ? a.score > b.score : a.profileId < b.profileId;
    });
    return out;
}

std::optional<ProfileMatch> bestUsbMatch(const MockUsbDevice& d) {
    const auto matches = matchUsbProfiles(d);
    if (matches.empty()) return std::nullopt;
    return matches.front();
}

bool usbMatchIsAmbiguous(const std::vector<ProfileMatch>& matches) {
    if (matches.size() < 2) return false;
    const ProfileMatch& a = matches[0];
    const ProfileMatch& b = matches[1];
    return a.kind != b.kind && a.score - b.score <= 10;
}

bool isPlausibleDevicePath(OsKind os, UsbTransportClass transport, const std::string& path) {
    if (path.empty()) return false;
    const bool cdc = transport == UsbTransportClass::CdcAcm;
    switch (os) {
        case OsKind::Windows: {
            std::string p = path;
            if (p.rfind("\\\\.\\", 0) == 0) p = p.substr(4);
            if (p.rfind("COM", 0) != 0 || p.size() < 4) return false;
            for (std::size_t i = 3; i < p.size(); ++i)
                if (p[i] < '0' || p[i] > '9') return false;
            return true;
        }
        case OsKind::Linux:
        case OsKind::RaspberryPiOs:
            if (cdc) return path.rfind("/dev/ttyACM", 0) == 0;
            return path.rfind("/dev/ttyUSB", 0) == 0 || path.rfind("/dev/ttyACM", 0) == 0;
        case OsKind::MacOS:
            if (cdc) return path.rfind("/dev/cu.usbmodem", 0) == 0;
            return path.rfind("/dev/cu.usbserial", 0) == 0 ||
                   path.rfind("/dev/cu.usbmodem", 0) == 0;
    }
    return false;
}

std::string devicePathExample(OsKind os, UsbTransportClass transport) {
    const bool cdc = transport == UsbTransportClass::CdcAcm;
    switch (os) {
        case OsKind::Windows: return "COM3";
        case OsKind::Linux:
        case OsKind::RaspberryPiOs: return cdc ? "/dev/ttyACM0" : "/dev/ttyUSB0";
        case OsKind::MacOS: return cdc ? "/dev/cu.usbmodem14101" : "/dev/cu.usbserial-A50285BI";
    }
    return "";
}

HotPlugDiff diffUsbEnumerations(const std::vector<MockUsbDevice>& before,
                                const std::vector<MockUsbDevice>& after) {
    std::map<std::string, MockUsbDevice> oldByKey, newByKey;
    for (const auto& d : before) oldByKey[usbStableKey(d)] = d;
    for (const auto& d : after) newByKey[usbStableKey(d)] = d;
    HotPlugDiff diff;
    for (const auto& [key, d] : newByKey) {
        const auto it = oldByKey.find(key);
        if (it == oldByKey.end()) {
            diff.added.push_back(d);
        } else if (!(it->second == d)) {
            diff.changed.push_back(d);
        } else {
            ++diff.unchangedCount;
        }
    }
    for (const auto& [key, d] : oldByKey)
        if (newByKey.find(key) == newByKey.end()) diff.removed.push_back(d);
    return diff;
}

hal::DeviceDescriptor toDeviceDescriptor(const MockUsbDevice& d, const ProfileMatch& match) {
    hal::DeviceDescriptor desc;
    desc.id = match.profileId + ":" + usbStableKey(d);
    desc.kind = match.kind;
    desc.name = d.product.empty() ? match.profileId : d.product;
    desc.manufacturer = d.manufacturer;
    desc.vid = d.vid;
    desc.pid = d.pid;
    desc.serial = d.serial;
    desc.portPath = d.path;
    if (const auto p = usbProfileById(match.profileId)) {
        desc.universeCount = p->ports;
        desc.supportsRdm = p->supportsRdm;
    }
    return desc;
}

}  // namespace lumen::hal3

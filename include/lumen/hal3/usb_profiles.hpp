#pragma once
// LUMEN hal3 -- USB adapter profiles (depth layer over hal/hal2).
//
// hal::identifyDevice() answers "what kind is this VID/PID?" and
// hal2::AdapterProfile answers "what settings would it run with?". This
// module answers the layer in between: what is known about the physical
// USB device family (transport class, driver model per OS, endpoint
// packet size, latency behaviour, break/RDM capability), how a mock
// enumeration record matches the catalog (scored, explainable, ambiguity
// aware), which device paths are plausible per OS, and how two
// enumerations differ (hot-plug diff).
//
// SAFETY (AGENTS.md S39 / SAFETY.md): catalog + matching + planning only.
// Nothing here enumerates real USB, opens a port, or enables output.
// MockUsbDevice records are caller-supplied data (tests / demo / a future
// platform enumerator behind the same struct).
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal/hal.hpp"
#include "lumen/hal2/common.hpp"

namespace lumen::hal3 {

// How the host talks to the widget. This decides which driver stack and
// which framing module applies; it is NOT the DMX-side protocol.
enum class UsbTransportClass {
    FtdiVcp,        // FTDI virtual COM port (Enttec Open/Pro family, clones)
    CdcAcm,         // USB CDC-ACM serial (many DIY / generic interfaces)
    VendorControl,  // vendor control transfers only (uDMX)
    VendorBulk,     // vendor-specific bulk endpoints
    UnknownSerial,  // serial-ish device, transport not identified
};
[[nodiscard]] const char* usbTransportClassName(UsbTransportClass t);

enum class OsKind { Windows, Linux, MacOS, RaspberryPiOs };
[[nodiscard]] const char* osKindName(OsKind os);

struct UsbAdapterProfile {
    std::string id;                    // hal2::isValidId(), unique in catalog
    std::string name;                  // display name, single line
    hal::AdapterKind kind = hal::AdapterKind::GenericSerial;
    std::uint16_t vid = 0;             // 0 = any (generic fallback profiles)
    std::uint16_t pid = 0;             // 0 = any PID under vid
    bool vidPidIsShared = false;       // VID/PID alone cannot identify model
    std::vector<std::string> productHints;       // lowercase substrings
    std::vector<std::string> manufacturerHints;  // lowercase substrings
    UsbTransportClass transport = UsbTransportClass::UnknownSerial;
    int ports = 1;                     // physical DMX ports on the widget
    bool supportsRdm = false;          // widget can carry RDM on its link
    bool supportsBreak = false;        // host can force a DMX break condition
    int maxBaud = 0;                   // 0 = baud not meaningful (vendor xfer)
    int defaultBaud = 0;               // host-side serial setting, if any
    int latencyTimerMs = -1;           // FTDI latency timer target; -1 = n/a
    int endpointPacketBytes = 64;      // bulk/interrupt max packet (full-speed)
    // Driver model per OS: what the operator would need installed/bound.
    std::string windowsDriver;
    std::string linuxDriver;
    std::string macosDriver;
    std::string notes;                 // single line, operator-facing
    bool operator==(const UsbAdapterProfile&) const = default;
};

// Built-in catalog. FTDI-based Enttec Open/Pro/Mk2 share 0403:6001, so
// those profiles are vidPidIsShared and only separate on product strings;
// uDMX (16C0:05DC) is exact; CH340/CP210x/PL2303/CDC entries are generic
// serial candidates that always need manual confirmation.
[[nodiscard]] std::vector<UsbAdapterProfile> usbAdapterCatalog();
[[nodiscard]] std::optional<UsbAdapterProfile> usbProfileById(const std::string& id);
[[nodiscard]] std::vector<UsbAdapterProfile> usbProfilesForKind(hal::AdapterKind k);

// Structural/domain validation of one profile (catalog self-check and
// future user-defined profiles). Errors: bad id, empty name, negative
// ports/baud, RDM claimed on a transport that cannot carry it, FTDI
// latency timer set on a non-FTDI transport, packet size not a USB size.
[[nodiscard]] std::vector<hal2::Issue> validateUsbProfile(const UsbAdapterProfile& p);

// One enumerated device, as data. A future platform enumerator fills this;
// tests and demo mode fabricate it. interfaceClass is the USB bInterfaceClass
// (-1 = unknown; 0x02 = CDC control, 0x0A = CDC data, 0xFF = vendor).
struct MockUsbDevice {
    std::uint16_t vid = 0;
    std::uint16_t pid = 0;
    std::string manufacturer;
    std::string product;
    std::string serial;
    int interfaceClass = -1;
    std::uint16_t bcdDevice = 0;
    std::string path;      // COM3 / /dev/ttyUSB0 / /dev/cu.usbserial-XXXX
    int bus = -1;
    int address = -1;
    bool operator==(const MockUsbDevice&) const = default;
};

// Stable identity across re-enumerations: VID:PID:serial when a serial
// exists, else VID:PID:path, else VID:PID:bus/address. Two identical
// no-serial widgets on the same path are indistinguishable by design.
[[nodiscard]] std::string usbStableKey(const MockUsbDevice& d);

struct ProfileMatch {
    std::string profileId;
    hal::AdapterKind kind = hal::AdapterKind::GenericSerial;
    int score = 0;                     // 0..100, higher = stronger evidence
    bool requiresManualConfirm = true;
    std::vector<std::string> reasons;  // explainable scoring trail
};

// Score every catalog profile against one device; sorted by score desc,
// then profile id. Only score > 0 matches are returned. A shared VID/PID
// (FTDI) caps the score and forces manual confirmation unless a product
// hint names the model; an exact VID/PID (uDMX) scores near 100.
[[nodiscard]] std::vector<ProfileMatch> matchUsbProfiles(const MockUsbDevice& d);
[[nodiscard]] std::optional<ProfileMatch> bestUsbMatch(const MockUsbDevice& d);
// True when the top two matches are close (<= 10 points) and disagree on
// kind: the UI must ask instead of guessing (classic FTDI Open-vs-Pro).
[[nodiscard]] bool usbMatchIsAmbiguous(const std::vector<ProfileMatch>& matches);

// Device-path plausibility per OS/transport, e.g. Windows "COM3" (COM10+
// needs the \\.\ prefix on real Windows; flagged as warning-level false
// only in strict mode), Linux /dev/ttyUSB* (FTDI/CH340/CP210x) vs
// /dev/ttyACM* (CDC), macOS /dev/cu.usbserial-* / cu.usbmodem-*.
[[nodiscard]] bool isPlausibleDevicePath(OsKind os, UsbTransportClass transport,
                                         const std::string& path);
[[nodiscard]] std::string devicePathExample(OsKind os, UsbTransportClass transport);

// Hot-plug diff between two enumeration snapshots, keyed by usbStableKey.
// "changed" = same key, different path/product/manufacturer (e.g. the
// widget moved to another COM port); output enable must NOT survive any
// of added/removed/changed (AGENTS.md S39) -- callers reset it.
struct HotPlugDiff {
    std::vector<MockUsbDevice> added;
    std::vector<MockUsbDevice> removed;
    std::vector<MockUsbDevice> changed;  // new-side record
    int unchangedCount = 0;
    [[nodiscard]] bool empty() const {
        return added.empty() && removed.empty() && changed.empty();
    }
};
[[nodiscard]] HotPlugDiff diffUsbEnumerations(const std::vector<MockUsbDevice>& before,
                                              const std::vector<MockUsbDevice>& after);

// Bridge to the HAL registry descriptor. Pure data conversion; the
// resulting adapter still starts with output disabled in hal.
[[nodiscard]] hal::DeviceDescriptor toDeviceDescriptor(const MockUsbDevice& d,
                                                       const ProfileMatch& match);

}  // namespace lumen::hal3

#pragma once
// Adapter profiles: named, reusable setting templates for DMX adapters.
//
// A profile is data only. Applying one never enables output and never
// touches hardware; it resolves the settings an adapter *would* run with
// once the operator explicitly enables it in the HAL registry. Built-in
// profiles cover every hal::AdapterKind; users duplicate and tweak them.
#include <optional>
#include <string>
#include <vector>

#include "lumen/hal/hal.hpp"
#include "lumen/hal2/common.hpp"

namespace lumen::hal2 {

enum class MergeMode { Htp, Ltp, Priority, Off };
enum class FailSafeMode { Blackout, HoldLastLook, FadeToBlack };
enum class RefreshMode { FixedRate, OnChange, FixedPlusHeartbeat };

[[nodiscard]] const char* mergeModeName(MergeMode m);
[[nodiscard]] const char* failSafeModeName(FailSafeMode m);
[[nodiscard]] const char* refreshModeName(RefreshMode m);
[[nodiscard]] std::optional<MergeMode> mergeModeFromName(const std::string& name);
[[nodiscard]] std::optional<FailSafeMode> failSafeModeFromName(const std::string& name);
[[nodiscard]] std::optional<RefreshMode> refreshModeFromName(const std::string& name);
// Stable machine name for a kind, e.g. "enttec-pro-mk2" (serialization).
[[nodiscard]] const char* adapterKindKey(hal::AdapterKind k);
[[nodiscard]] std::optional<hal::AdapterKind> adapterKindFromKey(const std::string& key);

struct AdapterProfile {
    std::string id;            // isValidId(); unique inside a ProfileLibrary
    std::string name;          // display name, single line
    std::string description;   // single line
    hal::AdapterKind kind = hal::AdapterKind::VirtualDemo;
    int universeCount = 1;     // physical ports / network universes offered
    int refreshHz = 40;        // target frame rate (FixedRate modes)
    RefreshMode refreshMode = RefreshMode::FixedRate;
    int heartbeatMs = 1000;    // resend interval for OnChange/heartbeat modes
    int breakUs = 120;         // serial DMX timing (ignored on network kinds)
    int mabUs = 16;
    int slots = 512;           // DMX slots per frame, 1..512
    int sacnPriority = 100;    // E1.31 priority 0..200 (sACN only)
    bool supportsRdm = false;  // hardware capability claimed by the profile
    bool rdmEnabled = false;   // operator intent; requires supportsRdm
    MergeMode mergeMode = MergeMode::Htp;
    FailSafeMode failSafe = FailSafeMode::Blackout;
    int fadeToBlackMs = 0;     // required > 0 when failSafe == FadeToBlack
    bool redundantBackupRecommended = false;
    std::vector<std::string> tags;
    bool builtIn = false;      // built-ins cannot be removed from a library
    bool operator==(const AdapterProfile&) const = default;
};

// True for kinds that clock DMX out of a serial/USB port (timing applies).
[[nodiscard]] bool isSerialKind(hal::AdapterKind k);
// True for kinds where RDM can ride the same link (not sACN: that is RDMnet).
[[nodiscard]] bool kindCanCarryRdm(hal::AdapterKind k);
// Physical port ceiling per kind (network/virtual kinds are generous).
[[nodiscard]] int maxUniversesForKind(hal::AdapterKind k);

// Estimated wire time of one frame. Serial: break + MAB + (slots+1) slots at
// 44 us (250 kbit/s, 11 bits/slot). Network/virtual: 1000/refreshHz.
[[nodiscard]] double estimatedFrameMs(const AdapterProfile& p);
// Highest sustainable full-frame rate for the profile's timing/slots.
[[nodiscard]] double maxSustainableHz(const AdapterProfile& p);

// Structural + domain validation. Errors block library insertion; warnings
// (e.g. refresh above the sustainable serial rate) do not.
[[nodiscard]] std::vector<Issue> validateProfile(const AdapterProfile& p);

// Built-in catalog: one baseline per AdapterKind plus theatre/install
// variants. All validate without errors.
[[nodiscard]] std::vector<AdapterProfile> builtinProfiles();
[[nodiscard]] std::optional<AdapterProfile> builtinProfileFor(hal::AdapterKind k);

// Can this profile drive this (mock or discovered) device descriptor?
// Kind mismatch and RDM the device lacks are errors; offering fewer
// universes than the profile wants is a warning, not a blocker.
[[nodiscard]] std::vector<Issue> checkCompatibility(const AdapterProfile& p,
                                                    const hal::DeviceDescriptor& device);

struct FieldChange {
    std::string field;
    std::string before;
    std::string after;
    bool operator==(const FieldChange&) const = default;
};
// Field-by-field diff, in declaration order; empty when profiles match.
[[nodiscard]] std::vector<FieldChange> diffProfiles(const AdapterProfile& a,
                                                    const AdapterProfile& b);

// Key=value text form (one field per line, '#' comments). Round-trips
// exactly for any profile that validates; unknown keys are rejected so a
// typo cannot silently drop a safety-relevant setting.
[[nodiscard]] std::string serializeProfile(const AdapterProfile& p);
[[nodiscard]] std::optional<AdapterProfile> deserializeProfile(const std::string& text,
                                                               std::string* error = nullptr);

class ProfileLibrary {
public:
    ProfileLibrary() = default;
    // Library preloaded with builtinProfiles().
    [[nodiscard]] static ProfileLibrary withBuiltins();

    // Insert; fails on duplicate id or validation errors (warnings pass).
    bool add(AdapterProfile profile, std::string* error = nullptr);
    // Replace the profile with the same id; built-in flag is preserved.
    bool update(AdapterProfile profile, std::string* error = nullptr);
    // Built-ins are not removable (duplicate them to customize).
    bool remove(const std::string& id, std::string* error = nullptr);
    // Copy under a new id/name; the copy is never built-in.
    bool duplicate(const std::string& id, const std::string& newId,
                   const std::string& newName, std::string* error = nullptr);

    [[nodiscard]] const AdapterProfile* find(const std::string& id) const;
    [[nodiscard]] std::vector<AdapterProfile> all() const;  // sorted by id
    [[nodiscard]] std::vector<AdapterProfile> byKind(hal::AdapterKind k) const;
    // Case-insensitive substring over id, name, description and tags.
    [[nodiscard]] std::vector<AdapterProfile> search(const std::string& query) const;
    [[nodiscard]] std::size_t size() const { return profiles_.size(); }
    [[nodiscard]] bool empty() const { return profiles_.empty(); }
private:
    std::vector<AdapterProfile> profiles_;
};

}  // namespace lumen::hal2

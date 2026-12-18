#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::portdata {

enum class Platform { Unknown, Windows, MacOS, Linux, RaspberryPi };

std::string_view platformName(Platform platform) noexcept;
std::optional<Platform> parsePlatform(std::string_view value) noexcept;

struct Port {
    std::string id;
    std::string name;
    std::string protocol;
    std::string endpoint;
    std::uint16_t universe{0};
    bool enabled{false};
    std::string notes;
    std::vector<std::string> tags;
    std::map<std::string, std::string, std::less<>> settings;

    friend bool operator==(const Port&, const Port&) = default;
};

struct Profile {
    std::string id;
    std::string name;
    Platform platform{Platform::Unknown};
    std::map<std::string, std::string, std::less<>> settings;
    std::vector<Port> ports;

    friend bool operator==(const Profile&, const Profile&) = default;
};

struct DecodeResult {
    Profile profile;
    std::string error;

    explicit operator bool() const noexcept { return error.empty(); }
};

// The codec is deterministic: settings, tags, and ports are emitted in
// canonical order. Fields use percent escaping; no OS or device access occurs.
std::string encodeProfile(const Profile& profile);
DecodeResult decodeProfile(std::string_view encoded);

// Merge requires compatible, non-empty profile IDs. Non-empty incoming profile
// name and known platform overwrite the destination. Settings merge by key.
// Ports merge by ID: matching ports are replaced in place, new ports append.
bool mergeProfile(Profile& destination, const Profile& incoming);

class ProfileRegistry {
public:
    bool upsert(Profile profile);
    const Profile* find(std::string_view id) const noexcept;
    bool erase(std::string_view id);
    std::vector<std::string> ids() const;

private:
    std::map<std::string, Profile, std::less<>> profiles_;
};

struct Preset {
    std::string id;
    std::string name;
    Profile profile;
};

class PresetCatalog {
public:
    bool upsert(Preset preset);
    const Preset* find(std::string_view id) const noexcept;
    bool erase(std::string_view id);
    std::vector<std::string> ids() const;

private:
    std::map<std::string, Preset, std::less<>> presets_;
};

// Presets merge into a destination while retaining its profile ID.
bool applyPreset(Profile& destination, const Preset& preset);

struct PortTemplate {
    std::string id;
    std::string name;
    Port port;
};

class TemplateCatalog {
public:
    bool upsert(PortTemplate portTemplate);
    const PortTemplate* find(std::string_view id) const noexcept;
    bool erase(std::string_view id);
    std::vector<std::string> ids() const;

private:
    std::map<std::string, PortTemplate, std::less<>> templates_;
};

// A template replaces a port with the same ID, or appends a new port.
bool applyTemplate(Profile& destination, const PortTemplate& portTemplate);

struct PortFilter {
    std::string text;
    std::optional<std::string> protocol;
    std::optional<bool> enabled;
    std::optional<std::uint16_t> universe;
};

// Text search is ASCII case-insensitive. Its default scope includes the
// profile ID/name/settings and every port field, tag, and setting.
std::vector<Port> searchPorts(const Profile& profile,
                              const PortFilter& filter = {});

enum class SortKey { Id, Name, Protocol, Endpoint, Universe };

// Equal sort keys use ascending port ID as a stable tie-breaker.
void sortPorts(Profile& profile, SortKey key, bool ascending = true);

std::string renderReport(const Profile& profile);
std::string renderPrint(const Profile& profile);

}  // namespace lumen::portdata

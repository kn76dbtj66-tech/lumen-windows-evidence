#include "lumen/portdata/portdata.hpp"

#include <algorithm>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::portdata {
namespace {

std::string foldAscii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const unsigned char ch : value) {
        result.push_back(ch >= 'A' && ch <= 'Z'
                             ? static_cast<char>(ch - 'A' + 'a')
                             : static_cast<char>(ch));
    }
    return result;
}

bool containsFolded(std::string_view value, std::string_view query) {
    return foldAscii(value).find(foldAscii(query)) != std::string::npos;
}

bool equalsFolded(std::string_view left, std::string_view right) {
    return foldAscii(left) == foldAscii(right);
}

bool safeByte(unsigned char ch) {
    return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
           (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
           ch == '.' || ch == '~' || ch == ' ';
}

char hexDigit(unsigned int value) {
    return "0123456789ABCDEF"[value & 0x0FU];
}

int fromHex(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    return -1;
}

std::string escapeField(std::string_view value) {
    std::string result;
    for (const unsigned char ch : value) {
        if (safeByte(ch)) {
            result.push_back(static_cast<char>(ch));
        } else {
            result.push_back('%');
            result.push_back(hexDigit(ch >> 4U));
            result.push_back(hexDigit(ch));
        }
    }
    return result;
}

std::optional<std::string> unescapeField(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '%') {
            result.push_back(value[i]);
            continue;
        }
        if (i + 2 >= value.size()) return std::nullopt;
        const int high = fromHex(value[i + 1]);
        const int low = fromHex(value[i + 2]);
        if (high < 0 || low < 0) return std::nullopt;
        result.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    return result;
}

std::vector<std::string_view> split(std::string_view value, char delimiter) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    for (std::size_t i = 0; i <= value.size(); ++i) {
        if (i == value.size() || value[i] == delimiter) {
            parts.push_back(value.substr(start, i - start));
            start = i + 1;
        }
    }
    return parts;
}

std::vector<const Port*> canonicalPorts(const Profile& profile) {
    std::vector<const Port*> result;
    result.reserve(profile.ports.size());
    for (const auto& port : profile.ports) result.push_back(&port);
    std::stable_sort(result.begin(), result.end(),
                     [](const Port* left, const Port* right) {
                         return left->id < right->id;
                     });
    return result;
}

std::string joinTags(const Port& port) {
    auto tags = port.tags;
    std::sort(tags.begin(), tags.end());
    std::string result;
    for (const auto& tag : tags) {
        if (!result.empty()) result.push_back(',');
        result += escapeField(tag);
    }
    return result;
}

std::string joinSettings(
    const std::map<std::string, std::string, std::less<>>& settings) {
    std::string result;
    for (const auto& [key, value] : settings) {
        if (!result.empty()) result.push_back(',');
        result += escapeField(key);
        result.push_back('=');
        result += escapeField(value);
    }
    return result;
}

bool profileTextMatches(const Profile& profile, std::string_view query) {
    if (containsFolded(profile.id, query) || containsFolded(profile.name, query))
        return true;
    for (const auto& [key, value] : profile.settings) {
        if (containsFolded(key, query) || containsFolded(value, query))
            return true;
    }
    return false;
}

bool portTextMatches(const Port& port, std::string_view query) {
    if (containsFolded(port.id, query) || containsFolded(port.name, query) ||
        containsFolded(port.protocol, query) ||
        containsFolded(port.endpoint, query) ||
        containsFolded(port.notes, query)) {
        return true;
    }
    for (const auto& tag : port.tags) {
        if (containsFolded(tag, query)) return true;
    }
    for (const auto& [key, value] : port.settings) {
        if (containsFolded(key, query) || containsFolded(value, query))
            return true;
    }
    return false;
}

}  // namespace

std::string_view platformName(Platform platform) noexcept {
    switch (platform) {
        case Platform::Windows: return "windows";
        case Platform::MacOS: return "macos";
        case Platform::Linux: return "linux";
        case Platform::RaspberryPi: return "raspberry_pi";
        case Platform::Unknown: return "unknown";
    }
    return "unknown";
}

std::optional<Platform> parsePlatform(std::string_view value) noexcept {
    if (value == "windows") return Platform::Windows;
    if (value == "macos") return Platform::MacOS;
    if (value == "linux") return Platform::Linux;
    if (value == "raspberry_pi") return Platform::RaspberryPi;
    if (value == "unknown") return Platform::Unknown;
    return std::nullopt;
}

std::string encodeProfile(const Profile& profile) {
    std::string output = "LUMEN-PORTDATA\t1\n";
    output += "profile\t" + escapeField(profile.id) + "\t" +
              escapeField(profile.name) + "\t" +
              std::string(platformName(profile.platform)) + "\n";

    for (const auto& [key, value] : profile.settings) {
        output += "profile-setting\t" + escapeField(key) + "\t" +
                  escapeField(value) + "\n";
    }

    for (const Port* port : canonicalPorts(profile)) {
        output += "port\t" + escapeField(port->id) + "\t" +
                  escapeField(port->name) + "\t" +
                  escapeField(port->protocol) + "\t" +
                  escapeField(port->endpoint) + "\t" +
                  std::to_string(port->universe) + "\t" +
                  (port->enabled ? "1" : "0") + "\t" +
                  escapeField(port->notes) + "\n";

        for (const auto& [key, value] : port->settings) {
            output += "port-setting\t" + escapeField(port->id) + "\t" +
                      escapeField(key) + "\t" + escapeField(value) + "\n";
        }

        auto tags = port->tags;
        std::sort(tags.begin(), tags.end());
        for (const auto& tag : tags) {
            output += "tag\t" + escapeField(port->id) + "\t" +
                      escapeField(tag) + "\n";
        }
    }
    return output;
}

DecodeResult decodeProfile(std::string_view encoded) {
    DecodeResult result;
    const auto fail = [&result](std::size_t line, std::string_view message) {
        result.error = "line " + std::to_string(line) + ": " +
                       std::string(message);
        return result;
    };

    std::size_t lineNumber = 0;
    std::size_t start = 0;
    bool headerSeen = false;
    bool profileSeen = false;

    while (start < encoded.size()) {
        ++lineNumber;
        const std::size_t end = encoded.find('\n', start);
        const std::size_t length =
            end == std::string_view::npos ? encoded.size() - start : end - start;
        std::string_view line = encoded.substr(start, length);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        start = end == std::string_view::npos ? encoded.size() : end + 1;

        if (!headerSeen) {
            if (line != "LUMEN-PORTDATA\t1")
                return fail(lineNumber, "invalid header");
            headerSeen = true;
            continue;
        }

        const auto fields = split(line, '\t');
        const auto field = [&fields](std::size_t index)
            -> std::optional<std::string> {
            if (index >= fields.size()) return std::nullopt;
            return unescapeField(fields[index]);
        };

        if (fields[0] == "profile") {
            if (profileSeen || fields.size() != 4)
                return fail(lineNumber, "invalid profile row");
            const auto id = field(1);
            const auto name = field(2);
            const auto platform = parsePlatform(fields[3]);
            if (!id || !name || !platform)
                return fail(lineNumber, "invalid profile field");
            result.profile.id = *id;
            result.profile.name = *name;
            result.profile.platform = *platform;
            profileSeen = true;
            continue;
        }

        if (!profileSeen) return fail(lineNumber, "profile row required first");

        if (fields[0] == "profile-setting") {
            if (fields.size() != 3)
                return fail(lineNumber, "invalid profile-setting row");
            const auto key = field(1);
            const auto value = field(2);
            if (!key || !value ||
                !result.profile.settings.emplace(*key, *value).second) {
                return fail(lineNumber, "invalid or duplicate profile setting");
            }
            continue;
        }

        if (fields[0] == "port") {
            if (fields.size() != 8)
                return fail(lineNumber, "invalid port row");
            const auto id = field(1);
            const auto name = field(2);
            const auto protocol = field(3);
            const auto endpoint = field(4);
            const auto notes = field(7);
            std::uint32_t universe = 0;
            const auto parsed = std::from_chars(
                fields[5].data(), fields[5].data() + fields[5].size(), universe);
            if (!id || !name || !protocol || !endpoint || !notes || id->empty() ||
                parsed.ec != std::errc{} ||
                parsed.ptr != fields[5].data() + fields[5].size() ||
                universe > UINT16_MAX ||
                (fields[6] != "0" && fields[6] != "1")) {
                return fail(lineNumber, "invalid port field");
            }
            const auto duplicate = std::find_if(
                result.profile.ports.begin(), result.profile.ports.end(),
                [&id](const Port& port) { return port.id == *id; });
            if (duplicate != result.profile.ports.end())
                return fail(lineNumber, "duplicate port ID");

            Port port;
            port.id = *id;
            port.name = *name;
            port.protocol = *protocol;
            port.endpoint = *endpoint;
            port.universe = static_cast<std::uint16_t>(universe);
            port.enabled = fields[6] == "1";
            port.notes = *notes;
            result.profile.ports.push_back(std::move(port));
            continue;
        }

        if (fields[0] == "port-setting") {
            if (fields.size() != 4)
                return fail(lineNumber, "invalid port-setting row");
            const auto id = field(1);
            const auto key = field(2);
            const auto value = field(3);
            if (!id || !key || !value)
                return fail(lineNumber, "invalid port-setting field");
            const auto port = std::find_if(
                result.profile.ports.begin(), result.profile.ports.end(),
                [&id](const Port& candidate) { return candidate.id == *id; });
            if (port == result.profile.ports.end() ||
                !port->settings.emplace(*key, *value).second) {
                return fail(lineNumber, "unknown port or duplicate setting");
            }
            continue;
        }

        if (fields[0] == "tag") {
            if (fields.size() != 3)
                return fail(lineNumber, "invalid tag row");
            const auto id = field(1);
            const auto tag = field(2);
            if (!id || !tag) return fail(lineNumber, "invalid tag field");
            const auto port = std::find_if(
                result.profile.ports.begin(), result.profile.ports.end(),
                [&id](const Port& candidate) { return candidate.id == *id; });
            if (port == result.profile.ports.end())
                return fail(lineNumber, "unknown port for tag");
            port->tags.push_back(*tag);
            continue;
        }

        return fail(lineNumber, "unknown row type");
    }

    if (!headerSeen || !profileSeen)
        return fail(lineNumber == 0 ? 1 : lineNumber, "incomplete profile");
    if (result.profile.id.empty())
        return fail(lineNumber, "profile ID is empty");
    return result;
}

bool mergeProfile(Profile& destination, const Profile& incoming) {
    if (destination.id.empty() && incoming.id.empty()) return false;
    if (!destination.id.empty() && !incoming.id.empty() &&
        destination.id != incoming.id) {
        return false;
    }

    for (std::size_t i = 0; i < incoming.ports.size(); ++i) {
        if (incoming.ports[i].id.empty()) return false;
        for (std::size_t j = i + 1; j < incoming.ports.size(); ++j) {
            if (incoming.ports[i].id == incoming.ports[j].id) return false;
        }
    }

    Profile merged = destination;
    if (merged.id.empty()) merged.id = incoming.id;
    if (!incoming.name.empty()) merged.name = incoming.name;
    if (incoming.platform != Platform::Unknown)
        merged.platform = incoming.platform;
    for (const auto& [key, value] : incoming.settings)
        merged.settings.insert_or_assign(key, value);

    for (const auto& incomingPort : incoming.ports) {
        const auto existing = std::find_if(
            merged.ports.begin(), merged.ports.end(),
            [&incomingPort](const Port& port) {
                return port.id == incomingPort.id;
            });
        if (existing == merged.ports.end()) {
            merged.ports.push_back(incomingPort);
        } else {
            *existing = incomingPort;
        }
    }

    destination = std::move(merged);
    return true;
}

bool ProfileRegistry::upsert(Profile profile) {
    if (profile.id.empty()) return false;
    const std::string key = profile.id;
    profiles_.insert_or_assign(key, std::move(profile));
    return true;
}

const Profile* ProfileRegistry::find(std::string_view id) const noexcept {
    const auto found = profiles_.find(id);
    return found == profiles_.end() ? nullptr : &found->second;
}

bool ProfileRegistry::erase(std::string_view id) {
    return profiles_.erase(std::string(id)) != 0;
}

std::vector<std::string> ProfileRegistry::ids() const {
    std::vector<std::string> result;
    result.reserve(profiles_.size());
    for (const auto& [id, profile] : profiles_) {
        (void)profile;
        result.push_back(id);
    }
    return result;
}

bool PresetCatalog::upsert(Preset preset) {
    if (preset.id.empty()) return false;
    const std::string key = preset.id;
    presets_.insert_or_assign(key, std::move(preset));
    return true;
}

const Preset* PresetCatalog::find(std::string_view id) const noexcept {
    const auto found = presets_.find(id);
    return found == presets_.end() ? nullptr : &found->second;
}

bool PresetCatalog::erase(std::string_view id) {
    return presets_.erase(std::string(id)) != 0;
}

std::vector<std::string> PresetCatalog::ids() const {
    std::vector<std::string> result;
    result.reserve(presets_.size());
    for (const auto& [id, preset] : presets_) {
        (void)preset;
        result.push_back(id);
    }
    return result;
}

bool applyPreset(Profile& destination, const Preset& preset) {
    Profile overlay = preset.profile;
    if (!destination.id.empty()) overlay.id = destination.id;
    return mergeProfile(destination, overlay);
}

bool TemplateCatalog::upsert(PortTemplate portTemplate) {
    if (portTemplate.id.empty()) return false;
    if (portTemplate.port.id.empty()) portTemplate.port.id = portTemplate.id;
    const std::string key = portTemplate.id;
    templates_.insert_or_assign(key, std::move(portTemplate));
    return true;
}

const PortTemplate* TemplateCatalog::find(std::string_view id) const noexcept {
    const auto found = templates_.find(id);
    return found == templates_.end() ? nullptr : &found->second;
}

bool TemplateCatalog::erase(std::string_view id) {
    return templates_.erase(std::string(id)) != 0;
}

std::vector<std::string> TemplateCatalog::ids() const {
    std::vector<std::string> result;
    result.reserve(templates_.size());
    for (const auto& [id, portTemplate] : templates_) {
        (void)portTemplate;
        result.push_back(id);
    }
    return result;
}

bool applyTemplate(Profile& destination, const PortTemplate& portTemplate) {
    Port port = portTemplate.port;
    if (port.id.empty()) port.id = portTemplate.id;
    if (port.id.empty()) return false;
    const auto existing = std::find_if(
        destination.ports.begin(), destination.ports.end(),
        [&port](const Port& candidate) { return candidate.id == port.id; });
    if (existing == destination.ports.end())
        destination.ports.push_back(std::move(port));
    else
        *existing = std::move(port);
    return true;
}

std::vector<Port> searchPorts(const Profile& profile,
                              const PortFilter& filter) {
    std::vector<Port> result;
    const bool profileMatches =
        !filter.text.empty() && profileTextMatches(profile, filter.text);

    for (const auto& port : profile.ports) {
        if (filter.protocol &&
            !equalsFolded(port.protocol, *filter.protocol)) {
            continue;
        }
        if (filter.enabled && port.enabled != *filter.enabled) continue;
        if (filter.universe && port.universe != *filter.universe) continue;
        if (!filter.text.empty() && !profileMatches &&
            !portTextMatches(port, filter.text)) {
            continue;
        }
        result.push_back(port);
    }
    return result;
}

void sortPorts(Profile& profile, SortKey key, bool ascending) {
    const auto less = [key, ascending](const Port& left, const Port& right) {
        int order = 0;
        switch (key) {
            case SortKey::Id:
                order = foldAscii(left.id).compare(foldAscii(right.id));
                break;
            case SortKey::Name:
                order = foldAscii(left.name).compare(foldAscii(right.name));
                break;
            case SortKey::Protocol:
                order = foldAscii(left.protocol).compare(foldAscii(right.protocol));
                break;
            case SortKey::Endpoint:
                order = foldAscii(left.endpoint).compare(foldAscii(right.endpoint));
                break;
            case SortKey::Universe:
                order = left.universe < right.universe
                            ? -1
                            : (left.universe > right.universe ? 1 : 0);
                break;
        }
        if (order == 0) return left.id < right.id;
        return ascending ? order < 0 : order > 0;
    };
    std::stable_sort(profile.ports.begin(), profile.ports.end(), less);
}

std::string renderReport(const Profile& profile) {
    std::string output = "LUMEN PORTDATA REPORT\n";
    output += "Profile: " + escapeField(profile.id) + " | " +
              escapeField(profile.name) + " | " +
              std::string(platformName(profile.platform)) + "\n";
    output += "Ports: " + std::to_string(profile.ports.size()) + "\n";
    output += "Profile settings:\n";
    if (profile.settings.empty()) {
        output += "  (none)\n";
    } else {
        for (const auto& [key, value] : profile.settings) {
            output += "  " + escapeField(key) + "=" + escapeField(value) + "\n";
        }
    }

    output += "Ports:\n";
    output +=
        "  ID | Name | Protocol | Endpoint | Universe | Enabled | Notes | Tags "
        "| Settings\n";
    for (const Port* port : canonicalPorts(profile)) {
        output += "  " + escapeField(port->id) + " | " +
                  escapeField(port->name) + " | " +
                  escapeField(port->protocol) + " | " +
                  escapeField(port->endpoint) + " | " +
                  std::to_string(port->universe) + " | " +
                  (port->enabled ? "yes" : "no") + " | " +
                  escapeField(port->notes) + " | " + joinTags(*port) + " | " +
                  joinSettings(port->settings) + "\n";
    }
    return output;
}

std::string renderPrint(const Profile& profile) {
    return renderReport(profile);
}

}  // namespace lumen::portdata

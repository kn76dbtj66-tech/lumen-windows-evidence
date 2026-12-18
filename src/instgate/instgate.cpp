#include "lumen/instgate/instgate.hpp"

#include <algorithm>
#include <charconv>
#include <set>
#include <sstream>
#include <utility>

namespace lumen::instgate {
namespace {

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool unreserved(unsigned char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_' ||
           c == '.' || c == '~';
}

std::string encode_component(std::string_view input) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    result.reserve(input.size());
    for (unsigned char c : input) {
        if (unreserved(c)) {
            result.push_back(static_cast<char>(c));
        } else {
            result.push_back('%');
            result.push_back(digits[c >> 4]);
            result.push_back(digits[c & 15]);
        }
    }
    return result;
}

std::optional<std::string> decode_component(std::string_view input) {
    std::string result;
    result.reserve(input.size());
    for (std::size_t i = 0; i < input.size(); ++i) {
        if (input[i] != '%') {
            result.push_back(input[i]);
            continue;
        }
        if (i + 2 >= input.size()) return std::nullopt;
        const int high = hex_value(input[i + 1]);
        const int low = hex_value(input[i + 2]);
        if (high < 0 || low < 0) return std::nullopt;
        result.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    return result;
}

std::optional<std::vector<std::string_view>> split_tabs(
    std::string_view input, std::size_t expected) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    for (;;) {
        const std::size_t tab = input.find('\t', start);
        fields.push_back(input.substr(
            start, tab == std::string_view::npos ? tab : tab - start));
        if (tab == std::string_view::npos) break;
        start = tab + 1;
    }
    if (fields.size() != expected) return std::nullopt;
    return fields;
}

std::string fold_ascii(std::string_view value) {
    std::string result(value);
    for (char& c : result) {
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    }
    return result;
}

bool contains_folded(std::string_view value, std::string_view query) {
    return fold_ascii(value).find(fold_ascii(query)) != std::string::npos;
}

bool matches(const Package& package, std::string_view query,
             SearchScope scope) {
    if (scope == SearchScope::id) {
        return contains_folded(package.id, query);
    }
    if (scope == SearchScope::tags) {
        return std::any_of(package.tags.begin(), package.tags.end(),
                           [query](const std::string& tag) {
                               return contains_folded(tag, query);
                           });
    }
    if (contains_folded(package.id, query) ||
        contains_folded(package.name, query) ||
        contains_folded(package.version, query) ||
        contains_folded(package.publisher, query) ||
        contains_folded(package.install_dir, query) ||
        contains_folded(package.uninstall.display_name, query)) {
        return true;
    }
    for (const auto& tag : package.tags) {
        if (contains_folded(tag, query)) return true;
    }
    for (const auto& section : package.sections) {
        if (contains_folded(section.name, query)) return true;
        for (const auto& directive : section.directives) {
            if (contains_folded(directive, query)) return true;
        }
    }
    for (const auto& payload : package.payloads) {
        if (contains_folded(payload.path, query) ||
            contains_folded(payload.checksum, query)) {
            return true;
        }
    }
    for (const auto& shortcut : package.shortcuts) {
        if (contains_folded(shortcut.name, query) ||
            contains_folded(shortcut.target, query) ||
            contains_folded(shortcut.arguments, query)) {
            return true;
        }
    }
    return false;
}

template <typename T>
void append_unique(std::vector<T>& destination, const std::vector<T>& source) {
    for (const auto& value : source) {
        if (std::find(destination.begin(), destination.end(), value) ==
            destination.end()) {
            destination.push_back(value);
        }
    }
}

void sort_unique(std::vector<std::string>& values) {
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end()), values.end());
}

void set_error(std::string* error, std::string message) {
    if (error != nullptr) *error = std::move(message);
}

std::string signing_name(SigningState state) {
    switch (state) {
        case SigningState::unsigned_package: return "unsigned";
        case SigningState::signed_package: return "signed";
        case SigningState::invalid: return "invalid";
    }
    return "invalid";
}

}  // namespace

Readiness evaluate(const Package& package) {
    Readiness result;
    if (package.id.empty()) result.blockers.emplace_back("missing-id");
    if (package.name.empty()) result.blockers.emplace_back("missing-name");
    if (package.version.empty()) result.blockers.emplace_back("missing-version");

    bool has_setup = false;
    std::set<std::string, std::less<>> section_names;
    for (const auto& section : package.sections) {
        const std::string folded = fold_ascii(section.name);
        if (folded == "setup") has_setup = true;
        if (section.name.empty()) {
            result.blockers.emplace_back("section-name-empty");
        } else if (!section_names.insert(folded).second) {
            result.blockers.emplace_back("duplicate-section:" + section.name);
        }
        if (section.directives.empty()) {
            result.blockers.emplace_back("section-no-directives:" + section.name);
        }
    }
    if (!has_setup) result.blockers.emplace_back("missing-setup-section");

    if (package.payloads.empty()) result.blockers.emplace_back("no-payload");
    std::set<std::string, std::less<>> payload_paths;
    for (const auto& payload : package.payloads) {
        if (payload.path.empty()) {
            result.blockers.emplace_back("payload-path-empty");
        } else if (!payload_paths.insert(fold_ascii(payload.path)).second) {
            result.blockers.emplace_back("duplicate-payload:" + payload.path);
        }
        if (payload.size_bytes == 0) {
            result.blockers.emplace_back("payload-size-zero:" + payload.path);
        }
    }

    if (package.signing == SigningState::unsigned_package) {
        result.blockers.emplace_back("signing-unsigned");
    } else if (package.signing != SigningState::signed_package) {
        result.blockers.emplace_back("signing-invalid");
    }
    if (!package.uninstall.enabled) {
        result.blockers.emplace_back("uninstall-disabled");
    } else if (package.uninstall.display_name.empty()) {
        result.blockers.emplace_back("uninstall-name-missing");
    }
    for (const auto& shortcut : package.shortcuts) {
        if (shortcut.name.empty()) result.blockers.emplace_back("shortcut-name-empty");
        if (shortcut.target.empty()) {
            result.blockers.emplace_back("shortcut-target-empty");
        }
    }

    result.ready = result.blockers.empty();
    result.status = result.ready ? "CONFIGURATION_READY_DEMO_ONLY"
                                 : "CONFIGURATION_BLOCKED_DEMO_ONLY";
    return result;
}

std::string encode_package(const Package& package) {
    std::string result = "LUMEN_INSTGATE_PACKAGE_V1\n";
    result += "id=" + encode_component(package.id) + "\n";
    result += "name=" + encode_component(package.name) + "\n";
    result += "version=" + encode_component(package.version) + "\n";
    result += "publisher=" + encode_component(package.publisher) + "\n";
    result += "install_dir=" + encode_component(package.install_dir) + "\n";
    result += "signing=" + signing_name(package.signing) + "\n";
    result += std::string("uninstall.enabled=") +
              (package.uninstall.enabled ? "1\n" : "0\n");
    result += "uninstall.display_name=" +
              encode_component(package.uninstall.display_name) + "\n";
    result += std::string("uninstall.remove_data=") +
              (package.uninstall.remove_data ? "1\n" : "0\n");

    auto tags = package.tags;
    sort_unique(tags);
    for (const auto& tag : tags) {
        result += "tag=" + encode_component(tag) + "\n";
    }
    for (const auto& section : package.sections) {
        result += "section=" + encode_component(section.name) + "\n";
        for (const auto& directive : section.directives) {
            result += "directive=" + encode_component(directive) + "\n";
        }
    }
    for (const auto& payload : package.payloads) {
        result += "payload=" + encode_component(payload.path) + "\t" +
                  std::to_string(payload.size_bytes) + "\t" +
                  encode_component(payload.checksum) + "\n";
    }
    for (const auto& shortcut : package.shortcuts) {
        result += "shortcut=" + encode_component(shortcut.name) + "\t" +
                  encode_component(shortcut.target) + "\t" +
                  encode_component(shortcut.arguments) + "\n";
    }
    return result;
}

std::optional<Package> decode_package(std::string_view encoded,
                                      std::string* error) {
    auto fail = [error](std::string message) -> std::optional<Package> {
        set_error(error, std::move(message));
        return std::nullopt;
    };

    std::istringstream input{std::string(encoded)};
    std::string line;
    if (!std::getline(input, line) || line != "LUMEN_INSTGATE_PACKAGE_V1") {
        return fail("invalid package header");
    }

    Package package;
    std::set<std::string, std::less<>> seen;
    std::optional<std::size_t> current_section;
    auto once = [&seen](std::string_view key) {
        return seen.emplace(std::string(key)).second;
    };

    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) return fail("invalid package field");
        const std::string_view key(line.data(), equals);
        const std::string_view value(line.data() + equals + 1,
                                     line.size() - equals - 1);

        if (key == "id" || key == "name" || key == "version" ||
            key == "publisher" || key == "install_dir" ||
            key == "uninstall.display_name") {
            if (!once(key)) return fail("duplicate singleton field");
            auto decoded = decode_component(value);
            if (!decoded) return fail("invalid field escape");
            if (key == "id") package.id = std::move(*decoded);
            else if (key == "name") package.name = std::move(*decoded);
            else if (key == "version") package.version = std::move(*decoded);
            else if (key == "publisher") package.publisher = std::move(*decoded);
            else if (key == "install_dir") package.install_dir = std::move(*decoded);
            else package.uninstall.display_name = std::move(*decoded);
        } else if (key == "signing") {
            if (!once(key)) return fail("duplicate singleton field");
            if (value == "unsigned") {
                package.signing = SigningState::unsigned_package;
            } else if (value == "signed") {
                package.signing = SigningState::signed_package;
            } else if (value == "invalid") {
                package.signing = SigningState::invalid;
            } else {
                return fail("invalid signing state");
            }
        } else if (key == "uninstall.enabled" ||
                   key == "uninstall.remove_data") {
            if (!once(key)) return fail("duplicate singleton field");
            if (value != "0" && value != "1") {
                return fail("invalid boolean field");
            }
            const bool flag = value == "1";
            if (key == "uninstall.enabled") package.uninstall.enabled = flag;
            else package.uninstall.remove_data = flag;
        } else if (key == "tag") {
            auto decoded = decode_component(value);
            if (!decoded) return fail("invalid tag escape");
            package.tags.push_back(std::move(*decoded));
        } else if (key == "section") {
            auto decoded = decode_component(value);
            if (!decoded) return fail("invalid section escape");
            package.sections.push_back({std::move(*decoded), {}});
            current_section = package.sections.size() - 1;
        } else if (key == "directive") {
            if (!current_section) return fail("directive before section");
            auto decoded = decode_component(value);
            if (!decoded) return fail("invalid directive escape");
            package.sections[*current_section].directives.push_back(
                std::move(*decoded));
        } else if (key == "payload") {
            const auto fields = split_tabs(value, 3);
            if (!fields) return fail("invalid payload record");
            auto path = decode_component((*fields)[0]);
            auto checksum = decode_component((*fields)[2]);
            if (!path || !checksum) return fail("invalid payload escape");
            std::uint64_t size = 0;
            const auto parsed = std::from_chars(
                (*fields)[1].data(),
                (*fields)[1].data() + (*fields)[1].size(), size);
            if (parsed.ec != std::errc{} ||
                parsed.ptr != (*fields)[1].data() + (*fields)[1].size()) {
                return fail("invalid payload size");
            }
            package.payloads.push_back(
                {std::move(*path), size, std::move(*checksum)});
        } else if (key == "shortcut") {
            const auto fields = split_tabs(value, 3);
            if (!fields) return fail("invalid shortcut record");
            auto name = decode_component((*fields)[0]);
            auto target = decode_component((*fields)[1]);
            auto arguments = decode_component((*fields)[2]);
            if (!name || !target || !arguments) {
                return fail("invalid shortcut escape");
            }
            package.shortcuts.push_back({std::move(*name), std::move(*target),
                                         std::move(*arguments)});
        } else {
            return fail("unknown package field");
        }
    }
    if (error != nullptr) error->clear();
    return package;
}

bool Registry::add_package(Package package) {
    if (package.id.empty()) return false;
    const std::string id = package.id;
    return packages_.emplace(id, std::move(package)).second;
}

bool Registry::merge_package(const Package& incoming) {
    if (incoming.id.empty()) return false;
    auto found = packages_.find(incoming.id);
    if (found == packages_.end()) return add_package(incoming);

    Package& current = found->second;
    if (!incoming.name.empty()) current.name = incoming.name;
    if (!incoming.version.empty()) current.version = incoming.version;
    if (!incoming.publisher.empty()) current.publisher = incoming.publisher;
    if (!incoming.install_dir.empty()) current.install_dir = incoming.install_dir;
    current.signing = incoming.signing;
    current.uninstall = incoming.uninstall;
    append_unique(current.tags, incoming.tags);
    append_unique(current.sections, incoming.sections);
    append_unique(current.payloads, incoming.payloads);
    append_unique(current.shortcuts, incoming.shortcuts);
    sort_unique(current.tags);
    return true;
}

bool Registry::erase_package(std::string_view id) {
    return packages_.erase(std::string(id)) != 0;
}

const Package* Registry::find_package(std::string_view id) const {
    const auto found = packages_.find(id);
    return found == packages_.end() ? nullptr : &found->second;
}

std::vector<Package> Registry::packages() const {
    std::vector<Package> result;
    result.reserve(packages_.size());
    for (const auto& [id, package] : packages_) {
        (void)id;
        result.push_back(package);
    }
    return result;
}

std::vector<Package> Registry::search(
    std::string_view query, SearchScope scope,
    std::optional<bool> ready_only) const {
    std::vector<Package> result;
    for (const auto& [id, package] : packages_) {
        (void)id;
        if (!matches(package, query, scope)) continue;
        if (ready_only && evaluate(package).ready != *ready_only) continue;
        result.push_back(package);
    }
    return result;
}

std::vector<Package> Registry::sorted(SortKey key, bool ascending) const {
    auto result = packages();
    auto less_primary = [key](const Package& left, const Package& right) {
        switch (key) {
            case SortKey::id: return left.id < right.id;
            case SortKey::name: return left.name < right.name;
            case SortKey::version: return left.version < right.version;
            case SortKey::signing:
                return static_cast<int>(left.signing) <
                       static_cast<int>(right.signing);
            case SortKey::readiness:
                return evaluate(left).ready < evaluate(right).ready;
        }
        return false;
    };
    std::sort(result.begin(), result.end(),
              [&less_primary, ascending](const Package& left,
                                         const Package& right) {
                  const bool left_first = less_primary(left, right);
                  const bool right_first = less_primary(right, left);
                  if (left_first != right_first) {
                      return ascending ? left_first : right_first;
                  }
                  return left.id < right.id;
              });
    return result;
}

bool Registry::add_preset(Preset preset) {
    if (preset.id.empty()) return false;
    const std::string id = preset.id;
    return presets_.emplace(id, std::move(preset)).second;
}

bool Registry::add_template(InstallerTemplate value) {
    if (value.id.empty()) return false;
    const std::string id = value.id;
    return templates_.emplace(id, std::move(value)).second;
}

const Preset* Registry::find_preset(std::string_view id) const {
    const auto found = presets_.find(id);
    return found == presets_.end() ? nullptr : &found->second;
}

const InstallerTemplate* Registry::find_template(std::string_view id) const {
    const auto found = templates_.find(id);
    return found == templates_.end() ? nullptr : &found->second;
}

std::vector<Preset> Registry::presets() const {
    std::vector<Preset> result;
    result.reserve(presets_.size());
    for (const auto& [id, preset] : presets_) {
        (void)id;
        result.push_back(preset);
    }
    return result;
}

std::vector<InstallerTemplate> Registry::templates() const {
    std::vector<InstallerTemplate> result;
    result.reserve(templates_.size());
    for (const auto& [id, value] : templates_) {
        (void)id;
        result.push_back(value);
    }
    return result;
}

bool Registry::apply_preset(Package& package, std::string_view preset_id) const {
    const Preset* preset = find_preset(preset_id);
    if (preset == nullptr) return false;
    if (!preset->defaults.install_dir.empty()) {
        package.install_dir = preset->defaults.install_dir;
    }
    if (!preset->defaults.sections.empty()) {
        package.sections = preset->defaults.sections;
    }
    append_unique(package.tags, preset->defaults.tags);
    sort_unique(package.tags);
    return true;
}

std::optional<Package> Registry::instantiate_template(
    std::string_view template_id, std::string_view package_id) const {
    const InstallerTemplate* value = find_template(template_id);
    if (value == nullptr || package_id.empty()) return std::nullopt;
    Package result = value->defaults;
    result.id = std::string(package_id);
    if (result.name.empty()) result.name = value->name;
    if (result.uninstall.display_name.empty()) {
        result.uninstall.display_name = result.name;
    }
    return result;
}

std::string Registry::encode() const {
    std::string result = "LUMEN_INSTGATE_REGISTRY_V1\n";
    for (const auto& [id, package] : packages_) {
        (void)id;
        result += "package=" + encode_component(encode_package(package)) + "\n";
    }
    for (const auto& [id, preset] : presets_) {
        (void)id;
        result += "preset=" + encode_component(preset.id) + "\t" +
                  encode_component(preset.name) + "\t" +
                  encode_component(encode_package(preset.defaults)) + "\n";
    }
    for (const auto& [id, value] : templates_) {
        (void)id;
        result += "template=" + encode_component(value.id) + "\t" +
                  encode_component(value.name) + "\t" +
                  encode_component(encode_package(value.defaults)) + "\n";
    }
    return result;
}

std::optional<Registry> Registry::decode(std::string_view encoded,
                                         std::string* error) {
    auto fail = [error](std::string message) -> std::optional<Registry> {
        set_error(error, std::move(message));
        return std::nullopt;
    };

    std::istringstream input{std::string(encoded)};
    std::string line;
    if (!std::getline(input, line) || line != "LUMEN_INSTGATE_REGISTRY_V1") {
        return fail("invalid registry header");
    }

    Registry registry;
    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::size_t equals = line.find('=');
        if (equals == std::string::npos) return fail("invalid registry field");
        const std::string_view key(line.data(), equals);
        const std::string_view value(line.data() + equals + 1,
                                     line.size() - equals - 1);
        if (key == "package") {
            auto record = decode_component(value);
            if (!record) return fail("invalid package record escape");
            std::string nested_error;
            auto package = decode_package(*record, &nested_error);
            if (!package) return fail("invalid package record: " + nested_error);
            if (!registry.add_package(std::move(*package))) {
                return fail("duplicate or empty package ID");
            }
        } else if (key == "preset" || key == "template") {
            const auto fields = split_tabs(value, 3);
            if (!fields) return fail("invalid preset or template record");
            auto id = decode_component((*fields)[0]);
            auto name = decode_component((*fields)[1]);
            auto record = decode_component((*fields)[2]);
            if (!id || !name || !record) {
                return fail("invalid preset or template escape");
            }
            std::string nested_error;
            auto defaults = decode_package(*record, &nested_error);
            if (!defaults) {
                return fail("invalid preset or template package: " +
                            nested_error);
            }
            bool added = false;
            if (key == "preset") {
                added = registry.add_preset(
                    {std::move(*id), std::move(*name), std::move(*defaults)});
            } else {
                added = registry.add_template(
                    {std::move(*id), std::move(*name), std::move(*defaults)});
            }
            if (!added) return fail("duplicate or empty preset/template ID");
        } else {
            return fail("unknown registry field");
        }
    }
    if (error != nullptr) error->clear();
    return registry;
}

}  // namespace lumen::instgate

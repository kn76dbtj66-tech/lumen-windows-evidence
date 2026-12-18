#include "lumen/qtgate/qtgate.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <utility>

namespace lumen::qtgate {
namespace {

bool safe_char(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
           c == '~';
}

std::string escape(std::string_view value) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (unsigned char c : value) {
        if (safe_char(c)) {
            result.push_back(static_cast<char>(c));
        } else {
            result.push_back('%');
            result.push_back(hex[c >> 4]);
            result.push_back(hex[c & 15]);
        }
    }
    return result;
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool unescape(std::string_view raw, std::string& result) {
    result.clear();
    for (std::size_t i = 0; i < raw.size(); ++i) {
        const auto c = static_cast<unsigned char>(raw[i]);
        if (raw[i] == '%') {
            if (i + 2 >= raw.size()) return false;
            const int high = hex_value(raw[i + 1]);
            const int low = hex_value(raw[i + 2]);
            if (high < 0 || low < 0) return false;
            result.push_back(static_cast<char>(high * 16 + low));
            i += 2;
        } else {
            if (!safe_char(c)) return false;
            result.push_back(static_cast<char>(c));
        }
    }
    return true;
}

std::vector<std::string_view> split(std::string_view value, char separator) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = value.find(separator, start);
        if (end == std::string_view::npos) {
            parts.push_back(value.substr(start));
            break;
        }
        parts.push_back(value.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

std::string encode_list(const std::vector<std::string>& values) {
    std::string result;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) result.push_back(',');
        result += escape(values[i]);
    }
    return result;
}

std::string encode_tags(const std::vector<std::string>& tags) {
    auto sorted = tags;
    std::sort(sorted.begin(), sorted.end());
    return encode_list(sorted);
}

std::optional<std::vector<std::string>> decode_list(std::string_view raw) {
    std::vector<std::string> result;
    if (raw.empty()) return result;
    for (const auto part : split(raw, ',')) {
        if (part.empty()) return std::nullopt;
        std::string decoded;
        if (!unescape(part, decoded)) return std::nullopt;
        result.push_back(std::move(decoded));
    }
    return result;
}

bool parse_bool(std::string_view raw, bool& value) {
    if (raw == "0") {
        value = false;
        return true;
    }
    if (raw == "1") {
        value = true;
        return true;
    }
    return false;
}

std::string lower_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (unsigned char c : value) {
        result.push_back(static_cast<char>(std::tolower(c)));
    }
    return result;
}

template <typename T>
bool upsert_by_id(std::vector<T>& rows, T row) {
    if (row.id.empty()) return false;
    const auto it = std::find_if(rows.begin(), rows.end(),
                                 [&](const T& existing) {
                                     return existing.id == row.id;
                                 });
    if (it == rows.end()) {
        rows.push_back(std::move(row));
    } else {
        *it = std::move(row);
    }
    return true;
}

template <typename T>
bool has_id(const std::vector<T>& rows, std::string_view id) {
    return std::any_of(rows.begin(), rows.end(),
                       [&](const T& row) { return row.id == id; });
}

template <typename T>
bool erase_by_id(std::vector<T>& rows, std::string_view id) {
    const auto old_size = rows.size();
    rows.erase(std::remove_if(rows.begin(), rows.end(),
                              [&](const T& row) { return row.id == id; }),
               rows.end());
    return rows.size() != old_size;
}

template <typename T>
void append_sorted(std::ostringstream& out, std::vector<std::string> lines) {
    (void)sizeof(T);
    std::sort(lines.begin(), lines.end());
    for (const auto& line : lines) out << line << '\n';
}

std::string bool_text(bool value) {
    return value ? "1" : "0";
}

bool allowed(Availability filter, bool available) {
    return filter == Availability::any ||
           (filter == Availability::available && available) ||
           (filter == Availability::unavailable && !available);
}

bool kind_matches(const SearchOptions& options, RecordKind kind) {
    return !options.kind || *options.kind == kind;
}

}  // namespace

std::vector<Preset> windows_templates() {
    return {Preset{"windows-quick3d",
                   "Windows Quick3D deployment",
                   {"Quick3D", "ShaderTools"},
                   {"platforms/qwindows"},
                   {"windeployqt", "Qt6Core.dll", "Qt6Quick3D.dll"}}};
}

Registry make_windows_template() {
    Registry registry;
    registry.presets = windows_templates();
    registry.selected_preset = "windows-quick3d";
    return registry;
}

bool upsert(Registry& registry, KitRecord record) {
    return upsert_by_id(registry.kits, std::move(record));
}

bool upsert(Registry& registry, ModuleRecord record) {
    return upsert_by_id(registry.modules, std::move(record));
}

bool upsert(Registry& registry, PluginRecord record) {
    return upsert_by_id(registry.plugins, std::move(record));
}

bool upsert(Registry& registry, ArtifactRecord record) {
    return upsert_by_id(registry.artifacts, std::move(record));
}

bool upsert(Registry& registry, Preset preset) {
    return upsert_by_id(registry.presets, std::move(preset));
}

void merge(Registry& destination, const Registry& incoming) {
    for (const auto& row : incoming.kits) upsert(destination, row);
    for (const auto& row : incoming.modules) upsert(destination, row);
    for (const auto& row : incoming.plugins) upsert(destination, row);
    for (const auto& row : incoming.artifacts) upsert(destination, row);
    for (const auto& row : incoming.presets) upsert(destination, row);
    if (!incoming.selected_kit.empty()) {
        destination.selected_kit = incoming.selected_kit;
    }
    if (!incoming.selected_preset.empty()) {
        destination.selected_preset = incoming.selected_preset;
    }
}

bool erase(Registry& registry, RecordKind kind, std::string_view id) {
    switch (kind) {
        case RecordKind::kit: return erase_by_id(registry.kits, id);
        case RecordKind::module: return erase_by_id(registry.modules, id);
        case RecordKind::plugin: return erase_by_id(registry.plugins, id);
        case RecordKind::artifact: return erase_by_id(registry.artifacts, id);
    }
    return false;
}

Readiness evaluate(const Registry& registry) {
    Readiness result;
    const auto kit_it = std::find_if(
        registry.kits.begin(), registry.kits.end(),
        [&](const KitRecord& kit) { return kit.id == registry.selected_kit; });
    const KitRecord* kit =
        kit_it == registry.kits.end() ? nullptr : &*kit_it;

    if (registry.selected_kit.empty()) {
        result.blockers.push_back("No kit selected.");
    } else if (kit == nullptr) {
        result.blockers.push_back("Selected kit is missing.");
    } else {
        if (!kit->available) result.blockers.push_back("Selected kit is unavailable.");
        if (!kit->windows_target) result.blockers.push_back("Kit is not a Windows target.");
        if (lower_ascii(kit->compiler).find("msvc") == std::string::npos) {
            result.blockers.push_back("Kit compiler is not MSVC.");
        }
        if (kit->qt_version.empty()) result.blockers.push_back("Kit Qt version is empty.");
    }

    const auto preset_it = std::find_if(
        registry.presets.begin(), registry.presets.end(),
        [&](const Preset& preset) { return preset.id == registry.selected_preset; });
    const Preset* preset =
        preset_it == registry.presets.end() ? nullptr : &*preset_it;
    if (registry.selected_preset.empty()) {
        result.blockers.push_back("No preset selected.");
    } else if (preset == nullptr) {
        result.blockers.push_back("Selected preset is missing.");
    }

    if (preset != nullptr) {
        const auto check_records =
            [&](const std::vector<std::string>& required, const auto& rows,
                std::string_view label, auto is_available) {
                for (const auto& name : required) {
                    bool exists = false;
                    bool active = false;
                    bool compatible = false;
                    for (const auto& row : rows) {
                        if (row.name != name) continue;
                        exists = true;
                        if (is_available(row)) {
                            active = true;
                            if (kit == nullptr || kit->qt_version.empty() ||
                                row.qt_version == kit->qt_version) {
                                compatible = true;
                            }
                        }
                    }
                    const std::string item = std::string(label) + ": " + name;
                    if (!exists) {
                        result.blockers.push_back("Missing " + item + ".");
                    } else if (!active) {
                        result.blockers.push_back(item + " is unavailable.");
                    } else if (kit != nullptr && !kit->qt_version.empty() &&
                               !compatible) {
                        result.blockers.push_back(item + " Qt version mismatch.");
                    }
                }
            };
        check_records(preset->required_modules, registry.modules, "module",
                      [](const ModuleRecord& row) { return row.installed; });
        check_records(preset->required_plugins, registry.plugins, "plugin",
                      [](const PluginRecord& row) { return row.installed; });

        for (const auto& name : preset->required_artifacts) {
            bool exists = false;
            bool present = false;
            bool compatible = false;
            bool from_deployer = false;
            for (const auto& row : registry.artifacts) {
                if (row.name != name) continue;
                exists = true;
                if (!row.present) continue;
                present = true;
                if (kit == nullptr || kit->qt_version.empty() ||
                    row.qt_version == kit->qt_version) {
                    compatible = true;
                    if (name == "windeployqt" ||
                        lower_ascii(row.source).find("windeployqt") !=
                            std::string::npos) {
                        from_deployer = true;
                    }
                }
            }
            if (!exists) {
                result.blockers.push_back("Missing deployment artifact: " + name + ".");
            } else if (!present) {
                result.blockers.push_back("Deployment artifact is unavailable: " +
                                          name + ".");
            } else if (kit != nullptr && !kit->qt_version.empty() && !compatible) {
                result.blockers.push_back("Deployment artifact Qt version mismatch: " +
                                          name + ".");
            } else if (name != "windeployqt" && !from_deployer) {
                result.blockers.push_back("Artifact is not marked as windeployqt output: " +
                                          name + ".");
            }
        }
    }

    result.ready = result.blockers.empty();
    result.windows_execution_performed = false;
    result.note = result.ready
                      ? "Model gate is ready; Qt was not run on Windows."
                      : "Model gate is blocked; Qt was not run on Windows.";
    return result;
}

std::vector<SearchHit> search(const Registry& registry,
                              const SearchOptions& options) {
    std::vector<SearchHit> hits;
    const std::string query = lower_ascii(options.query);
    const auto add = [&](RecordKind kind, std::string_view id,
                         std::string_view name, std::string_view version,
                         bool available, const std::vector<std::string>& tags,
                         std::string_view extra) {
        if (!kind_matches(options, kind) ||
            !allowed(options.availability, available)) {
            return;
        }
        std::string searchable = std::string(name) + " " + std::string(id) +
                                 " " + std::string(version) + " " +
                                 std::string(extra);
        if (options.include_tags) {
            for (const auto& tag : tags) searchable += " " + tag;
        }
        if (!query.empty() &&
            lower_ascii(searchable).find(query) == std::string::npos) {
            return;
        }
        hits.push_back(SearchHit{kind, std::string(id), std::string(name),
                                 std::string(version), available, tags});
    };

    for (const auto& row : registry.kits) {
        add(RecordKind::kit, row.id, row.name, row.qt_version, row.available,
            row.tags, row.compiler);
    }
    for (const auto& row : registry.modules) {
        add(RecordKind::module, row.id, row.name, row.qt_version, row.installed,
            row.tags, {});
    }
    for (const auto& row : registry.plugins) {
        add(RecordKind::plugin, row.id, row.name, row.qt_version, row.installed,
            row.tags, {});
    }
    for (const auto& row : registry.artifacts) {
        add(RecordKind::artifact, row.id, row.name, row.qt_version, row.present,
            row.tags, row.source);
    }

    const auto key = [&](const SearchHit& hit) {
        switch (options.sort) {
            case SortKey::id: return lower_ascii(hit.id);
            case SortKey::qt_version: return lower_ascii(hit.qt_version);
            case SortKey::name: return lower_ascii(hit.name);
        }
        return lower_ascii(hit.name);
    };
    std::sort(hits.begin(), hits.end(), [&](const SearchHit& left,
                                            const SearchHit& right) {
        const std::string left_key = key(left);
        const std::string right_key = key(right);
        if (left_key != right_key) return left_key < right_key;
        if (left.id != right.id) return left.id < right.id;
        return static_cast<int>(left.kind) < static_cast<int>(right.kind);
    });
    return hits;
}

std::string encode(const Registry& registry) {
    std::ostringstream out;
    out << "QG1\nS|" << escape(registry.selected_kit) << '|'
        << escape(registry.selected_preset) << '\n';

    std::vector<std::string> rows;
    for (const auto& row : registry.presets) {
        rows.push_back("T|" + escape(row.id) + "|" + escape(row.name) + "|" +
                       encode_list(row.required_modules) + "|" +
                       encode_list(row.required_plugins) + "|" +
                       encode_list(row.required_artifacts));
    }
    append_sorted<Preset>(out, std::move(rows));

    rows.clear();
    for (const auto& row : registry.kits) {
        rows.push_back("K|" + escape(row.id) + "|" + escape(row.name) + "|" +
                       escape(row.qt_version) + "|" + escape(row.compiler) +
                       "|" + bool_text(row.available) + "|" +
                       bool_text(row.windows_target) + "|" +
                       encode_tags(row.tags));
    }
    append_sorted<KitRecord>(out, std::move(rows));

    rows.clear();
    for (const auto& row : registry.modules) {
        rows.push_back("M|" + escape(row.id) + "|" + escape(row.name) + "|" +
                       escape(row.qt_version) + "|" + bool_text(row.installed) +
                       "|" + encode_tags(row.tags));
    }
    append_sorted<ModuleRecord>(out, std::move(rows));

    rows.clear();
    for (const auto& row : registry.plugins) {
        rows.push_back("P|" + escape(row.id) + "|" + escape(row.name) + "|" +
                       escape(row.qt_version) + "|" + bool_text(row.installed) +
                       "|" + encode_tags(row.tags));
    }
    append_sorted<PluginRecord>(out, std::move(rows));

    rows.clear();
    for (const auto& row : registry.artifacts) {
        rows.push_back("A|" + escape(row.id) + "|" + escape(row.name) + "|" +
                       escape(row.qt_version) + "|" + escape(row.source) + "|" +
                       bool_text(row.present) + "|" + encode_tags(row.tags));
    }
    append_sorted<ArtifactRecord>(out, std::move(rows));
    return out.str();
}

DecodeResult decode(std::string_view text) {
    DecodeResult result;
    const auto fail = [&](std::string message) {
        result.error = std::move(message);
        return result;
    };
    if (text.empty()) return fail("Empty input.");

    const std::size_t first_end = text.find('\n');
    std::string_view header =
        first_end == std::string_view::npos ? text : text.substr(0, first_end);
    if (!header.empty() && header.back() == '\r') header.remove_suffix(1);
    if (header != "QG1") return fail("Unsupported header.");

    Registry registry;
    bool saw_selection = false;
    std::size_t position =
        first_end == std::string_view::npos ? text.size() : first_end + 1;
    while (position < text.size()) {
        const std::size_t end = text.find('\n', position);
        std::string_view line =
            end == std::string_view::npos
                ? text.substr(position)
                : text.substr(position, end - position);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        if (line.empty()) return fail("Blank row.");

        const auto fields = split(line, '|');
        if (fields[0] == "S") {
            if (saw_selection || fields.size() != 3) {
                return fail("Invalid selection row.");
            }
            if (!unescape(fields[1], registry.selected_kit) ||
                !unescape(fields[2], registry.selected_preset)) {
                return fail("Invalid selection encoding.");
            }
            saw_selection = true;
        } else if (fields[0] == "T") {
            if (fields.size() != 6) return fail("Invalid preset row.");
            Preset row;
            if (!unescape(fields[1], row.id) ||
                !unescape(fields[2], row.name)) {
                return fail("Invalid preset text.");
            }
            auto modules = decode_list(fields[3]);
            auto plugins = decode_list(fields[4]);
            auto artifacts = decode_list(fields[5]);
            if (!modules || !plugins || !artifacts || row.id.empty() ||
                has_id(registry.presets, row.id)) {
                return fail("Invalid or duplicate preset.");
            }
            row.required_modules = std::move(*modules);
            row.required_plugins = std::move(*plugins);
            row.required_artifacts = std::move(*artifacts);
            registry.presets.push_back(std::move(row));
        } else if (fields[0] == "K") {
            if (fields.size() != 8) return fail("Invalid kit row.");
            KitRecord row;
            if (!unescape(fields[1], row.id) ||
                !unescape(fields[2], row.name) ||
                !unescape(fields[3], row.qt_version) ||
                !unescape(fields[4], row.compiler) ||
                !parse_bool(fields[5], row.available) ||
                !parse_bool(fields[6], row.windows_target)) {
                return fail("Invalid kit field.");
            }
            auto tags = decode_list(fields[7]);
            if (!tags || row.id.empty() || has_id(registry.kits, row.id)) {
                return fail("Invalid or duplicate kit.");
            }
            row.tags = std::move(*tags);
            registry.kits.push_back(std::move(row));
        } else if (fields[0] == "M" || fields[0] == "P") {
            if (fields.size() != 6) return fail("Invalid module or plugin row.");
            std::string id;
            std::string name;
            std::string version;
            bool installed = false;
            if (!unescape(fields[1], id) || !unescape(fields[2], name) ||
                !unescape(fields[3], version) ||
                !parse_bool(fields[4], installed)) {
                return fail("Invalid module or plugin field.");
            }
            auto tags = decode_list(fields[5]);
            if (!tags || id.empty()) return fail("Invalid module or plugin tags.");
            if (fields[0] == "M") {
                if (has_id(registry.modules, id)) {
                    return fail("Duplicate module.");
                }
                registry.modules.push_back(
                    ModuleRecord{id, name, version, installed, std::move(*tags)});
            } else {
                if (has_id(registry.plugins, id)) {
                    return fail("Duplicate plugin.");
                }
                registry.plugins.push_back(
                    PluginRecord{id, name, version, installed, std::move(*tags)});
            }
        } else if (fields[0] == "A") {
            if (fields.size() != 7) return fail("Invalid artifact row.");
            ArtifactRecord row;
            if (!unescape(fields[1], row.id) ||
                !unescape(fields[2], row.name) ||
                !unescape(fields[3], row.qt_version) ||
                !unescape(fields[4], row.source) ||
                !parse_bool(fields[5], row.present)) {
                return fail("Invalid artifact field.");
            }
            auto tags = decode_list(fields[6]);
            if (!tags || row.id.empty() ||
                has_id(registry.artifacts, row.id)) {
                return fail("Invalid or duplicate artifact.");
            }
            row.tags = std::move(*tags);
            registry.artifacts.push_back(std::move(row));
        } else {
            return fail("Unknown row type.");
        }

        if (end == std::string_view::npos) break;
        position = end + 1;
    }

    if (!saw_selection) return fail("Missing selection row.");
    result.value = std::move(registry);
    return result;
}

}  // namespace lumen::qtgate

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::instgate {

// These records describe a local demo model. They perform no OS or file I/O.
enum class SigningState { unsigned_package, signed_package, invalid };

struct ScriptSection {
    std::string name;
    std::vector<std::string> directives;
    bool operator==(const ScriptSection&) const = default;
};

struct PayloadFile {
    std::string path;
    std::uint64_t size_bytes{0};
    std::string checksum;
    bool operator==(const PayloadFile&) const = default;
};

struct Shortcut {
    std::string name;
    std::string target;
    std::string arguments;
    bool operator==(const Shortcut&) const = default;
};

struct UninstallInfo {
    bool enabled{true};
    std::string display_name;
    bool remove_data{false};
    bool operator==(const UninstallInfo&) const = default;
};

struct Package {
    std::string id;
    std::string name;
    std::string version;
    std::string publisher;
    std::string install_dir;
    SigningState signing{SigningState::unsigned_package};
    UninstallInfo uninstall;
    std::vector<std::string> tags;
    std::vector<ScriptSection> sections;
    std::vector<PayloadFile> payloads;
    std::vector<Shortcut> shortcuts;
};

struct Preset {
    std::string id;
    std::string name;
    Package defaults;
};

struct InstallerTemplate {
    std::string id;
    std::string name;
    Package defaults;
};

struct Readiness {
    bool ready{false};
    std::vector<std::string> blockers;
    bool installer_built{false};
    bool installer_ran{false};
    std::string status{"MODEL_ONLY_NOT_BUILT_OR_RUN"};
};

enum class SearchScope { all, text, tags, id };
enum class SortKey { id, name, version, signing, readiness };

Readiness evaluate(const Package& package);
std::string encode_package(const Package& package);
std::optional<Package> decode_package(std::string_view encoded,
                                      std::string* error = nullptr);

class Registry {
public:
    // add rejects empty or duplicate IDs. merge appends unique list items,
    // unions and sorts tags, replaces nonempty strings, and replaces signing
    // and uninstall state. A missing ID is added.
    bool add_package(Package package);
    bool merge_package(const Package& package);
    bool erase_package(std::string_view id);
    const Package* find_package(std::string_view id) const;
    std::vector<Package> packages() const;

    // Text and all scopes search text fields and tags; tags scope searches
    // only tags. Results are returned in ascending ID order.
    std::vector<Package> search(
        std::string_view query = {},
        SearchScope scope = SearchScope::all,
        std::optional<bool> ready_only = std::nullopt) const;
    std::vector<Package> sorted(SortKey key = SortKey::name,
                                bool ascending = true) const;

    bool add_preset(Preset preset);
    bool add_template(InstallerTemplate value);
    const Preset* find_preset(std::string_view id) const;
    const InstallerTemplate* find_template(std::string_view id) const;
    std::vector<Preset> presets() const;
    std::vector<InstallerTemplate> templates() const;
    bool apply_preset(Package& package, std::string_view preset_id) const;
    std::optional<Package> instantiate_template(
        std::string_view template_id, std::string_view package_id) const;

    std::string encode() const;
    static std::optional<Registry> decode(std::string_view encoded,
                                          std::string* error = nullptr);

private:
    std::map<std::string, Package, std::less<>> packages_;
    std::map<std::string, Preset, std::less<>> presets_;
    std::map<std::string, InstallerTemplate, std::less<>> templates_;
};

}  // namespace lumen::instgate

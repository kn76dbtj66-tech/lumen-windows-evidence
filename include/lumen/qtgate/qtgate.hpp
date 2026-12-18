#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::qtgate {

enum class RecordKind { kit, module, plugin, artifact };
enum class Availability { any, available, unavailable };
enum class SortKey { name, id, qt_version };

struct KitRecord {
    std::string id;
    std::string name;
    std::string qt_version;
    std::string compiler;
    bool available = false;
    bool windows_target = true;
    std::vector<std::string> tags;

    bool operator==(const KitRecord&) const = default;
};

struct ModuleRecord {
    std::string id;
    std::string name;
    std::string qt_version;
    bool installed = false;
    std::vector<std::string> tags;

    bool operator==(const ModuleRecord&) const = default;
};

struct PluginRecord {
    std::string id;
    std::string name;
    std::string qt_version;
    bool installed = false;
    std::vector<std::string> tags;

    bool operator==(const PluginRecord&) const = default;
};

struct ArtifactRecord {
    std::string id;
    std::string name;
    std::string qt_version;
    std::string source;
    bool present = false;
    std::vector<std::string> tags;

    bool operator==(const ArtifactRecord&) const = default;
};

struct Preset {
    std::string id;
    std::string name;
    std::vector<std::string> required_modules;
    std::vector<std::string> required_plugins;
    std::vector<std::string> required_artifacts;

    bool operator==(const Preset&) const = default;
};

struct Registry {
    std::vector<KitRecord> kits;
    std::vector<ModuleRecord> modules;
    std::vector<PluginRecord> plugins;
    std::vector<ArtifactRecord> artifacts;
    std::vector<Preset> presets;
    std::string selected_kit;
    std::string selected_preset;
};

struct Readiness {
    bool ready = false;
    bool windows_execution_performed = false;
    std::vector<std::string> blockers;
    std::string note;
};

struct SearchOptions {
    std::string query;
    std::optional<RecordKind> kind;
    Availability availability = Availability::any;
    SortKey sort = SortKey::name;
    bool include_tags = true;
};

struct SearchHit {
    RecordKind kind = RecordKind::kit;
    std::string id;
    std::string name;
    std::string qt_version;
    bool available = false;
    std::vector<std::string> tags;
};

struct DecodeResult {
    std::optional<Registry> value;
    std::string error;

    bool ok() const noexcept { return value.has_value(); }
};

std::vector<Preset> windows_templates();
Registry make_windows_template();

bool upsert(Registry& registry, KitRecord record);
bool upsert(Registry& registry, ModuleRecord record);
bool upsert(Registry& registry, PluginRecord record);
bool upsert(Registry& registry, ArtifactRecord record);
bool upsert(Registry& registry, Preset preset);
void merge(Registry& destination, const Registry& incoming);
bool erase(Registry& registry, RecordKind kind, std::string_view id);

Readiness evaluate(const Registry& registry);
std::vector<SearchHit> search(const Registry& registry,
                              const SearchOptions& options = {});

std::string encode(const Registry& registry);
DecodeResult decode(std::string_view text);

}  // namespace lumen::qtgate

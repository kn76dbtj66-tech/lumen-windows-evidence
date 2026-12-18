#pragma once

#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::playdata {

using Fields = std::map<std::string, std::string, std::less<>>;

struct Status {
    bool ok = true;
    std::string error;

    explicit operator bool() const noexcept { return ok; }
};

template <typename T>
struct Result {
    std::optional<T> value;
    std::string error;

    explicit operator bool() const noexcept { return value.has_value(); }
};

struct Executor {
    std::string id;
    std::string name;
    std::string profile_id;
    std::string preset_id;
    bool enabled = true;
    Fields values;
};

struct Preset {
    std::string id;
    std::string name;
    std::string profile_id;
    Fields values;
};

struct Profile {
    std::string id;
    Fields values;
};

class Registry {
public:
    Status upsert(Executor executor);
    bool erase(std::string_view id);
    Executor* find(std::string_view id);
    const Executor* find(std::string_view id) const;
    std::vector<Executor> all() const;
    std::size_t size() const noexcept;

private:
    std::map<std::string, Executor, std::less<>> items_;
};

class PresetLibrary {
public:
    Status upsert(Preset preset);
    bool erase(std::string_view id);
    Preset* find(std::string_view id);
    const Preset* find(std::string_view id) const;
    std::vector<Preset> all() const;
    std::size_t size() const noexcept;

private:
    std::map<std::string, Preset, std::less<>> items_;
};

struct Surface {
    Registry executors;
    PresetLibrary presets;
};

struct ExecutorQuery {
    std::string text;
    std::string profile_id;
    std::string preset_id;
    std::optional<bool> enabled;
};

struct PresetQuery {
    std::string text;
    std::string profile_id;
};

enum class ExecutorSort { Id, Name, Profile, Preset, Enabled };
enum class PresetSort { Id, Name, Profile };

std::vector<Executor> search_executors(
    const Registry& registry,
    const ExecutorQuery& query = {},
    ExecutorSort sort = ExecutorSort::Id,
    bool ascending = true);

std::vector<Preset> search_presets(
    const PresetLibrary& library,
    const PresetQuery& query = {},
    PresetSort sort = PresetSort::Id,
    bool ascending = true);

Status apply_preset(Executor& executor, const Preset& preset);
Preset capture_preset(std::string id, std::string name, const Executor& executor);

Result<std::string> encode_surface(const Surface& surface);
Result<Surface> decode_surface(std::string_view encoded);
Result<std::string> encode_profile(const Profile& profile);
Result<Profile> decode_profile(std::string_view encoded);

} // namespace lumen::playdata

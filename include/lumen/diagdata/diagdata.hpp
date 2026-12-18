#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::diagdata {

struct Metric {
    std::string name;
    std::uint64_t value = 0;
    std::string unit;

    bool operator==(const Metric&) const = default;
};

struct Snapshot {
    std::string id;
    std::uint64_t captured_at_ms = 0;
    std::vector<Metric> metrics;
    std::vector<std::string> tags;

    bool operator==(const Snapshot&) const = default;
};

enum class SortKey {
    id,
    captured_at
};

struct Filter {
    std::string query;
    std::string tag;
    std::optional<std::uint64_t> since_ms;
    std::optional<std::uint64_t> until_ms;
    SortKey sort_by = SortKey::id;
    bool descending = false;

    bool operator==(const Filter&) const = default;
};

// A named, reusable search/filter/sort recipe.
struct Preset {
    std::string name;
    Filter filter;

    bool operator==(const Preset&) const = default;
};

struct Profile {
    std::string name;
    std::vector<Snapshot> snapshots;
    std::vector<Preset> presets;

    bool operator==(const Profile&) const = default;
};

// Canonicalizes record order and rejects invalid or duplicate identifiers.
bool normalize(Profile& profile, std::string* error = nullptr);

class SnapshotRegistry {
public:
    bool upsert(Snapshot snapshot, std::string* error = nullptr);
    bool erase(std::string_view id);
    const Snapshot* find(std::string_view id) const;
    std::size_t size() const noexcept;
    void clear() noexcept;

    std::vector<Snapshot> query(const Filter& filter = {}) const;

private:
    std::map<std::string, Snapshot, std::less<>> snapshots_;
};

bool upsert_preset(Profile& profile, Preset preset,
                   std::string* error = nullptr);
const Preset* find_preset(const Profile& profile, std::string_view name);
std::vector<Snapshot> apply_preset(const SnapshotRegistry& registry,
                                   const Preset& preset);

// Empty output signals an invalid profile; error receives a brief explanation.
std::string encode_profile(const Profile& profile,
                          std::string* error = nullptr);

// Decoding is transactional: output changes only when the whole profile is valid.
bool decode_profile(std::string_view encoded, Profile& output,
                    std::string* error = nullptr);

}  // namespace lumen::diagdata

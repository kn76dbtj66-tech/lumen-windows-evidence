#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::piarm {

struct Profile {
    std::string id;
    std::string name;
    std::string toolchain;
    std::string target;
    std::string compiler_version;
    std::string sysroot;
    std::string configuration;
    std::string artifact_name;
    std::string artifact_payload;
    std::uint64_t artifact_size = 0;
    std::string artifact_sha256;
    std::string created_utc;
    std::vector<std::string> tags;
    std::string evidence_kind = "synthetic";
};

struct Preset {
    std::string id;
    std::string name;
    std::string toolchain;
    std::string target;
    std::string compiler_version;
    std::string sysroot;
    std::string configuration;
    std::vector<std::string> tags;
};

struct Validation {
    bool ok = false;
    std::string message;

    explicit operator bool() const noexcept {
        return ok;
    }
};

enum class SortKey {
    id,
    name,
    toolchain,
    target,
    created_utc
};

struct SearchOptions {
    std::string text;
    std::string toolchain;
    std::string target;
    std::vector<std::string> required_tags;
    bool include_tags = true;
    SortKey sort_key = SortKey::id;
    bool descending = false;
};

std::string sha256(std::string_view bytes);
Validation validate_profile(const Profile& profile);
std::string encode_profile(const Profile& profile);
bool decode_profile(std::string_view encoded, Profile& profile,
                    std::string* error = nullptr);

const std::vector<Preset>& presets();

std::optional<Profile> make_profile_from_preset(
    std::string_view preset_id, std::string id, std::string name,
    std::string artifact_name, std::string artifact_payload,
    std::string created_utc);

class Registry {
public:
    bool add(Profile profile, std::string* error = nullptr);
    bool erase(std::string_view id);
    const Profile* find(std::string_view id) const;
    std::size_t size() const noexcept;

    std::vector<Profile> all() const;
    std::vector<Profile> search(const SearchOptions& options = {}) const;

    std::string export_all() const;
    // Imports transactionally: imported IDs replace matching entries; other
    // existing entries are retained.
    bool import_all(std::string_view encoded, std::string* error = nullptr);

private:
    std::map<std::string, Profile, std::less<>> entries_;
};

} // namespace lumen::piarm

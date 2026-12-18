#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::outdata {

inline constexpr std::size_t universe_slots = 512;

enum class ByteOrder { BigEndian, LittleEndian };
enum class SortField { Name, Id, Universe };

struct Universe {
    std::uint16_t id = 0;
    std::string name;
};

struct Channel {
    std::string name;
    std::uint16_t slot = 0; // One-based.
    std::uint8_t width = 1; // One or two bytes.
};

struct Profile {
    std::string id;
    std::string name;
    std::uint16_t universe_id = 0;
    ByteOrder byte_order = ByteOrder::BigEndian;
    std::vector<Channel> channels;
};

using ChannelValues = std::map<std::string, std::uint16_t, std::less<>>;

struct Preset {
    std::string id;
    std::string name;
    std::string profile_id;
    ChannelValues values;
};

struct Template {
    std::string id;
    std::string name;
    ByteOrder byte_order = ByteOrder::BigEndian;
    std::vector<Channel> channels;
};

struct Document {
    // Runtime state. Imports always start OFF; exports always record OFF.
    bool output_enabled = false;
    std::vector<Universe> universes;
    std::vector<Profile> profiles;
    std::vector<Preset> presets;
    std::vector<Template> templates;
};

struct ProfileQuery {
    std::string text;
    std::optional<std::uint16_t> universe_id;
    SortField sort_by = SortField::Name;
    bool descending = false;
};

struct EncodedProfile {
    std::array<std::uint8_t, universe_slots> slots{};
};

bool validate(const Document& document, std::string* error = nullptr);
bool register_universe(Document& document, Universe universe,
                       std::string* error = nullptr);
bool unregister_universe(Document& document, std::uint16_t id,
                         std::string* error = nullptr);
bool apply_template(Profile& profile, const Template& value,
                    std::string* error = nullptr);

std::vector<Profile> search_profiles(const Document& document,
                                     const ProfileQuery& query);

bool encode_profile(const Profile& profile, const ChannelValues& values,
                    EncodedProfile& encoded, std::string* error = nullptr);
bool decode_profile(const Profile& profile, const EncodedProfile& encoded,
                    ChannelValues& values, std::string* error = nullptr);

void set_output_enabled(Document& document, bool enabled) noexcept;
bool export_document(const Document& document, std::string& encoded,
                     std::string* error = nullptr);
bool import_document(std::string_view encoded, Document& document,
                     std::string* error = nullptr);

} // namespace lumen::outdata

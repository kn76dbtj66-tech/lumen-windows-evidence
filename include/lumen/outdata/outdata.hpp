#pragma once

#include <array>
#include <cstddef>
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
// Values 0..2 are the original C ABI sort indices; depth sorts
// are appended, never renumbered.
enum class SortField { Name, Id, Universe, Registry, Favorite, Channels };

struct Universe {
    std::uint16_t id = 0;
    std::string name;
};

struct Channel {
    std::string name;
    std::uint16_t slot = 0; // One-based.
    std::uint8_t width = 1; // One or two bytes.
};

// Depth (S25.91): locked profiles refuse edit/remove/move/
// rename/batch (except explicit unlock)/apply-template/
// import-replace; favorite filters/sorts; note is an operator
// annotation; tags drive search/batch/AI scoring. Profiles are
// layout data only: nothing here opens an adapter or transmits.
struct Profile {
    std::string id;
    std::string name;
    std::uint16_t universe_id = 0;
    ByteOrder byte_order = ByteOrder::BigEndian;
    std::vector<Channel> channels;
    std::vector<std::string> tags;
    bool locked{};
    bool favorite{};
    std::string note{};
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
    // Runtime state. Imports always start OFF; exports always
    // record safety OFF; enabling is refused by the bridge/C
    // interlock (no enable path, TX OFF).
    bool output_enabled = false;
    std::vector<Universe> universes;
    std::vector<Profile> profiles;
    std::vector<Preset> presets;
    std::vector<Template> templates;
    // Registry (drag) order of profile ids; empty = profile
    // vector order (legacy documents), otherwise a permutation.
    std::vector<std::string> profile_order;
};

struct ProfileQuery {
    std::string text;
    std::optional<std::uint16_t> universe_id;
    SortField sort_by = SortField::Name;
    bool descending = false;
    std::string tag;
    bool favorites_only{};
    bool locked_only{};
};

struct EncodedProfile {
    std::array<std::uint8_t, universe_slots> slots{};
};

enum class ImportPolicy { Reject, SkipExisting, ReplaceUnlocked, RenameIncoming };
struct ImportResult { std::size_t added{}; std::size_t replaced{};
    std::size_t renamed{}; std::size_t skipped{}; bool valid{}; };
struct BatchResult { std::size_t changed{}; std::size_t locked{};
    std::size_t missing{}; std::size_t skipped{}; bool valid{}; };
struct OutputStats { std::size_t universes{}; std::size_t profiles{};
    std::size_t presets{}; std::size_t templates{};
    std::size_t locked{}; std::size_t favorites{};
    std::size_t issue_count{}; std::vector<std::string> diagnostics; };

bool validate(const Document& document, std::string* error = nullptr);
bool register_universe(Document& document, Universe universe,
                       std::string* error = nullptr);
bool unregister_universe(Document& document, std::uint16_t id,
                         std::string* error = nullptr);
bool apply_template(Profile& profile, const Template& value,
                    std::string* error = nullptr);

std::vector<Profile> search_profiles(const Document& document,
                                     const ProfileQuery& query);
std::vector<std::string> registry_order(const Document& document);

bool encode_profile(const Profile& profile, const ChannelValues& values,
                    EncodedProfile& encoded, std::string* error = nullptr);
bool decode_profile(const Profile& profile, const EncodedProfile& encoded,
                    ChannelValues& values, std::string* error = nullptr);

void set_output_enabled(Document& document, bool enabled) noexcept;
// Codec /2 carries profile meta (tags/locked/favorite/note) +
// registry order; /1 payloads still decode with default meta.
// Safety row is always OFF on export and must be OFF on import.
bool export_document(const Document& document, std::string& encoded,
                     std::string* error = nullptr);
bool import_document(std::string_view encoded, Document& document,
                     std::string* error = nullptr);
bool import_policy(std::string_view encoded, Document& document,
                   ImportPolicy policy, ImportResult* result = nullptr,
                   std::string* error = nullptr);

// Depth operations (locked-safe; explicit unlock reaches locked).
bool set_locked(Document& document, std::string_view id, bool value,
                std::string* error = nullptr);
bool set_favorite(Document& document, std::string_view id, bool value,
                  std::string* error = nullptr);
bool set_note(Document& document, std::string_view id, std::string note,
              std::string* error = nullptr);
bool set_tags(Document& document, std::string_view id,
              std::vector<std::string> tags, std::string* error = nullptr);
bool move_profile(Document& document, std::string_view id,
                  std::size_t new_index, std::string* error = nullptr);
bool rename_profile(Document& document, std::string_view id,
                    std::string new_id, std::string* error = nullptr);
std::optional<Profile> duplicate_profile(Document& document,
                                         std::string_view id,
                                         std::string new_id,
                                         std::string* error = nullptr);
// op: delete|add-tag|remove-tag|prefix-name|favorite|lock|
//     set-universe|set-byte-order (value_int = universe / 0 BE 1 LE)
BatchResult batch_profiles(Document& document,
                           const std::vector<std::string>& ids,
                           std::string_view op, std::string_view value_text,
                           int value_int, std::string* error = nullptr);
OutputStats stats(const Document& document);
std::size_t favorite_tag_hits(const Document& document,
                              const std::vector<std::string>& tags);
std::optional<std::string> report(const Document& document, int format,
                                  std::string* error = nullptr);
// User templates: create from a profile, rename, instantiate as
// a new profile on a chosen universe (layout data only).
bool add_template_from_profile(Document& document, std::string template_id,
                               std::string name, std::string_view profile_id,
                               std::string* error = nullptr);
bool rename_template(Document& document, std::string_view template_id,
                     std::string new_name, std::string* error = nullptr);
bool instantiate_template(Document& document, std::string_view template_id,
                          std::string profile_id, std::string name,
                          std::uint16_t universe_id,
                          Profile* created = nullptr,
                          std::string* error = nullptr);

// AI hooks: deterministic output-profile proposal from purpose
// keyword (dimmer/house/rgb/rgbw/moving/strobe/laser/custom),
// scored purpose recognition + favorite-tag overlap + universe
// fit; teach-rejected signatures excluded, variant shifts slots.
// Apply = validated undoable insert at the bridge; the proposal
// is layout data only, output stays OFF, an ON request is
// refused by the interlock, TX OFF.
struct ProfileRequest { std::string purpose; std::vector<std::string> tags;
    std::uint16_t universe_id = 0; bool favorite{}; };
struct ProfileProposal { bool valid{}; Profile profile; int score{};
    std::string rationale; std::string explain; };
struct TeachFeedback { std::size_t accepted{}; std::size_t rejected{};
    std::size_t edited{}; std::vector<std::string> rejected_signatures; };
std::string profile_signature(const Profile& profile);
ProfileProposal propose_profile(const Document& document,
                                const ProfileRequest& request,
                                const TeachFeedback& teach = {});
std::string preview_profile(const Document& document, const Profile& profile);

} // namespace lumen::outdata

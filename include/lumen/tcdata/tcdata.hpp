#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::tcdata {

struct Timecode {
    std::uint32_t hours{0};
    std::uint32_t minutes{0};
    std::uint32_t seconds{0};
    std::uint32_t frames{0};

    friend bool operator==(const Timecode&, const Timecode&) = default;
};

struct EncodeProfile {
    std::uint32_t fps_num{30};
    std::uint32_t fps_den{1};
    bool drop_frame{false};

    friend bool operator==(const EncodeProfile&, const EncodeProfile&) = default;
};

enum class ProfilePreset {
    Film24,
    Pal25,
    Ntsc30,
    Ntsc2997,
    Ntsc2997Drop,
    Film60
};

std::string_view profile_preset_name(ProfilePreset preset);
EncodeProfile profile_preset(ProfilePreset preset);
bool profile_preset(std::string_view name, EncodeProfile& output);

bool valid_profile(const EncodeProfile& profile, std::string* error = nullptr);
std::string encode_profile(const EncodeProfile& profile,
                           std::string* error = nullptr);
bool decode_profile(std::string_view encoded, EncodeProfile& output,
                    std::string* error = nullptr);

bool valid_timecode(const Timecode& timecode, const EncodeProfile& profile,
                    std::string* error = nullptr);
bool encode_timecode(const Timecode& timecode, const EncodeProfile& profile,
                     std::string& output, std::string* error = nullptr);
bool decode_timecode(std::string_view encoded, const EncodeProfile& profile,
                     Timecode& output, std::string* error = nullptr);

// Data only: no timecode device/source is read, no cue is
// fired, no output path exists. Depth (S23.91): locked cues/
// templates refuse edit/remove/move/rename/batch (except
// explicit unlock)/import-replace; favorite filters/sorts;
// note is an operator annotation; tags drive search/batch/AI.
struct Cue {
    std::string id;
    std::string label;
    Timecode timecode{};
    bool enabled{true};
    std::vector<std::string> tags;
    bool locked{};
    bool favorite{};
    std::string note{};

    friend bool operator==(const Cue&, const Cue&) = default;
};

enum class CueTemplatePreset {
    Opening,
    Intermission,
    Finale
};

std::string_view cue_template_name(CueTemplatePreset preset);
Cue cue_template(CueTemplatePreset preset, std::string id);

struct CueTemplate {
    std::string id;
    std::string name;
    std::string label;
    Timecode timecode{};
    bool enabled{true};
    std::vector<std::string> tags;
    bool locked{};
    bool favorite{};
    std::string note{};
    friend bool operator==(const CueTemplate&, const CueTemplate&) = default;
};

struct CueFilter {
    std::string text;
    std::optional<bool> enabled;
    std::optional<Timecode> from;
    std::optional<Timecode> through;
    std::vector<std::string> tags_any;
    bool favorites_only{};
    bool locked_only{};
};

// Values 0..2 are the original C ABI sort indices; depth
// sorts are appended, never renumbered.
enum class SortField {
    Id,
    Label,
    Timecode,
    Registry,
    Favorite
};

enum class ImportPolicy { Reject, SkipExisting, ReplaceUnlocked,
                          RenameIncoming };
struct ImportResult { std::size_t added{}; std::size_t replaced{};
    std::size_t renamed{}; std::size_t skipped{}; bool valid{}; };
struct BatchResult { std::size_t changed{}; std::size_t locked{};
    std::size_t missing{}; std::size_t skipped{}; bool valid{}; };
struct TcStats { std::size_t cues{}; std::size_t enabled{};
    std::size_t templates{}; std::size_t locked{};
    std::size_t favorites{}; std::size_t issue_count{};
    std::vector<std::string> diagnostics; };

enum class SortDirection {
    Ascending,
    Descending
};

class CueRegistry {
public:
    explicit CueRegistry(EncodeProfile profile = {});

    const EncodeProfile& profile() const noexcept;
    bool set_profile(const EncodeProfile& profile,
                     std::string* error = nullptr);

    bool add(Cue cue, std::string* error = nullptr);
    bool upsert(Cue cue, std::string* error = nullptr);
    bool erase(std::string_view id);
    const Cue* find(std::string_view id) const noexcept;

    std::size_t size() const noexcept;
    std::vector<Cue> query(
        const CueFilter& filter = {},
        SortField sort = SortField::Id,
        SortDirection direction = SortDirection::Ascending) const;

    std::string export_text() const;
    bool import_text(std::string_view text, std::string* error = nullptr);

    // Depth operations (locked-safe; explicit unlock reaches locked).
    const CueTemplate* find_template(std::string_view id) const noexcept;
    std::vector<CueTemplate> templates() const;
    std::vector<std::string> registry_order() const;
    bool set_locked(std::string_view id, bool value, std::string* error = nullptr);
    bool set_favorite(std::string_view id, bool value, std::string* error = nullptr);
    bool set_note(std::string_view id, std::string note, std::string* error = nullptr);
    bool set_tags(std::string_view id, std::vector<std::string> tags, std::string* error = nullptr);
    bool move_cue(std::string_view id, std::size_t new_index, std::string* error = nullptr);
    bool rename_cue(std::string_view id, std::string new_id, std::string* error = nullptr);
    bool duplicate_cue(std::string_view id, std::string new_id, std::string* error = nullptr);
    bool upsert_template(CueTemplate tpl, std::string* error = nullptr);
    bool erase_template(std::string_view id, std::string* error = nullptr);
    bool rename_template(std::string_view id, std::string new_name, std::string* error = nullptr);
    bool add_template_from_cue(std::string template_id, std::string name,
                               std::string_view cue_id, std::string* error = nullptr);
    bool apply_user_template(std::string_view template_id, std::string cue_id,
                             std::string* error = nullptr);
    // op: delete|add-tag|remove-tag|prefix-label|favorite|lock|
    //     enable|disable|shift-seconds (value_int = seconds)
    BatchResult batch_cues(const std::vector<std::string>& ids,
                           std::string_view op, std::string_view value_text,
                           int value_int, std::string* error = nullptr);
    TcStats stats() const;
    std::size_t favorite_tag_hits(const std::vector<std::string>& tags) const;
    std::optional<std::string> report(int format, std::string* error = nullptr) const;
    bool import_policy(std::string_view text, ImportPolicy policy,
                       ImportResult* result = nullptr, std::string* error = nullptr);

private:
    EncodeProfile profile_;
    std::map<std::string, Cue, std::less<>> cues_;
    std::map<std::string, CueTemplate, std::less<>> templates_;
    std::vector<std::string> order_;
};

// AI hooks: deterministic cue proposal from a purpose keyword
// (opening/act/intermission/finale/encore/custom), scored
// purpose recognition + favorite-tag overlap + free-slot fit
// at the profile (drop-frame validated); teach-rejected
// signatures excluded, variant shifts +60 s. Apply = validated
// undoable insert at the bridge; registry data only, no device
// read, no cue fired, output blocked, TX OFF.
struct CueRequest { std::string purpose;
    std::vector<std::string> tags; bool favorite{}; };
struct CueProposal { bool valid{}; Cue cue; int score{};
    std::string rationale; std::string explain; };
struct TeachFeedback { std::size_t accepted{}; std::size_t rejected{};
    std::size_t edited{}; std::vector<std::string> rejected_signatures; };
std::string cue_signature(const Cue& cue);
CueProposal propose_cue(const CueRegistry& registry,
                        const CueRequest& request,
                        const TeachFeedback& teach = {});
std::string preview_cue(const CueRegistry& registry, const Cue& cue);

}  // namespace lumen::tcdata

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

struct Cue {
    std::string id;
    std::string label;
    Timecode timecode{};
    bool enabled{true};
    std::vector<std::string> tags;

    friend bool operator==(const Cue&, const Cue&) = default;
};

enum class CueTemplatePreset {
    Opening,
    Intermission,
    Finale
};

std::string_view cue_template_name(CueTemplatePreset preset);
Cue cue_template(CueTemplatePreset preset, std::string id);

struct CueFilter {
    std::string text;
    std::optional<bool> enabled;
    std::optional<Timecode> from;
    std::optional<Timecode> through;
    std::vector<std::string> tags_any;
};

enum class SortField {
    Id,
    Label,
    Timecode
};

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

private:
    EncodeProfile profile_;
    std::map<std::string, Cue, std::less<>> cues_;
};

}  // namespace lumen::tcdata

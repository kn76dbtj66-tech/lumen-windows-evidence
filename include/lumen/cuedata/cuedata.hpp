#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::cuedata {

enum class TrackingMode {
    Tracking,
    CueOnly,
    Block
};

std::string_view to_string(TrackingMode mode) noexcept;
std::optional<TrackingMode> tracking_mode_from_string(std::string_view value) noexcept;

struct TimingProfile {
    std::string name;
    std::uint32_t fade_in_ms = 0;
    std::uint32_t fade_out_ms = 0;
    std::uint32_t wait_ms = 0;
    TrackingMode tracking = TrackingMode::Tracking;

    bool operator==(const TimingProfile&) const = default;
};

std::string encode_profile(const TimingProfile& profile);
std::optional<TimingProfile> decode_profile(std::string_view encoded);

struct Cue {
    std::uint32_t number = 0;
    std::string label;
    std::string notes;
    std::uint32_t fade_in_ms = 0;
    std::uint32_t fade_out_ms = 0;
    std::uint32_t wait_ms = 0;
    TrackingMode tracking = TrackingMode::Tracking;

    bool operator==(const Cue&) const = default;
};

struct CueList {
    std::string id;
    std::string name;
    std::vector<Cue> cues;

    bool operator==(const CueList&) const = default;
};

struct CueTemplate {
    std::string name;
    std::string default_label;
    std::string notes;
    TimingProfile profile;
};

std::vector<TimingProfile> timing_presets();
bool apply_timing_preset(Cue& cue, std::string_view preset_name);
std::vector<CueTemplate> cue_templates();
std::optional<Cue> instantiate_template(
    std::string_view template_name,
    std::uint32_t number,
    std::string_view label = {});

enum class CueSort {
    NumberAscending,
    NumberDescending,
    NameAscending,
    DurationAscending,
    DurationDescending,
    ListAscending
};

struct CueFilter {
    std::string text;
    std::optional<std::string> list_id;
    std::optional<std::uint32_t> minimum_number;
    std::optional<std::uint32_t> maximum_number;
    std::optional<TrackingMode> tracking;
};

struct CueMatch {
    std::string list_id;
    std::string list_name;
    Cue cue;

    bool operator==(const CueMatch&) const = default;
};

class Registry {
public:
    bool add_list(CueList list);
    bool remove_list(std::string_view id);
    const CueList* get(std::string_view id) const noexcept;
    std::vector<std::string> list_ids() const;

    bool add_cue(std::string_view list_id, Cue cue);
    bool update_cue(std::string_view list_id, Cue cue);
    bool remove_cue(std::string_view list_id, std::uint32_t number);

    std::vector<CueMatch> search(
        const CueFilter& filter = {},
        CueSort sort = CueSort::NumberAscending) const;

    std::optional<std::string> export_list(std::string_view id) const;
    bool import_list(std::string_view encoded);

private:
    std::map<std::string, CueList, std::less<>> lists_;
};

} // namespace lumen::cuedata

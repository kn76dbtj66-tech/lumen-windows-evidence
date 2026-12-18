#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::dirdata {

struct DirectorStyle {
    std::string id;
    std::string name;
    std::string description;

    bool operator==(const DirectorStyle&) const = default;
};

struct DirectorProfile {
    std::string id;
    std::string name;
    std::string style_id;
    std::uint16_t bpm{120};
    std::uint8_t intensity{50};
    std::vector<std::string> tags;
    std::string notes;
    bool locked{false};    // locked: no edit/remove/move/batch/apply
    bool favorite{false};

    bool operator==(const DirectorProfile&) const = default;
};

struct DirectorPreset {
    std::string id;
    std::string name;
    std::string style_id;
    std::uint16_t bpm{120};
    std::uint8_t intensity{50};
    std::vector<std::string> tags;
    std::string notes;
};

struct SearchOptions {
    std::string text;
    std::optional<std::string> style_id;
    std::optional<std::uint16_t> min_bpm;
    std::optional<std::uint16_t> max_bpm;
    std::optional<std::string> tag;
    bool favorites_only{false};
    bool locked_only{false};
};

enum class ProfileSort {
    id,
    name,
    style,
    bpm,
    intensity,
    registry  // operator drag-reorder order
};

enum class ImportPolicy {
    reject_duplicates,
    skip_existing,
    replace_existing,  // locked existing profiles are never replaced
    rename_incoming
};

enum class ReportFormat { text, csv, markdown };
enum class TeachMode { accepted, rejected, edited };

struct BatchResult {
    std::size_t changed{0};
    std::size_t skipped_locked{0};
    std::size_t missing{0};
};

// Teach/usage counters per profile (AI hooks): recorded only via
// apply_intent()/teach(), never by direct mutation from outside.
struct ProfileFeedback {
    std::size_t usage_count{0};
    int last_used_day{-1};
    std::size_t accepted{0};
    std::size_t rejected{0};
    std::size_t edited{0};
    bool operator==(const ProfileFeedback&) const = default;
};

// AI intent preview/apply result. Applying an intent records
// usage only: physical output stays blocked (TX OFF) and the
// caller must still enable output explicitly elsewhere.
struct Intent {
    bool valid{false};
    std::string profile_id;
    std::string style_id;
    std::uint16_t bpm{0};
    std::uint8_t intensity{0};
    double confidence{0.0};
    std::string explanation;
    bool physical_output_blocked{true};
};

struct Stats {
    std::size_t profiles{0};
    std::size_t styles{0};
    std::size_t presets{0};
    std::size_t locked{0};
    std::size_t favorites{0};
    double average_bpm{0.0};
    double average_intensity{0.0};
    std::size_t usage_total{0};
    std::size_t teach_accepted{0};
    std::size_t teach_rejected{0};
    std::size_t teach_edited{0};
    // Diagnostics: profiles without tags + presets whose style
    // does not exist (possible via the raw preset registry).
    std::size_t issue_count{0};
};

struct ImportSummary {
    bool header_valid{false};
    std::size_t imported{0};
    std::size_t rejected{0};
    std::size_t skipped{0};
    std::size_t replaced{0};
    std::size_t renamed{0};
    std::vector<std::string> errors;
};

class StyleRegistry {
public:
    bool add(DirectorStyle style);
    bool erase(std::string_view id);
    const DirectorStyle* find(std::string_view id) const;
    std::vector<DirectorStyle> all() const;

private:
    std::map<std::string, DirectorStyle, std::less<>> entries_;
};

class PresetLibrary {
public:
    bool add(DirectorPreset preset);
    bool erase(std::string_view id);
    const DirectorPreset* find(std::string_view id) const;
    std::vector<DirectorPreset> all() const;
    std::optional<DirectorProfile> instantiate(
        std::string_view preset_id,
        std::string new_id,
        std::string new_name) const;

private:
    std::map<std::string, DirectorPreset, std::less<>> entries_;
};

class DirectorData {
public:
    StyleRegistry& styles() noexcept;
    const StyleRegistry& styles() const noexcept;
    PresetLibrary& presets() noexcept;
    const PresetLibrary& presets() const noexcept;

    // save() refuses to overwrite a locked profile (unlock via
    // set_locked first); erase()/move() refuse locked profiles.
    bool save(DirectorProfile profile);
    bool erase(std::string_view id);
    const DirectorProfile* find(std::string_view id) const;
    std::size_t size() const noexcept;

    // Registry (drag-reorder) order of profile ids.
    std::vector<std::string> order() const;
    bool move(std::string_view id, std::size_t new_index);
    bool duplicate(std::string_view id, std::string new_id,
                   std::string new_name);
    bool set_locked(std::string_view id, bool locked);
    bool set_favorite(std::string_view id, bool favorite);

    // Batch ops: locked profiles are skipped and counted,
    // unknown ids are counted missing, never silently dropped.
    BatchResult batch_remove(const std::vector<std::string>& ids);
    BatchResult batch_add_tag(const std::vector<std::string>& ids,
                              std::string_view tag);
    BatchResult batch_remove_tag(const std::vector<std::string>& ids,
                                 std::string_view tag);
    BatchResult batch_set_intensity(
        const std::vector<std::string>& ids, std::uint8_t intensity);
    BatchResult batch_set_favorite(const std::vector<std::string>& ids,
                                   bool favorite);
    BatchResult batch_prefix_name(const std::vector<std::string>& ids,
                                  std::string_view prefix);

    // AI hooks (read = search/find/stats; suggest = propose;
    // preview = preview_apply; apply = apply_intent, validated
    // and usage-only; teach = teach; explain = explain_intent).
    Stats stats() const;
    ProfileFeedback feedback(std::string_view id) const;
    // Best unlocked, not teach-rejected profile for a style /
    // target bpm / minimum intensity; invalid Intent if none.
    Intent propose(std::string_view style_id, std::uint16_t target_bpm,
                   std::uint8_t min_intensity = 0) const;
    Intent preview_apply(std::string_view id) const;
    Intent apply_intent(std::string_view id, int day);
    bool teach(std::string_view id, TeachMode mode);
    std::string explain_intent(std::string_view id) const;
    // Snapshot restore of counters/order (C-layer envelope):
    // validated against existing profiles, all-or-nothing.
    bool restore_feedback(std::string_view id, ProfileFeedback value);
    bool restore_order(const std::vector<std::string>& order);

    std::string report(ReportFormat format) const;

    std::vector<DirectorProfile> search(
        const SearchOptions& options = {},
        ProfileSort sort = ProfileSort::name,
        bool descending = false) const;

    std::string export_text() const;
    ImportSummary import_text(
        std::string_view text,
        ImportPolicy policy = ImportPolicy::reject_duplicates);

private:
    StyleRegistry styles_;
    PresetLibrary presets_;
    std::map<std::string, DirectorProfile, std::less<>> profiles_;
    std::vector<std::string> order_;
    std::map<std::string, ProfileFeedback, std::less<>> feedback_;
};

std::optional<std::string> encode_profile(const DirectorProfile& profile);
std::optional<DirectorProfile> decode_profile(std::string_view encoded);

} // namespace lumen::dirdata

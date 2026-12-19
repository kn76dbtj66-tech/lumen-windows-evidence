#include "lumen/dirdata/dirdata.hpp"

#include <cmath>
#include <algorithm>
#include <charconv>
#include <system_error>
#include <unordered_set>
#include <utility>

namespace lumen::dirdata {
namespace {

bool ascii_unreserved(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '-' || c == '_' ||
           c == '.' || c == '~';
}

std::string encode_component(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char c : value) {
        if (ascii_unreserved(c)) {
            result.push_back(static_cast<char>(c));
        } else {
            result.push_back('%');
            result.push_back(hex[c >> 4U]);
            result.push_back(hex[c & 0x0FU]);
        }
    }
    return result;
}

int hex_value(unsigned char c) {
    if (c >= '0' && c <= '9') {
        return static_cast<int>(c - '0');
    }
    if (c >= 'A' && c <= 'F') {
        return static_cast<int>(c - 'A') + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return static_cast<int>(c - 'a') + 10;
    }
    return -1;
}

bool decode_component(std::string_view value, std::string& result) {
    result.clear();
    for (std::size_t i = 0; i < value.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(value[i]);
        if (c != '%') {
            result.push_back(static_cast<char>(c));
            continue;
        }
        if (i + 2U >= value.size()) {
            return false;
        }
        const int high = hex_value(static_cast<unsigned char>(value[i + 1U]));
        const int low = hex_value(static_cast<unsigned char>(value[i + 2U]));
        if (high < 0 || low < 0) {
            return false;
        }
        result.push_back(static_cast<char>((high << 4) | low));
        i += 2U;
    }
    return true;
}

std::string ascii_lower(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (char c : value) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
        result.push_back(c);
    }
    return result;
}

char fold_char(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

// Allocation-free case-insensitive substring search (perf depth:
// search over large registries must not allocate per field).
bool contains_folded(std::string_view value, std::string_view folded_query) {
    if (folded_query.empty()) return true;
    if (folded_query.size() > value.size()) return false;
    for (std::size_t i = 0; i + folded_query.size() <= value.size(); ++i) {
        bool match = true;
        for (std::size_t k = 0; k < folded_query.size(); ++k) {
            if (fold_char(value[i + k]) != folded_query[k]) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

double confidence_of(const DirectorProfile& profile,
                     const ProfileFeedback& fb) {
    double conf = 0.5 + (profile.favorite ? 0.1 : 0.0)
        + std::min(0.1, static_cast<double>(fb.usage_count) * 0.01);
    const std::size_t total = fb.accepted + fb.rejected + fb.edited;
    if (total > 0U) {
        conf += (static_cast<double>(fb.accepted)
                 - static_cast<double>(fb.rejected)
                 - 0.5 * static_cast<double>(fb.edited))
            / static_cast<double>(total) * 0.3;
    }
    return std::clamp(conf, 0.05, 0.98);
}

std::string csv_escape(std::string_view value) {
    if (value.find_first_of(",\"\n") == std::string_view::npos)
        return std::string(value);
    std::string out = "\"";
    for (char c : value) {
        if (c == '"') out += "\"\"";
        else out.push_back(c);
    }
    out.push_back('"');
    return out;
}

void normalize_tags(std::vector<std::string>& tags) {
    std::sort(tags.begin(), tags.end());
    tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
}

bool valid_fields(std::string_view style_id,
                  std::uint16_t bpm,
                  std::uint8_t intensity,
                  const std::vector<std::string>& tags) {
    return !style_id.empty() && bpm >= 20U && bpm <= 300U &&
           intensity <= 100U &&
           std::all_of(tags.begin(), tags.end(),
                       [](const std::string& tag) { return !tag.empty(); });
}

bool valid_profile(const DirectorProfile& profile) {
    return !profile.id.empty() && !profile.name.empty() &&
           valid_fields(profile.style_id, profile.bpm, profile.intensity,
                        profile.tags);
}

std::string encode_tags(const std::vector<std::string>& tags) {
    std::string result;
    for (std::size_t i = 0; i < tags.size(); ++i) {
        if (i != 0U) {
            result.push_back(',');
        }
        result += encode_component(tags[i]);
    }
    return result;
}

std::vector<std::string_view> split_tabs(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t separator = line.find('\t', start);
        if (separator == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, separator - start));
        start = separator + 1U;
    }
    return fields;
}

bool parse_unsigned(std::string_view text, unsigned int& value) {
    if (text.empty()) {
        return false;
    }
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto parsed = std::from_chars(begin, end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

int compare_strings(std::string_view left, std::string_view right) {
    if (left < right) {
        return -1;
    }
    if (right < left) {
        return 1;
    }
    return 0;
}

int compare_profiles(const DirectorProfile& left,
                     const DirectorProfile& right,
                     ProfileSort sort) {
    int order = 0;
    switch (sort) {
    case ProfileSort::id:
        order = compare_strings(left.id, right.id);
        break;
    case ProfileSort::name:
        order = compare_strings(ascii_lower(left.name), ascii_lower(right.name));
        break;
    case ProfileSort::style:
        order = compare_strings(left.style_id, right.style_id);
        break;
    case ProfileSort::bpm:
        if (left.bpm < right.bpm) {
            order = -1;
        } else if (left.bpm > right.bpm) {
            order = 1;
        }
        break;
    case ProfileSort::intensity:
        if (left.intensity < right.intensity) {
            order = -1;
        } else if (left.intensity > right.intensity) {
            order = 1;
        }
        break;
    case ProfileSort::registry:
        order = 0;  // resolved by order_ position in search()
        break;
    }
    return order == 0 ? compare_strings(left.id, right.id) : order;
}

} // namespace

bool StyleRegistry::add(DirectorStyle style) {
    if (style.id.empty() || style.name.empty()) {
        return false;
    }
    const std::string key = style.id;
    return entries_.emplace(key, std::move(style)).second;
}

bool StyleRegistry::erase(std::string_view id) {
    return entries_.erase(std::string(id)) != 0U;
}

const DirectorStyle* StyleRegistry::find(std::string_view id) const {
    const auto it = entries_.find(id);
    return it == entries_.end() ? nullptr : &it->second;
}

std::vector<DirectorStyle> StyleRegistry::all() const {
    std::vector<DirectorStyle> result;
    result.reserve(entries_.size());
    for (const auto& [id, style] : entries_) {
        static_cast<void>(id);
        result.push_back(style);
    }
    return result;
}

bool PresetLibrary::add(DirectorPreset preset) {
    if (preset.id.empty() || preset.name.empty()) {
        return false;
    }
    normalize_tags(preset.tags);
    if (!valid_fields(preset.style_id, preset.bpm, preset.intensity,
                      preset.tags)) {
        return false;
    }
    const std::string key = preset.id;
    return entries_.emplace(key, std::move(preset)).second;
}

bool PresetLibrary::erase(std::string_view id) {
    return entries_.erase(std::string(id)) != 0U;
}

const DirectorPreset* PresetLibrary::find(std::string_view id) const {
    const auto it = entries_.find(id);
    return it == entries_.end() ? nullptr : &it->second;
}

std::vector<DirectorPreset> PresetLibrary::all() const {
    std::vector<DirectorPreset> result;
    result.reserve(entries_.size());
    for (const auto& [id, preset] : entries_) {
        static_cast<void>(id);
        result.push_back(preset);
    }
    return result;
}

std::optional<DirectorProfile> PresetLibrary::instantiate(
    std::string_view preset_id,
    std::string new_id,
    std::string new_name) const {
    const DirectorPreset* preset = find(preset_id);
    if (preset == nullptr || new_id.empty() || new_name.empty()) {
        return std::nullopt;
    }
    DirectorProfile profile{std::move(new_id),
                            std::move(new_name),
                            preset->style_id,
                            preset->bpm,
                            preset->intensity,
                            preset->tags,
                            preset->notes};
    return profile;
}

StyleRegistry& DirectorData::styles() noexcept {
    return styles_;
}

const StyleRegistry& DirectorData::styles() const noexcept {
    return styles_;
}

PresetLibrary& DirectorData::presets() noexcept {
    return presets_;
}

const PresetLibrary& DirectorData::presets() const noexcept {
    return presets_;
}

bool DirectorData::save(DirectorProfile profile) {
    if (!valid_profile(profile) || styles_.find(profile.style_id) == nullptr) {
        return false;
    }
    normalize_tags(profile.tags);
    const auto existing = profiles_.find(profile.id);
    if (existing != profiles_.end() && existing->second.locked
        && !(existing->second == profile)) {
        return false;  // locked profiles are never overwritten
    }
    const std::string key = profile.id;
    const bool is_new = existing == profiles_.end();
    profiles_.insert_or_assign(key, std::move(profile));
    if (is_new) order_.push_back(key);
    return true;
}

bool DirectorData::erase(std::string_view id) {
    const auto it = profiles_.find(id);
    if (it == profiles_.end() || it->second.locked) {
        return false;
    }
    profiles_.erase(it);
    order_.erase(std::remove(order_.begin(), order_.end(),
                             std::string(id)),
                 order_.end());
    feedback_.erase(std::string(id));
    return true;
}

std::vector<std::string> DirectorData::order() const {
    return order_;
}

bool DirectorData::move(std::string_view id, std::size_t new_index) {
    const auto it = profiles_.find(id);
    if (it == profiles_.end() || it->second.locked
        || new_index >= order_.size()) {
        return false;
    }
    const auto pos = std::find(order_.begin(), order_.end(),
                               std::string(id));
    if (pos == order_.end()) return false;
    std::string value = *pos;
    order_.erase(pos);
    order_.insert(order_.begin()
                      + static_cast<std::ptrdiff_t>(new_index),
                  std::move(value));
    return true;
}

bool DirectorData::duplicate(std::string_view id, std::string new_id,
                             std::string new_name) {
    const DirectorProfile* source = find(id);
    if (source == nullptr || new_id.empty() || new_name.empty()
        || profiles_.find(new_id) != profiles_.end()) {
        return false;
    }
    DirectorProfile copy = *source;
    copy.id = std::move(new_id);
    copy.name = std::move(new_name);
    copy.locked = false;  // a copy starts editable, source may lock
    return save(std::move(copy));
}

bool DirectorData::set_locked(std::string_view id, bool locked) {
    const auto it = profiles_.find(id);
    if (it == profiles_.end()) return false;
    it->second.locked = locked;
    return true;
}

bool DirectorData::set_favorite(std::string_view id, bool favorite) {
    const auto it = profiles_.find(id);
    if (it == profiles_.end() || it->second.locked) return false;
    it->second.favorite = favorite;
    return true;
}

namespace {
std::vector<std::string> dedupe_ids(
    const std::vector<std::string>& ids) {
    std::vector<std::string> out;
    std::unordered_set<std::string> seen;
    seen.reserve(ids.size());
    for (const std::string& id : ids) {
        if (seen.insert(id).second) out.push_back(id);
    }
    return out;
}
}  // namespace

BatchResult DirectorData::batch_remove(
    const std::vector<std::string>& ids) {
    BatchResult result;
    for (const std::string& id : dedupe_ids(ids)) {
        const auto it = profiles_.find(id);
        if (it == profiles_.end()) ++result.missing;
        else if (it->second.locked) ++result.skipped_locked;
        else if (erase(id)) ++result.changed;
    }
    return result;
}

BatchResult DirectorData::batch_add_tag(
    const std::vector<std::string>& ids, std::string_view tag) {
    BatchResult result;
    if (tag.empty()) return result;
    for (const std::string& id : dedupe_ids(ids)) {
        const auto it = profiles_.find(id);
        if (it == profiles_.end()) { ++result.missing; continue; }
        if (it->second.locked) { ++result.skipped_locked; continue; }
        if (std::find(it->second.tags.begin(), it->second.tags.end(),
                      tag) == it->second.tags.end()) {
            it->second.tags.emplace_back(tag);
            normalize_tags(it->second.tags);
            ++result.changed;
        }
    }
    return result;
}

BatchResult DirectorData::batch_remove_tag(
    const std::vector<std::string>& ids, std::string_view tag) {
    BatchResult result;
    for (const std::string& id : dedupe_ids(ids)) {
        const auto it = profiles_.find(id);
        if (it == profiles_.end()) { ++result.missing; continue; }
        if (it->second.locked) { ++result.skipped_locked; continue; }
        auto& tags = it->second.tags;
        const auto before = tags.size();
        tags.erase(std::remove(tags.begin(), tags.end(),
                               std::string(tag)),
                   tags.end());
        if (tags.size() != before) ++result.changed;
    }
    return result;
}

BatchResult DirectorData::batch_set_intensity(
    const std::vector<std::string>& ids, std::uint8_t intensity) {
    BatchResult result;
    if (intensity > 100U) return result;
    for (const std::string& id : dedupe_ids(ids)) {
        const auto it = profiles_.find(id);
        if (it == profiles_.end()) { ++result.missing; continue; }
        if (it->second.locked) { ++result.skipped_locked; continue; }
        if (it->second.intensity != intensity) {
            it->second.intensity = intensity;
            ++result.changed;
        }
    }
    return result;
}

BatchResult DirectorData::batch_set_favorite(
    const std::vector<std::string>& ids, bool favorite) {
    BatchResult result;
    for (const std::string& id : dedupe_ids(ids)) {
        const auto it = profiles_.find(id);
        if (it == profiles_.end()) { ++result.missing; continue; }
        if (it->second.locked) { ++result.skipped_locked; continue; }
        if (it->second.favorite != favorite) {
            it->second.favorite = favorite;
            ++result.changed;
        }
    }
    return result;
}

BatchResult DirectorData::batch_prefix_name(
    const std::vector<std::string>& ids, std::string_view prefix) {
    BatchResult result;
    if (prefix.empty()) return result;
    for (const std::string& id : dedupe_ids(ids)) {
        const auto it = profiles_.find(id);
        if (it == profiles_.end()) { ++result.missing; continue; }
        if (it->second.locked) { ++result.skipped_locked; continue; }
        if (!it->second.name.starts_with(prefix)) {
            it->second.name = std::string(prefix) + it->second.name;
            ++result.changed;
        }
    }
    return result;
}

Stats DirectorData::stats() const {
    Stats out;
    out.profiles = profiles_.size();
    out.styles = styles_.all().size();
    out.presets = presets_.all().size();
    double bpm_sum = 0.0;
    double intensity_sum = 0.0;
    for (const auto& [id, profile] : profiles_) {
        static_cast<void>(id);
        if (profile.locked) ++out.locked;
        if (profile.favorite) ++out.favorites;
        if (profile.tags.empty()) ++out.issue_count;
        bpm_sum += profile.bpm;
        intensity_sum += profile.intensity;
    }
    for (const DirectorPreset& preset : presets_.all()) {
        if (styles_.find(preset.style_id) == nullptr) ++out.issue_count;
    }
    if (out.profiles > 0U) {
        out.average_bpm = bpm_sum / static_cast<double>(out.profiles);
        out.average_intensity =
            intensity_sum / static_cast<double>(out.profiles);
    }
    for (const auto& [id, fb] : feedback_) {
        static_cast<void>(id);
        out.usage_total += fb.usage_count;
        out.teach_accepted += fb.accepted;
        out.teach_rejected += fb.rejected;
        out.teach_edited += fb.edited;
    }
    return out;
}

ProfileFeedback DirectorData::feedback(std::string_view id) const {
    const auto it = feedback_.find(id);
    return it == feedback_.end() ? ProfileFeedback{} : it->second;
}

bool DirectorData::restore_feedback(std::string_view id,
                                    ProfileFeedback value) {
    if (profiles_.find(id) == profiles_.end()
        || value.last_used_day < -1 || value.last_used_day > 100000) {
        return false;
    }
    feedback_[std::string(id)] = value;
    return true;
}

bool DirectorData::restore_order(const std::vector<std::string>& order) {
    if (order.size() != profiles_.size()) return false;
    std::vector<std::string> sorted = order;
    std::sort(sorted.begin(), sorted.end());
    if (std::adjacent_find(sorted.begin(), sorted.end())
        != sorted.end()) {
        return false;
    }
    for (const std::string& id : order) {
        if (profiles_.find(id) == profiles_.end()) return false;
    }
    order_ = order;
    return true;
}

Intent DirectorData::preview_apply(std::string_view id) const {
    Intent intent;
    const DirectorProfile* profile = find(id);
    if (profile == nullptr) {
        intent.explanation = "intent refused: profile not found";
        return intent;
    }
    intent.profile_id = profile->id;
    intent.style_id = profile->style_id;
    intent.bpm = profile->bpm;
    intent.intensity = profile->intensity;
    intent.confidence = confidence_of(*profile, feedback(id));
    if (profile->locked) {
        intent.explanation =
            "intent refused: profile locked (unlock to apply)";
        return intent;
    }
    intent.valid = true;
    intent.explanation =
        "validated intent: apply profile " + profile->id + " ("
        + profile->style_id + ", " + std::to_string(profile->bpm)
        + " bpm, intensity " + std::to_string(profile->intensity)
        + "); records usage only, physical output blocked, TX OFF";
    return intent;
}

Intent DirectorData::apply_intent(std::string_view id, int day) {
    Intent intent = preview_apply(id);
    if (!intent.valid) return intent;
    if (day < 0 || day > 100000) {
        intent.valid = false;
        intent.explanation = "intent refused: day out of range";
        return intent;
    }
    ProfileFeedback& fb = feedback_[std::string(id)];
    ++fb.usage_count;
    fb.last_used_day = day;
    intent.confidence = confidence_of(*find(id), fb);
    return intent;
}

bool DirectorData::teach(std::string_view id, TeachMode mode) {
    const DirectorProfile* profile = find(id);
    if (profile == nullptr || profile->locked) return false;
    ProfileFeedback& fb = feedback_[std::string(id)];
    switch (mode) {
    case TeachMode::accepted: ++fb.accepted; break;
    case TeachMode::rejected: ++fb.rejected; break;
    case TeachMode::edited: ++fb.edited; break;
    }
    return true;
}

Intent DirectorData::propose(std::string_view style_id,
                             std::uint16_t target_bpm,
                             std::uint8_t min_intensity) const {
    Intent best;
    if (target_bpm < 20U || target_bpm > 300U || min_intensity > 100U) {
        best.explanation = "suggestion refused: bpm/intensity range";
        return best;
    }
    if (!style_id.empty() && styles_.find(style_id) == nullptr) {
        best.explanation = "suggestion refused: unknown style";
        return best;
    }
    double best_score = -1.0;
    for (const auto& [id, profile_ref] : profiles_) {
        const DirectorProfile* profile = &profile_ref;
        if (profile == nullptr || profile->locked
            || profile->intensity < min_intensity
            || (!style_id.empty() && profile->style_id != style_id)) {
            continue;
        }
        const ProfileFeedback fb = feedback(id);
        if (fb.rejected > fb.accepted) continue;  // teach-rejected
        const double bpm_score =
            1.0 - std::abs(static_cast<int>(profile->bpm)
                           - static_cast<int>(target_bpm)) / 280.0;
        const double score = 0.55 * bpm_score
            + 0.20 * (profile->intensity / 100.0)
            + 0.25 * confidence_of(*profile, fb);
        if (score > best_score) {
            best_score = score;
            best = preview_apply(id);
            best.explanation =
                "suggested for style "
                + (style_id.empty() ? std::string("any")
                                    : std::string(style_id))
                + " target " + std::to_string(target_bpm)
                + " bpm min intensity "
                + std::to_string(min_intensity) + ": profile " + id
                + " score " + std::to_string(score)
                + "; preview before apply, output blocked, TX OFF";
        }
    }
    if (!best.valid && best.explanation.empty()) {
        best.explanation =
            "no eligible profile (locked/teach-rejected excluded)";
    }
    return best;
}

std::string DirectorData::explain_intent(std::string_view id) const {
    const DirectorProfile* profile = find(id);
    if (profile == nullptr)
        return "explain: profile not found, no intent";
    const ProfileFeedback fb = feedback(id);
    const Intent intent = preview_apply(id);
    std::string tags;
    for (const std::string& tag : profile->tags) {
        if (!tags.empty()) tags += ",";
        tags += tag;
    }
    return "explain profile=" + profile->id
        + " style=" + profile->style_id
        + " bpm=" + std::to_string(profile->bpm)
        + " intensity=" + std::to_string(profile->intensity)
        + " tags=" + tags
        + " locked=" + (profile->locked ? "1" : "0")
        + " favorite=" + (profile->favorite ? "1" : "0")
        + " usage=" + std::to_string(fb.usage_count)
        + " lastUsedDay=" + std::to_string(fb.last_used_day)
        + " teach accepted/rejected/edited="
        + std::to_string(fb.accepted) + "/"
        + std::to_string(fb.rejected) + "/"
        + std::to_string(fb.edited)
        + " confidence=" + std::to_string(intent.confidence)
        + " verdict=" + (intent.valid ? "valid" : "refused")
        + " envelope=validated-undoable-intent output=blocked TX=OFF";
}

std::string DirectorData::report(ReportFormat format) const {
    std::string out;
    if (format == ReportFormat::csv) {
        out = "id,name,style,bpm,intensity,tags,locked,favorite,"
              "usage,teach_accepted,teach_rejected,teach_edited\n";
    } else if (format == ReportFormat::markdown) {
        out = "| id | name | style | bpm | intensity | tags | "
              "locked | favorite | usage |\n"
              "|---|---|---|---|---|---|---|---|---|\n";
    } else {
        out = "Director profiles report (data only, no inference, "
              "TX OFF)\n";
    }
    for (const std::string& id : order_) {
        const DirectorProfile* p = find(id);
        if (p == nullptr) continue;
        const ProfileFeedback fb = feedback(id);
        std::string tags;
        for (const std::string& tag : p->tags) {
            if (!tags.empty()) tags += ",";
            tags += tag;
        }
        if (format == ReportFormat::csv) {
            out += csv_escape(p->id) + "," + csv_escape(p->name) + ","
                + csv_escape(p->style_id) + ","
                + std::to_string(p->bpm) + ","
                + std::to_string(p->intensity) + ","
                + csv_escape(tags) + ","
                + (p->locked ? "1" : "0") + ","
                + (p->favorite ? "1" : "0") + ","
                + std::to_string(fb.usage_count) + ","
                + std::to_string(fb.accepted) + ","
                + std::to_string(fb.rejected) + ","
                + std::to_string(fb.edited) + "\n";
        } else if (format == ReportFormat::markdown) {
            std::string name = p->name;
            std::replace(name.begin(), name.end(), '|', '/');
            out += "| " + p->id + " | " + name + " | " + p->style_id
                + " | " + std::to_string(p->bpm) + " | "
                + std::to_string(p->intensity) + " | " + tags + " | "
                + (p->locked ? "yes" : "no") + " | "
                + (p->favorite ? "yes" : "no") + " | "
                + std::to_string(fb.usage_count) + " |\n";
        } else {
            out += p->id + " · " + p->name + " · " + p->style_id
                + " · " + std::to_string(p->bpm) + " bpm · intensity "
                + std::to_string(p->intensity) + " · tags " + tags
                + (p->locked ? " · locked" : "")
                + (p->favorite ? " · favorite" : "")
                + " · usage " + std::to_string(fb.usage_count) + "\n";
        }
    }
    return out;
}

const DirectorProfile* DirectorData::find(std::string_view id) const {
    const auto it = profiles_.find(id);
    return it == profiles_.end() ? nullptr : &it->second;
}

std::size_t DirectorData::size() const noexcept {
    return profiles_.size();
}

std::vector<DirectorProfile> DirectorData::search(
    const SearchOptions& options,
    ProfileSort sort,
    bool descending) const {
    const std::string query = ascii_lower(options.text);
    const std::string tag_filter =
        options.tag.has_value() ? ascii_lower(*options.tag) : std::string{};
    std::vector<DirectorProfile> result;

    // Registry sort: walk order_ directly (no sort, no position
    // map); other sorts walk the id map then stable_sort.
    std::vector<const DirectorProfile*> walk;
    walk.reserve(profiles_.size());
    if (sort == ProfileSort::registry) {
        for (const std::string& id : order_) {
            const auto it = profiles_.find(id);
            if (it != profiles_.end()) walk.push_back(&it->second);
        }
    } else {
        for (const auto& [id, profile] : profiles_) {
            static_cast<void>(id);
            walk.push_back(&profile);
        }
    }
    for (const DirectorProfile* profile_ptr : walk) {
        const DirectorProfile& profile = *profile_ptr;
        if (options.style_id.has_value() &&
            profile.style_id != *options.style_id) {
            continue;
        }
        if (options.min_bpm.has_value() && profile.bpm < *options.min_bpm) {
            continue;
        }
        if (options.max_bpm.has_value() && profile.bpm > *options.max_bpm) {
            continue;
        }
        if (options.favorites_only && !profile.favorite) continue;
        if (options.locked_only && !profile.locked) continue;
        if (options.tag.has_value() &&
            std::none_of(profile.tags.begin(), profile.tags.end(),
                         [&tag_filter](const std::string& candidate) {
                             return ascii_lower(candidate) == tag_filter;
                         })) {
            continue;
        }

        if (!query.empty()) {
            const DirectorStyle* style = styles_.find(profile.style_id);
            const std::string_view style_name =
                style == nullptr ? std::string_view{} : style->name;
            bool matches = contains_folded(profile.id, query) ||
                           contains_folded(profile.name, query) ||
                           contains_folded(profile.style_id, query) ||
                           contains_folded(profile.notes, query) ||
                           contains_folded(style_name, query);
            if (!matches) {
                matches = std::any_of(
                    profile.tags.begin(), profile.tags.end(),
                    [&query](const std::string& candidate) {
                        return contains_folded(candidate, query);
                    });
            }
            if (!matches) {
                continue;
            }
        }
        result.push_back(profile);
    }

    if (sort == ProfileSort::registry) {
        if (descending)
            std::reverse(result.begin(), result.end());
        return result;
    }
    std::stable_sort(
        result.begin(), result.end(),
        [sort, descending](const DirectorProfile& left,
                           const DirectorProfile& right) {
            const int order = compare_profiles(left, right, sort);
            return descending ? order > 0 : order < 0;
        });
    return result;
}

std::optional<std::string> encode_profile(const DirectorProfile& profile) {
    if (!valid_profile(profile)) {
        return std::nullopt;
    }
    std::vector<std::string> tags = profile.tags;
    normalize_tags(tags);

    std::string result = "DIRPROFILE/1\t";
    result += encode_component(profile.id);
    result.push_back('\t');
    result += encode_component(profile.name);
    result.push_back('\t');
    result += encode_component(profile.style_id);
    result.push_back('\t');
    result += std::to_string(profile.bpm);
    result.push_back('\t');
    result += std::to_string(profile.intensity);
    result.push_back('\t');
    result += encode_tags(tags);
    result.push_back('\t');
    result += encode_component(profile.notes);
    result.push_back('\t');
    result.push_back(profile.locked ? '1' : '0');
    result.push_back('\t');
    result.push_back(profile.favorite ? '1' : '0');
    return result;
}

std::optional<DirectorProfile> decode_profile(std::string_view encoded) {
    const std::vector<std::string_view> fields = split_tabs(encoded);
    if ((fields.size() != 8U && fields.size() != 10U)
        || fields[0] != "DIRPROFILE/1") {
        return std::nullopt;
    }
    if (fields.size() == 10U) {
        if ((fields[8] != "0" && fields[8] != "1")
            || (fields[9] != "0" && fields[9] != "1")) {
            return std::nullopt;
        }
    }

    DirectorProfile profile;
    if (!decode_component(fields[1], profile.id) ||
        !decode_component(fields[2], profile.name) ||
        !decode_component(fields[3], profile.style_id) ||
        !decode_component(fields[7], profile.notes)) {
        return std::nullopt;
    }

    unsigned int bpm = 0;
    unsigned int intensity = 0;
    if (!parse_unsigned(fields[4], bpm) || bpm > 300U ||
        !parse_unsigned(fields[5], intensity) || intensity > 100U) {
        return std::nullopt;
    }
    profile.bpm = static_cast<std::uint16_t>(bpm);
    profile.intensity = static_cast<std::uint8_t>(intensity);

    std::string_view remaining = fields[6];
    while (!remaining.empty()) {
        const std::size_t separator = remaining.find(',');
        const std::string_view raw_tag =
            separator == std::string_view::npos
                ? remaining
                : remaining.substr(0, separator);
        std::string tag;
        if (!decode_component(raw_tag, tag) || tag.empty()) {
            return std::nullopt;
        }
        profile.tags.push_back(std::move(tag));
        if (separator == std::string_view::npos) {
            break;
        }
        remaining.remove_prefix(separator + 1U);
        if (remaining.empty()) {
            return std::nullopt;
        }
    }

    normalize_tags(profile.tags);
    if (fields.size() == 10U) {
        profile.locked = fields[8] == "1";
        profile.favorite = fields[9] == "1";
    }
    if (!valid_profile(profile)) {
        return std::nullopt;
    }
    return profile;
}

std::string DirectorData::export_text() const {
    std::string result = "LUMEN-DIRDATA/1\n";
    for (const auto& [id, profile] : profiles_) {
        static_cast<void>(id);
        const std::optional<std::string> encoded = encode_profile(profile);
        if (encoded.has_value()) {
            result += *encoded;
            result.push_back('\n');
        }
    }
    return result;
}

ImportSummary DirectorData::import_text(std::string_view text,
                                        ImportPolicy policy) {
    ImportSummary summary;
    const std::size_t header_end = text.find('\n');
    std::string_view header =
        header_end == std::string_view::npos ? text : text.substr(0, header_end);
    if (!header.empty() && header.back() == '\r') {
        header.remove_suffix(1U);
    }
    if (header != "LUMEN-DIRDATA/1") {
        summary.rejected = 1U;
        summary.errors.push_back("invalid data header");
        return summary;
    }
    summary.header_valid = true;
    if (header_end == std::string_view::npos) {
        return summary;
    }
    std::size_t line_number = 2U;
    std::size_t start = header_end + 1U;
    while (start <= text.size()) {
        const std::size_t line_end = text.find('\n', start);
        std::string_view line =
            line_end == std::string_view::npos
                ? text.substr(start)
                : text.substr(start, line_end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1U);
        }
        if (!line.empty()) {
            const std::optional<DirectorProfile> decoded =
                decode_profile(line);
            if (!decoded.has_value()) {
                ++summary.rejected;
                summary.errors.push_back(
                    "line " + std::to_string(line_number)
                    + ": invalid profile");
            } else if (styles_.find(decoded->style_id) == nullptr) {
                ++summary.rejected;
                summary.errors.push_back(
                    "line " + std::to_string(line_number)
                    + ": unknown style");
            } else if (profiles_.find(decoded->id) == profiles_.end()) {
                if (save(*decoded)) ++summary.imported;
                else {
                    ++summary.rejected;
                    summary.errors.push_back(
                        "line " + std::to_string(line_number)
                        + ": refused profile");
                }
            } else if (policy == ImportPolicy::skip_existing) {
                ++summary.skipped;
            } else if (policy == ImportPolicy::replace_existing) {
                if (profiles_[decoded->id].locked) {
                    ++summary.rejected;
                    summary.errors.push_back(
                        "line " + std::to_string(line_number)
                        + ": existing profile locked");
                } else {
                    profiles_[decoded->id] = *decoded;
                    ++summary.replaced;
                    ++summary.imported;
                }
            } else if (policy == ImportPolicy::rename_incoming) {
                DirectorProfile renamed = *decoded;
                for (std::size_t n = 2;; ++n) {
                    renamed.id = decoded->id + "-"
                        + std::to_string(n);
                    if (profiles_.find(renamed.id)
                        == profiles_.end()) break;
                }
                if (save(renamed)) {
                    ++summary.renamed;
                    ++summary.imported;
                } else {
                    ++summary.rejected;
                    summary.errors.push_back(
                        "line " + std::to_string(line_number)
                        + ": refused renamed profile");
                }
            } else {
                ++summary.rejected;
                summary.errors.push_back(
                    "line " + std::to_string(line_number)
                    + ": duplicate id");
            }
        }
        if (line_end == std::string_view::npos) break;
        start = line_end + 1U;
        ++line_number;
    }
    return summary;
}

} // namespace lumen::dirdata

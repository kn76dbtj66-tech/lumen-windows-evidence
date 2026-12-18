#include "lumen/ccfeat/ccfeat.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace lumen::ccfeat {
namespace {

constexpr double pi = 3.14159265358979323846;

double circular_mean(double sin_sum, double cos_sum) {
    if (std::hypot(sin_sum, cos_sum) <= 1e-12) {
        return 0.0;
    }
    double degrees = std::atan2(sin_sum, cos_sum) * 180.0 / pi;
    if (degrees < 0.0) {
        degrees += 360.0;
    }
    return degrees >= 360.0 ? 0.0 : degrees;
}

std::string lower_ascii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const unsigned char ch : text) {
        result.push_back(ch >= 'A' && ch <= 'Z'
                             ? static_cast<char>(ch - 'A' + 'a')
                             : static_cast<char>(ch));
    }
    return result;
}

bool contains_folded(std::string_view text, std::string_view query) {
    return lower_ascii(text).find(lower_ascii(query)) != std::string::npos;
}

bool equal_folded(std::string_view left, std::string_view right) {
    return lower_ascii(left) == lower_ascii(right);
}

void normalize_tags(std::vector<std::string>& tags) {
    std::sort(tags.begin(), tags.end());
    tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
}

bool has_tag(const Video& video, std::string_view wanted) {
    return std::any_of(video.tags.begin(), video.tags.end(),
                       [wanted](const std::string& tag) {
                           return equal_folded(tag, wanted);
                       });
}

bool query_matches(const Video& video, std::string_view query) {
    if (query.empty() || contains_folded(video.id, query) ||
        contains_folded(video.category, query) ||
        contains_folded(video.license, query)) {
        return true;
    }
    return std::any_of(video.tags.begin(), video.tags.end(),
                       [query](const std::string& tag) {
                           return contains_folded(tag, query);
                       });
}

std::vector<std::string_view> split(std::string_view text, char delimiter) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = text.find(delimiter, start);
        if (end == std::string_view::npos) {
            parts.push_back(text.substr(start));
            return parts;
        }
        parts.push_back(text.substr(start, end - start));
        start = end + 1;
    }
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    return -1;
}

std::string escape(std::string_view text) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char ch : text) {
        const bool safe = (ch >= 'A' && ch <= 'Z') ||
                          (ch >= 'a' && ch <= 'z') ||
                          (ch >= '0' && ch <= '9') || ch == '-' ||
                          ch == '_' || ch == '.' || ch == '~';
        if (safe) {
            result.push_back(static_cast<char>(ch));
        } else {
            result.push_back('%');
            result.push_back(digits[ch >> 4]);
            result.push_back(digits[ch & 0x0f]);
        }
    }
    return result;
}

std::optional<std::string> unescape(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '%') {
            result.push_back(text[i]);
            continue;
        }
        if (i + 2 >= text.size()) {
            return std::nullopt;
        }
        const int high = hex_value(text[i + 1]);
        const int low = hex_value(text[i + 2]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        result.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    return result;
}

bool parse_size(std::string_view text, std::size_t& value) {
    if (text.empty()) {
        return false;
    }
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto parsed = std::from_chars(begin, end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

bool parse_double(std::string_view text, double& value) {
    if (text.empty()) {
        return false;
    }
    std::istringstream stream{std::string(text)};
    stream.imbue(std::locale::classic());
    double parsed = 0.0;
    if (!(stream >> std::noskipws >> parsed) ||
        stream.peek() != std::char_traits<char>::eof() ||
        !std::isfinite(parsed)) {
        return false;
    }
    value = parsed;
    return true;
}

bool parse_bool(std::string_view text, bool& value) {
    if (text == "0") {
        value = false;
        return true;
    }
    if (text == "1") {
        value = true;
        return true;
    }
    return false;
}

void write_double(std::ostringstream& stream, double value) {
    stream << std::setprecision(std::numeric_limits<double>::max_digits10)
           << value;
}

bool criteria_valid(const TemplateCriteria& criteria) {
    return !criteria.minimum_mean_brightness ||
           (std::isfinite(*criteria.minimum_mean_brightness) &&
            *criteria.minimum_mean_brightness >= 0.0 &&
            *criteria.minimum_mean_brightness <= 1.0);
}

}  // namespace

bool valid(const Video& video) noexcept {
    if (video.id.empty()) {
        return false;
    }
    if (video.tempo_bpm &&
        (!std::isfinite(*video.tempo_bpm) || *video.tempo_bpm <= 0.0)) {
        return false;
    }
    return std::all_of(video.samples.begin(), video.samples.end(),
                       [](const Sample& sample) {
                           return std::isfinite(sample.brightness) &&
                                  sample.brightness >= 0.0 &&
                                  sample.brightness <= 1.0 &&
                                  std::isfinite(sample.hue_degrees) &&
                                  sample.hue_degrees >= 0.0 &&
                                  sample.hue_degrees < 360.0 &&
                                  std::isfinite(sample.saturation) &&
                                  sample.saturation >= 0.0 &&
                                  sample.saturation <= 1.0 &&
                                  std::isfinite(sample.motion) &&
                                  sample.motion >= 0.0 &&
                                  sample.motion <= 1.0;
                       });
}

Evaluation evaluate(const Video& video) {
    Evaluation result;
    result.samples = video.samples.size();
    result.tempo_bpm = video.tempo_bpm;
    double brightness = 0.0;
    double saturation = 0.0;
    double motion = 0.0;
    double sin_sum = 0.0;
    double cos_sum = 0.0;
    std::size_t cuts = 0;
    std::size_t flashes = 0;

    for (const Sample& sample : video.samples) {
        brightness += sample.brightness;
        saturation += sample.saturation;
        motion += sample.motion;
        const double radians = sample.hue_degrees * pi / 180.0;
        sin_sum += std::sin(radians);
        cos_sum += std::cos(radians);
        cuts += sample.cut ? 1U : 0U;
        flashes += sample.flash ? 1U : 0U;
    }

    if (!video.samples.empty()) {
        const double count = static_cast<double>(video.samples.size());
        result.mean_brightness = brightness / count;
        result.mean_saturation = saturation / count;
        result.mean_motion = motion / count;
        result.mean_hue_degrees = circular_mean(sin_sum, cos_sum);
        result.cut_rate_per_minute = static_cast<double>(cuts) * 60.0 / count;
    }
    result.flash_seconds = static_cast<double>(flashes);
    return result;
}

std::map<std::string, CategoryAggregate, std::less<>> aggregate_categories(
    const std::vector<Video>& videos) {
    struct Accumulator {
        CategoryAggregate result;
        double brightness = 0.0;
        double saturation = 0.0;
        double motion = 0.0;
        double sin_sum = 0.0;
        double cos_sum = 0.0;
        std::size_t cuts = 0;
        std::size_t flashes = 0;
        double tempo_sum = 0.0;
        std::size_t tempo_videos = 0;
    };

    std::map<std::string, Accumulator, std::less<>> sums;
    for (const Video& video : videos) {
        Accumulator& acc = sums[video.category];
        ++acc.result.videos;
        if (video.tempo_bpm) {
            acc.tempo_sum += *video.tempo_bpm;
            ++acc.tempo_videos;
        }
        for (const Sample& sample : video.samples) {
            ++acc.result.samples;
            acc.brightness += sample.brightness;
            acc.saturation += sample.saturation;
            acc.motion += sample.motion;
            const double radians = sample.hue_degrees * pi / 180.0;
            acc.sin_sum += std::sin(radians);
            acc.cos_sum += std::cos(radians);
            acc.cuts += sample.cut ? 1U : 0U;
            acc.flashes += sample.flash ? 1U : 0U;
        }
    }

    std::map<std::string, CategoryAggregate, std::less<>> result;
    for (auto& [category, acc] : sums) {
        CategoryAggregate& item = acc.result;
        item.hours = static_cast<double>(item.samples) / 3600.0;
        if (item.samples != 0) {
            const double count = static_cast<double>(item.samples);
            item.mean_brightness = acc.brightness / count;
            item.mean_hue_degrees = circular_mean(acc.sin_sum, acc.cos_sum);
            item.mean_saturation = acc.saturation / count;
            item.mean_motion = acc.motion / count;
            item.mean_cut_rate_per_minute =
                static_cast<double>(acc.cuts) * 60.0 / count;
        }
        if (item.videos != 0) {
            item.mean_flash_seconds =
                static_cast<double>(acc.flashes) /
                static_cast<double>(item.videos);
        }
        if (acc.tempo_videos != 0) {
            item.mean_tempo_bpm =
                acc.tempo_sum / static_cast<double>(acc.tempo_videos);
        }
        result.emplace(category, item);
    }
    return result;
}

Split assign_split(std::string_view id, std::uint16_t train_basis_points) noexcept {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const unsigned char ch : id) {
        hash ^= ch;
        hash *= 1099511628211ULL;
    }
    const std::uint16_t threshold = std::min<std::uint16_t>(
        train_basis_points, static_cast<std::uint16_t>(10000));
    return hash % 10000ULL < threshold ? Split::train : Split::validation;
}

std::string encode(const Video& video) {
    if (!valid(video)) {
        throw std::invalid_argument("invalid CC feature video");
    }
    std::vector<std::string> tags = video.tags;
    normalize_tags(tags);

    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "CC1|" << escape(video.id) << '|' << escape(video.category) << '|'
        << escape(video.license) << '|';
    if (video.tempo_bpm) {
        write_double(out, *video.tempo_bpm);
    } else {
        out << '-';
    }
    out << '|' << tags.size();
    for (const std::string& tag : tags) {
        out << '|' << escape(tag);
    }
    out << '|' << video.samples.size();
    for (const Sample& sample : video.samples) {
        out << '|';
        write_double(out, sample.brightness);
        out << ',';
        write_double(out, sample.hue_degrees);
        out << ',';
        write_double(out, sample.saturation);
        out << ',';
        write_double(out, sample.motion);
        out << ',' << (sample.cut ? 1 : 0) << ',' << (sample.flash ? 1 : 0);
    }
    return out.str();
}

std::optional<Video> decode(std::string_view record) {
    const std::vector<std::string_view> fields = split(record, '|');
    if (fields.size() < 7 || fields[0] != "CC1") {
        return std::nullopt;
    }

    Video video;
    const auto id = unescape(fields[1]);
    const auto category = unescape(fields[2]);
    const auto license = unescape(fields[3]);
    if (!id || !category || !license) {
        return std::nullopt;
    }
    video.id = *id;
    video.category = *category;
    video.license = *license;

    if (fields[4] != "-") {
        double tempo = 0.0;
        if (!parse_double(fields[4], tempo)) {
            return std::nullopt;
        }
        video.tempo_bpm = tempo;
    }

    std::size_t tag_count = 0;
    if (!parse_size(fields[5], tag_count) || tag_count > fields.size() - 7) {
        return std::nullopt;
    }
    for (std::size_t i = 0; i < tag_count; ++i) {
        const auto tag = unescape(fields[6 + i]);
        if (!tag) {
            return std::nullopt;
        }
        video.tags.push_back(*tag);
    }

    const std::size_t sample_count_index = 6 + tag_count;
    std::size_t sample_count = 0;
    if (!parse_size(fields[sample_count_index], sample_count) ||
        sample_count != fields.size() - sample_count_index - 1) {
        return std::nullopt;
    }

    for (std::size_t i = 0; i < sample_count; ++i) {
        const std::vector<std::string_view> values =
            split(fields[sample_count_index + 1 + i], ',');
        if (values.size() != 6) {
            return std::nullopt;
        }
        Sample sample;
        if (!parse_double(values[0], sample.brightness) ||
            !parse_double(values[1], sample.hue_degrees) ||
            !parse_double(values[2], sample.saturation) ||
            !parse_double(values[3], sample.motion) ||
            !parse_bool(values[4], sample.cut) ||
            !parse_bool(values[5], sample.flash)) {
            return std::nullopt;
        }
        video.samples.push_back(sample);
    }

    normalize_tags(video.tags);
    return valid(video) ? std::optional<Video>(std::move(video)) : std::nullopt;
}

bool TemplateEvaluation::passed() const noexcept {
    return missing.empty() && failed.empty();
}

TemplateEvaluation evaluate_template(const Video& video,
                                    const TemplateCriteria& criteria) {
    TemplateEvaluation result;
    if (criteria.category) {
        if (video.category.empty()) {
            result.missing.push_back("category");
        } else if (!equal_folded(video.category, *criteria.category)) {
            result.failed.push_back("category");
        }
    }
    if (criteria.license) {
        if (video.license.empty()) {
            result.missing.push_back("license");
        } else if (!equal_folded(video.license, *criteria.license)) {
            result.failed.push_back("license");
        }
    }
    if (criteria.required_tag) {
        if (video.tags.empty()) {
            result.missing.push_back("required_tag");
        } else if (!has_tag(video, *criteria.required_tag)) {
            result.failed.push_back("required_tag");
        }
    }
    if (criteria.minimum_samples &&
        video.samples.size() < *criteria.minimum_samples) {
        result.failed.push_back("minimum_samples");
    }
    if (criteria.minimum_mean_brightness) {
        if (video.samples.empty()) {
            result.missing.push_back("minimum_mean_brightness");
        } else if (evaluate(video).mean_brightness <
                   *criteria.minimum_mean_brightness) {
            result.failed.push_back("minimum_mean_brightness");
        }
    }
    if (criteria.require_tempo && !video.tempo_bpm) {
        result.missing.push_back("tempo_bpm");
    }
    return result;
}

bool Registry::add(Video video) {
    if (!valid(video)) {
        return false;
    }
    normalize_tags(video.tags);
    return videos_.emplace(video.id, std::move(video)).second;
}

bool Registry::merge(const Registry& other) {
    Registry combined = *this;
    for (const auto& [id, video] : other.videos_) {
        const auto found = combined.videos_.find(id);
        if (found != combined.videos_.end()) {
            if (found->second != video) {
                return false;
            }
        } else {
            combined.videos_.emplace(id, video);
        }
    }
    for (const auto& [name, preset] : other.presets_) {
        const auto found = combined.presets_.find(name);
        if (found != combined.presets_.end()) {
            if (found->second != preset) {
                return false;
            }
        } else {
            combined.presets_.emplace(name, preset);
        }
    }
    for (const auto& [name, spec] : other.templates_) {
        const auto found = combined.templates_.find(name);
        if (found != combined.templates_.end()) {
            if (found->second != spec) {
                return false;
            }
        } else {
            combined.templates_.emplace(name, spec);
        }
    }
    *this = std::move(combined);
    return true;
}

std::size_t Registry::size() const noexcept {
    return videos_.size();
}

const Video* Registry::find(std::string_view id) const {
    const auto found = videos_.find(id);
    return found == videos_.end() ? nullptr : &found->second;
}

std::vector<Video> Registry::search(const SearchOptions& options) const {
    std::vector<Video> result;
    for (const auto& [id, video] : videos_) {
        (void)id;
        if (!options.category.empty() &&
            !equal_folded(video.category, options.category)) {
            continue;
        }
        if (!options.license.empty() &&
            !equal_folded(video.license, options.license)) {
            continue;
        }
        if (!options.tag.empty() && !has_tag(video, options.tag)) {
            continue;
        }
        if (!query_matches(video, options.query)) {
            continue;
        }
        result.push_back(video);
    }

    std::sort(result.begin(), result.end(),
              [&options](const Video& left, const Video& right) {
                  int order = 0;
                  switch (options.sort) {
                      case SortField::id:
                          order = left.id < right.id ? -1 :
                                  left.id > right.id ? 1 : 0;
                          break;
                      case SortField::category:
                          order = left.category < right.category ? -1 :
                                  left.category > right.category ? 1 : 0;
                          break;
                      case SortField::mean_brightness: {
                          const double a = evaluate(left).mean_brightness;
                          const double b = evaluate(right).mean_brightness;
                          order = a < b ? -1 : a > b ? 1 : 0;
                          break;
                      }
                      case SortField::mean_hue: {
                          const double a = evaluate(left).mean_hue_degrees;
                          const double b = evaluate(right).mean_hue_degrees;
                          order = a < b ? -1 : a > b ? 1 : 0;
                          break;
                      }
                  }
                  if (order == 0) {
                      return left.id < right.id;
                  }
                  return options.descending ? order > 0 : order < 0;
              });
    return result;
}

std::vector<std::string> Registry::export_records() const {
    std::vector<std::string> records;
    records.reserve(videos_.size());
    for (const auto& [id, video] : videos_) {
        (void)id;
        records.push_back(encode(video));
    }
    return records;
}

bool Registry::import_records(const std::vector<std::string>& records) {
    Registry candidate = *this;
    for (const std::string& record : records) {
        auto video = decode(record);
        if (!video ||
            !candidate.videos_.emplace(video->id, std::move(*video)).second) {
            return false;
        }
    }
    *this = std::move(candidate);
    return true;
}

bool Registry::add_preset(Preset preset) {
    if (preset.name.empty()) {
        return false;
    }
    presets_.insert_or_assign(preset.name, std::move(preset));
    return true;
}

std::optional<Preset> Registry::get_preset(std::string_view name) const {
    const auto found = presets_.find(name);
    return found == presets_.end() ? std::nullopt
                                   : std::optional<Preset>(found->second);
}

bool Registry::add_template(TemplateSpec spec) {
    if (spec.name.empty() || !criteria_valid(spec.criteria)) {
        return false;
    }
    templates_.insert_or_assign(spec.name, std::move(spec));
    return true;
}

std::optional<TemplateSpec> Registry::get_template(std::string_view name) const {
    const auto found = templates_.find(name);
    return found == templates_.end() ? std::nullopt
                                     : std::optional<TemplateSpec>(found->second);
}

}  // namespace lumen::ccfeat

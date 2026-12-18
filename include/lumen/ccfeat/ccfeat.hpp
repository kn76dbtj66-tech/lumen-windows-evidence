#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::ccfeat {

struct Sample {
    double brightness = 0.0;
    double hue_degrees = 0.0;
    double saturation = 0.0;
    double motion = 0.0;
    bool cut = false;
    bool flash = false;

    bool operator==(const Sample&) const = default;
};

struct Video {
    std::string id;
    std::string category;
    std::string license;
    std::vector<std::string> tags;
    std::vector<Sample> samples;
    std::optional<double> tempo_bpm;

    bool operator==(const Video&) const = default;
};

struct Evaluation {
    std::size_t samples = 0;
    double mean_brightness = 0.0;
    double mean_hue_degrees = 0.0;
    double mean_saturation = 0.0;
    double mean_motion = 0.0;
    double cut_rate_per_minute = 0.0;
    double flash_seconds = 0.0;
    std::optional<double> tempo_bpm;
};

Evaluation evaluate(const Video& video);
bool valid(const Video& video) noexcept;

struct CategoryAggregate {
    std::size_t videos = 0;
    std::size_t samples = 0;
    double hours = 0.0;
    double mean_brightness = 0.0;
    double mean_hue_degrees = 0.0;
    double mean_saturation = 0.0;
    double mean_motion = 0.0;
    double mean_cut_rate_per_minute = 0.0;
    double mean_flash_seconds = 0.0;
    std::optional<double> mean_tempo_bpm;
};

std::map<std::string, CategoryAggregate, std::less<>> aggregate_categories(
    const std::vector<Video>& videos);

enum class Split { train, validation };
Split assign_split(std::string_view id, std::uint16_t train_basis_points = 8000) noexcept;

std::string encode(const Video& video);
std::optional<Video> decode(std::string_view record);

enum class SortField { id, category, mean_brightness, mean_hue };

struct SearchOptions {
    std::string query;
    std::string category;
    std::string license;
    std::string tag;
    SortField sort = SortField::id;
    bool descending = false;

    bool operator==(const SearchOptions&) const = default;
};

struct Preset {
    std::string name;
    SearchOptions options;

    bool operator==(const Preset&) const = default;
};

struct TemplateCriteria {
    std::optional<std::string> category;
    std::optional<std::string> license;
    std::optional<std::string> required_tag;
    std::optional<std::size_t> minimum_samples;
    std::optional<double> minimum_mean_brightness;
    bool require_tempo = false;

    bool operator==(const TemplateCriteria&) const = default;
};

struct TemplateSpec {
    std::string name;
    TemplateCriteria criteria;

    bool operator==(const TemplateSpec&) const = default;
};

struct TemplateEvaluation {
    std::vector<std::string> missing;
    std::vector<std::string> failed;

    bool passed() const noexcept;
};

TemplateEvaluation evaluate_template(const Video& video,
                                    const TemplateCriteria& criteria);

class Registry {
public:
    bool add(Video video);
    bool merge(const Registry& other);
    std::size_t size() const noexcept;
    const Video* find(std::string_view id) const;

    std::vector<Video> search(const SearchOptions& options = {}) const;
    std::vector<std::string> export_records() const;
    bool import_records(const std::vector<std::string>& records);

    bool add_preset(Preset preset);
    std::optional<Preset> get_preset(std::string_view name) const;
    bool add_template(TemplateSpec spec);
    std::optional<TemplateSpec> get_template(std::string_view name) const;

private:
    std::map<std::string, Video, std::less<>> videos_;
    std::map<std::string, Preset, std::less<>> presets_;
    std::map<std::string, TemplateSpec, std::less<>> templates_;
};

}  // namespace lumen::ccfeat

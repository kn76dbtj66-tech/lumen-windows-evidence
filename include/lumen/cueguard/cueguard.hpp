#ifndef LUMEN_CUEGUARD_CUEGUARD_HPP
#define LUMEN_CUEGUARD_CUEGUARD_HPP

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::cueguard {

inline constexpr bool physical_output_enabled = false;

enum class GuardMode { warn, block };
enum class Severity { none, warning, blocked };
enum class SortField { name, id, cue_count };

struct Cue {
    std::string id{};
    std::string name{};
    double fade_in_s{0.0};
    double fade_out_s{0.0};
    std::optional<double> follow_s{};
    std::optional<double> hang_s{};
    double strobe_hz{0.0};
    double intensity_peak{1.0};
    bool blackout{false};
    std::vector<std::string> tags{};

    friend bool operator==(const Cue&, const Cue&) = default;
};

struct CueList {
    std::string id{};
    std::string name{};
    std::vector<std::string> tags{};
    std::vector<Cue> cues{};

    friend bool operator==(const CueList&, const CueList&) = default;
};

struct SafetyProfile {
    double max_flashes_per_second{3.0};
    double intensity_jump_threshold{0.5};
    double high_intensity_threshold{0.8};
    double low_intensity_threshold{0.2};
    GuardMode strobe_mode{GuardMode::block};
    GuardMode rapid_sequence_mode{GuardMode::block};
    GuardMode blackout_mode{GuardMode::warn};
    GuardMode intensity_jump_mode{GuardMode::warn};
};

struct Finding {
    std::string rule{};
    std::string cue_id{};
    Severity severity{Severity::none};
    std::string message{};
};

struct Evaluation {
    bool blocked{false};
    std::vector<Finding> findings{};

    bool has_warnings() const;
};

struct SearchOptions {
    std::string query{};
    std::optional<std::string> tag{};
    SortField sort_by{SortField::name};
    bool descending{false};
};

struct Preset {
    std::string id{};
    std::string name{};
    CueList cue_list{};
};

struct CueTemplate {
    std::string id{};
    std::string name{};
    std::vector<std::string> required_tags{};
    std::optional<std::size_t> min_cues{};
    std::optional<double> max_strobe_hz{};
};

struct TemplateCheck {
    std::string criterion{};
    bool present{false};
    bool passed{false};
};

struct TemplateEvaluation {
    bool matches{true};
    std::vector<TemplateCheck> checks{};

    std::size_t failed_count() const;
    std::size_t missing_count() const;
};

Evaluation evaluate(const CueList& list, const SafetyProfile& profile = {});
std::string encode(const CueList& list);
std::optional<CueList> decode(std::string_view text, std::string* error = nullptr);

std::vector<Preset> built_in_presets();
std::vector<CueTemplate> built_in_templates();
TemplateEvaluation evaluate_template(const CueList& list, const CueTemplate& cue_template);

class Registry {
public:
    bool insert(CueList list);
    void upsert(CueList list);
    bool erase(std::string_view id);
    const CueList* find(std::string_view id) const;
    std::vector<std::string> ids() const;
    std::vector<CueList> search(const SearchOptions& options = {}) const;
    void merge(const Registry& other);
    std::string export_text() const;
    bool import_text(std::string_view text, std::string* error = nullptr);
    bool add_preset(std::string_view preset_id, std::string id, std::string name = {});

private:
    std::map<std::string, CueList, std::less<>> entries_{};
};

} // namespace lumen::cueguard

#endif

#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::camstage {

enum class View { side, inside };
enum class ElementKind { truss, fixture };
enum class SortField { name, id };

struct Position {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;

    bool operator==(const Position&) const = default;
};

struct Shot {
    std::string id;
    View view = View::side;
    double reference_pixels = 0.0;
    double reference_size_m = 0.0;
    double horizontal_fov_degrees = 60.0;
    double coverage = 0.0;
};

struct StageElement {
    std::string id;
    ElementKind kind = ElementKind::fixture;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double confidence = 0.0;
    std::optional<double> override_x;
    std::optional<double> override_y;
    std::optional<double> override_z;
    std::vector<std::string> tags;
};

struct CaptureSession {
    std::string id;
    std::string name;
    std::vector<Shot> shots;
    std::vector<StageElement> elements;
};

struct CalibrationResult {
    bool valid = false;
    double meters_per_pixel = 0.0;
};

struct Readiness {
    bool enough_views = false;
    bool enough_coverage = false;
    bool enough_confidence = false;
    bool calibrated = false;
    bool ready = false;
    double coverage = 0.0;
    double mean_confidence = 0.0;
};

struct Preset {
    std::string name;
    std::vector<Shot> shots;
    std::vector<StageElement> elements;
};

struct SearchQuery {
    std::string text;
    std::optional<View> view;
    std::optional<ElementKind> kind;
    std::optional<double> min_confidence;
    SortField sort_by = SortField::name;
    bool descending = false;
};

Position effective_position(const StageElement& element);
void set_manual_position(StageElement& element, const Position& position);
void clear_manual_position(StageElement& element);

CalibrationResult evaluate_scale(double reference_pixels,
                                 double known_size_m);
CalibrationResult evaluate_scale(const Shot& shot);
std::optional<double> focal_length_pixels(double image_width_pixels,
                                          double horizontal_fov_degrees);
Readiness assess_readiness(const CaptureSession& session);

std::optional<std::string> encode(const CaptureSession& session);
std::optional<CaptureSession> decode(std::string_view text);

class Registry {
public:
    Registry();

    bool merge(CaptureSession session);
    bool import_encoded(std::string_view text);
    std::optional<std::string> export_encoded(std::string_view session_id) const;
    const CaptureSession* get(std::string_view session_id) const;
    std::vector<const CaptureSession*> search(const SearchQuery& query) const;

    bool add_preset(Preset preset);
    std::optional<CaptureSession> apply_preset(std::string_view preset_name,
                                               std::string session_id,
                                               std::string session_name) const;
    std::vector<std::string> preset_names() const;

private:
    std::map<std::string, CaptureSession, std::less<>> sessions_;
    std::map<std::string, Preset, std::less<>> presets_;
};

}  // namespace lumen::camstage

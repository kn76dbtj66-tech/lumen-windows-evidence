#pragma once
// S17.08 capture-to-Stage-Designer export + AI geometry source selection.
// Standalone, C++20 stdlib only. Demo/foundation: no camera is opened, no
// capture runs, nothing is transmitted. Camera-capture geometry is only a
// data source the user may explicitly enable; designer-manual geometry is
// the default and wins unless the user enables (and prefers) capture.
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::capxport {

struct Vec3 { double x{0.0}, y{0.0}, z{0.0}; };  // x right, y up, z depth

enum class SourceKind { designer_manual, camera_capture, imported };
enum class Units { meters, centimeters, feet, inches };
enum class ItemKind { truss, fixture };

double unit_to_meters(Units u) noexcept;
const char* to_string(SourceKind k) noexcept;
const char* to_string(Units u) noexcept;
const char* to_string(ItemKind k) noexcept;
bool source_kind_from_string(const std::string& s, SourceKind& out) noexcept;
bool units_from_string(const std::string& s, Units& out) noexcept;
bool item_kind_from_string(const std::string& s, ItemKind& out) noexcept;

struct GeometryItem {
    std::string id;                 // unique within its source
    ItemKind kind{ItemKind::fixture};
    Vec3 position{};                // in the source's units
    double yaw_deg{0.0}, pitch_deg{0.0}, roll_deg{0.0};
    double length{0.0};             // truss span in source units; 0 for fixtures
    double confidence{1.0};         // 0..1 (manual = 1, capture = estimator score)
    std::string label;
};

struct GeometrySource {
    SourceKind kind{SourceKind::designer_manual};
    std::string name;
    Units units{Units::meters};
    double scale{1.0};              // extra multiplier after unit conversion (>0)
    Vec3 origin_offset{};           // metres, added after conversion
    std::vector<GeometryItem> items;
};

// Position of an item normalized to metres (units * scale + origin offset).
Vec3 normalized_position_m(const GeometrySource& src, const GeometryItem& item) noexcept;
double normalized_length_m(const GeometrySource& src, const GeometryItem& item) noexcept;

struct Bounds { Vec3 min{}, max{}; bool empty{true}; };
Bounds compute_bounds_m(const GeometrySource& src) noexcept;

struct ValidationIssue { std::string code; std::string item_id; std::string message; };
struct Validation {
    bool ok{false};
    std::vector<ValidationIssue> errors;
    std::vector<ValidationIssue> warnings;
    Bounds bounds{};
};
// Bounds: finite coords, |x|,|z| <= max_extent_m, y in [min_height_m, max_height_m]
// (after normalization); duplicate/empty ids; confidence in [0,1]; scale > 0;
// truss length > 0; fixture length == 0 (warning if not); low confidence warning.
struct ValidationLimits {
    double max_extent_m{500.0};
    double min_height_m{-10.0};
    double max_height_m{150.0};
    double low_confidence_warn{0.5};
};
Validation validate(const GeometrySource& src, const ValidationLimits& limits = {});

// ---- Source selection policy (AI suggestion, user-gated capture) ----
struct SelectionPolicy {
    bool capture_enabled_by_user{false};   // capture never used without this
    SourceKind preferred{SourceKind::designer_manual};
    double conflict_distance_m{0.25};      // same-id positions farther apart = conflict
    double min_mean_confidence{0.0};       // sources below this are ineligible
};

enum class ConflictKind { position_mismatch, kind_mismatch, only_in_other, only_in_chosen };
struct Conflict {
    ConflictKind kind{ConflictKind::position_mismatch};
    std::string item_id;
    SourceKind other_source{SourceKind::camera_capture};
    double distance_m{0.0};   // for position_mismatch
};

struct Selection {
    bool ok{false};
    int chosen_index{-1};                 // index into the sources vector
    SourceKind chosen_kind{SourceKind::designer_manual};
    std::string reason;
    bool capture_blocked{false};          // capture existed but was not enabled
    std::vector<Conflict> conflicts;      // chosen vs every other eligible source
    // AI suggestion (advisory only; never enables capture by itself):
    SourceKind suggested_kind{SourceKind::designer_manual};
    bool suggestion_requires_user_enable{false};
    std::string suggestion_reason;
};

// Manual wins by default. Capture is chosen only when the user enabled it AND
// prefers it (or no eligible manual/imported source exists). Imported is the
// fallback when manual is absent. Invalid sources are ineligible.
Selection select_source(const std::vector<GeometrySource>& sources,
                        const SelectionPolicy& policy = {});

// ---- Export package for Stage Designer (canonical metres) ----
struct ExportItem {
    std::string id;
    ItemKind kind{ItemKind::fixture};
    Vec3 position_m{};
    double yaw_deg{0.0}, pitch_deg{0.0}, roll_deg{0.0};
    double length_m{0.0};
    double confidence{1.0};
    std::string label;
};
struct ExportPackage {
    int version{1};
    SourceKind source_kind{SourceKind::designer_manual};
    std::string source_name;
    Units source_units{Units::meters};
    double applied_scale{1.0};   // unit_to_meters(source_units) * source.scale
    std::vector<ExportItem> items;
    Bounds bounds{};
    std::uint64_t checksum{0};   // FNV-1a 64 over the canonical payload
};

struct ExportResult {
    bool ok{false};
    Selection selection;
    ExportPackage package;
    std::vector<ValidationIssue> errors;
};
ExportResult build_export(const std::vector<GeometrySource>& sources,
                          const SelectionPolicy& policy = {},
                          const ValidationLimits& limits = {});

// Text encode/decode. Format: header lines, one "item ..." line per item,
// final "checksum <hex16>" line over all preceding bytes. Decode verifies
// checksum, version and field sanity; on failure returns false + error.
std::string encode(const ExportPackage& pkg);
bool decode(const std::string& text, ExportPackage& out, std::string& error);
std::uint64_t checksum_of(const std::string& payload) noexcept;  // FNV-1a 64

}  // namespace lumen::capxport

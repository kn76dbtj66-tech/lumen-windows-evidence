#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::fxprev {

// Renderer-neutral, virtual preview data. It has no hardware output path.
struct Point2 {
    double x{0.0};
    double y{0.0};
};

struct Attributes {
    double intensity{0.0}; // 0..1
    double strobe_hz{0.0};
    double red{0.0};       // RGB: 0..1
    double green{0.0};
    double blue{0.0};
    double pan{0.0};       // -1..1
    double tilt{0.0};      // -1..1
};

struct SafetyCaps {
    double max_intensity{1.0};
    double max_strobe_hz{10.0};
};

struct Fixture {
    std::string id;
    Point2 position;
    double phase_offset{0.0}; // fraction of the effect duration, in [0, 1)
};

struct Keyframe {
    double time_seconds{0.0};
    Attributes values;
};

struct Track {
    std::string fixture_id;
    std::vector<Keyframe> keyframes;
};

struct EffectVariant {
    std::string name;
    std::vector<Track> tracks;
};

struct Session {
    double duration_seconds{1.0};
    SafetyCaps caps;
    std::vector<Fixture> fixtures;
    EffectVariant a;
    EffectVariant b;
};

enum class VariantSlot { a, b };

struct FixturePreview {
    std::string fixture_id;
    Point2 position;
    double phase_offset{0.0};
    Attributes values; // sampled and safety-capped values
};

struct Frame {
    double time_seconds{0.0};
    std::string variant_name;
    std::vector<FixturePreview> fixtures;
};

struct FixtureComparison {
    FixturePreview a;
    FixturePreview b;
    Attributes b_minus_a;
};

struct Comparison {
    double time_seconds{0.0};
    std::vector<FixtureComparison> fixtures;
};

// Hard ceiling for caps; tighten_caps can only reduce the current values.
inline constexpr double kMaxIntensityCap = 1.0;
inline constexpr double kMaxStrobeCapHz = 10.0;

bool validate(const Session& session, std::string* error = nullptr);
bool tighten_caps(Session& session, SafetyCaps requested,
                  std::string* error = nullptr);

Frame render(const Session& session, VariantSlot variant, double time_seconds);
Comparison compare(const Session& session, double time_seconds);

// The versioned text format is deterministic and round-trips valid sessions.
// encode throws std::invalid_argument if the session is invalid.
std::string encode(const Session& session);
std::optional<Session> decode(std::string_view data,
                              std::string* error = nullptr);

} // namespace lumen::fxprev

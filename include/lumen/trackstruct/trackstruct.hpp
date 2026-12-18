#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::trackstruct {

// Curves are frame-indexed. Energy and novelty values are finite and clamped
// to [0, 1]. This model is deterministic and intended for synthetic inputs.
struct AnalysisInput {
    std::vector<double> energy;
    std::vector<double> novelty;
    double frames_per_second{1.0};
    double bpm{120.0};
    std::size_t beats_per_bar{4};
    double downbeat_offset_seconds{0.0};
};

enum class SectionKind {
    unknown,
    low_energy,
    high_energy,
    buildup,
    drop
};

enum class EventKind {
    buildup,
    drop
};

struct Section {
    std::size_t start_frame{};
    std::size_t end_frame{}; // Exclusive.
    SectionKind kind{SectionKind::unknown};
    double confidence{};
};

struct Detection {
    EventKind kind{EventKind::buildup};
    std::size_t start_frame{};
    std::size_t end_frame{}; // Exclusive.
    double confidence{};
};

struct Structure {
    std::size_t frame_count{};
    double frames_per_second{};
    double bpm{};
    std::size_t beats_per_bar{};
    double frames_per_beat{};
    double first_downbeat_frame{};
    std::size_t phrase_length_bars{};
    double phrase_confidence{};
    std::vector<Section> sections;
    std::vector<Detection> detections;
};

// Sections cover the full input and are contiguous. Segmentation combines
// novelty peaks with local energy changes, then snaps candidates to nearby
// bar boundaries. Drop and buildup detections use fixed, documented rules in
// the implementation; labels describe these curve rules, not musical truth.
Structure analyze(const AnalysisInput& input);

// Stable, versioned text encoding. decode rejects malformed or invalid data.
std::string encode(const Structure& structure);
Structure decode(std::string_view encoded);

} // namespace lumen::trackstruct

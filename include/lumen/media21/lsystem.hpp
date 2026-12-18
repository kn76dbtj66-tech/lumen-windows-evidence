#pragma once
// LUMEN media21 — L-system (Lindenmayer grammar) MOCK: bounded
// parallel rewriting, turtle interpretation with a branch stack,
// analytic presets (Koch, dragon, Sierpinski arrowhead, plant,
// Hilbert), segment statistics, fit-to-frame normalisation, a virtual
// preview render and a suggest-only iteration count for a segment
// budget (estimated by symbol counting, without expanding). Pure
// string/geometry maths: no plotter, laser, display/projector/LED/DMX
// or other physical output is driven.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace lumen::media21 {

inline constexpr bool kLSystemMockOnly = true;
std::string lsystemMockDisclaimer();

struct LSystemSpec {
    std::string axiom;
    std::vector<std::pair<char, std::string>> rules; // first match wins
    double angleDeg = 90.0;    // turtle turn for '+' / '-'
    double stepLength = 1.0;   // turtle step for 'F' / 'G' / 'f'
};

enum class LSystemPreset { Koch, Dragon, Sierpinski, Plant, Hilbert };
LSystemSpec lsystemPreset(LSystemPreset preset);
std::string toString(LSystemPreset preset);

// Empty string when the spec is usable, else a human-readable reason.
std::string lsystemValidate(const LSystemSpec& spec);

// Parallel-rewrite `iterations` times. Returns nullopt when the spec
// is invalid, iterations is outside 0..64, or the string would exceed
// maxLength symbols (checked before allocating the oversized string).
std::optional<std::string> lsystemExpand(const LSystemSpec& spec, int iterations,
                                         std::size_t maxLength = 1000000);

struct LSegment {
    double x1 = 0, y1 = 0, x2 = 0, y2 = 0;
    int depth = 0;             // branch-stack depth when drawn
    bool operator==(const LSegment&) const = default;
    [[nodiscard]] double length() const;
};

struct TurtleResult {
    std::vector<LSegment> segments;
    double minX = 0, minY = 0, maxX = 0, maxY = 0; // bbox incl. start
    double totalLength = 0;
    int maxDepth = 0;
    std::size_t unmatchedClose = 0; // ']' with empty stack (ignored)
    std::size_t unclosedOpen = 0;   // '[' never closed
    double endX = 0, endY = 0, endHeadingDeg = 0;
};

// Turtle symbols: F/G draw forward, f move, + turn left by angleDeg,
// - turn right, | reverse, [ push, ] pop; all other symbols ignored.
// Headings are degrees, 0 = +x, positive = counter-clockwise (+y up);
// start heading defaults to +y (up) for plant-like growth.
TurtleResult lsystemInterpret(const std::string& program, double angleDeg,
                              double stepLength, double startHeadingDeg = 90.0);
TurtleResult lsystemRun(const LSystemSpec& spec, int iterations,
                        std::size_t maxLength = 1000000);

// Scale/translate segments to fit a w x h frame (y flipped to screen
// coordinates) preserving aspect, centred, with `margin` pixels spare.
// Degenerate (zero-area) input maps to the frame centre.
std::vector<LSegment> lsystemFit(const std::vector<LSegment>& segments,
                                 int width, int height, double margin = 4.0);

// Virtual preview: fitted segments rasterised (DDA) in `ink` over `bg`,
// deeper branches shaded darker. Never sent to any output.
ledvideo::Frame lsystemRender(const std::vector<LSegment>& segments, int width,
                              int height, ledvideo::Pixel ink = {34, 211, 238, 255},
                              ledvideo::Pixel bg = {17, 19, 24, 255});

struct LSystemSuggestion {
    int iterations = 0;
    std::size_t estimatedSegments = 0;
    double confidence = 0;     // 0..1
    std::string rationale;
};

// Suggest-only: largest iteration count (<= maxIterations) whose
// estimated drawn-segment count fits `segmentBudget`, estimated by
// capped symbol counting so huge expansions are never materialised.
LSystemSuggestion lsystemSuggestIterations(const LSystemSpec& spec,
                                           std::size_t segmentBudget,
                                           int maxIterations = 20);

} // namespace lumen::media21

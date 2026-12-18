// LUMEN media21 — L-system MOCK implementation. See header.
#include "lumen/media21/lsystem.hpp"

#include <algorithm>
#include <cmath>
#include <map>

namespace lumen::media21 {
namespace {
constexpr double kPi = 3.14159265358979323846;
bool finite(double v) { return std::isfinite(v); }
bool draws(char c) { return c == 'F' || c == 'G'; }
} // namespace

std::string lsystemMockDisclaimer() {
    return "mock only: virtual L-system grammar/turtle maths; no plotter, "
           "laser or physical output";
}

std::string toString(LSystemPreset preset) {
    switch (preset) {
    case LSystemPreset::Koch: return "koch";
    case LSystemPreset::Dragon: return "dragon";
    case LSystemPreset::Sierpinski: return "sierpinski";
    case LSystemPreset::Plant: return "plant";
    case LSystemPreset::Hilbert: return "hilbert";
    }
    return "koch";
}

LSystemSpec lsystemPreset(LSystemPreset preset) {
    switch (preset) {
    case LSystemPreset::Koch:
        return {"F", {{'F', "F+F--F+F"}}, 60.0, 1.0};
    case LSystemPreset::Dragon:
        return {"FX", {{'X', "X+YF+"}, {'Y', "-FX-Y"}}, 90.0, 1.0};
    case LSystemPreset::Sierpinski: // arrowhead, F/G both draw
        return {"F", {{'F', "G-F-G"}, {'G', "F+G+F"}}, 60.0, 1.0};
    case LSystemPreset::Plant:
        return {"X", {{'X', "F+[[X]-X]-F[-FX]+X"}, {'F', "FF"}}, 25.0, 1.0};
    case LSystemPreset::Hilbert:
        return {"A", {{'A', "+BF-AFA-FB+"}, {'B', "-AF+BFB+FA-"}}, 90.0, 1.0};
    }
    return {};
}

std::string lsystemValidate(const LSystemSpec& spec) {
    if (spec.axiom.empty()) return "axiom is empty";
    if (!finite(spec.angleDeg)) return "angle is not finite";
    if (!finite(spec.stepLength) || spec.stepLength <= 0) {
        return "step length must be positive";
    }
    for (std::size_t i = 0; i < spec.rules.size(); ++i) {
        for (std::size_t j = i + 1; j < spec.rules.size(); ++j) {
            if (spec.rules[i].first == spec.rules[j].first) {
                return "duplicate rule for one symbol";
            }
        }
    }
    return {};
}

std::optional<std::string> lsystemExpand(const LSystemSpec& spec, int iterations,
                                         std::size_t maxLength) {
    if (!lsystemValidate(spec).empty() || iterations < 0 || iterations > 64 ||
        maxLength == 0 || spec.axiom.size() > maxLength) {
        return std::nullopt;
    }
    std::map<char, const std::string*> rule;
    for (const auto& [symbol, replacement] : spec.rules) rule[symbol] = &replacement;
    std::string current = spec.axiom;
    for (int i = 0; i < iterations; ++i) {
        std::size_t nextSize = 0;
        for (char c : current) {
            const auto it = rule.find(c);
            nextSize += it == rule.end() ? 1 : it->second->size();
            if (nextSize > maxLength) return std::nullopt;
        }
        std::string next;
        next.reserve(nextSize);
        for (char c : current) {
            const auto it = rule.find(c);
            if (it == rule.end()) next += c;
            else next += *it->second;
        }
        current = std::move(next);
    }
    return current;
}

double LSegment::length() const {
    return std::hypot(x2 - x1, y2 - y1);
}

TurtleResult lsystemInterpret(const std::string& program, double angleDeg,
                              double stepLength, double startHeadingDeg) {
    TurtleResult out;
    if (!finite(angleDeg) || !finite(stepLength) || stepLength <= 0 ||
        !finite(startHeadingDeg)) {
        return out;
    }
    struct State { double x, y, heading; };
    std::vector<State> stack;
    State cur{0, 0, startHeadingDeg};
    auto growBbox = [&](double x, double y) {
        out.minX = std::min(out.minX, x);
        out.minY = std::min(out.minY, y);
        out.maxX = std::max(out.maxX, x);
        out.maxY = std::max(out.maxY, y);
    };
    for (char c : program) {
        switch (c) {
        case 'F':
        case 'G':
        case 'f': {
            const double rad = cur.heading * kPi / 180.0;
            const double nx = cur.x + stepLength * std::cos(rad);
            const double ny = cur.y + stepLength * std::sin(rad);
            if (draws(c)) {
                LSegment seg{cur.x, cur.y, nx, ny, int(stack.size())};
                out.totalLength += seg.length();
                out.segments.push_back(seg);
            }
            cur.x = nx;
            cur.y = ny;
            growBbox(nx, ny);
            break;
        }
        case '+': cur.heading += angleDeg; break;
        case '-': cur.heading -= angleDeg; break;
        case '|': cur.heading += 180.0; break;
        case '[':
            stack.push_back(cur);
            out.maxDepth = std::max(out.maxDepth, int(stack.size()));
            break;
        case ']':
            if (stack.empty()) {
                ++out.unmatchedClose;
            } else {
                cur = stack.back();
                stack.pop_back();
            }
            break;
        default: break; // rewriting-only symbols are ignored
        }
    }
    out.unclosedOpen = stack.size();
    out.endX = cur.x;
    out.endY = cur.y;
    out.endHeadingDeg = cur.heading;
    return out;
}

TurtleResult lsystemRun(const LSystemSpec& spec, int iterations,
                        std::size_t maxLength) {
    const auto program = lsystemExpand(spec, iterations, maxLength);
    if (!program) return {};
    return lsystemInterpret(*program, spec.angleDeg, spec.stepLength);
}

std::vector<LSegment> lsystemFit(const std::vector<LSegment>& segments,
                                 int width, int height, double margin) {
    if (segments.empty() || width <= 0 || height <= 0 || !finite(margin)) return {};
    double minX = segments[0].x1, minY = segments[0].y1;
    double maxX = minX, maxY = minY;
    for (const auto& s : segments) {
        minX = std::min({minX, s.x1, s.x2});
        minY = std::min({minY, s.y1, s.y2});
        maxX = std::max({maxX, s.x1, s.x2});
        maxY = std::max({maxY, s.y1, s.y2});
    }
    const double m = std::clamp(margin, 0.0, std::min(width, height) / 2.0);
    const double availW = std::max(1.0, width - 2.0 * m);
    const double availH = std::max(1.0, height - 2.0 * m);
    const double spanX = maxX - minX, spanY = maxY - minY;
    double scale = 1.0;
    if (spanX > 0 && spanY > 0) scale = std::min(availW / spanX, availH / spanY);
    else if (spanX > 0) scale = availW / spanX;
    else if (spanY > 0) scale = availH / spanY;
    const double cx = (minX + maxX) / 2.0, cy = (minY + maxY) / 2.0;
    std::vector<LSegment> out;
    out.reserve(segments.size());
    for (const auto& s : segments) {
        out.push_back({width / 2.0 + (s.x1 - cx) * scale,
                       height / 2.0 - (s.y1 - cy) * scale, // y flip
                       width / 2.0 + (s.x2 - cx) * scale,
                       height / 2.0 - (s.y2 - cy) * scale, s.depth});
    }
    return out;
}

ledvideo::Frame lsystemRender(const std::vector<LSegment>& segments, int width,
                              int height, ledvideo::Pixel ink, ledvideo::Pixel bg) {
    if (width <= 0 || height <= 0) return {};
    ledvideo::Frame frame(width, height, bg);
    const auto fitted = lsystemFit(segments, width, height);
    int maxDepth = 0;
    for (const auto& s : fitted) maxDepth = std::max(maxDepth, s.depth);
    for (const auto& s : fitted) {
        const double shade =
            maxDepth > 0 ? 1.0 - 0.55 * double(s.depth) / double(maxDepth) : 1.0;
        const ledvideo::Pixel colour{
            std::uint8_t(std::clamp(ink.r * shade, 0.0, 255.0)),
            std::uint8_t(std::clamp(ink.g * shade, 0.0, 255.0)),
            std::uint8_t(std::clamp(ink.b * shade, 0.0, 255.0)), ink.a};
        const int steps = std::max(
            1, int(std::ceil(std::max(std::abs(s.x2 - s.x1), std::abs(s.y2 - s.y1)))));
        for (int i = 0; i <= steps; ++i) {
            const double t = double(i) / double(steps);
            frame.set(int(std::lround(s.x1 + (s.x2 - s.x1) * t)),
                      int(std::lround(s.y1 + (s.y2 - s.y1) * t)), colour);
        }
    }
    return frame;
}

LSystemSuggestion lsystemSuggestIterations(const LSystemSpec& spec,
                                           std::size_t segmentBudget,
                                           int maxIterations) {
    LSystemSuggestion out;
    if (!lsystemValidate(spec).empty() || segmentBudget == 0 || maxIterations < 0) {
        out.rationale = "invalid spec or budget; no suggestion";
        return out;
    }
    const int cap = std::min(maxIterations, 64);
    // Count symbols per iteration, saturating above the budget so the
    // estimate stays exact where it matters and never overflows.
    const std::size_t sat = segmentBudget + 1;
    auto addSat = [&](std::size_t a, std::size_t b) {
        return std::min(sat, a + std::min(sat, b));
    };
    std::map<char, std::size_t> counts;
    for (char c : spec.axiom) counts[c] = addSat(counts[c], 1);
    auto drawn = [&]() {
        std::size_t n = 0;
        for (const auto& [c, count] : counts) {
            if (draws(c)) n = addSat(n, count);
        }
        return n;
    };
    int best = 0;
    std::size_t bestDrawn = drawn();
    if (bestDrawn > segmentBudget) {
        out.iterations = 0;
        out.estimatedSegments = bestDrawn;
        out.confidence = 0.6;
        out.rationale = "axiom alone exceeds the F/G segment budget "
                        "(suggest-only)";
        return out;
    }
    for (int i = 1; i <= cap; ++i) {
        std::map<char, std::size_t> next;
        for (const auto& [c, count] : counts) {
            const auto it = std::find_if(
                spec.rules.begin(), spec.rules.end(),
                [&](const auto& rule) { return rule.first == c; });
            if (it == spec.rules.end()) {
                next[c] = addSat(next[c], count);
            } else {
                for (char produced : it->second) {
                    // count * multiplicity, saturated
                    std::size_t add = 0;
                    for (std::size_t k = 0; k < count && add < sat; ++k) {
                        add = addSat(add, 1);
                    }
                    next[produced] = addSat(next[produced], add);
                }
            }
        }
        counts = std::move(next);
        const std::size_t d = drawn();
        if (d > segmentBudget) break;
        best = i;
        bestDrawn = d;
    }
    out.iterations = best;
    out.estimatedSegments = bestDrawn;
    out.confidence = 0.95;
    out.rationale = "largest iteration count whose estimated F/G segment "
                    "count fits the budget (suggest-only)";
    return out;
}

} // namespace lumen::media21

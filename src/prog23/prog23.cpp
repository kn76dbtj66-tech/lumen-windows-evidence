// LUMEN prog23 implementation. See include/lumen/prog23/prog23.hpp.
#include "lumen/prog23/prog23.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <numeric>
#include <queue>

namespace lumen::prog23 {
namespace {

bool finite(double v) { return std::isfinite(v); }
std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}
double clampRange(double v, double lo, double hi) {
    if (!finite(v)) return lo;
    return std::min(hi, std::max(lo, v));
}
double lerp(double a, double b, double t) { return a + (b - a) * t; }
double fract(double v) { return v - std::floor(v); }
std::vector<FixtureId> dedupFixtures(const std::vector<FixtureId>& fixtures) {
    std::vector<FixtureId> out;
    std::set<FixtureId> seen;
    for (FixtureId id : fixtures)
        if (prog2::validFixture(id) && seen.insert(id).second)
            out.push_back(id);
    return out;
}
std::optional<double> valueAt(const ValueMap& values, FixtureId fixture,
                              const std::string& attribute) {
    auto fi = values.find(fixture);
    if (fi == values.end()) return std::nullopt;
    auto ai = fi->second.find(attribute);
    if (ai == fi->second.end() || !finite(ai->second)) return std::nullopt;
    return prog2::clamp01(ai->second);
}
EditReport23 fromReport14(const prog14::EditReport14& r) {
    EditReport23 out;
    out.applied = r.applied;
    out.skippedParked = r.skippedParked;
    out.skippedLocked = r.skippedLocked;
    out.skippedDenied = r.skippedDenied;
    out.skippedOther = r.skippedOther;
    out.removed = r.removed;
    out.shaped = r.shaped;
    out.blind = r.blind;
    return out;
}
EditReport23 fromReport22(const prog22::EditReport22& r) {
    EditReport23 out;
    out.applied = r.applied;
    out.skippedParked = r.skippedParked;
    out.skippedLocked = r.skippedLocked;
    out.skippedDenied = r.skippedDenied;
    out.skippedOther = r.skippedOther;
    out.removed = r.removed;
    out.shaped = r.shaped;
    out.blind = r.blind;
    return out;
}
void checkUnit(std::vector<std::string>& problems, const char* what,
               double v) {
    if (!finite(v) || v < 0.0 || v > 1.0)
        problems.push_back(std::string(what) + " out of range 0..1");
}
void checkColumns(std::vector<std::string>& problems, int columns) {
    if (columns < 1 || columns > 1024)
        problems.push_back("columns out of range 1..1024");
}
int gridColumns(int columns, std::size_t n) {
    int cols = std::max(1, columns);
    if (n > 0) cols = std::min(cols, static_cast<int>(n));
    return cols;
}

} // namespace

// ====================================================== isotonic regression
std::string isoDirectionName(IsoDirection d) {
    return d == IsoDirection::Increasing ? "increasing" : "decreasing";
}
std::optional<IsoDirection> isoDirectionFromName(const std::string& name) {
    std::string n = lower(name);
    if (n == "increasing" || n == "up") return IsoDirection::Increasing;
    if (n == "decreasing" || n == "down") return IsoDirection::Decreasing;
    return std::nullopt;
}

std::vector<double> isotonicFit(const std::vector<double>& values,
                                const std::vector<double>& weights,
                                IsoDirection direction, double minStep) {
    const std::size_t n = values.size();
    std::vector<double> out(n, 0.0);
    if (n == 0) return out;
    const double step = finite(minStep) ? std::max(0.0, minStep) : 0.0;
    const double sign = direction == IsoDirection::Increasing ? 1.0 : -1.0;
    // Work in increasing space: z_i = sign*y_i - i*step, fit
    // non-decreasing, then invert. PAVA with weighted blocks.
    struct Block { std::size_t start, end; double wsum, wmean; };
    std::vector<Block> blocks;
    for (std::size_t i = 0; i < n; ++i) {
        double y = finite(values[i]) ? values[i] : 0.0;
        double z = sign * y - static_cast<double>(i) * step;
        double w = 1.0;
        if (i < weights.size() && finite(weights[i]) && weights[i] > 0.0)
            w = weights[i];
        blocks.push_back({i, i, w, z});
        while (blocks.size() >= 2) {
            Block& last = blocks.back();
            Block& prev = blocks[blocks.size() - 2];
            if (prev.wmean <= last.wmean) break;
            double wsum = prev.wsum + last.wsum;
            double wmean =
                (prev.wmean * prev.wsum + last.wmean * last.wsum) / wsum;
            prev.end = last.end;
            prev.wsum = wsum;
            prev.wmean = wmean;
            blocks.pop_back();
        }
    }
    for (const Block& b : blocks)
        for (std::size_t i = b.start; i <= b.end; ++i)
            out[i] = sign * (b.wmean + static_cast<double>(i) * step);
    return out;
}

std::vector<std::string> IsoSpec::validate() const {
    std::vector<std::string> problems;
    if (!finite(minStep) || minStep < 0.0 || minStep > 0.25)
        problems.push_back("isotonic minStep out of range 0..0.25");
    checkUnit(problems, "isotonic amount", amount);
    return problems;
}

IsoPlan planIsotonic(const std::vector<FixtureId>& fixtures,
                     const std::string& attribute, const ValueMap& current,
                     const IsoSpec& spec) {
    IsoPlan plan;
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<FixtureId> present;
    std::vector<double> vals;
    for (FixtureId id : ids) {
        if (auto v = valueAt(current, id, attr)) {
            present.push_back(id);
            vals.push_back(*v);
        } else {
            plan.missing.push_back(id);
        }
    }
    if (present.empty()) return plan;
    const double step = clampRange(spec.minStep, 0.0, 0.25);
    const double amount = prog2::clamp01(spec.amount);
    for (std::size_t i = 1; i < vals.size(); ++i) {
        bool bad = spec.direction == IsoDirection::Increasing
                       ? vals[i] < vals[i - 1] + step - 1e-12
                       : vals[i] > vals[i - 1] - step + 1e-12;
        if (bad) ++plan.violations;
    }
    std::vector<double> fit = isotonicFit(vals, {}, spec.direction, step);
    for (std::size_t i = 0; i < present.size(); ++i) {
        double fitted = prog2::clamp01(fit[i]);
        double out = prog2::clamp01(lerp(vals[i], fitted, amount));
        plan.values[present[i]][attr] = out;
        double resid = fitted - vals[i];
        plan.residualSse += resid * resid;
        double delta = std::abs(out - vals[i]);
        if (delta > 1e-12) ++plan.changed;
        plan.maxDelta = std::max(plan.maxDelta, delta);
        // Blocks are runs of equal fitted level (pre-blend). With
        // minStep > 0 a pooled block rises by step each cell, so
        // group by the underlying pooled level fit[i] -/+ i*step.
        double level = spec.direction == IsoDirection::Increasing
                           ? fit[i] - static_cast<double>(i) * step
                           : fit[i] + static_cast<double>(i) * step;
        if (!plan.blocks.empty()) {
            const IsoBlock& last = plan.blocks.back();
            double lastLevel = spec.direction == IsoDirection::Increasing
                            ? fit[last.start] -
                                  static_cast<double>(last.start) * step
                            : fit[last.start] +
                                  static_cast<double>(last.start) * step;
            if (std::abs(level - lastLevel) <= 1e-12) {
                plan.blocks.back().end = i;
                continue;
            }
        }
        plan.blocks.push_back({i, i, fitted});
    }
    return plan;
}

// ===================================================== connected components
std::string connectivityName(Connectivity c) {
    return c == Connectivity::Four ? "four" : "eight";
}
std::optional<Connectivity> connectivityFromName(const std::string& name) {
    std::string n = lower(name);
    if (n == "four" || n == "4") return Connectivity::Four;
    if (n == "eight" || n == "8") return Connectivity::Eight;
    return std::nullopt;
}
std::string componentModeName(ComponentMode m) {
    switch (m) {
        case ComponentMode::LabelLevel: return "label";
        case ComponentMode::SizeLevel: return "size";
        case ComponentMode::MeanLevel: return "mean";
        case ComponentMode::KeepLargest: return "keep-largest";
        case ComponentMode::RemoveSmall: return "remove-small";
    }
    return "label";
}
std::optional<ComponentMode> componentModeFromName(const std::string& name) {
    std::string n = lower(name);
    if (n == "label") return ComponentMode::LabelLevel;
    if (n == "size") return ComponentMode::SizeLevel;
    if (n == "mean") return ComponentMode::MeanLevel;
    if (n == "keep-largest" || n == "keeplargest")
        return ComponentMode::KeepLargest;
    if (n == "remove-small" || n == "removesmall")
        return ComponentMode::RemoveSmall;
    return std::nullopt;
}

std::vector<std::string> ComponentSpec::validate() const {
    std::vector<std::string> problems;
    checkColumns(problems, columns);
    checkUnit(problems, "components threshold", threshold);
    if (minSize < 1 || minSize > 100000)
        problems.push_back("components minSize out of range 1..100000");
    checkUnit(problems, "components lo", lo);
    checkUnit(problems, "components hi", hi);
    if (finite(lo) && finite(hi) && lo > hi)
        problems.push_back("components lo above hi");
    checkUnit(problems, "components amount", amount);
    return problems;
}

ComponentPlan planComponents(const std::vector<FixtureId>& fixtures,
                             const std::string& attribute,
                             const ValueMap& current,
                             const ComponentSpec& spec) {
    ComponentPlan plan;
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    std::string attr = prog2::normalizeAttr(attribute);
    const std::size_t n = ids.size();
    if (n == 0) return plan;
    const int cols = gridColumns(spec.columns, n);
    const int rows = static_cast<int>((n + cols - 1) / cols);
    std::vector<std::optional<double>> cell(n);
    std::vector<bool> mask(n, false);
    const double threshold = prog2::clamp01(spec.threshold);
    for (std::size_t i = 0; i < n; ++i) {
        cell[i] = valueAt(current, ids[i], attr);
        if (!cell[i]) {
            plan.missing.push_back(ids[i]);
        } else {
            mask[i] = spec.invertMask ? *cell[i] < threshold
                                      : *cell[i] >= threshold;
            if (mask[i]) ++plan.maskCount;
        }
    }
    static constexpr int kFour[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    static constexpr int kEight[8][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1},
                                         {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    const int (*dirs)[2] =
        spec.connectivity == Connectivity::Eight ? kEight : kFour;
    const int dirCount = spec.connectivity == Connectivity::Eight ? 8 : 4;
    std::vector<int> label(n, -1);
    for (std::size_t start = 0; start < n; ++start) {
        if (!mask[start] || label[start] >= 0) continue;
        ComponentInfo info;
        info.label = static_cast<int>(plan.components.size());
        info.minRow = info.maxRow = static_cast<int>(start) / cols;
        info.minCol = info.maxCol = static_cast<int>(start) % cols;
        info.minValue = info.maxValue = *cell[start];
        std::vector<std::size_t> members;
        std::queue<std::size_t> queue;
        queue.push(start);
        label[start] = info.label;
        double sum = 0.0;
        while (!queue.empty()) {
            std::size_t cur = queue.front();
            queue.pop();
            members.push_back(cur);
            int r = static_cast<int>(cur) / cols;
            int c = static_cast<int>(cur) % cols;
            info.minRow = std::min(info.minRow, r);
            info.maxRow = std::max(info.maxRow, r);
            info.minCol = std::min(info.minCol, c);
            info.maxCol = std::max(info.maxCol, c);
            info.minValue = std::min(info.minValue, *cell[cur]);
            info.maxValue = std::max(info.maxValue, *cell[cur]);
            sum += *cell[cur];
            for (int d = 0; d < dirCount; ++d) {
                int nr = r + dirs[d][1];
                int nc = c + dirs[d][0];
                if (nr < 0 || nr >= rows || nc < 0 || nc >= cols) continue;
                std::size_t ni = static_cast<std::size_t>(nr * cols + nc);
                if (ni >= n || !mask[ni] || label[ni] >= 0) continue;
                label[ni] = info.label;
                queue.push(ni);
            }
        }
        std::sort(members.begin(), members.end());  // scan order
        for (std::size_t m : members) {
            info.fixtures.push_back(ids[m]);
            plan.labelOf[ids[m]] = info.label;
        }
        info.mean = members.empty() ? 0.0
                                    : sum / static_cast<double>(members.size());
        plan.largestSize = std::max(plan.largestSize, members.size());
        plan.components.push_back(std::move(info));
    }
    int largestLabel = -1;
    for (const ComponentInfo& info : plan.components)
        if (info.size() == plan.largestSize) {
            largestLabel = info.label;
            break;  // earliest wins ties
        }
    const double lo = prog2::clamp01(spec.lo);
    const double hi = prog2::clamp01(spec.hi);
    const double amount = prog2::clamp01(spec.amount);
    const std::size_t compCount = plan.components.size();
    for (std::size_t i = 0; i < n; ++i) {
        if (!cell[i]) continue;
        double target = *cell[i];
        switch (spec.mode) {
            case ComponentMode::LabelLevel:
                if (label[i] >= 0) {
                    double u = compCount <= 1
                                   ? 0.5
                                   : static_cast<double>(label[i]) /
                                         static_cast<double>(compCount - 1);
                    target = lerp(lo, hi, u);
                } else {
                    target = lo;
                }
                break;
            case ComponentMode::SizeLevel:
                if (label[i] >= 0 && plan.largestSize > 0) {
                    double u =
                        static_cast<double>(
                            plan.components[static_cast<std::size_t>(label[i])]
                                .size()) /
                        static_cast<double>(plan.largestSize);
                    target = lerp(lo, hi, u);
                } else {
                    target = lo;
                }
                break;
            case ComponentMode::MeanLevel:
                if (label[i] >= 0)
                    target = plan.components[static_cast<std::size_t>(label[i])]
                                 .mean;
                break;
            case ComponentMode::KeepLargest:
                target = label[i] == largestLabel && label[i] >= 0
                             ? *cell[i]
                             : lo;
                break;
            case ComponentMode::RemoveSmall:
                if (label[i] >= 0 &&
                    static_cast<int>(plan.components[static_cast<std::size_t>(
                                         label[i])]
                                         .size()) < std::max(1, spec.minSize))
                    target = lo;
                break;
        }
        plan.values[ids[i]][attr] =
            prog2::clamp01(lerp(*cell[i], target, amount));
    }
    return plan;
}

// ======================================================== bilateral filter
std::vector<std::string> BilateralSpec::validate() const {
    std::vector<std::string> problems;
    checkColumns(problems, columns);
    if (radius < 0 || radius > 8)
        problems.push_back("bilateral radius out of range 0..8");
    if (!finite(sigmaSpace) || sigmaSpace < 0.01 || sigmaSpace > 16.0)
        problems.push_back("bilateral sigmaSpace out of range 0.01..16");
    if (!finite(sigmaRange) || sigmaRange < 0.001 || sigmaRange > 2.0)
        problems.push_back("bilateral sigmaRange out of range 0.001..2");
    if (iterations < 1 || iterations > 16)
        problems.push_back("bilateral iterations out of range 1..16");
    checkUnit(problems, "bilateral amount", amount);
    return problems;
}

namespace {
double meanGradient(const std::vector<std::optional<double>>& cell, int cols,
                    int rows, std::size_t n) {
    double sum = 0.0;
    std::size_t pairs = 0;
    for (std::size_t i = 0; i < n; ++i) {
        if (!cell[i]) continue;
        int r = static_cast<int>(i) / cols;
        int c = static_cast<int>(i) % cols;
        const int nb[2][2] = {{1, 0}, {0, 1}};
        for (const auto& d : nb) {
            int nr = r + d[1], nc = c + d[0];
            if (nr >= rows || nc >= cols) continue;
            std::size_t ni = static_cast<std::size_t>(nr * cols + nc);
            if (ni >= n || !cell[ni]) continue;
            sum += std::abs(*cell[i] - *cell[ni]);
            ++pairs;
        }
    }
    return pairs == 0 ? 0.0 : sum / static_cast<double>(pairs);
}
} // namespace

BilateralPlan planBilateral(const std::vector<FixtureId>& fixtures,
                            const std::string& attribute,
                            const ValueMap& current,
                            const BilateralSpec& spec) {
    BilateralPlan plan;
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    std::string attr = prog2::normalizeAttr(attribute);
    const std::size_t n = ids.size();
    if (n == 0) return plan;
    const int cols = gridColumns(spec.columns, n);
    const int rows = static_cast<int>((n + cols - 1) / cols);
    std::vector<std::optional<double>> original(n);
    std::size_t present = 0;
    double sumBefore = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        original[i] = valueAt(current, ids[i], attr);
        if (original[i]) {
            ++present;
            sumBefore += *original[i];
        } else {
            plan.missing.push_back(ids[i]);
        }
    }
    if (present == 0) return plan;
    plan.meanBefore = sumBefore / static_cast<double>(present);
    plan.gradientBefore = meanGradient(original, cols, rows, n);
    const int radius = std::min(8, std::max(0, spec.radius));
    const double sigmaSpace = clampRange(spec.sigmaSpace, 0.01, 16.0);
    const double sigmaRange = clampRange(spec.sigmaRange, 0.001, 2.0);
    const int iterations = std::min(16, std::max(1, spec.iterations));
    std::vector<std::optional<double>> cur = original;
    for (int iter = 0; iter < iterations && radius > 0; ++iter) {
        std::vector<std::optional<double>> next = cur;
        for (std::size_t i = 0; i < n; ++i) {
            if (!cur[i]) continue;
            int r = static_cast<int>(i) / cols;
            int c = static_cast<int>(i) % cols;
            double wsum = 0.0, vsum = 0.0;
            for (int dr = -radius; dr <= radius; ++dr) {
                for (int dc = -radius; dc <= radius; ++dc) {
                    int nr = r + dr, nc = c + dc;
                    if (nr < 0 || nr >= rows || nc < 0 || nc >= cols)
                        continue;
                    std::size_t ni =
                        static_cast<std::size_t>(nr * cols + nc);
                    if (ni >= n || !cur[ni]) continue;
                    double dist2 = static_cast<double>(dc * dc + dr * dr);
                    double dv = *cur[ni] - *cur[i];
                    double w =
                        std::exp(-dist2 / (2.0 * sigmaSpace * sigmaSpace)) *
                        std::exp(-dv * dv / (2.0 * sigmaRange * sigmaRange));
                    wsum += w;
                    vsum += w * *cur[ni];
                }
            }
            if (wsum > 0.0) next[i] = vsum / wsum;
        }
        cur = std::move(next);
    }
    plan.gradientAfter = meanGradient(cur, cols, rows, n);
    const double amount = prog2::clamp01(spec.amount);
    double sumAfter = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        if (!original[i] || !cur[i]) continue;
        double out = prog2::clamp01(lerp(*original[i], *cur[i], amount));
        plan.values[ids[i]][attr] = out;
        sumAfter += out;
        double delta = std::abs(out - *original[i]);
        if (delta > 1e-12) ++plan.changed;
        plan.maxDelta = std::max(plan.maxDelta, delta);
    }
    plan.meanAfter = sumAfter / static_cast<double>(present);
    return plan;
}

// ============================================================ phyllotaxis
double goldenAngleDegrees() {
    const double phi = (1.0 + std::sqrt(5.0)) / 2.0;
    return 360.0 / (phi * phi);
}
namespace {
double resolveDivergence(double divergenceDegrees) {
    if (!finite(divergenceDegrees) || divergenceDegrees <= 0.0 ||
        divergenceDegrees >= 360.0)
        return goldenAngleDegrees();
    return divergenceDegrees;
}
} // namespace
PhylloPoint phyllotaxisPoint(std::size_t index, double divergenceDegrees) {
    double div = resolveDivergence(divergenceDegrees);
    PhylloPoint point;
    point.radius = std::sqrt(static_cast<double>(index));
    point.angleDegrees = static_cast<double>(index) * div;
    const double pi = std::acos(-1.0);
    double theta = point.angleDegrees * pi / 180.0;
    point.x = point.radius * std::cos(theta);
    point.y = point.radius * std::sin(theta);
    return point;
}
std::string phylloModeName(PhylloMode m) {
    switch (m) {
        case PhylloMode::Radius: return "radius";
        case PhylloMode::Angle: return "angle";
        case PhylloMode::SpiralIndex: return "spiral";
        case PhylloMode::Ring: return "ring";
    }
    return "radius";
}
std::optional<PhylloMode> phylloModeFromName(const std::string& name) {
    std::string n = lower(name);
    if (n == "radius") return PhylloMode::Radius;
    if (n == "angle") return PhylloMode::Angle;
    if (n == "spiral" || n == "index") return PhylloMode::SpiralIndex;
    if (n == "ring") return PhylloMode::Ring;
    return std::nullopt;
}
double PhylloSpec::divergence() const {
    return resolveDivergence(divergenceDegrees);
}
std::vector<std::string> PhylloSpec::validate() const {
    std::vector<std::string> problems;
    if (!finite(divergenceDegrees) || divergenceDegrees < 0.0 ||
        divergenceDegrees >= 360.0)
        problems.push_back(
            "phyllotaxis divergenceDegrees out of range [0,360)");
    if (!finite(phaseTurns))
        problems.push_back("phyllotaxis phaseTurns not finite");
    checkUnit(problems, "phyllotaxis lo", lo);
    checkUnit(problems, "phyllotaxis hi", hi);
    if (finite(lo) && finite(hi) && lo > hi)
        problems.push_back("phyllotaxis lo above hi");
    return problems;
}

PhylloPlan planPhyllotaxis(const std::vector<FixtureId>& fixtures,
                           const std::string& attribute,
                           const PhylloSpec& spec) {
    PhylloPlan plan;
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    std::string attr = prog2::normalizeAttr(attribute);
    const std::size_t n = ids.size();
    if (n == 0) return plan;
    const double div = spec.divergence();
    const double phase = finite(spec.phaseTurns) ? spec.phaseTurns : 0.0;
    const double lo = prog2::clamp01(spec.lo);
    const double hi = prog2::clamp01(spec.hi);
    plan.points.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        plan.points.push_back(phyllotaxisPoint(i, div));
        double u = 0.5;
        if (n > 1) {
            switch (spec.mode) {
                case PhylloMode::Radius:
                    u = std::sqrt(static_cast<double>(i) /
                                  static_cast<double>(n - 1));
                    break;
                case PhylloMode::Angle:
                    u = fract(static_cast<double>(i) * div / 360.0 + phase);
                    break;
                case PhylloMode::SpiralIndex:
                    u = static_cast<double>(i) /
                        static_cast<double>(n - 1);
                    break;
                case PhylloMode::Ring:
                    u = fract(std::sqrt(static_cast<double>(i)) + phase);
                    break;
            }
        }
        if (spec.reverse) u = 1.0 - u;
        plan.values[ids[i]][attr] = prog2::clamp01(lerp(lo, hi, u));
    }
    if (n >= 2) {
        double best = std::numeric_limits<double>::max();
        for (std::size_t i = 0; i < n; ++i)
            for (std::size_t j = i + 1; j < n; ++j) {
                double dx = plan.points[i].x - plan.points[j].x;
                double dy = plan.points[i].y - plan.points[j].y;
                best = std::min(best, std::sqrt(dx * dx + dy * dy));
            }
        plan.minSpacing = best / std::sqrt(static_cast<double>(n - 1));
    }
    return plan;
}

std::vector<FixtureId> phyllotaxisOrder(
    const std::vector<FixtureId>& fixtures, const PhylloSpec& spec) {
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    const double div = spec.divergence();
    const double phase = finite(spec.phaseTurns) ? spec.phaseTurns : 0.0;
    std::vector<std::size_t> order(ids.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b) {
                         double ta = fract(static_cast<double>(a) * div /
                                               360.0 +
                                           phase);
                         double tb = fract(static_cast<double>(b) * div /
                                               360.0 +
                                           phase);
                         if (ta != tb) return ta < tb;
                         return a < b;
                     });
    std::vector<FixtureId> out;
    out.reserve(ids.size());
    for (std::size_t i : order) out.push_back(ids[i]);
    return out;
}

// ==================================================== Gray-Scott diffusion
std::string grayScottPresetName(GrayScottPreset p) {
    switch (p) {
        case GrayScottPreset::Mitosis: return "mitosis";
        case GrayScottPreset::Coral: return "coral";
        case GrayScottPreset::Spots: return "spots";
        case GrayScottPreset::Maze: return "maze";
        case GrayScottPreset::Waves: return "waves";
        case GrayScottPreset::Custom: return "custom";
    }
    return "coral";
}
std::optional<GrayScottPreset> grayScottPresetFromName(
    const std::string& name) {
    std::string n = lower(name);
    if (n == "mitosis") return GrayScottPreset::Mitosis;
    if (n == "coral") return GrayScottPreset::Coral;
    if (n == "spots") return GrayScottPreset::Spots;
    if (n == "maze") return GrayScottPreset::Maze;
    if (n == "waves") return GrayScottPreset::Waves;
    if (n == "custom") return GrayScottPreset::Custom;
    return std::nullopt;
}
std::pair<double, double> grayScottPresetParams(GrayScottPreset p) {
    switch (p) {
        case GrayScottPreset::Mitosis: return {0.0367, 0.0649};
        case GrayScottPreset::Coral: return {0.0545, 0.0620};
        case GrayScottPreset::Spots: return {0.0350, 0.0650};
        case GrayScottPreset::Maze: return {0.0290, 0.0570};
        case GrayScottPreset::Waves: return {0.0140, 0.0450};
        case GrayScottPreset::Custom: return {0.0545, 0.0620};
    }
    return {0.0545, 0.0620};
}
std::string grayScottSeedName(GrayScottSeed s) {
    switch (s) {
        case GrayScottSeed::Centre: return "centre";
        case GrayScottSeed::Ring: return "ring";
        case GrayScottSeed::FromCurrent: return "current";
    }
    return "centre";
}
std::optional<GrayScottSeed> grayScottSeedFromName(const std::string& name) {
    std::string n = lower(name);
    if (n == "centre" || n == "center") return GrayScottSeed::Centre;
    if (n == "ring") return GrayScottSeed::Ring;
    if (n == "current" || n == "from-current")
        return GrayScottSeed::FromCurrent;
    return std::nullopt;
}
std::string grayScottFieldName(GrayScottField f) {
    switch (f) {
        case GrayScottField::V: return "v";
        case GrayScottField::U: return "u";
        case GrayScottField::Difference: return "difference";
    }
    return "v";
}
std::optional<GrayScottField> grayScottFieldFromName(
    const std::string& name) {
    std::string n = lower(name);
    if (n == "v") return GrayScottField::V;
    if (n == "u") return GrayScottField::U;
    if (n == "difference" || n == "diff") return GrayScottField::Difference;
    return std::nullopt;
}
std::pair<double, double> GrayScottSpec::feedKill() const {
    if (usePreset && preset != GrayScottPreset::Custom)
        return grayScottPresetParams(preset);
    return {clampRange(feed, 0.0, 0.2), clampRange(kill, 0.0, 0.2)};
}
std::vector<std::string> GrayScottSpec::validate() const {
    std::vector<std::string> problems;
    checkColumns(problems, columns);
    if (steps < 0 || steps > 10000)
        problems.push_back("gray-scott steps out of range 0..10000");
    if (!finite(feed) || feed < 0.0 || feed > 0.2)
        problems.push_back("gray-scott feed out of range 0..0.2");
    if (!finite(kill) || kill < 0.0 || kill > 0.2)
        problems.push_back("gray-scott kill out of range 0..0.2");
    if (!finite(gain) || gain < 0.0 || gain > 16.0)
        problems.push_back("gray-scott gain out of range 0..16");
    checkUnit(problems, "gray-scott lo", lo);
    checkUnit(problems, "gray-scott hi", hi);
    if (finite(lo) && finite(hi) && lo > hi)
        problems.push_back("gray-scott lo above hi");
    return problems;
}

GrayScottPlan planGrayScott(const std::vector<FixtureId>& fixtures,
                            const std::string& attribute,
                            const ValueMap& current,
                            const GrayScottSpec& spec) {
    GrayScottPlan plan;
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    std::string attr = prog2::normalizeAttr(attribute);
    const std::size_t n = ids.size();
    if (n == 0) return plan;
    const int cols = gridColumns(spec.columns, n);
    const int rows = static_cast<int>((n + cols - 1) / cols);
    const std::size_t cells =
        static_cast<std::size_t>(rows) * static_cast<std::size_t>(cols);
    std::vector<double> u(cells, 1.0), v(cells, 0.0);
    std::vector<bool> active(cells, false);
    for (std::size_t i = 0; i < n; ++i) active[i] = true;
    const double centreR = (rows - 1) / 2.0;
    const double centreC = (cols - 1) / 2.0;
    const double maxDist =
        std::sqrt(centreR * centreR + centreC * centreC);
    for (std::size_t i = 0; i < n; ++i) {
        int r = static_cast<int>(i) / cols;
        int c = static_cast<int>(i) % cols;
        switch (spec.seed) {
            case GrayScottSeed::Centre: {
                // At least ~4 cells wide: a 2x2 patch diffuses
                // away before the reaction can sustain it.
                double half = std::max(1.5, std::min(rows, cols) / 10.0);
                if (std::abs(r - centreR) <= half &&
                    std::abs(c - centreC) <= half) {
                    u[i] = 0.5;
                    v[i] = 1.0;
                }
                break;
            }
            case GrayScottSeed::Ring: {
                double dist = std::sqrt((r - centreR) * (r - centreR) +
                                        (c - centreC) * (c - centreC));
                double target = 0.55 * maxDist;
                if (maxDist > 0.0 && std::abs(dist - target) <= 1.0) {
                    u[i] = 0.5;
                    v[i] = 1.0;
                }
                break;
            }
            case GrayScottSeed::FromCurrent: {
                auto cur = valueAt(current, ids[i], attr);
                if (!cur) plan.missing.push_back(ids[i]);
                double level = cur ? *cur : 0.0;
                v[i] = level;
                u[i] = 1.0 - v[i];
                break;
            }
        }
    }
    auto [feed, kill] = spec.feedKill();
    plan.feedUsed = feed;
    plan.killUsed = kill;
    const int steps = std::min(10000, std::max(0, spec.steps));
    plan.stepsRun = steps;
    auto sample = [&](const std::vector<double>& field, int r, int c,
                      double inert) {
        if (spec.wrap) {
            r = ((r % rows) + rows) % rows;
            c = ((c % cols) + cols) % cols;
        } else {
            r = std::min(rows - 1, std::max(0, r));
            c = std::min(cols - 1, std::max(0, c));
        }
        std::size_t idx =
            static_cast<std::size_t>(r) * static_cast<std::size_t>(cols) +
            static_cast<std::size_t>(c);
        return active[idx] ? field[idx] : inert;
    };
    std::vector<double> nextU(cells), nextV(cells);
    for (int step = 0; step < steps; ++step) {
        for (int r = 0; r < rows; ++r) {
            for (int c = 0; c < cols; ++c) {
                std::size_t i = static_cast<std::size_t>(r * cols + c);
                if (!active[i]) {
                    nextU[i] = 1.0;
                    nextV[i] = 0.0;
                    continue;
                }
                auto lap = [&](const std::vector<double>& field,
                               double inert) {
                    double centre = field[i];
                    double ortho = sample(field, r - 1, c, inert) +
                                   sample(field, r + 1, c, inert) +
                                   sample(field, r, c - 1, inert) +
                                   sample(field, r, c + 1, inert);
                    double diag = sample(field, r - 1, c - 1, inert) +
                                  sample(field, r - 1, c + 1, inert) +
                                  sample(field, r + 1, c - 1, inert) +
                                  sample(field, r + 1, c + 1, inert);
                    return -centre + 0.2 * ortho + 0.05 * diag;
                };
                double reaction = u[i] * v[i] * v[i];
                nextU[i] = prog2::clamp01(u[i] + lap(u, 1.0) - reaction +
                                          feed * (1.0 - u[i]));
                nextV[i] = prog2::clamp01(v[i] + 0.5 * lap(v, 0.0) +
                                          reaction - (feed + kill) * v[i]);
            }
        }
        u.swap(nextU);
        v.swap(nextV);
    }
    const double lo = prog2::clamp01(spec.lo);
    const double hi = prog2::clamp01(spec.hi);
    const double gain = clampRange(spec.gain, 0.0, 16.0);
    double sumU = 0.0, sumV = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        sumU += u[i];
        sumV += v[i];
        plan.maxV = std::max(plan.maxV, v[i]);
        if (v[i] > 0.1) ++plan.activeCells;
        double fieldValue = 0.0;
        switch (spec.field) {
            case GrayScottField::V:
                fieldValue = prog2::clamp01(v[i] * gain);
                break;
            case GrayScottField::U:
                fieldValue = prog2::clamp01(u[i] * gain);
                break;
            case GrayScottField::Difference:
                fieldValue =
                    prog2::clamp01(((u[i] - v[i] + 1.0) / 2.0) * gain);
                break;
        }
        plan.values[ids[i]][attr] =
            prog2::clamp01(lerp(lo, hi, fieldValue));
    }
    plan.meanU = sumU / static_cast<double>(n);
    plan.meanV = sumV / static_cast<double>(n);
    return plan;
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog23Desk::desk() {
    return prog22.prog21.prog20.prog19.prog18.prog17.prog16.prog15.prog14
        .prog13.prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5.prog4
        .prog3.desk;
}
const prog2::ProgrammerDesk& Prog23Desk::desk() const {
    return prog22.prog21.prog20.prog19.prog18.prog17.prog16.prog15.prog14
        .prog13.prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5.prog4
        .prog3.desk;
}
void Prog23Desk::journal(const std::string& kind, const std::string& label,
                         std::size_t applied, std::size_t skipped, bool ok) {
    prog22.prog21.prog20.prog19.prog18.prog17.prog16.prog15.prog14.prog13
        .prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5.journal.record(
            kind, label, "", applied, skipped, ok);
}
EditReport23 Prog23Desk::writePlan(const ValueMap& plan,
                                   prog14::ProvenanceSource source,
                                   const std::string& label, bool merge) {
    EditReport23 report;
    report.blind = desk().blind();
    if (plan.empty()) {
        report.skippedOther = 1;
        return report;
    }
    return fromReport14(
        prog22.prog21.prog20.prog19.prog18.prog17.prog16.prog15.prog14
            .applyValues(plan, merge, source, label));
}
std::vector<FixtureId> Prog23Desk::selectionIds() const {
    return desk().activeProgrammer().selection().ids();
}
ValueMap Prog23Desk::activeValues() const {
    return desk().activeProgrammer().activeValues();
}
EditReport23 Prog23Desk::setAttribute(const std::string& attribute,
                                      double value, double fade,
                                      double delay) {
    return fromReport22(prog22.setAttribute(attribute, value, fade, delay));
}
EditReport23 Prog23Desk::applyValues(const ValueMap& values, bool merge) {
    return fromReport22(prog22.applyValues(values, merge));
}

IsoPlan Prog23Desk::previewIsotonic(const std::string& attribute) const {
    return planIsotonic(selectionIds(), attribute, activeValues(), isotonic);
}
EditReport23 Prog23Desk::applyIsotonicSelection(
    const std::string& attribute) {
    IsoPlan plan = previewIsotonic(attribute);
    EditReport23 report = writePlan(
        plan.values, prog14::ProvenanceSource::Relative,
        "isotonic " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("isotonic", "isotonic " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

ComponentPlan Prog23Desk::previewComponents(
    const std::string& attribute) const {
    return planComponents(selectionIds(), attribute, activeValues(),
                          components);
}
EditReport23 Prog23Desk::applyComponentsSelection(
    const std::string& attribute) {
    ComponentPlan plan = previewComponents(attribute);
    EditReport23 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "components " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("components", "components " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

BilateralPlan Prog23Desk::previewBilateral(
    const std::string& attribute) const {
    return planBilateral(selectionIds(), attribute, activeValues(),
                         bilateral);
}
EditReport23 Prog23Desk::applyBilateralSelection(
    const std::string& attribute) {
    BilateralPlan plan = previewBilateral(attribute);
    EditReport23 report = writePlan(
        plan.values, prog14::ProvenanceSource::Relative,
        "bilateral " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("bilateral", "bilateral " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

PhylloPlan Prog23Desk::previewPhyllotaxis(
    const std::string& attribute) const {
    return planPhyllotaxis(selectionIds(), attribute, phyllo);
}
EditReport23 Prog23Desk::applyPhyllotaxisSelection(
    const std::string& attribute) {
    PhylloPlan plan = previewPhyllotaxis(attribute);
    EditReport23 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "phyllotaxis " + prog2::normalizeAttr(attribute));
    journal("phyllotaxis",
            "phyllotaxis " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}
bool Prog23Desk::reorderSelectionPhyllotaxis() {
    std::vector<FixtureId> ordered =
        phyllotaxisOrder(selectionIds(), phyllo);
    if (ordered.empty()) return false;
    desk().activeProgrammer().select(ordered);
    journal("phyllotaxis", "reorder selection phyllotaxis", ordered.size(),
            0, true);
    return true;
}

GrayScottPlan Prog23Desk::previewGrayScott(
    const std::string& attribute) const {
    return planGrayScott(selectionIds(), attribute, activeValues(),
                         grayScott);
}
EditReport23 Prog23Desk::applyGrayScottSelection(
    const std::string& attribute) {
    GrayScottPlan plan = previewGrayScott(attribute);
    EditReport23 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "gray-scott " + prog2::normalizeAttr(attribute));
    journal("gray-scott", "gray-scott " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

std::vector<std::string> Prog23Desk::validateAll(double loopDuration) const {
    std::vector<std::string> problems = prog22.validateAll(loopDuration);
    for (const std::string& p : isotonic.validate()) problems.push_back(p);
    for (const std::string& p : components.validate()) problems.push_back(p);
    for (const std::string& p : bilateral.validate()) problems.push_back(p);
    for (const std::string& p : phyllo.validate()) problems.push_back(p);
    for (const std::string& p : grayScott.validate()) problems.push_back(p);
    return problems;
}
// ------------------------------------------------------------- persistence
namespace {
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string str;
    std::vector<Json> array;
    std::map<std::string, Json> object;
    static Json makeBool(bool b) {
        Json j; j.type = Type::Bool; j.boolean = b; return j;
    }
    static Json makeNumber(double n) {
        Json j; j.type = Type::Number; j.number = n; return j;
    }
    static Json makeString(std::string s) {
        Json j; j.type = Type::String; j.str = std::move(s); return j;
    }
    static Json makeArray(std::vector<Json> a = {}) {
        Json j; j.type = Type::Array; j.array = std::move(a); return j;
    }
    static Json makeObject() {
        Json j; j.type = Type::Object; return j;
    }
    [[nodiscard]] const Json* find(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = object.find(key);
        return it == object.end() ? nullptr : &it->second;
    }
    [[nodiscard]] double num(double fallback = 0.0) const {
        return type == Type::Number && finite(number) ? number : fallback;
    }
    [[nodiscard]] bool flag(bool fallback = false) const {
        return type == Type::Bool ? boolean : fallback;
    }
    [[nodiscard]] std::string text(const std::string& fallback = "") const {
        return type == Type::String ? str : fallback;
    }
};
struct JsonParser {
    const char* p;
    const char* end;
    bool fail = false;
    void ws() {
        while (p < end && std::isspace(static_cast<unsigned char>(*p))) ++p;
    }
    bool consume(char c) {
        ws();
        if (p < end && *p == c) { ++p; return true; }
        return false;
    }
    Json value() {
        ws();
        if (p >= end) { fail = true; return {}; }
        if (*p == '{') return objectValue();
        if (*p == '[') return arrayValue();
        if (*p == '"') {
            Json j = Json::makeString(stringValue());
            return fail ? Json{} : j;
        }
        if (p + 4 <= end && std::strncmp(p, "true", 4) == 0) {
            p += 4; return Json::makeBool(true);
        }
        if (p + 5 <= end && std::strncmp(p, "false", 5) == 0) {
            p += 5; return Json::makeBool(false);
        }
        if (p + 4 <= end && std::strncmp(p, "null", 4) == 0) {
            p += 4; return {};
        }
        char* tail = nullptr;
        double number = std::strtod(p, &tail);
        if (tail == p || tail > end) { fail = true; return {}; }
        p = tail;
        return Json::makeNumber(number);
    }
    std::string stringValue() {
        std::string out;
        if (!consume('"')) { fail = true; return out; }
        while (p < end && *p != '"') {
            if (*p == '\\' && p + 1 < end) {
                ++p;
                switch (*p) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'u': {
                        if (p + 4 >= end) { fail = true; return out; }
                        unsigned code = 0;
                        for (int i = 1; i <= 4; ++i) {
                            char c = p[i];
                            code <<= 4;
                            if (c >= '0' && c <= '9') code += c - '0';
                            else if (c >= 'a' && c <= 'f')
                                code += 10 + c - 'a';
                            else if (c >= 'A' && c <= 'F')
                                code += 10 + c - 'A';
                            else { fail = true; return out; }
                        }
                        p += 4;
                        if (code < 0x80) {
                            out += static_cast<char>(code);
                        } else if (code < 0x800) {
                            out += static_cast<char>(0xc0 | (code >> 6));
                            out += static_cast<char>(0x80 | (code & 0x3f));
                        } else {
                            out += static_cast<char>(0xe0 | (code >> 12));
                            out += static_cast<char>(
                                0x80 | ((code >> 6) & 0x3f));
                            out += static_cast<char>(0x80 | (code & 0x3f));
                        }
                        break;
                    }
                    default: out += *p; break;
                }
                ++p;
            } else {
                out += *p++;
            }
        }
        if (p >= end) { fail = true; return out; }
        ++p;
        return out;
    }
    Json objectValue() {
        Json j = Json::makeObject();
        consume('{');
        if (consume('}')) return j;
        while (true) {
            ws();
            std::string key = stringValue();
            if (fail || !consume(':')) { fail = true; return {}; }
            j.object[key] = value();
            if (fail) return {};
            if (consume('}')) return j;
            if (!consume(',')) { fail = true; return {}; }
        }
    }
    Json arrayValue() {
        Json j = Json::makeArray();
        consume('[');
        if (consume(']')) return j;
        while (true) {
            j.array.push_back(value());
            if (fail) return {};
            if (consume(']')) return j;
            if (!consume(',')) { fail = true; return {}; }
        }
    }
};
std::optional<Json> parseJson(const std::string& text) {
    JsonParser parser{text.data(), text.data() + text.size()};
    Json value = parser.value();
    parser.ws();
    if (parser.fail || parser.p != parser.end) return std::nullopt;
    return value;
}
void dumpJsonInto(const Json& json, std::string& out) {
    switch (json.type) {
        case Json::Type::Null: out += "null"; break;
        case Json::Type::Bool: out += json.boolean ? "true" : "false"; break;
        case Json::Type::Number: {
            if (!finite(json.number)) { out += "0"; break; }
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.17g", json.number);
            out += buf;
            break;
        }
        case Json::Type::String: {
            out += '"';
            for (char c : json.str) {
                switch (c) {
                    case '"': out += "\\\""; break;
                    case '\\': out += "\\\\"; break;
                    case '\n': out += "\\n"; break;
                    case '\t': out += "\\t"; break;
                    case '\r': out += "\\r"; break;
                    default:
                        if (static_cast<unsigned char>(c) < 0x20) {
                            char buf[8];
                            std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                            out += buf;
                        } else {
                            out += c;
                        }
                }
            }
            out += '"';
            break;
        }
        case Json::Type::Array: {
            out += '[';
            for (std::size_t i = 0; i < json.array.size(); ++i) {
                if (i) out += ',';
                dumpJsonInto(json.array[i], out);
            }
            out += ']';
            break;
        }
        case Json::Type::Object: {
            out += '{';
            bool first = true;
            for (const auto& [key, value] : json.object) {
                if (!first) out += ',';
                first = false;
                dumpJsonInto(Json::makeString(key), out);
                out += ':';
                dumpJsonInto(value, out);
            }
            out += '}';
            break;
        }
    }
}
} // namespace

std::string Prog23Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(23);
    root.object["prog22"] = Json::makeString(prog22.toJson());

    Json isoJson = Json::makeObject();
    isoJson.object["direction"] =
        Json::makeString(isoDirectionName(isotonic.direction));
    isoJson.object["minStep"] = Json::makeNumber(isotonic.minStep);
    isoJson.object["amount"] = Json::makeNumber(isotonic.amount);
    root.object["isotonic"] = std::move(isoJson);

    Json compJson = Json::makeObject();
    compJson.object["columns"] = Json::makeNumber(components.columns);
    compJson.object["threshold"] = Json::makeNumber(components.threshold);
    compJson.object["invertMask"] = Json::makeBool(components.invertMask);
    compJson.object["connectivity"] =
        Json::makeString(connectivityName(components.connectivity));
    compJson.object["mode"] =
        Json::makeString(componentModeName(components.mode));
    compJson.object["minSize"] = Json::makeNumber(components.minSize);
    compJson.object["lo"] = Json::makeNumber(components.lo);
    compJson.object["hi"] = Json::makeNumber(components.hi);
    compJson.object["amount"] = Json::makeNumber(components.amount);
    root.object["components"] = std::move(compJson);

    Json bilJson = Json::makeObject();
    bilJson.object["columns"] = Json::makeNumber(bilateral.columns);
    bilJson.object["radius"] = Json::makeNumber(bilateral.radius);
    bilJson.object["sigmaSpace"] = Json::makeNumber(bilateral.sigmaSpace);
    bilJson.object["sigmaRange"] = Json::makeNumber(bilateral.sigmaRange);
    bilJson.object["iterations"] = Json::makeNumber(bilateral.iterations);
    bilJson.object["amount"] = Json::makeNumber(bilateral.amount);
    root.object["bilateral"] = std::move(bilJson);

    Json phylloJson = Json::makeObject();
    phylloJson.object["mode"] = Json::makeString(phylloModeName(phyllo.mode));
    phylloJson.object["divergenceDegrees"] =
        Json::makeNumber(phyllo.divergenceDegrees);
    phylloJson.object["phaseTurns"] = Json::makeNumber(phyllo.phaseTurns);
    phylloJson.object["lo"] = Json::makeNumber(phyllo.lo);
    phylloJson.object["hi"] = Json::makeNumber(phyllo.hi);
    phylloJson.object["reverse"] = Json::makeBool(phyllo.reverse);
    root.object["phyllo"] = std::move(phylloJson);

    Json gsJson = Json::makeObject();
    gsJson.object["columns"] = Json::makeNumber(grayScott.columns);
    gsJson.object["steps"] = Json::makeNumber(grayScott.steps);
    gsJson.object["preset"] =
        Json::makeString(grayScottPresetName(grayScott.preset));
    gsJson.object["usePreset"] = Json::makeBool(grayScott.usePreset);
    gsJson.object["feed"] = Json::makeNumber(grayScott.feed);
    gsJson.object["kill"] = Json::makeNumber(grayScott.kill);
    gsJson.object["seed"] =
        Json::makeString(grayScottSeedName(grayScott.seed));
    gsJson.object["wrap"] = Json::makeBool(grayScott.wrap);
    gsJson.object["field"] =
        Json::makeString(grayScottFieldName(grayScott.field));
    gsJson.object["gain"] = Json::makeNumber(grayScott.gain);
    gsJson.object["lo"] = Json::makeNumber(grayScott.lo);
    gsJson.object["hi"] = Json::makeNumber(grayScott.hi);
    root.object["grayScott"] = std::move(gsJson);

    std::string out;
    dumpJsonInto(root, out);
    return out;
}

bool Prog23Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog23: malformed JSON");
    const Json* prog22Json = root->find("prog22");
    if (prog22Json == nullptr || prog22Json->type != Json::Type::String)
        return fail("prog23: missing prog22 document");

    // Build into a scratch desk first: malformed input (including
    // a malformed nested prog22 document) mutates nothing.
    Prog23Desk scratch;
    std::string nestedError;
    if (!scratch.prog22.fromJson(prog22Json->str, &nestedError))
        return fail("prog23: nested prog22 invalid: " + nestedError);

    auto clampInt = [](double v, int lo, int hi) {
        if (!finite(v)) return lo;
        return std::min(hi, std::max(lo, static_cast<int>(v)));
    };
    if (const Json* j = root->find("isotonic");
        j && j->type == Json::Type::Object) {
        IsoSpec spec;
        if (const Json* v = j->find("direction"))
            if (auto parsed = isoDirectionFromName(v->text()))
                spec.direction = *parsed;
        if (const Json* v = j->find("minStep"))
            spec.minStep = clampRange(v->num(), 0.0, 0.25);
        if (const Json* v = j->find("amount"))
            spec.amount = prog2::clamp01(v->num(1.0));
        scratch.isotonic = spec;
    }
    if (const Json* j = root->find("components");
        j && j->type == Json::Type::Object) {
        ComponentSpec spec;
        if (const Json* v = j->find("columns"))
            spec.columns = clampInt(v->num(4.0), 1, 1024);
        if (const Json* v = j->find("threshold"))
            spec.threshold = prog2::clamp01(v->num(0.5));
        if (const Json* v = j->find("invertMask"))
            spec.invertMask = v->flag();
        if (const Json* v = j->find("connectivity"))
            if (auto parsed = connectivityFromName(v->text()))
                spec.connectivity = *parsed;
        if (const Json* v = j->find("mode"))
            if (auto parsed = componentModeFromName(v->text()))
                spec.mode = *parsed;
        if (const Json* v = j->find("minSize"))
            spec.minSize = clampInt(v->num(2.0), 1, 100000);
        if (const Json* v = j->find("lo")) spec.lo = prog2::clamp01(v->num());
        if (const Json* v = j->find("hi"))
            spec.hi = prog2::clamp01(v->num(1.0));
        if (spec.lo > spec.hi) std::swap(spec.lo, spec.hi);
        if (const Json* v = j->find("amount"))
            spec.amount = prog2::clamp01(v->num(1.0));
        scratch.components = spec;
    }
    if (const Json* j = root->find("bilateral");
        j && j->type == Json::Type::Object) {
        BilateralSpec spec;
        if (const Json* v = j->find("columns"))
            spec.columns = clampInt(v->num(4.0), 1, 1024);
        if (const Json* v = j->find("radius"))
            spec.radius = clampInt(v->num(1.0), 0, 8);
        if (const Json* v = j->find("sigmaSpace"))
            spec.sigmaSpace = clampRange(v->num(1.0), 0.01, 16.0);
        if (const Json* v = j->find("sigmaRange"))
            spec.sigmaRange = clampRange(v->num(0.15), 0.001, 2.0);
        if (const Json* v = j->find("iterations"))
            spec.iterations = clampInt(v->num(1.0), 1, 16);
        if (const Json* v = j->find("amount"))
            spec.amount = prog2::clamp01(v->num(1.0));
        scratch.bilateral = spec;
    }
    if (const Json* j = root->find("phyllo");
        j && j->type == Json::Type::Object) {
        PhylloSpec spec;
        if (const Json* v = j->find("mode"))
            if (auto parsed = phylloModeFromName(v->text()))
                spec.mode = *parsed;
        if (const Json* v = j->find("divergenceDegrees")) {
            double d = v->num();
            spec.divergenceDegrees =
                finite(d) && d >= 0.0 && d < 360.0 ? d : 0.0;
        }
        if (const Json* v = j->find("phaseTurns"))
            spec.phaseTurns = finite(v->num()) ? v->num() : 0.0;
        if (const Json* v = j->find("lo")) spec.lo = prog2::clamp01(v->num());
        if (const Json* v = j->find("hi"))
            spec.hi = prog2::clamp01(v->num(1.0));
        if (spec.lo > spec.hi) std::swap(spec.lo, spec.hi);
        if (const Json* v = j->find("reverse")) spec.reverse = v->flag();
        scratch.phyllo = spec;
    }
    if (const Json* j = root->find("grayScott");
        j && j->type == Json::Type::Object) {
        GrayScottSpec spec;
        if (const Json* v = j->find("columns"))
            spec.columns = clampInt(v->num(8.0), 1, 1024);
        if (const Json* v = j->find("steps"))
            spec.steps = clampInt(v->num(200.0), 0, 10000);
        if (const Json* v = j->find("preset"))
            if (auto parsed = grayScottPresetFromName(v->text()))
                spec.preset = *parsed;
        if (const Json* v = j->find("usePreset"))
            spec.usePreset = v->flag(true);
        if (const Json* v = j->find("feed"))
            spec.feed = clampRange(v->num(0.0545), 0.0, 0.2);
        if (const Json* v = j->find("kill"))
            spec.kill = clampRange(v->num(0.062), 0.0, 0.2);
        if (const Json* v = j->find("seed"))
            if (auto parsed = grayScottSeedFromName(v->text()))
                spec.seed = *parsed;
        if (const Json* v = j->find("wrap")) spec.wrap = v->flag(true);
        if (const Json* v = j->find("field"))
            if (auto parsed = grayScottFieldFromName(v->text()))
                spec.field = *parsed;
        if (const Json* v = j->find("gain"))
            spec.gain = clampRange(v->num(2.5), 0.0, 16.0);
        if (const Json* v = j->find("lo")) spec.lo = prog2::clamp01(v->num());
        if (const Json* v = j->find("hi"))
            spec.hi = prog2::clamp01(v->num(1.0));
        if (spec.lo > spec.hi) std::swap(spec.lo, spec.hi);
        scratch.grayScott = spec;
    }

    *this = std::move(scratch);
    return true;
}

} // namespace lumen::prog23

// LUMEN prog21 implementation. See include/lumen/prog21/prog21.hpp.
#include "lumen/prog21/prog21.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <numeric>

namespace lumen::prog21 {
namespace {

bool finite(double v) { return std::isfinite(v); }
std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return s;
}
std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}
bool containsText(const std::string& haystack, const std::string& needle) {
    return needle.empty() ||
           lower(haystack).find(lower(needle)) != std::string::npos;
}
double clampRange(double v, double lo, double hi) {
    if (!finite(v)) return lo;
    return std::min(hi, std::max(lo, v));
}
double lerp(double a, double b, double t) { return a + (b - a) * t; }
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
template <typename T>
std::optional<int> nextFree(const std::map<int, T>& book, int from) {
    for (int id = std::max(1, from); id < std::numeric_limits<int>::max();
         ++id)
        if (!book.count(id)) return id;
    return std::nullopt;
}
EditReport21 fromReport14(const prog14::EditReport14& r) {
    EditReport21 out;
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
EditReport21 fromReport20(const prog20::EditReport20& r) {
    EditReport21 out;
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

} // namespace

// ============================================================ Bezier curves
BezierPoint BezierCurve::pointAt(double t) const {
    double u = prog2::clamp01(t);
    double v = 1.0 - u;
    double a = 3.0 * v * v * u, b = 3.0 * v * u * u, c = u * u * u;
    return {a * x1 + b * x2 + c, a * y1 + b * y2 + c};
}
namespace {
// Parameter t whose x(t) equals the target x: bisection, safe
// because x1/x2 in 0..1 makes x(t) monotonic non-decreasing.
double bezierTForX(const BezierCurve& curve, double x) {
    double target = prog2::clamp01(x);
    double lo = 0.0, hi = 1.0;
    for (int i = 0; i < 64; ++i) {
        double mid = 0.5 * (lo + hi);
        if (curve.pointAt(mid).x < target) lo = mid; else hi = mid;
    }
    return 0.5 * (lo + hi);
}
} // namespace
double BezierCurve::sampleRaw(double x) const {
    if (!finite(x)) return 0.0;
    if (x <= 0.0) return 0.0;
    if (x >= 1.0) return 1.0;
    return pointAt(bezierTForX(*this, x)).y;
}
double BezierCurve::sample(double x) const {
    return prog2::clamp01(sampleRaw(x));
}
double BezierCurve::derivative(double x) const {
    double t = bezierTForX(*this, x);
    double v = 1.0 - t;
    double dx = 3.0 * v * v * x1 + 6.0 * v * t * (x2 - x1) +
                3.0 * t * t * (1.0 - x2);
    double dy = 3.0 * v * v * y1 + 6.0 * v * t * (y2 - y1) +
                3.0 * t * t * (1.0 - y2);
    if (std::abs(dx) < 1e-12)
        return dy == 0.0 ? 0.0 : (dy > 0.0 ? 1e6 : -1e6);
    return clampRange(dy / dx, -1e6, 1e6);
}
double BezierCurve::maxDeviation() const {
    double worst = 0.0;
    for (int i = 0; i <= 256; ++i) {
        double x = static_cast<double>(i) / 256.0;
        worst = std::max(worst, std::abs(sampleRaw(x) - x));
    }
    return worst;
}
std::vector<std::string> BezierCurve::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("bezier curve id must be > 0");
    if (trim(name).empty())
        problems.push_back("bezier curve name must not be empty");
    checkUnit(problems, "bezier x1", x1);
    checkUnit(problems, "bezier x2", x2);
    if (!finite(y1) || y1 < -0.5 || y1 > 1.5)
        problems.push_back("bezier y1 out of range -0.5..1.5");
    if (!finite(y2) || y2 < -0.5 || y2 > 1.5)
        problems.push_back("bezier y2 out of range -0.5..1.5");
    return problems;
}
BezierCurve sanitiseCurve(BezierCurve curve) {
    curve.name = trim(curve.name);
    curve.x1 = prog2::clamp01(curve.x1);
    curve.x2 = prog2::clamp01(curve.x2);
    curve.y1 = clampRange(curve.y1, -0.5, 1.5);
    curve.y2 = clampRange(curve.y2, -0.5, 1.5);
    return curve;
}

bool BezierBook::prepare(BezierCurve& curve, bool replace,
                         bool force) const {
    curve = sanitiseCurve(std::move(curve));
    if (!curve.validate().empty()) return false;
    auto existing = curves_.find(curve.id);
    if (existing != curves_.end()) {
        if (!replace) return false;
        if (existing->second.locked && !force) return false;
    }
    for (const auto& [id, other] : curves_)
        if (id != curve.id && lower(other.name) == lower(curve.name))
            return false;
    return true;
}
bool BezierBook::add(BezierCurve curve, bool replace, bool force) {
    if (!prepare(curve, replace, force)) return false;
    curves_[curve.id] = std::move(curve);
    return true;
}
bool BezierBook::remove(int id, bool force) {
    auto it = curves_.find(id);
    if (it == curves_.end() || (it->second.locked && !force)) return false;
    curves_.erase(it);
    return true;
}
BezierCurve* BezierBook::findMut(int id) {
    auto it = curves_.find(id);
    return it == curves_.end() ? nullptr : &it->second;
}
bool BezierBook::rename(int id, std::string name) {
    BezierCurve* curve = findMut(id);
    std::string cleaned = trim(name);
    if (curve == nullptr || cleaned.empty()) return false;
    for (const auto& [otherId, other] : curves_)
        if (otherId != id && lower(other.name) == lower(cleaned))
            return false;
    curve->name = std::move(cleaned);
    return true;
}
bool BezierBook::duplicate(int id, int newId, std::string name) {
    const BezierCurve* source = find(id);
    if (source == nullptr) return false;
    BezierCurve copy = *source;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;
    return add(std::move(copy));
}
bool BezierBook::setLocked(int id, bool locked) {
    BezierCurve* curve = findMut(id);
    if (curve == nullptr) return false;
    curve->locked = locked;
    return true;
}
bool BezierBook::setControl(int id, int which, double x, double y,
                            bool force) {
    BezierCurve* curve = findMut(id);
    if (curve == nullptr || (curve->locked && !force)) return false;
    if (which == 1) {
        curve->x1 = prog2::clamp01(x);
        curve->y1 = clampRange(y, -0.5, 1.5);
    } else if (which == 2) {
        curve->x2 = prog2::clamp01(x);
        curve->y2 = clampRange(y, -0.5, 1.5);
    } else {
        return false;
    }
    return true;
}
const BezierCurve* BezierBook::find(int id) const {
    auto it = curves_.find(id);
    return it == curves_.end() ? nullptr : &it->second;
}
const BezierCurve* BezierBook::findByName(const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (const auto& [id, curve] : curves_)
        if (lower(curve.name) == wanted) return &curve;
    return nullptr;
}
std::vector<BezierCurve> BezierBook::list() const {
    std::vector<BezierCurve> out;
    for (const auto& [id, curve] : curves_) out.push_back(curve);
    return out;
}
std::vector<BezierCurve> BezierBook::search(const std::string& needle) const {
    std::vector<BezierCurve> out;
    for (const auto& [id, curve] : curves_)
        if (containsText(curve.name, needle) ||
            containsText(curve.notes, needle))
            out.push_back(curve);
    return out;
}
std::optional<int> BezierBook::nextFreeId(int from) const {
    return nextFree(curves_, from);
}
std::size_t BezierBook::useStarterCurves(bool replace) {
    const BezierCurve starters[] = {
        {1, "Linear", 1.0 / 3.0, 1.0 / 3.0, 2.0 / 3.0, 2.0 / 3.0, false, ""},
        {2, "Ease In", 0.42, 0.0, 1.0, 1.0, false, ""},
        {3, "Ease Out", 0.0, 0.0, 0.58, 1.0, false, ""},
        {4, "Ease In Out", 0.42, 0.0, 0.58, 1.0, false, ""},
        {5, "Overshoot", 0.34, 1.56, 0.64, 1.0, false, "y leaves 0..1"},
        {6, "Anticipation", 0.36, 0.0, 0.66, -0.56, false, "dips first"},
    };
    std::size_t added = 0;
    for (const BezierCurve& curve : starters)
        if (add(curve, replace, true)) ++added;
    return added;
}
std::vector<std::string> BezierBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    for (const auto& [id, curve] : curves_) {
        for (const std::string& p : curve.validate())
            problems.push_back("curve " + std::to_string(id) + ": " + p);
        if (!names.insert(lower(curve.name)).second)
            problems.push_back("duplicate bezier curve name: " + curve.name);
    }
    return problems;
}
void BezierBook::setAll(std::map<int, BezierCurve> curves) {
    curves_.clear();
    for (auto& [id, curve] : curves) {
        curve.id = id;
        curve = sanitiseCurve(std::move(curve));
        if (curve.validate().empty()) curves_[id] = std::move(curve);
    }
}

std::string bezierModeName(BezierMode m) {
    return m == BezierMode::Positional ? "positional" : "transform";
}
std::optional<BezierMode> bezierModeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "transform") return BezierMode::Transform;
    if (n == "positional") return BezierMode::Positional;
    return std::nullopt;
}
std::vector<std::string> BezierSpec::validate() const {
    std::vector<std::string> problems;
    checkUnit(problems, "bezier amount", amount);
    return problems;
}
BezierPlan planBezier(const std::vector<FixtureId>& fixtures,
                      const std::string& attribute,
                      const ValueMap& current, const BezierCurve& curve,
                      const BezierSpec& spec) {
    BezierPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty()) return plan;
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    double amount = prog2::clamp01(spec.amount);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        double base = 0.0, input = 0.0;
        if (spec.mode == BezierMode::Transform) {
            std::optional<double> v = valueAt(current, ids[i], attr);
            if (!v) {
                plan.missing.push_back(ids[i]);
                continue;
            }
            base = input = *v;
        } else {
            double u = ids.size() == 1
                           ? 0.5
                           : static_cast<double>(i) /
                                 static_cast<double>(ids.size() - 1);
            base = input = spec.reverse ? 1.0 - u : u;
        }
        double raw = curve.sampleRaw(input);
        if (raw < 0.0 || raw > 1.0) ++plan.clipped;
        plan.values[ids[i]][attr] =
            prog2::clamp01(lerp(base, prog2::clamp01(raw), amount));
    }
    return plan;
}

// ========================================================= Euclidean rhythm
std::vector<std::string> EuclidSpec::validate() const {
    std::vector<std::string> problems;
    if (steps < 1 || steps > 1024)
        problems.push_back("euclid steps out of range 1..1024");
    if (pulses < 0 || pulses > steps)
        problems.push_back("euclid pulses out of range 0..steps");
    checkUnit(problems, "euclid on level", onLevel);
    checkUnit(problems, "euclid off level", offLevel);
    return problems;
}
std::vector<bool> euclideanPattern(int steps, int pulses, int rotation,
                                   bool invert) {
    if (steps < 1 || steps > 1024 || pulses < 0 || pulses > steps)
        return {};
    std::vector<bool> pattern(static_cast<std::size_t>(steps), false);
    for (int i = 0; i < steps; ++i)
        pattern[static_cast<std::size_t>(i)] =
            (static_cast<long long>(i) * pulses % steps) < pulses;
    int shift = ((rotation % steps) + steps) % steps;
    if (shift != 0) {
        std::vector<bool> rotated(pattern.size(), false);
        for (int i = 0; i < steps; ++i)
            rotated[static_cast<std::size_t>((i + shift) % steps)] =
                pattern[static_cast<std::size_t>(i)];
        pattern = std::move(rotated);
    }
    if (invert)
        for (std::size_t i = 0; i < pattern.size(); ++i)
            pattern[i] = !pattern[i];
    return pattern;
}
std::string euclideanString(const std::vector<bool>& pattern) {
    std::string out;
    out.reserve(pattern.size());
    for (bool pulse : pattern) out += pulse ? 'x' : '.';
    return out;
}
EuclidStats euclideanStats(const std::vector<bool>& pattern) {
    EuclidStats stats;
    stats.steps = pattern.size();
    std::vector<int> positions;
    for (std::size_t i = 0; i < pattern.size(); ++i)
        if (pattern[i]) positions.push_back(static_cast<int>(i));
    stats.pulses = positions.size();
    stats.density = pattern.empty()
                        ? 0.0
                        : static_cast<double>(stats.pulses) /
                              static_cast<double>(pattern.size());
    if (positions.size() >= 2) {
        for (std::size_t i = 0; i < positions.size(); ++i) {
            int from = positions[i];
            int to = positions[(i + 1) % positions.size()];
            int gap = to > from
                          ? to - from
                          : to - from + static_cast<int>(pattern.size());
            stats.gaps.push_back(gap);
        }
        stats.minGap = *std::min_element(stats.gaps.begin(), stats.gaps.end());
        stats.maxGap = *std::max_element(stats.gaps.begin(), stats.gaps.end());
    } else if (positions.size() == 1) {
        stats.gaps.push_back(static_cast<int>(pattern.size()));
        stats.minGap = stats.maxGap = static_cast<int>(pattern.size());
    }
    stats.maximallyEven =
        positions.size() < 2 || stats.maxGap - stats.minGap <= 1;
    return stats;
}
EuclidPlan planEuclid(const std::vector<FixtureId>& fixtures,
                      const std::string& attribute,
                      const EuclidSpec& spec) {
    EuclidPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    plan.pattern = euclideanPattern(spec.steps, spec.pulses, spec.rotation,
                                    spec.invert);
    if (attr.empty() || plan.pattern.empty()) return plan;
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        bool on = plan.pattern[i % plan.pattern.size()];
        plan.values[ids[i]][attr] =
            prog2::clamp01(on ? spec.onLevel : spec.offLevel);
        if (on) ++plan.onCount; else ++plan.offCount;
    }
    return plan;
}

// ========================================================== Hilbert ordering
int hilbertSide(int order) {
    if (order < 1 || order > 10) return 0;
    return 1 << order;
}
namespace {
// Standard Hilbert curve transforms (rotate/flip quadrants).
void hilbertRotate(int side, int& x, int& y, int rx, int ry) {
    if (ry == 0) {
        if (rx == 1) {
            x = side - 1 - x;
            y = side - 1 - y;
        }
        std::swap(x, y);
    }
}
bool hilbertFits(int columns, std::size_t count, int order) {
    int side = hilbertSide(order);
    if (side == 0 || columns < 1) return false;
    long long rows = count == 0
                         ? 0
                         : (static_cast<long long>(count) + columns - 1) /
                               columns;
    return columns <= side && rows <= side;
}
int hilbertAutoOrder(int columns, std::size_t count) {
    for (int order = 1; order <= 10; ++order)
        if (hilbertFits(columns, count, order)) return order;
    return 0;
}
} // namespace
long long hilbertIndex(int x, int y, int order) {
    int side = hilbertSide(order);
    if (side == 0 || x < 0 || y < 0 || x >= side || y >= side) return -1;
    long long distance = 0;
    for (int s = side / 2; s > 0; s /= 2) {
        int rx = (x & s) != 0 ? 1 : 0;
        int ry = (y & s) != 0 ? 1 : 0;
        distance += static_cast<long long>(s) * s * ((3 * rx) ^ ry);
        hilbertRotate(s, x, y, rx, ry);
    }
    return distance;
}
std::pair<int, int> hilbertPoint(long long distance, int order) {
    int side = hilbertSide(order);
    if (side == 0 || distance < 0 ||
        distance >= static_cast<long long>(side) * side)
        return {-1, -1};
    int x = 0, y = 0;
    long long t = distance;
    for (int s = 1; s < side; s *= 2) {
        int rx = static_cast<int>(1 & (t / 2));
        int ry = static_cast<int>(1 & (t ^ rx));
        hilbertRotate(s, x, y, rx, ry);
        x += s * rx;
        y += s * ry;
        t /= 4;
    }
    return {x, y};
}
std::vector<std::string> HilbertSpec::validate() const {
    std::vector<std::string> problems;
    if (columns < 1 || columns > 1024)
        problems.push_back("hilbert columns out of range 1..1024");
    if (order < 0 || order > 10)
        problems.push_back("hilbert order out of range 0..10");
    if (!finite(phase)) problems.push_back("hilbert phase must be finite");
    checkUnit(problems, "hilbert lo", lo);
    checkUnit(problems, "hilbert hi", hi);
    return problems;
}
HilbertPlan planHilbert(const std::vector<FixtureId>& fixtures,
                        const std::string& attribute,
                        const HilbertSpec& spec) {
    HilbertPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    if (attr.empty() || spec.columns < 1) return plan;
    int order = spec.order == 0 ? hilbertAutoOrder(spec.columns, ids.size())
                                : spec.order;
    if (order == 0 || !hilbertFits(spec.columns, ids.size(), order))
        return plan;
    plan.orderUsed = order;
    plan.side = hilbertSide(order);
    plan.feasible = true;
    double span = static_cast<double>(plan.side) * plan.side - 1.0;
    double phase = finite(spec.phase) ? spec.phase : 0.0;
    double lo = prog2::clamp01(spec.lo), hi = prog2::clamp01(spec.hi);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        int x = static_cast<int>(i % static_cast<std::size_t>(spec.columns));
        int y = static_cast<int>(i / static_cast<std::size_t>(spec.columns));
        long long d = hilbertIndex(x, y, order);
        plan.indices[ids[i]] = d;
        double u = span > 0.0 ? static_cast<double>(d) / span : 0.0;
        double phaseFrac = phase - std::floor(phase);
        // Whole-turn phase is a no-op (u=1 must stay 1, not wrap
        // to 0); a fractional phase wraps the ramp around.
        if (phaseFrac != 0.0) u = u + phaseFrac - std::floor(u + phaseFrac);
        if (spec.reverse) u = 1.0 - u;
        plan.values[ids[i]][attr] = prog2::clamp01(lerp(lo, hi, u));
    }
    return plan;
}
std::vector<FixtureId> hilbertOrder(const std::vector<FixtureId>& fixtures,
                                    int columns, int order) {
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    if (columns < 1) return {};
    int used = order == 0 ? hilbertAutoOrder(columns, ids.size()) : order;
    if (used == 0 || !hilbertFits(columns, ids.size(), used)) return {};
    std::vector<std::pair<long long, std::size_t>> keyed;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        int x = static_cast<int>(i % static_cast<std::size_t>(columns));
        int y = static_cast<int>(i / static_cast<std::size_t>(columns));
        keyed.push_back({hilbertIndex(x, y, used), i});
    }
    std::stable_sort(keyed.begin(), keyed.end());
    std::vector<FixtureId> out;
    for (const auto& [d, i] : keyed) out.push_back(ids[i]);
    return out;
}

// ========================================================= rank equalisation
std::string tieModeName(TieMode m) {
    switch (m) {
        case TieMode::Dense: return "dense";
        case TieMode::Ordinal: return "ordinal";
        case TieMode::Average: break;
    }
    return "average";
}
std::optional<TieMode> tieModeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "average") return TieMode::Average;
    if (n == "dense") return TieMode::Dense;
    if (n == "ordinal") return TieMode::Ordinal;
    return std::nullopt;
}
std::vector<std::string> RankSpec::validate() const {
    std::vector<std::string> problems;
    checkUnit(problems, "rank lo", lo);
    checkUnit(problems, "rank hi", hi);
    if (finite(lo) && finite(hi) && lo > hi)
        problems.push_back("rank lo must not exceed hi");
    checkUnit(problems, "rank amount", amount);
    return problems;
}
RankPlan planRankEqualise(const std::vector<FixtureId>& fixtures,
                          const std::string& attribute,
                          const ValueMap& current, const RankSpec& spec) {
    RankPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty()) return plan;
    struct Present { FixtureId fixture; double value; std::size_t order; };
    std::vector<Present> present;
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        std::optional<double> v = valueAt(current, ids[i], attr);
        if (!v) {
            plan.missing.push_back(ids[i]);
            continue;
        }
        present.push_back({ids[i], *v, i});
    }
    if (present.empty()) return plan;
    std::vector<Present> sorted = present;
    std::stable_sort(sorted.begin(), sorted.end(),
                     [](const Present& a, const Present& b) {
                         return a.value < b.value;
                     });
    // Tie groups over exact equality (values are clamped doubles).
    std::vector<double> uOf(sorted.size(), 0.5);
    std::size_t distinct = 0;
    for (std::size_t i = 0; i < sorted.size();) {
        std::size_t j = i;
        while (j + 1 < sorted.size() && sorted[j + 1].value == sorted[i].value)
            ++j;
        if (j > i) plan.tiedFixtures += j - i + 1;
        double n = static_cast<double>(sorted.size());
        for (std::size_t k = i; k <= j; ++k) {
            double u = 0.5;
            if (sorted.size() > 1) {
                switch (spec.ties) {
                    case TieMode::Average:
                        u = (static_cast<double>(i + j) / 2.0) / (n - 1.0);
                        break;
                    case TieMode::Ordinal:
                        u = static_cast<double>(k) / (n - 1.0);
                        break;
                    case TieMode::Dense:
                        u = static_cast<double>(distinct);  // scaled below
                        break;
                }
            }
            uOf[k] = u;
        }
        ++distinct;
        i = j + 1;
    }
    plan.distinctValues = distinct;
    if (spec.ties == TieMode::Dense && sorted.size() > 1)
        for (double& u : uOf)
            u = distinct > 1 ? u / static_cast<double>(distinct - 1) : 0.5;
    double lo = prog2::clamp01(spec.lo), hi = prog2::clamp01(spec.hi);
    if (lo > hi) std::swap(lo, hi);
    double amount = prog2::clamp01(spec.amount);
    double before = 0.0, after = 0.0;
    for (std::size_t k = 0; k < sorted.size(); ++k) {
        double u = spec.invert ? 1.0 - uOf[k] : uOf[k];
        double target = lerp(lo, hi, u);
        double out = prog2::clamp01(lerp(sorted[k].value, target, amount));
        plan.values[sorted[k].fixture][attr] = out;
        before += sorted[k].value;
        after += out;
    }
    plan.meanBefore = before / static_cast<double>(sorted.size());
    plan.meanAfter = after / static_cast<double>(sorted.size());
    return plan;
}

// ========================================================== grid morphology
std::string morphOpName(MorphOp op) {
    switch (op) {
        case MorphOp::Erode: return "erode";
        case MorphOp::Dilate: return "dilate";
        case MorphOp::Open: return "open";
        case MorphOp::Close: return "close";
        case MorphOp::Gradient: return "gradient";
        case MorphOp::TopHat: return "tophat";
        case MorphOp::BlackHat: return "blackhat";
    }
    return "dilate";
}
std::optional<MorphOp> morphOpFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "erode") return MorphOp::Erode;
    if (n == "dilate") return MorphOp::Dilate;
    if (n == "open") return MorphOp::Open;
    if (n == "close") return MorphOp::Close;
    if (n == "gradient") return MorphOp::Gradient;
    if (n == "tophat" || n == "top-hat") return MorphOp::TopHat;
    if (n == "blackhat" || n == "black-hat") return MorphOp::BlackHat;
    return std::nullopt;
}
std::string morphShapeName(MorphShape s) {
    switch (s) {
        case MorphShape::Square: return "square";
        case MorphShape::Diamond: return "diamond";
        case MorphShape::Cross: break;
    }
    return "cross";
}
std::optional<MorphShape> morphShapeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "cross") return MorphShape::Cross;
    if (n == "square") return MorphShape::Square;
    if (n == "diamond") return MorphShape::Diamond;
    return std::nullopt;
}
std::vector<std::string> MorphSpec::validate() const {
    std::vector<std::string> problems;
    if (columns < 1 || columns > 1024)
        problems.push_back("morph columns out of range 1..1024");
    if (radius < 0 || radius > 16)
        problems.push_back("morph radius out of range 0..16");
    if (iterations < 1 || iterations > 16)
        problems.push_back("morph iterations out of range 1..16");
    checkUnit(problems, "morph amount", amount);
    return problems;
}
namespace {
using Grid = std::vector<std::optional<double>>;  // row-major, size = ids
std::vector<std::pair<int, int>> morphOffsets(MorphShape shape, int radius) {
    std::vector<std::pair<int, int>> offsets;
    for (int dy = -radius; dy <= radius; ++dy)
        for (int dx = -radius; dx <= radius; ++dx) {
            bool inside = false;
            switch (shape) {
                case MorphShape::Cross: inside = dx == 0 || dy == 0; break;
                case MorphShape::Square: inside = true; break;
                case MorphShape::Diamond:
                    inside = std::abs(dx) + std::abs(dy) <= radius;
                    break;
            }
            if (inside) offsets.push_back({dx, dy});
        }
    return offsets;
}
// Neighbourhood min (erode) or max (dilate); absent cells are
// skipped, and a present cell always sees itself.
Grid morphPass(const Grid& grid, int columns,
               const std::vector<std::pair<int, int>>& offsets, bool dilate) {
    Grid out = grid;
    int rows = columns > 0
                   ? static_cast<int>((grid.size() + columns - 1) / columns)
                   : 0;
    for (std::size_t i = 0; i < grid.size(); ++i) {
        if (!grid[i]) continue;
        int x = static_cast<int>(i % static_cast<std::size_t>(columns));
        int y = static_cast<int>(i / static_cast<std::size_t>(columns));
        double best = *grid[i];
        for (const auto& [dx, dy] : offsets) {
            int nx = x + dx, ny = y + dy;
            if (nx < 0 || ny < 0 || nx >= columns || ny >= rows) continue;
            std::size_t j = static_cast<std::size_t>(ny * columns + nx);
            if (j >= grid.size() || !grid[j]) continue;
            best = dilate ? std::max(best, *grid[j])
                          : std::min(best, *grid[j]);
        }
        out[i] = best;
    }
    return out;
}
Grid morphOnce(const Grid& grid, const MorphSpec& spec,
               const std::vector<std::pair<int, int>>& offsets) {
    auto erode = [&](const Grid& g) {
        return morphPass(g, spec.columns, offsets, false);
    };
    auto dilate = [&](const Grid& g) {
        return morphPass(g, spec.columns, offsets, true);
    };
    switch (spec.op) {
        case MorphOp::Erode: return erode(grid);
        case MorphOp::Dilate: return dilate(grid);
        case MorphOp::Open: return dilate(erode(grid));
        case MorphOp::Close: return erode(dilate(grid));
        case MorphOp::Gradient: {
            Grid hi = dilate(grid), lo = erode(grid), out = grid;
            for (std::size_t i = 0; i < grid.size(); ++i)
                if (grid[i]) out[i] = prog2::clamp01(*hi[i] - *lo[i]);
            return out;
        }
        case MorphOp::TopHat: {
            Grid opened = dilate(erode(grid)), out = grid;
            for (std::size_t i = 0; i < grid.size(); ++i)
                if (grid[i]) out[i] = prog2::clamp01(*grid[i] - *opened[i]);
            return out;
        }
        case MorphOp::BlackHat: {
            Grid closed = erode(dilate(grid)), out = grid;
            for (std::size_t i = 0; i < grid.size(); ++i)
                if (grid[i]) out[i] = prog2::clamp01(*closed[i] - *grid[i]);
            return out;
        }
    }
    return grid;
}
} // namespace
MorphPlan planMorph(const std::vector<FixtureId>& fixtures,
                    const std::string& attribute, const ValueMap& current,
                    const MorphSpec& spec) {
    MorphPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty() || spec.columns < 1) return plan;
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    Grid grid(ids.size());
    for (std::size_t i = 0; i < ids.size(); ++i) {
        grid[i] = valueAt(current, ids[i], attr);
        if (!grid[i]) plan.missing.push_back(ids[i]);
    }
    int radius = std::min(16, std::max(0, spec.radius));
    auto offsets = morphOffsets(spec.shape, radius);
    Grid result = grid;
    int iterations = std::min(16, std::max(1, spec.iterations));
    for (int it = 0; it < iterations; ++it)
        result = morphOnce(result, spec, offsets);
    double amount = prog2::clamp01(spec.amount);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (!grid[i] || !result[i]) continue;
        double out = prog2::clamp01(lerp(*grid[i], *result[i], amount));
        plan.values[ids[i]][attr] = out;
        double delta = std::abs(out - *grid[i]);
        if (delta > 1e-12) ++plan.changed;
        plan.maxDelta = std::max(plan.maxDelta, delta);
    }
    return plan;
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog21Desk::desk() {
    return prog20.prog19.prog18.prog17.prog16.prog15.prog14.prog13.prog12
        .prog11.prog10.prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
const prog2::ProgrammerDesk& Prog21Desk::desk() const {
    return prog20.prog19.prog18.prog17.prog16.prog15.prog14.prog13.prog12
        .prog11.prog10.prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
void Prog21Desk::journal(const std::string& kind, const std::string& label,
                         std::size_t applied, std::size_t skipped, bool ok) {
    prog20.prog19.prog18.prog17.prog16.prog15.prog14.prog13.prog12.prog11
        .prog10.prog9.prog8.prog7.prog6.prog5.journal.record(kind, label, "",
                                                            applied, skipped,
                                                            ok);
}
EditReport21 Prog21Desk::writePlan(const ValueMap& plan,
                                   prog14::ProvenanceSource source,
                                   const std::string& label, bool merge) {
    EditReport21 report;
    report.blind = desk().blind();
    if (plan.empty()) {
        report.skippedOther = 1;
        return report;
    }
    return fromReport14(
        prog20.prog19.prog18.prog17.prog16.prog15.prog14.applyValues(
            plan, merge, source, label));
}
std::vector<FixtureId> Prog21Desk::selectionIds() const {
    return desk().activeProgrammer().selection().ids();
}
ValueMap Prog21Desk::activeValues() const {
    return desk().activeProgrammer().activeValues();
}
EditReport21 Prog21Desk::setAttribute(const std::string& attribute,
                                      double value, double fade,
                                      double delay) {
    return fromReport20(prog20.setAttribute(attribute, value, fade, delay));
}
EditReport21 Prog21Desk::applyValues(const ValueMap& values, bool merge) {
    return fromReport20(prog20.applyValues(values, merge));
}

BezierPlan Prog21Desk::previewBezier(const std::string& attribute,
                                     int curveId) const {
    const BezierCurve* curve = curves.find(curveId);
    if (curve == nullptr) return {};
    return planBezier(selectionIds(), attribute, activeValues(), *curve,
                      bezierSpec);
}
EditReport21 Prog21Desk::applyBezierSelection(const std::string& attribute,
                                              int curveId) {
    BezierPlan plan = previewBezier(attribute, curveId);
    EditReport21 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "bezier " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("bezier", "bezier " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

EuclidPlan Prog21Desk::previewEuclid(const std::string& attribute) const {
    return planEuclid(selectionIds(), attribute, euclid);
}
EditReport21 Prog21Desk::applyEuclidSelection(const std::string& attribute) {
    EuclidPlan plan = previewEuclid(attribute);
    EditReport21 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "euclid " + prog2::normalizeAttr(attribute));
    journal("euclid", "euclid " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

HilbertPlan Prog21Desk::previewHilbert(const std::string& attribute) const {
    return planHilbert(selectionIds(), attribute, hilbert);
}
EditReport21 Prog21Desk::applyHilbertSelection(
    const std::string& attribute) {
    HilbertPlan plan = previewHilbert(attribute);
    EditReport21 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "hilbert " + prog2::normalizeAttr(attribute));
    if (!plan.feasible) report.skippedOther += 1;
    journal("hilbert", "hilbert " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), plan.feasible);
    return report;
}
bool Prog21Desk::reorderSelectionHilbert() {
    std::vector<FixtureId> ordered =
        hilbertOrder(selectionIds(), hilbert.columns, hilbert.order);
    if (ordered.empty()) return false;
    desk().activeProgrammer().select(ordered);
    journal("hilbert", "reorder selection hilbert", ordered.size(), 0, true);
    return true;
}

RankPlan Prog21Desk::previewRank(const std::string& attribute) const {
    return planRankEqualise(selectionIds(), attribute, activeValues(), rank);
}
EditReport21 Prog21Desk::applyRankSelection(const std::string& attribute) {
    RankPlan plan = previewRank(attribute);
    EditReport21 report = writePlan(
        plan.values, prog14::ProvenanceSource::Relative,
        "rank " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("rank", "rank " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

MorphPlan Prog21Desk::previewMorph(const std::string& attribute) const {
    return planMorph(selectionIds(), attribute, activeValues(), morph);
}
EditReport21 Prog21Desk::applyMorphSelection(const std::string& attribute) {
    MorphPlan plan = previewMorph(attribute);
    EditReport21 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "morph " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("morph", "morph " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

std::vector<std::string> Prog21Desk::validateAll(double loopDuration) const {
    std::vector<std::string> problems = prog20.validateAll(loopDuration);
    for (const std::string& p : curves.validate())
        problems.push_back("bezier: " + p);
    for (const std::string& p : bezierSpec.validate())
        problems.push_back(p);
    for (const std::string& p : euclid.validate()) problems.push_back(p);
    for (const std::string& p : hilbert.validate()) problems.push_back(p);
    for (const std::string& p : rank.validate()) problems.push_back(p);
    for (const std::string& p : morph.validate()) problems.push_back(p);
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

std::string Prog21Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(21);
    root.object["prog20"] = Json::makeString(prog20.toJson());

    Json curvesJson = Json::makeArray();
    for (const BezierCurve& curve : curves.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(curve.id);
        j.object["name"] = Json::makeString(curve.name);
        j.object["x1"] = Json::makeNumber(curve.x1);
        j.object["y1"] = Json::makeNumber(curve.y1);
        j.object["x2"] = Json::makeNumber(curve.x2);
        j.object["y2"] = Json::makeNumber(curve.y2);
        j.object["locked"] = Json::makeBool(curve.locked);
        j.object["notes"] = Json::makeString(curve.notes);
        curvesJson.array.push_back(std::move(j));
    }
    root.object["curves"] = std::move(curvesJson);
    Json bezierJson = Json::makeObject();
    bezierJson.object["mode"] = Json::makeString(bezierModeName(bezierSpec.mode));
    bezierJson.object["amount"] = Json::makeNumber(bezierSpec.amount);
    bezierJson.object["reverse"] = Json::makeBool(bezierSpec.reverse);
    root.object["bezierSpec"] = std::move(bezierJson);

    Json euclidJson = Json::makeObject();
    euclidJson.object["steps"] = Json::makeNumber(euclid.steps);
    euclidJson.object["pulses"] = Json::makeNumber(euclid.pulses);
    euclidJson.object["rotation"] = Json::makeNumber(euclid.rotation);
    euclidJson.object["invert"] = Json::makeBool(euclid.invert);
    euclidJson.object["onLevel"] = Json::makeNumber(euclid.onLevel);
    euclidJson.object["offLevel"] = Json::makeNumber(euclid.offLevel);
    root.object["euclid"] = std::move(euclidJson);

    Json hilbertJson = Json::makeObject();
    hilbertJson.object["columns"] = Json::makeNumber(hilbert.columns);
    hilbertJson.object["order"] = Json::makeNumber(hilbert.order);
    hilbertJson.object["reverse"] = Json::makeBool(hilbert.reverse);
    hilbertJson.object["phase"] = Json::makeNumber(hilbert.phase);
    hilbertJson.object["lo"] = Json::makeNumber(hilbert.lo);
    hilbertJson.object["hi"] = Json::makeNumber(hilbert.hi);
    root.object["hilbert"] = std::move(hilbertJson);

    Json rankJson = Json::makeObject();
    rankJson.object["ties"] = Json::makeString(tieModeName(rank.ties));
    rankJson.object["lo"] = Json::makeNumber(rank.lo);
    rankJson.object["hi"] = Json::makeNumber(rank.hi);
    rankJson.object["amount"] = Json::makeNumber(rank.amount);
    rankJson.object["invert"] = Json::makeBool(rank.invert);
    root.object["rank"] = std::move(rankJson);

    Json morphJson = Json::makeObject();
    morphJson.object["op"] = Json::makeString(morphOpName(morph.op));
    morphJson.object["shape"] = Json::makeString(morphShapeName(morph.shape));
    morphJson.object["columns"] = Json::makeNumber(morph.columns);
    morphJson.object["radius"] = Json::makeNumber(morph.radius);
    morphJson.object["iterations"] = Json::makeNumber(morph.iterations);
    morphJson.object["amount"] = Json::makeNumber(morph.amount);
    root.object["morph"] = std::move(morphJson);

    std::string out;
    dumpJsonInto(root, out);
    return out;
}

bool Prog21Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog21: malformed JSON");
    const Json* prog20Json = root->find("prog20");
    if (prog20Json == nullptr || prog20Json->type != Json::Type::String)
        return fail("prog21: missing prog20 document");

    // Build into a scratch desk first: malformed input (including
    // a malformed nested prog20 document) mutates nothing.
    Prog21Desk scratch;
    std::string nestedError;
    if (!scratch.prog20.fromJson(prog20Json->str, &nestedError))
        return fail("prog21: nested prog20 invalid: " + nestedError);

    std::map<int, BezierCurve> curveMap;
    if (const Json* list = root->find("curves");
        list && list->type == Json::Type::Array) {
        for (const Json& item : list->array) {
            BezierCurve curve;
            if (const Json* v = item.find("id"))
                curve.id = static_cast<int>(v->num());
            if (const Json* v = item.find("name")) curve.name = v->text();
            if (const Json* v = item.find("x1")) curve.x1 = v->num(0.25);
            if (const Json* v = item.find("y1")) curve.y1 = v->num(0.1);
            if (const Json* v = item.find("x2")) curve.x2 = v->num(0.25);
            if (const Json* v = item.find("y2")) curve.y2 = v->num(1.0);
            if (const Json* v = item.find("locked"))
                curve.locked = v->flag();
            if (const Json* v = item.find("notes")) curve.notes = v->text();
            if (curve.id > 0) curveMap[curve.id] = std::move(curve);
        }
    }
    scratch.curves.setAll(std::move(curveMap));
    if (const Json* j = root->find("bezierSpec");
        j && j->type == Json::Type::Object) {
        BezierSpec spec;
        if (const Json* v = j->find("mode"))
            if (auto parsed = bezierModeFromName(v->text()))
                spec.mode = *parsed;
        if (const Json* v = j->find("amount"))
            spec.amount = prog2::clamp01(v->num(1.0));
        if (const Json* v = j->find("reverse")) spec.reverse = v->flag();
        scratch.bezierSpec = spec;
    }
    if (const Json* j = root->find("euclid");
        j && j->type == Json::Type::Object) {
        EuclidSpec spec;
        if (const Json* v = j->find("steps"))
            spec.steps =
                std::min(1024, std::max(1, static_cast<int>(v->num(8.0))));
        if (const Json* v = j->find("pulses"))
            spec.pulses = std::min(spec.steps,
                                   std::max(0, static_cast<int>(v->num(3.0))));
        if (const Json* v = j->find("rotation"))
            spec.rotation = static_cast<int>(v->num());
        if (const Json* v = j->find("invert")) spec.invert = v->flag();
        if (const Json* v = j->find("onLevel"))
            spec.onLevel = prog2::clamp01(v->num(1.0));
        if (const Json* v = j->find("offLevel"))
            spec.offLevel = prog2::clamp01(v->num());
        scratch.euclid = spec;
    }
    if (const Json* j = root->find("hilbert");
        j && j->type == Json::Type::Object) {
        HilbertSpec spec;
        if (const Json* v = j->find("columns"))
            spec.columns =
                std::min(1024, std::max(1, static_cast<int>(v->num(4.0))));
        if (const Json* v = j->find("order"))
            spec.order = std::min(10, std::max(0, static_cast<int>(v->num())));
        if (const Json* v = j->find("reverse")) spec.reverse = v->flag();
        if (const Json* v = j->find("phase"))
            spec.phase = finite(v->num()) ? v->num() : 0.0;
        if (const Json* v = j->find("lo")) spec.lo = prog2::clamp01(v->num());
        if (const Json* v = j->find("hi"))
            spec.hi = prog2::clamp01(v->num(1.0));
        scratch.hilbert = spec;
    }
    if (const Json* j = root->find("rank");
        j && j->type == Json::Type::Object) {
        RankSpec spec;
        if (const Json* v = j->find("ties"))
            if (auto parsed = tieModeFromName(v->text())) spec.ties = *parsed;
        if (const Json* v = j->find("lo")) spec.lo = prog2::clamp01(v->num());
        if (const Json* v = j->find("hi"))
            spec.hi = prog2::clamp01(v->num(1.0));
        if (spec.lo > spec.hi) std::swap(spec.lo, spec.hi);
        if (const Json* v = j->find("amount"))
            spec.amount = prog2::clamp01(v->num(1.0));
        if (const Json* v = j->find("invert")) spec.invert = v->flag();
        scratch.rank = spec;
    }
    if (const Json* j = root->find("morph");
        j && j->type == Json::Type::Object) {
        MorphSpec spec;
        if (const Json* v = j->find("op"))
            if (auto parsed = morphOpFromName(v->text())) spec.op = *parsed;
        if (const Json* v = j->find("shape"))
            if (auto parsed = morphShapeFromName(v->text()))
                spec.shape = *parsed;
        if (const Json* v = j->find("columns"))
            spec.columns =
                std::min(1024, std::max(1, static_cast<int>(v->num(4.0))));
        if (const Json* v = j->find("radius"))
            spec.radius = std::min(16, std::max(0, static_cast<int>(v->num(1.0))));
        if (const Json* v = j->find("iterations"))
            spec.iterations =
                std::min(16, std::max(1, static_cast<int>(v->num(1.0))));
        if (const Json* v = j->find("amount"))
            spec.amount = prog2::clamp01(v->num(1.0));
        scratch.morph = spec;
    }

    *this = std::move(scratch);
    return true;
}

} // namespace lumen::prog21

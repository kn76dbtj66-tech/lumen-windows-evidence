// LUMEN prog22 implementation. See include/lumen/prog22/prog22.hpp.
#include "lumen/prog22/prog22.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <numeric>
#include <set>

namespace lumen::prog22 {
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
double fract(double v) { return finite(v) ? v - std::floor(v) : 0.0; }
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
EditReport22 fromReport14(const prog14::EditReport14& r) {
    EditReport22 out;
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
EditReport22 fromReport21(const prog21::EditReport21& r) {
    EditReport22 out;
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
// splitmix64: same deterministic stream on every platform.
std::uint64_t splitmix64(std::uint64_t& state) {
    std::uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}

} // namespace

// ============================================================ Voronoi fields
std::vector<std::string> VoronoiLayout::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("voronoi layout id must be > 0");
    if (trim(name).empty())
        problems.push_back("voronoi layout name must not be empty");
    if (seeds.empty() || seeds.size() > 64)
        problems.push_back("voronoi layout needs 1..64 seeds");
    for (const VoronoiSeed& seed : seeds) {
        checkUnit(problems, "voronoi seed x", seed.x);
        checkUnit(problems, "voronoi seed y", seed.y);
        checkUnit(problems, "voronoi seed level", seed.level);
        if (!finite(seed.weight) || seed.weight < 0.1 || seed.weight > 10.0)
            problems.push_back("voronoi seed weight out of range 0.1..10");
    }
    return problems;
}
VoronoiLayout sanitiseLayout(VoronoiLayout layout) {
    layout.name = trim(layout.name);
    std::vector<VoronoiSeed> kept;
    for (VoronoiSeed seed : layout.seeds) {
        if (!finite(seed.x) || !finite(seed.y) || !finite(seed.level) ||
            !finite(seed.weight))
            continue;
        seed.x = prog2::clamp01(seed.x);
        seed.y = prog2::clamp01(seed.y);
        seed.level = prog2::clamp01(seed.level);
        seed.weight = clampRange(seed.weight, 0.1, 10.0);
        kept.push_back(seed);
        if (kept.size() >= 64) break;
    }
    layout.seeds = std::move(kept);
    return layout;
}

bool VoronoiBook::prepare(VoronoiLayout& layout, bool replace,
                          bool force) const {
    layout = sanitiseLayout(std::move(layout));
    if (!layout.validate().empty()) return false;
    auto existing = layouts_.find(layout.id);
    if (existing != layouts_.end()) {
        if (!replace) return false;
        if (existing->second.locked && !force) return false;
    }
    for (const auto& [id, other] : layouts_)
        if (id != layout.id && lower(other.name) == lower(layout.name))
            return false;
    return true;
}
bool VoronoiBook::add(VoronoiLayout layout, bool replace, bool force) {
    if (!prepare(layout, replace, force)) return false;
    layouts_[layout.id] = std::move(layout);
    return true;
}
bool VoronoiBook::remove(int id, bool force) {
    auto it = layouts_.find(id);
    if (it == layouts_.end() || (it->second.locked && !force)) return false;
    layouts_.erase(it);
    return true;
}
VoronoiLayout* VoronoiBook::findMut(int id) {
    auto it = layouts_.find(id);
    return it == layouts_.end() ? nullptr : &it->second;
}
bool VoronoiBook::rename(int id, std::string name) {
    VoronoiLayout* layout = findMut(id);
    std::string cleaned = trim(name);
    if (layout == nullptr || cleaned.empty()) return false;
    for (const auto& [otherId, other] : layouts_)
        if (otherId != id && lower(other.name) == lower(cleaned))
            return false;
    layout->name = std::move(cleaned);
    return true;
}
bool VoronoiBook::duplicate(int id, int newId, std::string name) {
    const VoronoiLayout* source = find(id);
    if (source == nullptr) return false;
    VoronoiLayout copy = *source;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;
    return add(std::move(copy));
}
bool VoronoiBook::setLocked(int id, bool locked) {
    VoronoiLayout* layout = findMut(id);
    if (layout == nullptr) return false;
    layout->locked = locked;
    return true;
}
bool VoronoiBook::addSeed(int id, VoronoiSeed seed, bool force) {
    VoronoiLayout* layout = findMut(id);
    if (layout == nullptr || (layout->locked && !force)) return false;
    if (layout->seeds.size() >= 64) return false;
    VoronoiLayout trial = *layout;
    trial.seeds.push_back(seed);
    trial = sanitiseLayout(std::move(trial));
    if (trial.seeds.size() != layout->seeds.size() + 1) return false;
    *layout = std::move(trial);
    return true;
}
bool VoronoiBook::removeSeed(int id, std::size_t index, bool force) {
    VoronoiLayout* layout = findMut(id);
    if (layout == nullptr || (layout->locked && !force)) return false;
    if (index >= layout->seeds.size() || layout->seeds.size() <= 1)
        return false;
    layout->seeds.erase(layout->seeds.begin() +
                         static_cast<std::ptrdiff_t>(index));
    return true;
}
const VoronoiLayout* VoronoiBook::find(int id) const {
    auto it = layouts_.find(id);
    return it == layouts_.end() ? nullptr : &it->second;
}
const VoronoiLayout* VoronoiBook::findByName(const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (const auto& [id, layout] : layouts_)
        if (lower(layout.name) == wanted) return &layout;
    return nullptr;
}
std::vector<VoronoiLayout> VoronoiBook::list() const {
    std::vector<VoronoiLayout> out;
    for (const auto& [id, layout] : layouts_) out.push_back(layout);
    return out;
}
std::vector<VoronoiLayout> VoronoiBook::search(
    const std::string& needle) const {
    std::vector<VoronoiLayout> out;
    for (const auto& [id, layout] : layouts_)
        if (containsText(layout.name, needle) ||
            containsText(layout.notes, needle))
            out.push_back(layout);
    return out;
}
std::optional<int> VoronoiBook::nextFreeId(int from) const {
    return nextFree(layouts_, from);
}
std::size_t VoronoiBook::useStarterLayouts(bool replace) {
    std::vector<VoronoiLayout> starters = {
        {1, "Corners",
         {{0.0, 0.0, 1.0, 1.0}, {1.0, 0.0, 0.75, 1.0},
          {0.0, 1.0, 0.5, 1.0}, {1.0, 1.0, 0.25, 1.0}},
         false, "four corner territories"},
        {2, "Triad",
         {{0.5, 0.0, 1.0, 1.0}, {0.0, 1.0, 0.6, 1.0}, {1.0, 1.0, 0.3, 1.0}},
         false, "three-way split"},
        {3, "Centre ring",
         {{0.5, 0.5, 1.0, 1.4}, {0.0, 0.5, 0.4, 1.0}, {1.0, 0.5, 0.4, 1.0},
          {0.5, 0.0, 0.4, 1.0}, {0.5, 1.0, 0.4, 1.0}},
         false, "hot centre, cooler rim"},
        {4, "Diagonal",
         {{0.0, 0.0, 1.0, 1.0}, {0.33, 0.33, 0.66, 1.0},
          {0.66, 0.66, 0.33, 1.0}, {1.0, 1.0, 0.1, 1.0}},
         false, "bands along the diagonal"},
    };
    std::size_t added = 0;
    for (VoronoiLayout& layout : starters)
        if (add(std::move(layout), replace)) ++added;
    return added;
}
std::vector<std::string> VoronoiBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    for (const auto& [id, layout] : layouts_) {
        if (layout.id != id)
            problems.push_back("voronoi layout id/key mismatch");
        for (const std::string& p : layout.validate()) problems.push_back(p);
        if (!names.insert(lower(layout.name)).second)
            problems.push_back("duplicate voronoi layout name: " +
                               layout.name);
    }
    return problems;
}
void VoronoiBook::setAll(std::map<int, VoronoiLayout> layouts) {
    layouts_.clear();
    for (auto& [id, layout] : layouts) {
        layout.id = id;
        VoronoiLayout clean = sanitiseLayout(std::move(layout));
        if (clean.validate().empty()) layouts_[id] = std::move(clean);
    }
}

std::string distanceMetricName(DistanceMetric m) {
    switch (m) {
        case DistanceMetric::Euclidean: return "euclidean";
        case DistanceMetric::Manhattan: return "manhattan";
        case DistanceMetric::Chebyshev: return "chebyshev";
    }
    return "euclidean";
}
std::optional<DistanceMetric> distanceMetricFromName(
    const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "euclidean") return DistanceMetric::Euclidean;
    if (n == "manhattan") return DistanceMetric::Manhattan;
    if (n == "chebyshev") return DistanceMetric::Chebyshev;
    return std::nullopt;
}
double distanceBetween(DistanceMetric metric, double x1, double y1,
                       double x2, double y2) {
    double dx = std::abs(x1 - x2), dy = std::abs(y1 - y2);
    switch (metric) {
        case DistanceMetric::Euclidean: return std::hypot(dx, dy);
        case DistanceMetric::Manhattan: return dx + dy;
        case DistanceMetric::Chebyshev: return std::max(dx, dy);
    }
    return std::hypot(dx, dy);
}
std::vector<std::string> VoronoiSpec::validate() const {
    std::vector<std::string> problems;
    if (columns < 1 || columns > 1024)
        problems.push_back("voronoi columns out of range 1..1024");
    if (!finite(falloff) || falloff < 0.0 || falloff > 100.0)
        problems.push_back("voronoi falloff out of range 0..100");
    checkUnit(problems, "voronoi background", background);
    if (!finite(borderWidth) || borderWidth < 0.0 || borderWidth > 2.0)
        problems.push_back("voronoi border width out of range 0..2");
    checkUnit(problems, "voronoi border level", borderLevel);
    return problems;
}
VoronoiPlan planVoronoi(const std::vector<FixtureId>& fixtures,
                        const std::string& attribute,
                        const VoronoiLayout& layout,
                        const VoronoiSpec& spec) {
    VoronoiPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    VoronoiLayout clean = sanitiseLayout(layout);
    if (attr.empty() || spec.columns < 1 || clean.seeds.empty())
        return plan;
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    if (ids.empty()) return plan;
    int columns = std::min(spec.columns, static_cast<int>(ids.size()));
    std::size_t rows = (ids.size() + columns - 1) / columns;
    plan.seedCounts.assign(clean.seeds.size(), 0);
    double falloff = clampRange(spec.falloff, 0.0, 100.0);
    double background = prog2::clamp01(spec.background);
    double borderWidth = clampRange(spec.borderWidth, 0.0, 2.0);
    double sum = 0.0;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        int col = static_cast<int>(i % columns);
        std::size_t row = i / columns;
        double x = columns > 1 ? static_cast<double>(col) / (columns - 1)
                               : 0.5;
        double y = rows > 1 ? static_cast<double>(row) / (rows - 1) : 0.5;
        std::size_t best = 0;
        double bestEff = std::numeric_limits<double>::max();
        double bestRaw = 0.0;
        double secondEff = std::numeric_limits<double>::max();
        for (std::size_t s = 0; s < clean.seeds.size(); ++s) {
            const VoronoiSeed& seed = clean.seeds[s];
            double raw = distanceBetween(spec.metric, x, y, seed.x, seed.y);
            double eff = raw / seed.weight;
            if (eff < bestEff) {
                secondEff = bestEff;
                bestEff = eff;
                bestRaw = raw;
                best = s;
            } else if (eff < secondEff) {
                secondEff = eff;
            }
        }
        double value = background + (clean.seeds[best].level - background) *
                                        std::exp(-falloff * bestRaw);
        if (borderWidth > 0.0 && clean.seeds.size() > 1 &&
            secondEff - bestEff < borderWidth) {
            value = prog2::clamp01(spec.borderLevel);
            ++plan.borderCount;
        }
        value = prog2::clamp01(value);
        plan.values[ids[i]][attr] = value;
        plan.owner[ids[i]] = best;
        ++plan.seedCounts[best];
        sum += value;
    }
    plan.meanValue = sum / static_cast<double>(ids.size());
    return plan;
}

// ======================================================== cellular automaton
std::string automatonModeName(AutomatonMode m) {
    return m == AutomatonMode::Elementary ? "elementary" : "life";
}
std::optional<AutomatonMode> automatonModeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "elementary") return AutomatonMode::Elementary;
    if (n == "life" || n == "lifelike" || n == "life-like")
        return AutomatonMode::LifeLike;
    return std::nullopt;
}
std::string automatonSeedName(AutomatonSeed s) {
    return s == AutomatonSeed::Centre ? "centre" : "current";
}
std::optional<AutomatonSeed> automatonSeedFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "current") return AutomatonSeed::FromCurrent;
    if (n == "centre" || n == "center") return AutomatonSeed::Centre;
    return std::nullopt;
}
std::vector<bool> elementaryStep(const std::vector<bool>& row, int rule,
                                 bool wrap) {
    std::vector<bool> next(row.size(), false);
    if (row.empty()) return next;
    int r = std::min(255, std::max(0, rule));
    auto at = [&](long long i) -> bool {
        long long n = static_cast<long long>(row.size());
        if (wrap) return row[static_cast<std::size_t>(((i % n) + n) % n)];
        if (i < 0 || i >= n) return false;
        return row[static_cast<std::size_t>(i)];
    };
    for (std::size_t i = 0; i < row.size(); ++i) {
        long long idx = static_cast<long long>(i);
        int code = (at(idx - 1) ? 4 : 0) | (at(idx) ? 2 : 0) |
                   (at(idx + 1) ? 1 : 0);
        next[i] = (r >> code) & 1;
    }
    return next;
}
std::vector<bool> lifeStep(const std::vector<bool>& grid, int columns,
                           int birthMask, int surviveMask, bool wrap) {
    std::vector<bool> next(grid.size(), false);
    if (columns < 1 || grid.empty() ||
        grid.size() % static_cast<std::size_t>(columns) != 0)
        return next;
    long long cols = columns;
    long long rows = static_cast<long long>(grid.size()) / cols;
    auto at = [&](long long x, long long y) -> bool {
        if (wrap) {
            x = ((x % cols) + cols) % cols;
            y = ((y % rows) + rows) % rows;
        } else if (x < 0 || x >= cols || y < 0 || y >= rows) {
            return false;
        }
        return grid[static_cast<std::size_t>(y * cols + x)];
    };
    for (long long y = 0; y < rows; ++y)
        for (long long x = 0; x < cols; ++x) {
            int neighbours = 0;
            for (long long dy = -1; dy <= 1; ++dy)
                for (long long dx = -1; dx <= 1; ++dx)
                    if ((dx != 0 || dy != 0) && at(x + dx, y + dy))
                        ++neighbours;
            bool alive = at(x, y);
            int mask = alive ? surviveMask : birthMask;
            next[static_cast<std::size_t>(y * cols + x)] =
                neighbours <= 8 && ((mask >> neighbours) & 1);
        }
    return next;
}
std::optional<std::pair<int, int>> parseLifeRule(const std::string& text) {
    std::string t = lower(trim(text));
    auto slash = t.find('/');
    if (slash == std::string::npos) return std::nullopt;
    auto parsePart = [](const std::string& part, char tag,
                        int& mask) -> bool {
        if (part.empty() || part[0] != tag) return false;
        mask = 0;
        for (std::size_t i = 1; i < part.size(); ++i) {
            if (part[i] < '0' || part[i] > '8') return false;
            int digit = part[i] - '0';
            if (mask & (1 << digit)) return false;  // duplicate digit
            mask |= 1 << digit;
        }
        return true;
    };
    std::string left = trim(t.substr(0, slash));
    std::string right = trim(t.substr(slash + 1));
    int birth = 0, survive = 0;
    if (parsePart(left, 'b', birth) && parsePart(right, 's', survive))
        return std::pair{birth, survive};
    if (parsePart(left, 's', survive) && parsePart(right, 'b', birth))
        return std::pair{birth, survive};
    return std::nullopt;
}
std::string lifeRuleString(int birthMask, int surviveMask) {
    std::string out = "B";
    for (int n = 0; n <= 8; ++n)
        if ((birthMask >> n) & 1) out += static_cast<char>('0' + n);
    out += "/S";
    for (int n = 0; n <= 8; ++n)
        if ((surviveMask >> n) & 1) out += static_cast<char>('0' + n);
    return out;
}
std::vector<std::string> AutomatonSpec::validate() const {
    std::vector<std::string> problems;
    if (rule < 0 || rule > 255)
        problems.push_back("automaton rule out of range 0..255");
    if (birthMask < 0 || birthMask > 0x1ff || surviveMask < 0 ||
        surviveMask > 0x1ff)
        problems.push_back("automaton B/S masks use bits 0..8 only");
    if (columns < 1 || columns > 1024)
        problems.push_back("automaton columns out of range 1..1024");
    if (generations < 0 || generations > 256)
        problems.push_back("automaton generations out of range 0..256");
    checkUnit(problems, "automaton threshold", threshold);
    checkUnit(problems, "automaton on level", onLevel);
    checkUnit(problems, "automaton off level", offLevel);
    return problems;
}
AutomatonPlan planAutomaton(const std::vector<FixtureId>& fixtures,
                            const std::string& attribute,
                            const ValueMap& current,
                            const AutomatonSpec& spec) {
    AutomatonPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty() || spec.columns < 1) return plan;
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    if (ids.empty()) return plan;
    std::size_t n = ids.size();
    int columns = spec.mode == AutomatonMode::Elementary
                      ? static_cast<int>(n)
                      : std::min(spec.columns, static_cast<int>(n));
    std::size_t rows = (n + columns - 1) / columns;
    std::size_t cells = rows * static_cast<std::size_t>(columns);
    std::vector<bool> state(cells, false);
    if (spec.seed == AutomatonSeed::Centre) {
        std::size_t cx = static_cast<std::size_t>(columns) / 2;
        std::size_t cy = rows / 2;
        state[cy * static_cast<std::size_t>(columns) + cx] = true;
    } else {
        double threshold = prog2::clamp01(spec.threshold);
        for (std::size_t i = 0; i < n; ++i) {
            std::optional<double> v = valueAt(current, ids[i], attr);
            if (!v) plan.missing.push_back(ids[i]);
            state[i] = v && *v >= threshold;
        }
    }
    std::vector<bool> initial(state.begin(), state.begin() + n);
    plan.aliveBefore = static_cast<std::size_t>(
        std::count(initial.begin(), initial.end(), true));
    int generations = std::min(256, std::max(0, spec.generations));
    for (int gen = 0; gen < generations; ++gen) {
        std::vector<bool> next =
            spec.mode == AutomatonMode::Elementary
                ? elementaryStep(state, spec.rule, spec.wrap)
                : lifeStep(state, columns, spec.birthMask, spec.surviveMask,
                           spec.wrap);
        ++plan.generationsRun;
        bool fixed = next == state;
        state = std::move(next);
        if (fixed) {
            plan.stable = true;
            break;
        }
    }
    if (generations == 0) {
        std::vector<bool> next =
            spec.mode == AutomatonMode::Elementary
                ? elementaryStep(state, spec.rule, spec.wrap)
                : lifeStep(state, columns, spec.birthMask, spec.surviveMask,
                           spec.wrap);
        plan.stable = next == state;
    }
    plan.finalState.assign(state.begin(), state.begin() + n);
    plan.aliveAfter = static_cast<std::size_t>(
        std::count(plan.finalState.begin(), plan.finalState.end(), true));
    plan.extinct = plan.aliveAfter == 0;
    double on = prog2::clamp01(spec.onLevel);
    double off = prog2::clamp01(spec.offLevel);
    for (std::size_t i = 0; i < n; ++i) {
        plan.values[ids[i]][attr] = plan.finalState[i] ? on : off;
        if (plan.finalState[i] != initial[i]) ++plan.changed;
    }
    return plan;
}

// ============================================================ k-means values
std::string kMeansInitName(KMeansInit i) {
    switch (i) {
        case KMeansInit::Quantile: return "quantile";
        case KMeansInit::FarthestPoint: return "farthest";
        case KMeansInit::SeededRandom: return "seeded";
    }
    return "quantile";
}
std::optional<KMeansInit> kMeansInitFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "quantile") return KMeansInit::Quantile;
    if (n == "farthest" || n == "farthestpoint" || n == "farthest-point")
        return KMeansInit::FarthestPoint;
    if (n == "seeded" || n == "random") return KMeansInit::SeededRandom;
    return std::nullopt;
}
std::string kMeansOutputName(KMeansOutput o) {
    return o == KMeansOutput::RankScaled ? "rank" : "centroid";
}
std::optional<KMeansOutput> kMeansOutputFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "centroid") return KMeansOutput::Centroid;
    if (n == "rank" || n == "rankscaled" || n == "rank-scaled")
        return KMeansOutput::RankScaled;
    return std::nullopt;
}
std::vector<std::string> KMeansSpec::validate() const {
    std::vector<std::string> problems;
    if (k < 1 || k > 32) problems.push_back("k-means k out of range 1..32");
    if (maxIterations < 1 || maxIterations > 500)
        problems.push_back("k-means iterations out of range 1..500");
    checkUnit(problems, "k-means lo", lo);
    checkUnit(problems, "k-means hi", hi);
    if (finite(lo) && finite(hi) && lo > hi)
        problems.push_back("k-means lo must not exceed hi");
    checkUnit(problems, "k-means amount", amount);
    return problems;
}
KMeansPlan planKMeans(const std::vector<FixtureId>& fixtures,
                      const std::string& attribute, const ValueMap& current,
                      const KMeansSpec& spec) {
    KMeansPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty()) return plan;
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    std::vector<FixtureId> present;
    std::vector<double> values;
    for (FixtureId id : ids) {
        std::optional<double> v = valueAt(current, id, attr);
        if (v) {
            present.push_back(id);
            values.push_back(*v);
        } else {
            plan.missing.push_back(id);
        }
    }
    if (present.empty()) return plan;
    std::size_t n = values.size();
    int k = std::min({32, std::max(1, spec.k), static_cast<int>(n)});
    plan.meanBefore =
        std::accumulate(values.begin(), values.end(), 0.0) / n;

    // ---- deterministic initial centroids
    std::vector<double> centroids;
    if (spec.init == KMeansInit::Quantile) {
        std::vector<double> sorted = values;
        std::sort(sorted.begin(), sorted.end());
        for (int i = 0; i < k; ++i) {
            double pos = (i + 0.5) / k * static_cast<double>(n - 1);
            std::size_t loIdx = static_cast<std::size_t>(std::floor(pos));
            std::size_t hiIdx = std::min(n - 1, loIdx + 1);
            centroids.push_back(
                lerp(sorted[loIdx], sorted[hiIdx], pos - loIdx));
        }
    } else if (spec.init == KMeansInit::FarthestPoint) {
        std::size_t first = 0;
        double bestDist = std::numeric_limits<double>::max();
        for (std::size_t i = 0; i < n; ++i) {
            double d = std::abs(values[i] - plan.meanBefore);
            if (d < bestDist) { bestDist = d; first = i; }
        }
        centroids.push_back(values[first]);
        while (static_cast<int>(centroids.size()) < k) {
            std::size_t far = 0;
            double farDist = -1.0;
            for (std::size_t i = 0; i < n; ++i) {
                double nearest = std::numeric_limits<double>::max();
                for (double c : centroids)
                    nearest = std::min(nearest, std::abs(values[i] - c));
                if (nearest > farDist) { farDist = nearest; far = i; }
            }
            centroids.push_back(values[far]);
        }
    } else {
        std::uint64_t state = spec.seed;
        std::set<std::size_t> chosen;
        while (static_cast<int>(centroids.size()) < k) {
            std::size_t idx = static_cast<std::size_t>(
                splitmix64(state) % n);
            if (chosen.insert(idx).second) centroids.push_back(values[idx]);
        }
    }

    // ---- Lloyd iterations with empty-cluster re-seeding
    std::vector<std::size_t> assign(n, 0);
    int maxIter = std::min(500, std::max(1, spec.maxIterations));
    for (int iter = 0; iter < maxIter; ++iter) {
        ++plan.iterations;
        bool changedAssign = false;
        for (std::size_t i = 0; i < n; ++i) {
            std::size_t best = 0;
            double bestDist = std::numeric_limits<double>::max();
            for (std::size_t c = 0; c < centroids.size(); ++c) {
                double d = std::abs(values[i] - centroids[c]);
                if (d < bestDist) { bestDist = d; best = c; }
            }
            if (assign[i] != best) changedAssign = true;
            assign[i] = best;
        }
        std::vector<double> sums(centroids.size(), 0.0);
        std::vector<std::size_t> counts(centroids.size(), 0);
        for (std::size_t i = 0; i < n; ++i) {
            sums[assign[i]] += values[i];
            ++counts[assign[i]];
        }
        double shift = 0.0;
        for (std::size_t c = 0; c < centroids.size(); ++c) {
            double next;
            if (counts[c] > 0) {
                next = sums[c] / static_cast<double>(counts[c]);
            } else {
                // Re-seed at the point farthest from its centroid.
                std::size_t far = 0;
                double farDist = -1.0;
                for (std::size_t i = 0; i < n; ++i) {
                    double d = std::abs(values[i] - centroids[assign[i]]);
                    if (d > farDist) { farDist = d; far = i; }
                }
                next = values[far];
            }
            shift = std::max(shift, std::abs(next - centroids[c]));
            centroids[c] = next;
        }
        if (!changedAssign && shift < 1e-12 && iter > 0) {
            plan.converged = true;
            break;
        }
        if (shift < 1e-12 && iter > 0) {
            plan.converged = true;
            break;
        }
    }
    // Final assignment against the final centroids.
    for (std::size_t i = 0; i < n; ++i) {
        std::size_t best = 0;
        double bestDist = std::numeric_limits<double>::max();
        for (std::size_t c = 0; c < centroids.size(); ++c) {
            double d = std::abs(values[i] - centroids[c]);
            if (d < bestDist) { bestDist = d; best = c; }
        }
        assign[i] = best;
        plan.inertia += bestDist * bestDist;
    }

    // ---- sort centroids for stable cluster indices
    std::vector<std::size_t> order(centroids.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) {
        return centroids[a] < centroids[b];
    });
    std::vector<std::size_t> remap(centroids.size());
    plan.centroids.resize(centroids.size());
    for (std::size_t rank = 0; rank < order.size(); ++rank) {
        remap[order[rank]] = rank;
        plan.centroids[rank] = centroids[order[rank]];
    }
    plan.counts.assign(centroids.size(), 0);
    double lo = prog2::clamp01(spec.lo), hi = prog2::clamp01(spec.hi);
    if (lo > hi) std::swap(lo, hi);
    double amount = prog2::clamp01(spec.amount);
    double sumAfter = 0.0;
    for (std::size_t i = 0; i < n; ++i) {
        std::size_t cluster = remap[assign[i]];
        ++plan.counts[cluster];
        plan.assignment[present[i]] = cluster;
        double target;
        if (spec.output == KMeansOutput::RankScaled) {
            double t = centroids.size() > 1
                           ? static_cast<double>(cluster) /
                                 (centroids.size() - 1)
                           : 0.5;
            target = lerp(lo, hi, t);
        } else {
            target = plan.centroids[cluster];
        }
        double out = prog2::clamp01(lerp(values[i], target, amount));
        plan.values[present[i]][attr] = out;
        sumAfter += out;
    }
    plan.emptyClusters = static_cast<std::size_t>(
        std::count(plan.counts.begin(), plan.counts.end(), std::size_t{0}));
    plan.meanAfter = sumAfter / static_cast<double>(n);
    return plan;
}

// ============================================================== Haar wavelet
std::string haarModeName(HaarMode m) {
    switch (m) {
        case HaarMode::Denoise: return "denoise";
        case HaarMode::ApproximationOnly: return "approximation";
        case HaarMode::DetailOnly: return "detail";
    }
    return "denoise";
}
std::optional<HaarMode> haarModeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "denoise") return HaarMode::Denoise;
    if (n == "approximation") return HaarMode::ApproximationOnly;
    if (n == "detail") return HaarMode::DetailOnly;
    return std::nullopt;
}
std::string thresholdKindName(ThresholdKind t) {
    return t == ThresholdKind::Hard ? "hard" : "soft";
}
std::optional<ThresholdKind> thresholdKindFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "soft") return ThresholdKind::Soft;
    if (n == "hard") return ThresholdKind::Hard;
    return std::nullopt;
}
namespace {
int log2Exact(std::size_t n) {
    if (n < 2 || (n & (n - 1)) != 0) return -1;
    int levels = 0;
    while ((std::size_t{1} << levels) < n) ++levels;
    return levels;
}
} // namespace
std::vector<double> haarForward(const std::vector<double>& values,
                                int levels) {
    int maxLevels = log2Exact(values.size());
    if (maxLevels < 0 || levels < 1 || levels > maxLevels) return {};
    std::vector<double> coeff = values;
    std::vector<double> scratch(values.size());
    const double invSqrt2 = 1.0 / std::sqrt(2.0);
    std::size_t length = values.size();
    for (int level = 0; level < levels; ++level) {
        std::size_t half = length / 2;
        for (std::size_t i = 0; i < half; ++i) {
            double a = coeff[2 * i], b = coeff[2 * i + 1];
            scratch[i] = (a + b) * invSqrt2;
            scratch[half + i] = (a - b) * invSqrt2;
        }
        std::copy(scratch.begin(), scratch.begin() + length,
                  coeff.begin());
        length = half;
    }
    return coeff;
}
std::vector<double> haarInverse(const std::vector<double>& coefficients,
                                int levels) {
    int maxLevels = log2Exact(coefficients.size());
    if (maxLevels < 0 || levels < 1 || levels > maxLevels) return {};
    std::vector<double> values = coefficients;
    std::vector<double> scratch(coefficients.size());
    const double invSqrt2 = 1.0 / std::sqrt(2.0);
    std::size_t length = coefficients.size() >> levels;
    for (int level = 0; level < levels; ++level) {
        std::size_t half = length;
        length *= 2;
        for (std::size_t i = 0; i < half; ++i) {
            double s = values[i], d = values[half + i];
            scratch[2 * i] = (s + d) * invSqrt2;
            scratch[2 * i + 1] = (s - d) * invSqrt2;
        }
        std::copy(scratch.begin(), scratch.begin() + length,
                  values.begin());
    }
    return values;
}
double softThreshold(double value, double threshold) {
    double t = std::abs(finite(threshold) ? threshold : 0.0);
    if (!finite(value) || std::abs(value) <= t) return 0.0;
    return value - std::copysign(t, value);
}
double hardThreshold(double value, double threshold) {
    double t = std::abs(finite(threshold) ? threshold : 0.0);
    if (!finite(value) || std::abs(value) <= t) return 0.0;
    return value;
}
std::vector<std::string> HaarSpec::validate() const {
    std::vector<std::string> problems;
    if (levels < 0 || levels > 20)
        problems.push_back("haar levels out of range 0..20");
    if (!finite(threshold) || threshold < 0.0 || threshold > 2.0)
        problems.push_back("haar threshold out of range 0..2");
    checkUnit(problems, "haar amount", amount);
    return problems;
}
HaarPlan planHaar(const std::vector<FixtureId>& fixtures,
                  const std::string& attribute, const ValueMap& current,
                  const HaarSpec& spec) {
    HaarPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty()) return plan;
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    std::vector<FixtureId> present;
    std::vector<double> values;
    for (FixtureId id : ids) {
        std::optional<double> v = valueAt(current, id, attr);
        if (v) {
            present.push_back(id);
            values.push_back(*v);
        } else {
            plan.missing.push_back(id);
        }
    }
    if (present.empty()) return plan;
    std::size_t padded = 2;
    while (padded < values.size()) padded *= 2;
    plan.paddedSize = padded;
    int maxLevels = log2Exact(padded);
    int levels = spec.levels <= 0 ? maxLevels
                                  : std::min(spec.levels, maxLevels);
    plan.levelsUsed = levels;
    std::vector<double> signal = values;
    signal.resize(padded, values.back());  // edge-repeat padding
    std::vector<double> coeff = haarForward(signal, levels);
    for (double c : coeff) plan.energyBefore += c * c;
    std::size_t approxCount = padded >> levels;
    double threshold = clampRange(spec.threshold, 0.0, 2.0);
    for (std::size_t i = 0; i < coeff.size(); ++i) {
        bool approx = i < approxCount;
        double before = coeff[i];
        if (approx) {
            if (spec.mode == HaarMode::DetailOnly) coeff[i] = 0.0;
        } else if (spec.mode == HaarMode::ApproximationOnly) {
            coeff[i] = 0.0;
        } else {
            coeff[i] = spec.thresholdKind == ThresholdKind::Hard
                           ? hardThreshold(coeff[i], threshold)
                           : softThreshold(coeff[i], threshold);
        }
        if (before != 0.0 && coeff[i] == 0.0) ++plan.zeroedCoefficients;
        plan.energyAfter += coeff[i] * coeff[i];
    }
    std::vector<double> rebuilt = haarInverse(coeff, levels);
    double amount = prog2::clamp01(spec.amount);
    for (std::size_t i = 0; i < present.size(); ++i) {
        double out = prog2::clamp01(lerp(values[i], rebuilt[i], amount));
        plan.values[present[i]][attr] = out;
        double delta = std::abs(out - values[i]);
        if (delta > 1e-12) ++plan.changed;
        plan.maxDelta = std::max(plan.maxDelta, delta);
    }
    return plan;
}

// ============================================================ Halton sequence
bool isPrime(int n) {
    if (n < 2) return false;
    for (int p = 2; 1LL * p * p <= n; ++p)
        if (n % p == 0) return false;
    return true;
}
int nextPrime(int n) {
    if (n < 1) return 0;
    for (int candidate = n + 1;; ++candidate)
        if (isPrime(candidate)) return candidate;
}
double radicalInverse(std::uint64_t index, int base) {
    if (index == 0 || base < 2) return 0.0;
    double factor = 1.0 / base;
    double result = 0.0;
    std::uint64_t i = index;
    while (i > 0) {
        result += factor * static_cast<double>(i % base);
        i /= static_cast<std::uint64_t>(base);
        factor /= base;
    }
    return result;
}
std::vector<double> haltonSequence(std::size_t count, int base,
                                   std::uint64_t start,
                                   std::uint64_t stride) {
    std::vector<double> out;
    if (base < 2 || start == 0 || stride == 0) return out;
    out.reserve(count);
    for (std::size_t i = 0; i < count; ++i)
        out.push_back(radicalInverse(start + i * stride, base));
    return out;
}
double starDiscrepancy(std::vector<double> samples) {
    if (samples.empty()) return 1.0;
    std::sort(samples.begin(), samples.end());
    double n = static_cast<double>(samples.size());
    double worst = 0.0;
    for (std::size_t i = 0; i < samples.size(); ++i) {
        double x = prog2::clamp01(samples[i]);
        worst = std::max({worst, (i + 1) / n - x, x - i / n});
    }
    return worst;
}
std::vector<std::string> HaltonSpec::validate() const {
    std::vector<std::string> problems;
    if (base < 2 || base > 1024)
        problems.push_back("halton base out of range 2..1024");
    else if (!isPrime(base))
        problems.push_back("halton base should be prime");
    if (start < 1) problems.push_back("halton start must be >= 1");
    if (stride < 1) problems.push_back("halton stride must be >= 1");
    if (!finite(phase)) problems.push_back("halton phase must be finite");
    checkUnit(problems, "halton lo", lo);
    checkUnit(problems, "halton hi", hi);
    if (finite(lo) && finite(hi) && lo > hi)
        problems.push_back("halton lo must not exceed hi");
    return problems;
}
HaltonPlan planHalton(const std::vector<FixtureId>& fixtures,
                      const std::string& attribute,
                      const HaltonSpec& spec) {
    HaltonPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty() || spec.base < 2) return plan;
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    if (ids.empty()) return plan;
    std::vector<double> sequence = haltonSequence(
        ids.size(), spec.base, std::max<std::uint64_t>(1, spec.start),
        std::max<std::uint64_t>(1, spec.stride));
    double lo = prog2::clamp01(spec.lo), hi = prog2::clamp01(spec.hi);
    if (lo > hi) std::swap(lo, hi);
    plan.samples.resize(ids.size());
    double sum = 0.0;
    plan.minSample = 1.0;
    plan.maxSample = 0.0;
    for (std::size_t i = 0; i < ids.size(); ++i) {
        std::size_t src = spec.reverse ? ids.size() - 1 - i : i;
        double sample = fract(sequence[src] + spec.phase);
        plan.samples[i] = sample;
        plan.values[ids[i]][attr] = prog2::clamp01(lerp(lo, hi, sample));
        sum += sample;
        plan.minSample = std::min(plan.minSample, sample);
        plan.maxSample = std::max(plan.maxSample, sample);
    }
    plan.mean = sum / static_cast<double>(ids.size());
    plan.discrepancy = starDiscrepancy(plan.samples);
    return plan;
}
HaltonPairPlan planHaltonPair(const std::vector<FixtureId>& fixtures,
                              const std::string& attributeA,
                              const std::string& attributeB,
                              const HaltonSpec& spec) {
    HaltonPairPlan plan;
    std::string attrA = prog2::normalizeAttr(attributeA);
    std::string attrB = prog2::normalizeAttr(attributeB);
    if (attrA.empty() || attrB.empty() || attrA == attrB || spec.base < 2)
        return plan;
    HaltonSpec specB = spec;
    specB.base = nextPrime(spec.base);
    plan.secondBase = specB.base;
    HaltonPlan a = planHalton(fixtures, attrA, spec);
    HaltonPlan b = planHalton(fixtures, attrB, specB);
    plan.values = a.values;
    for (const auto& [fixture, attrs] : b.values)
        for (const auto& [name, value] : attrs)
            plan.values[fixture][name] = value;
    plan.points.resize(a.samples.size());
    for (std::size_t i = 0; i < a.samples.size(); ++i)
        plan.points[i] = {a.samples[i], b.samples[i]};
    plan.discrepancyA = a.discrepancy;
    plan.discrepancyB = b.discrepancy;
    return plan;
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog22Desk::desk() {
    return prog21.prog20.prog19.prog18.prog17.prog16.prog15.prog14.prog13
        .prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
const prog2::ProgrammerDesk& Prog22Desk::desk() const {
    return prog21.prog20.prog19.prog18.prog17.prog16.prog15.prog14.prog13
        .prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
void Prog22Desk::journal(const std::string& kind, const std::string& label,
                         std::size_t applied, std::size_t skipped, bool ok) {
    prog21.prog20.prog19.prog18.prog17.prog16.prog15.prog14.prog13.prog12
        .prog11.prog10.prog9.prog8.prog7.prog6.prog5.journal.record(
            kind, label, "", applied, skipped, ok);
}
EditReport22 Prog22Desk::writePlan(const ValueMap& plan,
                                   prog14::ProvenanceSource source,
                                   const std::string& label, bool merge) {
    EditReport22 report;
    report.blind = desk().blind();
    if (plan.empty()) {
        report.skippedOther = 1;
        return report;
    }
    return fromReport14(
        prog21.prog20.prog19.prog18.prog17.prog16.prog15.prog14.applyValues(
            plan, merge, source, label));
}
std::vector<FixtureId> Prog22Desk::selectionIds() const {
    return desk().activeProgrammer().selection().ids();
}
ValueMap Prog22Desk::activeValues() const {
    return desk().activeProgrammer().activeValues();
}
EditReport22 Prog22Desk::setAttribute(const std::string& attribute,
                                      double value, double fade,
                                      double delay) {
    return fromReport21(prog21.setAttribute(attribute, value, fade, delay));
}
EditReport22 Prog22Desk::applyValues(const ValueMap& values, bool merge) {
    return fromReport21(prog21.applyValues(values, merge));
}

VoronoiPlan Prog22Desk::previewVoronoi(const std::string& attribute,
                                       int layoutId) const {
    const VoronoiLayout* layout = layouts.find(layoutId);
    if (layout == nullptr) return {};
    return planVoronoi(selectionIds(), attribute, *layout, voronoi);
}
EditReport22 Prog22Desk::applyVoronoiSelection(const std::string& attribute,
                                               int layoutId) {
    VoronoiPlan plan = previewVoronoi(attribute, layoutId);
    EditReport22 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "voronoi " + prog2::normalizeAttr(attribute));
    journal("voronoi", "voronoi " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

AutomatonPlan Prog22Desk::previewAutomaton(
    const std::string& attribute) const {
    return planAutomaton(selectionIds(), attribute, activeValues(),
                         automaton);
}
EditReport22 Prog22Desk::applyAutomatonSelection(
    const std::string& attribute) {
    AutomatonPlan plan = previewAutomaton(attribute);
    EditReport22 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "automaton " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("automaton", "automaton " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

KMeansPlan Prog22Desk::previewKMeans(const std::string& attribute) const {
    return planKMeans(selectionIds(), attribute, activeValues(), kmeans);
}
EditReport22 Prog22Desk::applyKMeansSelection(const std::string& attribute) {
    KMeansPlan plan = previewKMeans(attribute);
    EditReport22 report = writePlan(
        plan.values, prog14::ProvenanceSource::Relative,
        "kmeans " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("kmeans", "kmeans " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

HaarPlan Prog22Desk::previewHaar(const std::string& attribute) const {
    return planHaar(selectionIds(), attribute, activeValues(), haar);
}
EditReport22 Prog22Desk::applyHaarSelection(const std::string& attribute) {
    HaarPlan plan = previewHaar(attribute);
    EditReport22 report = writePlan(
        plan.values, prog14::ProvenanceSource::Relative,
        "haar " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("haar", "haar " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

HaltonPlan Prog22Desk::previewHalton(const std::string& attribute) const {
    return planHalton(selectionIds(), attribute, halton);
}
EditReport22 Prog22Desk::applyHaltonSelection(const std::string& attribute) {
    HaltonPlan plan = previewHalton(attribute);
    EditReport22 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "halton " + prog2::normalizeAttr(attribute));
    journal("halton", "halton " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}
HaltonPairPlan Prog22Desk::previewHaltonPair(
    const std::string& attributeA, const std::string& attributeB) const {
    return planHaltonPair(selectionIds(), attributeA, attributeB, halton);
}
EditReport22 Prog22Desk::applyHaltonPairSelection(
    const std::string& attributeA, const std::string& attributeB) {
    HaltonPairPlan plan = previewHaltonPair(attributeA, attributeB);
    EditReport22 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "halton pair " + prog2::normalizeAttr(attributeA) + "/" +
            prog2::normalizeAttr(attributeB));
    journal("halton", "halton pair", report.applied, report.skipped(),
            report.applied > 0);
    return report;
}

std::vector<std::string> Prog22Desk::validateAll(
    double loopDuration) const {
    std::vector<std::string> problems = prog21.validateAll(loopDuration);
    for (const std::string& p : layouts.validate())
        problems.push_back("voronoi: " + p);
    for (const std::string& p : voronoi.validate()) problems.push_back(p);
    for (const std::string& p : automaton.validate()) problems.push_back(p);
    for (const std::string& p : kmeans.validate()) problems.push_back(p);
    for (const std::string& p : haar.validate()) problems.push_back(p);
    for (const std::string& p : halton.validate()) problems.push_back(p);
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

std::string Prog22Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(22);
    root.object["prog21"] = Json::makeString(prog21.toJson());

    Json layoutsJson = Json::makeArray();
    for (const VoronoiLayout& layout : layouts.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(layout.id);
        j.object["name"] = Json::makeString(layout.name);
        Json seeds = Json::makeArray();
        for (const VoronoiSeed& seed : layout.seeds) {
            Json s = Json::makeObject();
            s.object["x"] = Json::makeNumber(seed.x);
            s.object["y"] = Json::makeNumber(seed.y);
            s.object["level"] = Json::makeNumber(seed.level);
            s.object["weight"] = Json::makeNumber(seed.weight);
            seeds.array.push_back(std::move(s));
        }
        j.object["seeds"] = std::move(seeds);
        j.object["locked"] = Json::makeBool(layout.locked);
        j.object["notes"] = Json::makeString(layout.notes);
        layoutsJson.array.push_back(std::move(j));
    }
    root.object["layouts"] = std::move(layoutsJson);

    Json voronoiJson = Json::makeObject();
    voronoiJson.object["columns"] = Json::makeNumber(voronoi.columns);
    voronoiJson.object["metric"] =
        Json::makeString(distanceMetricName(voronoi.metric));
    voronoiJson.object["falloff"] = Json::makeNumber(voronoi.falloff);
    voronoiJson.object["background"] = Json::makeNumber(voronoi.background);
    voronoiJson.object["borderWidth"] =
        Json::makeNumber(voronoi.borderWidth);
    voronoiJson.object["borderLevel"] =
        Json::makeNumber(voronoi.borderLevel);
    root.object["voronoi"] = std::move(voronoiJson);

    Json automatonJson = Json::makeObject();
    automatonJson.object["mode"] =
        Json::makeString(automatonModeName(automaton.mode));
    automatonJson.object["rule"] = Json::makeNumber(automaton.rule);
    automatonJson.object["birthMask"] =
        Json::makeNumber(automaton.birthMask);
    automatonJson.object["surviveMask"] =
        Json::makeNumber(automaton.surviveMask);
    automatonJson.object["columns"] = Json::makeNumber(automaton.columns);
    automatonJson.object["generations"] =
        Json::makeNumber(automaton.generations);
    automatonJson.object["wrap"] = Json::makeBool(automaton.wrap);
    automatonJson.object["seed"] =
        Json::makeString(automatonSeedName(automaton.seed));
    automatonJson.object["threshold"] =
        Json::makeNumber(automaton.threshold);
    automatonJson.object["onLevel"] = Json::makeNumber(automaton.onLevel);
    automatonJson.object["offLevel"] = Json::makeNumber(automaton.offLevel);
    root.object["automaton"] = std::move(automatonJson);

    Json kmeansJson = Json::makeObject();
    kmeansJson.object["k"] = Json::makeNumber(kmeans.k);
    kmeansJson.object["init"] =
        Json::makeString(kMeansInitName(kmeans.init));
    // Seed as a string so every uint64 survives the round-trip.
    kmeansJson.object["seed"] =
        Json::makeString(std::to_string(kmeans.seed));
    kmeansJson.object["maxIterations"] =
        Json::makeNumber(kmeans.maxIterations);
    kmeansJson.object["output"] =
        Json::makeString(kMeansOutputName(kmeans.output));
    kmeansJson.object["lo"] = Json::makeNumber(kmeans.lo);
    kmeansJson.object["hi"] = Json::makeNumber(kmeans.hi);
    kmeansJson.object["amount"] = Json::makeNumber(kmeans.amount);
    root.object["kmeans"] = std::move(kmeansJson);

    Json haarJson = Json::makeObject();
    haarJson.object["levels"] = Json::makeNumber(haar.levels);
    haarJson.object["mode"] = Json::makeString(haarModeName(haar.mode));
    haarJson.object["thresholdKind"] =
        Json::makeString(thresholdKindName(haar.thresholdKind));
    haarJson.object["threshold"] = Json::makeNumber(haar.threshold);
    haarJson.object["amount"] = Json::makeNumber(haar.amount);
    root.object["haar"] = std::move(haarJson);

    Json haltonJson = Json::makeObject();
    haltonJson.object["base"] = Json::makeNumber(halton.base);
    haltonJson.object["start"] =
        Json::makeString(std::to_string(halton.start));
    haltonJson.object["stride"] =
        Json::makeString(std::to_string(halton.stride));
    haltonJson.object["phase"] = Json::makeNumber(halton.phase);
    haltonJson.object["lo"] = Json::makeNumber(halton.lo);
    haltonJson.object["hi"] = Json::makeNumber(halton.hi);
    haltonJson.object["reverse"] = Json::makeBool(halton.reverse);
    root.object["halton"] = std::move(haltonJson);

    std::string out;
    dumpJsonInto(root, out);
    return out;
}

bool Prog22Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog22: malformed JSON");
    const Json* prog21Json = root->find("prog21");
    if (prog21Json == nullptr || prog21Json->type != Json::Type::String)
        return fail("prog22: missing prog21 document");

    // Build into a scratch desk first: malformed input (including
    // a malformed nested prog21 document) mutates nothing.
    Prog22Desk scratch;
    std::string nestedError;
    if (!scratch.prog21.fromJson(prog21Json->str, &nestedError))
        return fail("prog22: nested prog21 invalid: " + nestedError);
    auto readU64 = [](const Json* v, std::uint64_t fallback) {
        if (v == nullptr) return fallback;
        if (v->type == Json::Type::String) {
            char* tail = nullptr;
            unsigned long long parsed =
                std::strtoull(v->str.c_str(), &tail, 10);
            if (tail != v->str.c_str() && *tail == '\0')
                return static_cast<std::uint64_t>(parsed);
            return fallback;
        }
        double n = v->num(static_cast<double>(fallback));
        return n >= 1.0 ? static_cast<std::uint64_t>(n) : fallback;
    };

    std::map<int, VoronoiLayout> layoutMap;
    if (const Json* list = root->find("layouts");
        list && list->type == Json::Type::Array) {
        for (const Json& item : list->array) {
            VoronoiLayout layout;
            if (const Json* v = item.find("id"))
                layout.id = static_cast<int>(v->num());
            if (const Json* v = item.find("name")) layout.name = v->text();
            if (const Json* seeds = item.find("seeds");
                seeds && seeds->type == Json::Type::Array) {
                for (const Json& s : seeds->array) {
                    VoronoiSeed seed;
                    if (const Json* v = s.find("x")) seed.x = v->num(0.5);
                    if (const Json* v = s.find("y")) seed.y = v->num(0.5);
                    if (const Json* v = s.find("level"))
                        seed.level = v->num(1.0);
                    if (const Json* v = s.find("weight"))
                        seed.weight = v->num(1.0);
                    layout.seeds.push_back(seed);
                }
            }
            if (const Json* v = item.find("locked"))
                layout.locked = v->flag();
            if (const Json* v = item.find("notes")) layout.notes = v->text();
            if (layout.id > 0) layoutMap[layout.id] = std::move(layout);
        }
    }
    scratch.layouts.setAll(std::move(layoutMap));
    if (const Json* j = root->find("voronoi");
        j && j->type == Json::Type::Object) {
        VoronoiSpec spec;
        if (const Json* v = j->find("columns"))
            spec.columns =
                std::min(1024, std::max(1, static_cast<int>(v->num(4.0))));
        if (const Json* v = j->find("metric"))
            if (auto parsed = distanceMetricFromName(v->text()))
                spec.metric = *parsed;
        if (const Json* v = j->find("falloff"))
            spec.falloff = clampRange(v->num(), 0.0, 100.0);
        if (const Json* v = j->find("background"))
            spec.background = prog2::clamp01(v->num());
        if (const Json* v = j->find("borderWidth"))
            spec.borderWidth = clampRange(v->num(), 0.0, 2.0);
        if (const Json* v = j->find("borderLevel"))
            spec.borderLevel = prog2::clamp01(v->num());
        scratch.voronoi = spec;
    }
    if (const Json* j = root->find("automaton");
        j && j->type == Json::Type::Object) {
        AutomatonSpec spec;
        if (const Json* v = j->find("mode"))
            if (auto parsed = automatonModeFromName(v->text()))
                spec.mode = *parsed;
        if (const Json* v = j->find("rule"))
            spec.rule = std::min(255, std::max(0, static_cast<int>(v->num(30.0))));
        if (const Json* v = j->find("birthMask"))
            spec.birthMask =
                std::min(0x1ff, std::max(0, static_cast<int>(v->num(8.0))));
        if (const Json* v = j->find("surviveMask"))
            spec.surviveMask =
                std::min(0x1ff, std::max(0, static_cast<int>(v->num(12.0))));
        if (const Json* v = j->find("columns"))
            spec.columns =
                std::min(1024, std::max(1, static_cast<int>(v->num(8.0))));
        if (const Json* v = j->find("generations"))
            spec.generations =
                std::min(256, std::max(0, static_cast<int>(v->num(1.0))));
        if (const Json* v = j->find("wrap")) spec.wrap = v->flag(true);
        if (const Json* v = j->find("seed"))
            if (auto parsed = automatonSeedFromName(v->text()))
                spec.seed = *parsed;
        if (const Json* v = j->find("threshold"))
            spec.threshold = prog2::clamp01(v->num(0.5));
        if (const Json* v = j->find("onLevel"))
            spec.onLevel = prog2::clamp01(v->num(1.0));
        if (const Json* v = j->find("offLevel"))
            spec.offLevel = prog2::clamp01(v->num());
        scratch.automaton = spec;
    }
    if (const Json* j = root->find("kmeans");
        j && j->type == Json::Type::Object) {
        KMeansSpec spec;
        if (const Json* v = j->find("k"))
            spec.k = std::min(32, std::max(1, static_cast<int>(v->num(4.0))));
        if (const Json* v = j->find("init"))
            if (auto parsed = kMeansInitFromName(v->text()))
                spec.init = *parsed;
        spec.seed = readU64(j->find("seed"), 1);
        if (const Json* v = j->find("maxIterations"))
            spec.maxIterations = std::min(
                500, std::max(1, static_cast<int>(v->num(100.0))));
        if (const Json* v = j->find("output"))
            if (auto parsed = kMeansOutputFromName(v->text()))
                spec.output = *parsed;
        if (const Json* v = j->find("lo")) spec.lo = prog2::clamp01(v->num());
        if (const Json* v = j->find("hi"))
            spec.hi = prog2::clamp01(v->num(1.0));
        if (spec.lo > spec.hi) std::swap(spec.lo, spec.hi);
        if (const Json* v = j->find("amount"))
            spec.amount = prog2::clamp01(v->num(1.0));
        scratch.kmeans = spec;
    }
    if (const Json* j = root->find("haar");
        j && j->type == Json::Type::Object) {
        HaarSpec spec;
        if (const Json* v = j->find("levels"))
            spec.levels =
                std::min(20, std::max(0, static_cast<int>(v->num())));
        if (const Json* v = j->find("mode"))
            if (auto parsed = haarModeFromName(v->text())) spec.mode = *parsed;
        if (const Json* v = j->find("thresholdKind"))
            if (auto parsed = thresholdKindFromName(v->text()))
                spec.thresholdKind = *parsed;
        if (const Json* v = j->find("threshold"))
            spec.threshold = clampRange(v->num(0.05), 0.0, 2.0);
        if (const Json* v = j->find("amount"))
            spec.amount = prog2::clamp01(v->num(1.0));
        scratch.haar = spec;
    }
    if (const Json* j = root->find("halton");
        j && j->type == Json::Type::Object) {
        HaltonSpec spec;
        if (const Json* v = j->find("base"))
            spec.base =
                std::min(1024, std::max(2, static_cast<int>(v->num(2.0))));
        spec.start = std::max<std::uint64_t>(1, readU64(j->find("start"), 1));
        spec.stride =
            std::max<std::uint64_t>(1, readU64(j->find("stride"), 1));
        if (const Json* v = j->find("phase"))
            spec.phase = finite(v->num()) ? v->num() : 0.0;
        if (const Json* v = j->find("lo")) spec.lo = prog2::clamp01(v->num());
        if (const Json* v = j->find("hi"))
            spec.hi = prog2::clamp01(v->num(1.0));
        if (spec.lo > spec.hi) std::swap(spec.lo, spec.hi);
        if (const Json* v = j->find("reverse")) spec.reverse = v->flag();
        scratch.halton = spec;
    }

    *this = std::move(scratch);
    return true;
}

} // namespace lumen::prog22

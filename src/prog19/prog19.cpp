// LUMEN prog19 implementation. See include/lumen/prog19/prog19.hpp.
#include "lumen/prog19/prog19.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <numeric>

namespace lumen::prog19 {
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
std::vector<FixtureId> dedupFixtures(
    const std::vector<FixtureId>& fixtures) {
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
EditReport19 fromReport14(const prog14::EditReport14& r) {
    EditReport19 out;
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
EditReport19 fromReport18(const prog18::EditReport18& r) {
    EditReport19 out;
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

} // namespace

// ============================================================ gradient book
std::string gradientInterpName(GradientInterp i) {
    switch (i) {
        case GradientInterp::Linear: return "linear";
        case GradientInterp::Smooth: return "smooth";
        case GradientInterp::Step: return "step";
    }
    return "linear";
}
std::optional<GradientInterp> gradientInterpFromName(
    const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "linear") return GradientInterp::Linear;
    if (n == "smooth") return GradientInterp::Smooth;
    if (n == "step") return GradientInterp::Step;
    return std::nullopt;
}
std::string gradientWrapName(GradientWrap w) {
    switch (w) {
        case GradientWrap::Clamp: return "clamp";
        case GradientWrap::Repeat: return "repeat";
        case GradientWrap::Mirror: return "mirror";
    }
    return "clamp";
}
std::optional<GradientWrap> gradientWrapFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "clamp") return GradientWrap::Clamp;
    if (n == "repeat") return GradientWrap::Repeat;
    if (n == "mirror") return GradientWrap::Mirror;
    return std::nullopt;
}

namespace {
double wrapT(double t, GradientWrap wrap) {
    if (!finite(t)) return 0.0;
    switch (wrap) {
        case GradientWrap::Clamp:
            return prog2::clamp01(t);
        case GradientWrap::Repeat: {
            double f = t - std::floor(t);
            // Exact integers land on the ramp start, not the end.
            return f;
        }
        case GradientWrap::Mirror: {
            double m = std::fmod(std::abs(t), 2.0);
            return m <= 1.0 ? m : 2.0 - m;
        }
    }
    return prog2::clamp01(t);
}
double interpFactor(double u, GradientInterp interp) {
    u = prog2::clamp01(u);
    switch (interp) {
        case GradientInterp::Linear: return u;
        case GradientInterp::Smooth: return u * u * (3.0 - 2.0 * u);
        case GradientInterp::Step: return 0.0;  // hold left stop
    }
    return u;
}
} // namespace

Gradient sanitiseGradient(Gradient gradient) {
    gradient.name = trim(gradient.name);
    gradient.notes = trim(gradient.notes);
    for (GradientStop& stop : gradient.stops) {
        stop.position = prog2::clamp01(stop.position);
        stop.value = prog2::clamp01(stop.value);
        stop.red = prog2::clamp01(stop.red);
        stop.green = prog2::clamp01(stop.green);
        stop.blue = prog2::clamp01(stop.blue);
    }
    std::stable_sort(gradient.stops.begin(), gradient.stops.end(),
                     [](const GradientStop& a, const GradientStop& b) {
                         return a.position < b.position;
                     });
    std::vector<GradientStop> deduped;
    for (const GradientStop& stop : gradient.stops) {
        if (!deduped.empty() &&
            std::abs(deduped.back().position - stop.position) <= 1e-12)
            deduped.back() = stop;  // later stop wins the position
        else
            deduped.push_back(stop);
    }
    gradient.stops = std::move(deduped);
    return gradient;
}

std::vector<std::string> Gradient::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("gradient id must be > 0");
    if (trim(name).empty()) problems.push_back("gradient name is empty");
    if (stops.size() < 2)
        problems.push_back("gradient needs at least two stops");
    for (const GradientStop& stop : stops) {
        if (!finite(stop.position) || stop.position < 0.0 ||
            stop.position > 1.0)
            problems.push_back("gradient stop position out of range 0..1");
        for (double v : {stop.value, stop.red, stop.green, stop.blue})
            if (!finite(v) || v < 0.0 || v > 1.0)
                problems.push_back("gradient stop value out of range 0..1");
    }
    return problems;
}

GradientStop Gradient::sampleColour(double t) const {
    GradientStop out;
    if (stops.empty()) return out;
    double u = wrapT(t, wrap);
    out.position = u;
    if (stops.size() == 1 || u <= stops.front().position) {
        GradientStop s = stops.front();
        s.position = u;
        return s;
    }
    if (u >= stops.back().position) {
        GradientStop s = stops.back();
        s.position = u;
        return s;
    }
    for (std::size_t i = 1; i < stops.size(); ++i) {
        if (u <= stops[i].position) {
            const GradientStop& a = stops[i - 1];
            const GradientStop& b = stops[i];
            double span = b.position - a.position;
            double f = interpFactor(span > 0.0 ? (u - a.position) / span
                                               : 0.0,
                                    interp);
            out.value = a.value + (b.value - a.value) * f;
            out.red = a.red + (b.red - a.red) * f;
            out.green = a.green + (b.green - a.green) * f;
            out.blue = a.blue + (b.blue - a.blue) * f;
            return out;
        }
    }
    return out;
}
double Gradient::sample(double t) const { return sampleColour(t).value; }

bool GradientBook::prepare(Gradient& gradient, bool replace,
                           bool force) const {
    gradient = sanitiseGradient(std::move(gradient));
    if (!gradient.validate().empty()) return false;
    auto existing = gradients_.find(gradient.id);
    if (existing != gradients_.end()) {
        if (!replace) return false;
        if (existing->second.locked && !force) return false;
    }
    for (const auto& [id, other] : gradients_)
        if (id != gradient.id &&
            lower(other.name) == lower(gradient.name))
            return false;
    return true;
}
bool GradientBook::add(Gradient gradient, bool replace, bool force) {
    if (!prepare(gradient, replace, force)) return false;
    gradients_[gradient.id] = std::move(gradient);
    return true;
}
Gradient* GradientBook::findMut(int id) {
    auto it = gradients_.find(id);
    return it == gradients_.end() ? nullptr : &it->second;
}
const Gradient* GradientBook::find(int id) const {
    auto it = gradients_.find(id);
    return it == gradients_.end() ? nullptr : &it->second;
}
const Gradient* GradientBook::findByName(const std::string& name) const {
    std::string needle = lower(trim(name));
    for (const auto& [id, gradient] : gradients_)
        if (lower(gradient.name) == needle) return &gradient;
    return nullptr;
}
bool GradientBook::remove(int id, bool force) {
    const Gradient* gradient = find(id);
    if (gradient == nullptr || (gradient->locked && !force)) return false;
    gradients_.erase(id);
    return true;
}
bool GradientBook::rename(int id, std::string name) {
    Gradient* gradient = findMut(id);
    name = trim(name);
    if (gradient == nullptr || name.empty()) return false;
    for (const auto& [otherId, other] : gradients_)
        if (otherId != id && lower(other.name) == lower(name)) return false;
    gradient->name = std::move(name);
    return true;
}
bool GradientBook::duplicate(int id, int newId, std::string name) {
    const Gradient* source = find(id);
    if (source == nullptr) return false;
    Gradient copy = *source;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;
    return add(std::move(copy));
}
bool GradientBook::setLocked(int id, bool locked) {
    Gradient* gradient = findMut(id);
    if (gradient == nullptr) return false;
    gradient->locked = locked;
    return true;
}
bool GradientBook::addStop(int id, GradientStop stop, bool force) {
    Gradient* gradient = findMut(id);
    if (gradient == nullptr || (gradient->locked && !force)) return false;
    Gradient copy = *gradient;
    copy.stops.push_back(stop);
    copy = sanitiseGradient(std::move(copy));
    if (copy.stops.size() == gradient->stops.size())
        return false;  // position already occupied (later-wins merge)
    *gradient = std::move(copy);
    return true;
}
bool GradientBook::removeStop(int id, std::size_t index, bool force) {
    Gradient* gradient = findMut(id);
    if (gradient == nullptr || (gradient->locked && !force)) return false;
    if (index >= gradient->stops.size() || gradient->stops.size() <= 2)
        return false;
    gradient->stops.erase(gradient->stops.begin() +
                          static_cast<std::ptrdiff_t>(index));
    return true;
}
std::vector<Gradient> GradientBook::list() const {
    std::vector<Gradient> out;
    for (const auto& [id, gradient] : gradients_) out.push_back(gradient);
    return out;
}
std::vector<Gradient> GradientBook::search(const std::string& needle) const {
    std::vector<Gradient> out;
    for (const Gradient& gradient : list())
        if (containsText(gradient.name, needle) ||
            containsText(gradient.notes, needle))
            out.push_back(gradient);
    return out;
}
std::optional<int> GradientBook::nextFreeId(int from) const {
    return nextFree(gradients_, from);
}
std::size_t GradientBook::useStarterGradients(bool replace) {
    auto stop = [](double pos, double value, double r, double g, double b) {
        GradientStop s;
        s.position = pos;
        s.value = value;
        s.red = r;
        s.green = g;
        s.blue = b;
        return s;
    };
    std::vector<Gradient> starters;
    Gradient sunset;
    sunset.id = 1;
    sunset.name = "Sunset";
    sunset.stops = {stop(0.0, 1.0, 1.0, 0.55, 0.15),
                    stop(0.55, 0.7, 0.85, 0.25, 0.45),
                    stop(1.0, 0.35, 0.20, 0.15, 0.55)};
    starters.push_back(sunset);
    Gradient ocean;
    ocean.id = 2;
    ocean.name = "Ocean";
    ocean.interp = GradientInterp::Smooth;
    ocean.stops = {stop(0.0, 0.25, 0.05, 0.35, 0.65),
                   stop(0.5, 0.65, 0.05, 0.75, 0.80),
                   stop(1.0, 1.0, 0.55, 0.95, 0.90)};
    starters.push_back(ocean);
    Gradient ember;
    ember.id = 3;
    ember.name = "Ember dip";
    ember.stops = {stop(0.0, 0.9, 1.0, 0.45, 0.10),
                   stop(0.5, 0.15, 0.55, 0.10, 0.02),
                   stop(1.0, 0.9, 1.0, 0.60, 0.15)};
    starters.push_back(ember);
    Gradient plateau;
    plateau.id = 4;
    plateau.name = "Mono plateau";
    plateau.interp = GradientInterp::Step;
    plateau.stops = {stop(0.0, 0.25, 0.25, 0.25, 0.25),
                     stop(0.5, 0.75, 0.75, 0.75, 0.75),
                     stop(1.0, 1.0, 1.0, 1.0, 1.0)};
    starters.push_back(plateau);
    std::size_t added = 0;
    for (Gradient& gradient : starters)
        if (add(gradient, replace)) ++added;
    return added;
}
std::vector<std::string> GradientBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    for (const auto& [id, gradient] : gradients_) {
        for (const std::string& p : gradient.validate())
            problems.push_back("gradient " + std::to_string(id) + ": " + p);
        if (!names.insert(lower(gradient.name)).second)
            problems.push_back("duplicate gradient name: " + gradient.name);
    }
    return problems;
}
void GradientBook::setAll(std::map<int, Gradient> gradients) {
    gradients_.clear();
    for (auto& [id, gradient] : gradients) {
        gradient.id = id;
        gradient = sanitiseGradient(std::move(gradient));
        if (gradient.validate().empty())
            gradients_[id] = std::move(gradient);
    }
}

std::vector<std::string> GradientSpec::validate() const {
    std::vector<std::string> problems;
    if (!finite(phase)) problems.push_back("gradient phase not finite");
    if (!finite(cycles) || cycles <= 0.0 || cycles > 1024.0)
        problems.push_back("gradient cycles out of range (0, 1024]");
    return problems;
}
std::vector<double> gradientPositions(std::size_t count,
                                      const GradientSpec& spec) {
    std::vector<double> out;
    if (count == 0) return out;
    double phase = finite(spec.phase) ? spec.phase : 0.0;
    double cycles = clampRange(spec.cycles, 1e-9, 1024.0);
    for (std::size_t i = 0; i < count; ++i) {
        double u = count == 1
                       ? 0.5
                       : static_cast<double>(i) /
                             static_cast<double>(count - 1);
        if (spec.reverse) u = 1.0 - u;
        out.push_back(phase + cycles * u);
    }
    return out;
}
GradientPlan planGradient(const std::vector<FixtureId>& fixtures,
                          const std::string& attribute,
                          const Gradient& gradient,
                          const GradientSpec& spec) {
    GradientPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    if (attr.empty() || gradient.stops.size() < 2) return plan;
    std::vector<double> positions = gradientPositions(ids.size(), spec);
    for (std::size_t i = 0; i < ids.size(); ++i)
        plan.values[ids[i]][attr] = gradient.sample(positions[i]);
    return plan;
}
GradientPlan planGradientColour(const std::vector<FixtureId>& fixtures,
                                const Gradient& gradient,
                                const GradientSpec& spec,
                                const std::string& redAttr,
                                const std::string& greenAttr,
                                const std::string& blueAttr) {
    GradientPlan plan;
    std::string r = prog2::normalizeAttr(redAttr);
    std::string g = prog2::normalizeAttr(greenAttr);
    std::string b = prog2::normalizeAttr(blueAttr);
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    if (r.empty() || g.empty() || b.empty() || gradient.stops.size() < 2)
        return plan;
    std::vector<double> positions = gradientPositions(ids.size(), spec);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        GradientStop s = gradient.sampleColour(positions[i]);
        plan.values[ids[i]][r] = s.red;
        plan.values[ids[i]][g] = s.green;
        plan.values[ids[i]][b] = s.blue;
    }
    return plan;
}

// ============================================================ pattern masks
std::string patternKindName(PatternKind k) {
    switch (k) {
        case PatternKind::Euclidean: return "euclidean";
        case PatternKind::EveryN: return "every-n";
        case PatternKind::Blocks: return "blocks";
        case PatternKind::Checkerboard: return "checkerboard";
    }
    return "euclidean";
}
std::optional<PatternKind> patternKindFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "euclidean") return PatternKind::Euclidean;
    if (n == "every-n" || n == "everyn") return PatternKind::EveryN;
    if (n == "blocks") return PatternKind::Blocks;
    if (n == "checkerboard") return PatternKind::Checkerboard;
    return std::nullopt;
}
std::string patternApplyName(PatternApply a) {
    switch (a) {
        case PatternApply::Multiply: return "multiply";
        case PatternApply::Set: return "set";
        case PatternApply::Add: return "add";
    }
    return "multiply";
}
std::optional<PatternApply> patternApplyFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "multiply") return PatternApply::Multiply;
    if (n == "set") return PatternApply::Set;
    if (n == "add") return PatternApply::Add;
    return std::nullopt;
}
std::vector<std::string> PatternSpec::validate() const {
    std::vector<std::string> problems;
    if (steps < 1 || steps > 1024)
        problems.push_back("pattern steps out of range 1..1024");
    if (pulses < 0 || pulses > steps)
        problems.push_back("pattern pulses out of range 0..steps");
    if (every < 1) problems.push_back("pattern every must be >= 1");
    if (onRun < 0 || offRun < 0 || (onRun == 0 && offRun == 0))
        problems.push_back("pattern block runs invalid");
    if (columns < 1) problems.push_back("pattern columns must be >= 1");
    for (double level : {onLevel, offLevel, accentLevel})
        if (!finite(level) || level < 0.0 || level > 1.0)
            problems.push_back("pattern level out of range 0..1");
    if (accentEvery < 0)
        problems.push_back("pattern accentEvery must be >= 0");
    return problems;
}
namespace {
long long modPos(long long a, long long n) {
    long long r = a % n;
    return r < 0 ? r + n : r;
}
bool patternOnAt(std::size_t index, const PatternSpec& spec) {
    long long i = static_cast<long long>(index);
    switch (spec.kind) {
        case PatternKind::Euclidean: {
            long long steps = std::max(1, spec.steps);
            long long pulses = std::min<long long>(steps,
                                                   std::max(0, spec.pulses));
            long long pos = modPos(i - spec.offset, steps);
            return (pos + 1) * pulses / steps > pos * pulses / steps;
        }
        case PatternKind::EveryN: {
            long long every = std::max(1, spec.every);
            return modPos(i - spec.offset, every) == 0;
        }
        case PatternKind::Blocks: {
            long long on = std::max(0, spec.onRun);
            long long off = std::max(0, spec.offRun);
            long long period = on + off;
            if (period == 0) return false;
            return modPos(i - spec.offset, period) < on;
        }
        case PatternKind::Checkerboard: {
            long long cols = std::max(1, spec.columns);
            long long shifted = i - spec.offset;
            long long row = shifted >= 0 ? shifted / cols
                                         : -((-shifted + cols - 1) / cols);
            long long col = modPos(shifted, cols);
            return modPos(row + col, 2) == 0;
        }
    }
    return false;
}
} // namespace
std::vector<double> patternWeights(std::size_t count,
                                   const PatternSpec& spec) {
    std::vector<double> out;
    out.reserve(count);
    std::size_t onSeen = 0;
    for (std::size_t i = 0; i < count; ++i) {
        bool on = patternOnAt(i, spec);
        if (spec.invert) on = !on;
        double weight = on ? prog2::clamp01(spec.onLevel)
                           : prog2::clamp01(spec.offLevel);
        if (on) {
            ++onSeen;
            if (spec.accentEvery >= 1 &&
                onSeen % static_cast<std::size_t>(spec.accentEvery) == 0)
                weight = prog2::clamp01(spec.accentLevel);
        }
        out.push_back(weight);
    }
    return out;
}
PatternPlan planPattern(const std::vector<FixtureId>& fixtures,
                        const std::string& attribute,
                        const PatternSpec& spec, PatternApply apply,
                        const ValueMap& current) {
    PatternPlan plan;
    std::string attr = prog2::normalizeAttr(attribute);
    std::vector<FixtureId> ids = dedupFixtures(fixtures);
    if (attr.empty()) return plan;
    std::vector<double> weights = patternWeights(ids.size(), spec);
    for (std::size_t i = 0; i < ids.size(); ++i) {
        if (apply == PatternApply::Set) {
            plan.values[ids[i]][attr] = weights[i];
            continue;
        }
        std::optional<double> cur = valueAt(current, ids[i], attr);
        if (!cur) {
            plan.missing.push_back(ids[i]);
            continue;
        }
        plan.values[ids[i]][attr] =
            apply == PatternApply::Multiply
                ? prog2::clamp01(*cur * weights[i])
                : prog2::clamp01(*cur + weights[i] -
                                 prog2::clamp01(spec.offLevel));
    }
    return plan;
}

// ============================================================= power budget
std::vector<std::string> PowerEntry::validate() const {
    std::vector<std::string> problems;
    if (!prog2::validFixture(fixture))
        problems.push_back("power fixture invalid");
    if (!finite(ratedWatts) || ratedWatts <= 0.0)
        problems.push_back("power ratedWatts must be > 0");
    if (!finite(idleWatts) || idleWatts < 0.0 ||
        (finite(ratedWatts) && idleWatts > ratedWatts))
        problems.push_back("power idleWatts out of range 0..rated");
    return problems;
}
double powerLevel(const ValueMap& values, FixtureId fixture) {
    if (std::optional<double> dimmer = valueAt(values, fixture, "dimmer"))
        return *dimmer;
    double best = 0.0;
    for (const char* attr : {"red", "green", "blue", "white"})
        if (std::optional<double> v = valueAt(values, fixture, attr))
            best = std::max(best, *v);
    return best;
}
bool PowerBook::set(PowerEntry entry, bool replace) {
    if (!entry.validate().empty()) return false;
    if (!replace && entries_.count(entry.fixture)) return false;
    entries_[entry.fixture] = entry;
    return true;
}
bool PowerBook::remove(FixtureId fixture) {
    return entries_.erase(fixture) > 0;
}
std::size_t PowerBook::setRange(const std::vector<FixtureId>& fixtures,
                                double ratedWatts, double idleWatts,
                                int priority) {
    std::size_t done = 0;
    for (FixtureId fixture : dedupFixtures(fixtures)) {
        PowerEntry entry;
        entry.fixture = fixture;
        entry.ratedWatts = ratedWatts;
        entry.idleWatts = idleWatts;
        entry.priority = priority;
        if (set(entry)) ++done;
    }
    return done;
}
const PowerEntry* PowerBook::find(FixtureId fixture) const {
    auto it = entries_.find(fixture);
    return it == entries_.end() ? nullptr : &it->second;
}
std::vector<PowerEntry> PowerBook::list() const {
    std::vector<PowerEntry> out;
    for (const auto& [fixture, entry] : entries_) out.push_back(entry);
    return out;
}
std::optional<double> PowerBook::estimate(FixtureId fixture,
                                          double level) const {
    const PowerEntry* entry = find(fixture);
    if (entry == nullptr) return std::nullopt;
    return entry->idleWatts +
           prog2::clamp01(level) * (entry->ratedWatts - entry->idleWatts);
}
PowerAudit PowerBook::audit(const ValueMap& values,
                            double budgetWatts) const {
    PowerAudit out;
    out.budgetWatts = finite(budgetWatts) ? std::max(0.0, budgetWatts) : 0.0;
    // Every known fixture draws at least idle, values or not;
    // fixtures in the map without an entry are reported unknown.
    for (const auto& [fixture, entry] : entries_) {
        out.estimatedWatts +=
            *estimate(fixture, powerLevel(values, fixture));
        out.idleWatts += entry.idleWatts;
        out.ratedWatts += entry.ratedWatts;
        ++out.known;
    }
    for (const auto& [fixture, attrs] : values)
        if (prog2::validFixture(fixture) && !entries_.count(fixture) &&
            !attrs.empty())
            out.unknown.push_back(fixture);
    return out;
}
std::vector<std::string> PowerBook::validate() const {
    std::vector<std::string> problems;
    for (const auto& [fixture, entry] : entries_)
        for (const std::string& p : entry.validate())
            problems.push_back("power " + std::to_string(fixture) + ": " + p);
    return problems;
}
void PowerBook::setAll(std::map<FixtureId, PowerEntry> entries) {
    entries_.clear();
    for (auto& [fixture, entry] : entries) {
        entry.fixture = fixture;
        if (entry.validate().empty()) entries_[fixture] = entry;
    }
}
std::string powerFitName(PowerFit f) {
    return f == PowerFit::Proportional ? "proportional"
                                       : "shed-by-priority";
}
std::optional<PowerFit> powerFitFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "proportional") return PowerFit::Proportional;
    if (n == "shed-by-priority" || n == "shed") return PowerFit::ShedByPriority;
    return std::nullopt;
}
namespace {
struct PowerRow {
    FixtureId fixture;
    double level;
    double idle;
    double span;  // rated - idle
    int priority;
};
} // namespace
PowerPlan planPowerFit(const ValueMap& current, const PowerBook& book,
                       double budgetWatts, PowerFit fit) {
    PowerPlan plan;
    double budget = finite(budgetWatts) ? std::max(0.0, budgetWatts) : 0.0;
    PowerAudit audit = book.audit(current, budget);
    plan.beforeWatts = audit.estimatedWatts;
    plan.afterWatts = audit.estimatedWatts;
    plan.unknown = audit.unknown;
    if (budget <= 0.0 || !audit.overBudget()) {
        plan.feasible = budget > 0.0 && !audit.overBudget();
        return plan;
    }
    std::vector<PowerRow> rows;
    for (const PowerEntry& entry : book.list())
        rows.push_back({entry.fixture, powerLevel(current, entry.fixture),
                        entry.idleWatts,
                        entry.ratedWatts - entry.idleWatts, entry.priority});
    std::map<FixtureId, double> newLevel;
    for (const PowerRow& row : rows) newLevel[row.fixture] = row.level;
    auto totalWatts = [&]() {
        double total = 0.0;
        for (const PowerRow& row : rows)
            total += row.idle + newLevel[row.fixture] * row.span;
        return total;
    };
    if (fit == PowerFit::ShedByPriority) {
        std::vector<PowerRow> order = rows;
        std::sort(order.begin(), order.end(),
                  [](const PowerRow& a, const PowerRow& b) {
                      if (a.priority != b.priority)
                          return a.priority < b.priority;
                      return a.level * a.span > b.level * b.span;
                  });
        for (const PowerRow& row : order) {
            double total = totalWatts();
            if (total <= budget) break;
            if (newLevel[row.fixture] <= 0.0) continue;
            // Shed fully while still over budget afterwards, or
            // while a higher-priority fixture is lit (dimming it
            // to save a lower-priority one would invert the
            // priority order). Otherwise stop shedding and let
            // the proportional trim land exactly on budget.
            bool higherLit = false;
            for (const PowerRow& other : rows)
                if (other.priority > row.priority &&
                    newLevel[other.fixture] > 0.0)
                    higherLit = true;
            if (total - newLevel[row.fixture] * row.span > budget ||
                higherLit) {
                newLevel[row.fixture] = 0.0;
                plan.shed.push_back(row.fixture);
            } else {
                break;
            }
        }
    }
    if (totalWatts() > budget) {
        // Proportional trim of whatever still burns above idle.
        double idleTotal = 0.0, variable = 0.0;
        for (const PowerRow& row : rows) {
            idleTotal += row.idle;
            variable += newLevel[row.fixture] * row.span;
        }
        if (variable > 0.0) {
            double factor =
                clampRange((budget - idleTotal) / variable, 0.0, 1.0);
            for (const PowerRow& row : rows)
                newLevel[row.fixture] *= factor;
        }
    }
    for (const PowerRow& row : rows)
        if (std::abs(newLevel[row.fixture] - row.level) > 1e-12)
            plan.values[row.fixture]["dimmer"] =
                prog2::clamp01(newLevel[row.fixture]);
    plan.afterWatts = totalWatts();
    plan.feasible = plan.afterWatts <= budget + 1e-9;
    return plan;
}

// ========================================================= attribute combine
std::string combineOpName(CombineOp op) {
    switch (op) {
        case CombineOp::Add: return "add";
        case CombineOp::Subtract: return "subtract";
        case CombineOp::Multiply: return "multiply";
        case CombineOp::Screen: return "screen";
        case CombineOp::Overlay: return "overlay";
        case CombineOp::Min: return "min";
        case CombineOp::Max: return "max";
        case CombineOp::Average: return "average";
        case CombineOp::Difference: return "difference";
    }
    return "multiply";
}
std::optional<CombineOp> combineOpFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (CombineOp op :
         {CombineOp::Add, CombineOp::Subtract, CombineOp::Multiply,
          CombineOp::Screen, CombineOp::Overlay, CombineOp::Min,
          CombineOp::Max, CombineOp::Average, CombineOp::Difference})
        if (combineOpName(op) == n) return op;
    return std::nullopt;
}
double combineValues(CombineOp op, double a, double b) {
    a = prog2::clamp01(a);
    b = prog2::clamp01(b);
    double result = 0.0;
    switch (op) {
        case CombineOp::Add: result = a + b; break;
        case CombineOp::Subtract: result = a - b; break;
        case CombineOp::Multiply: result = a * b; break;
        case CombineOp::Screen: result = 1.0 - (1.0 - a) * (1.0 - b); break;
        case CombineOp::Overlay:
            result = a < 0.5 ? 2.0 * a * b
                             : 1.0 - 2.0 * (1.0 - a) * (1.0 - b);
            break;
        case CombineOp::Min: result = std::min(a, b); break;
        case CombineOp::Max: result = std::max(a, b); break;
        case CombineOp::Average: result = 0.5 * (a + b); break;
        case CombineOp::Difference: result = std::abs(a - b); break;
    }
    return prog2::clamp01(result);
}
std::string missingSideName(MissingSide m) {
    switch (m) {
        case MissingSide::Skip: return "skip";
        case MissingSide::UseZero: return "use-zero";
        case MissingSide::UseOne: return "use-one";
        case MissingSide::UseOther: return "use-other";
    }
    return "skip";
}
std::optional<MissingSide> missingSideFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (MissingSide m : {MissingSide::Skip, MissingSide::UseZero,
                          MissingSide::UseOne, MissingSide::UseOther})
        if (missingSideName(m) == n) return m;
    return std::nullopt;
}
std::vector<std::string> CombineSpec::validate() const {
    std::vector<std::string> problems;
    if (prog2::normalizeAttr(attrA).empty())
        problems.push_back("combine attrA is empty");
    if (prog2::normalizeAttr(attrB).empty())
        problems.push_back("combine attrB is empty");
    if (prog2::normalizeAttr(target).empty())
        problems.push_back("combine target is empty");
    if (!finite(mix) || mix < 0.0 || mix > 1.0)
        problems.push_back("combine mix out of range 0..1");
    return problems;
}
CombinePlan planCombine(const std::vector<FixtureId>& fixtures,
                        const ValueMap& current, const CombineSpec& spec) {
    CombinePlan plan;
    std::string a = prog2::normalizeAttr(spec.attrA);
    std::string b = prog2::normalizeAttr(spec.attrB);
    std::string target = prog2::normalizeAttr(spec.target);
    if (a.empty() || b.empty() || target.empty()) return plan;
    double mix = prog2::clamp01(spec.mix);
    for (FixtureId fixture : dedupFixtures(fixtures)) {
        std::optional<double> va = valueAt(current, fixture, a);
        std::optional<double> vb = valueAt(current, fixture, b);
        if (!va || !vb) {
            switch (spec.missing) {
                case MissingSide::Skip:
                    plan.skipped.push_back(fixture);
                    continue;
                case MissingSide::UseZero:
                    if (!va) va = 0.0;
                    if (!vb) vb = 0.0;
                    break;
                case MissingSide::UseOne:
                    if (!va) va = 1.0;
                    if (!vb) vb = 1.0;
                    break;
                case MissingSide::UseOther:
                    if (!va && !vb) {
                        plan.skipped.push_back(fixture);
                        continue;
                    }
                    if (!va) va = vb;
                    if (!vb) vb = va;
                    break;
            }
        }
        double result = combineValues(spec.op, *va, *vb);
        if (mix < 1.0) {
            std::optional<double> base = valueAt(current, fixture, target);
            if (!base) {
                plan.skipped.push_back(fixture);
                continue;
            }
            result = prog2::clamp01(*base * (1.0 - mix) + result * mix);
        }
        plan.values[fixture][target] = result;
    }
    return plan;
}

// ======================================================== constraint solver
namespace {
struct PresentValues {
    std::vector<FixtureId> ids;
    std::vector<double> values;
    std::vector<FixtureId> missing;
};
PresentValues presentValues(const std::vector<FixtureId>& fixtures,
                            const std::string& attribute,
                            const ValueMap& current) {
    PresentValues out;
    std::string attr = prog2::normalizeAttr(attribute);
    for (FixtureId fixture : dedupFixtures(fixtures)) {
        std::optional<double> v =
            attr.empty() ? std::nullopt : valueAt(current, fixture, attr);
        if (v) {
            out.ids.push_back(fixture);
            out.values.push_back(*v);
        } else {
            out.missing.push_back(fixture);
        }
    }
    return out;
}
ConstraintPlan finishConstraint(const PresentValues& present,
                                const std::string& attribute,
                                std::vector<double> solved, bool feasible) {
    ConstraintPlan plan;
    plan.missing = present.missing;
    plan.beforeSum =
        std::accumulate(present.values.begin(), present.values.end(), 0.0);
    std::string attr = prog2::normalizeAttr(attribute);
    for (std::size_t i = 0; i < present.ids.size(); ++i) {
        double v = prog2::clamp01(solved[i]);
        plan.values[present.ids[i]][attr] = v;
        plan.afterSum += v;
    }
    plan.feasible = feasible && !present.ids.empty();
    return plan;
}
} // namespace

ConstraintPlan planCapRedistribute(const std::vector<FixtureId>& fixtures,
                                   const std::string& attribute,
                                   const ValueMap& current,
                                   double ceiling) {
    PresentValues present = presentValues(fixtures, attribute, current);
    double cap = prog2::clamp01(ceiling);
    std::vector<double> solved = present.values;
    double sum = std::accumulate(solved.begin(), solved.end(), 0.0);
    std::size_t n = solved.size();
    if (n == 0) return finishConstraint(present, attribute, solved, false);
    if (sum > static_cast<double>(n) * cap + 1e-12) {
        std::fill(solved.begin(), solved.end(), cap);
        return finishConstraint(present, attribute, solved, false);
    }
    // Water-fill: repeatedly cap the over-ceiling entries and
    // spread their excess evenly over the entries still below.
    for (int guard = 0; guard < 64; ++guard) {
        double excess = 0.0;
        std::size_t below = 0;
        for (double& v : solved) {
            if (v > cap) {
                excess += v - cap;
                v = cap;
            } else if (v < cap - 1e-15) {
                ++below;
            }
        }
        if (excess <= 1e-15) break;
        if (below == 0) break;  // cannot happen when feasible
        double share = excess / static_cast<double>(below);
        for (double& v : solved)
            if (v < cap - 1e-15) v += share;
    }
    return finishConstraint(present, attribute, solved, true);
}

ConstraintPlan planFloorRedistribute(const std::vector<FixtureId>& fixtures,
                                     const std::string& attribute,
                                     const ValueMap& current,
                                     double floor) {
    PresentValues present = presentValues(fixtures, attribute, current);
    double low = prog2::clamp01(floor);
    std::vector<double> solved = present.values;
    double sum = std::accumulate(solved.begin(), solved.end(), 0.0);
    std::size_t n = solved.size();
    if (n == 0) return finishConstraint(present, attribute, solved, false);
    if (sum < static_cast<double>(n) * low - 1e-12) {
        std::fill(solved.begin(), solved.end(), low);
        return finishConstraint(present, attribute, solved, false);
    }
    double need = 0.0, headroom = 0.0;
    for (double v : solved) {
        if (v < low) need += low - v;
        else headroom += v - low;
    }
    if (need > 1e-15 && headroom > 0.0) {
        double take = need / headroom;  // fraction of headroom taken
        for (double& v : solved)
            v = v < low ? low : v - (v - low) * take;
    }
    return finishConstraint(present, attribute, solved, true);
}

ConstraintPlan planTargetSum(const std::vector<FixtureId>& fixtures,
                             const std::string& attribute,
                             const ValueMap& current, double targetSum,
                             double cap) {
    PresentValues present = presentValues(fixtures, attribute, current);
    double ceiling = prog2::clamp01(cap);
    std::vector<double> solved = present.values;
    std::size_t n = solved.size();
    if (n == 0) return finishConstraint(present, attribute, solved, false);
    double maxSum = static_cast<double>(n) * ceiling;
    bool feasible = finite(targetSum) && targetSum >= 0.0 &&
                    targetSum <= maxSum + 1e-12;
    double target = clampRange(targetSum, 0.0, maxSum);
    double sum = std::accumulate(solved.begin(), solved.end(), 0.0);
    if (target <= 1e-15) {
        std::fill(solved.begin(), solved.end(), 0.0);
    } else if (sum <= 1e-15) {
        std::fill(solved.begin(), solved.end(),
                  std::min(ceiling, target / static_cast<double>(n)));
    } else {
        // Scale, freeze capped entries, rescale the rest.
        std::vector<bool> frozen(n, false);
        double remaining = target;
        for (int guard = 0; guard < 64; ++guard) {
            double freeSum = 0.0;
            std::size_t freeCount = 0;
            for (std::size_t i = 0; i < n; ++i)
                if (!frozen[i]) {
                    freeSum += present.values[i];
                    ++freeCount;
                }
            if (freeCount == 0) break;
            if (freeSum <= 1e-15) {
                double each =
                    std::min(ceiling, remaining /
                                          static_cast<double>(freeCount));
                for (std::size_t i = 0; i < n; ++i)
                    if (!frozen[i]) solved[i] = each;
                break;
            }
            double factor = remaining / freeSum;
            bool frozeAny = false;
            for (std::size_t i = 0; i < n; ++i) {
                if (frozen[i]) continue;
                double scaled = present.values[i] * factor;
                if (scaled > ceiling) {
                    solved[i] = ceiling;
                    frozen[i] = true;
                    remaining -= ceiling;
                    frozeAny = true;
                } else {
                    solved[i] = scaled;
                }
            }
            if (!frozeAny) break;
        }
    }
    ConstraintPlan plan = finishConstraint(present, attribute, solved,
                                           feasible);
    if (std::abs(plan.afterSum - target) > 1e-9) plan.feasible = false;
    return plan;
}

ConstraintPlan planTargetMean(const std::vector<FixtureId>& fixtures,
                              const std::string& attribute,
                              const ValueMap& current, double targetMean,
                              double cap) {
    PresentValues present = presentValues(fixtures, attribute, current);
    double targetSum =
        finite(targetMean)
            ? targetMean * static_cast<double>(present.ids.size())
            : -1.0;
    return planTargetSum(fixtures, attribute, current, targetSum, cap);
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog19Desk::desk() {
    return prog18.prog17.prog16.prog15.prog14.prog13.prog12.prog11.prog10
        .prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
const prog2::ProgrammerDesk& Prog19Desk::desk() const {
    return prog18.prog17.prog16.prog15.prog14.prog13.prog12.prog11.prog10
        .prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
void Prog19Desk::journal(const std::string& kind,
                         const std::string& label, std::size_t applied,
                         std::size_t skipped, bool ok) {
    prog18.prog17.prog16.prog15.prog14.prog13.prog12.prog11.prog10.prog9
        .prog8.prog7.prog6.prog5.journal.record(kind, label, "", applied,
                                                skipped, ok);
}
EditReport19 Prog19Desk::writePlan(const ValueMap& plan,
                                   prog14::ProvenanceSource source,
                                   const std::string& label, bool merge) {
    EditReport19 report;
    report.blind = desk().blind();
    if (plan.empty()) {
        report.skippedOther = 1;
        return report;
    }
    return fromReport14(prog18.prog17.prog16.prog15.prog14.applyValues(
        plan, merge, source, label));
}
std::vector<FixtureId> Prog19Desk::selectionIds() const {
    return desk().activeProgrammer().selection().ids();
}
ValueMap Prog19Desk::activeValues() const {
    return desk().activeProgrammer().activeValues();
}
EditReport19 Prog19Desk::setAttribute(const std::string& attribute,
                                      double value, double fade,
                                      double delay) {
    return fromReport18(
        prog18.setAttribute(attribute, value, fade, delay));
}
EditReport19 Prog19Desk::applyValues(const ValueMap& values, bool merge) {
    return fromReport18(prog18.applyValues(values, merge));
}

GradientPlan Prog19Desk::previewGradient(const std::string& attribute,
                                         int gradientId) const {
    const Gradient* gradient = gradients.find(gradientId);
    if (gradient == nullptr) return {};
    return planGradient(selectionIds(), attribute, *gradient,
                        gradientSpec);
}
EditReport19 Prog19Desk::applyGradientSelection(
    const std::string& attribute, int gradientId) {
    GradientPlan plan = previewGradient(attribute, gradientId);
    EditReport19 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "gradient " + prog2::normalizeAttr(attribute));
    journal("gradient",
            "gradient " + prog2::normalizeAttr(attribute), report.applied,
            report.skipped(), report.applied > 0);
    return report;
}
EditReport19 Prog19Desk::applyGradientColourSelection(int gradientId) {
    const Gradient* gradient = gradients.find(gradientId);
    GradientPlan plan =
        gradient == nullptr
            ? GradientPlan{}
            : planGradientColour(selectionIds(), *gradient, gradientSpec);
    EditReport19 report = writePlan(plan.values,
                                    prog14::ProvenanceSource::Effect,
                                    "gradient colour");
    journal("gradient", "gradient colour", report.applied,
            report.skipped(), report.applied > 0);
    return report;
}

std::vector<double> Prog19Desk::previewPattern() const {
    return patternWeights(selectionIds().size(), pattern);
}
EditReport19 Prog19Desk::applyPatternSelection(
    const std::string& attribute, PatternApply apply) {
    PatternPlan plan = planPattern(selectionIds(), attribute, pattern,
                                   apply, activeValues());
    EditReport19 report = writePlan(
        plan.values, prog14::ProvenanceSource::Effect,
        "pattern " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size();
    journal("pattern",
            "pattern " + patternKindName(pattern.kind) + " " +
                prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

PowerAudit Prog19Desk::powerAudit() const {
    return power.audit(activeValues(), powerBudgetWatts);
}
PowerPlan Prog19Desk::previewPowerFit(PowerFit fit) const {
    return planPowerFit(activeValues(), power, powerBudgetWatts, fit);
}
EditReport19 Prog19Desk::fitPowerSelection(PowerFit fit) {
    PowerPlan plan = previewPowerFit(fit);
    if (plan.values.empty()) {
        EditReport19 report;
        report.blind = desk().blind();
        report.skippedOther = plan.feasible ? 0 : 1;
        journal("power", "power fit " + powerFitName(fit), 0,
                report.skipped(), plan.feasible);
        return report;
    }
    EditReport19 report = writePlan(plan.values,
                                    prog14::ProvenanceSource::Relative,
                                    "power fit " + powerFitName(fit));
    journal("power", "power fit " + powerFitName(fit), report.applied,
            report.skipped(), report.applied > 0);
    return report;
}

EditReport19 Prog19Desk::combineSelection() {
    return combineSelection(combine);
}
EditReport19 Prog19Desk::combineSelection(const CombineSpec& spec) {
    CombinePlan plan = planCombine(selectionIds(), activeValues(), spec);
    EditReport19 report = writePlan(
        plan.values, prog14::ProvenanceSource::Relative,
        "combine " + prog2::normalizeAttr(spec.attrA) + " " +
            combineOpName(spec.op) + " " +
            prog2::normalizeAttr(spec.attrB) + " -> " +
            prog2::normalizeAttr(spec.target));
    report.skippedOther += plan.skipped.size();
    journal("combine",
            "combine " + combineOpName(spec.op) + " -> " +
                prog2::normalizeAttr(spec.target),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}

EditReport19 Prog19Desk::capSelection(const std::string& attribute) {
    ConstraintPlan plan = planCapRedistribute(
        selectionIds(), attribute, activeValues(), constraintCeiling);
    EditReport19 report = writePlan(
        plan.values, prog14::ProvenanceSource::Relative,
        "cap " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size() + (plan.feasible ? 0 : 1);
    journal("constraint", "cap " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), plan.feasible);
    return report;
}
EditReport19 Prog19Desk::floorSelection(const std::string& attribute) {
    ConstraintPlan plan = planFloorRedistribute(
        selectionIds(), attribute, activeValues(), constraintFloor);
    EditReport19 report = writePlan(
        plan.values, prog14::ProvenanceSource::Relative,
        "floor " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size() + (plan.feasible ? 0 : 1);
    journal("constraint", "floor " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), plan.feasible);
    return report;
}
EditReport19 Prog19Desk::targetMeanSelection(const std::string& attribute,
                                             double targetMean, double cap) {
    ConstraintPlan plan = planTargetMean(selectionIds(), attribute,
                                         activeValues(), targetMean, cap);
    EditReport19 report = writePlan(
        plan.values, prog14::ProvenanceSource::Relative,
        "target mean " + prog2::normalizeAttr(attribute));
    report.skippedOther += plan.missing.size() + (plan.feasible ? 0 : 1);
    journal("constraint",
            "target mean " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), plan.feasible);
    return report;
}

std::vector<std::string> Prog19Desk::validateAll(
    double loopDuration) const {
    std::vector<std::string> problems = prog18.validateAll(loopDuration);
    for (const std::string& p : gradients.validate())
        problems.push_back("gradients: " + p);
    for (const std::string& p : gradientSpec.validate())
        problems.push_back("gradientSpec: " + p);
    for (const std::string& p : pattern.validate())
        problems.push_back("pattern: " + p);
    for (const std::string& p : power.validate())
        problems.push_back("power: " + p);
    if (!finite(powerBudgetWatts) || powerBudgetWatts < 0.0)
        problems.push_back("power: budget out of range >= 0");
    // The stored combine spec may legitimately be unset (all
    // names empty); only validate it once the operator fills it.
    if (!combine.attrA.empty() || !combine.attrB.empty() ||
        !combine.target.empty())
        for (const std::string& p : combine.validate())
            problems.push_back("combine: " + p);
    if (!finite(constraintCeiling) || constraintCeiling < 0.0 ||
        constraintCeiling > 1.0)
        problems.push_back("constraint: ceiling out of range 0..1");
    if (!finite(constraintFloor) || constraintFloor < 0.0 ||
        constraintFloor > 1.0)
        problems.push_back("constraint: floor out of range 0..1");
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

std::string Prog19Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(19);
    root.object["prog18"] = Json::makeString(prog18.toJson());

    Json gradientsJson = Json::makeArray();
    for (const Gradient& gradient : gradients.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(gradient.id);
        j.object["name"] = Json::makeString(gradient.name);
        j.object["interp"] =
            Json::makeString(gradientInterpName(gradient.interp));
        j.object["wrap"] = Json::makeString(gradientWrapName(gradient.wrap));
        j.object["locked"] = Json::makeBool(gradient.locked);
        j.object["notes"] = Json::makeString(gradient.notes);
        Json stops = Json::makeArray();
        for (const GradientStop& stop : gradient.stops) {
            Json s = Json::makeObject();
            s.object["position"] = Json::makeNumber(stop.position);
            s.object["value"] = Json::makeNumber(stop.value);
            s.object["red"] = Json::makeNumber(stop.red);
            s.object["green"] = Json::makeNumber(stop.green);
            s.object["blue"] = Json::makeNumber(stop.blue);
            stops.array.push_back(std::move(s));
        }
        j.object["stops"] = std::move(stops);
        gradientsJson.array.push_back(std::move(j));
    }
    root.object["gradients"] = std::move(gradientsJson);

    Json specJson = Json::makeObject();
    specJson.object["phase"] = Json::makeNumber(gradientSpec.phase);
    specJson.object["cycles"] = Json::makeNumber(gradientSpec.cycles);
    specJson.object["reverse"] = Json::makeBool(gradientSpec.reverse);
    root.object["gradientSpec"] = std::move(specJson);

    Json patternJson = Json::makeObject();
    patternJson.object["kind"] = Json::makeString(patternKindName(pattern.kind));
    patternJson.object["pulses"] = Json::makeNumber(pattern.pulses);
    patternJson.object["steps"] = Json::makeNumber(pattern.steps);
    patternJson.object["every"] = Json::makeNumber(pattern.every);
    patternJson.object["onRun"] = Json::makeNumber(pattern.onRun);
    patternJson.object["offRun"] = Json::makeNumber(pattern.offRun);
    patternJson.object["columns"] = Json::makeNumber(pattern.columns);
    patternJson.object["offset"] = Json::makeNumber(pattern.offset);
    patternJson.object["invert"] = Json::makeBool(pattern.invert);
    patternJson.object["onLevel"] = Json::makeNumber(pattern.onLevel);
    patternJson.object["offLevel"] = Json::makeNumber(pattern.offLevel);
    patternJson.object["accentLevel"] = Json::makeNumber(pattern.accentLevel);
    patternJson.object["accentEvery"] = Json::makeNumber(pattern.accentEvery);
    root.object["pattern"] = std::move(patternJson);

    Json powerJson = Json::makeArray();
    for (const PowerEntry& entry : power.list()) {
        Json j = Json::makeObject();
        j.object["fixture"] = Json::makeNumber(entry.fixture);
        j.object["ratedWatts"] = Json::makeNumber(entry.ratedWatts);
        j.object["idleWatts"] = Json::makeNumber(entry.idleWatts);
        j.object["priority"] = Json::makeNumber(entry.priority);
        powerJson.array.push_back(std::move(j));
    }
    root.object["power"] = std::move(powerJson);
    root.object["powerBudgetWatts"] = Json::makeNumber(powerBudgetWatts);

    Json combineJson = Json::makeObject();
    combineJson.object["attrA"] = Json::makeString(combine.attrA);
    combineJson.object["attrB"] = Json::makeString(combine.attrB);
    combineJson.object["target"] = Json::makeString(combine.target);
    combineJson.object["op"] = Json::makeString(combineOpName(combine.op));
    combineJson.object["mix"] = Json::makeNumber(combine.mix);
    combineJson.object["missing"] =
        Json::makeString(missingSideName(combine.missing));
    root.object["combine"] = std::move(combineJson);

    root.object["constraintCeiling"] = Json::makeNumber(constraintCeiling);
    root.object["constraintFloor"] = Json::makeNumber(constraintFloor);

    std::string out;
    dumpJsonInto(root, out);
    return out;
}

bool Prog19Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog19: malformed JSON");
    const Json* prog18Json = root->find("prog18");
    if (prog18Json == nullptr || prog18Json->type != Json::Type::String)
        return fail("prog19: missing prog18 document");

    // Build into a scratch desk first: malformed input (including
    // a malformed nested prog18 document) mutates nothing.
    Prog19Desk scratch;
    std::string nestedError;
    if (!scratch.prog18.fromJson(prog18Json->str, &nestedError))
        return fail("prog19: nested prog18 invalid: " + nestedError);

    std::map<int, Gradient> gradientMap;
    if (const Json* list = root->find("gradients");
        list && list->type == Json::Type::Array) {
        for (const Json& item : list->array) {
            Gradient gradient;
            if (const Json* v = item.find("id"))
                gradient.id = static_cast<int>(v->num());
            if (const Json* v = item.find("name")) gradient.name = v->text();
            if (const Json* v = item.find("interp"))
                if (auto parsed = gradientInterpFromName(v->text()))
                    gradient.interp = *parsed;
            if (const Json* v = item.find("wrap"))
                if (auto parsed = gradientWrapFromName(v->text()))
                    gradient.wrap = *parsed;
            if (const Json* v = item.find("locked"))
                gradient.locked = v->flag();
            if (const Json* v = item.find("notes"))
                gradient.notes = v->text();
            if (const Json* v = item.find("stops");
                v && v->type == Json::Type::Array) {
                for (const Json& s : v->array) {
                    GradientStop stop;
                    if (const Json* f = s.find("position"))
                        stop.position = f->num();
                    if (const Json* f = s.find("value")) stop.value = f->num();
                    if (const Json* f = s.find("red")) stop.red = f->num();
                    if (const Json* f = s.find("green")) stop.green = f->num();
                    if (const Json* f = s.find("blue")) stop.blue = f->num();
                    gradient.stops.push_back(stop);
                }
            }
            if (gradient.id > 0) gradientMap[gradient.id] = std::move(gradient);
        }
    }
    scratch.gradients.setAll(std::move(gradientMap));

    if (const Json* j = root->find("gradientSpec");
        j && j->type == Json::Type::Object) {
        GradientSpec spec;
        if (const Json* v = j->find("phase"))
            spec.phase = finite(v->num()) ? v->num() : 0.0;
        if (const Json* v = j->find("cycles"))
            spec.cycles = clampRange(v->num(1.0), 1e-9, 1024.0);
        if (const Json* v = j->find("reverse")) spec.reverse = v->flag();
        scratch.gradientSpec = spec;
    }
    if (const Json* j = root->find("pattern");
        j && j->type == Json::Type::Object) {
        PatternSpec spec;
        if (const Json* v = j->find("kind"))
            if (auto parsed = patternKindFromName(v->text()))
                spec.kind = *parsed;
        if (const Json* v = j->find("steps"))
            spec.steps = std::min(1024, std::max(1, static_cast<int>(v->num(8.0))));
        if (const Json* v = j->find("pulses"))
            spec.pulses = std::min(spec.steps,
                                   std::max(0, static_cast<int>(v->num(3.0))));
        if (const Json* v = j->find("every"))
            spec.every = std::max(1, static_cast<int>(v->num(2.0)));
        if (const Json* v = j->find("onRun"))
            spec.onRun = std::max(0, static_cast<int>(v->num(2.0)));
        if (const Json* v = j->find("offRun"))
            spec.offRun = std::max(0, static_cast<int>(v->num(2.0)));
        if (spec.onRun == 0 && spec.offRun == 0) spec.offRun = 1;
        if (const Json* v = j->find("columns"))
            spec.columns = std::max(1, static_cast<int>(v->num(4.0)));
        if (const Json* v = j->find("offset"))
            spec.offset = static_cast<int>(v->num());
        if (const Json* v = j->find("invert")) spec.invert = v->flag();
        if (const Json* v = j->find("onLevel"))
            spec.onLevel = prog2::clamp01(v->num(1.0));
        if (const Json* v = j->find("offLevel"))
            spec.offLevel = prog2::clamp01(v->num());
        if (const Json* v = j->find("accentLevel"))
            spec.accentLevel = prog2::clamp01(v->num(1.0));
        if (const Json* v = j->find("accentEvery"))
            spec.accentEvery = std::max(0, static_cast<int>(v->num()));
        scratch.pattern = spec;
    }

    std::map<FixtureId, PowerEntry> powerMap;
    if (const Json* list = root->find("power");
        list && list->type == Json::Type::Array) {
        for (const Json& item : list->array) {
            PowerEntry entry;
            if (const Json* v = item.find("fixture"))
                entry.fixture = static_cast<FixtureId>(v->num());
            if (const Json* v = item.find("ratedWatts"))
                entry.ratedWatts = v->num();
            if (const Json* v = item.find("idleWatts"))
                entry.idleWatts = v->num();
            if (const Json* v = item.find("priority"))
                entry.priority = static_cast<int>(v->num());
            if (prog2::validFixture(entry.fixture))
                powerMap[entry.fixture] = entry;
        }
    }
    scratch.power.setAll(std::move(powerMap));
    if (const Json* v = root->find("powerBudgetWatts"))
        scratch.powerBudgetWatts = std::max(0.0, v->num());

    if (const Json* j = root->find("combine");
        j && j->type == Json::Type::Object) {
        CombineSpec spec;
        if (const Json* v = j->find("attrA"))
            spec.attrA = prog2::normalizeAttr(v->text());
        if (const Json* v = j->find("attrB"))
            spec.attrB = prog2::normalizeAttr(v->text());
        if (const Json* v = j->find("target"))
            spec.target = prog2::normalizeAttr(v->text());
        if (const Json* v = j->find("op"))
            if (auto parsed = combineOpFromName(v->text())) spec.op = *parsed;
        if (const Json* v = j->find("mix"))
            spec.mix = prog2::clamp01(v->num(1.0));
        if (const Json* v = j->find("missing"))
            if (auto parsed = missingSideFromName(v->text()))
                spec.missing = *parsed;
        scratch.combine = spec;
    }
    if (const Json* v = root->find("constraintCeiling"))
        scratch.constraintCeiling = prog2::clamp01(v->num(0.8));
    if (const Json* v = root->find("constraintFloor"))
        scratch.constraintFloor = prog2::clamp01(v->num(0.2));

    *this = std::move(scratch);
    return true;
}

} // namespace lumen::prog19

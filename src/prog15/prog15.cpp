// LUMEN prog15 implementation. See include/lumen/prog15/prog15.hpp.
#include "lumen/prog15/prog15.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sstream>

namespace lumen::prog15 {
namespace {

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
bool finite(double v) { return std::isfinite(v); }
bool containsText(const std::string& haystack, const std::string& needle) {
    return needle.empty() ||
           lower(haystack).find(lower(needle)) != std::string::npos;
}
double wrap01(double v) {
    if (!finite(v)) return 0.0;
    double w = v - std::floor(v);
    return w >= 1.0 ? 0.0 : w;
}
std::size_t countKeys(const ValueMap& values) {
    std::size_t n = 0;
    for (const auto& [fixture, attrs] : values) n += attrs.size();
    return n;
}
EditReport15 fromReport14(const prog14::EditReport14& r) {
    EditReport15 out;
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

// ========================================================== wheel slots
std::vector<std::string> WheelSlot::validate() const {
    std::vector<std::string> problems;
    if (prog2::normalizeAttr(attribute).empty())
        problems.push_back("slot with empty attribute");
    if (trim(name).empty()) problems.push_back("slot with empty name");
    if (!finite(center) || center < 0.0 || center > 1.0)
        problems.push_back("slot centre outside 0..1: " + name);
    if (!finite(width) || width < 0.0 || width > 1.0)
        problems.push_back("slot width outside 0..1: " + name);
    return problems;
}

bool SlotBook::add(WheelSlot slot, bool replace) {
    slot.attribute = prog2::normalizeAttr(slot.attribute);
    slot.name = trim(slot.name);
    if (!slot.validate().empty()) return false;
    std::vector<WheelSlot>& wheel = slots_[slot.attribute];
    for (WheelSlot& existing : wheel) {
        if (lower(existing.name) == lower(slot.name)) {
            if (existing == slot) return true;
            if (!replace) return false;
            existing = slot;
            std::sort(wheel.begin(), wheel.end(),
                      [](const WheelSlot& a, const WheelSlot& b) {
                          return a.center < b.center;
                      });
            return true;
        }
    }
    wheel.push_back(std::move(slot));
    std::sort(wheel.begin(), wheel.end(),
              [](const WheelSlot& a, const WheelSlot& b) {
                  return a.center < b.center;
              });
    return true;
}
bool SlotBook::add(const std::string& attribute, const std::string& name,
                   double center, double width, bool replace) {
    WheelSlot slot;
    slot.attribute = attribute;
    slot.name = name;
    slot.center = center;
    slot.width = width;
    return add(std::move(slot), replace);
}
bool SlotBook::remove(const std::string& attribute, const std::string& name) {
    auto it = slots_.find(prog2::normalizeAttr(attribute));
    if (it == slots_.end()) return false;
    std::string wanted = lower(trim(name));
    auto& wheel = it->second;
    for (auto slot = wheel.begin(); slot != wheel.end(); ++slot)
        if (lower(slot->name) == wanted) {
            wheel.erase(slot);
            if (wheel.empty()) slots_.erase(it);
            return true;
        }
    return false;
}
bool SlotBook::rename(const std::string& attribute, const std::string& name,
                      std::string newName) {
    newName = trim(newName);
    if (newName.empty()) return false;
    const WheelSlot* existing = find(attribute, name);
    if (existing == nullptr) return false;
    if (lower(existing->name) == lower(newName)) return true;
    if (find(attribute, newName) != nullptr) return false;
    WheelSlot renamed = *existing;
    renamed.name = newName;
    remove(attribute, name);
    return add(std::move(renamed));
}
std::size_t SlotBook::clearAttribute(const std::string& attribute) {
    auto it = slots_.find(prog2::normalizeAttr(attribute));
    if (it == slots_.end()) return 0;
    std::size_t n = it->second.size();
    slots_.erase(it);
    return n;
}
const WheelSlot* SlotBook::find(const std::string& attribute,
                                const std::string& name) const {
    auto it = slots_.find(prog2::normalizeAttr(attribute));
    if (it == slots_.end()) return nullptr;
    std::string wanted = lower(trim(name));
    for (const WheelSlot& slot : it->second)
        if (lower(slot.name) == wanted) return &slot;
    return nullptr;
}
std::vector<WheelSlot> SlotBook::list(const std::string& attribute) const {
    auto it = slots_.find(prog2::normalizeAttr(attribute));
    return it == slots_.end() ? std::vector<WheelSlot>{} : it->second;
}
std::vector<std::string> SlotBook::attributes() const {
    std::vector<std::string> out;
    for (const auto& [attr, wheel] : slots_) out.push_back(attr);
    return out;
}
std::vector<WheelSlot> SlotBook::search(const std::string& needle) const {
    std::vector<WheelSlot> out;
    for (const auto& [attr, wheel] : slots_)
        for (const WheelSlot& slot : wheel)
            if (containsText(slot.name, needle) ||
                containsText(slot.attribute, needle) ||
                containsText(slot.notes, needle))
                out.push_back(slot);
    return out;
}
std::size_t SlotBook::size() const {
    std::size_t n = 0;
    for (const auto& [attr, wheel] : slots_) n += wheel.size();
    return n;
}
std::size_t SlotBook::useEvenWheel(const std::string& attribute,
                                   const std::vector<std::string>& names) {
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty() || names.empty() || names.size() > 512) return 0;
    std::set<std::string> seen;
    for (const std::string& name : names) {
        if (trim(name).empty() || !seen.insert(lower(trim(name))).second)
            return 0;
    }
    clearAttribute(attr);
    double n = static_cast<double>(names.size());
    for (std::size_t i = 0; i < names.size(); ++i)
        add(attr, names[i], (static_cast<double>(i) + 0.5) / n, 1.0 / n);
    return names.size();
}
std::optional<WheelSlot> SlotBook::slotAt(const std::string& attribute,
                                          double value) const {
    if (!finite(value)) return std::nullopt;
    std::optional<WheelSlot> best;
    for (const WheelSlot& slot : list(attribute)) {
        double half = slot.width > 0.0 ? slot.width / 2.0 : 1e-9;
        if (std::abs(value - slot.center) <= half &&
            (!best || slot.width < best->width))
            best = slot;
    }
    return best;
}
std::optional<WheelSlot> SlotBook::nearest(const std::string& attribute,
                                           double value) const {
    if (!finite(value)) return std::nullopt;
    std::optional<WheelSlot> best;
    double bestDistance = std::numeric_limits<double>::max();
    for (const WheelSlot& slot : list(attribute)) {
        double distance = std::abs(value - slot.center);
        if (distance < bestDistance - 1e-12) {
            bestDistance = distance;
            best = slot;
        }
    }
    return best;
}
std::optional<WheelSlot> SlotBook::step(const std::string& attribute,
                                        double value, int direction,
                                        bool wrap) const {
    if (!finite(value) || direction == 0) return std::nullopt;
    std::vector<WheelSlot> wheel = list(attribute);
    if (wheel.empty()) return std::nullopt;
    if (direction > 0) {
        for (const WheelSlot& slot : wheel)
            if (slot.center > value + 1e-9) return slot;
        return wrap ? std::optional<WheelSlot>(wheel.front()) : std::nullopt;
    }
    for (auto it = wheel.rbegin(); it != wheel.rend(); ++it)
        if (it->center < value - 1e-9) return *it;
    return wrap ? std::optional<WheelSlot>(wheel.back()) : std::nullopt;
}
std::optional<double> SlotBook::distanceToNearest(
    const std::string& attribute, double value) const {
    std::optional<WheelSlot> slot = nearest(attribute, value);
    if (!slot) return std::nullopt;
    return std::abs(value - slot->center);
}
ValueMap SlotBook::planSet(const std::vector<FixtureId>& fixtures,
                           const std::string& attribute,
                           const std::string& name) const {
    ValueMap plan;
    const WheelSlot* slot = find(attribute, name);
    if (slot == nullptr) return plan;
    for (FixtureId fixture : fixtures)
        if (prog2::validFixture(fixture))
            plan[fixture][slot->attribute] = slot->center;
    return plan;
}
ValueMap SlotBook::planStep(const ValueMap& values,
                            const std::vector<FixtureId>& fixtures,
                            const std::string& attribute, int direction,
                            bool wrap) const {
    ValueMap plan;
    std::string attr = prog2::normalizeAttr(attribute);
    for (FixtureId fixture : fixtures) {
        auto fixtureIt = values.find(fixture);
        if (fixtureIt == values.end()) continue;
        auto attrIt = fixtureIt->second.find(attr);
        if (attrIt == fixtureIt->second.end()) continue;
        if (std::optional<WheelSlot> slot =
                step(attr, attrIt->second, direction, wrap))
            plan[fixture][attr] = slot->center;
    }
    return plan;
}
ValueMap SlotBook::planSnap(const ValueMap& values,
                            const std::vector<FixtureId>& fixtures,
                            const std::string& attribute) const {
    ValueMap plan;
    std::string attr = prog2::normalizeAttr(attribute);
    for (FixtureId fixture : fixtures) {
        auto fixtureIt = values.find(fixture);
        if (fixtureIt == values.end()) continue;
        auto attrIt = fixtureIt->second.find(attr);
        if (attrIt == fixtureIt->second.end()) continue;
        if (std::optional<WheelSlot> slot = nearest(attr, attrIt->second))
            plan[fixture][attr] = slot->center;
    }
    return plan;
}
std::vector<std::string> SlotBook::validate() const {
    std::vector<std::string> problems;
    for (const auto& [attr, wheel] : slots_) {
        std::set<std::string> names;
        for (const WheelSlot& slot : wheel) {
            for (const std::string& p : slot.validate())
                problems.push_back(p);
            if (!names.insert(lower(slot.name)).second)
                problems.push_back("duplicate slot name on " + attr + ": " +
                                   slot.name);
        }
        for (std::size_t i = 1; i < wheel.size(); ++i) {
            const WheelSlot& a = wheel[i - 1];
            const WheelSlot& b = wheel[i];
            if (a.width > 0.0 && b.width > 0.0 &&
                a.center + a.width / 2.0 > b.center - b.width / 2.0 + 1e-12)
                problems.push_back("overlapping slots on " + attr + ": " +
                                   a.name + " / " + b.name);
        }
    }
    return problems;
}
void SlotBook::setAll(std::map<std::string, std::vector<WheelSlot>> all) {
    slots_.clear();
    for (auto& [attr, wheel] : all)
        for (WheelSlot& slot : wheel) add(std::move(slot));
}

// ==================================================== inhibit submasters
std::string inhibitCombineName(InhibitCombine c) {
    return c == InhibitCombine::Minimum ? "minimum" : "product";
}
std::optional<InhibitCombine> inhibitCombineFromName(
    const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "product") return InhibitCombine::Product;
    if (n == "minimum" || n == "min") return InhibitCombine::Minimum;
    return std::nullopt;
}
std::vector<std::string> Inhibit::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("inhibit with invalid id");
    if (trim(name).empty()) problems.push_back("inhibit with empty name");
    if (!finite(level) || level < 0.0 || level > 1.0)
        problems.push_back("inhibit level outside 0..1: " + name);
    for (FixtureId fixture : fixtures)
        if (!prog2::validFixture(fixture))
            problems.push_back("inhibit with invalid fixture: " + name);
    return problems;
}
Inhibit* InhibitBook::findMut(int id) {
    auto it = inhibits_.find(id);
    return it == inhibits_.end() ? nullptr : &it->second;
}
bool InhibitBook::add(Inhibit inhibit, bool replace, bool force) {
    inhibit.name = trim(inhibit.name);
    inhibit.attribute = prog2::normalizeAttr(inhibit.attribute);
    if (!inhibit.validate().empty()) return false;
    const Inhibit* clash = findByName(inhibit.name);
    if (clash != nullptr && clash->id != inhibit.id) return false;
    auto existing = inhibits_.find(inhibit.id);
    if (existing != inhibits_.end()) {
        if (existing->second == inhibit) return true;
        if (!replace) return false;
        if (existing->second.locked && !force) return false;
    }
    inhibits_[inhibit.id] = std::move(inhibit);
    return true;
}
bool InhibitBook::remove(int id, bool force) {
    Inhibit* inhibit = findMut(id);
    if (inhibit == nullptr || (inhibit->locked && !force)) return false;
    inhibits_.erase(id);
    return true;
}
bool InhibitBook::rename(int id, std::string name) {
    name = trim(name);
    Inhibit* inhibit = findMut(id);
    if (inhibit == nullptr || name.empty()) return false;
    const Inhibit* clash = findByName(name);
    if (clash != nullptr && clash->id != id) return false;
    inhibit->name = std::move(name);
    return true;
}
bool InhibitBook::setLevel(int id, double level, bool force) {
    Inhibit* inhibit = findMut(id);
    if (inhibit == nullptr || !finite(level)) return false;
    if (inhibit->locked && !force) return false;
    inhibit->level = prog2::clamp01(level);
    return true;
}
bool InhibitBook::setEnabled(int id, bool enabled) {
    Inhibit* inhibit = findMut(id);
    if (inhibit == nullptr) return false;
    inhibit->enabled = enabled;
    return true;
}
bool InhibitBook::setLocked(int id, bool locked) {
    Inhibit* inhibit = findMut(id);
    if (inhibit == nullptr) return false;
    inhibit->locked = locked;
    return true;
}
bool InhibitBook::addFixture(int id, FixtureId fixture) {
    Inhibit* inhibit = findMut(id);
    if (inhibit == nullptr || !prog2::validFixture(fixture)) return false;
    return inhibit->fixtures.insert(fixture).second;
}
bool InhibitBook::removeFixture(int id, FixtureId fixture) {
    Inhibit* inhibit = findMut(id);
    return inhibit != nullptr && inhibit->fixtures.erase(fixture) > 0;
}
bool InhibitBook::duplicate(int id, int newId, std::string name) {
    const Inhibit* source = find(id);
    if (source == nullptr) return false;
    Inhibit copy = *source;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;
    return add(std::move(copy));
}
const Inhibit* InhibitBook::find(int id) const {
    auto it = inhibits_.find(id);
    return it == inhibits_.end() ? nullptr : &it->second;
}
const Inhibit* InhibitBook::findByName(const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (const auto& [id, inhibit] : inhibits_)
        if (lower(inhibit.name) == wanted) return &inhibit;
    return nullptr;
}
std::vector<Inhibit> InhibitBook::list() const {
    std::vector<Inhibit> out;
    for (const auto& [id, inhibit] : inhibits_) out.push_back(inhibit);
    return out;
}
std::vector<Inhibit> InhibitBook::search(const std::string& needle) const {
    std::vector<Inhibit> out;
    for (const Inhibit& inhibit : list())
        if (containsText(inhibit.name, needle) ||
            containsText(inhibit.attribute, needle) ||
            containsText(inhibit.notes, needle))
            out.push_back(inhibit);
    return out;
}
std::optional<int> InhibitBook::nextFreeId(int from) const {
    for (int id = std::max(1, from); id < std::numeric_limits<int>::max();
         ++id)
        if (inhibits_.count(id) == 0) return id;
    return std::nullopt;
}
double InhibitBook::scaleFor(FixtureId fixture,
                             const std::string& attribute) const {
    std::string attr = prog2::normalizeAttr(attribute);
    double scale = 1.0;
    bool any = false;
    for (const auto& [id, inhibit] : inhibits_) {
        if (!inhibit.enabled) continue;
        if (inhibit.fixtures.count(fixture) == 0) continue;
        if (!inhibit.attribute.empty() && inhibit.attribute != attr)
            continue;
        any = true;
        scale = combine == InhibitCombine::Minimum
                    ? std::min(scale, inhibit.level)
                    : scale * inhibit.level;
    }
    return any ? prog2::clamp01(scale) : 1.0;
}
ValueMap InhibitBook::applyTo(const ValueMap& values,
                              bool onlyAffected) const {
    ValueMap out;
    for (const auto& [fixture, attrs] : values)
        for (const auto& [attr, value] : attrs) {
            double scale = scaleFor(fixture, attr);
            if (onlyAffected && scale >= 1.0 - 1e-12) continue;
            out[fixture][attr] = finite(value) ? value * scale : value;
        }
    return out;
}
std::vector<std::pair<FixtureId, std::string>> InhibitBook::affectedKeys(
    const ValueMap& values) const {
    std::vector<std::pair<FixtureId, std::string>> out;
    for (const auto& [fixture, attrs] : values)
        for (const auto& [attr, value] : attrs)
            if (covers(fixture, attr)) out.push_back({fixture, attr});
    return out;
}
std::vector<Inhibit> InhibitBook::forFixture(FixtureId fixture) const {
    std::vector<Inhibit> out;
    for (const Inhibit& inhibit : list())
        if (inhibit.fixtures.count(fixture) > 0) out.push_back(inhibit);
    return out;
}
std::vector<std::string> InhibitBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    for (const Inhibit& inhibit : list()) {
        for (const std::string& p : inhibit.validate())
            problems.push_back(p);
        if (!names.insert(lower(inhibit.name)).second)
            problems.push_back("duplicate inhibit name: " + inhibit.name);
    }
    return problems;
}
void InhibitBook::setAll(std::map<int, Inhibit> all,
                         InhibitCombine combineMode) {
    inhibits_.clear();
    combine = combineMode;
    for (auto& [id, inhibit] : all) add(std::move(inhibit), true, true);
}

// ===================================================== phase + tap tempo
std::string phaseModeName(PhaseMode m) {
    switch (m) {
        case PhaseMode::Linear: return "linear";
        case PhaseMode::Wings: return "wings";
        case PhaseMode::Blocks: return "blocks";
        case PhaseMode::Random: return "random";
    }
    return "linear";
}
std::optional<PhaseMode> phaseModeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "linear") return PhaseMode::Linear;
    if (n == "wings") return PhaseMode::Wings;
    if (n == "blocks") return PhaseMode::Blocks;
    if (n == "random") return PhaseMode::Random;
    return std::nullopt;
}
std::string waveformName(Waveform w) {
    switch (w) {
        case Waveform::Sine: return "sine";
        case Waveform::Square: return "square";
        case Waveform::Triangle: return "triangle";
        case Waveform::Saw: return "saw";
    }
    return "sine";
}
std::optional<Waveform> waveformFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "sine") return Waveform::Sine;
    if (n == "square") return Waveform::Square;
    if (n == "triangle") return Waveform::Triangle;
    if (n == "saw") return Waveform::Saw;
    return std::nullopt;
}
double waveformValue(Waveform w, double x) {
    double pos = wrap01(x);
    constexpr double kTwoPi = 6.28318530717958647692;
    switch (w) {
        case Waveform::Sine: return 0.5 - 0.5 * std::cos(kTwoPi * pos);
        case Waveform::Square: return pos < 0.5 ? 1.0 : 0.0;
        case Waveform::Triangle:
            return pos < 0.5 ? 2.0 * pos : 2.0 - 2.0 * pos;
        case Waveform::Saw: return pos;
    }
    return 0.0;
}

std::optional<double> TapTempo::tap(double tSeconds) {
    if (!finite(tSeconds)) return std::nullopt;
    if (!taps_.empty()) {
        double gap = tSeconds - taps_.back();
        if (gap <= 0.0) return std::nullopt;  // backwards / same instant
        if (finite(gapResetSeconds) && gapResetSeconds > 0.0 &&
            gap > gapResetSeconds)
            taps_.clear();
    }
    taps_.push_back(tSeconds);
    std::size_t keep = window == 0 ? 1 : window + 1;  // taps for `window` gaps
    while (taps_.size() > keep) taps_.erase(taps_.begin());
    return bpm();
}
std::optional<double> TapTempo::bpm() const {
    if (taps_.size() < 2) return std::nullopt;
    std::vector<double> intervals;
    for (std::size_t i = 1; i < taps_.size(); ++i)
        intervals.push_back(taps_[i] - taps_[i - 1]);
    std::sort(intervals.begin(), intervals.end());
    double median = intervals.size() % 2 == 1
                        ? intervals[intervals.size() / 2]
                        : 0.5 * (intervals[intervals.size() / 2 - 1] +
                                 intervals[intervals.size() / 2]);
    if (median <= 0.0 || !finite(median)) return std::nullopt;
    return 60.0 / median;
}
std::vector<std::string> TapTempo::validate() const {
    std::vector<std::string> problems;
    if (!finite(gapResetSeconds) || gapResetSeconds < 0.0)
        problems.push_back("tap tempo gap reset invalid");
    for (std::size_t i = 1; i < taps_.size(); ++i)
        if (!(taps_[i] > taps_[i - 1]))
            problems.push_back("tap tempo taps not increasing");
    return problems;
}
void TapTempo::setAll(std::vector<double> taps, double gapReset,
                      std::size_t win) {
    taps_.clear();
    gapResetSeconds = finite(gapReset) && gapReset >= 0.0 ? gapReset : 2.5;
    window = win == 0 ? 8 : win;
    for (double t : taps)
        if (finite(t) && (taps_.empty() || t > taps_.back()))
            taps_.push_back(t);
    std::size_t keep = window + 1;
    while (taps_.size() > keep) taps_.erase(taps_.begin());
}

bool PhaseBook::setPhase(FixtureId fixture, double phase) {
    if (!prog2::validFixture(fixture) || !finite(phase)) return false;
    phases_[fixture] = wrap01(phase);
    return true;
}
bool PhaseBook::clearPhase(FixtureId fixture) {
    return phases_.erase(fixture) > 0;
}
std::optional<double> PhaseBook::phaseOf(FixtureId fixture) const {
    auto it = phases_.find(fixture);
    return it == phases_.end() ? std::nullopt
                               : std::optional<double>(it->second);
}
std::vector<FixtureId> PhaseBook::fixtures() const {
    std::vector<FixtureId> out;
    for (const auto& [fixture, phase] : phases_) out.push_back(fixture);
    return out;
}
std::size_t PhaseBook::distribute(const std::vector<FixtureId>& order,
                                  PhaseMode mode, double cycles,
                                  int blockSize, unsigned seed) {
    if (!finite(cycles)) return 0;
    std::vector<FixtureId> clean;
    std::set<FixtureId> seen;
    for (FixtureId fixture : order)
        if (prog2::validFixture(fixture) && seen.insert(fixture).second)
            clean.push_back(fixture);
    if (clean.empty()) return 0;
    double n = static_cast<double>(clean.size());
    unsigned state = seed == 0 ? 1 : seed;
    auto nextRandom = [&state]() {
        state = state * 1664525u + 1013904223u;  // deterministic LCG
        return static_cast<double>((state >> 8) & 0xffffffu) /
               static_cast<double>(0x1000000u);
    };
    int block = std::max(1, blockSize);
    double blocks =
        std::ceil(n / static_cast<double>(block));
    for (std::size_t i = 0; i < clean.size(); ++i) {
        double phase = 0.0;
        switch (mode) {
            case PhaseMode::Linear:
                phase = static_cast<double>(i) / n * cycles;
                break;
            case PhaseMode::Wings: {
                double centre = (n - 1.0) / 2.0;
                double span = std::max(1.0, centre);
                phase = std::abs(static_cast<double>(i) - centre) / span *
                        0.5 * cycles;
                break;
            }
            case PhaseMode::Blocks:
                phase = std::floor(static_cast<double>(i) /
                                   static_cast<double>(block)) /
                        blocks * cycles;
                break;
            case PhaseMode::Random:
                phase = nextRandom() * cycles;
                break;
        }
        phases_[clean[i]] = wrap01(phase);
    }
    return clean.size();
}
std::size_t PhaseBook::rotateAll(double delta) {
    if (!finite(delta)) return 0;
    for (auto& [fixture, phase] : phases_) phase = wrap01(phase + delta);
    return phases_.size();
}
std::size_t PhaseBook::mirrorAll() {
    for (auto& [fixture, phase] : phases_) phase = wrap01(-phase);
    return phases_.size();
}
std::optional<double> PhaseBook::valueAt(FixtureId fixture, double beat,
                                         Waveform wave, double low,
                                         double high) const {
    std::optional<double> phase = phaseOf(fixture);
    if (!phase || !finite(beat) || !finite(low) || !finite(high))
        return std::nullopt;
    double unit = waveformValue(wave, beat + *phase);
    return prog2::clamp01(low + (high - low) * unit);
}
ValueMap PhaseBook::planValues(const std::string& attribute, double beat,
                               Waveform wave, double low, double high,
                               const std::vector<FixtureId>& only) const {
    ValueMap plan;
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty()) return plan;
    std::vector<FixtureId> targets = only.empty() ? fixtures() : only;
    for (FixtureId fixture : targets)
        if (std::optional<double> value =
                valueAt(fixture, beat, wave, low, high))
            plan[fixture][attr] = *value;
    return plan;
}
double PhaseBook::secondsToBeats(double seconds) const {
    if (!finite(seconds) || !finite(bpm) || bpm <= 0.0) return 0.0;
    return seconds * bpm / 60.0;
}
double PhaseBook::beatsToSeconds(double beats) const {
    if (!finite(beats) || !finite(bpm) || bpm <= 0.0) return 0.0;
    return beats * 60.0 / bpm;
}
bool PhaseBook::adoptTapBpm() {
    std::optional<double> tapped = tapTempo.bpm();
    if (!tapped) return false;
    bpm = *tapped;
    return true;
}
std::vector<std::string> PhaseBook::validate() const {
    std::vector<std::string> problems;
    if (!finite(bpm) || bpm <= 0.0)
        problems.push_back("phase book bpm invalid");
    for (const auto& [fixture, phase] : phases_) {
        if (!prog2::validFixture(fixture))
            problems.push_back("phase for invalid fixture");
        if (!finite(phase) || phase < 0.0 || phase >= 1.0)
            problems.push_back("phase outside [0,1) for fixture " +
                               std::to_string(fixture));
    }
    for (const std::string& p : tapTempo.validate()) problems.push_back(p);
    return problems;
}
void PhaseBook::setAll(std::map<FixtureId, double> phases, double bpmValue) {
    phases_.clear();
    bpm = finite(bpmValue) && bpmValue > 0.0 ? bpmValue : 120.0;
    for (const auto& [fixture, phase] : phases) setPhase(fixture, phase);
}

// ========================================================== A/B compare
std::string blendModeName(BlendMode m) {
    return m == BlendMode::Intersection ? "intersection" : "union";
}
std::optional<BlendMode> blendModeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "union") return BlendMode::Union;
    if (n == "intersection") return BlendMode::Intersection;
    return std::nullopt;
}
ValueMap CompareBook::sanitise(const ValueMap& values) {
    ValueMap out;
    for (const auto& [fixture, attrs] : values) {
        if (!prog2::validFixture(fixture)) continue;
        for (const auto& [attr, value] : attrs) {
            std::string name = prog2::normalizeAttr(attr);
            if (name.empty() || !finite(value)) continue;
            out[fixture][name] = prog2::clamp01(value);
        }
    }
    return out;
}
std::size_t CompareBook::captureA(const ValueMap& values, std::string label) {
    a_ = sanitise(values);
    hasA_ = true;
    labelA = std::move(label);
    return countKeys(a_);
}
std::size_t CompareBook::captureB(const ValueMap& values, std::string label) {
    b_ = sanitise(values);
    hasB_ = true;
    labelB = std::move(label);
    return countKeys(b_);
}
void CompareBook::clearA() {
    a_.clear();
    hasA_ = false;
    labelA.clear();
}
void CompareBook::clearB() {
    b_.clear();
    hasB_ = false;
    labelB.clear();
}
void CompareBook::swap() {
    std::swap(a_, b_);
    std::swap(hasA_, hasB_);
    std::swap(labelA, labelB);
}
std::size_t CompareBook::keyCountA() const { return countKeys(a_); }
std::size_t CompareBook::keyCountB() const { return countKeys(b_); }
CompareDiff CompareBook::diff(double epsilon) const {
    CompareDiff out;
    double eps = finite(epsilon) && epsilon >= 0.0 ? epsilon : 1e-9;
    std::set<std::pair<FixtureId, std::string>> keys;
    for (const auto& [fixture, attrs] : a_)
        for (const auto& [attr, value] : attrs) keys.insert({fixture, attr});
    for (const auto& [fixture, attrs] : b_)
        for (const auto& [attr, value] : attrs) keys.insert({fixture, attr});
    double total = 0.0;
    for (const auto& [fixture, attr] : keys) {
        std::optional<double> va, vb;
        if (auto it = a_.find(fixture); it != a_.end())
            if (auto jt = it->second.find(attr); jt != it->second.end())
                va = jt->second;
        if (auto it = b_.find(fixture); it != b_.end())
            if (auto jt = it->second.find(attr); jt != it->second.end())
                vb = jt->second;
        double delta = vb.value_or(0.0) - va.value_or(0.0);
        total += std::abs(delta);
        out.maxDelta = std::max(out.maxDelta, std::abs(delta));
        if (va && !vb)
            out.onlyA.push_back({fixture, attr});
        else if (!va && vb)
            out.onlyB.push_back({fixture, attr});
        else if (std::abs(delta) > eps)
            out.changed[{fixture, attr}] = delta;
    }
    out.meanDelta =
        keys.empty() ? 0.0 : total / static_cast<double>(keys.size());
    return out;
}
ValueMap CompareBook::blend(double t, BlendMode mode) const {
    ValueMap plan;
    if (!hasA_ || !hasB_ || !finite(t)) return plan;
    double mix = prog2::clamp01(t);
    std::set<std::pair<FixtureId, std::string>> keys;
    for (const auto& [fixture, attrs] : a_)
        for (const auto& [attr, value] : attrs) keys.insert({fixture, attr});
    for (const auto& [fixture, attrs] : b_)
        for (const auto& [attr, value] : attrs) keys.insert({fixture, attr});
    for (const auto& [fixture, attr] : keys) {
        std::optional<double> va, vb;
        if (auto it = a_.find(fixture); it != a_.end())
            if (auto jt = it->second.find(attr); jt != it->second.end())
                va = jt->second;
        if (auto it = b_.find(fixture); it != b_.end())
            if (auto jt = it->second.find(attr); jt != it->second.end())
                vb = jt->second;
        if (mode == BlendMode::Intersection && (!va || !vb)) continue;
        double from = va.value_or(0.0);
        double to = vb.value_or(0.0);
        plan[fixture][attr] = prog2::clamp01(from + (to - from) * mix);
    }
    return plan;
}
std::vector<std::string> CompareBook::validate() const {
    std::vector<std::string> problems;
    if (!hasA_ && !a_.empty()) problems.push_back("compare A values w/o capture");
    if (!hasB_ && !b_.empty()) problems.push_back("compare B values w/o capture");
    return problems;
}
void CompareBook::setAll(ValueMap a, bool hasA, std::string labelAValue,
                         ValueMap b, bool hasB, std::string labelBValue) {
    a_ = sanitise(a);
    b_ = sanitise(b);
    hasA_ = hasA;
    hasB_ = hasB;
    labelA = std::move(labelAValue);
    labelB = std::move(labelBValue);
}

// ======================================================== frozen values
std::vector<std::string> FrozenValue::validate() const {
    std::vector<std::string> problems;
    if (!prog2::validFixture(fixture))
        problems.push_back("frozen value with invalid fixture");
    if (prog2::normalizeAttr(attribute).empty())
        problems.push_back("frozen value with empty attribute");
    if (!finite(value) || value < 0.0 || value > 1.0)
        problems.push_back("frozen value outside 0..1");
    return problems;
}
bool FreezeBook::freezeKey(FixtureId fixture, const std::string& attribute,
                           double value, const std::string& label) {
    FrozenValue pin;
    pin.fixture = fixture;
    pin.attribute = prog2::normalizeAttr(attribute);
    pin.value = value;
    pin.label = label;
    if (!pin.validate().empty()) return false;
    pin.value = prog2::clamp01(value);
    frozen_[{fixture, pin.attribute}] = std::move(pin);
    return true;
}
std::size_t FreezeBook::freeze(const ValueMap& values,
                               const std::string& label) {
    std::size_t pinned = 0;
    for (const auto& [fixture, attrs] : values)
        for (const auto& [attr, value] : attrs)
            if (freezeKey(fixture, attr, value, label)) ++pinned;
    return pinned;
}
bool FreezeBook::unfreeze(FixtureId fixture, const std::string& attribute) {
    return frozen_.erase({fixture, prog2::normalizeAttr(attribute)}) > 0;
}
std::size_t FreezeBook::unfreezeFixture(FixtureId fixture) {
    std::size_t removed = 0;
    for (auto it = frozen_.begin(); it != frozen_.end();)
        if (it->first.first == fixture) {
            it = frozen_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    return removed;
}
std::size_t FreezeBook::unfreezeAttribute(const std::string& attribute) {
    std::string attr = prog2::normalizeAttr(attribute);
    std::size_t removed = 0;
    for (auto it = frozen_.begin(); it != frozen_.end();)
        if (it->first.second == attr) {
            it = frozen_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    return removed;
}
bool FreezeBook::isFrozen(FixtureId fixture,
                          const std::string& attribute) const {
    return frozen_.count({fixture, prog2::normalizeAttr(attribute)}) > 0;
}
std::optional<FrozenValue> FreezeBook::find(
    FixtureId fixture, const std::string& attribute) const {
    auto it = frozen_.find({fixture, prog2::normalizeAttr(attribute)});
    return it == frozen_.end() ? std::nullopt
                               : std::optional<FrozenValue>(it->second);
}
std::vector<FrozenValue> FreezeBook::list() const {
    std::vector<FrozenValue> out;
    for (const auto& [key, pin] : frozen_) out.push_back(pin);
    return out;
}
std::vector<FrozenValue> FreezeBook::search(const std::string& needle) const {
    std::vector<FrozenValue> out;
    for (const FrozenValue& pin : list())
        if (containsText(pin.attribute, needle) ||
            containsText(pin.label, needle) ||
            containsText(std::to_string(pin.fixture), needle))
            out.push_back(pin);
    return out;
}
std::set<FixtureId> FreezeBook::fixtures() const {
    std::set<FixtureId> out;
    for (const auto& [key, pin] : frozen_) out.insert(key.first);
    return out;
}
std::vector<FreezeDrift> FreezeBook::drift(const ValueMap& values,
                                           double epsilon) const {
    double eps = finite(epsilon) && epsilon >= 0.0 ? epsilon : 1e-9;
    std::vector<FreezeDrift> out;
    for (const FrozenValue& pin : list()) {
        std::optional<double> current;
        if (auto it = values.find(pin.fixture); it != values.end())
            if (auto jt = it->second.find(pin.attribute);
                jt != it->second.end() && finite(jt->second))
                current = jt->second;
        if (current && std::abs(*current - pin.value) <= eps) continue;
        FreezeDrift entry;
        entry.fixture = pin.fixture;
        entry.attribute = pin.attribute;
        entry.frozen = pin.value;
        entry.current = current;
        entry.delta = current.value_or(0.0) - pin.value;
        out.push_back(std::move(entry));
    }
    return out;
}
ValueMap FreezeBook::planReassert(const ValueMap& values, bool onlyDrifted,
                                  double epsilon) const {
    ValueMap plan;
    if (!onlyDrifted) {
        for (const FrozenValue& pin : list())
            plan[pin.fixture][pin.attribute] = pin.value;
        return plan;
    }
    for (const FreezeDrift& entry : drift(values, epsilon))
        plan[entry.fixture][entry.attribute] = entry.frozen;
    return plan;
}
std::vector<std::string> FreezeBook::validate() const {
    std::vector<std::string> problems;
    for (const FrozenValue& pin : list())
        for (const std::string& p : pin.validate()) problems.push_back(p);
    return problems;
}
void FreezeBook::setAll(
    std::map<std::pair<FixtureId, std::string>, FrozenValue> all) {
    frozen_.clear();
    for (auto& [key, pin] : all)
        freezeKey(pin.fixture, pin.attribute, pin.value, pin.label);
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog15Desk::desk() {
    return prog14.prog13.prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5
        .prog4.prog3.desk;
}
const prog2::ProgrammerDesk& Prog15Desk::desk() const {
    return prog14.prog13.prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5
        .prog4.prog3.desk;
}
void Prog15Desk::journal(const std::string& kind, const std::string& label,
                         std::size_t applied, std::size_t skipped, bool ok) {
    prog14.prog13.prog12.prog11.prog10.prog9.prog8.prog7.prog6.prog5.journal
        .record(kind, label, "", applied, skipped, ok);
}
EditReport15 Prog15Desk::writePlan(const ValueMap& plan,
                                   prog14::ProvenanceSource source,
                                   const std::string& label, bool merge) {
    EditReport15 report;
    report.blind = desk().blind();
    if (plan.empty()) {
        report.skippedOther = 1;
        return report;
    }
    return fromReport14(prog14.applyValues(plan, merge, source, label));
}
EditReport15 Prog15Desk::setAttribute(const std::string& attribute,
                                      double value, double fade,
                                      double delay) {
    return fromReport14(prog14.setAttribute(attribute, value, fade, delay));
}
EditReport15 Prog15Desk::applyValues(const ValueMap& values, bool merge) {
    return fromReport14(prog14.applyValues(values, merge));
}

EditReport15 Prog15Desk::setSlotSelection(const std::string& attribute,
                                          const std::string& name) {
    ValueMap plan = slots.planSet(desk().activeProgrammer().selection().ids(),
                                  attribute, name);
    EditReport15 report = writePlan(plan, prog14::ProvenanceSource::Preset,
                                    trim(name));
    journal("slots", "set " + prog2::normalizeAttr(attribute) + " " +
                         trim(name),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}
EditReport15 Prog15Desk::stepSlotSelection(const std::string& attribute,
                                           int direction, bool wrap) {
    const std::vector<FixtureId>& selection =
        desk().activeProgrammer().selection().ids();
    ValueMap plan = slots.planStep(desk().activeProgrammer().allValues(),
                                   selection, attribute, direction, wrap);
    std::size_t planned = countKeys(plan);
    EditReport15 report = writePlan(plan, prog14::ProvenanceSource::Preset,
                                    "step");
    if (planned < selection.size())
        report.skippedOther += selection.size() - planned;
    journal("slots", "step " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}
EditReport15 Prog15Desk::snapSlotSelection(const std::string& attribute) {
    const std::vector<FixtureId>& selection =
        desk().activeProgrammer().selection().ids();
    ValueMap plan = slots.planSnap(desk().activeProgrammer().allValues(),
                                   selection, attribute);
    std::size_t planned = countKeys(plan);
    EditReport15 report = writePlan(plan, prog14::ProvenanceSource::Preset,
                                    "snap");
    if (planned < selection.size())
        report.skippedOther += selection.size() - planned;
    journal("slots", "snap " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}
std::vector<std::optional<WheelSlot>> Prog15Desk::selectionSlots(
    const std::string& attribute) const {
    std::string attr = prog2::normalizeAttr(attribute);
    ValueMap current = desk().activeProgrammer().allValues();
    std::vector<std::optional<WheelSlot>> out;
    for (FixtureId id : desk().activeProgrammer().selection().ids()) {
        std::optional<WheelSlot> slot;
        if (auto it = current.find(id); it != current.end())
            if (auto jt = it->second.find(attr); jt != it->second.end())
                slot = slots.slotAt(attr, jt->second);
        out.push_back(slot);
    }
    return out;
}

ValueMap Prog15Desk::previewInhibited() const {
    return inhibits.applyTo(desk().activeProgrammer().activeValues());
}
EditReport15 Prog15Desk::bakeInhibits() {
    ValueMap plan = inhibits.applyTo(desk().activeProgrammer().activeValues(),
                                     true);
    EditReport15 report = writePlan(plan, prog14::ProvenanceSource::Manual,
                                    "inhibit bake");
    journal("inhibits", "bake", report.applied, report.skipped(),
            report.applied > 0);
    return report;
}
bool Prog15Desk::setInhibitLevel(int id, double level, bool force) {
    bool ok = inhibits.setLevel(id, level, force);
    const Inhibit* inhibit = inhibits.find(id);
    journal("inhibits",
            "level " + (inhibit ? inhibit->name : std::to_string(id)),
            ok ? 1 : 0, ok ? 0 : 1, ok);
    return ok;
}

std::size_t Prog15Desk::distributePhaseSelection(PhaseMode mode,
                                                 double cycles, int blockSize,
                                                 unsigned seed) {
    std::size_t assigned = phase.distribute(
        desk().activeProgrammer().selection().ids(), mode, cycles, blockSize,
        seed);
    journal("phase", "distribute " + phaseModeName(mode), assigned, 0,
            assigned > 0);
    return assigned;
}
EditReport15 Prog15Desk::applyPhase(const std::string& attribute, double beat,
                                    Waveform wave, double low, double high) {
    const std::vector<FixtureId>& selection =
        desk().activeProgrammer().selection().ids();
    ValueMap plan = phase.planValues(attribute, beat, wave, low, high,
                                     selection);
    std::size_t planned = countKeys(plan);
    EditReport15 report = writePlan(plan, prog14::ProvenanceSource::Effect,
                                    waveformName(wave));
    if (!selection.empty() && planned < selection.size())
        report.skippedOther += selection.size() - planned;
    journal("phase", "apply " + prog2::normalizeAttr(attribute),
            report.applied, report.skipped(), report.applied > 0);
    return report;
}
std::optional<double> Prog15Desk::tap(double tSeconds) {
    std::optional<double> bpm = phase.tapTempo.tap(tSeconds);
    if (bpm) phase.adoptTapBpm();
    journal("phase", "tap", bpm ? 1 : 0, bpm ? 0 : 1, bpm.has_value());
    return bpm;
}

std::size_t Prog15Desk::captureCompareA(const std::string& label) {
    std::size_t keys =
        compare.captureA(desk().activeProgrammer().activeValues(), label);
    journal("compare", "capture A " + label, keys, 0, true);
    return keys;
}
std::size_t Prog15Desk::captureCompareB(const std::string& label) {
    std::size_t keys =
        compare.captureB(desk().activeProgrammer().activeValues(), label);
    journal("compare", "capture B " + label, keys, 0, true);
    return keys;
}
EditReport15 Prog15Desk::applyBlend(double t, BlendMode mode, bool merge) {
    ValueMap plan = compare.blend(t, mode);
    EditReport15 report = writePlan(plan, prog14::ProvenanceSource::Manual,
                                    "A/B blend", merge);
    journal("compare", "blend " + blendModeName(mode), report.applied,
            report.skipped(), report.applied > 0);
    return report;
}
void Prog15Desk::swapCompare() {
    compare.swap();
    journal("compare", "swap", 1, 0, true);
}

std::size_t Prog15Desk::freezeSelection(const std::string& attribute,
                                        const std::string& label) {
    std::string attr = prog2::normalizeAttr(attribute);
    ValueMap active = desk().activeProgrammer().activeValues();
    ValueMap plan;
    for (FixtureId id : desk().activeProgrammer().selection().ids()) {
        auto it = active.find(id);
        if (it == active.end()) continue;
        for (const auto& [name, value] : it->second)
            if (attr.empty() || name == attr) plan[id][name] = value;
    }
    std::size_t pinned = freeze.freeze(plan, label);
    journal("freeze", "selection " + label, pinned, 0, pinned > 0);
    return pinned;
}
std::size_t Prog15Desk::freezeProgrammer(const std::string& label) {
    std::size_t pinned =
        freeze.freeze(desk().activeProgrammer().activeValues(), label);
    journal("freeze", "programmer " + label, pinned, 0, pinned > 0);
    return pinned;
}
std::vector<FreezeDrift> Prog15Desk::frozenDrift(double epsilon) const {
    return freeze.drift(desk().activeProgrammer().activeValues(), epsilon);
}
EditReport15 Prog15Desk::reassertFrozen(bool onlyDrifted) {
    ValueMap plan = freeze.planReassert(
        desk().activeProgrammer().activeValues(), onlyDrifted);
    EditReport15 report = writePlan(plan, prog14::ProvenanceSource::Manual,
                                    "freeze reassert");
    journal("freeze", "reassert", report.applied, report.skipped(),
            report.applied > 0);
    return report;
}

std::vector<std::string> Prog15Desk::validateAll(double loopDuration) const {
    std::vector<std::string> problems = prog14.validateAll(loopDuration);
    for (const std::string& p : slots.validate())
        problems.push_back("slots: " + p);
    for (const std::string& p : inhibits.validate())
        problems.push_back("inhibits: " + p);
    for (const std::string& p : phase.validate())
        problems.push_back("phase: " + p);
    for (const std::string& p : compare.validate())
        problems.push_back("compare: " + p);
    for (const std::string& p : freeze.validate())
        problems.push_back("freeze: " + p);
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
Json keyJson(FixtureId fixture, const std::string& attribute) {
    Json j = Json::makeObject();
    j.object["fixture"] = Json::makeNumber(fixture);
    j.object["attribute"] = Json::makeString(attribute);
    return j;
}
} // namespace

namespace {
Json valuesJson(const ValueMap& values) {
    Json list = Json::makeArray();
    for (const auto& [fixture, attrs] : values)
        for (const auto& [attr, value] : attrs) {
            Json j = keyJson(fixture, attr);
            j.object["value"] = Json::makeNumber(value);
            list.array.push_back(std::move(j));
        }
    return list;
}
ValueMap valuesFromJson(const Json* list) {
    ValueMap out;
    if (list == nullptr || list->type != Json::Type::Array) return out;
    for (const Json& item : list->array) {
        FixtureId fixture = 0;
        std::string attr;
        double value = 0.0;
        if (const Json* v = item.find("fixture"))
            fixture = static_cast<FixtureId>(v->num());
        if (const Json* v = item.find("attribute")) attr = v->text();
        if (const Json* v = item.find("value")) value = v->num();
        if (prog2::validFixture(fixture) &&
            !prog2::normalizeAttr(attr).empty())
            out[fixture][prog2::normalizeAttr(attr)] = value;
    }
    return out;
}
Json idArrayJson(const std::vector<FixtureId>& ids) {
    Json list = Json::makeArray();
    for (FixtureId id : ids) list.array.push_back(Json::makeNumber(id));
    return list;
}
std::vector<FixtureId> idArrayFromJson(const Json* list) {
    std::vector<FixtureId> out;
    if (list == nullptr || list->type != Json::Type::Array) return out;
    for (const Json& id : list->array)
        out.push_back(static_cast<FixtureId>(id.num()));
    return out;
}
} // namespace

std::string Prog15Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(15);
    root.object["prog14"] = Json::makeString(prog14.toJson());

    Json slotsJson = Json::makeArray();
    for (const auto& [attr, wheel] : slots.all())
        for (const WheelSlot& slot : wheel) {
            Json j = Json::makeObject();
            j.object["attribute"] = Json::makeString(slot.attribute);
            j.object["name"] = Json::makeString(slot.name);
            j.object["center"] = Json::makeNumber(slot.center);
            j.object["width"] = Json::makeNumber(slot.width);
            j.object["notes"] = Json::makeString(slot.notes);
            slotsJson.array.push_back(std::move(j));
        }
    root.object["slots"] = std::move(slotsJson);

    Json inhibitsJson = Json::makeObject();
    inhibitsJson.object["combine"] =
        Json::makeString(inhibitCombineName(inhibits.combine));
    Json inhibitList = Json::makeArray();
    for (const Inhibit& inhibit : inhibits.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(inhibit.id);
        j.object["name"] = Json::makeString(inhibit.name);
        j.object["fixtures"] = idArrayJson(std::vector<FixtureId>(
            inhibit.fixtures.begin(), inhibit.fixtures.end()));
        j.object["attribute"] = Json::makeString(inhibit.attribute);
        j.object["level"] = Json::makeNumber(inhibit.level);
        j.object["enabled"] = Json::makeBool(inhibit.enabled);
        j.object["locked"] = Json::makeBool(inhibit.locked);
        j.object["notes"] = Json::makeString(inhibit.notes);
        inhibitList.array.push_back(std::move(j));
    }
    inhibitsJson.object["list"] = std::move(inhibitList);
    root.object["inhibits"] = std::move(inhibitsJson);

    Json phaseJson = Json::makeObject();
    phaseJson.object["bpm"] = Json::makeNumber(phase.bpm);
    Json phaseList = Json::makeArray();
    for (const auto& [fixture, value] : phase.all()) {
        Json j = Json::makeObject();
        j.object["fixture"] = Json::makeNumber(fixture);
        j.object["phase"] = Json::makeNumber(value);
        phaseList.array.push_back(std::move(j));
    }
    phaseJson.object["phases"] = std::move(phaseList);
    Json tapJson = Json::makeObject();
    Json taps = Json::makeArray();
    for (double t : phase.tapTempo.taps())
        taps.array.push_back(Json::makeNumber(t));
    tapJson.object["taps"] = std::move(taps);
    tapJson.object["gapReset"] =
        Json::makeNumber(phase.tapTempo.gapResetSeconds);
    tapJson.object["window"] =
        Json::makeNumber(static_cast<double>(phase.tapTempo.window));
    phaseJson.object["tapTempo"] = std::move(tapJson);
    root.object["phase"] = std::move(phaseJson);

    Json compareJson = Json::makeObject();
    compareJson.object["hasA"] = Json::makeBool(compare.hasA());
    compareJson.object["labelA"] = Json::makeString(compare.labelA);
    compareJson.object["a"] = valuesJson(compare.a());
    compareJson.object["hasB"] = Json::makeBool(compare.hasB());
    compareJson.object["labelB"] = Json::makeString(compare.labelB);
    compareJson.object["b"] = valuesJson(compare.b());
    root.object["compare"] = std::move(compareJson);

    Json freezeJson = Json::makeArray();
    for (const FrozenValue& pin : freeze.list()) {
        Json j = keyJson(pin.fixture, pin.attribute);
        j.object["value"] = Json::makeNumber(pin.value);
        j.object["label"] = Json::makeString(pin.label);
        freezeJson.array.push_back(std::move(j));
    }
    root.object["freeze"] = std::move(freezeJson);

    std::string out;
    dumpJsonInto(root, out);
    return out;
}

bool Prog15Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog15: malformed JSON");
    const Json* prog14Json = root->find("prog14");
    if (prog14Json == nullptr || prog14Json->type != Json::Type::String)
        return fail("prog15: missing prog14 document");

    // Build into a scratch desk first: malformed input (including
    // a malformed nested prog14 document) mutates nothing.
    Prog15Desk scratch;
    std::string nestedError;
    if (!scratch.prog14.fromJson(prog14Json->str, &nestedError))
        return fail("prog15: nested prog14 invalid: " + nestedError);

    if (const Json* list = root->find("slots");
        list && list->type == Json::Type::Array) {
        std::map<std::string, std::vector<WheelSlot>> all;
        for (const Json& item : list->array) {
            WheelSlot slot;
            if (const Json* v = item.find("attribute"))
                slot.attribute = v->text();
            if (const Json* v = item.find("name")) slot.name = v->text();
            if (const Json* v = item.find("center")) slot.center = v->num();
            if (const Json* v = item.find("width")) slot.width = v->num();
            if (const Json* v = item.find("notes")) slot.notes = v->text();
            all[slot.attribute].push_back(std::move(slot));
        }
        scratch.slots.setAll(std::move(all));
    }
    if (const Json* inhibitsJson = root->find("inhibits");
        inhibitsJson && inhibitsJson->type == Json::Type::Object) {
        InhibitCombine combine = InhibitCombine::Product;
        if (const Json* v = inhibitsJson->find("combine"))
            if (auto parsed = inhibitCombineFromName(v->text()))
                combine = *parsed;
        std::map<int, Inhibit> all;
        if (const Json* list = inhibitsJson->find("list");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) {
                Inhibit inhibit;
                if (const Json* v = item.find("id"))
                    inhibit.id = static_cast<int>(v->num());
                if (const Json* v = item.find("name"))
                    inhibit.name = v->text();
                for (FixtureId id : idArrayFromJson(item.find("fixtures")))
                    inhibit.fixtures.insert(id);
                if (const Json* v = item.find("attribute"))
                    inhibit.attribute = v->text();
                if (const Json* v = item.find("level"))
                    inhibit.level = v->num(1.0);
                if (const Json* v = item.find("enabled"))
                    inhibit.enabled = v->flag(true);
                if (const Json* v = item.find("locked"))
                    inhibit.locked = v->flag();
                if (const Json* v = item.find("notes"))
                    inhibit.notes = v->text();
                all[inhibit.id] = std::move(inhibit);
            }
        scratch.inhibits.setAll(std::move(all), combine);
    }
    if (const Json* phaseJson = root->find("phase");
        phaseJson && phaseJson->type == Json::Type::Object) {
        double bpm = 120.0;
        if (const Json* v = phaseJson->find("bpm")) bpm = v->num(120.0);
        std::map<FixtureId, double> phases;
        if (const Json* list = phaseJson->find("phases");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) {
                FixtureId fixture = 0;
                double value = 0.0;
                if (const Json* v = item.find("fixture"))
                    fixture = static_cast<FixtureId>(v->num());
                if (const Json* v = item.find("phase")) value = v->num();
                phases[fixture] = value;
            }
        scratch.phase.setAll(std::move(phases), bpm);
        if (const Json* tapJson = phaseJson->find("tapTempo");
            tapJson && tapJson->type == Json::Type::Object) {
            std::vector<double> taps;
            if (const Json* list = tapJson->find("taps");
                list && list->type == Json::Type::Array)
                for (const Json& t : list->array) taps.push_back(t.num());
            double gapReset = 2.5;
            if (const Json* v = tapJson->find("gapReset"))
                gapReset = v->num(2.5);
            std::size_t window = 8;
            if (const Json* v = tapJson->find("window"))
                window = static_cast<std::size_t>(std::max(0.0, v->num(8)));
            scratch.phase.tapTempo.setAll(std::move(taps), gapReset, window);
        }
    }
    if (const Json* compareJson = root->find("compare");
        compareJson && compareJson->type == Json::Type::Object) {
        bool hasA = false, hasB = false;
        std::string labelA, labelB;
        if (const Json* v = compareJson->find("hasA")) hasA = v->flag();
        if (const Json* v = compareJson->find("labelA")) labelA = v->text();
        if (const Json* v = compareJson->find("hasB")) hasB = v->flag();
        if (const Json* v = compareJson->find("labelB")) labelB = v->text();
        scratch.compare.setAll(valuesFromJson(compareJson->find("a")), hasA,
                               std::move(labelA),
                               valuesFromJson(compareJson->find("b")), hasB,
                               std::move(labelB));
    }
    if (const Json* list = root->find("freeze");
        list && list->type == Json::Type::Array) {
        std::map<std::pair<FixtureId, std::string>, FrozenValue> all;
        for (const Json& item : list->array) {
            FrozenValue pin;
            if (const Json* v = item.find("fixture"))
                pin.fixture = static_cast<FixtureId>(v->num());
            if (const Json* v = item.find("attribute"))
                pin.attribute = v->text();
            if (const Json* v = item.find("value")) pin.value = v->num();
            if (const Json* v = item.find("label")) pin.label = v->text();
            all[{pin.fixture, pin.attribute}] = pin;
        }
        scratch.freeze.setAll(std::move(all));
    }

    *this = std::move(scratch);
    if (error) error->clear();
    return true;
}

} // namespace lumen::prog15

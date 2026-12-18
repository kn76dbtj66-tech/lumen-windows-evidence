// LUMEN prog10 implementation. See include/lumen/prog10/prog10.hpp.
#include "lumen/prog10/prog10.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sstream>

namespace lumen::prog10 {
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
template <typename Map>
std::optional<int> nextFree(const Map& map, int from) {
    for (int id = std::max(from, 1); id < std::numeric_limits<int>::max();
         ++id)
        if (map.count(id) == 0) return id;
    return std::nullopt;
}
bool nameTaken(const std::vector<std::string>& names, const std::string& name,
               const std::string& exceptLower = "") {
    std::string wanted = lower(trim(name));
    if (wanted.empty()) return true;
    for (const std::string& existing : names)
        if (lower(existing) == wanted && wanted != exceptLower) return true;
    return false;
}
std::optional<FeatureGroup> featureFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (FeatureGroup f : {FeatureGroup::Dimmer, FeatureGroup::Position,
                           FeatureGroup::Color, FeatureGroup::Beam,
                           FeatureGroup::Focus, FeatureGroup::Control,
                           FeatureGroup::Other})
        if (prog2::featureName(f) == n) return f;
    return std::nullopt;
}
Timing saneTiming(Timing t) {
    t.fade = prog2::clampTime(t.fade);
    t.delay = prog2::clampTime(t.delay);
    return t;
}
ValueMap sanitiseValues(const ValueMap& in) {
    ValueMap out;
    for (const auto& [id, attrs] : in) {
        if (!prog2::validFixture(id)) continue;
        for (const auto& [attr, value] : attrs) {
            std::string name = prog2::normalizeAttr(attr);
            if (!name.empty()) out[id][name] = prog2::clamp01(value);
        }
    }
    return out;
}

} // namespace

// ======================================================== channel functions
bool ChannelFunction::contains(double value, bool topInclusive) const {
    double v = prog2::clamp01(value);
    if (v < lo) return false;
    return topInclusive ? v <= hi : v < hi;
}

std::string snapModeName(SnapMode m) {
    switch (m) {
        case SnapMode::Centre: return "centre";
        case SnapMode::LowEdge: return "low-edge";
        case SnapMode::HighEdge: return "high-edge";
        case SnapMode::NearestEdge: return "nearest-edge";
        case SnapMode::KeepIfInside: return "keep-if-inside";
    }
    return "centre";
}
std::optional<SnapMode> snapModeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (SnapMode m : {SnapMode::Centre, SnapMode::LowEdge,
                       SnapMode::HighEdge, SnapMode::NearestEdge,
                       SnapMode::KeepIfInside})
        if (snapModeName(m) == n) return m;
    return std::nullopt;
}

namespace {
bool rangesOverlap(const ChannelFunction& a, const ChannelFunction& b) {
    // Shared edges are fine ([lo,hi) semantics); interior overlap is not.
    return a.lo < b.hi && b.lo < a.hi;
}
std::optional<ChannelFunction> sanitiseFunction(ChannelFunction fn) {
    fn.attribute = prog2::normalizeAttr(fn.attribute);
    fn.label = trim(fn.label);
    if (fn.attribute.empty() || fn.label.empty()) return std::nullopt;
    if (!finite(fn.lo) || !finite(fn.hi)) return std::nullopt;
    fn.lo = prog2::clamp01(fn.lo);
    fn.hi = prog2::clamp01(fn.hi);
    if (fn.lo > fn.hi) return std::nullopt;
    if (fn.snapValue) {
        if (!finite(*fn.snapValue)) return std::nullopt;
        fn.snapValue = prog2::clamp01(*fn.snapValue);
    }
    return fn;
}
void sortFunctions(std::vector<ChannelFunction>& list) {
    std::sort(list.begin(), list.end(),
              [](const ChannelFunction& a, const ChannelFunction& b) {
                  if (a.lo != b.lo) return a.lo < b.lo;
                  if (a.hi != b.hi) return a.hi < b.hi;
                  return lower(a.label) < lower(b.label);
              });
}
} // namespace

bool FunctionBook::add(ChannelFunction function, bool replace) {
    auto clean = sanitiseFunction(std::move(function));
    if (!clean) return false;
    auto& list = byAttribute_[clean->attribute];
    bool clash = false;
    for (const ChannelFunction& existing : list)
        if (rangesOverlap(*clean, existing) ||
            lower(existing.label) == lower(clean->label))
            clash = true;
    if (clash && !replace) {
        if (list.empty()) byAttribute_.erase(clean->attribute);
        return false;
    }
    if (clash)
        list.erase(std::remove_if(list.begin(), list.end(),
                                  [&](const ChannelFunction& existing) {
                                      return rangesOverlap(*clean, existing) ||
                                             lower(existing.label) ==
                                                 lower(clean->label);
                                  }),
                   list.end());
    list.push_back(*clean);
    sortFunctions(list);
    return true;
}
bool FunctionBook::remove(const std::string& attribute,
                          const std::string& label) {
    auto it = byAttribute_.find(prog2::normalizeAttr(attribute));
    if (it == byAttribute_.end()) return false;
    std::string wanted = lower(trim(label));
    auto before = it->second.size();
    it->second.erase(
        std::remove_if(it->second.begin(), it->second.end(),
                       [&](const ChannelFunction& fn) {
                           return lower(fn.label) == wanted;
                       }),
        it->second.end());
    bool removed = it->second.size() != before;
    if (it->second.empty()) byAttribute_.erase(it);
    return removed;
}
void FunctionBook::clear(const std::string& attribute) {
    if (attribute.empty()) {
        byAttribute_.clear();
        return;
    }
    byAttribute_.erase(prog2::normalizeAttr(attribute));
}
std::size_t FunctionBook::installDefaults() {
    std::size_t added = 0;
    auto put = [&](const char* attr, const char* label, double lo, double hi) {
        ChannelFunction fn;
        fn.attribute = attr;
        fn.label = label;
        fn.lo = lo;
        fn.hi = hi;
        if (add(fn)) ++added;
    };
    put("shutter", "closed", 0.0, 0.05);
    put("shutter", "open", 0.05, 0.55);
    put("shutter", "strobe slow", 0.55, 0.75);
    put("shutter", "strobe fast", 0.75, 0.95);
    put("shutter", "random strobe", 0.95, 1.0);
    put("strobe", "off", 0.0, 0.05);
    put("strobe", "slow", 0.05, 0.5);
    put("strobe", "fast", 0.5, 1.0);
    for (int i = 0; i < 8; ++i) {
        std::string label = i == 0 ? "open" : "gobo " + std::to_string(i);
        put("gobo", label.c_str(), i / 8.0, (i + 1) / 8.0);
    }
    put("prism", "out", 0.0, 0.5);
    put("prism", "in", 0.5, 1.0);
    put("iris", "closed", 0.0, 0.05);
    put("iris", "open", 0.05, 1.0);
    return added;
}
std::vector<ChannelFunction> FunctionBook::functions(
    const std::string& attribute) const {
    auto it = byAttribute_.find(prog2::normalizeAttr(attribute));
    return it == byAttribute_.end() ? std::vector<ChannelFunction>{}
                                    : it->second;
}
std::set<std::string> FunctionBook::attributes() const {
    std::set<std::string> out;
    for (const auto& [attr, list] : byAttribute_)
        if (!list.empty()) out.insert(attr);
    return out;
}
std::size_t FunctionBook::size() const {
    std::size_t n = 0;
    for (const auto& [attr, list] : byAttribute_) n += list.size();
    return n;
}
std::optional<ChannelFunction> FunctionBook::find(
    const std::string& attribute, double value) const {
    auto list = functions(attribute);
    double v = prog2::clamp01(value);
    for (std::size_t i = 0; i < list.size(); ++i)
        if (list[i].contains(v, i + 1 == list.size())) return list[i];
    return std::nullopt;
}
std::optional<std::string> FunctionBook::labelFor(
    const std::string& attribute, double value) const {
    auto fn = find(attribute, value);
    if (!fn) return std::nullopt;
    return fn->label;
}
std::optional<ChannelFunction> FunctionBook::nearest(
    const std::string& attribute, double value) const {
    auto list = functions(attribute);
    if (list.empty()) return std::nullopt;
    double v = prog2::clamp01(value);
    const ChannelFunction* best = nullptr;
    double bestDistance = std::numeric_limits<double>::max();
    for (const ChannelFunction& fn : list) {
        double distance = v < fn.lo ? fn.lo - v : (v > fn.hi ? v - fn.hi : 0.0);
        if (distance < bestDistance - 1e-12) {
            bestDistance = distance;
            best = &fn;
        }
    }
    return *best;
}
std::optional<double> FunctionBook::snap(const std::string& attribute,
                                         double value, SnapMode mode) const {
    auto fn = nearest(attribute, value);
    if (!fn) return std::nullopt;
    double v = prog2::clamp01(value);
    switch (mode) {
        case SnapMode::Centre: return fn->snapTarget();
        case SnapMode::LowEdge: return fn->lo;
        case SnapMode::HighEdge:
            // hi itself belongs to the next range; nudge inside.
            return fn->hi >= 1.0 ? 1.0 : std::max(fn->lo, fn->hi - 1e-6);
        case SnapMode::NearestEdge:
            return (v - fn->lo <= fn->hi - v) ? fn->lo
                                              : snap(attribute, value,
                                                     SnapMode::HighEdge);
        case SnapMode::KeepIfInside: {
            auto inside = find(attribute, value);
            return inside ? v : fn->snapTarget();
        }
    }
    return fn->snapTarget();
}
std::optional<double> FunctionBook::step(const std::string& attribute,
                                         double value, int direction,
                                         bool wrap) const {
    auto list = functions(attribute);
    if (list.empty() || direction == 0) return std::nullopt;
    double v = prog2::clamp01(value);
    if (direction > 0) {
        for (const ChannelFunction& fn : list)
            if (fn.lo > v + 1e-12) return fn.snapTarget();
        // Inside/above the topmost range.
        if (wrap) return list.front().snapTarget();
        return std::nullopt;
    }
    for (auto it = list.rbegin(); it != list.rend(); ++it)
        if (it->hi <= v + 1e-12 && it->lo < v - 1e-12)
            return it->snapTarget();
    if (wrap) return list.back().snapTarget();
    return std::nullopt;
}
std::vector<std::pair<double, double>> FunctionBook::gaps(
    const std::string& attribute) const {
    std::vector<std::pair<double, double>> out;
    double cursor = 0.0;
    for (const ChannelFunction& fn : functions(attribute)) {
        if (fn.lo > cursor + 1e-12) out.emplace_back(cursor, fn.lo);
        cursor = std::max(cursor, fn.hi);
    }
    if (cursor < 1.0 - 1e-12) out.emplace_back(cursor, 1.0);
    return out;
}
double FunctionBook::coverage(const std::string& attribute) const {
    double covered = 0.0;
    for (const ChannelFunction& fn : functions(attribute))
        covered += fn.hi - fn.lo;
    return prog2::clamp01(covered);
}
std::vector<ChannelFunction> FunctionBook::search(
    const std::string& needle) const {
    std::vector<ChannelFunction> out;
    for (const auto& [attr, list] : byAttribute_)
        for (const ChannelFunction& fn : list)
            if (containsText(fn.attribute, needle) ||
                containsText(fn.label, needle) ||
                containsText(fn.notes, needle))
                out.push_back(fn);
    return out;
}
std::vector<std::string> FunctionBook::validate() const {
    std::vector<std::string> problems;
    for (const auto& [attr, list] : byAttribute_) {
        std::set<std::string> labels;
        for (std::size_t i = 0; i < list.size(); ++i) {
            const ChannelFunction& fn = list[i];
            if (fn.attribute != attr || attr.empty())
                problems.push_back("channel function '" + fn.label +
                                   "' filed under wrong attribute");
            if (fn.label.empty() || fn.lo > fn.hi || fn.lo < 0.0 ||
                fn.hi > 1.0)
                problems.push_back("channel function '" + fn.label + "' (" +
                                   attr + ") has an invalid range");
            if (!labels.insert(lower(fn.label)).second)
                problems.push_back("duplicate channel function label '" +
                                   fn.label + "' for " + attr);
            if (i > 0 && rangesOverlap(list[i - 1], fn))
                problems.push_back("channel functions '" + list[i - 1].label +
                                   "' and '" + fn.label + "' overlap on " +
                                   attr);
            if (fn.snapValue &&
                (*fn.snapValue < fn.lo || *fn.snapValue > fn.hi))
                problems.push_back("channel function '" + fn.label + "' (" +
                                   attr + ") snap value outside its range");
        }
    }
    return problems;
}
void FunctionBook::setAll(
    std::map<std::string, std::vector<ChannelFunction>> all) {
    byAttribute_.clear();
    for (auto& [attr, list] : all)
        for (ChannelFunction& fn : list) {
            if (fn.attribute.empty()) fn.attribute = attr;
            add(fn);  // sanitises, drops overlaps/duplicates
        }
}

SnapReport snapValues(const ValueMap& values, const FunctionBook& book,
                      SnapMode mode,
                      const std::set<std::string>& attributes) {
    SnapReport report;
    std::set<std::string> wanted;
    for (const std::string& attr : attributes)
        wanted.insert(prog2::normalizeAttr(attr));
    for (const auto& [id, attrs] : sanitiseValues(values))
        for (const auto& [attr, value] : attrs) {
            if (!wanted.empty() && wanted.count(attr) == 0) {
                report.values[id][attr] = value;
                continue;
            }
            auto snapped = book.snap(attr, value, mode);
            if (!snapped) {
                ++report.noFunction;
                report.values[id][attr] = value;
            } else if (std::abs(*snapped - value) <= 1e-12) {
                ++report.unchanged;
                report.values[id][attr] = value;
            } else {
                ++report.snapped;
                report.values[id][attr] = *snapped;
            }
        }
    return report;
}
std::map<std::pair<FixtureId, std::string>, std::string> describeValues(
    const ValueMap& values, const FunctionBook& book) {
    std::map<std::pair<FixtureId, std::string>, std::string> out;
    for (const auto& [id, attrs] : sanitiseValues(values))
        for (const auto& [attr, value] : attrs)
            if (auto label = book.labelFor(attr, value))
                out[{id, attr}] = *label;
    return out;
}

// ============================================================ merge modes
std::string mergeModeName(MergeMode m) {
    switch (m) {
        case MergeMode::Ltp: return "ltp";
        case MergeMode::Htp: return "htp";
        case MergeMode::Lowest: return "lowest";
    }
    return "ltp";
}
std::optional<MergeMode> mergeModeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (MergeMode m : {MergeMode::Ltp, MergeMode::Htp, MergeMode::Lowest})
        if (mergeModeName(m) == n) return m;
    return std::nullopt;
}

bool MergeModes::setAttribute(const std::string& attribute, MergeMode mode) {
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty()) return false;
    byAttribute_[attr] = mode;
    return true;
}
bool MergeModes::clearAttribute(const std::string& attribute) {
    return byAttribute_.erase(prog2::normalizeAttr(attribute)) > 0;
}
void MergeModes::setFeature(FeatureGroup feature, MergeMode mode) {
    byFeature_[feature] = mode;
}
bool MergeModes::clearFeature(FeatureGroup feature) {
    return byFeature_.erase(feature) > 0;
}
MergeMode MergeModes::modeFor(const std::string& attribute) const {
    std::string attr = prog2::normalizeAttr(attribute);
    auto it = byAttribute_.find(attr);
    if (it != byAttribute_.end()) return it->second;
    FeatureGroup feature = prog2::featureOf(attr);
    auto fit = byFeature_.find(feature);
    if (fit != byFeature_.end()) return fit->second;
    if (default_) return *default_;
    return feature == FeatureGroup::Dimmer ? MergeMode::Htp : MergeMode::Ltp;
}
std::vector<std::string> MergeModes::validate() const {
    std::vector<std::string> problems;
    for (const auto& [attr, mode] : byAttribute_)
        if (attr.empty() || prog2::normalizeAttr(attr) != attr)
            problems.push_back("merge mode for unnormalised attribute '" +
                               attr + "'");
    return problems;
}
void MergeModes::setOverrides(std::map<std::string, MergeMode> byAttribute,
                              std::map<FeatureGroup, MergeMode> byFeature,
                              std::optional<MergeMode> fallback) {
    byAttribute_.clear();
    for (const auto& [attr, mode] : byAttribute) setAttribute(attr, mode);
    byFeature_ = std::move(byFeature);
    default_ = fallback;
}

ValueMap mergeValues(const ValueMap& programmer, const ValueMap& base,
                     const MergeModes& modes, const ValueMap& parked) {
    ValueMap prog = sanitiseValues(programmer);
    ValueMap baseClean = sanitiseValues(base);
    ValueMap parkClean = sanitiseValues(parked);
    ValueMap out = baseClean;
    for (const auto& [id, attrs] : prog)
        for (const auto& [attr, value] : attrs) {
            auto bit = baseClean.find(id);
            bool inBase = bit != baseClean.end() && bit->second.count(attr);
            double baseValue = inBase ? bit->second.at(attr) : value;
            switch (modes.modeFor(attr)) {
                case MergeMode::Ltp: out[id][attr] = value; break;
                case MergeMode::Htp:
                    out[id][attr] = std::max(value, baseValue);
                    break;
                case MergeMode::Lowest:
                    out[id][attr] = std::min(value, baseValue);
                    break;
            }
        }
    for (const auto& [id, attrs] : parkClean)
        for (const auto& [attr, value] : attrs) out[id][attr] = value;
    return out;
}
std::size_t applyMergeToResolved(ResolvedMap& resolved,
                                 const ValueMap& base,
                                 const MergeModes& modes,
                                 const ValueMap& parked) {
    std::size_t changed = 0;
    for (const auto& [id, attrs] : sanitiseValues(base))
        for (const auto& [attr, baseValue] : attrs) {
            auto pit = parked.find(id);
            if (pit != parked.end() && pit->second.count(attr)) continue;
            MergeMode mode = modes.modeFor(attr);
            if (mode == MergeMode::Ltp) continue;
            auto fit = resolved.find(id);
            bool present =
                fit != resolved.end() && fit->second.count(attr) > 0;
            double current = present ? fit->second.at(attr).value : baseValue;
            bool baseWins = present && (mode == MergeMode::Htp
                                            ? baseValue > current + 1e-12
                                            : baseValue < current - 1e-12);
            if (!present || baseWins) {
                prog2::ResolvedValue resolvedValue;
                resolvedValue.value = baseValue;
                resolvedValue.source = prog2::ValueLayer::Base;
                resolvedValue.layerName =
                    mode == MergeMode::Htp ? "base+htp" : "base+lowest";
                resolved[id][attr] = resolvedValue;
                ++changed;
            }
        }
    return changed;
}

// ==================================================== recent values / MRU
RecentValues::RecentValues(std::size_t capacityPerAttribute) {
    setCapacity(capacityPerAttribute);
}
void RecentValues::setCapacity(std::size_t capacity) {
    capacity_ = std::clamp<std::size_t>(capacity, 1, 200);
    for (const auto& [attr, list] : byAttribute_) trimList(attr);
}
void RecentValues::setEpsilon(double epsilon) {
    epsilon_ = finite(epsilon) ? std::clamp(epsilon, 0.0, 0.1) : 0.001;
}
void RecentValues::trimList(const std::string& attribute) {
    auto it = byAttribute_.find(attribute);
    if (it == byAttribute_.end()) return;
    auto& list = it->second;
    // Favourites never trim; the rest keep the newest `capacity_`.
    std::size_t kept = 0;
    list.erase(std::remove_if(list.begin(), list.end(),
                              [&](const RecentEntry& entry) {
                                  if (entry.favourite) return false;
                                  return ++kept > capacity_;
                              }),
               list.end());
    if (list.empty()) byAttribute_.erase(it);
}
bool RecentValues::record(const std::string& attribute, double value,
                          std::string label) {
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty() || !finite(value)) return false;
    double v = prog2::clamp01(value);
    auto& list = byAttribute_[attr];
    for (std::size_t i = 0; i < list.size(); ++i) {
        if (std::abs(list[i].value - v) <= epsilon_) {
            RecentEntry entry = list[i];
            entry.value = v;
            ++entry.count;
            entry.seq = nextSeq_++;
            if (!trim(label).empty()) entry.label = trim(label);
            list.erase(list.begin() + static_cast<long>(i));
            list.insert(list.begin(), entry);
            return true;
        }
    }
    RecentEntry entry;
    entry.attribute = attr;
    entry.value = v;
    entry.count = 1;
    entry.seq = nextSeq_++;
    entry.label = trim(std::move(label));
    list.insert(list.begin(), entry);
    trimList(attr);
    return true;
}
std::vector<RecentEntry> RecentValues::list(
    const std::string& attribute) const {
    auto it = byAttribute_.find(prog2::normalizeAttr(attribute));
    return it == byAttribute_.end() ? std::vector<RecentEntry>{} : it->second;
}
std::set<std::string> RecentValues::attributes() const {
    std::set<std::string> out;
    for (const auto& [attr, list] : byAttribute_)
        if (!list.empty()) out.insert(attr);
    return out;
}
std::optional<double> RecentValues::lastValue(
    const std::string& attribute) const {
    auto entries = list(attribute);
    if (entries.empty()) return std::nullopt;
    return entries.front().value;
}
std::vector<RecentEntry> RecentValues::favourites(
    const std::string& attribute) const {
    std::vector<RecentEntry> out;
    std::string wanted = prog2::normalizeAttr(attribute);
    for (const auto& [attr, list] : byAttribute_) {
        if (!wanted.empty() && attr != wanted) continue;
        for (const RecentEntry& entry : list)
            if (entry.favourite) out.push_back(entry);
    }
    return out;
}
bool RecentValues::setFavourite(const std::string& attribute, double value,
                                bool favourite, std::string label) {
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty() || !finite(value)) return false;
    double v = prog2::clamp01(value);
    auto& list = byAttribute_[attr];
    for (RecentEntry& entry : list)
        if (std::abs(entry.value - v) <= epsilon_) {
            entry.favourite = favourite;
            if (!trim(label).empty()) entry.label = trim(label);
            trimList(attr);
            return true;
        }
    if (!favourite) {
        if (list.empty()) byAttribute_.erase(attr);
        return false;
    }
    RecentEntry entry;
    entry.attribute = attr;
    entry.value = v;
    entry.count = 0;  // pinned, never used yet
    entry.seq = nextSeq_++;
    entry.favourite = true;
    entry.label = trim(std::move(label));
    list.insert(list.begin(), entry);
    return true;
}
bool RecentValues::remove(const std::string& attribute, double value) {
    std::string attr = prog2::normalizeAttr(attribute);
    auto it = byAttribute_.find(attr);
    if (it == byAttribute_.end() || !finite(value)) return false;
    double v = prog2::clamp01(value);
    auto before = it->second.size();
    it->second.erase(
        std::remove_if(it->second.begin(), it->second.end(),
                       [&](const RecentEntry& entry) {
                           return std::abs(entry.value - v) <= epsilon_;
                       }),
        it->second.end());
    bool removed = it->second.size() != before;
    if (it->second.empty()) byAttribute_.erase(it);
    return removed;
}
void RecentValues::clear(const std::string& attribute,
                         bool keepFavourites) {
    if (attribute.empty() && !keepFavourites) {
        byAttribute_.clear();
        return;
    }
    std::string wanted = prog2::normalizeAttr(attribute);
    for (auto it = byAttribute_.begin(); it != byAttribute_.end();) {
        if (!wanted.empty() && it->first != wanted) {
            ++it;
            continue;
        }
        if (keepFavourites) {
            auto& list = it->second;
            list.erase(std::remove_if(list.begin(), list.end(),
                                      [](const RecentEntry& entry) {
                                          return !entry.favourite;
                                      }),
                       list.end());
        } else {
            it->second.clear();
        }
        if (it->second.empty())
            it = byAttribute_.erase(it);
        else
            ++it;
    }
}
std::vector<RecentEntry> RecentValues::mostUsed(
    const std::string& attribute, std::size_t limit) const {
    auto entries = list(attribute);
    std::sort(entries.begin(), entries.end(),
              [](const RecentEntry& a, const RecentEntry& b) {
                  if (a.count != b.count) return a.count > b.count;
                  return a.seq > b.seq;
              });
    if (entries.size() > limit) entries.resize(limit);
    return entries;
}
std::vector<RecentEntry> RecentValues::search(
    const std::string& needle) const {
    std::vector<RecentEntry> out;
    for (const auto& [attr, list] : byAttribute_)
        for (const RecentEntry& entry : list)
            if (containsText(entry.attribute, needle) ||
                containsText(entry.label, needle))
                out.push_back(entry);
    return out;
}
std::size_t RecentValues::size() const {
    std::size_t n = 0;
    for (const auto& [attr, list] : byAttribute_) n += list.size();
    return n;
}
std::size_t RecentValues::totalRecords() const {
    std::size_t n = 0;
    for (const auto& [attr, list] : byAttribute_)
        for (const RecentEntry& entry : list) n += entry.count;
    return n;
}
std::vector<std::string> RecentValues::validate() const {
    std::vector<std::string> problems;
    for (const auto& [attr, list] : byAttribute_) {
        std::size_t nonFavourites = 0;
        for (std::size_t i = 0; i < list.size(); ++i) {
            const RecentEntry& entry = list[i];
            if (entry.attribute != attr || attr.empty())
                problems.push_back("recent value filed under wrong "
                                   "attribute '" +
                                   attr + "'");
            if (entry.value < 0.0 || entry.value > 1.0)
                problems.push_back("recent " + attr + " value out of range");
            if (!entry.favourite) ++nonFavourites;
            for (std::size_t j = i + 1; j < list.size(); ++j)
                if (std::abs(entry.value - list[j].value) <= epsilon_)
                    problems.push_back("duplicate recent " + attr +
                                       " values within epsilon");
        }
        if (nonFavourites > capacity_)
            problems.push_back("recent " + attr + " list over capacity");
    }
    return problems;
}
void RecentValues::setAll(
    std::map<std::string, std::vector<RecentEntry>> all,
    std::uint64_t nextSeq) {
    byAttribute_.clear();
    std::uint64_t maxSeq = 0;
    for (auto& [attr, list] : all) {
        std::string cleanAttr = prog2::normalizeAttr(attr);
        if (cleanAttr.empty()) continue;
        for (RecentEntry& entry : list) {
            entry.attribute = cleanAttr;
            entry.value = prog2::clamp01(entry.value);
            entry.label = trim(entry.label);
            maxSeq = std::max(maxSeq, entry.seq);
            auto& target = byAttribute_[cleanAttr];
            bool duplicate = false;
            for (const RecentEntry& existing : target)
                if (std::abs(existing.value - entry.value) <= epsilon_)
                    duplicate = true;
            if (!duplicate) target.push_back(entry);
        }
        trimList(cleanAttr);
    }
    nextSeq_ = std::max<std::uint64_t>({nextSeq, maxSeq + 1, 1});
}

// ======================================================== timing palettes
std::optional<Timing> TimingPalette::timingFor(
    const std::string& attribute) const {
    std::string attr = prog2::normalizeAttr(attribute);
    auto it = perAttribute.find(attr);
    if (it != perAttribute.end()) return saneTiming(it->second);
    auto fit = perFeature.find(prog2::featureOf(attr));
    if (fit != perFeature.end()) return saneTiming(fit->second);
    if (fallback) return saneTiming(*fallback);
    return std::nullopt;
}
std::vector<std::string> TimingPalette::validate() const {
    std::vector<std::string> problems;
    std::string who = "timing palette '" + name + "'";
    if (id <= 0) problems.push_back(who + " has a non-positive id");
    if (trim(name).empty()) problems.push_back("timing palette has no name");
    if (perFeature.empty() && perAttribute.empty() && !fallback)
        problems.push_back(who + " defines no timing at all");
    auto checkTiming = [&](const Timing& t, const std::string& where) {
        if (!finite(t.fade) || !finite(t.delay) || t.fade < 0.0 ||
            t.delay < 0.0 || t.fade > 3600.0 || t.delay > 3600.0)
            problems.push_back(who + " has an invalid timing for " + where);
    };
    for (const auto& [feature, timing] : perFeature)
        checkTiming(timing, prog2::featureName(feature));
    for (const auto& [attr, timing] : perAttribute) {
        if (attr.empty() || prog2::normalizeAttr(attr) != attr)
            problems.push_back(who + " has an unnormalised attribute '" +
                               attr + "'");
        checkTiming(timing, attr);
    }
    if (fallback) checkTiming(*fallback, "default");
    return problems;
}
namespace {
Timing blendTiming(const Timing& a, const Timing& b, double t) {
    Timing out;
    out.fade = a.fade + (b.fade - a.fade) * t;
    out.delay = a.delay + (b.delay - a.delay) * t;
    return saneTiming(out);
}
TimingPalette sanitisePalette(TimingPalette palette) {
    palette.name = trim(palette.name);
    for (auto& [feature, timing] : palette.perFeature)
        timing = saneTiming(timing);
    std::map<std::string, Timing> cleanAttrs;
    for (const auto& [attr, timing] : palette.perAttribute) {
        std::string clean = prog2::normalizeAttr(attr);
        if (!clean.empty()) cleanAttrs[clean] = saneTiming(timing);
    }
    palette.perAttribute = std::move(cleanAttrs);
    if (palette.fallback) palette.fallback = saneTiming(*palette.fallback);
    return palette;
}
} // namespace
TimingPalette blendPalettes(const TimingPalette& a, const TimingPalette& b,
                            double t) {
    double mix = finite(t) ? std::clamp(t, 0.0, 1.0) : 0.0;
    TimingPalette out;
    out.name = a.name + " / " + b.name + " blend";
    std::set<FeatureGroup> features;
    for (const auto& [feature, timing] : a.perFeature) features.insert(feature);
    for (const auto& [feature, timing] : b.perFeature) features.insert(feature);
    for (FeatureGroup feature : features) {
        auto ait = a.perFeature.find(feature);
        auto bit = b.perFeature.find(feature);
        std::optional<Timing> ta =
            ait != a.perFeature.end() ? std::optional<Timing>(ait->second)
                                      : a.fallback;
        std::optional<Timing> tb =
            bit != b.perFeature.end() ? std::optional<Timing>(bit->second)
                                      : b.fallback;
        if (ta && tb)
            out.perFeature[feature] = blendTiming(*ta, *tb, mix);
        else if (ta)
            out.perFeature[feature] = saneTiming(*ta);
        else if (tb)
            out.perFeature[feature] = saneTiming(*tb);
    }
    std::set<std::string> attrs;
    for (const auto& [attr, timing] : a.perAttribute) attrs.insert(attr);
    for (const auto& [attr, timing] : b.perAttribute) attrs.insert(attr);
    for (const std::string& attr : attrs) {
        auto ta = a.timingFor(attr);
        auto tb = b.timingFor(attr);
        bool aOwn = a.perAttribute.count(attr) > 0;
        bool bOwn = b.perAttribute.count(attr) > 0;
        if (ta && tb && (aOwn || bOwn))
            out.perAttribute[attr] = blendTiming(*ta, *tb, mix);
        else if (aOwn && ta)
            out.perAttribute[attr] = saneTiming(*ta);
        else if (bOwn && tb)
            out.perAttribute[attr] = saneTiming(*tb);
    }
    if (a.fallback && b.fallback)
        out.fallback = blendTiming(*a.fallback, *b.fallback, mix);
    else if (a.fallback)
        out.fallback = saneTiming(*a.fallback);
    else if (b.fallback)
        out.fallback = saneTiming(*b.fallback);
    return out;
}
TimingPalette scalePalette(TimingPalette palette, double factor) {
    double scale = finite(factor) ? std::max(0.0, factor) : 1.0;
    auto apply = [&](Timing& t) {
        t.fade *= scale;
        t.delay *= scale;
        t = saneTiming(t);
    };
    for (auto& [feature, timing] : palette.perFeature) apply(timing);
    for (auto& [attr, timing] : palette.perAttribute) apply(timing);
    if (palette.fallback) apply(*palette.fallback);
    return palette;
}
TimingPalette capturePalette(const EntryMap& entries, int id,
                             std::string name, bool activeOnly) {
    TimingPalette palette;
    palette.id = id;
    palette.name = trim(std::move(name));
    std::map<FeatureGroup, std::pair<double, double>> sums;
    std::map<FeatureGroup, std::size_t> counts;
    double fadeSum = 0.0, delaySum = 0.0;
    std::size_t total = 0;
    for (const auto& [fixture, attrs] : entries) {
        if (!prog2::validFixture(fixture)) continue;
        for (const auto& [attr, entry] : attrs) {
            if (activeOnly && !entry.active) continue;
            std::string clean = prog2::normalizeAttr(attr);
            if (clean.empty()) continue;
            FeatureGroup feature = prog2::featureOf(clean);
            sums[feature].first += prog2::clampTime(entry.fade);
            sums[feature].second += prog2::clampTime(entry.delay);
            ++counts[feature];
            fadeSum += prog2::clampTime(entry.fade);
            delaySum += prog2::clampTime(entry.delay);
            ++total;
        }
    }
    for (const auto& [feature, count] : counts) {
        Timing timing;
        timing.fade = sums[feature].first / static_cast<double>(count);
        timing.delay = sums[feature].second / static_cast<double>(count);
        palette.perFeature[feature] = timing;
    }
    if (total > 0) {
        Timing timing;
        timing.fade = fadeSum / static_cast<double>(total);
        timing.delay = delaySum / static_cast<double>(total);
        palette.fallback = timing;
    }
    return palette;
}
TimingReport applyTiming(EntryMap& entries, const TimingPalette& palette,
                         const std::set<FixtureId>& fixtures) {
    TimingReport report;
    for (auto& [fixture, attrs] : entries) {
        if (!fixtures.empty() && fixtures.count(fixture) == 0) continue;
        for (auto& [attr, entry] : attrs) {
            auto timing = palette.timingFor(attr);
            if (!timing) {
                ++report.skippedNoTiming;
                continue;
            }
            entry.fade = timing->fade;
            entry.delay = timing->delay;
            ++report.applied;
        }
    }
    return report;
}

bool TimingBook::add(TimingPalette palette, bool replace, bool force) {
    palette = sanitisePalette(std::move(palette));
    if (palette.id <= 0 || palette.name.empty()) return false;
    auto existing = palettes_.find(palette.id);
    if (existing != palettes_.end() && !replace) return false;
    if (existing != palettes_.end() && existing->second.locked && !force)
        return false;
    std::vector<std::string> names;
    for (const auto& [id, other] : palettes_)
        if (id != palette.id) names.push_back(other.name);
    if (nameTaken(names, palette.name)) return false;
    palettes_[palette.id] = std::move(palette);
    return true;
}
TimingPalette* TimingBook::findMut(int id) {
    auto it = palettes_.find(id);
    return it == palettes_.end() ? nullptr : &it->second;
}
const TimingPalette* TimingBook::find(int id) const {
    auto it = palettes_.find(id);
    return it == palettes_.end() ? nullptr : &it->second;
}
const TimingPalette* TimingBook::findByName(const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (const auto& [id, palette] : palettes_)
        if (lower(palette.name) == wanted) return &palette;
    return nullptr;
}
bool TimingBook::remove(int id, bool force) {
    const TimingPalette* palette = find(id);
    if (palette == nullptr || (palette->locked && !force)) return false;
    palettes_.erase(id);
    return true;
}
bool TimingBook::rename(int id, std::string name) {
    TimingPalette* palette = findMut(id);
    if (palette == nullptr || palette->locked) return false;
    std::vector<std::string> names;
    for (const auto& [otherId, other] : palettes_)
        if (otherId != id) names.push_back(other.name);
    if (nameTaken(names, name)) return false;
    palette->name = trim(std::move(name));
    return true;
}
bool TimingBook::setLocked(int id, bool locked) {
    TimingPalette* palette = findMut(id);
    if (palette == nullptr) return false;
    palette->locked = locked;
    return true;
}
bool TimingBook::duplicate(int id, int newId, std::string name) {
    const TimingPalette* palette = find(id);
    if (palette == nullptr) return false;
    TimingPalette copy = *palette;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;
    return add(std::move(copy));
}
std::vector<TimingPalette> TimingBook::list() const {
    std::vector<TimingPalette> out;
    for (const auto& [id, palette] : palettes_) out.push_back(palette);
    return out;
}
std::vector<TimingPalette> TimingBook::search(
    const std::string& needle) const {
    std::vector<TimingPalette> out;
    for (const auto& [id, palette] : palettes_)
        if (containsText(palette.name, needle) ||
            containsText(palette.notes, needle))
            out.push_back(palette);
    return out;
}
std::optional<int> TimingBook::nextFreeId(int from) const {
    return nextFree(palettes_, from);
}
std::vector<std::string> TimingBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    for (const auto& [id, palette] : palettes_) {
        auto own = palette.validate();
        problems.insert(problems.end(), own.begin(), own.end());
        if (palette.id != id)
            problems.push_back("timing palette '" + palette.name +
                               "' filed under wrong id");
        if (!names.insert(lower(palette.name)).second)
            problems.push_back("duplicate timing palette name '" +
                               palette.name + "'");
    }
    return problems;
}

// ====================================================== operator profiles
std::string operatorRoleName(OperatorRole r) {
    switch (r) {
        case OperatorRole::Admin: return "admin";
        case OperatorRole::Operator: return "operator";
        case OperatorRole::Viewer: return "viewer";
        case OperatorRole::Custom: return "custom";
    }
    return "operator";
}
std::optional<OperatorRole> operatorRoleFromName(const std::string& name) {
    std::string n = lower(trim(name));
    for (OperatorRole r : {OperatorRole::Admin, OperatorRole::Operator,
                           OperatorRole::Viewer, OperatorRole::Custom})
        if (operatorRoleName(r) == n) return r;
    return std::nullopt;
}
OperatorProfile makeProfile(int id, std::string name, OperatorRole role) {
    OperatorProfile profile;
    profile.id = id;
    profile.name = trim(std::move(name));
    profile.role = role;
    profile.canEdit = role != OperatorRole::Viewer;
    return profile;
}
std::optional<std::string> OperatorProfile::denialReason(
    FixtureId fixture, const std::string& attribute,
    std::optional<double> value) const {
    std::string attr = prog2::normalizeAttr(attribute);
    if (!canEdit)
        return "profile '" + name + "' is read-only";
    if (role == OperatorRole::Admin) return std::nullopt;
    FeatureGroup feature = prog2::featureOf(attr);
    if (!features.empty() && features.count(feature) == 0)
        return "profile '" + name + "' may not edit " +
               prog2::featureName(feature) + " attributes";
    if (excludeFeatures.count(feature) > 0)
        return "profile '" + name + "' may not edit " +
               prog2::featureName(feature) + " attributes";
    if (!fixtures.empty() && fixtures.count(fixture) == 0)
        return "fixture " + std::to_string(fixture) +
               " is outside profile '" + name + "' scope";
    if (excludeFixtures.count(fixture) > 0)
        return "fixture " + std::to_string(fixture) +
               " is excluded for profile '" + name + "'";
    if (value && maxValue && prog2::clamp01(*value) > *maxValue + 1e-12)
        return "value above profile '" + name + "' ceiling";
    return std::nullopt;
}
bool OperatorProfile::allows(FixtureId fixture,
                             const std::string& attribute,
                             std::optional<double> value) const {
    return !denialReason(fixture, attribute, value).has_value();
}
std::vector<std::string> OperatorProfile::validate() const {
    std::vector<std::string> problems;
    std::string who = "operator profile '" + name + "'";
    if (id <= 0) problems.push_back(who + " has a non-positive id");
    if (trim(name).empty()) problems.push_back("operator profile has no name");
    if (role == OperatorRole::Viewer && canEdit)
        problems.push_back(who + " is a viewer but may edit");
    for (FeatureGroup feature : features)
        if (excludeFeatures.count(feature) > 0)
            problems.push_back(who + " both allows and excludes " +
                               prog2::featureName(feature));
    for (FixtureId fixture : fixtures) {
        if (!prog2::validFixture(fixture))
            problems.push_back(who + " scopes an invalid fixture");
        if (excludeFixtures.count(fixture) > 0)
            problems.push_back(who + " both scopes and excludes fixture " +
                               std::to_string(fixture));
    }
    if (maxValue && (*maxValue < 0.0 || *maxValue > 1.0 ||
                     !finite(*maxValue)))
        problems.push_back(who + " has an invalid value ceiling");
    return problems;
}
namespace {
OperatorProfile sanitiseProfile(OperatorProfile profile) {
    profile.name = trim(profile.name);
    std::set<FixtureId> fixtures, excluded;
    for (FixtureId id : profile.fixtures)
        if (prog2::validFixture(id)) fixtures.insert(id);
    for (FixtureId id : profile.excludeFixtures)
        if (prog2::validFixture(id)) excluded.insert(id);
    profile.fixtures = std::move(fixtures);
    profile.excludeFixtures = std::move(excluded);
    if (profile.maxValue) {
        if (!finite(*profile.maxValue))
            profile.maxValue.reset();
        else
            profile.maxValue = prog2::clamp01(*profile.maxValue);
    }
    return profile;
}
} // namespace
bool OperatorBook::add(OperatorProfile profile, bool replace, bool force) {
    profile = sanitiseProfile(std::move(profile));
    if (profile.id <= 0 || profile.name.empty()) return false;
    auto existing = profiles_.find(profile.id);
    if (existing != profiles_.end() && !replace) return false;
    if (existing != profiles_.end() && existing->second.locked && !force)
        return false;
    std::vector<std::string> names;
    for (const auto& [id, other] : profiles_)
        if (id != profile.id) names.push_back(other.name);
    if (nameTaken(names, profile.name)) return false;
    profiles_[profile.id] = std::move(profile);
    return true;
}
OperatorProfile* OperatorBook::findMut(int id) {
    auto it = profiles_.find(id);
    return it == profiles_.end() ? nullptr : &it->second;
}
const OperatorProfile* OperatorBook::find(int id) const {
    auto it = profiles_.find(id);
    return it == profiles_.end() ? nullptr : &it->second;
}
const OperatorProfile* OperatorBook::findByName(
    const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (const auto& [id, profile] : profiles_)
        if (lower(profile.name) == wanted) return &profile;
    return nullptr;
}
bool OperatorBook::remove(int id, bool force) {
    const OperatorProfile* profile = find(id);
    if (profile == nullptr || (profile->locked && !force)) return false;
    if (id == activeId_ && !force) return false;
    profiles_.erase(id);
    if (id == activeId_) activeId_ = 0;
    return true;
}
bool OperatorBook::rename(int id, std::string name) {
    OperatorProfile* profile = findMut(id);
    if (profile == nullptr || profile->locked) return false;
    std::vector<std::string> names;
    for (const auto& [otherId, other] : profiles_)
        if (otherId != id) names.push_back(other.name);
    if (nameTaken(names, name)) return false;
    profile->name = trim(std::move(name));
    return true;
}
bool OperatorBook::setLocked(int id, bool locked) {
    OperatorProfile* profile = findMut(id);
    if (profile == nullptr) return false;
    profile->locked = locked;
    return true;
}
bool OperatorBook::duplicate(int id, int newId, std::string name) {
    const OperatorProfile* profile = find(id);
    if (profile == nullptr) return false;
    OperatorProfile copy = *profile;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;
    return add(std::move(copy));
}
std::vector<OperatorProfile> OperatorBook::list() const {
    std::vector<OperatorProfile> out;
    for (const auto& [id, profile] : profiles_) out.push_back(profile);
    return out;
}
std::vector<OperatorProfile> OperatorBook::search(
    const std::string& needle) const {
    std::vector<OperatorProfile> out;
    for (const auto& [id, profile] : profiles_)
        if (containsText(profile.name, needle) ||
            containsText(profile.notes, needle) ||
            containsText(operatorRoleName(profile.role), needle))
            out.push_back(profile);
    return out;
}
std::optional<int> OperatorBook::nextFreeId(int from) const {
    return nextFree(profiles_, from);
}
std::vector<std::string> OperatorBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    for (const auto& [id, profile] : profiles_) {
        auto own = profile.validate();
        problems.insert(problems.end(), own.begin(), own.end());
        if (profile.id != id)
            problems.push_back("operator profile '" + profile.name +
                               "' filed under wrong id");
        if (!names.insert(lower(profile.name)).second)
            problems.push_back("duplicate operator profile name '" +
                               profile.name + "'");
    }
    if (activeId_ != 0 && find(activeId_) == nullptr)
        problems.push_back("active operator profile no longer exists");
    return problems;
}
bool OperatorBook::setActive(int id) {
    if (id == 0) {
        activeId_ = 0;
        return true;
    }
    if (find(id) == nullptr) return false;
    activeId_ = id;
    return true;
}
const OperatorProfile* OperatorBook::active() const {
    return activeId_ == 0 ? nullptr : find(activeId_);
}
bool OperatorBook::allows(FixtureId fixture, const std::string& attribute,
                          std::optional<double> value) const {
    const OperatorProfile* profile = active();
    return profile == nullptr || profile->allows(fixture, attribute, value);
}
std::optional<std::string> OperatorBook::denialReason(
    FixtureId fixture, const std::string& attribute,
    std::optional<double> value) const {
    const OperatorProfile* profile = active();
    if (profile == nullptr) return std::nullopt;
    return profile->denialReason(fixture, attribute, value);
}
std::size_t OperatorBook::countDenied(const ValueMap& values) const {
    std::size_t denied = 0;
    for (const auto& [id, attrs] : sanitiseValues(values))
        for (const auto& [attr, value] : attrs)
            if (!allows(id, attr, value)) ++denied;
    return denied;
}
void OperatorBook::setProfiles(std::map<int, OperatorProfile> p,
                               int activeId) {
    profiles_.clear();
    activeId_ = 0;
    for (auto& [id, profile] : p) {
        if (profile.id <= 0) profile.id = id;
        add(profile);
    }
    setActive(activeId);
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog10Desk::desk() {
    return prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
const prog2::ProgrammerDesk& Prog10Desk::desk() const {
    return prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
void Prog10Desk::journal(const std::string& kind, const std::string& label,
                         std::size_t applied, std::size_t skipped, bool ok) {
    prog9.prog8.prog7.prog6.prog5.journal.record(kind, label, "", applied,
                                                 skipped, ok);
}
bool Prog10Desk::guard(FixtureId fixture, const std::string& attribute,
                       std::optional<double> value,
                       EditReport10& report) const {
    if (desk().park.isParked(fixture, attribute)) {
        ++report.skippedParked;
        return false;
    }
    if (prog9.locks.isLocked(fixture, attribute)) {
        ++report.skippedLocked;
        return false;
    }
    if (!operators.allows(fixture, attribute, value)) {
        ++report.skippedDenied;
        return false;
    }
    return true;
}
EditReport10 Prog10Desk::setAttribute(const std::string& attribute,
                                      double value, double fade,
                                      double delay) {
    EditReport10 report;
    report.blind = desk().blind();
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty() || !finite(value)) {
        report.skippedOther = 1;
        journal("programmer", "set " + attr, 0, 1, false);
        return report;
    }
    double v = prog2::clamp01(value);
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    for (FixtureId id : desk().activeProgrammer().selection().ids()) {
        if (!guard(id, attr, v, report)) continue;
        prog2::AttrEntry entry;
        entry.value = v;
        entry.fade = prog2::clampTime(fade);
        entry.delay = prog2::clampTime(delay);
        entry.active = true;
        state.entries[id][attr] = entry;
        ++report.applied;
    }
    desk().activeProgrammer().restore(std::move(state));
    if (report.applied > 0) recents.record(attr, v);
    journal("programmer", "set " + attr, report.applied, report.skipped());
    return report;
}
EditReport10 Prog10Desk::applyValues(const ValueMap& values, bool merge) {
    EditReport10 report;
    report.blind = desk().blind();
    ValueMap clean = sanitiseValues(values);
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    if (!merge) {
        EntryMap kept;
        std::size_t before = 0;
        for (const auto& [id, attrs] : state.entries)
            for (const auto& [attr, entry] : attrs) {
                ++before;
                EditReport10 probe;
                if (!guard(id, attr, entry.value, probe))
                    kept[id][attr] = entry;
            }
        std::size_t keptCount = 0;
        for (const auto& [id, attrs] : kept) keptCount += attrs.size();
        report.removed = before - keptCount;
        state.entries = std::move(kept);
    }
    std::set<std::pair<std::string, double>> used;
    for (const auto& [id, attrs] : clean)
        for (const auto& [attr, value] : attrs) {
            if (!guard(id, attr, value, report)) continue;
            prog2::AttrEntry entry;
            auto existing = state.entries.find(id);
            if (existing != state.entries.end() &&
                existing->second.count(attr))
                entry = existing->second.at(attr);
            entry.value = value;
            entry.active = true;
            state.entries[id][attr] = entry;
            ++report.applied;
            used.insert({attr, value});
        }
    desk().activeProgrammer().restore(std::move(state));
    for (const auto& [attr, value] : used) recents.record(attr, value);
    journal("programmer", merge ? "apply values" : "replace values",
            report.applied, report.skipped());
    return report;
}
EditReport10 Prog10Desk::snapSelection(const std::string& attribute,
                                       SnapMode mode) {
    EditReport10 report;
    report.blind = desk().blind();
    std::string attr = prog2::normalizeAttr(attribute);
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    for (FixtureId id : desk().activeProgrammer().selection().ids()) {
        auto fixture = state.entries.find(id);
        if (attr.empty() || fixture == state.entries.end() ||
            fixture->second.count(attr) == 0) {
            ++report.skippedOther;
            continue;
        }
        auto snapped = functions.snap(attr, fixture->second.at(attr).value,
                                      mode);
        if (!snapped) {
            ++report.skippedOther;
            continue;
        }
        if (!guard(id, attr, *snapped, report)) continue;
        fixture->second[attr].value = *snapped;
        fixture->second[attr].active = true;
        ++report.applied;
        recents.record(attr, *snapped);
    }
    desk().activeProgrammer().restore(std::move(state));
    journal("channel-function", "snap " + attr, report.applied,
            report.skipped());
    return report;
}
EditReport10 Prog10Desk::stepSelection(const std::string& attribute,
                                       int direction, bool wrap) {
    EditReport10 report;
    report.blind = desk().blind();
    std::string attr = prog2::normalizeAttr(attribute);
    ValueMap current = outputValues();
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    for (FixtureId id : desk().activeProgrammer().selection().ids()) {
        double from = 0.0;
        auto fixture = state.entries.find(id);
        if (fixture != state.entries.end() && fixture->second.count(attr))
            from = fixture->second.at(attr).value;
        else if (current.count(id) && current.at(id).count(attr))
            from = current.at(id).at(attr);
        auto stepped = attr.empty()
                           ? std::nullopt
                           : functions.step(attr, from, direction, wrap);
        if (!stepped) {
            ++report.skippedOther;
            continue;
        }
        if (!guard(id, attr, *stepped, report)) continue;
        prog2::AttrEntry entry;
        if (fixture != state.entries.end() && fixture->second.count(attr))
            entry = fixture->second.at(attr);
        entry.value = *stepped;
        entry.active = true;
        state.entries[id][attr] = entry;
        ++report.applied;
        recents.record(attr, *stepped);
    }
    desk().activeProgrammer().restore(std::move(state));
    journal("channel-function",
            std::string(direction >= 0 ? "step up " : "step down ") + attr,
            report.applied, report.skipped());
    return report;
}
std::map<FixtureId, std::string> Prog10Desk::describeSelection(
    const std::string& attribute) const {
    std::map<FixtureId, std::string> out;
    std::string attr = prog2::normalizeAttr(attribute);
    ValueMap values = outputValues();
    for (FixtureId id : desk().activeProgrammer().selection().ids()) {
        auto fixture = values.find(id);
        if (fixture == values.end() || fixture->second.count(attr) == 0)
            continue;
        if (auto label = functions.labelFor(attr, fixture->second.at(attr)))
            out[id] = *label;
    }
    return out;
}
EditReport10 Prog10Desk::applyTimingPalette(int paletteId,
                                            bool selectedOnly) {
    EditReport10 report;
    report.blind = desk().blind();
    const TimingPalette* palette = timings.find(paletteId);
    if (palette == nullptr) {
        report.skippedOther = 1;
        journal("timing", "apply palette", 0, 1, false);
        return report;
    }
    std::set<FixtureId> scope;
    if (selectedOnly)
        for (FixtureId id : desk().activeProgrammer().selection().ids())
            scope.insert(id);
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    for (auto& [id, attrs] : state.entries) {
        if (selectedOnly && scope.count(id) == 0) continue;
        for (auto& [attr, entry] : attrs) {
            auto timing = palette->timingFor(attr);
            if (!timing) {
                ++report.skippedOther;
                continue;
            }
            if (!guard(id, attr, std::nullopt, report)) continue;
            entry.fade = timing->fade;
            entry.delay = timing->delay;
            ++report.applied;
        }
    }
    desk().activeProgrammer().restore(std::move(state));
    journal("timing", "apply palette " + palette->name, report.applied,
            report.skipped());
    return report;
}
bool Prog10Desk::captureTimingPalette(int paletteId, std::string name,
                                      bool selectedOnly) {
    EntryMap entries = desk().activeProgrammer().entries();
    if (selectedOnly) {
        std::set<FixtureId> scope;
        for (FixtureId id : desk().activeProgrammer().selection().ids())
            scope.insert(id);
        for (auto it = entries.begin(); it != entries.end();)
            if (scope.count(it->first) == 0)
                it = entries.erase(it);
            else
                ++it;
    }
    TimingPalette palette =
        capturePalette(entries, paletteId, std::move(name));
    bool ok = timings.add(palette, true);
    journal("timing", "capture palette " + palette.name, ok ? 1 : 0, 0, ok);
    return ok;
}
EditReport10 Prog10Desk::recallRecent(const std::string& attribute,
                                      std::size_t index) {
    auto entries = recents.list(attribute);
    if (index >= entries.size()) {
        EditReport10 report;
        report.blind = desk().blind();
        report.skippedOther = 1;
        journal("recent", "recall " + prog2::normalizeAttr(attribute), 0, 1,
                false);
        return report;
    }
    return setAttribute(attribute, entries[index].value);
}
EditReport10 Prog10Desk::recallFavourite(const std::string& attribute,
                                         std::size_t index) {
    auto entries = recents.favourites(attribute);
    if (index >= entries.size()) {
        EditReport10 report;
        report.blind = desk().blind();
        report.skippedOther = 1;
        journal("recent", "recall favourite " +
                              prog2::normalizeAttr(attribute),
                0, 1, false);
        return report;
    }
    return setAttribute(attribute, entries[index].value);
}
bool Prog10Desk::favouriteLast(const std::string& attribute,
                               std::string label) {
    auto last = recents.lastValue(attribute);
    if (!last) return false;
    bool ok = recents.setFavourite(attribute, *last, true, std::move(label));
    journal("recent", "favourite " + prog2::normalizeAttr(attribute),
            ok ? 1 : 0, 0, ok);
    return ok;
}
bool Prog10Desk::setActiveOperator(int id) {
    bool ok = operators.setActive(id);
    const OperatorProfile* profile = operators.active();
    journal("operator",
            "active profile " +
                (profile ? profile->name : std::string("(none)")),
            ok ? 1 : 0, 0, ok);
    return ok;
}
std::vector<std::string> Prog10Desk::validateAll(
    double loopDuration) const {
    std::vector<std::string> problems = prog9.validateAll(loopDuration);
    auto append = [&](const std::vector<std::string>& more) {
        problems.insert(problems.end(), more.begin(), more.end());
    };
    append(functions.validate());
    append(mergeModes.validate());
    append(recents.validate());
    append(timings.validate());
    append(operators.validate());
    return problems;
}
ResolvedMap Prog10Desk::resolve(const ValueMap& base,
                                bool previewBlind) const {
    ResolvedMap resolved =
        prog9.prog8.prog7.prog6.resolve(base, previewBlind);
    prog9.prog8.dependencies.applyToResolved(resolved,
                                             desk().park.values());
    prog9.links.applyToResolved(
        resolved, prog9.prog8.prog7.prog6.prog5.prog4.prog3.presets,
        desk().park.values());
    applyMergeToResolved(resolved, base, mergeModes, desk().park.values());
    prog9.prog8.prog7.interlocks.applyToResolved(resolved);  // safety last
    return resolved;
}
ResolvedMap Prog10Desk::resolveRate(const ValueMap& base, double dtSeconds,
                                    bool previewBlind) {
    ResolvedMap resolved =
        prog9.prog8.prog7.prog6.resolve(base, previewBlind);
    prog9.prog8.dependencies.applyToResolved(resolved,
                                             desk().park.values());
    prog9.links.applyToResolved(
        resolved, prog9.prog8.prog7.prog6.prog5.prog4.prog3.presets,
        desk().park.values());
    applyMergeToResolved(resolved, base, mergeModes, desk().park.values());
    prog9.prog8.prog7.interlocks.applyToResolved(
        resolved, lastOutput_.value_or(ValueMap{}),
        lastOutput_ ? dtSeconds : 0.0);
    lastOutput_ = prog2::flatten(resolved);
    return resolved;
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
Json timingJson(const Timing& timing) {
    Json j = Json::makeObject();
    j.object["fade"] = Json::makeNumber(timing.fade);
    j.object["delay"] = Json::makeNumber(timing.delay);
    return j;
}
Timing timingFromJson(const Json* j) {
    Timing timing;
    if (j == nullptr) return timing;
    if (const Json* fade = j->find("fade")) timing.fade = fade->num();
    if (const Json* delay = j->find("delay")) timing.delay = delay->num();
    return saneTiming(timing);
}
Json featuresJson(const std::set<FeatureGroup>& values) {
    Json j = Json::makeArray();
    for (FeatureGroup f : values)
        j.array.push_back(Json::makeString(prog2::featureName(f)));
    return j;
}
Json fixturesJson(const std::set<FixtureId>& values) {
    Json j = Json::makeArray();
    for (FixtureId id : values) j.array.push_back(Json::makeNumber(id));
    return j;
}
std::set<FeatureGroup> featuresFromJson(const Json* j) {
    std::set<FeatureGroup> out;
    if (j == nullptr || j->type != Json::Type::Array) return out;
    for (const Json& item : j->array)
        if (auto feature = featureFromName(item.text())) out.insert(*feature);
    return out;
}
std::set<FixtureId> fixturesFromJson(const Json* j) {
    std::set<FixtureId> out;
    if (j == nullptr || j->type != Json::Type::Array) return out;
    for (const Json& item : j->array) {
        FixtureId id = static_cast<FixtureId>(item.num());
        if (prog2::validFixture(id)) out.insert(id);
    }
    return out;
}
} // namespace

std::string Prog10Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(10);
    root.object["prog9"] = Json::makeString(prog9.toJson());

    Json functionsJson = Json::makeArray();
    for (const auto& [attr, list] : functions.all())
        for (const ChannelFunction& fn : list) {
            Json j = Json::makeObject();
            j.object["attribute"] = Json::makeString(fn.attribute);
            j.object["label"] = Json::makeString(fn.label);
            j.object["lo"] = Json::makeNumber(fn.lo);
            j.object["hi"] = Json::makeNumber(fn.hi);
            if (fn.snapValue)
                j.object["snapValue"] = Json::makeNumber(*fn.snapValue);
            j.object["notes"] = Json::makeString(fn.notes);
            functionsJson.array.push_back(std::move(j));
        }
    root.object["functions"] = std::move(functionsJson);

    Json merge = Json::makeObject();
    Json byAttribute = Json::makeObject();
    for (const auto& [attr, mode] : mergeModes.attributeOverrides())
        byAttribute.object[attr] = Json::makeString(mergeModeName(mode));
    merge.object["byAttribute"] = std::move(byAttribute);
    Json byFeature = Json::makeObject();
    for (const auto& [feature, mode] : mergeModes.featureOverrides())
        byFeature.object[prog2::featureName(feature)] =
            Json::makeString(mergeModeName(mode));
    merge.object["byFeature"] = std::move(byFeature);
    if (mergeModes.defaultMode())
        merge.object["default"] =
            Json::makeString(mergeModeName(*mergeModes.defaultMode()));
    root.object["mergeModes"] = std::move(merge);

    Json recentsJson = Json::makeObject();
    recentsJson.object["capacity"] =
        Json::makeNumber(static_cast<double>(recents.capacity()));
    recentsJson.object["epsilon"] = Json::makeNumber(recents.epsilon());
    recentsJson.object["nextSeq"] =
        Json::makeNumber(static_cast<double>(recents.nextSeq()));
    Json entries = Json::makeArray();
    for (const auto& [attr, list] : recents.all())
        for (const RecentEntry& entry : list) {
            Json j = Json::makeObject();
            j.object["attribute"] = Json::makeString(entry.attribute);
            j.object["value"] = Json::makeNumber(entry.value);
            j.object["count"] =
                Json::makeNumber(static_cast<double>(entry.count));
            j.object["seq"] =
                Json::makeNumber(static_cast<double>(entry.seq));
            j.object["favourite"] = Json::makeBool(entry.favourite);
            j.object["label"] = Json::makeString(entry.label);
            entries.array.push_back(std::move(j));
        }
    recentsJson.object["entries"] = std::move(entries);
    root.object["recents"] = std::move(recentsJson);

    Json timingsJson = Json::makeArray();
    for (const TimingPalette& palette : timings.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(palette.id);
        j.object["name"] = Json::makeString(palette.name);
        j.object["locked"] = Json::makeBool(palette.locked);
        Json perFeature = Json::makeObject();
        for (const auto& [feature, timing] : palette.perFeature)
            perFeature.object[prog2::featureName(feature)] =
                timingJson(timing);
        j.object["perFeature"] = std::move(perFeature);
        Json perAttribute = Json::makeObject();
        for (const auto& [attr, timing] : palette.perAttribute)
            perAttribute.object[attr] = timingJson(timing);
        j.object["perAttribute"] = std::move(perAttribute);
        if (palette.fallback)
            j.object["fallback"] = timingJson(*palette.fallback);
        j.object["notes"] = Json::makeString(palette.notes);
        timingsJson.array.push_back(std::move(j));
    }
    root.object["timings"] = std::move(timingsJson);

    Json operatorsJson = Json::makeObject();
    operatorsJson.object["activeId"] = Json::makeNumber(operators.activeId());
    Json profiles = Json::makeArray();
    for (const OperatorProfile& profile : operators.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(profile.id);
        j.object["name"] = Json::makeString(profile.name);
        j.object["role"] =
            Json::makeString(operatorRoleName(profile.role));
        j.object["locked"] = Json::makeBool(profile.locked);
        j.object["canEdit"] = Json::makeBool(profile.canEdit);
        j.object["features"] = featuresJson(profile.features);
        j.object["excludeFeatures"] =
            featuresJson(profile.excludeFeatures);
        j.object["fixtures"] = fixturesJson(profile.fixtures);
        j.object["excludeFixtures"] =
            fixturesJson(profile.excludeFixtures);
        if (profile.maxValue)
            j.object["maxValue"] = Json::makeNumber(*profile.maxValue);
        j.object["notes"] = Json::makeString(profile.notes);
        profiles.array.push_back(std::move(j));
    }
    operatorsJson.object["profiles"] = std::move(profiles);
    root.object["operators"] = std::move(operatorsJson);

    std::string out;
    dumpJsonInto(root, out);
    return out;
}

bool Prog10Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog10: malformed JSON");
    const Json* prog9Json = root->find("prog9");
    if (prog9Json == nullptr || prog9Json->type != Json::Type::String)
        return fail("prog10: missing prog9 document");

    // Build everything into a scratch desk first: malformed input
    // (including a malformed nested prog9 document) mutates nothing.
    Prog10Desk scratch;
    std::string nestedError;
    if (!scratch.prog9.fromJson(prog9Json->str, &nestedError))
        return fail("prog10: nested prog9 invalid: " + nestedError);

    if (const Json* list = root->find("functions");
        list && list->type == Json::Type::Array) {
        std::map<std::string, std::vector<ChannelFunction>> all;
        for (const Json& item : list->array) {
            ChannelFunction fn;
            if (const Json* v = item.find("attribute")) fn.attribute = v->text();
            if (const Json* v = item.find("label")) fn.label = v->text();
            if (const Json* v = item.find("lo")) fn.lo = v->num();
            if (const Json* v = item.find("hi")) fn.hi = v->num(1.0);
            if (const Json* v = item.find("snapValue"))
                fn.snapValue = v->num();
            if (const Json* v = item.find("notes")) fn.notes = v->text();
            all[prog2::normalizeAttr(fn.attribute)].push_back(fn);
        }
        scratch.functions.setAll(std::move(all));
    }
    if (const Json* merge = root->find("mergeModes");
        merge && merge->type == Json::Type::Object) {
        std::map<std::string, MergeMode> byAttribute;
        if (const Json* map = merge->find("byAttribute");
            map && map->type == Json::Type::Object)
            for (const auto& [attr, mode] : map->object)
                if (auto parsed = mergeModeFromName(mode.text()))
                    byAttribute[attr] = *parsed;
        std::map<FeatureGroup, MergeMode> byFeature;
        if (const Json* map = merge->find("byFeature");
            map && map->type == Json::Type::Object)
            for (const auto& [name, mode] : map->object)
                if (auto feature = featureFromName(name))
                    if (auto parsed = mergeModeFromName(mode.text()))
                        byFeature[*feature] = *parsed;
        std::optional<MergeMode> fallback;
        if (const Json* v = merge->find("default"))
            fallback = mergeModeFromName(v->text());
        scratch.mergeModes.setOverrides(std::move(byAttribute),
                                        std::move(byFeature), fallback);
    }
    if (const Json* rec = root->find("recents");
        rec && rec->type == Json::Type::Object) {
        if (const Json* v = rec->find("capacity"))
            scratch.recents.setCapacity(
                static_cast<std::size_t>(std::max(0.0, v->num())));
        if (const Json* v = rec->find("epsilon"))
            scratch.recents.setEpsilon(v->num(0.001));
        std::map<std::string, std::vector<RecentEntry>> all;
        if (const Json* list = rec->find("entries");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) {
                RecentEntry entry;
                if (const Json* v = item.find("attribute"))
                    entry.attribute = v->text();
                if (const Json* v = item.find("value"))
                    entry.value = v->num();
                if (const Json* v = item.find("count"))
                    entry.count = static_cast<std::size_t>(
                        std::max(0.0, v->num()));
                if (const Json* v = item.find("seq"))
                    entry.seq = static_cast<std::uint64_t>(
                        std::max(0.0, v->num()));
                if (const Json* v = item.find("favourite"))
                    entry.favourite = v->flag();
                if (const Json* v = item.find("label"))
                    entry.label = v->text();
                all[prog2::normalizeAttr(entry.attribute)].push_back(entry);
            }
        std::uint64_t nextSeq = 0;
        if (const Json* v = rec->find("nextSeq"))
            nextSeq = static_cast<std::uint64_t>(std::max(0.0, v->num()));
        scratch.recents.setAll(std::move(all), nextSeq);
    }
    if (const Json* list = root->find("timings");
        list && list->type == Json::Type::Array)
        for (const Json& item : list->array) {
            TimingPalette palette;
            if (const Json* v = item.find("id"))
                palette.id = static_cast<int>(v->num());
            if (const Json* v = item.find("name")) palette.name = v->text();
            if (const Json* v = item.find("locked"))
                palette.locked = v->flag();
            if (const Json* map = item.find("perFeature");
                map && map->type == Json::Type::Object)
                for (const auto& [name, timing] : map->object)
                    if (auto feature = featureFromName(name))
                        palette.perFeature[*feature] =
                            timingFromJson(&timing);
            if (const Json* map = item.find("perAttribute");
                map && map->type == Json::Type::Object)
                for (const auto& [attr, timing] : map->object)
                    palette.perAttribute[attr] = timingFromJson(&timing);
            if (const Json* v = item.find("fallback"))
                palette.fallback = timingFromJson(v);
            if (const Json* v = item.find("notes")) palette.notes = v->text();
            scratch.timings.add(std::move(palette));
        }
    if (const Json* ops = root->find("operators");
        ops && ops->type == Json::Type::Object) {
        std::map<int, OperatorProfile> profiles;
        if (const Json* list = ops->find("profiles");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) {
                OperatorProfile profile;
                if (const Json* v = item.find("id"))
                    profile.id = static_cast<int>(v->num());
                if (const Json* v = item.find("name"))
                    profile.name = v->text();
                if (const Json* v = item.find("role"))
                    profile.role = operatorRoleFromName(v->text())
                                       .value_or(OperatorRole::Operator);
                if (const Json* v = item.find("locked"))
                    profile.locked = v->flag();
                if (const Json* v = item.find("canEdit"))
                    profile.canEdit = v->flag(true);
                profile.features = featuresFromJson(item.find("features"));
                profile.excludeFeatures =
                    featuresFromJson(item.find("excludeFeatures"));
                profile.fixtures = fixturesFromJson(item.find("fixtures"));
                profile.excludeFixtures =
                    fixturesFromJson(item.find("excludeFixtures"));
                if (const Json* v = item.find("maxValue"))
                    profile.maxValue = v->num();
                if (const Json* v = item.find("notes"))
                    profile.notes = v->text();
                if (profile.id > 0) profiles[profile.id] = profile;
            }
        int activeId = 0;
        if (const Json* v = ops->find("activeId"))
            activeId = static_cast<int>(v->num());
        scratch.operators.setProfiles(std::move(profiles), activeId);
    }

    *this = std::move(scratch);
    if (error) error->clear();
    return true;
}

} // namespace lumen::prog10

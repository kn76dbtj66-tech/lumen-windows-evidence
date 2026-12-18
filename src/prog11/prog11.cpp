// LUMEN prog11 implementation. See include/lumen/prog11/prog11.hpp.
#include "lumen/prog11/prog11.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sstream>

namespace lumen::prog11 {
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
EntryMap sanitiseEntries(const EntryMap& in) {
    EntryMap out;
    for (const auto& [id, attrs] : in) {
        if (!prog2::validFixture(id)) continue;
        for (const auto& [attr, entry] : attrs) {
            std::string name = prog2::normalizeAttr(attr);
            if (name.empty() || !finite(entry.value)) continue;
            prog2::AttrEntry clean;
            clean.value = prog2::clamp01(entry.value);
            clean.fade = prog2::clampTime(entry.fade);
            clean.delay = prog2::clampTime(entry.delay);
            clean.active = entry.active;
            out[id][name] = clean;
        }
    }
    return out;
}
std::vector<FixtureId> sanitiseSelection(std::vector<FixtureId> ids) {
    std::vector<FixtureId> out;
    for (FixtureId id : ids)
        if (prog2::validFixture(id) &&
            std::find(out.begin(), out.end(), id) == out.end())
            out.push_back(id);
    return out;
}
std::set<std::string> normalisedSet(const std::set<std::string>& in) {
    std::set<std::string> out;
    for (const std::string& attr : in) {
        std::string name = prog2::normalizeAttr(attr);
        if (!name.empty()) out.insert(name);
    }
    return out;
}

} // namespace

// ============================================================ home values
std::optional<double> conventionHome(const std::string& attribute) {
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr == "dimmer" || attr == "intensity") return 0.0;
    if (attr == "pan" || attr == "tilt") return 0.5;
    return std::nullopt;
}

bool HomeBook::set(const std::string& attribute, double value,
                   FixtureId fixture, std::string notes) {
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty() || fixture < 0 || !finite(value)) return false;
    HomeValue home;
    home.fixture = fixture;
    home.attribute = attr;
    home.value = prog2::clamp01(value);
    home.notes = std::move(notes);
    values_[{fixture, attr}] = std::move(home);
    return true;
}
bool HomeBook::setFeatureHome(FeatureGroup feature, double value) {
    if (!finite(value)) return false;
    featureHomes_[feature] = prog2::clamp01(value);
    return true;
}
bool HomeBook::remove(const std::string& attribute, FixtureId fixture) {
    return values_.erase({fixture, prog2::normalizeAttr(attribute)}) > 0;
}
bool HomeBook::removeFeatureHome(FeatureGroup feature) {
    return featureHomes_.erase(feature) > 0;
}
std::optional<double> HomeBook::homeFor(FixtureId fixture,
                                        const std::string& attribute) const {
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty()) return std::nullopt;
    if (prog2::validFixture(fixture)) {
        auto it = values_.find({fixture, attr});
        if (it != values_.end()) return it->second.value;
    }
    auto global = values_.find({0, attr});
    if (global != values_.end()) return global->second.value;
    auto feature = featureHomes_.find(prog2::featureOf(attr));
    if (feature != featureHomes_.end()) return feature->second;
    if (useConvention) return conventionHome(attr);
    return std::nullopt;
}
std::vector<HomeValue> HomeBook::list() const {
    std::vector<HomeValue> out;
    for (const auto& [key, home] : values_) out.push_back(home);
    return out;  // map order: fixture, then attribute
}
std::vector<HomeValue> HomeBook::search(const std::string& needle) const {
    std::vector<HomeValue> out;
    for (const HomeValue& home : list())
        if (containsText(home.attribute, needle) ||
            containsText(home.notes, needle) ||
            containsText(std::to_string(home.fixture), needle))
            out.push_back(home);
    return out;
}
std::set<std::string> HomeBook::attributes() const {
    std::set<std::string> out;
    for (const auto& [key, home] : values_) out.insert(home.attribute);
    return out;
}
std::size_t HomeBook::capture(const EntryMap& entries, bool perFixture,
                              const std::set<FixtureId>& fixtures,
                              bool activeOnly) {
    EntryMap clean = sanitiseEntries(entries);
    std::size_t written = 0;
    if (perFixture) {
        for (const auto& [id, attrs] : clean) {
            if (!fixtures.empty() && fixtures.count(id) == 0) continue;
            for (const auto& [attr, entry] : attrs) {
                if (activeOnly && !entry.active) continue;
                if (set(attr, entry.value, id)) ++written;
            }
        }
        return written;
    }
    std::map<std::string, std::pair<double, std::size_t>> sums;
    for (const auto& [id, attrs] : clean) {
        if (!fixtures.empty() && fixtures.count(id) == 0) continue;
        for (const auto& [attr, entry] : attrs) {
            if (activeOnly && !entry.active) continue;
            sums[attr].first += entry.value;
            ++sums[attr].second;
        }
    }
    for (const auto& [attr, sum] : sums)
        if (set(attr, sum.first / static_cast<double>(sum.second)))
            ++written;
    return written;
}
std::vector<std::string> HomeBook::validate() const {
    std::vector<std::string> problems;
    for (const auto& [key, home] : values_) {
        if (home.attribute.empty() || home.fixture < 0 ||
            !finite(home.value) || home.value < 0.0 || home.value > 1.0)
            problems.push_back("home value for '" + home.attribute +
                               "' is invalid");
        if (key.first != home.fixture || key.second != home.attribute)
            problems.push_back("home value for '" + home.attribute +
                               "' is stored under the wrong key");
    }
    for (const auto& [feature, value] : featureHomes_)
        if (!finite(value) || value < 0.0 || value > 1.0)
            problems.push_back("feature home for " +
                               prog2::featureName(feature) + " is invalid");
    return problems;
}
void HomeBook::setAll(
    std::map<std::pair<FixtureId, std::string>, HomeValue> all,
    std::map<FeatureGroup, double> featureHomes) {
    values_.clear();
    for (auto& [key, home] : all) {
        std::string attr = prog2::normalizeAttr(home.attribute);
        if (attr.empty() || home.fixture < 0 || !finite(home.value))
            continue;
        home.attribute = attr;
        home.value = prog2::clamp01(home.value);
        values_[{home.fixture, attr}] = home;
    }
    featureHomes_.clear();
    for (const auto& [feature, value] : featureHomes)
        if (finite(value)) featureHomes_[feature] = prog2::clamp01(value);
}

std::vector<HomeDiff> diffFromHome(const ValueMap& values,
                                   const HomeBook& book, double epsilon) {
    double eps = finite(epsilon) ? std::abs(epsilon) : 0.0;
    std::vector<HomeDiff> out;
    for (const auto& [id, attrs] : values) {
        if (!prog2::validFixture(id)) continue;
        for (const auto& [attr, value] : attrs) {
            auto home = book.homeFor(id, attr);
            if (!home || !finite(value)) continue;
            double v = prog2::clamp01(value);
            if (std::abs(v - *home) <= eps) continue;
            HomeDiff diff;
            diff.fixture = id;
            diff.attribute = prog2::normalizeAttr(attr);
            diff.value = v;
            diff.home = *home;
            diff.delta = v - *home;
            out.push_back(diff);
        }
    }
    std::sort(out.begin(), out.end(),
              [](const HomeDiff& a, const HomeDiff& b) {
                  if (a.fixture != b.fixture) return a.fixture < b.fixture;
                  return a.attribute < b.attribute;
              });
    return out;
}
std::pair<std::size_t, std::size_t> atHomeCount(const ValueMap& values,
                                                const HomeBook& book,
                                                double epsilon) {
    double eps = finite(epsilon) ? std::abs(epsilon) : 0.0;
    std::size_t atHome = 0, governed = 0;
    for (const auto& [id, attrs] : values) {
        if (!prog2::validFixture(id)) continue;
        for (const auto& [attr, value] : attrs) {
            auto home = book.homeFor(id, attr);
            if (!home || !finite(value)) continue;
            ++governed;
            if (std::abs(prog2::clamp01(value) - *home) <= eps) ++atHome;
        }
    }
    return {atHome, governed};
}

// ====================================================== operator value entry
std::string valueFormatName(ValueFormat f) {
    switch (f) {
        case ValueFormat::Percent: return "percent";
        case ValueFormat::Dmx8: return "dmx8";
        case ValueFormat::Dmx16: return "dmx16";
        case ValueFormat::Hex: return "hex";
        case ValueFormat::Decimal: return "decimal";
    }
    return "percent";
}
std::optional<ValueFormat> valueFormatFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "%") return ValueFormat::Percent;
    if (n == "dmx") return ValueFormat::Dmx8;
    if (n == "fraction") return ValueFormat::Decimal;
    for (ValueFormat f : {ValueFormat::Percent, ValueFormat::Dmx8,
                          ValueFormat::Dmx16, ValueFormat::Hex,
                          ValueFormat::Decimal})
        if (valueFormatName(f) == n) return f;
    return std::nullopt;
}

std::string formatValue(double value, ValueFormat format, int precision) {
    double v = prog2::clamp01(value);
    char buf[64];
    switch (format) {
        case ValueFormat::Percent: {
            int p = precision < 0 ? 0 : std::min(precision, 6);
            std::snprintf(buf, sizeof(buf), "%.*f%%", p, v * 100.0);
            return buf;
        }
        case ValueFormat::Dmx8:
            return std::to_string(
                static_cast<long long>(std::llround(v * 255.0)));
        case ValueFormat::Dmx16:
            return std::to_string(
                static_cast<long long>(std::llround(v * 65535.0)));
        case ValueFormat::Hex:
            std::snprintf(buf, sizeof(buf), "0x%02llX",
                          static_cast<long long>(std::llround(v * 255.0)));
            return buf;
        case ValueFormat::Decimal: {
            int p = precision < 0 ? 2 : std::min(precision, 9);
            std::snprintf(buf, sizeof(buf), "%.*f", p, v);
            return buf;
        }
    }
    return {};
}

namespace {
// Strict whole-string number: no trailing junk, finite only.
// "nan"/"inf" spellings parse via strtod but are refused here.
std::optional<double> parseNumber(const std::string& text) {
    if (text.empty()) return std::nullopt;
    const char* begin = text.c_str();
    char* tail = nullptr;
    double number = std::strtod(begin, &tail);
    if (tail == begin || tail != begin + text.size() || !finite(number))
        return std::nullopt;
    return number;
}
bool isIntegerText(const std::string& text) {
    return text.find_first_of(".eE") == std::string::npos;
}
} // namespace

std::optional<double> parseValue(const std::string& text,
                                 std::optional<ValueFormat> format) {
    std::string t = trim(text);
    if (t.empty()) return std::nullopt;
    // Explicit unit markers win over the requested format.
    if (t.back() == '%') {
        auto number = parseNumber(trim(t.substr(0, t.size() - 1)));
        if (!number) return std::nullopt;
        return prog2::clamp01(*number / 100.0);
    }
    std::string lowered = lower(t);
    if (lowered.rfind("0x", 0) == 0 || t[0] == '#') {
        std::string digits = t.substr(t[0] == '#' ? 1 : 2);
        if (digits.empty()) return std::nullopt;
        for (char c : digits)
            if (!std::isxdigit(static_cast<unsigned char>(c)))
                return std::nullopt;
        long value = std::strtol(digits.c_str(), nullptr, 16);
        return prog2::clamp01(static_cast<double>(value) / 255.0);
    }
    if (format == ValueFormat::Hex) {
        // Bare hex digits under an explicit hex format.
        for (char c : t)
            if (!std::isxdigit(static_cast<unsigned char>(c)))
                return std::nullopt;
        long value = std::strtol(t.c_str(), nullptr, 16);
        return prog2::clamp01(static_cast<double>(value) / 255.0);
    }
    auto number = parseNumber(t);
    if (!number || *number < 0.0) return std::nullopt;
    if (format) {
        switch (*format) {
            case ValueFormat::Percent:
                return prog2::clamp01(*number / 100.0);
            case ValueFormat::Dmx8:
                return prog2::clamp01(*number / 255.0);
            case ValueFormat::Dmx16:
                return prog2::clamp01(*number / 65535.0);
            case ValueFormat::Decimal:
                return prog2::clamp01(*number);
            case ValueFormat::Hex:
                return std::nullopt;  // handled above
        }
    }
    // Auto-detect (see header).
    if (isIntegerText(t)) {
        if (*number <= 1.0) return *number;          // 0 / 1 decimal
        if (*number <= 255.0) return *number / 255.0;  // DMX8
        return std::nullopt;  // ambiguous: ask for an explicit format
    }
    if (*number <= 1.0) return *number;               // decimal fraction
    return prog2::clamp01(*number / 100.0);           // percent
}

std::optional<double> parseRelativeValue(const std::string& text,
                                         double current,
                                         std::optional<ValueFormat> format) {
    std::string t = trim(text);
    if (t.empty()) return std::nullopt;
    if (t[0] != '+' && t[0] != '-') return parseValue(t, format);
    double sign = t[0] == '-' ? -1.0 : 1.0;
    std::string amount = trim(t.substr(1));
    if (amount.empty()) return std::nullopt;
    // Amounts read in operator units: "%" suffix = percent points;
    // an explicit format = that unit; bare numbers follow parseValue
    // auto rules, except a bare integer > 1 without "%" is percent
    // points when no format was given ("+10" = +10%, the console
    // habit), not DMX steps.
    std::optional<double> delta;
    if (!amount.empty() && amount.back() == '%') {
        auto number = parseNumber(trim(amount.substr(0, amount.size() - 1)));
        if (!number || *number < 0.0) return std::nullopt;
        delta = *number / 100.0;
    } else if (format) {
        delta = parseValue(amount, format);
    } else {
        auto number = parseNumber(amount);
        if (!number || *number < 0.0) return std::nullopt;
        delta = *number <= 1.0 ? *number : *number / 100.0;
    }
    if (!delta) return std::nullopt;
    return prog2::clamp01(prog2::clamp01(current) + sign * *delta);
}

std::optional<std::pair<double, double>> parseValueRange(
    const std::string& text, std::optional<ValueFormat> format) {
    std::string t = trim(text);
    std::size_t split = t.find("..");
    std::size_t width = 2;
    if (split == std::string::npos) {
        // "10-90": split on a '-' that is not the first character.
        split = t.find('-', 1);
        width = 1;
    }
    if (split == std::string::npos) return std::nullopt;
    std::string loText = trim(t.substr(0, split));
    std::string hiText = trim(t.substr(split + width));
    // A "%" on one end states the unit for both ("10..90%").
    auto endFormat = [&](const std::string& own, const std::string& other) {
        if (!format && !other.empty() && other.back() == '%' &&
            (own.empty() || own.back() != '%'))
            return std::optional<ValueFormat>(ValueFormat::Percent);
        return format;
    };
    auto lo = parseValue(loText, endFormat(loText, hiText));
    auto hi = parseValue(hiText, endFormat(hiText, loText));
    if (!lo || !hi) return std::nullopt;
    if (*lo > *hi) std::swap(*lo, *hi);
    return std::pair<double, double>{*lo, *hi};
}

double stepValue(double current, int steps, ValueFormat format, bool coarse) {
    double unit = 0.01;  // percent / decimal fine step
    switch (format) {
        case ValueFormat::Percent:
        case ValueFormat::Decimal:
            unit = coarse ? 0.10 : 0.01;
            break;
        case ValueFormat::Dmx8:
            unit = (coarse ? 10.0 : 1.0) / 255.0;
            break;
        case ValueFormat::Dmx16:
            unit = (coarse ? 256.0 : 1.0) / 65535.0;
            break;
        case ValueFormat::Hex:
            unit = (coarse ? 16.0 : 1.0) / 255.0;
            break;
    }
    return prog2::clamp01(prog2::clamp01(current) +
                          static_cast<double>(steps) * unit);
}

// ==================================================== snapshots and diff
std::size_t Snapshot::keyCount() const {
    std::size_t n = 0;
    for (const auto& [id, attrs] : entries) n += attrs.size();
    return n;
}
std::set<FixtureId> Snapshot::fixtures() const {
    std::set<FixtureId> out;
    for (const auto& [id, attrs] : entries)
        if (!attrs.empty()) out.insert(id);
    return out;
}
std::vector<std::string> Snapshot::validate() const {
    std::vector<std::string> problems;
    if (id <= 0) problems.push_back("snapshot id must be positive");
    if (trim(name).empty())
        problems.push_back("snapshot " + std::to_string(id) + " has no name");
    for (const auto& [fixture, attrs] : entries) {
        if (!prog2::validFixture(fixture))
            problems.push_back("snapshot '" + name +
                               "' holds an invalid fixture");
        for (const auto& [attr, entry] : attrs)
            if (attr.empty() || !finite(entry.value) || entry.value < 0.0 ||
                entry.value > 1.0)
                problems.push_back("snapshot '" + name +
                                   "' holds an invalid entry for '" + attr +
                                   "'");
    }
    std::set<FixtureId> seen;
    for (FixtureId fixture : selection) {
        if (!prog2::validFixture(fixture))
            problems.push_back("snapshot '" + name +
                               "' selection holds an invalid fixture");
        if (!seen.insert(fixture).second)
            problems.push_back("snapshot '" + name +
                               "' selection repeats fixture " +
                               std::to_string(fixture));
    }
    return problems;
}

namespace {
Snapshot sanitiseSnapshot(Snapshot snapshot) {
    snapshot.name = trim(snapshot.name);
    snapshot.entries = sanitiseEntries(snapshot.entries);
    snapshot.selection = sanitiseSelection(std::move(snapshot.selection));
    return snapshot;
}
} // namespace

bool SnapshotBook::add(Snapshot snapshot, bool replace, bool force) {
    snapshot = sanitiseSnapshot(std::move(snapshot));
    if (snapshot.id <= 0 || snapshot.name.empty()) return false;
    std::vector<std::string> names;
    for (const auto& [id, existing] : snapshots_)
        if (id != snapshot.id) names.push_back(existing.name);
    if (nameTaken(names, snapshot.name)) return false;
    auto it = snapshots_.find(snapshot.id);
    if (it != snapshots_.end()) {
        if (!replace) return false;
        if (it->second.locked && !force) return false;
    }
    snapshots_[snapshot.id] = std::move(snapshot);
    return true;
}
bool SnapshotBook::remove(int id, bool force) {
    auto it = snapshots_.find(id);
    if (it == snapshots_.end()) return false;
    if (it->second.locked && !force) return false;
    snapshots_.erase(it);
    return true;
}
Snapshot* SnapshotBook::findMut(int id) {
    auto it = snapshots_.find(id);
    return it == snapshots_.end() ? nullptr : &it->second;
}
const Snapshot* SnapshotBook::find(int id) const {
    auto it = snapshots_.find(id);
    return it == snapshots_.end() ? nullptr : &it->second;
}
const Snapshot* SnapshotBook::findByName(const std::string& name) const {
    std::string wanted = lower(trim(name));
    for (const auto& [id, snapshot] : snapshots_)
        if (lower(snapshot.name) == wanted) return &snapshot;
    return nullptr;
}
bool SnapshotBook::rename(int id, std::string name) {
    Snapshot* snapshot = findMut(id);
    if (snapshot == nullptr || snapshot->locked) return false;
    std::vector<std::string> names;
    for (const auto& [otherId, existing] : snapshots_)
        if (otherId != id) names.push_back(existing.name);
    if (nameTaken(names, name)) return false;
    snapshot->name = trim(std::move(name));
    return true;
}
bool SnapshotBook::setLocked(int id, bool locked) {
    Snapshot* snapshot = findMut(id);
    if (snapshot == nullptr) return false;
    snapshot->locked = locked;
    return true;
}
bool SnapshotBook::duplicate(int id, int newId, std::string name) {
    const Snapshot* source = find(id);
    if (source == nullptr || newId <= 0 || snapshots_.count(newId))
        return false;
    Snapshot copy = *source;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;  // the copy starts editable
    return add(std::move(copy));
}
bool SnapshotBook::capture(int id, std::string name, const EntryMap& entries,
                           std::vector<FixtureId> selection, bool replace) {
    Snapshot snapshot;
    snapshot.id = id;
    snapshot.name = std::move(name);
    snapshot.entries = entries;
    snapshot.selection = std::move(selection);
    return add(std::move(snapshot), replace);
}
std::vector<Snapshot> SnapshotBook::list() const {
    std::vector<Snapshot> out;
    for (const auto& [id, snapshot] : snapshots_) out.push_back(snapshot);
    return out;
}
std::vector<Snapshot> SnapshotBook::search(const std::string& needle) const {
    std::vector<Snapshot> out;
    for (const Snapshot& snapshot : list())
        if (containsText(snapshot.name, needle) ||
            containsText(snapshot.notes, needle))
            out.push_back(snapshot);
    return out;
}
std::optional<int> SnapshotBook::nextFreeId(int from) const {
    return nextFree(snapshots_, from);
}
std::vector<std::string> SnapshotBook::validate() const {
    std::vector<std::string> problems;
    std::set<std::string> names;
    for (const auto& [id, snapshot] : snapshots_) {
        auto own = snapshot.validate();
        problems.insert(problems.end(), own.begin(), own.end());
        if (id != snapshot.id)
            problems.push_back("snapshot '" + snapshot.name +
                               "' is stored under the wrong id");
        if (!names.insert(lower(snapshot.name)).second)
            problems.push_back("duplicate snapshot name '" + snapshot.name +
                               "'");
    }
    return problems;
}
void SnapshotBook::setSnapshots(std::map<int, Snapshot> s) {
    snapshots_.clear();
    for (auto& [id, snapshot] : s) {
        snapshot = sanitiseSnapshot(std::move(snapshot));
        if (snapshot.id <= 0 || snapshot.name.empty()) continue;
        if (snapshots_.count(snapshot.id)) continue;
        bool clash = false;
        for (const auto& [otherId, existing] : snapshots_)
            if (lower(existing.name) == lower(snapshot.name)) clash = true;
        if (!clash) snapshots_[snapshot.id] = std::move(snapshot);
    }
}

std::string diffKindName(DiffKind k) {
    switch (k) {
        case DiffKind::Added: return "added";
        case DiffKind::Removed: return "removed";
        case DiffKind::Changed: return "changed";
        case DiffKind::TimingChanged: return "timing-changed";
    }
    return "changed";
}

std::vector<DiffEntry> diffEntries(const EntryMap& before,
                                   const EntryMap& after, double epsilon,
                                   bool includeTiming) {
    double eps = finite(epsilon) ? std::abs(epsilon) : 0.0;
    EntryMap cleanBefore = sanitiseEntries(before);
    EntryMap cleanAfter = sanitiseEntries(after);
    std::set<std::pair<FixtureId, std::string>> keys;
    for (const auto& [id, attrs] : cleanBefore)
        for (const auto& [attr, entry] : attrs) keys.insert({id, attr});
    for (const auto& [id, attrs] : cleanAfter)
        for (const auto& [attr, entry] : attrs) keys.insert({id, attr});
    std::vector<DiffEntry> out;
    for (const auto& [id, attr] : keys) {
        std::optional<prog2::AttrEntry> b, a;
        if (cleanBefore.count(id) && cleanBefore.at(id).count(attr))
            b = cleanBefore.at(id).at(attr);
        if (cleanAfter.count(id) && cleanAfter.at(id).count(attr))
            a = cleanAfter.at(id).at(attr);
        DiffEntry diff;
        diff.fixture = id;
        diff.attribute = attr;
        diff.before = b;
        diff.after = a;
        if (!b && a) {
            diff.kind = DiffKind::Added;
            diff.delta = a->value;
        } else if (b && !a) {
            diff.kind = DiffKind::Removed;
            diff.delta = -b->value;
        } else if (b && a) {
            diff.delta = a->value - b->value;
            bool valueMoved = std::abs(diff.delta) > eps ||
                              a->active != b->active;
            bool timingMoved =
                std::abs(a->fade - b->fade) > eps ||
                std::abs(a->delay - b->delay) > eps;
            if (valueMoved)
                diff.kind = DiffKind::Changed;
            else if (timingMoved && includeTiming)
                diff.kind = DiffKind::TimingChanged;
            else
                continue;
        } else {
            continue;
        }
        out.push_back(diff);
    }
    return out;  // key set order: fixture, then attribute
}
DiffStats diffStats(const std::vector<DiffEntry>& diff) {
    DiffStats stats;
    std::set<FixtureId> fixtures;
    for (const DiffEntry& entry : diff) {
        switch (entry.kind) {
            case DiffKind::Added: ++stats.added; break;
            case DiffKind::Removed: ++stats.removed; break;
            case DiffKind::Changed: ++stats.changed; break;
            case DiffKind::TimingChanged: ++stats.timingChanged; break;
        }
        fixtures.insert(entry.fixture);
        stats.maxAbsDelta =
            std::max(stats.maxAbsDelta, std::abs(entry.delta));
    }
    stats.fixturesTouched = fixtures.size();
    return stats;
}

bool restoreInScope(const RestoreOptions& options, FixtureId fixture,
                    const std::string& attribute) {
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty() || !prog2::validFixture(fixture)) return false;
    if (!options.fixtures.empty() && options.fixtures.count(fixture) == 0)
        return false;
    if (!options.attributes.empty() &&
        normalisedSet(options.attributes).count(attr) == 0)
        return false;
    if (!options.features.empty() &&
        options.features.count(prog2::featureOf(attr)) == 0)
        return false;
    return true;
}

// ================================================ clone / move / swap / shift
std::string cloneModeName(CloneMode m) {
    return m == CloneMode::OverwriteFixture ? "overwrite-fixture" : "merge";
}
std::optional<CloneMode> cloneModeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "merge") return CloneMode::Merge;
    if (n == "overwrite-fixture" || n == "overwrite")
        return CloneMode::OverwriteFixture;
    return std::nullopt;
}

EntryMap planClone(const EntryMap& entries, FixtureId source,
                   const std::vector<FixtureId>& targets,
                   const CloneOptions& options) {
    EntryMap plan;
    if (!prog2::validFixture(source)) return plan;
    EntryMap clean = sanitiseEntries(entries);
    auto sourceIt = clean.find(source);
    if (sourceIt == clean.end()) return plan;
    std::set<std::string> wanted = normalisedSet(options.attributes);
    std::map<std::string, std::string> rename;
    for (const auto& [from, to] : options.rename) {
        std::string f = prog2::normalizeAttr(from);
        std::string t = prog2::normalizeAttr(to);
        if (!f.empty() && !t.empty()) rename[f] = t;
    }
    std::map<std::string, prog2::AttrEntry> cloned;
    for (const auto& [attr, entry] : sourceIt->second) {
        if (!wanted.empty() && wanted.count(attr) == 0) continue;
        if (!options.features.empty() &&
            options.features.count(prog2::featureOf(attr)) == 0)
            continue;
        if (options.activeOnly && !entry.active) continue;
        std::string targetAttr = rename.count(attr) ? rename.at(attr) : attr;
        cloned[targetAttr] = entry;  // later source attr wins a collision
    }
    if (cloned.empty()) return plan;
    for (FixtureId target : sanitiseSelection(targets)) {
        if (target == source) continue;
        plan[target] = cloned;
    }
    return plan;
}

bool swapEntries(EntryMap& entries, FixtureId a, FixtureId b) {
    if (!prog2::validFixture(a) || !prog2::validFixture(b) || a == b)
        return false;
    auto aIt = entries.find(a);
    auto bIt = entries.find(b);
    std::optional<std::map<std::string, prog2::AttrEntry>> aEntries, bEntries;
    if (aIt != entries.end()) aEntries = aIt->second;
    if (bIt != entries.end()) bEntries = bIt->second;
    entries.erase(a);
    entries.erase(b);
    if (bEntries) entries[a] = *bEntries;
    if (aEntries) entries[b] = *aEntries;
    return true;
}

std::size_t shiftEntries(EntryMap& entries,
                         const std::vector<FixtureId>& order,
                         const std::string& attribute, int steps) {
    std::vector<FixtureId> ring = sanitiseSelection(order);
    if (ring.size() < 2 || steps == 0) return 0;
    int n = static_cast<int>(ring.size());
    int shift = ((steps % n) + n) % n;
    if (shift == 0) return 0;
    std::set<std::string> attributes;
    std::string wanted = prog2::normalizeAttr(attribute);
    if (!wanted.empty()) {
        attributes.insert(wanted);
    } else {
        for (FixtureId id : ring) {
            auto it = entries.find(id);
            if (it == entries.end()) continue;
            for (const auto& [attr, entry] : it->second)
                attributes.insert(attr);
        }
    }
    std::size_t changed = 0;
    for (const std::string& attr : attributes) {
        std::vector<std::optional<prog2::AttrEntry>> before;
        for (FixtureId id : ring) {
            auto fixture = entries.find(id);
            if (fixture != entries.end() && fixture->second.count(attr))
                before.push_back(fixture->second.at(attr));
            else
                before.push_back(std::nullopt);
        }
        for (int i = 0; i < n; ++i) {
            // steps=+1: fixture i receives fixture i-1's entry.
            std::optional<prog2::AttrEntry> incoming =
                before[static_cast<std::size_t>((i - shift + n) % n)];
            if (incoming == before[static_cast<std::size_t>(i)]) continue;
            FixtureId id = ring[static_cast<std::size_t>(i)];
            if (incoming)
                entries[id][attr] = *incoming;
            else {
                entries[id].erase(attr);
                if (entries[id].empty()) entries.erase(id);
            }
            ++changed;
        }
    }
    return changed;
}

// ======================================================= programmer query
std::string queryOpName(QueryOp op) {
    switch (op) {
        case QueryOp::Equal: return "equal";
        case QueryOp::NotEqual: return "not-equal";
        case QueryOp::Less: return "less";
        case QueryOp::LessEqual: return "less-equal";
        case QueryOp::Greater: return "greater";
        case QueryOp::GreaterEqual: return "greater-equal";
        case QueryOp::Between: return "between";
        case QueryOp::Present: return "present";
        case QueryOp::Absent: return "absent";
        case QueryOp::Active: return "active";
        case QueryOp::Inactive: return "inactive";
    }
    return "present";
}
std::optional<QueryOp> queryOpFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "=" || n == "==" || n == "eq") return QueryOp::Equal;
    if (n == "!=" || n == "ne") return QueryOp::NotEqual;
    if (n == "<") return QueryOp::Less;
    if (n == "<=") return QueryOp::LessEqual;
    if (n == ">") return QueryOp::Greater;
    if (n == ">=") return QueryOp::GreaterEqual;
    for (QueryOp op : {QueryOp::Equal, QueryOp::NotEqual, QueryOp::Less,
                       QueryOp::LessEqual, QueryOp::Greater,
                       QueryOp::GreaterEqual, QueryOp::Between,
                       QueryOp::Present, QueryOp::Absent, QueryOp::Active,
                       QueryOp::Inactive})
        if (queryOpName(op) == n) return op;
    return std::nullopt;
}

std::vector<std::string> QueryCondition::validate() const {
    std::vector<std::string> problems;
    if (prog2::normalizeAttr(attribute).empty())
        problems.push_back("query condition has no attribute");
    if (!finite(value) || !finite(value2) || !finite(epsilon) ||
        epsilon < 0.0)
        problems.push_back("query condition on '" + attribute +
                           "' has a non-finite value or epsilon");
    return problems;
}
std::vector<std::string> ProgrammerQuery::validate() const {
    std::vector<std::string> problems;
    for (const QueryCondition& condition : conditions) {
        auto own = condition.validate();
        problems.insert(problems.end(), own.begin(), own.end());
    }
    for (FixtureId fixture : fixtures)
        if (!prog2::validFixture(fixture))
            problems.push_back("query scope holds an invalid fixture");
    return problems;
}

namespace {
bool conditionMatches(const EntryMap& entries, FixtureId fixture,
                      const QueryCondition& condition) {
    std::string attr = prog2::normalizeAttr(condition.attribute);
    if (attr.empty()) return false;
    std::optional<prog2::AttrEntry> entry;
    auto fixtureIt = entries.find(fixture);
    if (fixtureIt != entries.end() && fixtureIt->second.count(attr))
        entry = fixtureIt->second.at(attr);
    double eps = finite(condition.epsilon) ? std::abs(condition.epsilon) : 0.0;
    double v = prog2::clamp01(condition.value);
    switch (condition.op) {
        case QueryOp::Present: return entry.has_value();
        case QueryOp::Absent: return !entry.has_value();
        case QueryOp::Active: return entry && entry->active;
        case QueryOp::Inactive: return entry && !entry->active;
        case QueryOp::Equal:
            return entry && std::abs(entry->value - v) <= eps;
        case QueryOp::NotEqual:
            return entry && std::abs(entry->value - v) > eps;
        case QueryOp::Less: return entry && entry->value < v - eps;
        case QueryOp::LessEqual: return entry && entry->value <= v + eps;
        case QueryOp::Greater: return entry && entry->value > v + eps;
        case QueryOp::GreaterEqual: return entry && entry->value >= v - eps;
        case QueryOp::Between: {
            if (!entry) return false;
            double lo = std::min(v, prog2::clamp01(condition.value2));
            double hi = std::max(v, prog2::clamp01(condition.value2));
            return entry->value >= lo - eps && entry->value <= hi + eps;
        }
    }
    return false;
}
} // namespace

std::vector<FixtureId> evaluateQuery(const EntryMap& entries,
                                     const ProgrammerQuery& query) {
    EntryMap clean = sanitiseEntries(entries);
    std::set<FixtureId> universe;
    if (!query.fixtures.empty()) {
        for (FixtureId id : query.fixtures)
            if (prog2::validFixture(id)) universe.insert(id);
    } else {
        for (const auto& [id, attrs] : clean)
            if (!attrs.empty()) universe.insert(id);
    }
    std::vector<FixtureId> out;
    for (FixtureId id : universe) {
        bool matches = true;
        for (const QueryCondition& condition : query.conditions)
            if (!conditionMatches(clean, id, condition)) {
                matches = false;
                break;
            }
        if (matches) out.push_back(id);
    }
    return out;
}
std::set<std::pair<FixtureId, std::string>> matchingKeys(
    const EntryMap& entries, const ProgrammerQuery& query) {
    EntryMap clean = sanitiseEntries(entries);
    std::set<std::string> attributes;
    for (const QueryCondition& condition : query.conditions) {
        std::string attr = prog2::normalizeAttr(condition.attribute);
        if (!attr.empty()) attributes.insert(attr);
    }
    std::set<std::pair<FixtureId, std::string>> out;
    for (FixtureId id : evaluateQuery(clean, query)) {
        auto fixture = clean.find(id);
        if (fixture == clean.end()) continue;
        for (const std::string& attr : attributes)
            if (fixture->second.count(attr)) out.insert({id, attr});
    }
    return out;
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog11Desk::desk() {
    return prog10.prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
const prog2::ProgrammerDesk& Prog11Desk::desk() const {
    return prog10.prog9.prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
void Prog11Desk::journal(const std::string& kind, const std::string& label,
                         std::size_t applied, std::size_t skipped, bool ok) {
    prog10.prog9.prog8.prog7.prog6.prog5.journal.record(kind, label, "",
                                                        applied, skipped, ok);
}
bool Prog11Desk::guard(FixtureId fixture, const std::string& attribute,
                       std::optional<double> value,
                       EditReport11& report) const {
    if (desk().park.isParked(fixture, attribute)) {
        ++report.skippedParked;
        return false;
    }
    if (prog10.prog9.locks.isLocked(fixture, attribute)) {
        ++report.skippedLocked;
        return false;
    }
    if (!prog10.operators.allows(fixture, attribute, value)) {
        ++report.skippedDenied;
        return false;
    }
    return true;
}

EditReport11 Prog11Desk::goHome(const std::string& attribute,
                                bool selectedOnly) {
    EditReport11 report;
    report.blind = desk().blind();
    std::string attr = prog2::normalizeAttr(attribute);
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    std::vector<FixtureId> fixtures;
    if (selectedOnly) {
        fixtures = state.selection.ids();
    } else if (!attr.empty()) {
        for (const auto& [id, attrs] : state.entries) fixtures.push_back(id);
    } else {
        for (const auto& [id, attrs] : state.entries) fixtures.push_back(id);
    }
    for (FixtureId id : fixtures) {
        std::vector<std::string> attributes;
        if (!attr.empty()) {
            attributes.push_back(attr);
        } else {
            auto fixture = state.entries.find(id);
            if (fixture != state.entries.end())
                for (const auto& [name, entry] : fixture->second)
                    attributes.push_back(name);
        }
        for (const std::string& name : attributes) {
            auto home = homes.homeFor(id, name);
            if (!home) {
                ++report.skippedOther;
                continue;
            }
            if (!guard(id, name, *home, report)) continue;
            prog2::AttrEntry entry;
            auto fixture = state.entries.find(id);
            if (fixture != state.entries.end() && fixture->second.count(name))
                entry = fixture->second.at(name);  // keep timing
            entry.value = *home;
            entry.active = true;
            state.entries[id][name] = entry;
            ++report.applied;
        }
    }
    desk().activeProgrammer().restore(std::move(state));
    journal("home", attr.empty() ? "go home" : "go home " + attr,
            report.applied, report.skipped());
    return report;
}
std::size_t Prog11Desk::captureHomes(bool perFixture, bool selectedOnly) {
    std::set<FixtureId> scope;
    if (selectedOnly)
        for (FixtureId id : desk().activeProgrammer().selection().ids())
            scope.insert(id);
    std::size_t written = homes.capture(
        desk().activeProgrammer().entries(), perFixture, scope);
    journal("home", "capture homes", written, 0, written > 0);
    return written;
}
std::vector<HomeDiff> Prog11Desk::homeDiff(bool selectedOnly) const {
    ValueMap values = desk().activeProgrammer().activeValues();
    if (selectedOnly) {
        std::set<FixtureId> scope;
        for (FixtureId id : desk().activeProgrammer().selection().ids())
            scope.insert(id);
        for (auto it = values.begin(); it != values.end();)
            if (scope.count(it->first) == 0)
                it = values.erase(it);
            else
                ++it;
    }
    return diffFromHome(values, homes);
}

EditReport11 Prog11Desk::applyText(const std::string& attribute,
                                   const std::string& text,
                                   std::optional<ValueFormat> format,
                                   bool relative) {
    EditReport11 report;
    report.blind = desk().blind();
    std::string attr = prog2::normalizeAttr(attribute);
    std::optional<double> absolute;
    if (!relative) absolute = parseValue(text, format);
    if (attr.empty() || (!relative && !absolute)) {
        report.skippedOther = 1;
        journal("value-entry", "apply text " + attr, 0, 1, false);
        return report;
    }
    ValueMap current = outputValues();
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    for (FixtureId id : state.selection.ids()) {
        std::optional<double> value = absolute;
        if (relative) {
            double from = 0.0;
            auto fixture = state.entries.find(id);
            if (fixture != state.entries.end() && fixture->second.count(attr))
                from = fixture->second.at(attr).value;
            else if (current.count(id) && current.at(id).count(attr))
                from = current.at(id).at(attr);
            value = parseRelativeValue(text, from, format);
            if (!value) {
                ++report.skippedOther;
                continue;
            }
        }
        if (!guard(id, attr, *value, report)) continue;
        prog2::AttrEntry entry;
        auto fixture = state.entries.find(id);
        if (fixture != state.entries.end() && fixture->second.count(attr))
            entry = fixture->second.at(attr);
        entry.value = *value;
        entry.active = true;
        state.entries[id][attr] = entry;
        ++report.applied;
    }
    desk().activeProgrammer().restore(std::move(state));
    journal("value-entry", "apply text " + attr, report.applied,
            report.skipped());
    return report;
}
EditReport11 Prog11Desk::stepSelectionValue(const std::string& attribute,
                                            int steps, ValueFormat format,
                                            bool coarse) {
    EditReport11 report;
    report.blind = desk().blind();
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty() || steps == 0) {
        report.skippedOther = 1;
        journal("value-entry", "step " + attr, 0, 1, false);
        return report;
    }
    ValueMap current = outputValues();
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    for (FixtureId id : state.selection.ids()) {
        double from = 0.0;
        auto fixture = state.entries.find(id);
        if (fixture != state.entries.end() && fixture->second.count(attr))
            from = fixture->second.at(attr).value;
        else if (current.count(id) && current.at(id).count(attr))
            from = current.at(id).at(attr);
        double value = stepValue(from, steps, format, coarse);
        if (!guard(id, attr, value, report)) continue;
        prog2::AttrEntry entry;
        if (fixture != state.entries.end() && fixture->second.count(attr))
            entry = fixture->second.at(attr);
        entry.value = value;
        entry.active = true;
        state.entries[id][attr] = entry;
        ++report.applied;
    }
    desk().activeProgrammer().restore(std::move(state));
    journal("value-entry", "step " + attr, report.applied, report.skipped());
    return report;
}

bool Prog11Desk::captureSnapshot(int id, std::string name, bool replace) {
    const prog2::Programmer& programmer = desk().activeProgrammer();
    bool ok = snapshots.capture(id, name, programmer.entries(),
                                programmer.selection().ids(), replace);
    journal("snapshot", "capture " + name, ok ? 1 : 0, 0, ok);
    return ok;
}
EditReport11 Prog11Desk::restoreSnapshot(int id,
                                         const RestoreOptions& options) {
    EditReport11 report;
    report.blind = desk().blind();
    const Snapshot* snapshot = snapshots.find(id);
    if (snapshot == nullptr) {
        report.skippedOther = 1;
        journal("snapshot", "restore", 0, 1, false);
        return report;
    }
    Snapshot copy = *snapshot;  // restore may not alias the book
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    if (!options.merge) {
        // Remove in-scope keys the snapshot does not carry; guarded
        // keys survive and are counted.
        for (auto fixtureIt = state.entries.begin();
             fixtureIt != state.entries.end();) {
            FixtureId fixture = fixtureIt->first;
            for (auto attrIt = fixtureIt->second.begin();
                 attrIt != fixtureIt->second.end();) {
                const std::string& attr = attrIt->first;
                bool inSnapshot =
                    copy.entries.count(fixture) &&
                    copy.entries.at(fixture).count(attr) &&
                    (!options.activeOnly ||
                     copy.entries.at(fixture).at(attr).active);
                if (!restoreInScope(options, fixture, attr) || inSnapshot) {
                    ++attrIt;
                    continue;
                }
                if (!guard(fixture, attr, std::nullopt, report)) {
                    ++attrIt;
                    continue;
                }
                attrIt = fixtureIt->second.erase(attrIt);
                ++report.removed;
            }
            if (fixtureIt->second.empty())
                fixtureIt = state.entries.erase(fixtureIt);
            else
                ++fixtureIt;
        }
    }
    for (const auto& [fixture, attrs] : copy.entries)
        for (const auto& [attr, entry] : attrs) {
            if (!restoreInScope(options, fixture, attr)) continue;
            if (options.activeOnly && !entry.active) {
                ++report.skippedOther;
                continue;
            }
            if (!guard(fixture, attr, entry.value, report)) continue;
            state.entries[fixture][attr] = entry;
            ++report.applied;
        }
    if (options.restoreSelection)
        state.selection.set(copy.selection);
    desk().activeProgrammer().restore(std::move(state));
    journal("snapshot", "restore " + copy.name, report.applied,
            report.skipped());
    return report;
}
std::vector<DiffEntry> Prog11Desk::compareSnapshot(int id) const {
    const Snapshot* snapshot = snapshots.find(id);
    if (snapshot == nullptr) return {};
    return diffEntries(snapshot->entries,
                       desk().activeProgrammer().entries());
}
std::vector<DiffEntry> Prog11Desk::compareSnapshots(int a, int b) const {
    const Snapshot* first = snapshots.find(a);
    const Snapshot* second = snapshots.find(b);
    if (first == nullptr || second == nullptr) return {};
    return diffEntries(first->entries, second->entries);
}

EditReport11 Prog11Desk::cloneFixture(FixtureId source,
                                      const std::vector<FixtureId>& targets,
                                      const CloneOptions& options,
                                      CloneMode mode) {
    EditReport11 report;
    report.blind = desk().blind();
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    EntryMap plan = planClone(state.entries, source, targets, options);
    if (plan.empty()) {
        report.skippedOther = 1;
        journal("clone", "clone fixture " + std::to_string(source), 0, 1,
                false);
        return report;
    }
    for (const auto& [target, attrs] : plan) {
        if (mode == CloneMode::OverwriteFixture) {
            auto existing = state.entries.find(target);
            if (existing != state.entries.end()) {
                std::map<std::string, prog2::AttrEntry> kept;
                for (const auto& [attr, entry] : existing->second) {
                    EditReport11 probe;
                    if (!guard(target, attr, entry.value, probe))
                        kept[attr] = entry;  // guarded keys survive
                }
                // Removed = existing keys the clone does not rewrite
                // (guarded survivors in `kept` are not removed).
                for (const auto& [attr, entry] : existing->second)
                    if (attrs.count(attr) == 0 && kept.count(attr) == 0)
                        ++report.removed;
                if (kept.empty())
                    state.entries.erase(target);
                else
                    state.entries[target] = std::move(kept);
            }
        }
        for (const auto& [attr, entry] : attrs) {
            if (!guard(target, attr, entry.value, report)) continue;
            state.entries[target][attr] = entry;
            ++report.applied;
        }
    }
    desk().activeProgrammer().restore(std::move(state));
    journal("clone", "clone fixture " + std::to_string(source),
            report.applied, report.skipped());
    return report;
}
EditReport11 Prog11Desk::moveFixture(FixtureId source, FixtureId target,
                                     const CloneOptions& options,
                                     CloneMode mode) {
    // Source keys the plan carries (pre-rename names) are the ones
    // move clears — and only when the target write landed.
    EntryMap before = desk().activeProgrammer().entries();
    EntryMap plan = planClone(before, source, {target}, options);
    EditReport11 report = cloneFixture(source, {target}, options, mode);
    if (report.applied == 0 || plan.empty()) return report;
    std::set<std::string> clonedAttrs;
    std::map<std::string, std::string> rename;
    for (const auto& [from, to] : options.rename)
        rename[prog2::normalizeAttr(from)] = prog2::normalizeAttr(to);
    std::set<std::string> wanted = normalisedSet(options.attributes);
    auto sourceIt = before.find(source);
    if (sourceIt != before.end())
        for (const auto& [attr, entry] : sourceIt->second) {
            if (!wanted.empty() && wanted.count(attr) == 0) continue;
            if (!options.features.empty() &&
                options.features.count(prog2::featureOf(attr)) == 0)
                continue;
            if (options.activeOnly && !entry.active) continue;
            std::string targetAttr =
                rename.count(attr) ? rename.at(attr) : attr;
            // Only clear when that key actually landed on the target.
            auto targetEntries =
                desk().activeProgrammer().entries().find(target);
            if (targetEntries != desk().activeProgrammer().entries().end() &&
                targetEntries->second.count(targetAttr) &&
                targetEntries->second.at(targetAttr) == entry)
                clonedAttrs.insert(attr);
        }
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    for (const std::string& attr : clonedAttrs) {
        EditReport11 probe;
        if (!guard(source, attr, std::nullopt, probe)) {
            report.skippedParked += probe.skippedParked;
            report.skippedLocked += probe.skippedLocked;
            report.skippedDenied += probe.skippedDenied;
            continue;
        }
        if (state.entries.count(source) && state.entries[source].erase(attr))
            ++report.removed;
    }
    if (state.entries.count(source) && state.entries[source].empty())
        state.entries.erase(source);
    desk().activeProgrammer().restore(std::move(state));
    journal("clone",
            "move fixture " + std::to_string(source) + " to " +
                std::to_string(target),
            report.applied, report.skipped());
    return report;
}
EditReport11 Prog11Desk::swapFixtures(FixtureId a, FixtureId b) {
    EditReport11 report;
    report.blind = desk().blind();
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    if (!prog2::validFixture(a) || !prog2::validFixture(b) || a == b) {
        report.skippedOther = 1;
        journal("clone", "swap fixtures", 0, 1, false);
        return report;
    }
    // All-or-nothing preflight over every key on both fixtures.
    EditReport11 probe;
    for (FixtureId fixture : {a, b}) {
        auto it = state.entries.find(fixture);
        if (it == state.entries.end()) continue;
        for (const auto& [attr, entry] : it->second)
            guard(fixture, attr, entry.value, probe);
    }
    if (probe.skipped() > 0) {
        report.skippedParked = probe.skippedParked;
        report.skippedLocked = probe.skippedLocked;
        report.skippedDenied = probe.skippedDenied;
        journal("clone", "swap fixtures", 0, report.skipped(), false);
        return report;
    }
    std::size_t keys = 0;
    for (FixtureId fixture : {a, b}) {
        auto it = state.entries.find(fixture);
        if (it != state.entries.end()) keys += it->second.size();
    }
    swapEntries(state.entries, a, b);
    report.applied = keys;
    desk().activeProgrammer().restore(std::move(state));
    journal("clone",
            "swap fixtures " + std::to_string(a) + "/" + std::to_string(b),
            report.applied, 0);
    return report;
}
EditReport11 Prog11Desk::shiftSelection(const std::string& attribute,
                                        int steps) {
    EditReport11 report;
    report.blind = desk().blind();
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    std::vector<FixtureId> order = state.selection.ids();
    std::string attr = prog2::normalizeAttr(attribute);
    if (order.size() < 2 || steps == 0) {
        report.skippedOther = 1;
        journal("clone", "shift selection", 0, 1, false);
        return report;
    }
    // All-or-nothing preflight: every key the rotation would move
    // (present keys, plus holes that would receive a value).
    EntryMap trial = state.entries;
    std::size_t wouldChange = shiftEntries(trial, order, attr, steps);
    EditReport11 probe;
    std::set<std::string> attributes;
    if (!attr.empty()) {
        attributes.insert(attr);
    } else {
        for (FixtureId id : order) {
            auto it = state.entries.find(id);
            if (it == state.entries.end()) continue;
            for (const auto& [name, entry] : it->second)
                attributes.insert(name);
        }
    }
    for (FixtureId id : order)
        for (const std::string& name : attributes) {
            bool presentBefore = state.entries.count(id) &&
                                 state.entries.at(id).count(name);
            bool presentAfter =
                trial.count(id) && trial.at(id).count(name);
            bool differs =
                presentBefore != presentAfter ||
                (presentBefore && presentAfter &&
                 !(state.entries.at(id).at(name) == trial.at(id).at(name)));
            if (!differs) continue;
            std::optional<double> value;
            if (presentAfter) value = trial.at(id).at(name).value;
            guard(id, name, value, probe);
        }
    if (probe.skipped() > 0) {
        report.skippedParked = probe.skippedParked;
        report.skippedLocked = probe.skippedLocked;
        report.skippedDenied = probe.skippedDenied;
        journal("clone", "shift selection", 0, report.skipped(), false);
        return report;
    }
    state.entries = std::move(trial);
    report.applied = wouldChange;
    desk().activeProgrammer().restore(std::move(state));
    journal("clone", "shift selection", report.applied, 0);
    return report;
}

std::vector<FixtureId> Prog11Desk::queryFixtures(
    const ProgrammerQuery& query) const {
    return evaluateQuery(desk().activeProgrammer().entries(), query);
}
std::vector<FixtureId> Prog11Desk::selectQuery(const ProgrammerQuery& query,
                                               prog2::RecallMode mode) {
    std::vector<FixtureId> fixtures = queryFixtures(query);
    desk().activeProgrammer().select(fixtures, mode);
    journal("query", "select matching", fixtures.size(), 0);
    return fixtures;
}
EditReport11 Prog11Desk::replaceQuery(const ProgrammerQuery& query,
                                      double value,
                                      const std::string& attribute) {
    EditReport11 report;
    report.blind = desk().blind();
    if (!finite(value)) {
        report.skippedOther = 1;
        journal("query", "replace matching", 0, 1, false);
        return report;
    }
    double v = prog2::clamp01(value);
    std::string attr = prog2::normalizeAttr(attribute);
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    std::set<std::pair<FixtureId, std::string>> keys;
    if (!attr.empty()) {
        for (FixtureId id : evaluateQuery(state.entries, query))
            if (state.entries.count(id) && state.entries.at(id).count(attr))
                keys.insert({id, attr});
    } else {
        keys = matchingKeys(state.entries, query);
    }
    for (const auto& [id, name] : keys) {
        if (!guard(id, name, v, report)) continue;
        state.entries[id][name].value = v;
        state.entries[id][name].active = true;
        ++report.applied;
    }
    desk().activeProgrammer().restore(std::move(state));
    journal("query", "replace matching", report.applied, report.skipped());
    return report;
}
EditReport11 Prog11Desk::removeQuery(const ProgrammerQuery& query,
                                     bool deactivate) {
    EditReport11 report;
    report.blind = desk().blind();
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    auto keys = matchingKeys(state.entries, query);
    for (const auto& [id, name] : keys) {
        if (!guard(id, name, std::nullopt, report)) continue;
        if (deactivate) {
            state.entries[id][name].active = false;
            ++report.applied;
        } else {
            state.entries[id].erase(name);
            if (state.entries[id].empty()) state.entries.erase(id);
            ++report.removed;
        }
    }
    desk().activeProgrammer().restore(std::move(state));
    journal("query", deactivate ? "deactivate matching" : "remove matching",
            report.applied + report.removed, report.skipped());
    return report;
}

std::vector<std::string> Prog11Desk::validateAll(double loopDuration) const {
    std::vector<std::string> problems = prog10.validateAll(loopDuration);
    auto append = [&](const std::vector<std::string>& more) {
        problems.insert(problems.end(), more.begin(), more.end());
    };
    append(homes.validate());
    append(snapshots.validate());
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

std::string Prog11Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(11);
    root.object["prog10"] = Json::makeString(prog10.toJson());

    Json homesJson = Json::makeObject();
    homesJson.object["useConvention"] = Json::makeBool(homes.useConvention);
    Json homeValues = Json::makeArray();
    for (const HomeValue& home : homes.list()) {
        Json j = Json::makeObject();
        j.object["fixture"] = Json::makeNumber(home.fixture);
        j.object["attribute"] = Json::makeString(home.attribute);
        j.object["value"] = Json::makeNumber(home.value);
        j.object["notes"] = Json::makeString(home.notes);
        homeValues.array.push_back(std::move(j));
    }
    homesJson.object["values"] = std::move(homeValues);
    Json featureHomes = Json::makeObject();
    for (const auto& [feature, value] : homes.featureHomes())
        featureHomes.object[prog2::featureName(feature)] =
            Json::makeNumber(value);
    homesJson.object["featureHomes"] = std::move(featureHomes);
    root.object["homes"] = std::move(homesJson);

    Json snapshotsJson = Json::makeArray();
    for (const Snapshot& snapshot : snapshots.list()) {
        Json j = Json::makeObject();
        j.object["id"] = Json::makeNumber(snapshot.id);
        j.object["name"] = Json::makeString(snapshot.name);
        j.object["locked"] = Json::makeBool(snapshot.locked);
        j.object["notes"] = Json::makeString(snapshot.notes);
        Json selection = Json::makeArray();
        for (FixtureId id : snapshot.selection)
            selection.array.push_back(Json::makeNumber(id));
        j.object["selection"] = std::move(selection);
        Json entries = Json::makeArray();
        for (const auto& [fixture, attrs] : snapshot.entries)
            for (const auto& [attr, entry] : attrs) {
                Json e = Json::makeObject();
                e.object["fixture"] = Json::makeNumber(fixture);
                e.object["attribute"] = Json::makeString(attr);
                e.object["value"] = Json::makeNumber(entry.value);
                e.object["fade"] = Json::makeNumber(entry.fade);
                e.object["delay"] = Json::makeNumber(entry.delay);
                e.object["active"] = Json::makeBool(entry.active);
                entries.array.push_back(std::move(e));
            }
        j.object["entries"] = std::move(entries);
        snapshotsJson.array.push_back(std::move(j));
    }
    root.object["snapshots"] = std::move(snapshotsJson);

    std::string out;
    dumpJsonInto(root, out);
    return out;
}

bool Prog11Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog11: malformed JSON");
    const Json* prog10Json = root->find("prog10");
    if (prog10Json == nullptr || prog10Json->type != Json::Type::String)
        return fail("prog11: missing prog10 document");

    // Build into a scratch desk first: malformed input (including a
    // malformed nested prog10 document) mutates nothing.
    Prog11Desk scratch;
    std::string nestedError;
    if (!scratch.prog10.fromJson(prog10Json->str, &nestedError))
        return fail("prog11: nested prog10 invalid: " + nestedError);

    if (const Json* homesJson = root->find("homes");
        homesJson && homesJson->type == Json::Type::Object) {
        if (const Json* v = homesJson->find("useConvention"))
            scratch.homes.useConvention = v->flag();
        std::map<std::pair<FixtureId, std::string>, HomeValue> all;
        if (const Json* list = homesJson->find("values");
            list && list->type == Json::Type::Array)
            for (const Json& item : list->array) {
                HomeValue home;
                if (const Json* v = item.find("fixture"))
                    home.fixture = static_cast<FixtureId>(v->num());
                if (const Json* v = item.find("attribute"))
                    home.attribute = v->text();
                if (const Json* v = item.find("value"))
                    home.value = v->num();
                if (const Json* v = item.find("notes"))
                    home.notes = v->text();
                all[{home.fixture, prog2::normalizeAttr(home.attribute)}] =
                    home;
            }
        std::map<FeatureGroup, double> featureHomes;
        if (const Json* map = homesJson->find("featureHomes");
            map && map->type == Json::Type::Object)
            for (const auto& [name, value] : map->object)
                if (auto feature = featureFromName(name))
                    featureHomes[*feature] = value.num();
        scratch.homes.setAll(std::move(all), std::move(featureHomes));
    }
    if (const Json* list = root->find("snapshots");
        list && list->type == Json::Type::Array) {
        std::map<int, Snapshot> all;
        for (const Json& item : list->array) {
            Snapshot snapshot;
            if (const Json* v = item.find("id"))
                snapshot.id = static_cast<int>(v->num());
            if (const Json* v = item.find("name")) snapshot.name = v->text();
            if (const Json* v = item.find("locked"))
                snapshot.locked = v->flag();
            if (const Json* v = item.find("notes"))
                snapshot.notes = v->text();
            if (const Json* selection = item.find("selection");
                selection && selection->type == Json::Type::Array)
                for (const Json& id : selection->array)
                    snapshot.selection.push_back(
                        static_cast<FixtureId>(id.num()));
            if (const Json* entries = item.find("entries");
                entries && entries->type == Json::Type::Array)
                for (const Json& e : entries->array) {
                    FixtureId fixture = 0;
                    std::string attr;
                    prog2::AttrEntry entry;
                    if (const Json* v = e.find("fixture"))
                        fixture = static_cast<FixtureId>(v->num());
                    if (const Json* v = e.find("attribute"))
                        attr = v->text();
                    if (const Json* v = e.find("value"))
                        entry.value = v->num();
                    if (const Json* v = e.find("fade"))
                        entry.fade = v->num();
                    if (const Json* v = e.find("delay"))
                        entry.delay = v->num();
                    if (const Json* v = e.find("active"))
                        entry.active = v->flag(true);
                    if (prog2::validFixture(fixture) &&
                        !prog2::normalizeAttr(attr).empty())
                        snapshot.entries[fixture][attr] = entry;
                }
            if (snapshot.id > 0) all[snapshot.id] = std::move(snapshot);
        }
        scratch.snapshots.setSnapshots(std::move(all));
    }

    *this = std::move(scratch);
    if (error) error->clear();
    return true;
}

} // namespace lumen::prog11

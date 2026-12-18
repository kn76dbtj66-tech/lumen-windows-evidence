// LUMEN prog9 implementation. See include/lumen/prog9/prog9.hpp.
#include "lumen/prog9/prog9.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <sstream>

namespace lumen::prog9 {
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
double saneScale(double v) { return finite(v) ? v : 1.0; }
double saneOffset(double v) { return finite(v) ? v : 0.0; }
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
EntryMap sanitiseEntries(const EntryMap& in) {
    EntryMap out;
    for (const auto& [id, attrs] : in) {
        if (!prog2::validFixture(id)) continue;
        for (const auto& [attr, entry] : attrs) {
            std::string name = prog2::normalizeAttr(attr);
            if (name.empty()) continue;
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
std::vector<FixtureId> dedupeFixtures(std::vector<FixtureId> ids) {
    std::vector<FixtureId> out;
    std::set<FixtureId> seen;
    for (FixtureId id : ids)
        if (prog2::validFixture(id) && seen.insert(id).second)
            out.push_back(id);
    return out;
}
bool containsText(const std::string& haystack, const std::string& needle) {
    return needle.empty() ||
           lower(haystack).find(lower(needle)) != std::string::npos;
}

} // namespace

// ============================================================ param locks
bool ParameterLocks::lock(FixtureId fixture, const std::string& attribute,
                          std::string owner, std::string reason) {
    std::string attr = prog2::normalizeAttr(attribute);
    if (fixture < 0) return false;
    if (fixture == 0 && attr.empty()) return false;
    auto key = std::make_pair(fixture, attr);
    if (locks_.count(key) > 0) return false;
    ParameterLock entry;
    entry.fixture = fixture;
    entry.attribute = attr;
    entry.owner = trim(std::move(owner));
    entry.reason = trim(std::move(reason));
    entry.seq = nextSeq_++;
    locks_[key] = std::move(entry);
    return true;
}
bool ParameterLocks::lockFixture(FixtureId fixture, std::string owner,
                                 std::string reason) {
    if (!prog2::validFixture(fixture)) return false;
    return lock(fixture, "", std::move(owner), std::move(reason));
}
bool ParameterLocks::lockAttribute(const std::string& attribute,
                                   std::string owner, std::string reason) {
    if (prog2::normalizeAttr(attribute).empty()) return false;
    return lock(0, attribute, std::move(owner), std::move(reason));
}
bool ParameterLocks::unlock(FixtureId fixture, const std::string& attribute,
                            const std::string& owner, bool force) {
    auto key = std::make_pair(fixture, prog2::normalizeAttr(attribute));
    auto it = locks_.find(key);
    if (it == locks_.end()) return false;
    if (!force && !it->second.owner.empty() &&
        lower(it->second.owner) != lower(trim(owner)))
        return false;
    locks_.erase(it);
    return true;
}
bool ParameterLocks::unlockFixture(FixtureId fixture,
                                   const std::string& owner, bool force) {
    return unlock(fixture, "", owner, force);
}
bool ParameterLocks::unlockAttribute(const std::string& attribute,
                                     const std::string& owner, bool force) {
    return unlock(0, attribute, owner, force);
}
std::optional<ParameterLock> ParameterLocks::lockFor(
    FixtureId fixture, const std::string& attribute) const {
    std::string attr = prog2::normalizeAttr(attribute);
    auto exact = locks_.find({fixture, attr});
    if (exact != locks_.end()) return exact->second;
    auto fixtureWide = locks_.find({fixture, ""});
    if (fixtureWide != locks_.end()) return fixtureWide->second;
    auto attributeWide = locks_.find({0, attr});
    if (attributeWide != locks_.end()) return attributeWide->second;
    return std::nullopt;
}
bool ParameterLocks::isLocked(FixtureId fixture,
                              const std::string& attribute) const {
    return lockFor(fixture, attribute).has_value();
}
bool ParameterLocks::isFixtureLocked(FixtureId fixture) const {
    return locks_.count({fixture, ""}) > 0;
}
std::vector<ParameterLock> ParameterLocks::list() const {
    std::vector<ParameterLock> out;
    for (const auto& [key, entry] : locks_) out.push_back(entry);
    std::sort(out.begin(), out.end(), [](const ParameterLock& a,
                                         const ParameterLock& b) {
        return a.seq < b.seq;
    });
    return out;
}
std::vector<ParameterLock> ParameterLocks::forFixture(
    FixtureId fixture) const {
    std::vector<ParameterLock> out;
    for (const ParameterLock& entry : list())
        if (entry.fixture == fixture || entry.fixture == 0)
            out.push_back(entry);
    return out;
}
std::vector<ParameterLock> ParameterLocks::forOwner(
    const std::string& owner) const {
    std::vector<ParameterLock> out;
    for (const ParameterLock& entry : list())
        if (lower(entry.owner) == lower(trim(owner))) out.push_back(entry);
    return out;
}
std::size_t ParameterLocks::countLockedIn(const ValueMap& values) const {
    std::size_t n = 0;
    for (const auto& [id, attrs] : values)
        for (const auto& [attr, value] : attrs)
            if (isLocked(id, attr)) ++n;
    return n;
}
std::vector<std::string> ParameterLocks::validate() const {
    std::vector<std::string> problems;
    for (const auto& [key, entry] : locks_) {
        if (key.first == 0 && key.second.empty())
            problems.push_back("lock: global lock with no attribute");
        if (key.first < 0)
            problems.push_back("lock: negative fixture " +
                               std::to_string(key.first));
        if (entry.fixture != key.first || entry.attribute != key.second)
            problems.push_back("lock: key/entry mismatch");
    }
    return problems;
}
void ParameterLocks::setLocks(
    std::map<std::pair<FixtureId, std::string>, ParameterLock> locks) {
    locks_.clear();
    nextSeq_ = 1;
    for (auto& [key, entry] : locks) {
        if (key.first < 0 || (key.first == 0 && key.second.empty()))
            continue;
        entry.fixture = key.first;
        entry.attribute = prog2::normalizeAttr(key.second);
        if (entry.seq == 0) entry.seq = nextSeq_;
        nextSeq_ = std::max(nextSeq_, entry.seq + 1);
        locks_[{entry.fixture, entry.attribute}] = entry;
    }
}

// =============================================================== clipboard
std::size_t Clip::valueCount() const {
    std::size_t n = 0;
    for (const auto& [id, attrs] : entries) n += attrs.size();
    return n;
}
std::size_t Clip::activeCount() const {
    std::size_t n = 0;
    for (const auto& [id, attrs] : entries)
        for (const auto& [attr, entry] : attrs)
            if (entry.active) ++n;
    return n;
}
std::vector<FixtureId> Clip::fixtures() const {
    std::vector<FixtureId> out;
    for (const auto& [id, attrs] : entries)
        if (!attrs.empty()) out.push_back(id);
    return out;
}
std::set<std::string> Clip::attributes() const {
    std::set<std::string> out;
    for (const auto& [id, attrs] : entries)
        for (const auto& [attr, entry] : attrs) out.insert(attr);
    return out;
}
ValueMap Clip::values(bool activeOnly) const {
    ValueMap out;
    for (const auto& [id, attrs] : entries)
        for (const auto& [attr, entry] : attrs)
            if (entry.active || !activeOnly) out[id][attr] = entry.value;
    return out;
}
Clip clipFromValues(const ValueMap& values, std::string name,
                    std::string source) {
    Clip clip;
    clip.name = trim(std::move(name));
    clip.source = trim(std::move(source));
    for (const auto& [id, attrs] : sanitiseValues(values))
        for (const auto& [attr, value] : attrs) {
            prog2::AttrEntry entry;
            entry.value = value;
            clip.entries[id][attr] = entry;
        }
    return clip;
}
Clip clipFromEntries(const EntryMap& entries, std::string name,
                     std::string source,
                     const std::set<std::string>& attributes,
                     const std::set<FixtureId>& fixtures) {
    std::set<std::string> wanted;
    for (const std::string& attr : attributes) {
        std::string norm = prog2::normalizeAttr(attr);
        if (!norm.empty()) wanted.insert(norm);
    }
    Clip clip;
    clip.name = trim(std::move(name));
    clip.source = trim(std::move(source));
    for (const auto& [id, attrs] : sanitiseEntries(entries)) {
        if (!fixtures.empty() && fixtures.count(id) == 0) continue;
        for (const auto& [attr, entry] : attrs)
            if (wanted.empty() || wanted.count(attr) > 0)
                clip.entries[id][attr] = entry;
    }
    return clip;
}

Clipboard::Clipboard(std::size_t capacity) { setCapacity(capacity); }
void Clipboard::setCapacity(std::size_t capacity) {
    capacity_ = std::clamp<std::size_t>(capacity, 1, 1000);
    if (clips_.size() > capacity_) clips_.resize(capacity_);
    if (current_ >= clips_.size())
        current_ = clips_.empty() ? 0 : clips_.size() - 1;
}
bool Clipboard::push(Clip clip) {
    clip.entries = sanitiseEntries(clip.entries);
    clip.name = trim(clip.name);
    clip.source = trim(clip.source);
    if (clip.valueCount() == 0) return false;
    if (!clips_.empty() && clips_.front().entries == clip.entries) {
        clips_.front().name = clip.name;
        clips_.front().source = clip.source;
        current_ = 0;
        return true;
    }
    clips_.insert(clips_.begin(), std::move(clip));
    if (clips_.size() > capacity_) clips_.resize(capacity_);
    current_ = 0;
    return true;
}
const Clip* Clipboard::current() const {
    return clips_.empty() ? nullptr : &clips_[current_];
}
const Clip* Clipboard::at(std::size_t index) const {
    return index < clips_.size() ? &clips_[index] : nullptr;
}
bool Clipboard::select(std::size_t index) {
    if (index >= clips_.size()) return false;
    current_ = index;
    return true;
}
bool Clipboard::remove(std::size_t index) {
    if (index >= clips_.size()) return false;
    clips_.erase(clips_.begin() + static_cast<std::ptrdiff_t>(index));
    if (current_ >= clips_.size())
        current_ = clips_.empty() ? 0 : clips_.size() - 1;
    return true;
}
bool Clipboard::rename(std::size_t index, std::string name) {
    if (index >= clips_.size()) return false;
    clips_[index].name = trim(std::move(name));
    return true;
}
void Clipboard::clear() {
    clips_.clear();
    current_ = 0;
}
std::vector<Clip> Clipboard::search(const std::string& needle) const {
    std::vector<Clip> out;
    for (const Clip& clip : clips_)
        if (containsText(clip.name, needle) ||
            containsText(clip.source, needle))
            out.push_back(clip);
    return out;
}
void Clipboard::setClips(std::vector<Clip> clips, std::size_t current) {
    clips_.clear();
    for (Clip& clip : clips) {
        clip.entries = sanitiseEntries(clip.entries);
        if (clip.valueCount() > 0) clips_.push_back(std::move(clip));
        if (clips_.size() >= capacity_) break;
    }
    current_ = clips_.empty() ? 0
                               : std::min(current, clips_.size() - 1);
}

std::string pasteModeName(PasteMode m) {
    switch (m) {
        case PasteMode::Merge: return "merge";
        case PasteMode::ReplaceFixtures: return "replace";
        case PasteMode::Add: return "add";
        case PasteMode::Max: return "max";
        case PasteMode::Min: return "min";
    }
    return "merge";
}
std::optional<PasteMode> pasteModeFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "merge") return PasteMode::Merge;
    if (n == "replace" || n == "replacefixtures" || n == "replace_fixtures")
        return PasteMode::ReplaceFixtures;
    if (n == "add") return PasteMode::Add;
    if (n == "max") return PasteMode::Max;
    if (n == "min") return PasteMode::Min;
    return std::nullopt;
}

std::size_t PastePlan::valueCount() const {
    std::size_t n = 0;
    for (const auto& [id, attrs] : entries) n += attrs.size();
    return n;
}

PastePlan planPaste(const Clip& clip, const PasteOptions& options) {
    PastePlan plan;
    std::set<std::string> wanted;
    for (const std::string& attr : options.attributes) {
        std::string norm = prog2::normalizeAttr(attr);
        if (!norm.empty()) wanted.insert(norm);
    }
    std::map<std::string, std::string> rename;
    for (const auto& [from, to] : options.attributeRename) {
        std::string f = prog2::normalizeAttr(from);
        std::string t = prog2::normalizeAttr(to);
        if (!f.empty() && !t.empty()) rename[f] = t;
    }
    // Selection mapping: clip fixtures ascending -> order positions.
    std::map<FixtureId, FixtureId> selectionMap;
    if (options.mapToSelection) {
        std::vector<FixtureId> order =
            dedupeFixtures(options.selectionOrder);
        std::vector<FixtureId> clipFixtures = clip.fixtures();
        for (std::size_t i = 0; i < clipFixtures.size() && i < order.size();
             ++i)
            selectionMap[clipFixtures[i]] = order[i];
    }
    double scale = saneScale(options.valueScale);
    double offset = saneOffset(options.valueOffset);
    double fadeScale = std::max(0.0, saneScale(options.fadeScale));
    double delayAdd = saneOffset(options.delayAdd);

    for (const auto& [id, attrs] : sanitiseEntries(clip.entries)) {
        for (const auto& [attr, entry] : attrs) {
            ++plan.sourceKeys;
            if (options.activeOnly && !entry.active) {
                ++plan.droppedFilter;
                continue;
            }
            if (!wanted.empty() && wanted.count(attr) == 0) {
                ++plan.droppedFilter;
                continue;
            }
            FixtureId target = id;
            if (options.mapToSelection) {
                auto mapped = selectionMap.find(id);
                if (mapped == selectionMap.end()) {
                    ++plan.droppedInvalid;
                    continue;
                }
                target = mapped->second;
            } else if (auto mapped = options.fixtureMap.find(id);
                       mapped != options.fixtureMap.end()) {
                target = mapped->second;
            } else {
                long long shifted =
                    static_cast<long long>(id) + options.fixtureOffset;
                if (shifted < 1 ||
                    shifted > std::numeric_limits<int>::max()) {
                    ++plan.droppedInvalid;
                    continue;
                }
                target = static_cast<FixtureId>(shifted);
            }
            if (!prog2::validFixture(target)) {
                ++plan.droppedInvalid;
                continue;
            }
            std::string targetAttr = attr;
            if (auto renamed = rename.find(attr); renamed != rename.end())
                targetAttr = renamed->second;
            double value =
                prog2::clamp01(entry.value * scale + offset);
            if (options.invert) value = 1.0 - value;
            prog2::AttrEntry out;
            out.value = value;
            out.fade = prog2::clampTime(entry.fade * fadeScale);
            out.delay = prog2::clampTime(entry.delay + delayAdd);
            out.active = entry.active;
            plan.entries[target][targetAttr] = out;
        }
    }
    return plan;
}

PasteReport mergePaste(EntryMap& target, const PastePlan& plan,
                       PasteMode mode, const ValueMap& parked,
                       const ParameterLocks* locks) {
    PasteReport report;
    auto isParked = [&](FixtureId id, const std::string& attr) {
        auto fi = parked.find(id);
        return fi != parked.end() && fi->second.count(attr) > 0;
    };
    auto isLocked = [&](FixtureId id, const std::string& attr) {
        return locks != nullptr && locks->isLocked(id, attr);
    };
    if (mode == PasteMode::ReplaceFixtures) {
        for (const auto& [id, attrs] : plan.entries) {
            auto existing = target.find(id);
            if (existing == target.end()) continue;
            for (auto it = existing->second.begin();
                 it != existing->second.end();) {
                if (attrs.count(it->first) > 0 || isParked(id, it->first) ||
                    isLocked(id, it->first)) {
                    ++it;
                } else {
                    it = existing->second.erase(it);
                    ++report.removed;
                }
            }
            if (existing->second.empty()) target.erase(existing);
        }
    }
    for (const auto& [id, attrs] : plan.entries)
        for (const auto& [attr, entry] : attrs) {
            if (isParked(id, attr)) {
                ++report.skippedParked;
                continue;
            }
            if (isLocked(id, attr)) {
                ++report.skippedLocked;
                continue;
            }
            auto existing = target.find(id);
            bool hasExisting = existing != target.end() &&
                               existing->second.count(attr) > 0;
            prog2::AttrEntry out = entry;
            if (hasExisting && mode != PasteMode::Merge &&
                mode != PasteMode::ReplaceFixtures) {
                const prog2::AttrEntry& old = existing->second.at(attr);
                out.fade = old.fade;
                out.delay = old.delay;
                out.active = old.active || entry.active;
                if (mode == PasteMode::Add)
                    out.value = prog2::clamp01(old.value + entry.value);
                else if (mode == PasteMode::Max)
                    out.value = std::max(old.value, entry.value);
                else if (mode == PasteMode::Min)
                    out.value = std::min(old.value, entry.value);
            }
            target[id][attr] = out;
            ++report.applied;
        }
    return report;
}

// ========================================================== content filters
namespace {
ContentFilter sanitiseFilter(ContentFilter filter) {
    filter.name = trim(filter.name);
    filter.notes = trim(filter.notes);
    std::set<FixtureId> fixtures;
    for (FixtureId id : filter.fixtures)
        if (prog2::validFixture(id)) fixtures.insert(id);
    filter.fixtures = fixtures;
    fixtures.clear();
    for (FixtureId id : filter.excludeFixtures)
        if (prog2::validFixture(id)) fixtures.insert(id);
    filter.excludeFixtures = fixtures;
    auto normSet = [](const std::set<std::string>& in) {
        std::set<std::string> out;
        for (const std::string& attr : in) {
            std::string norm = prog2::normalizeAttr(attr);
            if (!norm.empty()) out.insert(norm);
        }
        return out;
    };
    filter.attributes = normSet(filter.attributes);
    filter.excludeAttributes = normSet(filter.excludeAttributes);
    if (filter.minValue)
        filter.minValue = prog2::clamp01(*filter.minValue);
    if (filter.maxValue)
        filter.maxValue = prog2::clamp01(*filter.maxValue);
    return filter;
}
} // namespace

bool ContentFilter::matches(FixtureId fixture, const std::string& attribute,
                            double value) const {
    std::string attr = prog2::normalizeAttr(attribute);
    if (!prog2::validFixture(fixture) || attr.empty()) return false;
    if (!fixtures.empty() && fixtures.count(fixture) == 0) return false;
    if (excludeFixtures.count(fixture) > 0) return false;
    if (!attributes.empty() && attributes.count(attr) == 0) return false;
    if (excludeAttributes.count(attr) > 0) return false;
    FeatureGroup feature = prog2::featureOf(attr);
    if (!features.empty() && features.count(feature) == 0) return false;
    if (excludeFeatures.count(feature) > 0) return false;
    double v = prog2::clamp01(value);
    if (minValue && v < *minValue) return false;
    if (maxValue && v > *maxValue) return false;
    return true;
}
bool ContentFilter::matchesEntry(FixtureId fixture,
                                 const std::string& attribute,
                                 const prog2::AttrEntry& entry) const {
    if (activeOnly && !entry.active) return false;
    if (timedOnly && entry.fade <= 0.0 && entry.delay <= 0.0) return false;
    return matches(fixture, attribute, entry.value);
}
std::vector<std::string> ContentFilter::validate() const {
    std::vector<std::string> problems;
    std::string label = name.empty() ? "filter" : "filter '" + name + "'";
    if (id <= 0) problems.push_back(label + ": id must be positive");
    if (trim(name).empty()) problems.push_back(label + ": empty name");
    if (minValue && maxValue && *minValue > *maxValue)
        problems.push_back(label + ": minValue above maxValue");
    for (FixtureId id : fixtures)
        if (excludeFixtures.count(id) > 0)
            problems.push_back(label + ": fixture " + std::to_string(id) +
                               " both included and excluded");
    for (const std::string& attr : attributes)
        if (excludeAttributes.count(attr) > 0)
            problems.push_back(label + ": attribute '" + attr +
                               "' both included and excluded");
    for (FeatureGroup feature : features)
        if (excludeFeatures.count(feature) > 0)
            problems.push_back(label + ": feature '" +
                               prog2::featureName(feature) +
                               "' both included and excluded");
    return problems;
}

ValueMap applyFilter(const ValueMap& values, const ContentFilter& filter,
                     FilterStats* stats) {
    ValueMap out;
    FilterStats local;
    for (const auto& [id, attrs] : sanitiseValues(values))
        for (const auto& [attr, value] : attrs) {
            if (filter.matches(id, attr, value)) {
                out[id][attr] = value;
                ++local.kept;
                local.fixtures.insert(id);
                local.attributes.insert(attr);
            } else {
                ++local.dropped;
            }
        }
    if (stats != nullptr) *stats = local;
    return out;
}
EntryMap applyFilter(const EntryMap& entries, const ContentFilter& filter,
                     FilterStats* stats) {
    EntryMap out;
    FilterStats local;
    for (const auto& [id, attrs] : sanitiseEntries(entries))
        for (const auto& [attr, entry] : attrs) {
            if (filter.matchesEntry(id, attr, entry)) {
                out[id][attr] = entry;
                ++local.kept;
                local.fixtures.insert(id);
                local.attributes.insert(attr);
            } else {
                ++local.dropped;
            }
        }
    if (stats != nullptr) *stats = local;
    return out;
}

ContentFilter andFilter(const ContentFilter& a, const ContentFilter& b) {
    ContentFilter out;
    auto intersectInclude = [](const auto& x, const auto& y) {
        if (x.empty()) return y;
        if (y.empty()) return x;
        std::decay_t<decltype(x)> result;
        for (const auto& item : x)
            if (y.count(item) > 0) result.insert(item);
        // An empty intersection must not read as "all": keep a
        // sentinel that matches nothing (fixture -1 / attr "\0none"
        // handled by callers via validate; here use exclusion of
        // everything representable: mark via min>max range).
        return result;
    };
    out.fixtures = intersectInclude(a.fixtures, b.fixtures);
    out.attributes = intersectInclude(a.attributes, b.attributes);
    out.features = intersectInclude(a.features, b.features);
    bool impossible =
        (!a.fixtures.empty() && !b.fixtures.empty() && out.fixtures.empty()) ||
        (!a.attributes.empty() && !b.attributes.empty() &&
         out.attributes.empty()) ||
        (!a.features.empty() && !b.features.empty() && out.features.empty());
    out.excludeFixtures = a.excludeFixtures;
    out.excludeFixtures.insert(b.excludeFixtures.begin(),
                               b.excludeFixtures.end());
    out.excludeAttributes = a.excludeAttributes;
    out.excludeAttributes.insert(b.excludeAttributes.begin(),
                                 b.excludeAttributes.end());
    out.excludeFeatures = a.excludeFeatures;
    out.excludeFeatures.insert(b.excludeFeatures.begin(),
                               b.excludeFeatures.end());
    if (a.minValue && b.minValue)
        out.minValue = std::max(*a.minValue, *b.minValue);
    else
        out.minValue = a.minValue ? a.minValue : b.minValue;
    if (a.maxValue && b.maxValue)
        out.maxValue = std::min(*a.maxValue, *b.maxValue);
    else
        out.maxValue = a.maxValue ? a.maxValue : b.maxValue;
    if (impossible) {  // matches nothing, and validate() says why
        out.minValue = 1.0;
        out.maxValue = 0.0;
    }
    out.activeOnly = a.activeOnly || b.activeOnly;
    out.timedOnly = a.timedOnly || b.timedOnly;
    return sanitiseFilter(std::move(out));
}

std::optional<ContentFilter> invertFilter(const ContentFilter& filter) {
    if (filter.minValue || filter.maxValue || filter.activeOnly ||
        filter.timedOnly)
        return std::nullopt;
    // Inversion is only exact when every axis is constrained on one
    // side: an unconstrained axis (both sets empty) would need to
    // become "nothing", which include/exclude cannot express alone.
    ContentFilter out = filter;
    out.id = 0;
    out.locked = false;
    out.name = filter.name.empty() ? "" : filter.name + " (inverted)";
    std::swap(out.fixtures, out.excludeFixtures);
    std::swap(out.attributes, out.excludeAttributes);
    std::swap(out.features, out.excludeFeatures);
    // Axes that were unconstrained now exclude nothing and include
    // nothing = still unconstrained, which is wrong for a true
    // complement; flag those by refusing when more than one axis is
    // constrained (complement of an AND is an OR).
    int constrained = 0;
    if (!filter.fixtures.empty() || !filter.excludeFixtures.empty())
        ++constrained;
    if (!filter.attributes.empty() || !filter.excludeAttributes.empty())
        ++constrained;
    if (!filter.features.empty() || !filter.excludeFeatures.empty())
        ++constrained;
    if (constrained != 1) return std::nullopt;
    return sanitiseFilter(std::move(out));
}

ContentFilter* FilterBook::findMut(int id) {
    auto it = filters_.find(id);
    return it == filters_.end() ? nullptr : &it->second;
}
bool FilterBook::add(ContentFilter filter, bool replace, bool force) {
    filter = sanitiseFilter(std::move(filter));
    if (filter.id <= 0 || filter.name.empty()) return false;
    auto existing = filters_.find(filter.id);
    if (existing != filters_.end()) {
        if (!replace) return false;
        if (existing->second.locked && !force) return false;
    }
    std::vector<std::string> names;
    for (const auto& [id, other] : filters_)
        if (id != filter.id) names.push_back(other.name);
    if (nameTaken(names, filter.name)) return false;
    filters_[filter.id] = std::move(filter);
    return true;
}
bool FilterBook::remove(int id, bool force) {
    auto it = filters_.find(id);
    if (it == filters_.end() || (it->second.locked && !force)) return false;
    filters_.erase(it);
    return true;
}
bool FilterBook::rename(int id, std::string name) {
    ContentFilter* filter = findMut(id);
    if (filter == nullptr || trim(name).empty()) return false;
    std::vector<std::string> names;
    for (const auto& [otherId, other] : filters_)
        if (otherId != id) names.push_back(other.name);
    if (nameTaken(names, name)) return false;
    filter->name = trim(std::move(name));
    return true;
}
bool FilterBook::setLocked(int id, bool locked) {
    ContentFilter* filter = findMut(id);
    if (filter == nullptr) return false;
    filter->locked = locked;
    return true;
}
bool FilterBook::duplicate(int id, int newId, std::string name) {
    const ContentFilter* filter = find(id);
    if (filter == nullptr) return false;
    ContentFilter copy = *filter;
    copy.id = newId;
    copy.name = std::move(name);
    copy.locked = false;
    return add(std::move(copy));
}
const ContentFilter* FilterBook::find(int id) const {
    auto it = filters_.find(id);
    return it == filters_.end() ? nullptr : &it->second;
}
const ContentFilter* FilterBook::findByName(const std::string& name) const {
    for (const auto& [id, filter] : filters_)
        if (lower(filter.name) == lower(trim(name))) return &filter;
    return nullptr;
}
std::vector<ContentFilter> FilterBook::list() const {
    std::vector<ContentFilter> out;
    for (const auto& [id, filter] : filters_) out.push_back(filter);
    return out;
}
std::vector<ContentFilter> FilterBook::search(
    const std::string& needle) const {
    std::vector<ContentFilter> out;
    for (const ContentFilter& filter : list())
        if (containsText(filter.name, needle) ||
            containsText(filter.notes, needle))
            out.push_back(filter);
    return out;
}
std::optional<int> FilterBook::nextFreeId(int from) const {
    return nextFree(filters_, from);
}
std::vector<std::string> FilterBook::validate() const {
    std::vector<std::string> problems;
    for (const ContentFilter& filter : list()) {
        auto more = filter.validate();
        problems.insert(problems.end(), more.begin(), more.end());
    }
    return problems;
}

// ============================================================ fixture sheet
std::string sheetSortName(SheetSort s) {
    switch (s) {
        case SheetSort::FixtureAsc: return "fixture";
        case SheetSort::DimmerDesc: return "dimmer_desc";
        case SheetSort::DimmerAsc: return "dimmer_asc";
        case SheetSort::SelectionOrder: return "selection";
    }
    return "fixture";
}
std::optional<SheetSort> sheetSortFromName(const std::string& name) {
    std::string n = lower(trim(name));
    if (n == "fixture" || n == "fixtureasc") return SheetSort::FixtureAsc;
    if (n == "dimmer_desc" || n == "dimmerdesc") return SheetSort::DimmerDesc;
    if (n == "dimmer_asc" || n == "dimmerasc") return SheetSort::DimmerAsc;
    if (n == "selection") return SheetSort::SelectionOrder;
    return std::nullopt;
}

const SheetCell* SheetRow::cell(const std::string& attribute) const {
    std::string attr = prog2::normalizeAttr(attribute);
    for (const SheetCell& cell : cells)
        if (cell.attribute == attr) return &cell;
    return nullptr;
}

FixtureSheet FixtureSheet::build(const ResolvedMap& resolved,
                                 const std::set<FixtureId>& selection,
                                 const ValueMap& parked,
                                 const ParameterLocks* locks,
                                 const ValueMap* reference,
                                 const SheetOptions& options) {
    FixtureSheet sheet;
    // Columns.
    std::vector<std::string> columns;
    if (!options.columns.empty()) {
        std::set<std::string> seen;
        for (const std::string& column : options.columns) {
            std::string norm = prog2::normalizeAttr(column);
            if (!norm.empty() && seen.insert(norm).second)
                columns.push_back(norm);
        }
    } else {
        std::set<std::string> all;
        for (const auto& [id, attrs] : resolved)
            for (const auto& [attr, value] : attrs) {
                std::string norm = prog2::normalizeAttr(attr);
                if (!norm.empty()) all.insert(norm);
            }
        columns.assign(all.begin(), all.end());
        std::sort(columns.begin(), columns.end(),
                  [](const std::string& a, const std::string& b) {
                      auto fa = static_cast<int>(prog2::featureOf(a));
                      auto fb = static_cast<int>(prog2::featureOf(b));
                      return fa != fb ? fa < fb : a < b;
                  });
    }
    if (!trim(options.attributeNeedle).empty()) {
        std::vector<std::string> kept;
        for (const std::string& column : columns)
            if (containsText(column, options.attributeNeedle))
                kept.push_back(column);
        columns = kept;
    }
    sheet.columns_ = columns;

    // Rows.
    for (const auto& [id, attrs] : resolved) {
        if (!prog2::validFixture(id)) continue;
        bool selected = selection.count(id) > 0;
        if (options.onlySelected && !selected) continue;
        SheetRow row;
        row.fixture = id;
        row.selected = selected;
        for (const std::string& column : columns) {
            auto it = attrs.find(column);
            if (it == attrs.end()) continue;
            SheetCell cell;
            cell.attribute = column;
            cell.value = prog2::clamp01(it->second.value);
            cell.percent = static_cast<int>(
                std::lround(cell.value * 100.0));
            cell.source = it->second.layerName.empty()
                              ? prog2::valueLayerName(it->second.source)
                              : it->second.layerName;
            auto parkedFixture = parked.find(id);
            cell.parked = parkedFixture != parked.end() &&
                          parkedFixture->second.count(column) > 0;
            cell.selected = selected;
            cell.locked = locks != nullptr && locks->isLocked(id, column);
            if (reference != nullptr) {
                double ref = 0.0;
                auto refFixture = reference->find(id);
                if (refFixture != reference->end()) {
                    auto refAttr = refFixture->second.find(column);
                    if (refAttr != refFixture->second.end())
                        ref = prog2::clamp01(refAttr->second);
                }
                cell.delta = cell.value - ref;
            }
            if (column == "dimmer") row.dimmer = cell.value;
            row.cells.push_back(std::move(cell));
        }
        if (row.cells.empty() && !options.onlySelected) {
            // A resolved fixture with no visible columns still gets a
            // row only when explicitly selected; otherwise it is noise.
            continue;
        }
        if (options.minDimmer &&
            (!row.dimmer || *row.dimmer < *options.minDimmer))
            continue;
        sheet.allRows_.push_back(std::move(row));
    }

    // Sort.
    std::map<FixtureId, std::size_t> selectionPos;
    std::vector<FixtureId> order = dedupeFixtures(options.selectionOrder);
    for (std::size_t i = 0; i < order.size(); ++i) selectionPos[order[i]] = i;
    auto dimmerOr = [](const SheetRow& row, double fallback) {
        return row.dimmer.value_or(fallback);
    };
    std::sort(sheet.allRows_.begin(), sheet.allRows_.end(),
              [&](const SheetRow& a, const SheetRow& b) {
                  switch (options.sort) {
                      case SheetSort::DimmerDesc: {
                          double da = dimmerOr(a, -1.0), db = dimmerOr(b, -1.0);
                          return da != db ? da > db : a.fixture < b.fixture;
                      }
                      case SheetSort::DimmerAsc: {
                          double da = dimmerOr(a, 2.0), db = dimmerOr(b, 2.0);
                          return da != db ? da < db : a.fixture < b.fixture;
                      }
                      case SheetSort::SelectionOrder: {
                          std::size_t pa = selectionPos.count(a.fixture)
                                               ? selectionPos[a.fixture]
                                               : order.size() + a.fixture;
                          std::size_t pb = selectionPos.count(b.fixture)
                                               ? selectionPos[b.fixture]
                                               : order.size() + b.fixture;
                          return pa != pb ? pa < pb : a.fixture < b.fixture;
                      }
                      case SheetSort::FixtureAsc:
                          return a.fixture < b.fixture;
                  }
                  return a.fixture < b.fixture;
              });

    sheet.totalRows_ = sheet.allRows_.size();
    // Statistics over all rows (pre-paging).
    std::map<std::string, double> sums;
    for (const SheetRow& row : sheet.allRows_)
        for (const SheetCell& cell : row.cells) {
            ++sheet.cellCount_;
            ++sheet.sourceCounts_[cell.source];
            AttributeStats& stats = sheet.stats_[cell.attribute];
            if (stats.count == 0) {
                stats.min = stats.max = cell.value;
            } else {
                stats.min = std::min(stats.min, cell.value);
                stats.max = std::max(stats.max, cell.value);
            }
            ++stats.count;
            sums[cell.attribute] += cell.value;
        }
    for (auto& [attr, stats] : sheet.stats_)
        stats.mean = stats.count ? sums[attr] / stats.count : 0.0;

    // Paging.
    sheet.pageSize_ = options.pageSize;
    if (options.pageSize == 0) {
        sheet.rows_ = sheet.allRows_;
    } else {
        std::size_t begin = options.page * options.pageSize;
        if (begin < sheet.allRows_.size()) {
            std::size_t end =
                std::min(begin + options.pageSize, sheet.allRows_.size());
            sheet.rows_.assign(sheet.allRows_.begin() +
                                   static_cast<std::ptrdiff_t>(begin),
                               sheet.allRows_.begin() +
                                   static_cast<std::ptrdiff_t>(end));
        }
    }
    return sheet;
}

std::size_t FixtureSheet::pageCount() const {
    if (pageSize_ == 0) return totalRows_ == 0 ? 0 : 1;
    return (totalRows_ + pageSize_ - 1) / pageSize_;
}
std::optional<double> FixtureSheet::meanDimmer() const {
    auto it = stats_.find("dimmer");
    if (it == stats_.end()) return std::nullopt;
    return it->second.mean;
}
const SheetRow* FixtureSheet::row(FixtureId fixture) const {
    for (const SheetRow& row : rows_)
        if (row.fixture == fixture) return &row;
    return nullptr;
}
namespace {
std::string csvField(const std::string& field) {
    if (field.find_first_of(",\"\n") == std::string::npos) return field;
    std::string out = "\"";
    for (char c : field) {
        if (c == '"') out += "\"\"";
        else out += c;
    }
    return out + "\"";
}
} // namespace
std::string FixtureSheet::toCsv() const {
    std::ostringstream out;
    out << "fixture,selected";
    for (const std::string& column : columns_) out << ',' << csvField(column);
    out << '\n';
    for (const SheetRow& row : rows_) {
        out << row.fixture << ',' << (row.selected ? 1 : 0);
        for (const std::string& column : columns_) {
            out << ',';
            if (const SheetCell* cell = row.cell(column))
                out << cell->percent;
        }
        out << '\n';
    }
    return out.str();
}
std::string FixtureSheet::toText() const {
    std::ostringstream out;
    auto pad = [](const std::string& text, std::size_t width) {
        if (text.size() >= width) return text.substr(0, width);
        return text + std::string(width - text.size(), ' ');
    };
    out << pad("fix", 6);
    for (const std::string& column : columns_) out << pad(column, 10);
    out << '\n';
    for (const SheetRow& row : rows_) {
        out << pad(std::to_string(row.fixture) + (row.selected ? "*" : ""),
                   6);
        for (const std::string& column : columns_) {
            const SheetCell* cell = row.cell(column);
            out << pad(cell ? std::to_string(cell->percent) : "-", 10);
        }
        out << '\n';
    }
    return out.str();
}

// ========================================================= preset links
namespace {
PresetLink sanitiseLink(PresetLink link) {
    link.name = trim(link.name);
    link.pool = trim(link.pool);
    link.notes = trim(link.notes);
    link.fixtures = dedupeFixtures(link.fixtures);
    std::set<std::string> attrs;
    for (const std::string& attr : link.attributes) {
        std::string norm = prog2::normalizeAttr(attr);
        if (!norm.empty()) attrs.insert(norm);
    }
    link.attributes = attrs;
    link.scale = saneScale(link.scale);
    link.offset = saneOffset(link.offset);
    return link;
}
} // namespace

PresetLink* LinkBook::findMut(int id) {
    auto it = links_.find(id);
    return it == links_.end() ? nullptr : &it->second;
}
bool LinkBook::add(PresetLink link, bool replace, bool force) {
    link = sanitiseLink(std::move(link));
    if (link.id <= 0 || link.name.empty() || link.pool.empty() ||
        link.slot <= 0)
        return false;
    auto existing = links_.find(link.id);
    if (existing != links_.end()) {
        if (!replace) return false;
        if (existing->second.locked && !force) return false;
    }
    std::vector<std::string> names;
    for (const auto& [id, other] : links_)
        if (id != link.id) names.push_back(other.name);
    if (nameTaken(names, link.name)) return false;
    links_[link.id] = std::move(link);
    return true;
}
bool LinkBook::remove(int id, bool force) {
    auto it = links_.find(id);
    if (it == links_.end() || (it->second.locked && !force)) return false;
    links_.erase(it);
    return true;
}
bool LinkBook::rename(int id, std::string name) {
    PresetLink* link = findMut(id);
    if (link == nullptr || trim(name).empty()) return false;
    std::vector<std::string> names;
    for (const auto& [otherId, other] : links_)
        if (otherId != id) names.push_back(other.name);
    if (nameTaken(names, name)) return false;
    link->name = trim(std::move(name));
    return true;
}
bool LinkBook::setEnabled(int id, bool enabled) {
    PresetLink* link = findMut(id);
    if (link == nullptr) return false;
    link->enabled = enabled;
    return true;
}
bool LinkBook::setLocked(int id, bool locked) {
    PresetLink* link = findMut(id);
    if (link == nullptr) return false;
    link->locked = locked;
    return true;
}
bool LinkBook::setPriority(int id, int priority) {
    PresetLink* link = findMut(id);
    if (link == nullptr) return false;
    link->priority = priority;
    return true;
}
bool LinkBook::retarget(int id, std::string pool, int slot) {
    PresetLink* link = findMut(id);
    if (link == nullptr || link->locked || trim(pool).empty() || slot <= 0)
        return false;
    link->pool = trim(std::move(pool));
    link->slot = slot;
    return true;
}
const PresetLink* LinkBook::find(int id) const {
    auto it = links_.find(id);
    return it == links_.end() ? nullptr : &it->second;
}
const PresetLink* LinkBook::findByName(const std::string& name) const {
    for (const auto& [id, link] : links_)
        if (lower(link.name) == lower(trim(name))) return &link;
    return nullptr;
}
std::vector<PresetLink> LinkBook::list() const {
    std::vector<PresetLink> out;
    for (const auto& [id, link] : links_) out.push_back(link);
    std::sort(out.begin(), out.end(),
              [](const PresetLink& a, const PresetLink& b) {
                  return a.priority != b.priority ? a.priority < b.priority
                                                  : a.id < b.id;
              });
    return out;
}
std::vector<PresetLink> LinkBook::search(const std::string& needle) const {
    std::vector<PresetLink> out;
    for (const PresetLink& link : list())
        if (containsText(link.name, needle) ||
            containsText(link.pool, needle) ||
            containsText(link.notes, needle))
            out.push_back(link);
    return out;
}
std::vector<PresetLink> LinkBook::linksForPreset(const std::string& pool,
                                                 int slot) const {
    std::vector<PresetLink> out;
    for (const PresetLink& link : list())
        if (lower(link.pool) == lower(trim(pool)) && link.slot == slot)
            out.push_back(link);
    return out;
}
std::optional<int> LinkBook::nextFreeId(int from) const {
    return nextFree(links_, from);
}

LinkResolution LinkBook::resolve(const prog3::PresetPools& pools) const {
    LinkResolution result;
    for (const PresetLink& link : list()) {  // ascending priority
        if (!link.enabled) continue;
        std::string label = "link '" + link.name + "'";
        const prog3::Preset* preset = pools.find(link.pool, link.slot);
        if (preset == nullptr) {
            result.problems.push_back(label + ": preset " + link.pool + " " +
                                      std::to_string(link.slot) +
                                      " does not exist");
            ++result.dangling;
            continue;
        }
        ValueMap presetValues = sanitiseValues(preset->values);
        auto write = [&](FixtureId fixture, const std::string& attr,
                         double raw) {
            if (!link.attributes.empty() &&
                link.attributes.count(attr) == 0)
                return;
            double value =
                prog2::clamp01(raw * saneScale(link.scale) +
                               saneOffset(link.offset));
            auto key = std::make_pair(fixture, attr);
            auto existing = result.values.find(fixture);
            if (existing != result.values.end()) {
                auto old = existing->second.find(attr);
                if (old != existing->second.end() &&
                    std::abs(old->second - value) > 1e-9 &&
                    result.provenance[key] != link.id)
                    ++result.conflicts;
            }
            result.values[fixture][attr] = value;
            result.provenance[key] = link.id;
        };
        if (preset->scope == prog3::PresetScope::Global) {
            auto global = presetValues.find(0);
            // Global values live under key 0; sanitiseValues drops
            // fixture 0, so read them from the raw preset instead.
            std::map<std::string, double> globalValues;
            auto rawGlobal = preset->values.find(0);
            if (rawGlobal != preset->values.end())
                for (const auto& [attr, value] : rawGlobal->second) {
                    std::string norm = prog2::normalizeAttr(attr);
                    if (!norm.empty())
                        globalValues[norm] = prog2::clamp01(value);
                }
            (void)global;
            if (link.fixtures.empty()) {
                result.problems.push_back(
                    label + ": global preset needs target fixtures");
                ++result.dangling;
                continue;
            }
            if (globalValues.empty()) {
                result.problems.push_back(label + ": preset is empty");
                ++result.dangling;
                continue;
            }
            for (FixtureId fixture : link.fixtures)
                for (const auto& [attr, value] : globalValues)
                    write(fixture, attr, value);
        } else {
            std::vector<FixtureId> targets = link.fixtures;
            if (targets.empty())
                for (const auto& [id, attrs] : presetValues)
                    targets.push_back(id);
            bool any = false;
            for (FixtureId fixture : targets) {
                auto stored = presetValues.find(fixture);
                if (stored == presetValues.end()) {
                    result.problems.push_back(
                        label + ": fixture " + std::to_string(fixture) +
                        " not in preset");
                    ++result.dangling;
                    continue;
                }
                for (const auto& [attr, value] : stored->second) {
                    write(fixture, attr, value);
                    any = true;
                }
            }
            if (!any && targets.empty()) {
                result.problems.push_back(label + ": preset is empty");
                ++result.dangling;
            }
        }
        // Attribute filter naming attributes the preset lacks.
        if (!link.attributes.empty()) {
            std::set<std::string> carried;
            for (const auto& [id, attrs] : preset->values)
                for (const auto& [attr, value] : attrs)
                    carried.insert(prog2::normalizeAttr(attr));
            for (const std::string& attr : link.attributes)
                if (carried.count(attr) == 0) {
                    result.problems.push_back(label + ": attribute '" +
                                              attr +
                                              "' not in preset");
                    ++result.dangling;
                }
        }
    }
    return result;
}

void LinkBook::applyToResolved(ResolvedMap& resolved,
                               const prog3::PresetPools& pools,
                               const ValueMap& parked) const {
    LinkResolution resolution = resolve(pools);
    for (const auto& [id, attrs] : resolution.values)
        for (const auto& [attr, value] : attrs) {
            auto parkedFixture = parked.find(id);
            if (parkedFixture != parked.end() &&
                parkedFixture->second.count(attr) > 0)
                continue;  // park wins over links
            const PresetLink* link =
                find(resolution.provenance.at({id, attr}));
            prog2::ResolvedValue resolvedValue;
            resolvedValue.value = value;
            resolvedValue.source = prog2::ValueLayer::Extra;
            resolvedValue.layerName =
                "presetlink:" + (link ? link->name : std::string("?"));
            resolved[id][attr] = resolvedValue;
        }
}

std::vector<std::string> LinkBook::validate(
    const prog3::PresetPools& pools) const {
    // Resolution problems are exactly the validation surface; disabled
    // links are checked too by resolving a copy with them enabled.
    LinkBook copy = *this;
    for (auto& [id, link] : copy.links_) link.enabled = true;
    return copy.resolve(pools).problems;
}

// ----------------------------------------------------------------- facade
prog2::ProgrammerDesk& Prog9Desk::desk() {
    return prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
const prog2::ProgrammerDesk& Prog9Desk::desk() const {
    return prog8.prog7.prog6.prog5.prog4.prog3.desk;
}
const prog3::PresetPools& Prog9Desk::pools() const {
    return prog8.prog7.prog6.prog5.prog4.prog3.presets;
}
void Prog9Desk::journal(const std::string& kind, const std::string& label,
                        std::size_t applied, std::size_t skipped, bool ok) {
    prog8.prog7.prog6.prog5.journal.record(kind, label, "", applied, skipped,
                                           ok);
}

bool Prog9Desk::copySelection(std::string name) {
    std::set<FixtureId> selected;
    for (FixtureId id : desk().activeProgrammer().selection().ids())
        selected.insert(id);
    Clip clip = clipFromEntries(desk().activeProgrammer().entries(),
                                std::move(name), "selection", {}, selected);
    bool ok = clipboard.push(std::move(clip));
    journal("clipboard", "copy selection", ok ? 1 : 0, 0, ok);
    return ok;
}
bool Prog9Desk::copyAll(std::string name) {
    Clip clip = clipFromEntries(desk().activeProgrammer().entries(),
                                std::move(name), "programmer");
    bool ok = clipboard.push(std::move(clip));
    journal("clipboard", "copy all", ok ? 1 : 0, 0, ok);
    return ok;
}
PasteReport Prog9Desk::cutSelection(std::string name) {
    PasteReport report;
    report.blind = desk().blind();
    if (!copySelection(std::move(name))) return report;
    const Clip* clip = clipboard.current();
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    for (const auto& [id, attrs] : clip->entries)
        for (const auto& [attr, entry] : attrs) {
            if (desk().park.isParked(id, attr)) {
                ++report.skippedParked;
                continue;
            }
            if (locks.isLocked(id, attr)) {
                ++report.skippedLocked;
                continue;
            }
            auto fixture = state.entries.find(id);
            if (fixture != state.entries.end() &&
                fixture->second.erase(attr) > 0) {
                ++report.removed;
                if (fixture->second.empty()) state.entries.erase(fixture);
            }
        }
    desk().activeProgrammer().restore(std::move(state));
    journal("clipboard", "cut selection", report.removed,
            report.skippedParked + report.skippedLocked);
    return report;
}
std::optional<PastePlan> Prog9Desk::previewPaste(
    const PasteOptions& options) const {
    const Clip* clip = clipboard.current();
    if (clip == nullptr) return std::nullopt;
    PasteOptions effective = options;
    if (effective.mapToSelection && effective.selectionOrder.empty())
        effective.selectionOrder =
            desk().activeProgrammer().selection().ids();
    return planPaste(*clip, effective);
}
PasteReport Prog9Desk::paste(const PasteOptions& options) {
    PasteReport report;
    report.blind = desk().blind();
    auto plan = previewPaste(options);
    if (!plan) {
        journal("clipboard", "paste", 0, 0, false);
        return report;
    }
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    report = mergePaste(state.entries, *plan, options.mode,
                        desk().park.values(), &locks);
    report.blind = desk().blind();
    desk().activeProgrammer().restore(std::move(state));
    journal("clipboard", "paste " + pasteModeName(options.mode),
            report.applied, report.skippedParked + report.skippedLocked);
    return report;
}

PasteReport Prog9Desk::setAttribute(const std::string& attribute,
                                    double value, double fade, double delay) {
    PasteReport report;
    report.blind = desk().blind();
    std::string attr = prog2::normalizeAttr(attribute);
    if (attr.empty()) return report;
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    for (FixtureId id : desk().activeProgrammer().selection().ids()) {
        if (desk().park.isParked(id, attr)) {
            ++report.skippedParked;
            continue;
        }
        if (locks.isLocked(id, attr)) {
            ++report.skippedLocked;
            continue;
        }
        prog2::AttrEntry entry;
        entry.value = prog2::clamp01(value);
        entry.fade = prog2::clampTime(fade);
        entry.delay = prog2::clampTime(delay);
        entry.active = true;
        state.entries[id][attr] = entry;
        ++report.applied;
    }
    desk().activeProgrammer().restore(std::move(state));
    journal("programmer", "set " + attr, report.applied,
            report.skippedParked + report.skippedLocked);
    return report;
}
PasteReport Prog9Desk::applyValues(const ValueMap& values, bool merge) {
    PasteReport report;
    report.blind = desk().blind();
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    if (!merge) {
        // Replace keeps parked/locked entries: they were never ours
        // to clear through a guarded edit.
        EntryMap kept;
        for (const auto& [id, attrs] : state.entries)
            for (const auto& [attr, entry] : attrs)
                if (desk().park.isParked(id, attr) ||
                    locks.isLocked(id, attr))
                    kept[id][attr] = entry;
        report.removed = 0;
        for (const auto& [id, attrs] : state.entries)
            report.removed += attrs.size();
        report.removed -= [&] {
            std::size_t n = 0;
            for (const auto& [id, attrs] : kept) n += attrs.size();
            return n;
        }();
        state.entries = std::move(kept);
    }
    Clip clip = clipFromValues(values);
    PastePlan plan = planPaste(clip);
    PasteReport merged = mergePaste(state.entries, plan, PasteMode::Merge,
                                    desk().park.values(), &locks);
    report.applied = merged.applied;
    report.skippedParked = merged.skippedParked;
    report.skippedLocked = merged.skippedLocked;
    desk().activeProgrammer().restore(std::move(state));
    journal("programmer", merge ? "apply values" : "replace values",
            report.applied, report.skippedParked + report.skippedLocked);
    return report;
}

PasteReport Prog9Desk::knockoutFiltered(int filterId, bool deactivate) {
    PasteReport report;
    report.blind = desk().blind();
    const ContentFilter* filter = filters.find(filterId);
    if (filter == nullptr) {
        journal("filter", "knockout", 0, 0, false);
        return report;
    }
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    for (auto fixture = state.entries.begin();
         fixture != state.entries.end();) {
        for (auto it = fixture->second.begin();
             it != fixture->second.end();) {
            if (!filter->matchesEntry(fixture->first, it->first,
                                      it->second)) {
                ++it;
                continue;
            }
            if (desk().park.isParked(fixture->first, it->first)) {
                ++report.skippedParked;
                ++it;
                continue;
            }
            if (locks.isLocked(fixture->first, it->first)) {
                ++report.skippedLocked;
                ++it;
                continue;
            }
            if (deactivate) {
                it->second.active = false;
                ++report.applied;
                ++it;
            } else {
                it = fixture->second.erase(it);
                ++report.removed;
            }
        }
        if (fixture->second.empty())
            fixture = state.entries.erase(fixture);
        else
            ++fixture;
    }
    desk().activeProgrammer().restore(std::move(state));
    journal("filter", "knockout " + filter->name,
            report.applied + report.removed,
            report.skippedParked + report.skippedLocked);
    return report;
}
std::vector<FixtureId> Prog9Desk::selectFiltered(int filterId) {
    const ContentFilter* filter = filters.find(filterId);
    if (filter == nullptr) return {};
    ValueMap filtered = applyFilter(outputValues(), *filter);
    std::vector<FixtureId> hits;
    for (const auto& [id, attrs] : filtered)
        if (!attrs.empty()) hits.push_back(id);
    prog2::ProgrammerState state = desk().activeProgrammer().state();
    state.selection.set(hits);
    desk().activeProgrammer().restore(std::move(state));
    journal("filter", "select " + filter->name, hits.size(), 0);
    return hits;
}
bool Prog9Desk::copyFiltered(int filterId, std::string name) {
    const ContentFilter* filter = filters.find(filterId);
    if (filter == nullptr) return false;
    EntryMap filtered =
        applyFilter(desk().activeProgrammer().entries(), *filter);
    Clip clip = clipFromEntries(filtered, std::move(name),
                                "filter:" + filter->name);
    bool ok = clipboard.push(std::move(clip));
    journal("filter", "copy " + filter->name, ok ? 1 : 0, 0, ok);
    return ok;
}

LinkResolution Prog9Desk::linkValues() const {
    return links.resolve(pools());
}
PasteReport Prog9Desk::bakeLink(int linkId, bool removeAfter) {
    PasteReport report;
    report.blind = desk().blind();
    const PresetLink* link = links.find(linkId);
    if (link == nullptr) {
        journal("presetlink", "bake", 0, 0, false);
        return report;
    }
    LinkBook single;
    PresetLink copy = *link;
    copy.enabled = true;  // baking a disabled link is explicit intent
    single.add(copy);
    LinkResolution resolution = single.resolve(pools());
    std::string linkName = link->name;  // removal below invalidates link
    report = applyValues(resolution.values, true);
    if (removeAfter && resolution.dangling == 0)
        links.remove(linkId, true);
    journal("presetlink", "bake " + linkName, report.applied,
            report.skippedParked + report.skippedLocked);
    return report;
}
PasteReport Prog9Desk::bakeAllLinks(bool removeAfter) {
    LinkResolution resolution = linkValues();
    PasteReport report = applyValues(resolution.values, true);
    if (removeAfter && resolution.dangling == 0) {
        std::vector<int> ids;
        for (const PresetLink& link : links.list())
            if (link.enabled) ids.push_back(link.id);
        for (int id : ids) links.remove(id, true);
    }
    journal("presetlink", "bake all", report.applied,
            report.skippedParked + report.skippedLocked);
    return report;
}

std::size_t Prog9Desk::lockSelection(const std::string& attribute,
                                     std::string owner, std::string reason) {
    std::size_t locked = 0;
    for (FixtureId id : desk().activeProgrammer().selection().ids())
        if (attribute.empty()
                ? locks.lockFixture(id, owner, reason)
                : locks.lock(id, attribute, owner, reason))
            ++locked;
    journal("lock", "lock selection", locked, 0);
    return locked;
}
std::size_t Prog9Desk::unlockSelection(const std::string& attribute,
                                       const std::string& owner, bool force) {
    std::size_t unlocked = 0;
    for (FixtureId id : desk().activeProgrammer().selection().ids())
        if (attribute.empty()
                ? locks.unlockFixture(id, owner, force)
                : locks.unlock(id, attribute, owner, force))
            ++unlocked;
    journal("lock", "unlock selection", unlocked, 0);
    return unlocked;
}

FixtureSheet Prog9Desk::sheet(const SheetOptions& options,
                              bool previewBlind) const {
    std::set<FixtureId> selection;
    for (FixtureId id : desk().activeProgrammer().selection().ids())
        selection.insert(id);
    SheetOptions effective = options;
    if (effective.selectionOrder.empty())
        effective.selectionOrder =
            desk().activeProgrammer().selection().ids();
    ValueMap reference = desk().activeProgrammer().activeValues();
    return FixtureSheet::build(resolve({}, previewBlind), selection,
                               desk().park.values(), &locks, &reference,
                               effective);
}

std::vector<std::string> Prog9Desk::validateAll(double loopDuration) const {
    std::vector<std::string> problems = prog8.validateAll(loopDuration);
    auto append = [&](const std::vector<std::string>& more) {
        problems.insert(problems.end(), more.begin(), more.end());
    };
    append(filters.validate());
    append(links.validate(pools()));
    append(locks.validate());
    return problems;
}

ResolvedMap Prog9Desk::resolve(const ValueMap& base,
                               bool previewBlind) const {
    ResolvedMap resolved = prog8.prog7.prog6.resolve(base, previewBlind);
    prog8.dependencies.applyToResolved(resolved, desk().park.values());
    links.applyToResolved(resolved, pools(), desk().park.values());
    prog8.prog7.interlocks.applyToResolved(resolved);  // safety last
    return resolved;
}
ResolvedMap Prog9Desk::resolveRate(const ValueMap& base, double dtSeconds,
                                   bool previewBlind) {
    ResolvedMap resolved = prog8.prog7.prog6.resolve(base, previewBlind);
    prog8.dependencies.applyToResolved(resolved, desk().park.values());
    links.applyToResolved(resolved, pools(), desk().park.values());
    prog8.prog7.interlocks.applyToResolved(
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
            if (fail) return {};
            return j;
        }
        if (std::strncmp(p, "true", 4) == 0 && p + 4 <= end) {
            p += 4; return Json::makeBool(true);
        }
        if (std::strncmp(p, "false", 5) == 0 && p + 5 <= end) {
            p += 5; return Json::makeBool(false);
        }
        if (std::strncmp(p, "null", 4) == 0 && p + 4 <= end) {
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
        ++p;  // closing quote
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
            for (unsigned char c : json.str) {
                switch (c) {
                    case '"': out += "\\\""; break;
                    case '\\': out += "\\\\"; break;
                    case '\n': out += "\\n"; break;
                    case '\t': out += "\\t"; break;
                    case '\r': out += "\\r"; break;
                    default:
                        if (c < 0x20) {
                            char buf[8];
                            std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                            out += buf;
                        } else {
                            out += static_cast<char>(c);
                        }
                }
            }
            out += '"';
            break;
        }
        case Json::Type::Array: {
            out += '[';
            bool first = true;
            for (const Json& item : json.array) {
                if (!first) out += ',';
                first = false;
                dumpJsonInto(item, out);
            }
            out += ']';
            break;
        }
        case Json::Type::Object: {
            out += '{';
            bool first = true;
            for (const auto& [key, item] : json.object) {
                if (!first) out += ',';
                first = false;
                dumpJsonInto(Json::makeString(key), out);
                out += ':';
                dumpJsonInto(item, out);
            }
            out += '}';
            break;
        }
    }
}
std::string dumpJson(const Json& json) {
    std::string out;
    dumpJsonInto(json, out);
    return out;
}

Json entriesToJson(const EntryMap& entries) {
    Json array = Json::makeArray();
    for (const auto& [id, attrs] : entries)
        for (const auto& [attr, entry] : attrs) {
            Json item = Json::makeObject();
            item.object["fixture"] = Json::makeNumber(id);
            item.object["attribute"] = Json::makeString(attr);
            item.object["value"] = Json::makeNumber(entry.value);
            item.object["fade"] = Json::makeNumber(entry.fade);
            item.object["delay"] = Json::makeNumber(entry.delay);
            item.object["active"] = Json::makeBool(entry.active);
            array.array.push_back(std::move(item));
        }
    return array;
}
std::optional<EntryMap> entriesFromJson(const Json& json) {
    if (json.type != Json::Type::Array) return std::nullopt;
    EntryMap entries;
    for (const Json& item : json.array) {
        if (item.type != Json::Type::Object) return std::nullopt;
        const Json* fixture = item.find("fixture");
        const Json* attribute = item.find("attribute");
        if (fixture == nullptr || attribute == nullptr) return std::nullopt;
        prog2::AttrEntry entry;
        entry.value = item.find("value") ? item.find("value")->num() : 0.0;
        entry.fade = item.find("fade") ? item.find("fade")->num() : 0.0;
        entry.delay = item.find("delay") ? item.find("delay")->num() : 0.0;
        entry.active =
            item.find("active") ? item.find("active")->flag(true) : true;
        entries[static_cast<FixtureId>(fixture->num())][attribute->text()] =
            entry;
    }
    return sanitiseEntries(entries);
}
Json intsToJson(const std::set<FixtureId>& values) {
    Json array = Json::makeArray();
    for (FixtureId id : values) array.array.push_back(Json::makeNumber(id));
    return array;
}
Json intsToJson(const std::vector<FixtureId>& values) {
    Json array = Json::makeArray();
    for (FixtureId id : values) array.array.push_back(Json::makeNumber(id));
    return array;
}
Json stringsToJson(const std::set<std::string>& values) {
    Json array = Json::makeArray();
    for (const std::string& value : values)
        array.array.push_back(Json::makeString(value));
    return array;
}
std::vector<FixtureId> intsFromJson(const Json* json) {
    std::vector<FixtureId> out;
    if (json != nullptr && json->type == Json::Type::Array)
        for (const Json& item : json->array)
            out.push_back(static_cast<FixtureId>(item.num()));
    return out;
}
std::set<std::string> stringsFromJson(const Json* json) {
    std::set<std::string> out;
    if (json != nullptr && json->type == Json::Type::Array)
        for (const Json& item : json->array) out.insert(item.text());
    return out;
}
std::set<FeatureGroup> featuresFromJson(const Json* json) {
    std::set<FeatureGroup> out;
    if (json != nullptr && json->type == Json::Type::Array)
        for (const Json& item : json->array)
            for (FeatureGroup feature :
                 {FeatureGroup::Dimmer, FeatureGroup::Position,
                  FeatureGroup::Color, FeatureGroup::Beam,
                  FeatureGroup::Focus, FeatureGroup::Control,
                  FeatureGroup::Other})
                if (lower(prog2::featureName(feature)) ==
                    lower(item.text()))
                    out.insert(feature);
    return out;
}
Json featuresToJson(const std::set<FeatureGroup>& values) {
    Json array = Json::makeArray();
    for (FeatureGroup feature : values)
        array.array.push_back(Json::makeString(prog2::featureName(feature)));
    return array;
}

Json clipToJson(const Clip& clip) {
    Json json = Json::makeObject();
    json.object["name"] = Json::makeString(clip.name);
    json.object["source"] = Json::makeString(clip.source);
    json.object["entries"] = entriesToJson(clip.entries);
    return json;
}
std::optional<Clip> clipFromJson(const Json& json) {
    if (json.type != Json::Type::Object) return std::nullopt;
    const Json* entries = json.find("entries");
    if (entries == nullptr) return std::nullopt;
    auto parsed = entriesFromJson(*entries);
    if (!parsed) return std::nullopt;
    Clip clip;
    clip.name = json.find("name") ? json.find("name")->text() : "";
    clip.source = json.find("source") ? json.find("source")->text() : "";
    clip.entries = *parsed;
    return clip;
}
Json filterToJson(const ContentFilter& filter) {
    Json json = Json::makeObject();
    json.object["id"] = Json::makeNumber(filter.id);
    json.object["name"] = Json::makeString(filter.name);
    json.object["locked"] = Json::makeBool(filter.locked);
    json.object["fixtures"] = intsToJson(filter.fixtures);
    json.object["excludeFixtures"] = intsToJson(filter.excludeFixtures);
    json.object["attributes"] = stringsToJson(filter.attributes);
    json.object["excludeAttributes"] =
        stringsToJson(filter.excludeAttributes);
    json.object["features"] = featuresToJson(filter.features);
    json.object["excludeFeatures"] = featuresToJson(filter.excludeFeatures);
    if (filter.minValue)
        json.object["minValue"] = Json::makeNumber(*filter.minValue);
    if (filter.maxValue)
        json.object["maxValue"] = Json::makeNumber(*filter.maxValue);
    json.object["activeOnly"] = Json::makeBool(filter.activeOnly);
    json.object["timedOnly"] = Json::makeBool(filter.timedOnly);
    json.object["notes"] = Json::makeString(filter.notes);
    return json;
}
std::optional<ContentFilter> filterFromJson(const Json& json) {
    if (json.type != Json::Type::Object) return std::nullopt;
    ContentFilter filter;
    filter.id = static_cast<int>(json.find("id") ? json.find("id")->num() : 0);
    filter.name = json.find("name") ? json.find("name")->text() : "";
    filter.locked = json.find("locked") && json.find("locked")->flag();
    for (FixtureId id : intsFromJson(json.find("fixtures")))
        filter.fixtures.insert(id);
    for (FixtureId id : intsFromJson(json.find("excludeFixtures")))
        filter.excludeFixtures.insert(id);
    filter.attributes = stringsFromJson(json.find("attributes"));
    filter.excludeAttributes =
        stringsFromJson(json.find("excludeAttributes"));
    filter.features = featuresFromJson(json.find("features"));
    filter.excludeFeatures = featuresFromJson(json.find("excludeFeatures"));
    if (const Json* min = json.find("minValue")) filter.minValue = min->num();
    if (const Json* max = json.find("maxValue")) filter.maxValue = max->num();
    filter.activeOnly =
        json.find("activeOnly") && json.find("activeOnly")->flag();
    filter.timedOnly =
        json.find("timedOnly") && json.find("timedOnly")->flag();
    filter.notes = json.find("notes") ? json.find("notes")->text() : "";
    return sanitiseFilter(std::move(filter));
}
Json linkToJson(const PresetLink& link) {
    Json json = Json::makeObject();
    json.object["id"] = Json::makeNumber(link.id);
    json.object["name"] = Json::makeString(link.name);
    json.object["enabled"] = Json::makeBool(link.enabled);
    json.object["locked"] = Json::makeBool(link.locked);
    json.object["pool"] = Json::makeString(link.pool);
    json.object["slot"] = Json::makeNumber(link.slot);
    json.object["fixtures"] = intsToJson(link.fixtures);
    json.object["attributes"] = stringsToJson(link.attributes);
    json.object["scale"] = Json::makeNumber(link.scale);
    json.object["offset"] = Json::makeNumber(link.offset);
    json.object["priority"] = Json::makeNumber(link.priority);
    json.object["notes"] = Json::makeString(link.notes);
    return json;
}
std::optional<PresetLink> linkFromJson(const Json& json) {
    if (json.type != Json::Type::Object) return std::nullopt;
    PresetLink link;
    link.id = static_cast<int>(json.find("id") ? json.find("id")->num() : 0);
    link.name = json.find("name") ? json.find("name")->text() : "";
    link.enabled = !json.find("enabled") || json.find("enabled")->flag(true);
    link.locked = json.find("locked") && json.find("locked")->flag();
    link.pool = json.find("pool") ? json.find("pool")->text() : "";
    link.slot =
        static_cast<int>(json.find("slot") ? json.find("slot")->num() : 0);
    link.fixtures = intsFromJson(json.find("fixtures"));
    link.attributes = stringsFromJson(json.find("attributes"));
    link.scale = json.find("scale") ? json.find("scale")->num(1.0) : 1.0;
    link.offset = json.find("offset") ? json.find("offset")->num() : 0.0;
    link.priority = static_cast<int>(
        json.find("priority") ? json.find("priority")->num() : 0);
    link.notes = json.find("notes") ? json.find("notes")->text() : "";
    return sanitiseLink(std::move(link));
}
} // namespace

std::string Prog9Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(9);
    if (auto prog8Json = parseJson(prog8.toJson()))
        root.object["prog8"] = std::move(*prog8Json);
    Json clipArray = Json::makeArray();
    for (const Clip& clip : clipboard.list())
        clipArray.array.push_back(clipToJson(clip));
    root.object["clips"] = std::move(clipArray);
    root.object["clipCapacity"] =
        Json::makeNumber(static_cast<double>(clipboard.capacity()));
    root.object["clipCurrent"] =
        Json::makeNumber(static_cast<double>(clipboard.currentIndex()));
    Json filterArray = Json::makeArray();
    for (const ContentFilter& filter : filters.list())
        filterArray.array.push_back(filterToJson(filter));
    root.object["filters"] = std::move(filterArray);
    Json linkArray = Json::makeArray();
    for (const PresetLink& link : links.list())
        linkArray.array.push_back(linkToJson(link));
    root.object["links"] = std::move(linkArray);
    Json lockArray = Json::makeArray();
    for (const ParameterLock& entry : locks.list()) {
        Json item = Json::makeObject();
        item.object["fixture"] = Json::makeNumber(entry.fixture);
        item.object["attribute"] = Json::makeString(entry.attribute);
        item.object["owner"] = Json::makeString(entry.owner);
        item.object["reason"] = Json::makeString(entry.reason);
        item.object["seq"] = Json::makeNumber(
            static_cast<double>(entry.seq));
        lockArray.array.push_back(std::move(item));
    }
    root.object["locks"] = std::move(lockArray);
    return dumpJson(root);
}

bool Prog9Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error != nullptr) *error = message;
        return false;
    };
    auto root = parseJson(json);
    if (!root || root->type != Json::Type::Object)
        return fail("prog9: malformed JSON");
    const Json* prog8Json = root->find("prog8");
    if (prog8Json == nullptr) return fail("prog9: missing prog8 section");
    Prog9Desk next;
    std::string prog8Error;
    if (!next.prog8.fromJson(dumpJson(*prog8Json), &prog8Error))
        return fail("prog9: " + prog8Error);
    if (const Json* capacity = root->find("clipCapacity"))
        next.clipboard.setCapacity(
            static_cast<std::size_t>(std::max(0.0, capacity->num())));
    if (const Json* array = root->find("clips")) {
        if (array->type != Json::Type::Array)
            return fail("prog9: clips is not an array");
        std::vector<Clip> clips;
        for (const Json& item : array->array) {
            auto clip = clipFromJson(item);
            if (!clip) return fail("prog9: invalid clip");
            clips.push_back(std::move(*clip));
        }
        std::size_t current = 0;
        if (const Json* currentJson = root->find("clipCurrent"))
            current = static_cast<std::size_t>(
                std::max(0.0, currentJson->num()));
        next.clipboard.setClips(std::move(clips), current);
    }
    if (const Json* array = root->find("filters")) {
        if (array->type != Json::Type::Array)
            return fail("prog9: filters is not an array");
        for (const Json& item : array->array) {
            auto filter = filterFromJson(item);
            if (!filter || !next.filters.add(*filter, false, true))
                return fail("prog9: invalid or duplicate filter");
        }
    }
    if (const Json* array = root->find("links")) {
        if (array->type != Json::Type::Array)
            return fail("prog9: links is not an array");
        for (const Json& item : array->array) {
            auto link = linkFromJson(item);
            if (!link || !next.links.add(*link, false, true))
                return fail("prog9: invalid or duplicate link");
        }
    }
    if (const Json* array = root->find("locks")) {
        if (array->type != Json::Type::Array)
            return fail("prog9: locks is not an array");
        std::map<std::pair<FixtureId, std::string>, ParameterLock> parsed;
        for (const Json& item : array->array) {
            if (item.type != Json::Type::Object)
                return fail("prog9: invalid lock");
            ParameterLock entry;
            entry.fixture = static_cast<FixtureId>(
                item.find("fixture") ? item.find("fixture")->num() : 0);
            entry.attribute =
                item.find("attribute") ? item.find("attribute")->text() : "";
            entry.owner =
                item.find("owner") ? item.find("owner")->text() : "";
            entry.reason =
                item.find("reason") ? item.find("reason")->text() : "";
            entry.seq = static_cast<std::uint64_t>(
                item.find("seq") ? std::max(0.0, item.find("seq")->num())
                                 : 0.0);
            auto key = std::make_pair(
                entry.fixture, prog2::normalizeAttr(entry.attribute));
            if (parsed.count(key) > 0)
                return fail("prog9: duplicate lock");
            parsed[key] = entry;
        }
        next.locks.setLocks(std::move(parsed));
    }
    *this = std::move(next);
    if (error != nullptr) error->clear();
    return true;
}

} // namespace lumen::prog9

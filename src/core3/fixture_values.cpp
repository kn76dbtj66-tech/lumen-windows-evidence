#include "lumen/core3/fixture_values.hpp"

#include <algorithm>
#include <cmath>

#include "lumen/core/json.hpp"

namespace lumen::core3 {
namespace {
double clamp01(double v) { return std::isnan(v) ? 0.0 : std::clamp(v, 0.0, 1.0); }
// Builtin-vocabulary canonicalization: "red" and "ColorAdd_R" are the same
// entry. Unknown (custom) attributes keep their own spelling/key.
const std::map<std::string, std::string>& canonicalNames() {
    static const std::map<std::string, std::string> names = [] {
        std::map<std::string, std::string> m;
        const auto registry = core2::makeDefaultRegistry();
        for (const auto& def : registry.all()) {
            m[core2::attributeKey(def.name)] = def.name;
            for (const auto& alias : def.aliases)
                m.emplace(core2::attributeKey(alias), def.name);
        }
        return m;
    }();
    return names;
}
std::string canonical(const std::string& attribute) {
    const auto it = canonicalNames().find(core2::attributeKey(attribute));
    return it == canonicalNames().end() ? attribute : it->second;
}
std::string key(const std::string& attribute) {
    return core2::attributeKey(canonical(attribute));
}
} // namespace

// ----------------------------------------------------------------- bindings
int FixtureBinding::footprint() const {
    int total = 0;
    for (const auto& ch : channels) total += ch.byteWidth();
    return total;
}
const BoundChannel* FixtureBinding::firstChannel(const std::string& attribute) const {
    const std::string k = key(attribute);
    for (const auto& ch : channels)
        if (key(ch.attribute) == k) return &ch;
    return nullptr;
}
bool FixtureBinding::hasAttribute(const std::string& attribute) const {
    return firstChannel(attribute) != nullptr;
}
std::vector<std::string> FixtureBinding::distinctAttributes() const {
    std::vector<std::string> out;
    for (const auto& ch : channels)
        if (std::find(out.begin(), out.end(), ch.attribute) == out.end())
            out.push_back(ch.attribute);
    return out;
}
std::optional<double> FixtureBinding::defaultFor(const std::string& attribute) const {
    const BoundChannel* ch = firstChannel(attribute);
    if (!ch) return std::nullopt;
    return ch->defaultNormalized;
}

BindingResult makeBinding(int fixtureId, std::string name, int universe, int address,
                          const core2::ModeSpec& mode,
                          const core2::AttributeRegistry& registry) {
    BindingResult result;
    if (fixtureId <= 0) { result.error = "fixture id must be > 0"; return result; }
    if (universe < 1) { result.error = "universe must be >= 1"; return result; }
    if (address < 1 || address > 512) { result.error = "address must be 1..512"; return result; }
    if (mode.channels.empty()) { result.error = "mode has no channels"; return result; }

    FixtureBinding binding;
    binding.fixtureId = fixtureId;
    binding.name = std::move(name);
    binding.universe = universe;
    binding.address = address;
    int offset = 0;
    for (const auto& spec : mode.channels) {
        const core2::AttributeDef* def = registry.find(spec.attribute);
        if (!def) {
            result.error = "unknown attribute '" + spec.attribute + "'";
            return result;
        }
        if (!core2::scaling::isValidBits(spec.bits)) {
            result.error = "attribute '" + def->name + "' has invalid bits " +
                           std::to_string(spec.bits);
            return result;
        }
        BoundChannel ch;
        ch.attribute = def->name; // canonical spelling from here on
        ch.offset = offset;
        ch.bits = spec.bits;
        ch.defaultNormalized = clamp01(spec.defaultNormalized);
        if (spec.highlightNormalized)
            ch.highlightNormalized = clamp01(*spec.highlightNormalized);
        ch.constant = spec.constant;
        ch.scale = core2::channelScale(spec, registry);
        offset += ch.byteWidth();
        binding.channels.push_back(std::move(ch));
    }
    if (address + offset - 1 > 512) {
        result.error = "fixture footprint crosses universe boundary (address " +
                       std::to_string(address) + " + " + std::to_string(offset) +
                       " slots)";
        return result;
    }
    result.ok = true;
    result.binding = std::move(binding);
    return result;
}

std::vector<std::string> validateBindings(const std::vector<FixtureBinding>& bindings) {
    std::vector<std::string> problems;
    std::set<int> seenIds;
    for (const auto& b : bindings) {
        if (!seenIds.insert(b.fixtureId).second)
            problems.push_back("duplicate fixture id " + std::to_string(b.fixtureId));
        if (b.universe < 1)
            problems.push_back("fixture " + std::to_string(b.fixtureId) +
                               " has invalid universe");
        if (b.address < 1 || b.lastAddress() > 512)
            problems.push_back("fixture " + std::to_string(b.fixtureId) +
                               " address range outside universe");
        if (b.channels.empty())
            problems.push_back("fixture " + std::to_string(b.fixtureId) + " has no channels");
    }
    for (std::size_t i = 0; i < bindings.size(); ++i)
        for (std::size_t j = i + 1; j < bindings.size(); ++j) {
            const auto& a = bindings[i];
            const auto& b = bindings[j];
            if (a.universe != b.universe) continue;
            if (a.address <= b.lastAddress() && b.address <= a.lastAddress())
                problems.push_back("fixtures " + std::to_string(a.fixtureId) + " and " +
                                   std::to_string(b.fixtureId) + " overlap in universe " +
                                   std::to_string(a.universe));
        }
    return problems;
}

// --------------------------------------------------------------- value sets
bool FixtureValueSet::set(int fixtureId, const std::string& attribute, double value) {
    if (fixtureId <= 0 || key(attribute).empty()) return false;
    const auto k = std::make_pair(fixtureId, key(attribute));
    auto it = entries_.find(k);
    if (it == entries_.end())
        entries_.emplace(k, ValueEntry{fixtureId, canonical(attribute), clamp01(value)});
    else
        it->second.value = clamp01(value); // keep first-seen spelling
    return true;
}
std::optional<double> FixtureValueSet::get(int fixtureId,
                                           const std::string& attribute) const {
    const auto it = entries_.find({fixtureId, key(attribute)});
    if (it == entries_.end()) return std::nullopt;
    return it->second.value;
}
bool FixtureValueSet::release(int fixtureId, const std::string& attribute) {
    return entries_.erase({fixtureId, key(attribute)}) > 0;
}
int FixtureValueSet::releaseFixture(int fixtureId) {
    int removed = 0;
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (it->first.first == fixtureId) {
            it = entries_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    }
    return removed;
}
int FixtureValueSet::releaseAttribute(const std::string& attribute) {
    const std::string k = key(attribute);
    int removed = 0;
    for (auto it = entries_.begin(); it != entries_.end();) {
        if (it->first.second == k) {
            it = entries_.erase(it);
            ++removed;
        } else {
            ++it;
        }
    }
    return removed;
}
std::vector<ValueEntry> FixtureValueSet::entries() const {
    std::vector<ValueEntry> out;
    out.reserve(entries_.size());
    for (const auto& [k, entry] : entries_) out.push_back(entry);
    return out;
}
std::vector<int> FixtureValueSet::fixtures() const {
    std::vector<int> out;
    for (const auto& [k, entry] : entries_)
        if (out.empty() || out.back() != k.first) out.push_back(k.first);
    return out;
}
std::vector<std::string> FixtureValueSet::attributesFor(int fixtureId) const {
    std::vector<std::string> out;
    for (const auto& [k, entry] : entries_)
        if (k.first == fixtureId) out.push_back(entry.attribute);
    return out;
}
void FixtureValueSet::mergeFrom(const FixtureValueSet& other,
                                const core2::AttributeRegistry& registry) {
    for (const auto& entry : other.entries()) {
        const core2::AttributeDef* def = registry.find(entry.attribute);
        const core2::MergeMode mode = def ? def->merge : core2::MergeMode::Ltp;
        const auto existing = get(entry.fixtureId, entry.attribute);
        if (!existing || mode == core2::MergeMode::Ltp)
            set(entry.fixtureId, entry.attribute, entry.value);
        else
            set(entry.fixtureId, entry.attribute, std::max(*existing, entry.value));
    }
}
void FixtureValueSet::mergeFrom(const FixtureValueSet& other, core2::MergeMode forced) {
    for (const auto& entry : other.entries()) {
        const auto existing = get(entry.fixtureId, entry.attribute);
        if (!existing || forced == core2::MergeMode::Ltp)
            set(entry.fixtureId, entry.attribute, entry.value);
        else
            set(entry.fixtureId, entry.attribute, std::max(*existing, entry.value));
    }
}
FixtureValueSet FixtureValueSet::subsetFixtures(const std::set<int>& fixtureIds) const {
    FixtureValueSet out;
    for (const auto& e : entries())
        if (fixtureIds.count(e.fixtureId)) out.set(e.fixtureId, e.attribute, e.value);
    return out;
}
FixtureValueSet FixtureValueSet::subsetAttributes(
    const std::set<std::string>& attributes) const {
    std::set<std::string> keys;
    for (const auto& a : attributes) keys.insert(key(a));
    FixtureValueSet out;
    for (const auto& e : entries())
        if (keys.count(key(e.attribute))) out.set(e.fixtureId, e.attribute, e.value);
    return out;
}
FixtureValueSet FixtureValueSet::subsetFamily(
    core2::AttributeFamily family, const core2::AttributeRegistry& registry) const {
    FixtureValueSet out;
    for (const auto& e : entries()) {
        const core2::AttributeDef* def = registry.find(e.attribute);
        if (def && def->family == family) out.set(e.fixtureId, e.attribute, e.value);
    }
    return out;
}
int FixtureValueSet::scaleAll(double factor) {
    int changed = 0;
    for (auto& [k, entry] : entries_) {
        const double next = clamp01(entry.value * (std::isnan(factor) ? 0.0 : factor));
        if (next != entry.value) ++changed;
        entry.value = next;
    }
    return changed;
}
int FixtureValueSet::offsetAll(double delta) {
    int changed = 0;
    for (auto& [k, entry] : entries_) {
        const double next = clamp01(entry.value + (std::isnan(delta) ? 0.0 : delta));
        if (next != entry.value) ++changed;
        entry.value = next;
    }
    return changed;
}
int FixtureValueSet::invertAll() {
    int changed = 0;
    for (auto& [k, entry] : entries_) {
        const double next = 1.0 - entry.value;
        if (next != entry.value) ++changed;
        entry.value = next;
    }
    return changed;
}
int FixtureValueSet::scaleFamily(double factor, core2::AttributeFamily family,
                                 const core2::AttributeRegistry& registry) {
    int changed = 0;
    for (auto& [k, entry] : entries_) {
        const core2::AttributeDef* def = registry.find(entry.attribute);
        if (!def || def->family != family) continue;
        const double next = clamp01(entry.value * (std::isnan(factor) ? 0.0 : factor));
        if (next != entry.value) ++changed;
        entry.value = next;
    }
    return changed;
}
FixtureValueSet FixtureValueSet::remapped(const std::map<int, int>& idMap,
                                          bool keepUnmapped) const {
    FixtureValueSet out;
    for (const auto& e : entries()) {
        const auto it = idMap.find(e.fixtureId);
        if (it != idMap.end())
            out.set(it->second, e.attribute, e.value);
        else if (keepUnmapped)
            out.set(e.fixtureId, e.attribute, e.value);
    }
    return out;
}
int FixtureValueSet::copyFixtureValues(int sourceId, int destId) {
    if (sourceId == destId || destId <= 0) return 0;
    int copied = 0;
    for (const auto& e : entries())
        if (e.fixtureId == sourceId) {
            set(destId, e.attribute, e.value);
            ++copied;
        }
    return copied;
}
void FixtureValueSet::swapFixtureValues(int a, int b) {
    if (a == b) return;
    const auto aValues = subsetFixtures({a});
    const auto bValues = subsetFixtures({b});
    releaseFixture(a);
    releaseFixture(b);
    for (const auto& e : aValues.entries()) set(b, e.attribute, e.value);
    for (const auto& e : bValues.entries()) set(a, e.attribute, e.value);
}
bool FixtureValueSet::equals(const FixtureValueSet& other, double epsilon) const {
    if (size() != other.size()) return false;
    for (const auto& e : entries()) {
        const auto v = other.get(e.fixtureId, e.attribute);
        if (!v || std::abs(*v - e.value) > epsilon) return false;
    }
    return true;
}
std::string FixtureValueSet::toJson(bool pretty) const {
    using core::json::Value;
    Value::Array values;
    for (const auto& e : entries()) {
        Value item = Value(Value::Object{});
        item.set("fixture", Value(e.fixtureId));
        item.set("attribute", Value(e.attribute));
        item.set("value", Value(e.value));
        values.push_back(std::move(item));
    }
    Value root = Value(Value::Object{});
    root.set("format", Value("lumen-core3-values/1"));
    root.set("values", Value(std::move(values)));
    return root.dump(pretty);
}
bool FixtureValueSet::fromJson(const std::string& text, FixtureValueSet& out,
                               std::string& error) {
    const auto parsed = core::json::parse(text);
    if (!parsed.ok) {
        error = "JSON parse error: " + parsed.error;
        return false;
    }
    const auto& root = parsed.value;
    const auto* format = root.find("format");
    if (!format || format->asString() != "lumen-core3-values/1") {
        error = "unknown format (expected lumen-core3-values/1)";
        return false;
    }
    const auto* values = root.find("values");
    if (!values || !values->isArray()) {
        error = "missing values array";
        return false;
    }
    FixtureValueSet next; // atomic: `out` untouched until everything validates
    for (const auto& item : values->asArray()) {
        const auto* fixture = item.find("fixture");
        const auto* attribute = item.find("attribute");
        const auto* value = item.find("value");
        if (!fixture || !fixture->isNumber() || !attribute || !attribute->isString() ||
            !value || !value->isNumber()) {
            error = "value entry missing fixture/attribute/value";
            return false;
        }
        const int fixtureId = fixture->asInt();
        const double v = value->asNumber();
        if (fixtureId <= 0 || attribute->asString().empty()) {
            error = "value entry has bad fixture id or attribute";
            return false;
        }
        if (!std::isfinite(v) || v < 0.0 || v > 1.0) {
            error = "value out of range 0..1 for fixture " + std::to_string(fixtureId);
            return false;
        }
        if (next.has(fixtureId, attribute->asString())) {
            error = "duplicate entry for fixture " + std::to_string(fixtureId) + " " +
                    attribute->asString();
            return false;
        }
        next.set(fixtureId, attribute->asString(), v);
    }
    out = std::move(next);
    error.clear();
    return true;
}

std::vector<ValueChange> diffValueSets(const FixtureValueSet& before,
                                       const FixtureValueSet& after, double epsilon) {
    std::vector<ValueChange> out;
    std::set<std::pair<int, std::string>> seen;
    for (const auto& e : before.entries()) {
        seen.insert({e.fixtureId, key(e.attribute)});
        const auto v = after.get(e.fixtureId, e.attribute);
        if (!v || std::abs(*v - e.value) > epsilon)
            out.push_back(ValueChange{e.fixtureId, e.attribute, e.value, v});
    }
    for (const auto& e : after.entries()) {
        if (seen.count({e.fixtureId, key(e.attribute)})) continue;
        out.push_back(ValueChange{e.fixtureId, e.attribute, std::nullopt, e.value});
    }
    std::sort(out.begin(), out.end(), [](const ValueChange& a, const ValueChange& b) {
        if (a.fixtureId != b.fixtureId) return a.fixtureId < b.fixtureId;
        return key(a.attribute) < key(b.attribute);
    });
    return out;
}

FixtureValueSet interpolateValueSets(const FixtureValueSet& a, const FixtureValueSet& b,
                                     double t, MissingPolicy missing,
                                     const core2::scaling::CurveSpec& curve) {
    const double eased = core2::scaling::applyCurve(clamp01(t), curve);
    FixtureValueSet out;
    for (const auto& e : a.entries()) {
        const auto bv = b.get(e.fixtureId, e.attribute);
        if (bv) {
            out.set(e.fixtureId, e.attribute, e.value + (*bv - e.value) * eased);
        } else if (missing == MissingPolicy::HoldStart) {
            out.set(e.fixtureId, e.attribute, e.value);
        } else if (missing == MissingPolicy::Zero) {
            out.set(e.fixtureId, e.attribute, e.value * (1.0 - eased));
        }
        // HoldEnd / Drop: a-only entries do not survive
    }
    for (const auto& e : b.entries()) {
        if (a.has(e.fixtureId, e.attribute)) continue;
        if (missing == MissingPolicy::Zero)
            out.set(e.fixtureId, e.attribute, e.value * eased);
        else if (missing == MissingPolicy::HoldEnd)
            out.set(e.fixtureId, e.attribute, e.value);
    }
    return out;
}

std::vector<std::string> validateValueSet(const FixtureValueSet& values,
                                          const std::vector<FixtureBinding>& bindings) {
    std::vector<std::string> problems;
    for (const auto& e : values.entries()) {
        const FixtureBinding* binding = nullptr;
        for (const auto& b : bindings)
            if (b.fixtureId == e.fixtureId) binding = &b;
        if (!binding) {
            problems.push_back("fixture " + std::to_string(e.fixtureId) + " is not patched");
        } else if (!binding->hasAttribute(e.attribute)) {
            problems.push_back("fixture " + std::to_string(e.fixtureId) + " has no attribute " +
                               e.attribute);
        }
    }
    return problems;
}

// ------------------------------------------------- home / highlight / locate
FixtureValueSet homeValues(const FixtureBinding& binding) {
    FixtureValueSet out;
    for (const auto& attribute : binding.distinctAttributes())
        if (const auto d = binding.defaultFor(attribute))
            out.set(binding.fixtureId, attribute, *d);
    return out;
}
FixtureValueSet highlightValues(const FixtureBinding& binding,
                                const core2::AttributeRegistry& registry) {
    FixtureValueSet out = homeValues(binding);
    for (const auto& ch : binding.channels) {
        if (ch.highlightNormalized)
            out.set(binding.fixtureId, ch.attribute, *ch.highlightNormalized);
    }
    if (binding.hasAttribute("Dimmer")) out.set(binding.fixtureId, "Dimmer", 1.0);
    if (binding.hasAttribute("Shutter")) out.set(binding.fixtureId, "Shutter", 1.0);
    (void)registry; // reserved: family-based highlight rules land here
    return out;
}
FixtureValueSet locateValues(const FixtureBinding& binding,
                             const core2::AttributeRegistry& registry) {
    FixtureValueSet out = homeValues(binding);
    for (const auto& attribute : binding.distinctAttributes()) {
        const core2::AttributeDef* def = registry.find(attribute);
        if (!def) continue;
        if (attribute == "Dimmer" || attribute == "Shutter")
            out.set(binding.fixtureId, attribute, 1.0);
        else if (attribute == "Strobe")
            out.set(binding.fixtureId, attribute, 0.0);
        else if (def->bipolar)
            out.set(binding.fixtureId, attribute, 0.5);
    }
    return out;
}

// ------------------------------------------------------------ cue tracking
FixtureValueSet resolveTracked(const std::vector<CueValues>& cues, std::size_t index) {
    FixtureValueSet out;
    if (index >= cues.size()) return out;
    for (std::size_t i = 0; i <= index; ++i) {
        if (cues[i].block) out.clear();
        for (const auto& e : cues[i].values.entries())
            out.set(e.fixtureId, e.attribute, e.value);
    }
    return out;
}
std::vector<ValueChange> trackedChanges(const std::vector<CueValues>& cues,
                                        std::size_t index, double epsilon) {
    if (index >= cues.size()) return {};
    const FixtureValueSet before =
        index == 0 ? FixtureValueSet{} : resolveTracked(cues, index - 1);
    return diffValueSets(before, resolveTracked(cues, index), epsilon);
}
int valueOriginCue(const std::vector<CueValues>& cues, std::size_t index, int fixtureId,
                   const std::string& attribute) {
    if (index >= cues.size()) return -1;
    int origin = -1;
    for (std::size_t i = 0; i <= index; ++i) {
        if (cues[i].block) origin = -1;
        if (cues[i].values.has(fixtureId, attribute)) origin = static_cast<int>(i);
    }
    return origin;
}

// ------------------------------------------------------------ frame writing
FrameWriteReport writeValueSetToFrames(
    const FixtureValueSet& values, const std::vector<FixtureBinding>& bindings,
    std::map<int, std::array<std::uint8_t, 512>>& frames, bool writeDefaults) {
    FrameWriteReport report;
    std::set<std::pair<int, std::string>> consumed;
    for (const auto& binding : bindings) {
        auto& frame = frames[binding.universe]; // zero-initialized on demand
        bool wroteFixture = false;
        for (const auto& ch : binding.channels) {
            const auto stored = values.get(binding.fixtureId, ch.attribute);
            if (stored) consumed.insert({binding.fixtureId, key(ch.attribute)});
            if (!stored && !writeDefaults && !ch.constant) continue;
            const double v = (stored && !ch.constant) ? *stored : ch.defaultNormalized;
            const auto bytes = ch.scale.toBytes(v);
            for (std::size_t i = 0; i < bytes.size(); ++i) {
                const int slot = binding.address - 1 + ch.offset + static_cast<int>(i);
                if (slot < 0 || slot >= 512) continue; // validated bindings never clip
                frame[static_cast<std::size_t>(slot)] = bytes[i];
                ++report.channelsWritten;
                wroteFixture = true;
            }
        }
        if (wroteFixture) ++report.fixturesWritten;
    }
    for (const auto& e : values.entries())
        if (!consumed.count({e.fixtureId, key(e.attribute)})) ++report.entriesSkipped;
    return report;
}

} // namespace lumen::core3

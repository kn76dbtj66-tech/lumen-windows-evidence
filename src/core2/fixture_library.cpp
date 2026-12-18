#include "lumen/core2/fixture_library.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>

#include "lumen/core/json.hpp"

namespace lumen::core2 {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}
std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}
bool finiteIn01(double v) { return std::isfinite(v) && v >= 0.0 && v <= 1.0; }
std::string fmt(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f", v);
    return buf;
}
bool validId(const std::string& id) {
    if (id.empty() || id.size() > 96) return false;
    return std::all_of(id.begin(), id.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '-' || c == '_' || c == '.';
    });
}
void pushDistinct(std::vector<std::string>& out, const std::string& value) {
    const std::string key = attributeKey(value);
    for (const auto& existing : out)
        if (attributeKey(existing) == key) return;
    out.push_back(value);
}
bool containsKey(const std::vector<std::string>& v, const std::string& value) {
    const std::string key = attributeKey(value);
    return std::any_of(v.begin(), v.end(),
                       [&](const std::string& e) { return attributeKey(e) == key; });
}
// Browser order without copying types: sort pointers by precomputed keys.
std::vector<const FixtureType*> browserOrder(const std::vector<FixtureType>& types) {
    struct Keyed { std::string key; const FixtureType* type; };
    std::vector<Keyed> keyed;
    keyed.reserve(types.size());
    for (const auto& t : types)
        keyed.push_back({lower(t.manufacturer) + '\x1f' + lower(t.model) + '\x1f' + lower(t.id), &t});
    std::sort(keyed.begin(), keyed.end(),
              [](const Keyed& a, const Keyed& b) { return a.key < b.key; });
    std::vector<const FixtureType*> out;
    out.reserve(types.size());
    for (const auto& k : keyed) out.push_back(k.type);
    return out;
}

} // namespace

// --- ModeSpec / FixtureType -------------------------------------------------
int ModeSpec::footprint() const {
    int total = 0;
    for (const auto& ch : channels) total += ch.byteWidth();
    return total;
}
std::vector<int> ModeSpec::attributeOffsets(const std::string& attribute) const {
    std::vector<int> out;
    const std::string key = attributeKey(attribute);
    int offset = 0;
    for (const auto& ch : channels) {
        if (attributeKey(ch.attribute) == key) out.push_back(offset);
        offset += ch.byteWidth();
    }
    return out;
}
const ChannelSpec* ModeSpec::firstChannel(const std::string& attribute) const {
    const std::string key = attributeKey(attribute);
    for (const auto& ch : channels)
        if (attributeKey(ch.attribute) == key) return &ch;
    return nullptr;
}
int ModeSpec::attributeCount(const std::string& attribute) const {
    return static_cast<int>(attributeOffsets(attribute).size());
}
std::vector<std::string> ModeSpec::distinctAttributes() const {
    std::vector<std::string> out;
    for (const auto& ch : channels) pushDistinct(out, ch.attribute);
    return out;
}

std::string FixtureType::displayName() const {
    if (manufacturer.empty()) return model;
    if (model.empty()) return manufacturer;
    return manufacturer + " " + model;
}
const ModeSpec* FixtureType::mode(const std::string& name) const {
    for (const auto& m : modes)
        if (lower(m.name) == lower(trim(name))) return &m;
    return nullptr;
}
ModeSpec* FixtureType::mode(const std::string& name) {
    for (auto& m : modes)
        if (lower(m.name) == lower(trim(name))) return &m;
    return nullptr;
}
bool FixtureType::hasCategory(const std::string& category) const {
    return std::any_of(categories.begin(), categories.end(),
                       [&](const std::string& c) { return lower(c) == lower(trim(category)); });
}
std::vector<std::string> FixtureType::distinctAttributes() const {
    std::vector<std::string> out;
    for (const auto& m : modes)
        for (const auto& attr : m.distinctAttributes()) pushDistinct(out, attr);
    return out;
}
int FixtureType::minFootprint() const {
    if (modes.empty()) return 0;
    int best = modes.front().footprint();
    for (const auto& m : modes) best = std::min(best, m.footprint());
    return best;
}
int FixtureType::maxFootprint() const {
    int best = 0;
    for (const auto& m : modes) best = std::max(best, m.footprint());
    return best;
}

// --- validation -------------------------------------------------------------
std::vector<ValidationIssue> validateFixtureType(const FixtureType& type,
                                                 const AttributeRegistry& registry,
                                                 bool strictUnknown) {
    std::vector<ValidationIssue> issues;
    auto error = [&](std::string code, std::string msg, std::string mode = {}, int ch = -1) {
        issues.push_back({IssueSeverity::Error, std::move(code), std::move(msg), std::move(mode), ch});
    };
    auto warn = [&](std::string code, std::string msg, std::string mode = {}, int ch = -1) {
        issues.push_back({IssueSeverity::Warning, std::move(code), std::move(msg), std::move(mode), ch});
    };

    if (!validId(type.id))
        error("invalid-id", "fixture id '" + type.id +
                                "' must be 1-96 chars of letters/digits/-/_/.");
    if (trim(type.manufacturer).empty()) warn("no-manufacturer", "manufacturer is empty");
    if (trim(type.model).empty()) warn("no-model", "model is empty");
    if (type.revision < 1) error("invalid-revision", "revision must be >= 1");
    if (type.modes.empty()) error("no-modes", "fixture type '" + type.id + "' has no modes");

    std::set<std::string> modeNames;
    for (const auto& mode : type.modes) {
        if (trim(mode.name).empty())
            error("empty-mode-name", "a mode has an empty name");
        else if (!modeNames.insert(lower(trim(mode.name))).second)
            error("duplicate-mode", "duplicate mode name '" + mode.name + "'", mode.name);
        if (mode.channels.empty())
            error("empty-mode", "mode '" + mode.name + "' has no channels", mode.name);
        if (mode.footprint() > 512)
            error("footprint-too-large",
                  "mode '" + mode.name + "' footprint " + std::to_string(mode.footprint()) +
                      " exceeds one universe (512)",
                  mode.name);

        std::map<std::string, int> attrCounts;
        bool hasPan = false, hasTilt = false, hasDimmerOrShutter = false, hasColor = false;
        for (std::size_t i = 0; i < mode.channels.size(); ++i) {
            const auto& ch = mode.channels[i];
            const int idx = static_cast<int>(i);
            const AttributeDef* def = registry.find(ch.attribute);
            if (!def) {
                std::string msg = "unknown attribute '" + ch.attribute + "'";
                if (auto hints = registry.suggest(ch.attribute, 1); !hints.empty())
                    msg += " (did you mean '" + hints.front() + "'?)";
                if (strictUnknown) error("unknown-attribute", msg, mode.name, idx);
                else warn("unknown-attribute", msg, mode.name, idx);
            } else if (def->name != ch.attribute) {
                warn("non-canonical-attribute",
                     "attribute '" + ch.attribute + "' should be written '" + def->name + "'",
                     mode.name, idx);
            }
            if (!scaling::isValidBits(ch.bits))
                error("invalid-bits", "channel '" + ch.attribute + "' bits must be 8/16/24/32",
                      mode.name, idx);
            if (!finiteIn01(ch.defaultNormalized))
                error("invalid-default", "channel '" + ch.attribute + "' default must be 0..1",
                      mode.name, idx);
            if (ch.highlightNormalized && !finiteIn01(*ch.highlightNormalized))
                error("invalid-highlight", "channel '" + ch.attribute + "' highlight must be 0..1",
                      mode.name, idx);
            if (ch.physicalMin.has_value() != ch.physicalMax.has_value())
                error("partial-physical-range",
                      "channel '" + ch.attribute + "' sets only one physical bound", mode.name, idx);
            else if (ch.physicalMin &&
                     (!std::isfinite(*ch.physicalMin) || !std::isfinite(*ch.physicalMax) ||
                      !(*ch.physicalMin < *ch.physicalMax)))
                error("invalid-physical-range",
                      "channel '" + ch.attribute + "' physical range must be finite, min < max",
                      mode.name, idx);
            if (ch.constant && ch.invert)
                warn("constant-inverted", "constant channel '" + ch.attribute +
                                              "' is also inverted; check the intended fixed value",
                     mode.name, idx);

            const std::string key = attributeKey(def ? def->name : ch.attribute);
            if (++attrCounts[key] == 2 && def && !def->wrap)
                warn("duplicate-attribute",
                     "attribute '" + (def ? def->name : ch.attribute) +
                         "' appears more than once in mode '" + mode.name +
                         "' (pixels are fine; a typo is not)",
                     mode.name, idx);
            hasPan = hasPan || key == "pan";
            hasTilt = hasTilt || key == "tilt";
            hasDimmerOrShutter = hasDimmerOrShutter || key == "dimmer" || key == "shutter";
            hasColor = hasColor || (def && def->family == AttributeFamily::Color);
        }
        if (hasPan != hasTilt)
            warn("pan-tilt-mismatch",
                 "mode '" + mode.name + "' has " + (hasPan ? "Pan without Tilt" : "Tilt without Pan"),
                 mode.name);
        if (hasColor && !hasDimmerOrShutter)
            warn("color-without-dimmer",
                 "mode '" + mode.name + "' has colour but no Dimmer/Shutter to fade it with",
                 mode.name);
    }
    return issues;
}

bool hasErrors(const std::vector<ValidationIssue>& issues) {
    return std::any_of(issues.begin(), issues.end(),
                       [](const ValidationIssue& i) { return i.severity == IssueSeverity::Error; });
}

scaling::ValueScale channelScale(const ChannelSpec& channel, const AttributeRegistry& registry) {
    scaling::ValueScale scale;
    scale.bits = scaling::isValidBits(channel.bits) ? channel.bits : 8;
    scale.invert = channel.invert;
    if (const AttributeDef* def = registry.find(channel.attribute);
        def && def->hasPhysicalRange) {
        scale.hasPhysicalRange = true;
        scale.physicalMin = def->physicalMin;
        scale.physicalMax = def->physicalMax;
    }
    if (channel.physicalMin && channel.physicalMax) { // fixture narrows registry
        scale.hasPhysicalRange = true;
        scale.physicalMin = *channel.physicalMin;
        scale.physicalMax = *channel.physicalMax;
    }
    return scale;
}

// --- diff / compatibility ---------------------------------------------------
TypeDiff diffTypes(const FixtureType& before, const FixtureType& after) {
    TypeDiff diff;
    for (const auto& m : after.modes)
        if (!before.mode(m.name)) diff.addedModes.push_back(m.name);
    for (const auto& m : before.modes) {
        const ModeSpec* now = after.mode(m.name);
        if (!now) {
            diff.removedModes.push_back(m.name);
            continue;
        }
        ModeDiff md;
        md.mode = m.name;
        md.footprintBefore = m.footprint();
        md.footprintAfter = now->footprint();
        // Multiset comparison by attribute key, preserving repeats (pixels).
        std::map<std::string, std::vector<const ChannelSpec*>> oldByKey, newByKey;
        for (const auto& ch : m.channels) oldByKey[attributeKey(ch.attribute)].push_back(&ch);
        for (const auto& ch : now->channels) newByKey[attributeKey(ch.attribute)].push_back(&ch);
        std::set<std::string> keys;
        for (const auto& [k, _] : oldByKey) keys.insert(k);
        for (const auto& [k, _] : newByKey) keys.insert(k);
        for (const auto& key : keys) {
            const auto& olds = oldByKey[key];
            const auto& news = newByKey[key];
            const std::size_t common = std::min(olds.size(), news.size());
            for (std::size_t i = common; i < news.size(); ++i)
                md.addedChannels.push_back(news[i]->attribute);
            for (std::size_t i = common; i < olds.size(); ++i)
                md.removedChannels.push_back(olds[i]->attribute);
            for (std::size_t i = 0; i < common; ++i) {
                const ChannelSpec& a = *olds[i];
                const ChannelSpec& b = *news[i];
                std::string detail;
                auto note = [&](const std::string& s) {
                    if (!detail.empty()) detail += ", ";
                    detail += s;
                };
                if (a.bits != b.bits)
                    note("bits " + std::to_string(a.bits) + " -> " + std::to_string(b.bits));
                if (a.defaultNormalized != b.defaultNormalized)
                    note("default " + fmt(a.defaultNormalized) + " -> " + fmt(b.defaultNormalized));
                if (a.invert != b.invert) note(std::string("invert ") + (b.invert ? "on" : "off"));
                if (a.constant != b.constant)
                    note(std::string("constant ") + (b.constant ? "on" : "off"));
                if (a.physicalMin != b.physicalMin || a.physicalMax != b.physicalMax)
                    note("physical range changed");
                if (!detail.empty()) md.changedChannels.push_back({b.attribute, detail});
            }
        }
        // Pure reordering changes offsets even when the multiset is equal.
        if (md.identical() && m.channels != now->channels)
            md.changedChannels.push_back({"", "channel order changed (offsets moved)"});
        if (!md.identical()) diff.modeDiffs.push_back(std::move(md));
    }
    const auto beforeAttrs = before.distinctAttributes();
    const auto afterAttrs = after.distinctAttributes();
    for (const auto& a : afterAttrs)
        if (!containsKey(beforeAttrs, a)) diff.addedAttributes.push_back(a);
    for (const auto& a : beforeAttrs)
        if (!containsKey(afterAttrs, a)) diff.removedAttributes.push_back(a);
    return diff;
}

Compatibility compatibility(const FixtureType& source, const FixtureType& target,
                            const std::string& sourceMode, const std::string& targetMode) {
    auto attrsOf = [](const FixtureType& t, const std::string& modeName) {
        if (modeName.empty()) return t.distinctAttributes();
        if (const ModeSpec* m = t.mode(modeName)) return m->distinctAttributes();
        return std::vector<std::string>{};
    };
    const auto src = attrsOf(source, sourceMode);
    const auto dst = attrsOf(target, targetMode);
    Compatibility out;
    for (const auto& a : src) (containsKey(dst, a) ? out.common : out.missing).push_back(a);
    for (const auto& a : dst)
        if (!containsKey(src, a)) out.extra.push_back(a);
    out.coverage = src.empty() ? 1.0
                               : static_cast<double>(out.common.size()) /
                                     static_cast<double>(src.size());
    return out;
}

// --- FixtureLibrary ---------------------------------------------------------
FixtureLibrary::FixtureLibrary(AttributeRegistry registry, bool strictUnknownAttributes)
    : registry_(std::move(registry)), strict_(strictUnknownAttributes) {}

const FixtureType* FixtureLibrary::get(const std::string& id) const {
    for (const auto& t : types_)
        if (t.id == id) return &t;
    return nullptr;
}

Result FixtureLibrary::add(FixtureType type, bool replace) {
    const auto issues = validateFixtureType(type, registry_, strict_);
    if (hasErrors(issues))
        return Result::fail("fixture '" + type.id + "': " +
                            std::find_if(issues.begin(), issues.end(), [](const ValidationIssue& i) {
                                return i.severity == IssueSeverity::Error;
                            })->message);
    for (auto& existing : types_) {
        if (existing.id == type.id) {
            if (!replace) return Result::fail("fixture id '" + type.id + "' already exists");
            existing = std::move(type);
            return Result::success();
        }
    }
    types_.push_back(std::move(type));
    return Result::success();
}

Result FixtureLibrary::update(FixtureType type) {
    if (!contains(type.id)) return Result::fail("unknown fixture id '" + type.id + "'");
    return add(std::move(type), true);
}

Result FixtureLibrary::remove(const std::string& id) {
    const auto it = std::find_if(types_.begin(), types_.end(),
                                 [&](const FixtureType& t) { return t.id == id; });
    if (it == types_.end()) return Result::fail("unknown fixture id '" + id + "'");
    types_.erase(it);
    return Result::success();
}

Result FixtureLibrary::cloneType(const std::string& id, const std::string& newId) {
    const FixtureType* src = get(id);
    if (!src) return Result::fail("unknown fixture id '" + id + "'");
    FixtureType copy = *src;
    copy.id = newId;
    return add(std::move(copy));
}

Result FixtureLibrary::renameId(const std::string& id, const std::string& newId) {
    if (!contains(id)) return Result::fail("unknown fixture id '" + id + "'");
    if (newId != id && contains(newId))
        return Result::fail("fixture id '" + newId + "' already exists");
    FixtureType edited = *get(id);
    edited.id = newId;
    const auto issues = validateFixtureType(edited, registry_, strict_);
    if (hasErrors(issues)) return Result::fail(issues.front().message);
    for (auto& t : types_)
        if (t.id == id) t.id = newId;
    return Result::success();
}

void FixtureLibrary::clear() { types_.clear(); }

std::vector<FixtureType> FixtureLibrary::list() const {
    std::vector<FixtureType> out;
    out.reserve(types_.size());
    for (const FixtureType* t : browserOrder(types_)) out.push_back(*t);
    return out;
}
std::vector<std::string> FixtureLibrary::ids() const {
    std::vector<std::string> out;
    for (const FixtureType* t : browserOrder(types_)) out.push_back(t->id);
    return out;
}

std::vector<std::string> FixtureLibrary::search(const std::string& text) const {
    LibraryFilter f;
    f.text = text;
    return filter(f);
}

std::vector<std::string> FixtureLibrary::filter(const LibraryFilter& f) const {
    std::vector<std::string> out;
    const std::string needle = lower(trim(f.text));
    for (const FixtureType* tp : browserOrder(types_)) {
        const FixtureType& t = *tp;
        if (!f.manufacturer.empty() && lower(t.manufacturer) != lower(trim(f.manufacturer)))
            continue;
        if (!f.category.empty() && !t.hasCategory(f.category)) continue;
        if (!f.attribute.empty() && !containsKey(t.distinctAttributes(), f.attribute)) continue;
        if (f.family) {
            bool any = false;
            for (const auto& attr : t.distinctAttributes())
                if (const AttributeDef* def = registry_.find(attr); def && def->family == *f.family)
                    any = true;
            if (!any) continue;
        }
        if (f.minFootprint && t.minFootprint() < *f.minFootprint) continue;
        if (f.maxFootprint && t.maxFootprint() > *f.maxFootprint) continue;
        if (!needle.empty()) {
            std::string hay = lower(t.id + " " + t.manufacturer + " " + t.model + " " + t.shortName);
            for (const auto& c : t.categories) hay += " " + lower(c);
            if (hay.find(needle) == std::string::npos) continue;
        }
        out.push_back(t.id);
    }
    return out;
}

std::vector<std::string> FixtureLibrary::manufacturers() const {
    std::vector<std::string> out;
    for (const auto& t : types_)
        if (!t.manufacturer.empty() &&
            std::none_of(out.begin(), out.end(),
                         [&](const std::string& m) { return lower(m) == lower(t.manufacturer); }))
            out.push_back(t.manufacturer);
    std::sort(out.begin(), out.end(),
              [](const std::string& a, const std::string& b) { return lower(a) < lower(b); });
    return out;
}
std::vector<std::string> FixtureLibrary::categories() const {
    std::vector<std::string> out;
    for (const auto& t : types_)
        for (const auto& c : t.categories)
            if (std::none_of(out.begin(), out.end(),
                             [&](const std::string& e) { return lower(e) == lower(c); }))
                out.push_back(c);
    std::sort(out.begin(), out.end(),
              [](const std::string& a, const std::string& b) { return lower(a) < lower(b); });
    return out;
}

LibraryStats FixtureLibrary::stats() const {
    LibraryStats s;
    s.typeCount = types_.size();
    s.manufacturerCount = manufacturers().size();
    for (const auto& t : types_) {
        s.modeCount += t.modes.size();
        s.largestFootprint = std::max(s.largestFootprint, t.maxFootprint());
        for (const auto& m : t.modes) s.channelCount += m.channels.size();
    }
    s.averageModesPerType =
        s.typeCount ? static_cast<double>(s.modeCount) / static_cast<double>(s.typeCount) : 0.0;
    return s;
}

std::vector<std::pair<std::string, std::vector<ValidationIssue>>> FixtureLibrary::validateAll() const {
    std::vector<std::pair<std::string, std::vector<ValidationIssue>>> out;
    for (const auto& t : types_)
        if (auto issues = validateFixtureType(t, registry_, strict_); !issues.empty())
            out.push_back({t.id, std::move(issues)});
    return out;
}

Result FixtureLibrary::commitEdited(FixtureType edited) {
    const auto issues = validateFixtureType(edited, registry_, strict_);
    if (hasErrors(issues)) {
        const auto& first = *std::find_if(issues.begin(), issues.end(), [](const ValidationIssue& i) {
            return i.severity == IssueSeverity::Error;
        });
        return Result::fail(first.message);
    }
    for (auto& t : types_)
        if (t.id == edited.id) {
            t = std::move(edited);
            return Result::success();
        }
    return Result::fail("unknown fixture id '" + edited.id + "'");
}

namespace {
// Fetch an editable copy + mode, or the error to return.
struct EditTarget {
    FixtureType type;
    ModeSpec* mode = nullptr;
    std::string error;
};
EditTarget editTarget(const FixtureLibrary& lib, const std::string& id, const std::string& modeName) {
    EditTarget out;
    const FixtureType* src = lib.get(id);
    if (!src) {
        out.error = "unknown fixture id '" + id + "'";
        return out;
    }
    out.type = *src;
    out.mode = out.type.mode(modeName);
    if (!out.mode) out.error = "fixture '" + id + "' has no mode '" + modeName + "'";
    return out;
}
} // namespace

Result FixtureLibrary::addMode(const std::string& id, ModeSpec mode) {
    const FixtureType* src = get(id);
    if (!src) return Result::fail("unknown fixture id '" + id + "'");
    FixtureType edited = *src;
    edited.modes.push_back(std::move(mode));
    return commitEdited(std::move(edited));
}
Result FixtureLibrary::removeMode(const std::string& id, const std::string& modeName) {
    auto target = editTarget(*this, id, modeName);
    if (!target.error.empty()) return Result::fail(target.error);
    auto& modes = target.type.modes;
    modes.erase(std::remove_if(modes.begin(), modes.end(),
                               [&](const ModeSpec& m) { return lower(m.name) == lower(trim(modeName)); }),
                modes.end());
    return commitEdited(std::move(target.type)); // removing the last mode fails validation
}
Result FixtureLibrary::renameMode(const std::string& id, const std::string& modeName,
                                  std::string newName) {
    auto target = editTarget(*this, id, modeName);
    if (!target.error.empty()) return Result::fail(target.error);
    target.mode->name = std::move(newName);
    return commitEdited(std::move(target.type));
}
Result FixtureLibrary::duplicateMode(const std::string& id, const std::string& modeName,
                                     std::string newName) {
    auto target = editTarget(*this, id, modeName);
    if (!target.error.empty()) return Result::fail(target.error);
    ModeSpec copy = *target.mode;
    copy.name = std::move(newName);
    target.type.modes.push_back(std::move(copy));
    return commitEdited(std::move(target.type));
}
Result FixtureLibrary::appendChannel(const std::string& id, const std::string& modeName,
                                     ChannelSpec channel) {
    auto target = editTarget(*this, id, modeName);
    if (!target.error.empty()) return Result::fail(target.error);
    target.mode->channels.push_back(std::move(channel));
    return commitEdited(std::move(target.type));
}
Result FixtureLibrary::insertChannel(const std::string& id, const std::string& modeName,
                                     std::size_t index, ChannelSpec channel) {
    auto target = editTarget(*this, id, modeName);
    if (!target.error.empty()) return Result::fail(target.error);
    if (index > target.mode->channels.size())
        return Result::fail("channel index " + std::to_string(index) + " out of range");
    target.mode->channels.insert(target.mode->channels.begin() + static_cast<long>(index),
                                 std::move(channel));
    return commitEdited(std::move(target.type));
}
Result FixtureLibrary::removeChannel(const std::string& id, const std::string& modeName,
                                     std::size_t index) {
    auto target = editTarget(*this, id, modeName);
    if (!target.error.empty()) return Result::fail(target.error);
    if (index >= target.mode->channels.size())
        return Result::fail("channel index " + std::to_string(index) + " out of range");
    target.mode->channels.erase(target.mode->channels.begin() + static_cast<long>(index));
    return commitEdited(std::move(target.type));
}
Result FixtureLibrary::moveChannel(const std::string& id, const std::string& modeName,
                                   std::size_t from, std::size_t to) {
    auto target = editTarget(*this, id, modeName);
    if (!target.error.empty()) return Result::fail(target.error);
    auto& channels = target.mode->channels;
    if (from >= channels.size() || to >= channels.size())
        return Result::fail("channel index out of range");
    ChannelSpec moved = channels[from];
    channels.erase(channels.begin() + static_cast<long>(from));
    channels.insert(channels.begin() + static_cast<long>(to), std::move(moved));
    return commitEdited(std::move(target.type));
}
Result FixtureLibrary::setChannel(const std::string& id, const std::string& modeName,
                                  std::size_t index, ChannelSpec channel) {
    auto target = editTarget(*this, id, modeName);
    if (!target.error.empty()) return Result::fail(target.error);
    if (index >= target.mode->channels.size())
        return Result::fail("channel index " + std::to_string(index) + " out of range");
    target.mode->channels[index] = std::move(channel);
    return commitEdited(std::move(target.type));
}

MergeReport FixtureLibrary::merge(const FixtureLibrary& other, ConflictPolicy policy, bool atomic) {
    MergeReport report;
    FixtureLibrary staging = *this; // apply on a copy; commit at the end if required
    FixtureLibrary& work = atomic ? staging : *this;
    for (const auto& incoming : other.types_) {
        FixtureType type = incoming;
        const bool exists = work.contains(type.id);
        if (exists && policy == ConflictPolicy::Skip) {
            ++report.skipped;
            continue;
        }
        bool renamed = false;
        if (exists && policy == ConflictPolicy::Rename) {
            const std::string base = type.id;
            for (int n = 2; work.contains(type.id); ++n) type.id = base + "-" + std::to_string(n);
            renamed = true;
        }
        if (auto r = work.add(type, exists && policy == ConflictPolicy::Replace); !r) {
            report.errors.push_back(r.error);
            continue;
        }
        if (renamed) ++report.renamed;
        else if (exists) ++report.replaced;
        else ++report.added;
    }
    if (atomic && report.errors.empty()) *this = std::move(staging);
    if (atomic && !report.errors.empty()) { // nothing applied: counts describe the attempt only
        report.added = report.skipped = report.replaced = report.renamed = 0;
    }
    return report;
}

// --- JSON -------------------------------------------------------------------
namespace {
using Json = core::json::Value;

Json channelToJson(const ChannelSpec& ch) {
    Json::Object o;
    o.push_back({"attribute", ch.attribute});
    o.push_back({"bits", ch.bits});
    o.push_back({"default", ch.defaultNormalized});
    if (ch.highlightNormalized) o.push_back({"highlight", *ch.highlightNormalized});
    if (ch.invert) o.push_back({"invert", true});
    if (ch.constant) o.push_back({"constant", true});
    if (ch.physicalMin && ch.physicalMax) {
        o.push_back({"physicalMin", *ch.physicalMin});
        o.push_back({"physicalMax", *ch.physicalMax});
    }
    if (!ch.comment.empty()) o.push_back({"comment", ch.comment});
    return Json(std::move(o));
}
Json typeToJson(const FixtureType& t) {
    Json::Object o;
    o.push_back({"id", t.id});
    o.push_back({"manufacturer", t.manufacturer});
    o.push_back({"model", t.model});
    if (!t.shortName.empty()) o.push_back({"shortName", t.shortName});
    Json::Array cats;
    for (const auto& c : t.categories) cats.push_back(Json(c));
    o.push_back({"categories", Json(std::move(cats))});
    o.push_back({"revision", t.revision});
    if (!t.comment.empty()) o.push_back({"comment", t.comment});
    Json::Array modes;
    for (const auto& m : t.modes) {
        Json::Array channels;
        for (const auto& ch : m.channels) channels.push_back(channelToJson(ch));
        modes.push_back(Json(Json::Object{{"name", m.name}, {"channels", Json(std::move(channels))}}));
    }
    o.push_back({"modes", Json(std::move(modes))});
    return Json(std::move(o));
}
std::string strField(const Json& obj, const char* key) {
    const Json* v = obj.find(key);
    return v ? v->asString() : std::string{};
}
std::optional<FixtureType> typeFromJson(const Json& obj, std::string& error) {
    if (!obj.isObject()) {
        error = "fixture entry is not an object";
        return std::nullopt;
    }
    FixtureType t;
    t.id = strField(obj, "id");
    t.manufacturer = strField(obj, "manufacturer");
    t.model = strField(obj, "model");
    t.shortName = strField(obj, "shortName");
    t.comment = strField(obj, "comment");
    if (const Json* rev = obj.find("revision")) t.revision = rev->asInt(1);
    if (const Json* cats = obj.find("categories"))
        for (const auto& c : cats->asArray())
            if (c.isString()) t.categories.push_back(c.asString());
    const Json* modes = obj.find("modes");
    if (!modes || !modes->isArray()) {
        error = "fixture '" + t.id + "' has no modes array";
        return std::nullopt;
    }
    for (const auto& modeJson : modes->asArray()) {
        ModeSpec mode;
        mode.name = strField(modeJson, "name");
        const Json* channels = modeJson.find("channels");
        if (!channels || !channels->isArray()) {
            error = "mode '" + mode.name + "' of '" + t.id + "' has no channels array";
            return std::nullopt;
        }
        for (const auto& chJson : channels->asArray()) {
            ChannelSpec ch;
            ch.attribute = strField(chJson, "attribute");
            if (const Json* v = chJson.find("bits")) ch.bits = v->asInt(8);
            if (const Json* v = chJson.find("default")) ch.defaultNormalized = v->asNumber();
            if (const Json* v = chJson.find("highlight")) ch.highlightNormalized = v->asNumber();
            if (const Json* v = chJson.find("invert")) ch.invert = v->asBool();
            if (const Json* v = chJson.find("constant")) ch.constant = v->asBool();
            if (const Json* v = chJson.find("physicalMin")) ch.physicalMin = v->asNumber();
            if (const Json* v = chJson.find("physicalMax")) ch.physicalMax = v->asNumber();
            ch.comment = strField(chJson, "comment");
            mode.channels.push_back(std::move(ch));
        }
        t.modes.push_back(std::move(mode));
    }
    return t;
}
} // namespace

std::string FixtureLibrary::exportJson() const {
    Json::Array types;
    for (const auto& t : list()) types.push_back(typeToJson(t));
    Json root(Json::Object{{"format", "lumen-core2-library/1"}, {"types", Json(std::move(types))}});
    return root.dump(true);
}

MergeReport FixtureLibrary::importJson(const std::string& text, ConflictPolicy policy, bool atomic) {
    MergeReport report;
    const auto parsed = core::json::parse(text);
    if (!parsed.ok) {
        report.errors.push_back("JSON parse error at offset " +
                                std::to_string(parsed.errorOffset) + ": " + parsed.error);
        return report;
    }
    const Json* format = parsed.value.find("format");
    if (!format || format->asString() != "lumen-core2-library/1") {
        report.errors.push_back("not a lumen-core2-library/1 document");
        return report;
    }
    const Json* types = parsed.value.find("types");
    if (!types || !types->isArray()) {
        report.errors.push_back("document has no types array");
        return report;
    }
    FixtureLibrary incoming(registry_, strict_);
    for (const auto& entry : types->asArray()) {
        std::string error;
        auto type = typeFromJson(entry, error);
        if (!type) {
            report.errors.push_back(error);
            continue;
        }
        // Collect into a staging library without validation so merge() can
        // apply policy + validation uniformly and name every failure.
        incoming.types_.push_back(std::move(*type));
    }
    if (atomic && !report.errors.empty()) return report; // nothing applied
    MergeReport merged = merge(incoming, policy, atomic);
    merged.errors.insert(merged.errors.begin(), report.errors.begin(), report.errors.end());
    return merged;
}

// --- generic demo types -----------------------------------------------------
namespace {
ChannelSpec ch(const char* attribute, int bits = 8, double def = 0.0) {
    ChannelSpec c;
    c.attribute = attribute;
    c.bits = bits;
    c.defaultNormalized = def;
    return c;
}
} // namespace

FixtureType makeGenericDimmerType() {
    FixtureType t;
    t.id = "generic-dimmer";
    t.manufacturer = "Generic";
    t.model = "Dimmer";
    t.categories = {"Dimmer"};
    t.modes = {{"1ch", {ch("Dimmer")}}, {"2ch", {ch("Dimmer", 16)}}};
    return t;
}
FixtureType makeGenericRgbwType() {
    FixtureType t;
    t.id = "generic-rgbw";
    t.manufacturer = "Generic";
    t.model = "RGBW Wash";
    t.categories = {"Wash", "LED"};
    t.modes = {{"5ch", {ch("Dimmer"), ch("ColorAdd_R"), ch("ColorAdd_G"), ch("ColorAdd_B"),
                        ch("ColorAdd_W")}},
               {"4ch", {ch("ColorAdd_R"), ch("ColorAdd_G"), ch("ColorAdd_B"), ch("ColorAdd_W")}}};
    return t;
}
FixtureType makeGenericMovingHeadType() {
    FixtureType t;
    t.id = "generic-moving-head";
    t.manufacturer = "Generic";
    t.model = "Moving Head Spot";
    t.categories = {"Moving Head", "Spot"};
    ChannelSpec pan = ch("Pan", 16, 0.5);
    pan.physicalMin = -270;
    pan.physicalMax = 270;
    ChannelSpec tilt = ch("Tilt", 16, 0.5);
    tilt.physicalMin = -135;
    tilt.physicalMax = 135;
    t.modes = {{"standard",
                {ch("Dimmer"), ch("Shutter", 8, 1.0), ch("Strobe"), pan, tilt, ch("ColorWheel"),
                 ch("Gobo"), ch("GoboRot", 8, 0.5), ch("Prism"), ch("Focus", 8, 0.5),
                 ch("Zoom", 8, 0.5), ch("Frost"), ch("Control")}},
               {"basic", {ch("Dimmer"), ch("Pan", 8, 0.5), ch("Tilt", 8, 0.5), ch("ColorWheel"),
                          ch("Gobo")}}};
    return t;
}

} // namespace lumen::core2

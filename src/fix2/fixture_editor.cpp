#include "lumen/fix2/fixture_editor.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace lumen::fix2 {
namespace {

bool fail(std::string* error, const std::string& msg) {
    if (error) *error = msg;
    return false;
}
std::string deriveAttribute(const Channel& ch) {
    if (ch.functions.empty()) return ch.attribute;
    // Widest function decides, mirroring Channel::primaryFunctionType.
    const ChannelFunction* best = &ch.functions.front();
    for (const auto& fn : ch.functions)
        if (fn.dmxRange[1] - fn.dmxRange[0] > best->dmxRange[1] - best->dmxRange[0]) best = &fn;
    return fixtures::attributeForFunction(*best, ch.key);
}
bool physicalOk(const fixtures::Physical& p, std::string* error) {
    const auto nonNeg = [error](const std::optional<double>& v, const char* what) {
        if (v && (!std::isfinite(*v) || *v < 0)) {
            if (error) *error = std::string(what) + " must be a finite number >= 0";
            return false;
        }
        return true;
    };
    if (!nonNeg(p.weightKg, "weight") || !nonNeg(p.powerW, "power") ||
        !nonNeg(p.lumens, "lumens") || !nonNeg(p.colorTemperatureK, "colour temperature") ||
        !nonNeg(p.lensDegreesMin, "lens degrees min") ||
        !nonNeg(p.lensDegreesMax, "lens degrees max"))
        return false;
    if (p.dimensionsMm)
        for (double d : *p.dimensionsMm)
            if (!std::isfinite(d) || d <= 0) return fail(error, "dimensions must be > 0 mm");
    if (p.lensDegreesMin && p.lensDegreesMax && *p.lensDegreesMin > *p.lensDegreesMax)
        return fail(error, "lens degrees min exceeds max");
    return true;
}
void eraseFromModes(FixtureDefinition& def, const std::set<std::string>& keys,
                    RemoveChannelPolicy policy) {
    for (auto& mode : def.modes) {
        if (policy == RemoveChannelPolicy::NullSlots) {
            for (auto& slot : mode.channels)
                if (slot && keys.count(*slot)) slot = std::nullopt;
        } else {
            mode.channels.erase(
                std::remove_if(mode.channels.begin(), mode.channels.end(),
                               [&keys](const std::optional<std::string>& s) {
                                   return s && keys.count(*s);
                               }),
                mode.channels.end());
        }
    }
}

} // namespace

Channel makeChannel(const std::string& key, ChannelFunction fn) {
    Channel ch;
    ch.key = key;
    ch.functions.push_back(std::move(fn));
    ch.attribute = deriveAttribute(ch);
    return ch;
}

FixtureEditor::FixtureEditor(FixtureDefinition definition)
    : def_(definition), original_(std::move(definition)) {}

void FixtureEditor::markSaved() {
    original_ = def_;
    dirty_ = false;
}
void FixtureEditor::checkpoint(const std::string& label) {
    undo_.push_back(def_);
    if (undo_.size() > kMaxUndo) undo_.erase(undo_.begin());
    redo_.clear();
    lastLabel_ = label;
    dirty_ = true;
}
bool FixtureEditor::apply(const std::string& label,
                          const std::function<void(FixtureDefinition&)>& fn) {
    if (!fn) return false;
    checkpoint(label);
    fn(def_);
    return true;
}
bool FixtureEditor::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(def_);
    def_ = undo_.back();
    undo_.pop_back();
    dirty_ = true;
    return true;
}
bool FixtureEditor::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(def_);
    def_ = redo_.back();
    redo_.pop_back();
    dirty_ = true;
    return true;
}

// ------------------------------------------------------------------ metadata
bool FixtureEditor::setIdentity(const std::string& manufacturer, const std::string& model,
                                const std::string& shortName, std::string* error) {
    if (trim(manufacturer).empty()) return fail(error, "manufacturer must not be empty");
    if (trim(model).empty()) return fail(error, "model must not be empty");
    checkpoint("Edit identity");
    def_.manufacturer = trim(manufacturer);
    def_.model = trim(model);
    def_.shortName = trim(shortName);
    return true;
}
bool FixtureEditor::setCategories(std::vector<std::string> categories) {
    std::vector<std::string> clean;
    for (const auto& c : categories) {
        const std::string t = trim(c);
        if (!t.empty() && std::find(clean.begin(), clean.end(), t) == clean.end())
            clean.push_back(t);
    }
    if (clean == def_.categories) return true;
    checkpoint("Edit categories");
    def_.categories = std::move(clean);
    return true;
}
bool FixtureEditor::addCategory(const std::string& category) {
    const std::string t = trim(category);
    if (t.empty() ||
        std::find(def_.categories.begin(), def_.categories.end(), t) != def_.categories.end())
        return false;
    checkpoint("Add category " + t);
    def_.categories.push_back(t);
    return true;
}
bool FixtureEditor::removeCategory(const std::string& category) {
    const auto it = std::find(def_.categories.begin(), def_.categories.end(), trim(category));
    if (it == def_.categories.end()) return false;
    checkpoint("Remove category");
    def_.categories.erase(it);
    return true;
}
void FixtureEditor::setComment(const std::string& comment) {
    if (comment == def_.comment) return;
    checkpoint("Edit comment");
    def_.comment = comment;
}
bool FixtureEditor::setLink(const std::string& kind, const std::string& url, std::string* error) {
    if (trim(kind).empty()) return fail(error, "link kind must not be empty");
    if (trim(url).empty()) return fail(error, "link URL must not be empty");
    checkpoint("Set " + trim(kind) + " link");
    def_.links[trim(kind)] = trim(url);
    return true;
}
bool FixtureEditor::removeLink(const std::string& kind) {
    if (!def_.links.count(trim(kind))) return false;
    checkpoint("Remove link");
    def_.links.erase(trim(kind));
    return true;
}
bool FixtureEditor::setPhysical(const fixtures::Physical& physical, std::string* error) {
    if (!physicalOk(physical, error)) return false;
    checkpoint("Edit physical data");
    def_.physical = physical;
    return true;
}
void FixtureEditor::setProvenance(const fixtures::Provenance& provenance) {
    checkpoint("Edit provenance");
    def_.provenance = provenance;
}

// ------------------------------------------------------------------ channels
bool FixtureEditor::addChannel(Channel channel, std::string* error) {
    channel.key = trim(channel.key);
    if (channel.key.empty()) return fail(error, "channel key must not be empty");
    if (def_.channels.count(channel.key))
        return fail(error, "channel '" + channel.key + "' already exists");
    if (!channel.fineOf.empty() && !def_.channels.count(channel.fineOf))
        return fail(error, "fine channel's coarse channel '" + channel.fineOf + "' is unknown");
    if (channel.attribute.empty()) channel.attribute = deriveAttribute(channel);
    checkpoint("Add channel " + channel.key);
    def_.channels[channel.key] = std::move(channel);
    return true;
}
std::optional<std::string> FixtureEditor::duplicateChannel(const std::string& key,
                                                           const std::string& newKey) {
    const auto it = def_.channels.find(key);
    if (it == def_.channels.end()) return std::nullopt;
    std::string target = trim(newKey);
    if (target.empty()) target = uniqueName(key, channelKeys());
    if (def_.channels.count(target)) return std::nullopt;
    checkpoint("Duplicate channel " + key);
    Channel copy = it->second;
    copy.key = target;
    copy.fineChannelAliases.clear();
    copy.fineOf.clear();
    copy.resolutionBits = 8;
    copy.pixelKey = std::nullopt;
    def_.channels[target] = std::move(copy);
    return target;
}
bool FixtureEditor::renameChannel(const std::string& oldKey, const std::string& newKey,
                                  std::string* error) {
    const std::string target = trim(newKey);
    if (!def_.channels.count(oldKey)) return fail(error, "unknown channel '" + oldKey + "'");
    if (target.empty()) return fail(error, "channel key must not be empty");
    if (target == oldKey) return true;
    if (def_.channels.count(target)) return fail(error, "channel '" + target + "' already exists");
    checkpoint("Rename channel " + oldKey + " to " + target);
    auto node = def_.channels.extract(oldKey);
    node.key() = target;
    node.mapped().key = target;
    def_.channels.insert(std::move(node));
    for (auto& [k, ch] : def_.channels) {
        (void)k;
        if (ch.fineOf == oldKey) ch.fineOf = target;
        for (auto& alias : ch.fineChannelAliases)
            if (alias == oldKey) alias = target;
    }
    for (auto& mode : def_.modes)
        for (auto& slot : mode.channels)
            if (slot && *slot == oldKey) slot = target;
    if (selection_.erase(oldKey)) selection_.insert(target);
    return true;
}
bool FixtureEditor::removeChannel(const std::string& key, RemoveChannelPolicy policy) {
    const auto it = def_.channels.find(key);
    if (it == def_.channels.end()) return false;
    std::set<std::string> doomed{key};
    if (!it->second.isFine()) // coarse: its fine channels go with it
        for (const auto& [k, ch] : def_.channels)
            if (ch.fineOf == key) doomed.insert(k);
    checkpoint("Remove channel " + key);
    eraseFromModes(def_, doomed, policy);
    for (const auto& k : doomed) {
        def_.channels.erase(k);
        selection_.erase(k);
    }
    // Surviving coarse channels: drop dangling fine aliases, fix resolution.
    for (auto& [k, ch] : def_.channels) {
        (void)k;
        ch.fineChannelAliases.erase(
            std::remove_if(ch.fineChannelAliases.begin(), ch.fineChannelAliases.end(),
                           [this](const std::string& a) { return !def_.channels.count(a); }),
            ch.fineChannelAliases.end());
        if (!ch.isFine())
            ch.resolutionBits = 8 * (1 + static_cast<int>(ch.fineChannelAliases.size()));
    }
    return true;
}
bool FixtureEditor::updateChannel(const std::string& key, Channel replacement,
                                  std::string* error) {
    if (!def_.channels.count(key)) return fail(error, "unknown channel '" + key + "'");
    if (trim(replacement.key) != key)
        return fail(error, "use renameChannel to change a channel key");
    replacement.key = key;
    if (replacement.attribute.empty()) replacement.attribute = deriveAttribute(replacement);
    checkpoint("Edit channel " + key);
    def_.channels[key] = std::move(replacement);
    return true;
}
bool FixtureEditor::setChannelDefaults(const std::string& key, std::optional<int> defaultValue,
                                       std::optional<int> highlightValue, bool invert,
                                       bool constant, std::string* error) {
    if (!def_.channels.count(key)) return fail(error, "unknown channel '" + key + "'");
    for (const auto v : {defaultValue, highlightValue})
        if (v && (*v < 0 || *v > 255)) return fail(error, "values must be within 0-255");
    checkpoint("Edit channel defaults " + key);
    Channel& ch = def_.channels[key];
    ch.defaultValue = defaultValue;
    ch.highlightValue = highlightValue;
    ch.invert = invert;
    ch.constant = constant;
    return true;
}
std::optional<std::string> FixtureEditor::addFineChannel(const std::string& coarseKey,
                                                         const std::string& fineKey,
                                                         bool insertIntoModes,
                                                         std::string* error) {
    const auto it = def_.channels.find(coarseKey);
    if (it == def_.channels.end()) {
        fail(error, "unknown channel '" + coarseKey + "'");
        return std::nullopt;
    }
    if (it->second.isFine()) {
        fail(error, "'" + coarseKey + "' is itself a fine channel");
        return std::nullopt;
    }
    std::string target = trim(fineKey).empty() ? coarseKey + " fine" : trim(fineKey);
    if (def_.channels.count(target)) target = uniqueName(target, channelKeys());
    checkpoint("Add fine channel for " + coarseKey);
    Channel fine;
    fine.key = target;
    fine.fineOf = coarseKey;
    fine.attribute = it->second.attribute;
    fine.functions = it->second.functions;
    def_.channels[target] = fine;
    Channel& coarse = def_.channels[coarseKey];
    coarse.fineChannelAliases.push_back(target);
    coarse.resolutionBits = 8 * (1 + static_cast<int>(coarse.fineChannelAliases.size()));
    if (insertIntoModes) {
        for (auto& mode : def_.modes) {
            for (std::size_t i = 0; i < mode.channels.size(); ++i) {
                if (mode.channels[i] && *mode.channels[i] == coarseKey &&
                    !std::any_of(mode.channels.begin(), mode.channels.end(),
                                 [&target](const std::optional<std::string>& s) {
                                     return s && *s == target;
                                 })) {
                    mode.channels.insert(mode.channels.begin() + static_cast<std::ptrdiff_t>(i + 1),
                                         target);
                    break;
                }
            }
        }
    }
    return target;
}
std::vector<std::string> FixtureEditor::channelKeys() const {
    std::vector<std::string> out;
    for (const auto& [k, ch] : def_.channels) {
        (void)ch;
        out.push_back(k);
    }
    return out;
}
std::vector<std::string> FixtureEditor::searchChannels(const std::string& query) const {
    std::vector<std::string> out;
    for (const auto& [k, ch] : def_.channels)
        if (containsCi(k, query) || containsCi(ch.attribute, query) ||
            containsCi(ch.primaryFunctionType(), query) || containsCi(ch.comment, query))
            out.push_back(k);
    return out;
}
std::vector<std::string> FixtureEditor::channelsByAttribute(const std::string& attribute) const {
    std::vector<std::string> out;
    for (const auto& [k, ch] : def_.channels)
        if (ch.attribute == attribute) out.push_back(k);
    return out;
}
std::size_t FixtureEditor::channelUsageCount(const std::string& key) const {
    std::size_t n = 0;
    for (const auto& mode : def_.modes)
        for (const auto& slot : mode.channels)
            if (slot && *slot == key) ++n;
    return n;
}
std::vector<std::string> FixtureEditor::unusedChannels() const {
    std::vector<std::string> out;
    for (const auto& k : channelKeys())
        if (channelUsageCount(k) == 0) out.push_back(k);
    return out;
}

// --------------------------------------------------------------------- modes
namespace {
bool modeNameTaken(const FixtureDefinition& def, const std::string& name,
                   const std::string& shortName, std::size_t except, std::string* error) {
    for (std::size_t i = 0; i < def.modes.size(); ++i) {
        if (i == except) continue;
        if (def.modes[i].name == name) {
            if (error) *error = "mode '" + name + "' already exists";
            return true;
        }
        if (!shortName.empty() && def.modes[i].shortName == shortName) {
            if (error) *error = "mode short name '" + shortName + "' already exists";
            return true;
        }
    }
    return false;
}
} // namespace
bool FixtureEditor::addMode(Mode mode, std::string* error) {
    mode.name = trim(mode.name);
    mode.shortName = trim(mode.shortName);
    if (mode.name.empty()) return fail(error, "mode name must not be empty");
    if (modeNameTaken(def_, mode.name, mode.shortName, def_.modes.size(), error)) return false;
    checkpoint("Add mode " + mode.name);
    def_.modes.push_back(std::move(mode));
    return true;
}
std::optional<std::size_t> FixtureEditor::duplicateMode(std::size_t index,
                                                        const std::string& newName) {
    if (index >= def_.modes.size()) return std::nullopt;
    std::vector<std::string> names;
    for (const auto& m : def_.modes) names.push_back(m.name);
    Mode copy = def_.modes[index];
    copy.name = trim(newName).empty() ? uniqueName(copy.name + " copy", names) : trim(newName);
    if (std::find(names.begin(), names.end(), copy.name) != names.end()) return std::nullopt;
    copy.shortName.clear(); // short names must stay unique
    checkpoint("Duplicate mode " + def_.modes[index].name);
    def_.modes.insert(def_.modes.begin() + static_cast<std::ptrdiff_t>(index + 1), std::move(copy));
    return index + 1;
}
bool FixtureEditor::renameMode(std::size_t index, const std::string& name,
                               const std::string& shortName, std::string* error) {
    if (index >= def_.modes.size()) return fail(error, "mode index out of range");
    if (trim(name).empty()) return fail(error, "mode name must not be empty");
    if (modeNameTaken(def_, trim(name), trim(shortName), index, error)) return false;
    checkpoint("Rename mode");
    def_.modes[index].name = trim(name);
    def_.modes[index].shortName = trim(shortName);
    return true;
}
bool FixtureEditor::removeMode(std::size_t index) {
    if (index >= def_.modes.size()) return false;
    checkpoint("Remove mode " + def_.modes[index].name);
    def_.modes.erase(def_.modes.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}
bool FixtureEditor::moveMode(std::size_t from, std::size_t to) {
    if (from >= def_.modes.size() || to >= def_.modes.size()) return false;
    if (from == to) return true;
    checkpoint("Move mode");
    Mode m = def_.modes[from];
    def_.modes.erase(def_.modes.begin() + static_cast<std::ptrdiff_t>(from));
    def_.modes.insert(def_.modes.begin() + static_cast<std::ptrdiff_t>(to), std::move(m));
    return true;
}
bool FixtureEditor::updateMode(std::size_t index, Mode mode, std::string* error) {
    if (index >= def_.modes.size()) return fail(error, "mode index out of range");
    mode.name = trim(mode.name);
    mode.shortName = trim(mode.shortName);
    if (mode.name.empty()) return fail(error, "mode name must not be empty");
    if (modeNameTaken(def_, mode.name, mode.shortName, index, error)) return false;
    checkpoint("Edit mode " + mode.name);
    def_.modes[index] = std::move(mode);
    return true;
}

// --------------------------------------------------------------- sub-editors
std::optional<ChannelFunctionEditor> FixtureEditor::channelFunctionEditor(
    const std::string& key) const {
    const auto it = def_.channels.find(key);
    if (it == def_.channels.end()) return std::nullopt;
    return ChannelFunctionEditor(it->second);
}
bool FixtureEditor::commitChannelFunctionEditor(const std::string& key,
                                                const ChannelFunctionEditor& editor,
                                                std::string* error) {
    if (!def_.channels.count(key)) return fail(error, "unknown channel '" + key + "'");
    Channel updated = def_.channels[key];
    updated.functions = editor.functions();
    updated.attribute = deriveAttribute(updated);
    checkpoint("Edit functions of " + key);
    def_.channels[key] = std::move(updated);
    return true;
}
std::optional<ModeEditor> FixtureEditor::modeEditor(std::size_t index) const {
    if (index >= def_.modes.size()) return std::nullopt;
    ModeEditor ed(def_.modes[index]);
    ed.setKnownChannels(def_.channels);
    return ed;
}
bool FixtureEditor::commitModeEditor(std::size_t index, const ModeEditor& editor,
                                     std::string* error) {
    return updateMode(index, editor.mode(), error);
}

// ----------------------------------------------------------------- selection
void FixtureEditor::select(const std::string& key, bool on) {
    if (!def_.channels.count(key)) return;
    if (on) selection_.insert(key);
    else selection_.erase(key);
}
void FixtureEditor::selectAll(const std::string& query) {
    for (const auto& k : searchChannels(query)) selection_.insert(k);
}
void FixtureEditor::clearSelection() { selection_.clear(); }
std::size_t FixtureEditor::batchSetInvert(bool invert) {
    std::size_t n = 0;
    for (const auto& k : selection_)
        if (def_.channels.count(k)) ++n;
    if (n == 0) return 0;
    checkpoint(std::string(invert ? "Invert " : "Un-invert ") + std::to_string(n) + " channels");
    for (const auto& k : selection_)
        if (def_.channels.count(k)) def_.channels[k].invert = invert;
    return n;
}
std::size_t FixtureEditor::batchSetDefault(std::optional<int> value) {
    if (value && (*value < 0 || *value > 255)) return 0;
    std::size_t n = 0;
    for (const auto& k : selection_)
        if (def_.channels.count(k)) ++n;
    if (n == 0) return 0;
    checkpoint("Set default on " + std::to_string(n) + " channels");
    for (const auto& k : selection_)
        if (def_.channels.count(k)) def_.channels[k].defaultValue = value;
    return n;
}
std::size_t FixtureEditor::batchRemove(RemoveChannelPolicy policy) {
    std::set<std::string> doomed;
    for (const auto& k : selection_)
        if (def_.channels.count(k)) doomed.insert(k);
    // Coarse channels take their fine channels along.
    for (const auto& [k, ch] : def_.channels)
        if (doomed.count(ch.fineOf)) doomed.insert(k);
    if (doomed.empty()) return 0;
    checkpoint("Remove " + std::to_string(doomed.size()) + " channels");
    eraseFromModes(def_, doomed, policy);
    for (const auto& k : doomed) def_.channels.erase(k);
    selection_.clear();
    return doomed.size();
}
std::vector<std::string> FixtureEditor::batchDuplicate() {
    std::vector<std::string> created;
    const std::vector<std::string> keys(selection_.begin(), selection_.end());
    if (keys.empty()) return created;
    checkpoint("Duplicate " + std::to_string(keys.size()) + " channels");
    for (const auto& k : keys) {
        const auto it = def_.channels.find(k);
        if (it == def_.channels.end()) continue;
        const std::string target = uniqueName(k, channelKeys());
        Channel copy = it->second;
        copy.key = target;
        copy.fineChannelAliases.clear();
        copy.fineOf.clear();
        copy.resolutionBits = 8;
        copy.pixelKey = std::nullopt;
        def_.channels[target] = std::move(copy);
        created.push_back(target);
    }
    selection_.clear();
    selection_.insert(created.begin(), created.end());
    return created;
}

// ---------------------------------------------------------------- validation
Issues FixtureEditor::validate() const {
    Issues out;
    const auto add = [&out](Severity sev, std::string code, std::string p, std::string msg) {
        out.push_back({sev, std::move(code), std::move(p), std::move(msg)});
    };
    if (trim(def_.manufacturer).empty())
        add(Severity::Error, "fixture.manufacturer.empty", "manufacturer",
            "manufacturer is empty");
    if (trim(def_.model).empty())
        add(Severity::Error, "fixture.model.empty", "model", "model is empty");
    if (def_.categories.empty())
        add(Severity::Warning, "fixture.categories.empty", "categories",
            "no categories (fixture will be hard to find in the library)");
    {
        std::string err;
        if (!physicalOk(def_.physical, &err))
            add(Severity::Error, "fixture.physical.invalid", "physical", err);
    }
    if (def_.channels.empty())
        add(Severity::Error, "fixture.channels.empty", "channels", "fixture has no channels");
    if (def_.modes.empty())
        add(Severity::Error, "fixture.modes.empty", "modes", "fixture has no modes");

    for (const auto& [key, ch] : def_.channels) {
        const std::string p = "channels[" + key + "]";
        if (ch.key != key)
            add(Severity::Error, "channel.key.mismatch", p,
                "channel key field '" + ch.key + "' differs from its map key");
        for (const auto v : {ch.defaultValue, ch.highlightValue})
            if (v && (*v < 0 || *v > 255))
                add(Severity::Error, "channel.value.outOfRange", p,
                    "default/highlight value outside 0-255");
        if (ch.resolutionBits % 8 != 0 || ch.resolutionBits < 8 || ch.resolutionBits > 32)
            add(Severity::Warning, "channel.resolution.odd", p,
                "resolution " + std::to_string(ch.resolutionBits) + " bits is unusual");
        if (ch.isFine()) {
            const auto coarse = def_.channels.find(ch.fineOf);
            if (coarse == def_.channels.end())
                add(Severity::Error, "channel.fine.orphan", p,
                    "fine channel's coarse channel '" + ch.fineOf + "' does not exist");
            else if (std::find(coarse->second.fineChannelAliases.begin(),
                               coarse->second.fineChannelAliases.end(),
                               key) == coarse->second.fineChannelAliases.end())
                add(Severity::Warning, "channel.fine.unlinked", p,
                    "coarse channel does not list this fine channel as an alias");
        }
        for (const auto& alias : ch.fineChannelAliases) {
            const auto it = def_.channels.find(alias);
            if (it == def_.channels.end())
                add(Severity::Error, "channel.fineAlias.dangling", p,
                    "fine alias '" + alias + "' does not exist");
            else if (it->second.fineOf != key)
                add(Severity::Warning, "channel.fineAlias.mismatch", p,
                    "fine alias '" + alias + "' points back to '" + it->second.fineOf + "'");
        }
        if (!ch.isFine()) {
            auto fnIssues = validateFunctions(ch.functions, p + ".functions");
            out.insert(out.end(), fnIssues.begin(), fnIssues.end());
        }
        if (channelUsageCount(key) == 0)
            add(Severity::Warning, "channel.unused", p, "channel is not used in any mode");
    }

    std::set<std::string> modeNames, shortNames;
    for (std::size_t i = 0; i < def_.modes.size(); ++i) {
        const Mode& mode = def_.modes[i];
        if (!modeNames.insert(mode.name).second)
            add(Severity::Error, "mode.name.duplicate", "modes[" + std::to_string(i) + "]",
                "duplicate mode name '" + mode.name + "'");
        if (!mode.shortName.empty() && !shortNames.insert(mode.shortName).second)
            add(Severity::Error, "mode.shortName.duplicate", "modes[" + std::to_string(i) + "]",
                "duplicate mode short name '" + mode.shortName + "'");
        ModeEditor ed(mode);
        ed.setKnownChannels(def_.channels);
        auto modeIssues = ed.validate();
        out.insert(out.end(), modeIssues.begin(), modeIssues.end());
    }
    return out;
}
std::optional<FixtureDefinition> FixtureEditor::finalize(Issues* issues) const {
    Issues found = validate();
    if (issues) *issues = found;
    if (hasErrors(found)) return std::nullopt;
    FixtureDefinition out = def_;
    for (auto& [k, ch] : out.channels) {
        (void)k;
        if (!ch.isFine()) ch.attribute = deriveAttribute(ch);
    }
    fixtures::deriveOpticsAndEmitters(out);
    return out;
}
std::optional<std::string> FixtureEditor::exportJson(std::string* error) const {
    Issues found;
    const auto def = finalize(&found);
    if (!def) {
        if (error) {
            *error = "fixture is not valid:";
            for (const auto& i : found)
                if (i.isError()) *error += " [" + i.code + "] " + i.message + ";";
        }
        return std::nullopt;
    }
    return fixtures::exportUniversalJson(*def);
}
std::optional<FixtureEditor> FixtureEditor::fromJson(const std::string& text, std::string* error) {
    auto result = fixtures::importUniversalJson(text);
    if (!result.ok()) {
        if (error) {
            *error = "import failed:";
            for (const auto& e : result.errors) *error += " " + e + ";";
        }
        return std::nullopt;
    }
    return FixtureEditor(std::move(*result.fixture));
}
FixtureStats FixtureEditor::stats() const {
    FixtureStats s;
    s.channels = def_.channels.size();
    double coverageSum = 0.0;
    std::size_t coverageCount = 0;
    for (const auto& [k, ch] : def_.channels) {
        (void)k;
        if (ch.isFine()) ++s.fineChannels;
        else {
            ++s.coarseChannels;
            s.functions += ch.functions.size();
            if (!ch.functions.empty()) {
                coverageSum += coverageOf(ch.functions).percent;
                ++coverageCount;
            }
        }
    }
    s.modes = def_.modes.size();
    s.minFootprint = def_.minFootprint();
    s.maxFootprint = def_.maxFootprint();
    s.distinctAttributes = def_.distinctAttributes();
    s.averageFunctionCoveragePercent =
        coverageCount ? coverageSum / static_cast<double>(coverageCount) : 0.0;
    return s;
}
std::vector<std::string> FixtureEditor::diffSummary() const {
    std::vector<std::string> out;
    if (def_.manufacturer != original_.manufacturer)
        out.push_back("manufacturer: '" + original_.manufacturer + "' -> '" + def_.manufacturer + "'");
    if (def_.model != original_.model)
        out.push_back("model: '" + original_.model + "' -> '" + def_.model + "'");
    if (def_.shortName != original_.shortName)
        out.push_back("short name: '" + original_.shortName + "' -> '" + def_.shortName + "'");
    if (def_.categories != original_.categories) out.push_back("categories changed");
    if (def_.comment != original_.comment) out.push_back("comment changed");
    if (def_.links != original_.links) out.push_back("links changed");
    for (const auto& [k, ch] : def_.channels) {
        (void)ch;
        if (!original_.channels.count(k)) out.push_back("channel added: " + k);
    }
    for (const auto& [k, ch] : original_.channels) {
        const auto it = def_.channels.find(k);
        if (it == def_.channels.end()) {
            out.push_back("channel removed: " + k);
            continue;
        }
        const Channel& now = it->second;
        if (now.functions.size() != ch.functions.size() || now.attribute != ch.attribute ||
            now.defaultValue != ch.defaultValue || now.highlightValue != ch.highlightValue ||
            now.invert != ch.invert || now.constant != ch.constant ||
            now.fineChannelAliases != ch.fineChannelAliases || now.fineOf != ch.fineOf)
            out.push_back("channel changed: " + k);
    }
    std::map<std::string, const Mode*> before, after;
    for (const auto& m : original_.modes) before[m.name] = &m;
    for (const auto& m : def_.modes) after[m.name] = &m;
    for (const auto& [name, m] : after) {
        (void)m;
        if (!before.count(name)) out.push_back("mode added: " + name);
    }
    for (const auto& [name, m] : before) {
        const auto it = after.find(name);
        if (it == after.end()) out.push_back("mode removed: " + name);
        else if (it->second->channels != m->channels || it->second->shortName != m->shortName)
            out.push_back("mode changed: " + name + " (footprint " +
                          std::to_string(m->footprint()) + " -> " +
                          std::to_string(it->second->footprint()) + ")");
    }
    return out;
}

// ------------------------------------------------------------ repair & AI
std::vector<std::string> FixtureEditor::autoFix() {
    FixtureDefinition fixed = def_;
    std::vector<std::string> fixes;
    const auto trimmedField = [&fixes](std::string& field, const char* what) {
        const std::string t = trim(field);
        if (t != field) {
            field = t;
            fixes.push_back(std::string("trimmed ") + what);
        }
    };
    trimmedField(fixed.manufacturer, "manufacturer");
    trimmedField(fixed.model, "model");
    trimmedField(fixed.shortName, "short name");
    {
        std::vector<std::string> clean;
        for (const auto& c : fixed.categories) {
            const std::string t = trim(c);
            if (!t.empty() && std::find(clean.begin(), clean.end(), t) == clean.end())
                clean.push_back(t);
        }
        if (clean != fixed.categories) {
            fixed.categories = clean;
            fixes.push_back("cleaned categories");
        }
    }
    for (auto& [key, ch] : fixed.channels) {
        for (auto* v : {&ch.defaultValue, &ch.highlightValue})
            if (*v && (**v < 0 || **v > 255)) {
                *v = std::clamp(**v, 0, 255);
                fixes.push_back("clamped value on " + key);
            }
        if (!ch.isFine()) {
            ChannelFunctionEditor ed(ch);
            for (const auto& f : ed.normalize(false))
                fixes.push_back(key + ": " + f);
            ch.functions = ed.functions();
            const std::string attr = deriveAttribute(ch);
            if (!attr.empty() && attr != ch.attribute) {
                ch.attribute = attr;
                fixes.push_back("recomputed attribute of " + key + " as " + attr);
            }
        }
    }
    for (auto& mode : fixed.modes) {
        ModeEditor ed(mode);
        if (const int n = ed.trimTrailingNulls(); n > 0) {
            mode = ed.mode();
            fixes.push_back("trimmed " + std::to_string(n) + " trailing empty slots in mode " +
                            mode.name);
        }
    }
    if (fixes.empty()) return fixes;
    checkpoint("Auto-fix (" + std::to_string(fixes.size()) + " fixes)");
    def_ = std::move(fixed);
    fixtures::deriveOpticsAndEmitters(def_);
    return fixes;
}
std::vector<std::string> FixtureEditor::suggestImprovements() const {
    std::vector<std::string> out;
    const auto attrs = def_.distinctAttributes();
    const auto has = [&attrs](const std::string& a) {
        return std::find(attrs.begin(), attrs.end(), a) != attrs.end();
    };
    if (def_.modes.empty()) out.push_back("add at least one mode so the fixture can be patched");
    if (!def_.channels.empty() && !has("Dimmer"))
        out.push_back("no Dimmer channel: intensity control is expected on most fixtures");
    if ((has("Pan") || has("Tilt")) && !has("Shutter"))
        out.push_back("moving fixture without a Shutter channel: add shutter/strobe control");
    for (const auto& [key, ch] : def_.channels) {
        if (ch.isFine()) continue;
        if ((ch.attribute == "Pan" || ch.attribute == "Tilt") && ch.fineChannelAliases.empty())
            out.push_back("add a fine channel for " + key + " for smooth 16-bit movement");
        if (!ch.functions.empty()) {
            const Coverage cov = coverageOf(ch.functions);
            if (!cov.overlaps.empty())
                out.push_back("fix overlapping function ranges on " + key);
            else if (!cov.gaps.empty())
                out.push_back("channel " + key + " has DMX gaps (" +
                              std::to_string(100.0 - cov.percent).substr(0, 4) +
                              "% uncovered): extend ranges or add NoFunction");
        }
        if (channelUsageCount(key) == 0 && !def_.modes.empty())
            out.push_back("channel " + key + " is unused: add it to a mode or remove it");
    }
    if (!def_.physical.weightKg || !def_.physical.powerW)
        out.push_back("add weight/power physical data for rigging and power planning");
    if (def_.categories.empty())
        out.push_back("add categories so the fixture is findable in the library");
    if (def_.links.empty()) out.push_back("add a manual link for operators");
    return out;
}

// ----------------------------------------------------------------- templates
namespace {
FixtureDefinition baseDef(const std::string& manufacturer, const std::string& model,
                          std::vector<std::string> categories) {
    FixtureDefinition def;
    def.manufacturer = manufacturer;
    def.model = model;
    def.categories = std::move(categories);
    def.provenance.source = "LUMEN originals";
    def.provenance.original = true;
    return def;
}
void finishTemplate(FixtureDefinition& def, std::vector<std::string> modeKeys,
                    const std::string& modeName = "Standard") {
    Mode mode;
    mode.name = modeName;
    mode.shortName = std::to_string(modeKeys.size()) + "ch";
    for (const auto& k : modeKeys) mode.channels.push_back(k);
    def.modes.push_back(std::move(mode));
    fixtures::deriveOpticsAndEmitters(def);
}
} // namespace

FixtureEditor FixtureEditor::blank(const std::string& manufacturer, const std::string& model) {
    return FixtureEditor(baseDef(manufacturer, model, {}));
}
FixtureEditor FixtureEditor::dimmer(const std::string& manufacturer, const std::string& model) {
    auto def = baseDef(manufacturer, model, {"Dimmer"});
    def.channels["Dimmer"] = makeChannel("Dimmer", ChannelFunctionEditor::makeIntensity());
    finishTemplate(def, {"Dimmer"}, "1 channel");
    return FixtureEditor(std::move(def));
}
FixtureEditor FixtureEditor::rgbPar(const std::string& manufacturer, const std::string& model,
                                    bool white) {
    auto def = baseDef(manufacturer, model, {"Color Changer"});
    def.channels["Dimmer"] = makeChannel("Dimmer", ChannelFunctionEditor::makeIntensity());
    def.channels["Red"] = makeChannel("Red", ChannelFunctionEditor::makeColor("Red"));
    def.channels["Green"] = makeChannel("Green", ChannelFunctionEditor::makeColor("Green"));
    def.channels["Blue"] = makeChannel("Blue", ChannelFunctionEditor::makeColor("Blue"));
    std::vector<std::string> keys{"Dimmer", "Red", "Green", "Blue"};
    if (white) {
        def.channels["White"] = makeChannel("White", ChannelFunctionEditor::makeColor("White"));
        keys.push_back("White");
    }
    Channel shutter;
    shutter.key = "Shutter";
    shutter.functions = ChannelFunctionEditor::makeShutterSet();
    shutter.attribute = deriveAttribute(shutter);
    def.channels["Shutter"] = shutter;
    keys.push_back("Shutter");
    finishTemplate(def, keys);
    return FixtureEditor(std::move(def));
}
FixtureEditor FixtureEditor::movingHeadSpot(const std::string& manufacturer,
                                            const std::string& model) {
    auto def = baseDef(manufacturer, model, {"Moving Head", "Spot"});
    def.channels["Pan"] = makeChannel("Pan", ChannelFunctionEditor::makePan(540.0));
    def.channels["Tilt"] = makeChannel("Tilt", ChannelFunctionEditor::makeTilt(270.0));
    def.channels["Dimmer"] = makeChannel("Dimmer", ChannelFunctionEditor::makeIntensity());
    Channel shutter;
    shutter.key = "Shutter";
    shutter.functions = ChannelFunctionEditor::makeShutterSet();
    shutter.attribute = deriveAttribute(shutter);
    def.channels["Shutter"] = shutter;
    Channel gobo;
    gobo.key = "Gobo";
    gobo.functions = ChannelFunctionEditor::makeWheelSlots(
        "Gobo", {"Open", "Dots", "Lines", "Star", "Breakup", "Spiral", "Circles", "Frost"});
    gobo.attribute = deriveAttribute(gobo);
    def.channels["Gobo"] = gobo;
    def.channels["Zoom"] = makeChannel("Zoom", ChannelFunctionEditor::makeZoom(8.0, 40.0));
    def.channels["Focus"] = makeChannel("Focus", ChannelFunctionEditor::makeFocus());
    finishTemplate(def, {"Pan", "Tilt", "Dimmer", "Shutter", "Gobo", "Zoom", "Focus"});
    FixtureEditor ed(std::move(def));
    ed.addFineChannel("Pan");
    ed.addFineChannel("Tilt");
    ed.renameMode(0, "Standard", "9ch");
    ed.markSaved(); // template opens clean
    return ed;
}
FixtureEditor FixtureEditor::strobe(const std::string& manufacturer, const std::string& model) {
    auto def = baseDef(manufacturer, model, {"Strobe"});
    def.channels["Dimmer"] = makeChannel("Dimmer", ChannelFunctionEditor::makeIntensity());
    def.channels["Strobe"] =
        makeChannel("Strobe", ChannelFunctionEditor::makeStrobeSpeed(25.0));
    finishTemplate(def, {"Dimmer", "Strobe"}, "2 channel");
    return FixtureEditor(std::move(def));
}
std::optional<Channel> FixtureEditor::channelPreset(const std::string& name) {
    const std::string n = lowerAscii(trim(name));
    using CFE = ChannelFunctionEditor;
    if (n == "dimmer") return makeChannel("Dimmer", CFE::makeIntensity());
    if (n == "pan") return makeChannel("Pan", CFE::makePan());
    if (n == "tilt") return makeChannel("Tilt", CFE::makeTilt());
    if (n == "red") return makeChannel("Red", CFE::makeColor("Red"));
    if (n == "green") return makeChannel("Green", CFE::makeColor("Green"));
    if (n == "blue") return makeChannel("Blue", CFE::makeColor("Blue"));
    if (n == "white") return makeChannel("White", CFE::makeColor("White"));
    if (n == "amber") return makeChannel("Amber", CFE::makeColor("Amber"));
    if (n == "uv") return makeChannel("UV", CFE::makeColor("UV"));
    if (n == "strobe") return makeChannel("Strobe", CFE::makeStrobeSpeed());
    if (n == "zoom") return makeChannel("Zoom", CFE::makeZoom());
    if (n == "focus") return makeChannel("Focus", CFE::makeFocus());
    if (n == "shutter" || n == "gobo" || n == "color-wheel" || n == "iris" || n == "frost" ||
        n == "prism") {
        Channel ch;
        if (n == "shutter") {
            ch.key = "Shutter";
            ch.functions = CFE::makeShutterSet();
        } else if (n == "gobo") {
            ch.key = "Gobo";
            ch.functions = CFE::makeWheelSlots(
                "Gobo", {"Open", "Dots", "Lines", "Star", "Breakup", "Spiral", "Circles", "Frost"});
        } else if (n == "color-wheel") {
            ch.key = "Color Wheel";
            ch.functions = CFE::makeWheelSlots(
                "Color", {"Open", "Red", "Orange", "Yellow", "Green", "Cyan", "Blue", "Magenta"});
        } else {
            ch.key = n == "iris" ? "Iris" : n == "frost" ? "Frost" : "Prism";
            ChannelFunction fn;
            fn.type = ch.key;
            fn.dmxRange = {0, 255};
            ch.functions = {fn};
        }
        ch.attribute = deriveAttribute(ch);
        return ch;
    }
    return std::nullopt;
}

} // namespace lumen::fix2

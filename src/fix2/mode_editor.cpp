#include "lumen/fix2/mode_editor.hpp"

#include <algorithm>
#include <map>

namespace lumen::fix2 {

ModeEditor::ModeEditor(Mode mode) : mode_(std::move(mode)) {}
ModeEditor::ModeEditor(Mode mode, std::vector<std::string> knownChannelKeys)
    : mode_(std::move(mode)) {
    setKnownChannelKeys(std::move(knownChannelKeys));
}
void ModeEditor::setKnownChannels(const std::map<std::string, Channel>& channels) {
    knownChannels_ = channels;
    known_.clear();
    for (const auto& [key, ch] : channels) {
        (void)ch;
        known_.insert(key);
    }
    hasKnown_ = true;
}
void ModeEditor::setKnownChannelKeys(std::vector<std::string> keys) {
    known_.insert(keys.begin(), keys.end());
    hasKnown_ = true;
}
void ModeEditor::checkpoint(const std::string& label) {
    undo_.push_back(mode_);
    if (undo_.size() > kMaxUndo) undo_.erase(undo_.begin());
    redo_.clear();
    lastLabel_ = label;
    dirty_ = true;
}
bool ModeEditor::apply(const std::string& label, const std::function<void(Mode&)>& fn) {
    if (!fn) return false;
    checkpoint(label);
    fn(mode_);
    return true;
}
bool ModeEditor::rename(const std::string& name, const std::string& shortName, std::string* error) {
    if (trim(name).empty()) {
        if (error) *error = "mode name must not be empty";
        return false;
    }
    checkpoint("Rename mode");
    mode_.name = trim(name);
    mode_.shortName = trim(shortName);
    return true;
}
bool ModeEditor::appendSlot(std::optional<std::string> key) {
    return insertSlot(mode_.channels.size(), std::move(key));
}
bool ModeEditor::insertSlot(std::size_t pos, std::optional<std::string> key) {
    if (pos > mode_.channels.size()) return false;
    checkpoint("Insert slot");
    mode_.channels.insert(mode_.channels.begin() + static_cast<std::ptrdiff_t>(pos),
                          std::move(key));
    return true;
}
bool ModeEditor::insertSlots(std::size_t pos,
                             const std::vector<std::optional<std::string>>& keys) {
    if (pos > mode_.channels.size() || keys.empty()) return false;
    checkpoint("Insert " + std::to_string(keys.size()) + " slots");
    mode_.channels.insert(mode_.channels.begin() + static_cast<std::ptrdiff_t>(pos), keys.begin(),
                          keys.end());
    return true;
}
bool ModeEditor::setSlot(std::size_t pos, std::optional<std::string> key) {
    if (pos >= mode_.channels.size()) return false;
    checkpoint("Set slot " + std::to_string(pos + 1));
    mode_.channels[pos] = std::move(key);
    return true;
}
bool ModeEditor::removeSlot(std::size_t pos) {
    if (pos >= mode_.channels.size()) return false;
    checkpoint("Remove slot " + std::to_string(pos + 1));
    mode_.channels.erase(mode_.channels.begin() + static_cast<std::ptrdiff_t>(pos));
    return true;
}
bool ModeEditor::removeSlots(std::vector<std::size_t> positions) {
    std::sort(positions.begin(), positions.end());
    positions.erase(std::unique(positions.begin(), positions.end()), positions.end());
    positions.erase(std::remove_if(positions.begin(), positions.end(),
                                   [this](std::size_t p) { return p >= mode_.channels.size(); }),
                    positions.end());
    if (positions.empty()) return false;
    checkpoint("Remove " + std::to_string(positions.size()) + " slots");
    for (auto it = positions.rbegin(); it != positions.rend(); ++it)
        mode_.channels.erase(mode_.channels.begin() + static_cast<std::ptrdiff_t>(*it));
    return true;
}
bool ModeEditor::duplicateSlot(std::size_t pos) {
    if (pos >= mode_.channels.size()) return false;
    checkpoint("Duplicate slot " + std::to_string(pos + 1));
    mode_.channels.insert(mode_.channels.begin() + static_cast<std::ptrdiff_t>(pos + 1),
                          mode_.channels[pos]);
    return true;
}
bool ModeEditor::moveSlot(std::size_t from, std::size_t to) {
    const std::size_t n = mode_.channels.size();
    if (from >= n || to >= n) return false;
    if (from == to) return true;
    checkpoint("Move slot");
    auto v = mode_.channels[from];
    mode_.channels.erase(mode_.channels.begin() + static_cast<std::ptrdiff_t>(from));
    mode_.channels.insert(mode_.channels.begin() + static_cast<std::ptrdiff_t>(to), std::move(v));
    return true;
}
bool ModeEditor::swapSlots(std::size_t a, std::size_t b) {
    if (a >= mode_.channels.size() || b >= mode_.channels.size()) return false;
    if (a == b) return true;
    checkpoint("Swap slots");
    std::swap(mode_.channels[a], mode_.channels[b]);
    return true;
}
void ModeEditor::clearSlots() {
    if (mode_.channels.empty()) return;
    checkpoint("Clear slots");
    mode_.channels.clear();
}
int ModeEditor::trimTrailingNulls() {
    std::size_t n = mode_.channels.size();
    while (n > 0 && !mode_.channels[n - 1]) --n;
    const int removed = static_cast<int>(mode_.channels.size() - n);
    if (removed == 0) return 0;
    checkpoint("Trim trailing empty slots");
    mode_.channels.resize(n);
    return removed;
}
int ModeEditor::compactNulls() {
    const auto before = mode_.channels.size();
    std::vector<std::optional<std::string>> kept;
    for (const auto& c : mode_.channels)
        if (c) kept.push_back(c);
    if (kept.size() == before) return 0;
    checkpoint("Compact empty slots");
    mode_.channels = std::move(kept);
    return static_cast<int>(before - mode_.channels.size());
}
std::vector<std::string> ModeEditor::usedKeys() const {
    std::vector<std::string> out;
    for (const auto& c : mode_.channels)
        if (c) out.push_back(*c);
    return out;
}
std::vector<std::string> ModeEditor::duplicateKeys() const {
    std::map<std::string, int> counts;
    for (const auto& k : usedKeys()) ++counts[k];
    std::vector<std::string> out;
    for (const auto& [k, n] : counts)
        if (n > 1) out.push_back(k);
    return out;
}
std::vector<std::string> ModeEditor::unknownKeys() const {
    std::vector<std::string> out;
    if (!hasKnown_) return out;
    for (const auto& k : usedKeys())
        if (!known_.count(k) &&
            std::find(out.begin(), out.end(), k) == out.end())
            out.push_back(k);
    return out;
}
std::vector<std::size_t> ModeEditor::emptySlots() const {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < mode_.channels.size(); ++i)
        if (!mode_.channels[i]) out.push_back(i);
    return out;
}
std::optional<std::size_t> ModeEditor::indexOf(const std::string& key) const {
    for (std::size_t i = 0; i < mode_.channels.size(); ++i)
        if (mode_.channels[i] && *mode_.channels[i] == key) return i;
    return std::nullopt;
}
std::vector<std::size_t> ModeEditor::indicesOf(const std::string& key) const {
    std::vector<std::size_t> out;
    for (std::size_t i = 0; i < mode_.channels.size(); ++i)
        if (mode_.channels[i] && *mode_.channels[i] == key) out.push_back(i);
    return out;
}
Issues ModeEditor::validate(bool allowDuplicates) const {
    Issues out;
    const std::string path = "modes[" + mode_.name + "]";
    const auto add = [&out](Severity sev, std::string code, std::string p, std::string msg) {
        out.push_back({sev, std::move(code), std::move(p), std::move(msg)});
    };
    if (trim(mode_.name).empty())
        add(Severity::Error, "mode.name.empty", path, "mode name is empty");
    if (mode_.channels.empty())
        add(Severity::Error, "mode.empty", path, "mode has no channels");
    if (mode_.footprint() > 512)
        add(Severity::Error, "mode.footprint.tooLarge", path,
            "footprint " + std::to_string(mode_.footprint()) + " exceeds one universe (512)");
    for (std::size_t i = 0; i < mode_.channels.size(); ++i) {
        const std::string p = path + ".slots[" + std::to_string(i) + "]";
        const auto& slot = mode_.channels[i];
        if (!slot) {
            add(Severity::Warning, "mode.slot.empty", p, "empty/unused slot");
            continue;
        }
        if (trim(*slot).empty())
            add(Severity::Error, "mode.slot.blankKey", p, "slot channel key is blank");
        else if (hasKnown_ && !known_.count(*slot))
            add(Severity::Error, "mode.slot.unknownChannel", p,
                "slot references unknown channel '" + *slot + "'");
        // Fine channel should directly follow its coarse channel.
        const auto it = knownChannels_.find(*slot);
        if (it != knownChannels_.end() && it->second.isFine()) {
            const bool afterCoarse =
                i > 0 && mode_.channels[i - 1] && *mode_.channels[i - 1] == it->second.fineOf;
            if (!afterCoarse)
                add(Severity::Warning, "mode.fine.notAdjacent", p,
                    "fine channel '" + *slot + "' does not directly follow '" +
                        it->second.fineOf + "'");
        }
    }
    if (!allowDuplicates)
        for (const auto& k : duplicateKeys())
            add(Severity::Error, "mode.slot.duplicate", path,
                "channel '" + k + "' appears more than once in this mode");
    return out;
}
std::optional<PatchPreview> ModeEditor::patchPreview(int universe, int startAddress) const {
    if (universe < 1 || startAddress < 1 || startAddress > 512) return std::nullopt;
    PatchPreview pv;
    pv.startUniverse = universe;
    pv.startAddress = startAddress;
    pv.endUniverse = universe;
    int u = universe, addr = startAddress;
    for (std::size_t i = 0; i < mode_.channels.size(); ++i) {
        pv.slots.push_back({i, mode_.channels[i], u, addr});
        pv.endUniverse = u;
        pv.endAddress = addr;
        if (++addr > 512) {
            addr = 1;
            ++u;
        }
    }
    pv.universesSpanned = mode_.channels.empty() ? 0 : pv.endUniverse - universe + 1;
    pv.fitsOneUniverse = pv.universesSpanned <= 1;
    return pv;
}
ModeDiff ModeEditor::compare(const Mode& other) const {
    ModeDiff d;
    d.footprintDelta = other.footprint() - mode_.footprint();
    d.identical = mode_.channels == other.channels;
    while (d.commonPrefix < mode_.channels.size() && d.commonPrefix < other.channels.size() &&
           mode_.channels[d.commonPrefix] == other.channels[d.commonPrefix])
        ++d.commonPrefix;
    const auto counts = [](const Mode& m) {
        std::map<std::string, int> c;
        for (const auto& s : m.channels)
            if (s) ++c[*s];
        return c;
    };
    const auto mine = counts(mode_), theirs = counts(other);
    for (const auto& [k, n] : theirs) {
        const int have = mine.count(k) ? mine.at(k) : 0;
        for (int i = have; i < n; ++i) d.added.push_back(k);
    }
    for (const auto& [k, n] : mine) {
        const int have = theirs.count(k) ? theirs.at(k) : 0;
        for (int i = have; i < n; ++i) d.removed.push_back(k);
    }
    const auto firstIndex = [](const Mode& m, const std::string& k) {
        for (std::size_t i = 0; i < m.channels.size(); ++i)
            if (m.channels[i] && *m.channels[i] == k) return static_cast<int>(i);
        return -1;
    };
    for (const auto& [k, n] : mine) {
        (void)n;
        if (!theirs.count(k)) continue;
        const int from = firstIndex(mode_, k), to = firstIndex(other, k);
        if (from != to) d.moved.push_back({k, {from, to}});
    }
    return d;
}
bool ModeEditor::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(mode_);
    mode_ = undo_.back();
    undo_.pop_back();
    dirty_ = true;
    return true;
}
bool ModeEditor::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(mode_);
    mode_ = redo_.back();
    redo_.pop_back();
    dirty_ = true;
    return true;
}

// ------------------------------------------------------------- generators
int attributeRank(const std::string& attribute) {
    static const std::vector<std::string> order = {
        "Dimmer",      "Shutter",     "StrobeRate",  "ColorAdd_R",  "ColorAdd_G",
        "ColorAdd_B",  "ColorAdd_W",  "ColorAdd_A",  "ColorAdd_UV", "ColorWheel",
        "ColorTemp",   "CTO",         "Pan",         "PanRotate",   "Tilt",
        "TiltRotate",  "PanTiltSpeed","Gobo",        "GoboRot",     "AnimationWheel",
        "Prism",       "PrismRot",    "Iris",        "Frost",       "Zoom",
        "BeamAngle",   "Focus",       "Effect",      "EffectSpeed", "Fog",
        "Speed",       "Rotation",
    };
    for (std::size_t i = 0; i < order.size(); ++i)
        if (order[i] == attribute) return static_cast<int>(i);
    if (attribute.rfind("ColorAdd_", 0) == 0) return 9;
    if (attribute.rfind("ColorSub_", 0) == 0) return 10;
    if (attribute.rfind("Wheel_", 0) == 0) return 20;
    return 100; // Generic_/Control/unknown last
}
Mode modeFromChannels(const std::string& name, const std::string& shortName,
                      const std::vector<std::string>& keys) {
    Mode m;
    m.name = name;
    m.shortName = shortName;
    for (const auto& k : keys) m.channels.push_back(k);
    return m;
}
Mode coarseOnlyMode(const FixtureDefinition& def, const Mode& src, const std::string& name) {
    Mode m;
    m.name = name.empty() ? src.name + " (basic)" : name;
    m.shortName = src.shortName;
    for (const auto& slot : src.channels) {
        if (!slot) {
            m.channels.push_back(std::nullopt);
            continue;
        }
        const Channel* ch = def.channel(*slot);
        if (ch && ch->isFine()) continue;
        m.channels.push_back(slot);
    }
    while (!m.channels.empty() && !m.channels.back()) m.channels.pop_back();
    return m;
}
Mode canonicalOrderMode(const FixtureDefinition& def, const Mode& src, const std::string& name) {
    Mode m;
    m.name = name.empty() ? src.name : name;
    m.shortName = src.shortName;
    std::vector<std::optional<std::string>> slots = src.channels;
    const auto rank = [&def](const std::optional<std::string>& slot) {
        if (!slot) return 1000;
        const Channel* ch = def.channel(*slot);
        if (!ch) return 999;
        // A fine channel sorts with its coarse channel, just after it.
        if (ch->isFine()) {
            const Channel* coarse = def.channel(ch->fineOf);
            return (coarse ? attributeRank(coarse->attribute) : 998) * 2 + 1;
        }
        return attributeRank(ch->attribute) * 2;
    };
    std::stable_sort(slots.begin(), slots.end(),
                     [&rank](const auto& a, const auto& b) { return rank(a) < rank(b); });
    while (!slots.empty() && !slots.back()) slots.pop_back();
    m.channels = std::move(slots);
    return m;
}
Mode modeWithoutAttributes(const FixtureDefinition& def, const Mode& src,
                           const std::set<std::string>& attributes, const std::string& name) {
    Mode m;
    m.name = name.empty() ? src.name : name;
    m.shortName = src.shortName;
    for (const auto& slot : src.channels) {
        if (slot) {
            const Channel* ch = def.channel(*slot);
            const Channel* base = ch && ch->isFine() ? def.channel(ch->fineOf) : ch;
            if (base && attributes.count(base->attribute)) continue;
        }
        m.channels.push_back(slot);
    }
    while (!m.channels.empty() && !m.channels.back()) m.channels.pop_back();
    return m;
}

} // namespace lumen::fix2

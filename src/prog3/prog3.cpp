// LUMEN prog3 — see include/lumen/prog3/prog3.hpp. Demo/virtual only.
#include "lumen/prog3/prog3.hpp"

#include <iterator>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <functional>
#include <limits>
#include <numeric>
#include <utility>

namespace lumen::prog3 {
namespace {

std::string lowerTrim(std::string s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    s = s.substr(b, e - b);
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}
bool finite(double v) { return std::isfinite(v); }
double clampRange(double v, double lo, double hi) {
    if (!finite(v)) return lo;
    return std::min(hi, std::max(lo, v));
}
std::vector<std::string> sanitizeAttrs(const std::vector<std::string>& in) {
    std::vector<std::string> out;
    for (const auto& a : in) {
        std::string n = prog2::normalizeAttr(a);
        if (!n.empty() && std::find(out.begin(), out.end(), n) == out.end())
            out.push_back(n);
    }
    return out;
}
void pruneEmpty(EntryMap& m) {
    for (auto it = m.begin(); it != m.end();)
        it = it->second.empty() ? m.erase(it) : std::next(it);
}
void pruneEmptyValues(ValueMap& m) {
    for (auto it = m.begin(); it != m.end();)
        it = it->second.empty() ? m.erase(it) : std::next(it);
}
// Set one entry in a state copy, preserving timing unless overridden.
void setEntry(EntryMap& entries, FixtureId id, const std::string& attr, double value,
              std::optional<double> fade = std::nullopt,
              std::optional<double> delay = std::nullopt) {
    auto& e = entries[id][attr];
    e.value = prog2::clamp01(value);
    if (fade) e.fade = prog2::clampTime(*fade);
    if (delay) e.delay = prog2::clampTime(*delay);
    e.active = true;
}
// Run a mutation over the desk's active programmer as one undo step.
// fn receives the mutable entry map, selection ids and the report.
EditReport editActive(prog2::ProgrammerDesk& desk,
                      const std::function<void(EntryMap&, const std::vector<FixtureId>&,
                                               EditReport&)>& fn) {
    EditReport report;
    report.blind = desk.blind();
    prog2::Programmer& prog = desk.activeProgrammer();
    prog2::ProgrammerState state = prog.state();
    fn(state.entries, state.selection.ids(), report);
    pruneEmpty(state.entries);
    if (report.applied > 0) prog.restore(std::move(state));
    return report;
}
std::optional<double> entryValue(const EntryMap& entries, FixtureId id,
                                 const std::string& attr) {
    auto fi = entries.find(id);
    if (fi == entries.end()) return std::nullopt;
    auto ai = fi->second.find(attr);
    if (ai == fi->second.end()) return std::nullopt;
    return ai->second.value;
}
std::size_t countValues(const ValueMap& m) {
    std::size_t n = 0;
    for (const auto& [id, attrs] : m) { (void)id; n += attrs.size(); }
    return n;
}

} // namespace

// ---------------------------------------------------------- attribute groups
AttributeGroupRegistry AttributeGroupRegistry::makeDefault() {
    AttributeGroupRegistry reg;
    auto add = [&reg](const char* name, prog2::FeatureGroup f, int order,
                      std::vector<std::string> attrs) {
        AttributeGroup g;
        g.name = name; g.feature = f; g.order = order;
        g.attributes = std::move(attrs); g.builtin = true;
        reg.add(std::move(g));
    };
    add("Dimmer", prog2::FeatureGroup::Dimmer, 0, {"dimmer", "shutter", "strobe"});
    add("Position", prog2::FeatureGroup::Position, 1,
        {"pan", "tilt", "pan_fine", "tilt_fine"});
    add("Color", prog2::FeatureGroup::Color, 2,
        {"red", "green", "blue", "white", "amber", "cyan", "magenta",
         "yellow", "uv", "lime", "cto", "ctb", "hue", "saturation", "color_wheel"});
    add("Beam", prog2::FeatureGroup::Beam, 3,
        {"gobo", "gobo_rotation", "prism", "prism_rotation", "iris", "frost",
         "animation"});
    add("Focus", prog2::FeatureGroup::Focus, 4, {"zoom", "focus", "edge"});
    add("Control", prog2::FeatureGroup::Control, 5,
        {"speed", "effect", "macro", "reset", "lamp", "fan", "mode"});
    return reg;
}
bool AttributeGroupRegistry::add(AttributeGroup group, bool replace) {
    group.name = trim(group.name);
    group.attributes = sanitizeAttrs(group.attributes);
    if (group.name.empty() || group.attributes.empty()) return false;
    for (auto& g : groups_) {
        if (lowerTrim(g.name) == lowerTrim(group.name)) {
            if (!replace) return false;
            group.builtin = g.builtin;  // replacement keeps protection
            g = std::move(group);
            return true;
        }
    }
    groups_.push_back(std::move(group));
    return true;
}
bool AttributeGroupRegistry::remove(const std::string& name, bool force) {
    for (auto it = groups_.begin(); it != groups_.end(); ++it) {
        if (lowerTrim(it->name) == lowerTrim(name)) {
            if (it->builtin && !force) return false;
            groups_.erase(it);
            return true;
        }
    }
    return false;
}
bool AttributeGroupRegistry::rename(const std::string& name, std::string newName) {
    newName = trim(newName);
    if (newName.empty() || (find(newName) && lowerTrim(newName) != lowerTrim(name)))
        return false;
    for (auto& g : groups_)
        if (lowerTrim(g.name) == lowerTrim(name)) { g.name = newName; return true; }
    return false;
}
bool AttributeGroupRegistry::addAttribute(const std::string& group,
                                          const std::string& attr) {
    const std::string a = prog2::normalizeAttr(attr);
    if (a.empty()) return false;
    for (auto& g : groups_) {
        if (lowerTrim(g.name) == lowerTrim(group)) {
            if (std::find(g.attributes.begin(), g.attributes.end(), a) !=
                g.attributes.end())
                return false;
            g.attributes.push_back(a);
            return true;
        }
    }
    return false;
}
bool AttributeGroupRegistry::removeAttribute(const std::string& group,
                                             const std::string& attr) {
    const std::string a = prog2::normalizeAttr(attr);
    for (auto& g : groups_) {
        if (lowerTrim(g.name) == lowerTrim(group)) {
            auto it = std::find(g.attributes.begin(), g.attributes.end(), a);
            if (it == g.attributes.end() || g.attributes.size() == 1) return false;
            g.attributes.erase(it);
            return true;
        }
    }
    return false;
}
const AttributeGroup* AttributeGroupRegistry::find(const std::string& name) const {
    for (const auto& g : groups_)
        if (lowerTrim(g.name) == lowerTrim(name)) return &g;
    return nullptr;
}
std::vector<AttributeGroup> AttributeGroupRegistry::list() const {
    std::vector<AttributeGroup> out = groups_;
    std::sort(out.begin(), out.end(), [](const AttributeGroup& a,
                                         const AttributeGroup& b) {
        if (a.order != b.order) return a.order < b.order;
        return lowerTrim(a.name) < lowerTrim(b.name);
    });
    return out;
}
std::vector<AttributeGroup> AttributeGroupRegistry::search(
    const std::string& needle) const {
    const std::string n = lowerTrim(needle);
    std::vector<AttributeGroup> out;
    for (const auto& g : list()) {
        bool hit = n.empty() || lowerTrim(g.name).find(n) != std::string::npos ||
                   lowerTrim(g.tag).find(n) != std::string::npos;
        if (!hit)
            for (const auto& a : g.attributes)
                if (a.find(n) != std::string::npos) { hit = true; break; }
        if (hit) out.push_back(g);
    }
    return out;
}
std::vector<std::string> AttributeGroupRegistry::groupsForAttribute(
    const std::string& attr) const {
    const std::string a = prog2::normalizeAttr(attr);
    std::vector<std::string> out;
    for (const auto& g : list())
        if (std::find(g.attributes.begin(), g.attributes.end(), a) != g.attributes.end())
            out.push_back(g.name);
    return out;
}
std::set<std::string> AttributeGroupRegistry::attributesOf(
    const std::string& group) const {
    std::set<std::string> out;
    if (const AttributeGroup* g = find(group))
        out.insert(g->attributes.begin(), g->attributes.end());
    return out;
}
void AttributeGroupRegistry::clearUserGroups() {
    std::erase_if(groups_, [](const AttributeGroup& g) { return !g.builtin; });
}
void AttributeGroupRegistry::setGroups(std::vector<AttributeGroup> g) {
    groups_.clear();
    for (auto& group : g) add(std::move(group), true);
}

void GroupActivation::activateOnly(const std::string& group) {
    allActive = false;
    active = {lowerTrim(group)};
}
void GroupActivation::toggle(const std::string& group) {
    const std::string key = lowerTrim(group);
    if (allActive) { allActive = false; active = {key}; return; }
    if (!active.erase(key)) active.insert(key);
}
bool GroupActivation::isActive(const std::string& group) const {
    return allActive || active.count(lowerTrim(group)) > 0;
}
std::set<std::string> activeAttributes(const AttributeGroupRegistry& reg,
                                       const GroupActivation& activation) {
    std::set<std::string> out;
    for (const auto& g : reg.list())
        if (activation.isActive(g.name))
            out.insert(g.attributes.begin(), g.attributes.end());
    return out;
}
ValueMap filterByGroups(const ValueMap& in, const AttributeGroupRegistry& reg,
                        const GroupActivation& activation) {
    if (activation.allActive) return in;
    const std::set<std::string> allowed = activeAttributes(reg, activation);
    ValueMap out;
    for (const auto& [id, attrs] : in)
        for (const auto& [a, v] : attrs)
            if (allowed.count(prog2::normalizeAttr(a))) out[id][a] = v;
    pruneEmptyValues(out);
    return out;
}

// ------------------------------------------------------------- encoder banks
std::string encoderPushName(EncoderPush p) {
    switch (p) {
        case EncoderPush::None: return "none";
        case EncoderPush::ResetDefault: return "reset";
        case EncoderPush::ToggleMinMax: return "toggle_min_max";
        case EncoderPush::ToggleHalf: return "toggle_half";
    }
    return "none";
}
std::optional<EncoderPush> encoderPushFromName(const std::string& name) {
    const std::string n = lowerTrim(name);
    if (n == "none") return EncoderPush::None;
    if (n == "reset") return EncoderPush::ResetDefault;
    if (n == "toggle_min_max") return EncoderPush::ToggleMinMax;
    if (n == "toggle_half") return EncoderPush::ToggleHalf;
    return std::nullopt;
}
double sensitivityMultiplier(EncoderSensitivity s) {
    switch (s) {
        case EncoderSensitivity::Fine: return 0.1;
        case EncoderSensitivity::Normal: return 1.0;
        case EncoderSensitivity::Coarse: return 4.0;
    }
    return 1.0;
}
EncoderSlot makeSlotFor(const std::string& attribute, const std::string& group) {
    EncoderSlot slot;
    slot.attribute = prog2::normalizeAttr(attribute);
    slot.group = trim(group);
    const std::string& a = slot.attribute;
    if (a == "pan" || a == "tilt" || a == "pan_fine" || a == "tilt_fine") {
        slot.bipolar = true;
        slot.defaultValue = 0.5;
        slot.step = (a.find("fine") != std::string::npos) ? 0.001 : 0.005;
    } else if (a == "dimmer") {
        slot.step = 0.01;
        slot.push = EncoderPush::ToggleMinMax;
    } else if (a == "hue" || a == "gobo_rotation" || a == "prism_rotation") {
        slot.wrap = true;
        slot.step = 0.005;
    } else if (a == "strobe" || a == "speed") {
        slot.step = 0.02;
    }
    return slot;
}
double encoderDelta(const EncoderSlot& slot, int detents, bool fine,
                    EncoderSensitivity sensitivity) {
    if (detents == 0 || !slot.assigned()) return 0.0;
    const double step = finite(slot.step) && slot.step > 0 ? slot.step : 0.01;
    const double accel = finite(slot.acceleration)
                             ? clampRange(slot.acceleration, 0.0, 2.0) : 0.0;
    const double magnitude = std::abs(static_cast<double>(detents));
    double delta = detents * step * (1.0 + accel * (magnitude - 1.0));
    delta *= sensitivityMultiplier(sensitivity);
    if (fine) {
        const double div = finite(slot.fineDivisor) && slot.fineDivisor > 1.0
                               ? slot.fineDivisor : 10.0;
        delta /= div;
    }
    if (slot.invert) delta = -delta;
    return delta;
}
double applySlotDelta(const EncoderSlot& slot, double current, double delta) {
    const double lo = clampRange(std::min(slot.minValue, slot.maxValue), 0.0, 1.0);
    const double hi = clampRange(std::max(slot.minValue, slot.maxValue), 0.0, 1.0);
    if (!finite(current)) current = clampRange(slot.defaultValue, lo, hi);
    if (!finite(delta)) delta = 0.0;
    double v = current + delta;
    if (slot.wrap && hi > lo) {
        const double span = hi - lo;
        v = lo + std::fmod(std::fmod(v - lo, span) + span, span);
        // Landing exactly on hi wraps to lo (rotating control).
        return v;
    }
    return clampRange(v, lo, hi);
}
std::string formatSlotValue(const EncoderSlot& slot, double value) {
    if (!finite(value)) value = slot.defaultValue;
    if (slot.bipolar) {
        const long pct = std::lround((value - 0.5) * 200.0);
        return (pct > 0 ? "+" : "") + std::to_string(pct) + "%";
    }
    return std::to_string(std::lround(prog2::clamp01(value) * 100.0)) + "%";
}

EncoderBanks::EncoderBanks(std::size_t encodersPerPage)
    : perPage_(std::max<std::size_t>(1, encodersPerPage)) {}
void EncoderBanks::setEncodersPerPage(std::size_t n) {
    perPage_ = std::max<std::size_t>(1, n);
    clampPage();
}
EncoderBank* EncoderBanks::findBankMut(int id) {
    for (auto& b : banks_) if (b.id == id) return &b;
    return nullptr;
}
const EncoderBank* EncoderBanks::findBank(int id) const {
    for (const auto& b : banks_) if (b.id == id) return &b;
    return nullptr;
}
const EncoderBank* EncoderBanks::findBankByName(const std::string& name) const {
    for (const auto& b : banks_)
        if (lowerTrim(b.name) == lowerTrim(name)) return &b;
    return nullptr;
}
bool EncoderBanks::addBank(EncoderBank bank, bool replace) {
    bank.name = trim(bank.name);
    if (bank.id <= 0 || bank.name.empty()) return false;
    for (auto& s : bank.slots) s.attribute = prog2::normalizeAttr(s.attribute);
    if (EncoderBank* existing = findBankMut(bank.id)) {
        if (!replace) return false;
        *existing = std::move(bank);
    } else {
        banks_.push_back(std::move(bank));
        std::sort(banks_.begin(), banks_.end(),
                  [](const EncoderBank& a, const EncoderBank& b) { return a.id < b.id; });
    }
    if (!activeId_) activeId_ = banks_.front().id;
    clampPage();
    return true;
}
bool EncoderBanks::removeBank(int id) {
    auto it = std::find_if(banks_.begin(), banks_.end(),
                           [id](const EncoderBank& b) { return b.id == id; });
    if (it == banks_.end()) return false;
    banks_.erase(it);
    if (activeId_ == id)
        activeId_ = banks_.empty() ? std::nullopt
                                   : std::optional<int>(banks_.front().id);
    page_ = 0;
    return true;
}
std::vector<EncoderBank> EncoderBanks::list() const { return banks_; }
void EncoderBanks::clear() { banks_.clear(); activeId_.reset(); page_ = 0; }
void EncoderBanks::buildFromGroups(const AttributeGroupRegistry& reg) {
    clear();
    int nextId = 1;
    for (const auto& group : reg.list()) {
        for (std::size_t begin = 0; begin < group.attributes.size();
             begin += perPage_) {
            EncoderBank bank;
            bank.id = nextId++;
            bank.group = group.name;
            const std::size_t chunk = begin / perPage_;
            bank.name = chunk == 0 ? group.name
                                   : group.name + " " + std::to_string(chunk + 1);
            const std::size_t end = std::min(begin + perPage_, group.attributes.size());
            for (std::size_t i = begin; i < end; ++i)
                bank.slots.push_back(makeSlotFor(group.attributes[i], group.name));
            banks_.push_back(std::move(bank));
        }
    }
    if (!banks_.empty()) activeId_ = banks_.front().id;
    page_ = 0;
}
std::optional<int> EncoderBanks::activeBankId() const { return activeId_; }
const EncoderBank* EncoderBanks::activeBank() const {
    return activeId_ ? findBank(*activeId_) : nullptr;
}
bool EncoderBanks::selectBank(int id) {
    if (!findBank(id)) return false;
    activeId_ = id;
    page_ = 0;
    return true;
}
bool EncoderBanks::selectBankByName(const std::string& name) {
    const EncoderBank* b = findBankByName(name);
    return b && selectBank(b->id);
}
bool EncoderBanks::selectGroup(const std::string& group) {
    for (const auto& b : banks_)
        if (lowerTrim(b.group) == lowerTrim(group)) return selectBank(b.id);
    return false;
}
bool EncoderBanks::nextBank(bool wrap) {
    if (banks_.empty()) return false;
    std::size_t idx = 0;
    for (std::size_t i = 0; i < banks_.size(); ++i)
        if (activeId_ && banks_[i].id == *activeId_) idx = i;
    if (idx + 1 >= banks_.size()) {
        if (!wrap) return false;
        idx = 0;
    } else ++idx;
    return selectBank(banks_[idx].id);
}
bool EncoderBanks::previousBank(bool wrap) {
    if (banks_.empty()) return false;
    std::size_t idx = 0;
    for (std::size_t i = 0; i < banks_.size(); ++i)
        if (activeId_ && banks_[i].id == *activeId_) idx = i;
    if (idx == 0) {
        if (!wrap) return false;
        idx = banks_.size() - 1;
    } else --idx;
    return selectBank(banks_[idx].id);
}
std::size_t EncoderBanks::pageCount() const {
    const EncoderBank* b = activeBank();
    if (!b || b->slots.empty()) return 0;
    return (b->slots.size() + perPage_ - 1) / perPage_;
}
void EncoderBanks::clampPage() {
    const std::size_t pages = pageCount();
    page_ = pages == 0 ? 0 : std::min(page_, pages - 1);
}
bool EncoderBanks::setPage(std::size_t page) {
    if (page >= pageCount()) return false;
    page_ = page;
    return true;
}
bool EncoderBanks::nextPage(bool wrap) {
    const std::size_t pages = pageCount();
    if (pages == 0) return false;
    if (page_ + 1 >= pages) {
        if (!wrap) return false;
        page_ = 0;
    } else ++page_;
    return true;
}
bool EncoderBanks::previousPage(bool wrap) {
    const std::size_t pages = pageCount();
    if (pages == 0) return false;
    if (page_ == 0) {
        if (!wrap) return false;
        page_ = pages - 1;
    } else --page_;
    return true;
}
std::vector<const EncoderSlot*> EncoderBanks::pageSlots() const {
    std::vector<const EncoderSlot*> out;
    const EncoderBank* b = activeBank();
    if (!b) return out;
    const std::size_t begin = page_ * perPage_;
    const std::size_t end = std::min(begin + perPage_, b->slots.size());
    for (std::size_t i = begin; i < end; ++i) out.push_back(&b->slots[i]);
    return out;
}
const EncoderSlot* EncoderBanks::slotAt(std::size_t indexOnPage) const {
    const auto slots = pageSlots();
    return indexOnPage < slots.size() ? slots[indexOnPage] : nullptr;
}
const EncoderSlot* EncoderBanks::slotAbsolute(int bankId, std::size_t slot) const {
    const EncoderBank* b = findBank(bankId);
    return b && slot < b->slots.size() ? &b->slots[slot] : nullptr;
}
bool EncoderBanks::assign(int bankId, std::size_t slot, EncoderSlot assignment,
                          bool swapWithExisting) {
    EncoderBank* b = findBankMut(bankId);
    if (!b || slot >= b->slots.size()) return false;
    assignment.attribute = prog2::normalizeAttr(assignment.attribute);
    if (!assignment.attribute.empty()) {
        for (std::size_t i = 0; i < b->slots.size(); ++i) {
            if (i != slot && b->slots[i].attribute == assignment.attribute) {
                if (!swapWithExisting) return false;
                std::swap(b->slots[i], b->slots[slot]);
                b->slots[slot] = std::move(assignment);
                return true;
            }
        }
    }
    b->slots[slot] = std::move(assignment);
    return true;
}
bool EncoderBanks::clearSlot(int bankId, std::size_t slot) {
    EncoderBank* b = findBankMut(bankId);
    if (!b || slot >= b->slots.size()) return false;
    b->slots[slot] = EncoderSlot{};
    return true;
}
bool EncoderBanks::swapSlots(int bankId, std::size_t a, std::size_t c) {
    EncoderBank* b = findBankMut(bankId);
    if (!b || a >= b->slots.size() || c >= b->slots.size()) return false;
    std::swap(b->slots[a], b->slots[c]);
    return true;
}
bool EncoderBanks::appendSlot(int bankId, EncoderSlot slot) {
    EncoderBank* b = findBankMut(bankId);
    if (!b) return false;
    slot.attribute = prog2::normalizeAttr(slot.attribute);
    if (!slot.attribute.empty())
        for (const auto& s : b->slots)
            if (s.attribute == slot.attribute) return false;
    b->slots.push_back(std::move(slot));
    return true;
}
std::vector<std::string> EncoderBanks::validate() const {
    std::vector<std::string> problems;
    for (const auto& b : banks_) {
        std::set<std::string> seen;
        for (const auto& s : b.slots) {
            if (!s.assigned()) continue;
            if (!seen.insert(s.attribute).second)
                problems.push_back("bank '" + b.name + "': duplicate attribute '" +
                                   s.attribute + "'");
            if (!finite(s.step) || s.step <= 0)
                problems.push_back("bank '" + b.name + "': bad step for '" +
                                   s.attribute + "'");
            if (s.minValue > s.maxValue || s.minValue < 0 || s.maxValue > 1)
                problems.push_back("bank '" + b.name + "': bad range for '" +
                                   s.attribute + "'");
        }
    }
    return problems;
}
void EncoderBanks::setBanks(std::vector<EncoderBank> banks) {
    clear();
    for (auto& b : banks) addBank(std::move(b), true);
}

EncoderReadout encoderReadout(const prog2::ProgrammerDesk& desk,
                              const EncoderSlot& slot) {
    EncoderReadout r;
    r.assigned = slot.assigned();
    r.label = slot.displayLabel();
    if (!r.assigned) return r;
    const prog2::Programmer& prog = desk.activeProgrammer();
    std::vector<double> values;
    for (FixtureId id : prog.selection().ids()) {
        ++r.fixtures;
        if (desk.park.isParked(id, slot.attribute)) ++r.parked;
        values.push_back(prog.value(id, slot.attribute).value_or(slot.defaultValue));
    }
    if (values.empty()) { r.text = formatSlotValue(slot, slot.defaultValue); return r; }
    r.min = *std::min_element(values.begin(), values.end());
    r.max = *std::max_element(values.begin(), values.end());
    r.mean = std::accumulate(values.begin(), values.end(), 0.0) /
             static_cast<double>(values.size());
    r.uniform = (r.max - r.min) <= 1e-9;
    r.text = r.uniform ? formatSlotValue(slot, r.mean)
                       : formatSlotValue(slot, r.min) + ".." +
                             formatSlotValue(slot, r.max);
    return r;
}
EditReport turnEncoder(prog2::ProgrammerDesk& desk, const EncoderSlot& slot,
                       int detents, bool fine, EncoderSensitivity sensitivity) {
    const double delta = encoderDelta(slot, detents, fine, sensitivity);
    if (!slot.assigned() || delta == 0.0) {
        EditReport r; r.blind = desk.blind(); return r;
    }
    return editActive(desk, [&](EntryMap& entries,
                                const std::vector<FixtureId>& ids, EditReport& r) {
        for (FixtureId id : ids) {
            if (desk.park.isParked(id, slot.attribute)) { ++r.skippedParked; continue; }
            const double cur = entryValue(entries, id, slot.attribute)
                                   .value_or(slot.defaultValue);
            setEntry(entries, id, slot.attribute, applySlotDelta(slot, cur, delta));
            ++r.applied;
        }
    });
}
EditReport pushEncoder(prog2::ProgrammerDesk& desk, const EncoderSlot& slot) {
    if (!slot.assigned() || slot.push == EncoderPush::None) {
        EditReport r; r.blind = desk.blind(); return r;
    }
    const double lo = std::min(slot.minValue, slot.maxValue);
    const double hi = std::max(slot.minValue, slot.maxValue);
    const double mid = (lo + hi) / 2.0;
    return editActive(desk, [&](EntryMap& entries,
                                const std::vector<FixtureId>& ids, EditReport& r) {
        for (FixtureId id : ids) {
            if (desk.park.isParked(id, slot.attribute)) { ++r.skippedParked; continue; }
            const double cur = entryValue(entries, id, slot.attribute)
                                   .value_or(slot.defaultValue);
            double target = slot.defaultValue;
            if (slot.push == EncoderPush::ToggleMinMax)
                target = cur >= hi - 1e-9 ? lo : hi;
            else if (slot.push == EncoderPush::ToggleHalf)
                target = cur >= mid - 1e-9 ? lo : mid;
            setEntry(entries, id, slot.attribute, clampRange(target, lo, hi));
            ++r.applied;
        }
    });
}

// -------------------------------------------------------------- preset pools
std::string presetScopeName(PresetScope s) {
    return s == PresetScope::Global ? "global" : "selective";
}
std::optional<PresetScope> presetScopeFromName(const std::string& name) {
    const std::string n = lowerTrim(name);
    if (n == "global") return PresetScope::Global;
    if (n == "selective") return PresetScope::Selective;
    return std::nullopt;
}
std::size_t Preset::valueCount() const { return countValues(values); }
std::vector<FixtureId> Preset::fixtures() const {
    std::vector<FixtureId> out;
    if (scope == PresetScope::Selective)
        for (const auto& [id, attrs] : values)
            if (id > 0 && !attrs.empty()) out.push_back(id);
    return out;
}
PresetPools::PresetPools(std::size_t capacityPerPool)
    : capacity_(std::max<std::size_t>(1, capacityPerPool)) {}
std::string PresetPools::poolKey(const std::string& pool) { return lowerTrim(pool); }
namespace {
// Attributes a pool accepts; nullopt = pool group unknown to the registry.
std::optional<std::set<std::string>> poolAttributes(
    const std::string& pool, const AttributeGroupRegistry& reg) {
    if (lowerTrim(pool) == "all") return std::set<std::string>{};  // empty = all
    if (!reg.find(pool)) return std::nullopt;
    return reg.attributesOf(pool);
}
ValueMap filterToAttributes(const ValueMap& in,
                            const std::set<std::string>& allowed) {
    if (allowed.empty()) return in;
    ValueMap out;
    for (const auto& [id, attrs] : in)
        for (const auto& [a, v] : attrs)
            if (allowed.count(prog2::normalizeAttr(a))) out[id][a] = v;
    pruneEmptyValues(out);
    return out;
}
ValueMap collapseGlobal(const ValueMap& in, const std::vector<FixtureId>& order,
                        bool average) {
    ValueMap out;
    if (in.empty()) return out;
    if (average) {
        std::map<std::string, std::pair<double, std::size_t>> sums;
        for (const auto& [id, attrs] : in) {
            (void)id;
            for (const auto& [a, v] : attrs) {
                auto& s = sums[a];
                s.first += v; ++s.second;
            }
        }
        for (const auto& [a, s] : sums)
            out[0][a] = prog2::clamp01(s.first / static_cast<double>(s.second));
        return out;
    }
    for (FixtureId id : order) {
        auto it = in.find(id);
        if (it != in.end() && !it->second.empty()) { out[0] = it->second; return out; }
    }
    out[0] = in.begin()->second;
    return out;
}
} // namespace

StoreReport PresetPools::store(const std::string& pool, int id,
                               const prog2::ProgrammerDesk& desk,
                               const AttributeGroupRegistry& reg,
                               const PresetStoreOptions& options) {
    StoreReport report;
    if (id <= 0 || trim(pool).empty()) { report.message = "invalid pool/slot"; return report; }
    const auto allowed = poolAttributes(pool, reg);
    if (!allowed) { report.message = "unknown attribute group '" + pool + "'"; return report; }
    const prog2::Programmer& prog = desk.activeProgrammer();
    ValueMap incoming = options.activeOnly ? prog.activeValues() : prog.allValues();
    if (options.selectedOnly) {
        ValueMap kept;
        for (FixtureId fid : prog.selection().ids()) {
            auto it = incoming.find(fid);
            if (it != incoming.end()) kept[fid] = it->second;
        }
        incoming = std::move(kept);
    }
    incoming = filterToAttributes(incoming, *allowed);
    if (incoming.empty()) { report.message = "nothing to store"; return report; }

    Preset preset;
    preset.id = id;
    preset.group = trim(pool);
    preset.scope = options.scope;
    preset.name = trim(options.name);
    preset.tag = options.tag;
    preset.values = options.scope == PresetScope::Global
                        ? collapseGlobal(incoming, prog.selection().ids(),
                                         options.averageForGlobal)
                        : incoming;
    if (options.storeTiming) {
        // Timing of the first stored entry, in selection order.
        for (FixtureId fid : prog.selection().ids()) {
            bool done = false;
            for (const auto& [a, v] : incoming.count(fid) ? incoming.at(fid)
                                                          : std::map<std::string, double>{}) {
                (void)v;
                if (auto e = prog.entry(fid, a)) {
                    preset.fade = e->fade; preset.delay = e->delay; done = true; break;
                }
            }
            if (done) break;
        }
    }
    return storeValues(pool, std::move(preset), reg, options.mode);
}
StoreReport PresetPools::storeValues(const std::string& pool, Preset preset,
                                     const AttributeGroupRegistry& reg,
                                     StoreMode mode) {
    StoreReport report;
    if (preset.id <= 0 || trim(pool).empty()) {
        report.message = "invalid pool/slot"; return report;
    }
    const auto allowed = poolAttributes(pool, reg);
    if (!allowed) { report.message = "unknown attribute group '" + pool + "'"; return report; }
    preset.group = trim(pool);
    // Sanitise: normalised attrs, clamped values, valid fixture keys.
    ValueMap clean;
    for (const auto& [fid, attrs] : preset.values) {
        if (preset.scope == PresetScope::Selective && fid <= 0) continue;
        if (preset.scope == PresetScope::Global && fid != 0) continue;
        for (const auto& [a, v] : attrs) {
            const std::string n = prog2::normalizeAttr(a);
            if (!n.empty()) clean[fid][n] = prog2::clamp01(v);
        }
    }
    preset.values = filterToAttributes(clean, *allowed);
    if (preset.values.empty()) { report.message = "nothing to store"; return report; }
    preset.fade = prog2::clampTime(preset.fade);
    preset.delay = prog2::clampTime(preset.delay);

    auto& poolMap = pools_[poolKey(pool)];
    auto existing = poolMap.find(preset.id);
    if (existing != poolMap.end() && existing->second.locked) {
        report.message = "preset is locked";
        report.skipped = preset.valueCount();
        return report;
    }
    if (existing == poolMap.end() && poolMap.size() >= capacity_) {
        report.message = "pool is full";
        return report;
    }
    if (existing != poolMap.end() && existing->second.scope != preset.scope &&
        (mode == StoreMode::Merge || mode == StoreMode::Subtract)) {
        report.message = "scope mismatch (selective vs global)";
        return report;
    }
    if (preset.name.empty())
        preset.name = existing != poolMap.end() && !existing->second.name.empty()
                          ? existing->second.name
                          : preset.group + " " + std::to_string(preset.id);
    if (existing == poolMap.end()) {
        report.added = preset.valueCount();
        report.ok = true;
        poolMap.emplace(preset.id, std::move(preset));
        return report;
    }
    // Existing slot: value-level store mode, metadata from the new preset.
    prog2::StoreOptions storeOpts;
    storeOpts.mode = mode;
    ValueMap target = existing->second.values;
    StoreReport applied = prog2::applyStore(target, preset.values, storeOpts);
    if (!applied.ok) return applied;
    existing->second.values = std::move(target);
    existing->second.scope = preset.scope;
    existing->second.name = preset.name;
    existing->second.tag = preset.tag;
    existing->second.fade = preset.fade;
    existing->second.delay = preset.delay;
    if (existing->second.values.empty()) poolMap.erase(existing);
    return applied;
}
PresetRecallReport PresetPools::recall(const std::string& pool, int id,
                                       prog2::ProgrammerDesk& desk,
                                       const AttributeGroupRegistry& reg,
                                       const PresetRecallOptions& options) const {
    PresetRecallReport report;
    report.blind = desk.blind();
    const Preset* preset = find(pool, id);
    if (!preset) { report.message = "preset not found"; return report; }
    const std::vector<FixtureId> selection =
        desk.activeProgrammer().selection().ids();
    if (preset->scope == PresetScope::Global && selection.empty()) {
        report.message = "global preset needs a selection";
        return report;
    }
    const double fade = options.fadeOverride.value_or(
        options.usePresetTiming ? preset->fade : 0.0);
    const double delay = options.delayOverride.value_or(
        options.usePresetTiming ? preset->delay : 0.0);
    const std::set<std::string> groupAttrs =
        options.replaceGroup ? reg.attributesOf(pool) : std::set<std::string>{};
    std::set<FixtureId> touched;
    EditReport edit = editActive(
        desk, [&](EntryMap& entries, const std::vector<FixtureId>& ids,
                  EditReport& r) {
            auto applyTo = [&](FixtureId fid,
                               const std::map<std::string, double>& attrs) {
                if (options.replaceGroup)
                    for (const auto& a : groupAttrs) {
                        auto fi = entries.find(fid);
                        if (fi != entries.end() && fi->second.count(a) &&
                            !attrs.count(a))
                            fi->second[a].active = false;
                    }
                for (const auto& [a, v] : attrs) {
                    if (desk.park.isParked(fid, a)) { ++r.skippedParked; continue; }
                    setEntry(entries, fid, a, v, fade, delay);
                    ++r.applied;
                    touched.insert(fid);
                }
            };
            if (preset->scope == PresetScope::Global) {
                auto it = preset->values.find(0);
                if (it != preset->values.end())
                    for (FixtureId fid : ids) applyTo(fid, it->second);
            } else {
                const std::set<FixtureId> selected(ids.begin(), ids.end());
                for (const auto& [fid, attrs] : preset->values) {
                    // Empty selection recalls every stored fixture.
                    if (options.selectionOnly && !ids.empty() &&
                        !selected.count(fid)) {
                        report.skippedNotSelected += attrs.size();
                        continue;
                    }
                    applyTo(fid, attrs);
                }
            }
        });
    report.applied = edit.applied;
    report.skippedParked = edit.skippedParked;
    report.fixturesTouched = touched.size();
    report.ok = edit.applied > 0;
    if (!report.ok && report.message.empty())
        report.message = edit.skippedParked > 0 ? "all values parked"
                                                : "nothing recalled";
    return report;
}
ValueMap PresetPools::previewRecall(const std::string& pool, int id,
                                    const prog2::ProgrammerDesk& desk,
                                    double t) const {
    const Preset* preset = find(pool, id);
    if (!preset) return {};
    ValueMap target;
    if (preset->scope == PresetScope::Global) {
        auto it = preset->values.find(0);
        if (it != preset->values.end())
            for (FixtureId fid : desk.activeProgrammer().selection().ids())
                target[fid] = it->second;
    } else {
        target = preset->values;
    }
    return blendValues(desk.activeProgrammer().activeValues(), target, t);
}
ValueMap blendValues(const ValueMap& a, const ValueMap& b, double t) {
    t = prog2::clamp01(t);
    ValueMap out = a;
    for (const auto& [id, attrs] : b)
        for (const auto& [attr, v] : attrs) {
            double from = v;  // new keys appear at their target scaled by t
            auto fi = a.find(id);
            if (fi != a.end()) {
                auto ai = fi->second.find(attr);
                if (ai != fi->second.end()) from = ai->second;
                else from = 0.0;
            } else from = 0.0;
            out[id][attr] = prog2::clamp01(from + (v - from) * t);
        }
    pruneEmptyValues(out);
    return out;
}
const Preset* PresetPools::find(const std::string& pool, int id) const {
    auto pit = pools_.find(poolKey(pool));
    if (pit == pools_.end()) return nullptr;
    auto it = pit->second.find(id);
    return it == pit->second.end() ? nullptr : &it->second;
}
const Preset* PresetPools::findByName(const std::string& pool,
                                      const std::string& name) const {
    auto pit = pools_.find(poolKey(pool));
    if (pit == pools_.end()) return nullptr;
    for (const auto& [id, p] : pit->second) {
        (void)id;
        if (lowerTrim(p.name) == lowerTrim(name)) return &p;
    }
    return nullptr;
}
std::vector<Preset> PresetPools::list(const std::string& pool) const {
    std::vector<Preset> out;
    auto pit = pools_.find(poolKey(pool));
    if (pit != pools_.end())
        for (const auto& [id, p] : pit->second) { (void)id; out.push_back(p); }
    return out;
}
std::vector<std::string> PresetPools::poolNames() const {
    std::vector<std::string> out;
    for (const auto& [key, poolMap] : pools_)
        out.push_back(poolMap.empty() ? key : poolMap.begin()->second.group);
    return out;
}
std::vector<Preset> PresetPools::search(const std::string& needle) const {
    const std::string n = lowerTrim(needle);
    std::vector<Preset> out;
    for (const auto& [key, poolMap] : pools_) {
        (void)key;
        for (const auto& [id, p] : poolMap) {
            (void)id;
            if (n.empty() || lowerTrim(p.name).find(n) != std::string::npos ||
                lowerTrim(p.tag).find(n) != std::string::npos ||
                lowerTrim(p.group).find(n) != std::string::npos)
                out.push_back(p);
        }
    }
    return out;
}
std::size_t PresetPools::size(const std::string& pool) const {
    auto pit = pools_.find(poolKey(pool));
    return pit == pools_.end() ? 0 : pit->second.size();
}
std::size_t PresetPools::totalSize() const {
    std::size_t n = 0;
    for (const auto& [key, poolMap] : pools_) { (void)key; n += poolMap.size(); }
    return n;
}
std::optional<int> PresetPools::nextFreeSlot(const std::string& pool, int from) const {
    auto pit = pools_.find(poolKey(pool));
    for (int id = std::max(1, from); id <= static_cast<int>(capacity_); ++id)
        if (pit == pools_.end() || !pit->second.count(id)) return id;
    return std::nullopt;
}
bool PresetPools::remove(const std::string& pool, int id) {
    auto pit = pools_.find(poolKey(pool));
    if (pit == pools_.end()) return false;
    auto it = pit->second.find(id);
    if (it == pit->second.end() || it->second.locked) return false;
    pit->second.erase(it);
    return true;
}
bool PresetPools::rename(const std::string& pool, int id, std::string name) {
    name = trim(name);
    auto pit = pools_.find(poolKey(pool));
    if (name.empty() || pit == pools_.end()) return false;
    auto it = pit->second.find(id);
    if (it == pit->second.end()) return false;
    it->second.name = std::move(name);
    return true;
}
bool PresetPools::setLocked(const std::string& pool, int id, bool locked) {
    auto pit = pools_.find(poolKey(pool));
    if (pit == pools_.end()) return false;
    auto it = pit->second.find(id);
    if (it == pit->second.end()) return false;
    it->second.locked = locked;
    return true;
}
bool PresetPools::copyPreset(const std::string& fromPool, int fromId,
                             const std::string& toPool, int toId, bool overwrite) {
    const Preset* src = find(fromPool, fromId);
    if (!src || toId <= 0) return false;
    if (poolKey(fromPool) == poolKey(toPool) && fromId == toId) return false;
    const Preset* dst = find(toPool, toId);
    if (dst && (!overwrite || dst->locked)) return false;
    Preset copy = *src;
    copy.id = toId;
    copy.group = trim(toPool);
    copy.locked = false;
    auto& poolMap = pools_[poolKey(toPool)];
    if (!dst && poolMap.size() >= capacity_) return false;
    poolMap[toId] = std::move(copy);
    return true;
}
bool PresetPools::movePreset(const std::string& fromPool, int fromId,
                             const std::string& toPool, int toId, bool overwrite) {
    const Preset* src = find(fromPool, fromId);
    if (!src || src->locked) return false;
    if (!copyPreset(fromPool, fromId, toPool, toId, overwrite)) return false;
    return remove(fromPool, fromId);
}
void PresetPools::clearPool(const std::string& pool) {
    auto pit = pools_.find(poolKey(pool));
    if (pit == pools_.end()) return;
    std::erase_if(pit->second,
                  [](const auto& kv) { return !kv.second.locked; });
}
void PresetPools::clear() { pools_.clear(); }

// ------------------------------------------------------------- blind workspace
namespace {
BlindDiff diffValueMaps(const ValueMap& live, const ValueMap& blind) {
    BlindDiff diff;
    std::set<FixtureId> fixtures;
    for (const auto& [id, m] : live) { (void)m; fixtures.insert(id); }
    for (const auto& [id, m] : blind) { (void)m; fixtures.insert(id); }
    for (FixtureId id : fixtures) {
        std::set<std::string> attrs;
        auto li = live.find(id), bi = blind.find(id);
        if (li != live.end()) for (const auto& [a, v] : li->second) { (void)v; attrs.insert(a); }
        if (bi != blind.end()) for (const auto& [a, v] : bi->second) { (void)v; attrs.insert(a); }
        for (const auto& a : attrs) {
            std::optional<double> lv, bv;
            if (li != live.end() && li->second.count(a)) lv = li->second.at(a);
            if (bi != blind.end() && bi->second.count(a)) bv = bi->second.at(a);
            if (lv == bv) continue;
            BlindDiffEntry e;
            e.fixture = id; e.attribute = a; e.live = lv; e.blind = bv;
            e.kind = !lv ? BlindDiffEntry::Kind::Added
                         : !bv ? BlindDiffEntry::Kind::Removed
                               : BlindDiffEntry::Kind::Changed;
            diff.entries.push_back(std::move(e));
        }
    }
    return diff;
}
} // namespace
std::size_t BlindDiff::added() const {
    return static_cast<std::size_t>(std::count_if(
        entries.begin(), entries.end(), [](const BlindDiffEntry& e) {
            return e.kind == BlindDiffEntry::Kind::Added;
        }));
}
std::size_t BlindDiff::changed() const {
    return static_cast<std::size_t>(std::count_if(
        entries.begin(), entries.end(), [](const BlindDiffEntry& e) {
            return e.kind == BlindDiffEntry::Kind::Changed;
        }));
}
std::size_t BlindDiff::removed() const {
    return static_cast<std::size_t>(std::count_if(
        entries.begin(), entries.end(), [](const BlindDiffEntry& e) {
            return e.kind == BlindDiffEntry::Kind::Removed;
        }));
}
BlindDiff blindDiff(const prog2::ProgrammerDesk& desk) {
    if (!desk.blind()) return {};
    return diffValueMaps(desk.live.activeValues(),
                         desk.blindProgrammer().activeValues());
}
BlindCommitReport commitBlindSelective(prog2::ProgrammerDesk& desk,
                                       const AttributeGroupRegistry& reg,
                                       const BlindCommitFilter& filter) {
    BlindCommitReport report;
    if (!desk.blind()) { report.message = "not in blind mode"; return report; }
    std::set<std::string> groupKeys;
    for (const auto& g : filter.groups) groupKeys.insert(lowerTrim(g));
    auto groupPasses = [&](const std::string& attr) {
        if (groupKeys.empty()) return true;
        for (const auto& g : reg.groupsForAttribute(attr))
            if (groupKeys.count(lowerTrim(g))) return true;
        return false;
    };
    const EntryMap blindEntries = desk.blindProgrammer().entries();
    prog2::ProgrammerState liveState = desk.live.state();
    std::vector<std::pair<FixtureId, std::string>> committed;
    for (const auto& [fid, attrs] : blindEntries) {
        for (const auto& [attr, entry] : attrs) {
            if (!entry.active) { ++report.skipped; continue; }
            if (!filter.fixtures.empty() && !filter.fixtures.count(fid)) {
                ++report.skipped; continue;
            }
            if (!groupPasses(attr)) { ++report.skipped; continue; }
            const auto liveVal = entryValue(liveState.entries, fid, attr);
            if (filter.changedOnly && liveVal && *liveVal == entry.value) {
                ++report.skipped; continue;
            }
            // Selective commit never deletes live-only values (that needs
            // prog2's Overwrite commit); it only writes blind entries.
            setEntry(liveState.entries, fid, attr, entry.value, entry.fade,
                     entry.delay);
            committed.emplace_back(fid, attr);
            ++report.applied;
        }
    }
    pruneEmpty(liveState.entries);
    if (report.applied > 0) desk.live.restore(std::move(liveState));
    if (filter.keepBlind) {
        prog2::ProgrammerState blindState = desk.blindProgrammer().state();
        for (const auto& [fid, attr] : committed) {
            auto fi = blindState.entries.find(fid);
            if (fi != blindState.entries.end()) fi->second.erase(attr);
        }
        pruneEmpty(blindState.entries);
        desk.activeProgrammer().restore(std::move(blindState));
        report.stillBlind = true;
    } else {
        desk.discardBlind();
        report.stillBlind = false;
    }
    report.ok = true;
    return report;
}
bool BlindWorkspace::capture(const prog2::ProgrammerDesk& desk, std::string name,
                             bool replace) {
    name = trim(name);
    if (name.empty()) return false;
    if (snapshots_.count(name) && !replace) return false;
    Snapshot snap;
    snap.name = name;
    snap.state = desk.blind() ? desk.blindProgrammer().state() : desk.live.state();
    snap.revision = ++counter_;
    snapshots_[name] = std::move(snap);
    return true;
}
bool BlindWorkspace::restoreToBlind(prog2::ProgrammerDesk& desk,
                                    const std::string& name) const {
    const Snapshot* snap = find(name);
    if (!snap) return false;
    if (!desk.blind() && !desk.enterBlind()) return false;
    desk.activeProgrammer().restore(snap->state);
    return true;
}
bool BlindWorkspace::remove(const std::string& name) {
    return snapshots_.erase(trim(name)) > 0;
}
const BlindWorkspace::Snapshot* BlindWorkspace::find(const std::string& name) const {
    auto it = snapshots_.find(trim(name));
    return it == snapshots_.end() ? nullptr : &it->second;
}
std::vector<std::string> BlindWorkspace::names() const {
    std::vector<std::string> out;
    for (const auto& [name, snap] : snapshots_) { (void)snap; out.push_back(name); }
    return out;
}
BlindDiff BlindWorkspace::diffSnapshots(const std::string& a,
                                        const std::string& b) const {
    const Snapshot* sa = find(a);
    const Snapshot* sb = find(b);
    if (!sa || !sb) return {};
    auto activeOf = [](const prog2::ProgrammerState& state) {
        ValueMap out;
        for (const auto& [fid, attrs] : state.entries)
            for (const auto& [attr, e] : attrs)
                if (e.active) out[fid][attr] = e.value;
        return out;
    };
    return diffValueMaps(activeOf(sa->state), activeOf(sb->state));
}

// ------------------------------------------------------------ highlight/solo
std::string highlightModeName(HighlightMode m) {
    switch (m) {
        case HighlightMode::Highlight: return "highlight";
        case HighlightMode::Solo: return "solo";
        case HighlightMode::Lowlight: return "lowlight";
    }
    return "highlight";
}
void HighlightSession::enable(const Selection& selection) {
    enabled_ = true;
    elapsed_ = 0.0;
    direction_ = 1;
    if (selection.empty()) { current_.reset(); lastIndex_ = 0; return; }
    if (!current_ || !selection.contains(*current_))
        current_ = selection.ids().front();
    lastIndex_ = selection.indexOf(*current_).value_or(0);
}
bool HighlightSession::setCurrent(FixtureId id) {
    if (!prog2::validFixture(id)) return false;
    current_ = id;
    enabled_ = true;
    return true;
}
std::optional<FixtureId> HighlightSession::step(const Selection& selection,
                                                int steps) {
    if (selection.empty() || steps == 0) return current_;
    enabled_ = true;
    const auto& ids = selection.ids();
    const long n = static_cast<long>(ids.size());
    long idx = current_ ? static_cast<long>(selection.indexOf(*current_)
                                                 .value_or(lastIndex_))
                        : (steps > 0 ? -1 : n);
    long next = idx + steps;
    if (config.wrap) {
        next = ((next % n) + n) % n;
    } else {
        next = std::min(n - 1, std::max(0L, next));
    }
    lastIndex_ = static_cast<std::size_t>(next);
    current_ = ids[lastIndex_];
    return current_;
}
std::optional<FixtureId> HighlightSession::next(const Selection& selection, int steps) {
    return step(selection, std::abs(steps));
}
std::optional<FixtureId> HighlightSession::previous(const Selection& selection,
                                                    int steps) {
    return step(selection, -std::abs(steps));
}
std::optional<FixtureId> HighlightSession::first(const Selection& selection) {
    if (selection.empty()) return std::nullopt;
    enabled_ = true;
    lastIndex_ = 0;
    current_ = selection.ids().front();
    return current_;
}
std::optional<FixtureId> HighlightSession::last(const Selection& selection) {
    if (selection.empty()) return std::nullopt;
    enabled_ = true;
    lastIndex_ = selection.size() - 1;
    current_ = selection.ids().back();
    return current_;
}
void HighlightSession::syncSelection(const Selection& selection) {
    if (!enabled_) return;
    if (selection.empty()) { current_.reset(); lastIndex_ = 0; return; }
    if (current_ && selection.contains(*current_)) {
        lastIndex_ = selection.indexOf(*current_).value_or(0);
        return;
    }
    lastIndex_ = std::min(lastIndex_, selection.size() - 1);
    current_ = selection.ids()[lastIndex_];
}
bool HighlightSession::tick(const Selection& selection, double dtSeconds) {
    if (!enabled_ || config.autoInterval <= 0 || !finite(dtSeconds) ||
        dtSeconds <= 0 || selection.size() < 2)
        return false;
    elapsed_ += dtSeconds;
    bool changed = false;
    while (elapsed_ >= config.autoInterval) {
        elapsed_ -= config.autoInterval;
        const auto before = current_;
        const std::size_t idx = current_
                                    ? selection.indexOf(*current_).value_or(0) : 0;
        if (config.pingPong) {
            if (idx == selection.size() - 1) direction_ = -1;
            if (idx == 0) direction_ = 1;
            const bool oldWrap = config.wrap;
            config.wrap = false;
            step(selection, direction_);
            config.wrap = oldWrap;
        } else {
            step(selection, direction_);
            if (current_ == before) { elapsed_ = 0.0; break; }  // parked at end
        }
        if (current_ != before) changed = true;
    }
    return changed;
}
void HighlightSession::applyTo(ResolvedMap& dst, const Selection& selection) const {
    if (!enabled_ || !current_) return;
    const double low = prog2::clamp01(config.lowlight);
    auto suppress = [&](FixtureId id) {
        auto& slot = dst[id]["dimmer"];
        slot.value = low;
        slot.source = prog2::ValueLayer::Highlight;
        slot.layerName = config.mode == HighlightMode::Solo ? "solo" : "highlight";
    };
    if (config.mode == HighlightMode::Solo) {
        std::vector<FixtureId> present;
        for (const auto& [id, attrs] : dst) { (void)attrs; present.push_back(id); }
        for (FixtureId id : present)
            if (id != *current_) suppress(id);
    } else {
        for (FixtureId id : selection.ids())
            if (id != *current_) suppress(id);
    }
    if (config.mode != HighlightMode::Lowlight) {
        for (const auto& [attr, v] : config.values) {
            const std::string a = prog2::normalizeAttr(attr);
            if (a.empty()) continue;
            auto& slot = dst[*current_][a];
            slot.value = prog2::clamp01(v);
            slot.source = prog2::ValueLayer::Highlight;
            slot.layerName = config.mode == HighlightMode::Solo ? "solo" : "highlight";
        }
    }
}
void SoloState::set(std::vector<FixtureId> ids) {
    ids_.clear();
    add(ids);
}
void SoloState::add(const std::vector<FixtureId>& ids) {
    for (FixtureId id : ids)
        if (prog2::validFixture(id)) ids_.insert(id);
}
void SoloState::toggle(FixtureId id) {
    if (!prog2::validFixture(id)) return;
    if (!ids_.erase(id)) ids_.insert(id);
}
void SoloState::remove(const std::vector<FixtureId>& ids) {
    for (FixtureId id : ids) ids_.erase(id);
}
std::vector<FixtureId> SoloState::ids() const {
    return {ids_.begin(), ids_.end()};
}
void SoloState::applyTo(ResolvedMap& dst) const {
    if (ids_.empty()) return;
    const double low = prog2::clamp01(lowlight);
    for (auto& [id, attrs] : dst) {
        if (ids_.count(id)) continue;
        auto& slot = attrs["dimmer"];
        slot.value = low;
        slot.source = prog2::ValueLayer::Highlight;
        slot.layerName = "solo";
    }
}

// ----------------------------------------------------------------- fan/align
std::string fanModeName(FanMode m) {
    switch (m) {
        case FanMode::Linear: return "linear";
        case FanMode::Mirror: return "mirror";
        case FanMode::CenterOut: return "center_out";
        case FanMode::Sine: return "sine";
        case FanMode::Exponential: return "exponential";
        case FanMode::Steps: return "steps";
        case FanMode::Blocks: return "blocks";
        case FanMode::Wings: return "wings";
        case FanMode::Random: return "random";
    }
    return "linear";
}
std::optional<FanMode> fanModeFromName(const std::string& name) {
    const std::string n = lowerTrim(name);
    for (FanMode m : {FanMode::Linear, FanMode::Mirror, FanMode::CenterOut,
                      FanMode::Sine, FanMode::Exponential, FanMode::Steps,
                      FanMode::Blocks, FanMode::Wings, FanMode::Random})
        if (fanModeName(m) == n) return m;
    return std::nullopt;
}
std::vector<double> fanValues(std::size_t n, const FanSpec& spec) {
    std::vector<double> out;
    if (n == 0) return out;
    const double from = prog2::clamp01(spec.from);
    const double to = prog2::clamp01(spec.to);
    if (n == 1) {
        const bool centre = spec.mode == FanMode::Mirror ||
                            spec.mode == FanMode::CenterOut ||
                            spec.mode == FanMode::Wings;
        return {centre ? to : from};
    }
    const double centre = static_cast<double>(n - 1) / 2.0;
    const std::size_t steps = std::max<std::size_t>(2, spec.steps);
    const std::size_t blockSize = std::max<std::size_t>(1, spec.blockSize);
    const std::size_t blocks = (n + blockSize - 1) / blockSize;
    const double exponent = finite(spec.exponent) && spec.exponent > 0
                                ? clampRange(spec.exponent, 0.05, 16.0) : 1.0;
    std::uint32_t rng = spec.seed == 0 ? 1 : spec.seed;
    auto nextRandom = [&rng]() {
        rng = rng * 1664525u + 1013904223u;  // deterministic LCG
        return static_cast<double>((rng >> 8) & 0xFFFFFFu) / 16777215.0;
    };
    constexpr double kPi = 3.14159265358979323846;
    out.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        const double linear = static_cast<double>(i) / static_cast<double>(n - 1);
        const double dist = std::abs(static_cast<double>(i) - centre);
        double t = linear;
        switch (spec.mode) {
            case FanMode::Linear: t = linear; break;
            case FanMode::Mirror: t = 1.0 - dist / centre; break;
            case FanMode::CenterOut: t = dist / centre; break;
            case FanMode::Sine: t = 0.5 - 0.5 * std::cos(kPi * linear); break;
            case FanMode::Exponential: t = std::pow(linear, exponent); break;
            case FanMode::Steps:
                t = std::round(linear * static_cast<double>(steps - 1)) /
                    static_cast<double>(steps - 1);
                break;
            case FanMode::Blocks:
                t = blocks > 1 ? static_cast<double>(i / blockSize) /
                                     static_cast<double>(blocks - 1)
                               : 0.0;
                break;
            case FanMode::Wings: {
                const std::size_t d = std::min(i, n - 1 - i);
                const std::size_t maxD = (n - 1) / 2;
                t = maxD > 0 ? static_cast<double>(d) / static_cast<double>(maxD)
                             : 1.0;
                break;
            }
            case FanMode::Random: t = nextRandom(); break;
        }
        out.push_back(prog2::clamp01(from + (to - from) * t));
    }
    if (spec.reverse) std::reverse(out.begin(), out.end());
    return out;
}
FanSpec fanAround(double centre, double width, FanMode mode) {
    FanSpec spec;
    spec.from = prog2::clamp01(centre - width / 2.0);
    spec.to = prog2::clamp01(centre + width / 2.0);
    spec.mode = mode;
    return spec;
}
std::string alignModeName(AlignMode3 m) {
    switch (m) {
        case AlignMode3::First: return "first";
        case AlignMode3::Last: return "last";
        case AlignMode3::Average: return "average";
        case AlignMode3::Median: return "median";
        case AlignMode3::Min: return "min";
        case AlignMode3::Max: return "max";
        case AlignMode3::MostCommon: return "most_common";
    }
    return "average";
}
std::optional<double> alignTarget(const std::vector<double>& values, AlignMode3 mode) {
    if (values.empty()) return std::nullopt;
    switch (mode) {
        case AlignMode3::First: return values.front();
        case AlignMode3::Last: return values.back();
        case AlignMode3::Average:
            return std::accumulate(values.begin(), values.end(), 0.0) /
                   static_cast<double>(values.size());
        case AlignMode3::Min: return *std::min_element(values.begin(), values.end());
        case AlignMode3::Max: return *std::max_element(values.begin(), values.end());
        case AlignMode3::Median: {
            std::vector<double> sorted = values;
            std::sort(sorted.begin(), sorted.end());
            const std::size_t mid = sorted.size() / 2;
            return sorted.size() % 2 ? sorted[mid]
                                     : (sorted[mid - 1] + sorted[mid]) / 2.0;
        }
        case AlignMode3::MostCommon: {
            // Bucket to 1% steps; ties resolve to the first seen bucket.
            std::map<long, std::pair<std::size_t, double>> buckets;
            for (double v : values) {
                auto& b = buckets[std::lround(v * 100.0)];
                if (b.first == 0) b.second = v;
                ++b.first;
            }
            const auto best = std::max_element(
                buckets.begin(), buckets.end(),
                [](const auto& a, const auto& b) { return a.second.first < b.second.first; });
            return best->second.second;
        }
    }
    return std::nullopt;
}
EditReport fanAttribute(prog2::ProgrammerDesk& desk, const std::string& attr,
                        const FanSpec& spec) {
    const std::string a = prog2::normalizeAttr(attr);
    if (a.empty()) { EditReport r; r.blind = desk.blind(); return r; }
    return editActive(desk, [&](EntryMap& entries,
                                const std::vector<FixtureId>& ids, EditReport& r) {
        const std::vector<double> values = fanValues(ids.size(), spec);
        for (std::size_t i = 0; i < ids.size(); ++i) {
            if (desk.park.isParked(ids[i], a)) { ++r.skippedParked; continue; }
            setEntry(entries, ids[i], a, values[i]);
            ++r.applied;
        }
    });
}
EditReport fanTiming(prog2::ProgrammerDesk& desk, const std::string& attr,
                     const FanSpec& fadeSpec, const FanSpec& delaySpec) {
    const std::string a = prog2::normalizeAttr(attr);
    if (a.empty()) { EditReport r; r.blind = desk.blind(); return r; }
    // Timing fans interpret from/to as seconds (not clamped to 0..1).
    auto timingValues = [](std::size_t n, const FanSpec& spec) {
        FanSpec unit = spec;
        const double from = prog2::clampTime(spec.from);
        const double to = prog2::clampTime(spec.to);
        unit.from = 0.0; unit.to = 1.0;
        std::vector<double> ts = fanValues(n, unit);
        for (double& t : ts) t = from + (to - from) * t;
        return ts;
    };
    return editActive(desk, [&](EntryMap& entries,
                                const std::vector<FixtureId>& ids, EditReport& r) {
        const std::vector<double> fades = timingValues(ids.size(), fadeSpec);
        const std::vector<double> delays = timingValues(ids.size(), delaySpec);
        for (std::size_t i = 0; i < ids.size(); ++i) {
            if (desk.park.isParked(ids[i], a)) { ++r.skippedParked; continue; }
            auto& e = entries[ids[i]][a];
            e.fade = prog2::clampTime(fades[i]);
            e.delay = prog2::clampTime(delays[i]);
            ++r.applied;
        }
    });
}
EditReport fanArc(prog2::ProgrammerDesk& desk, double centrePan, double centreTilt,
                  double radius, double startDeg, double endDeg) {
    constexpr double kDeg = 3.14159265358979323846 / 180.0;
    return editActive(desk, [&](EntryMap& entries,
                                const std::vector<FixtureId>& ids, EditReport& r) {
        for (std::size_t i = 0; i < ids.size(); ++i) {
            const double t = ids.size() > 1
                                 ? static_cast<double>(i) /
                                       static_cast<double>(ids.size() - 1)
                                 : 0.5;
            const double angle = (startDeg + (endDeg - startDeg) * t) * kDeg;
            const double pan = centrePan + radius * std::cos(angle);
            const double tilt = centreTilt + radius * std::sin(angle);
            if (desk.park.isParked(ids[i], "pan")) ++r.skippedParked;
            else { setEntry(entries, ids[i], "pan", pan); ++r.applied; }
            if (desk.park.isParked(ids[i], "tilt")) ++r.skippedParked;
            else { setEntry(entries, ids[i], "tilt", tilt); ++r.applied; }
        }
    });
}
namespace {
EditReport alignOne(prog2::ProgrammerDesk& desk, const std::string& attr,
                    const std::optional<double>& target) {
    if (!target) { EditReport r; r.blind = desk.blind(); return r; }
    return editActive(desk, [&](EntryMap& entries,
                                const std::vector<FixtureId>& ids, EditReport& r) {
        for (FixtureId id : ids) {
            if (desk.park.isParked(id, attr)) { ++r.skippedParked; continue; }
            setEntry(entries, id, attr, *target);
            ++r.applied;
        }
    });
}
std::vector<double> selectedValues(const prog2::ProgrammerDesk& desk,
                                   const std::string& attr) {
    std::vector<double> values;
    const prog2::Programmer& prog = desk.activeProgrammer();
    for (FixtureId id : prog.selection().ids())
        if (auto v = prog.value(id, attr)) values.push_back(*v);
    return values;
}
} // namespace
EditReport alignAttribute(prog2::ProgrammerDesk& desk, const std::string& attr,
                          AlignMode3 mode) {
    const std::string a = prog2::normalizeAttr(attr);
    if (a.empty()) { EditReport r; r.blind = desk.blind(); return r; }
    return alignOne(desk, a, alignTarget(selectedValues(desk, a), mode));
}
EditReport alignToFixture(prog2::ProgrammerDesk& desk, const std::string& attr,
                          FixtureId reference) {
    const std::string a = prog2::normalizeAttr(attr);
    if (a.empty()) { EditReport r; r.blind = desk.blind(); return r; }
    return alignOne(desk, a, desk.activeProgrammer().value(reference, a));
}
EditReport alignToValue(prog2::ProgrammerDesk& desk, const std::string& attr,
                        double value) {
    const std::string a = prog2::normalizeAttr(attr);
    if (a.empty() || !finite(value)) {
        EditReport r; r.blind = desk.blind(); return r;
    }
    return alignOne(desk, a, prog2::clamp01(value));
}
EditReport alignGroup(prog2::ProgrammerDesk& desk,
                      const AttributeGroupRegistry& reg, const std::string& group,
                      AlignMode3 mode) {
    EditReport total;
    total.blind = desk.blind();
    const AttributeGroup* g = reg.find(group);
    if (!g) return total;
    // One undo step for the whole group: compute targets first, then edit.
    std::map<std::string, double> targets;
    for (const auto& attr : g->attributes)
        if (auto t = alignTarget(selectedValues(desk, attr), mode))
            targets[attr] = *t;
    if (targets.empty()) return total;
    return editActive(desk, [&](EntryMap& entries,
                                const std::vector<FixtureId>& ids, EditReport& r) {
        for (const auto& [attr, target] : targets)
            for (FixtureId id : ids) {
                if (desk.park.isParked(id, attr)) { ++r.skippedParked; continue; }
                setEntry(entries, id, attr, target);
                ++r.applied;
            }
    });
}
EditReport redistribute(prog2::ProgrammerDesk& desk, const std::string& attr,
                        Redistribute mode) {
    const std::string a = prog2::normalizeAttr(attr);
    if (a.empty()) { EditReport r; r.blind = desk.blind(); return r; }
    return editActive(desk, [&](EntryMap& entries,
                                const std::vector<FixtureId>& ids, EditReport& r) {
        std::vector<FixtureId> holders;
        std::vector<double> values;
        for (FixtureId id : ids)
            if (auto v = entryValue(entries, id, a)) {
                holders.push_back(id);
                values.push_back(*v);
            }
        if (values.size() < 2) return;
        std::vector<double> assigned = values;
        switch (mode) {
            case Redistribute::Ascending:
                std::sort(assigned.begin(), assigned.end()); break;
            case Redistribute::Descending:
                std::sort(assigned.begin(), assigned.end(), std::greater<>()); break;
            case Redistribute::Reverse:
                std::reverse(assigned.begin(), assigned.end()); break;
            case Redistribute::RotateLeft:
                std::rotate(assigned.begin(), assigned.begin() + 1, assigned.end());
                break;
            case Redistribute::RotateRight:
                std::rotate(assigned.rbegin(), assigned.rbegin() + 1, assigned.rend());
                break;
            case Redistribute::Mirror: {
                const double lo = *std::min_element(values.begin(), values.end());
                const double hi = *std::max_element(values.begin(), values.end());
                for (double& v : assigned) v = lo + hi - v;
                break;
            }
        }
        for (std::size_t i = 0; i < holders.size(); ++i) {
            if (desk.park.isParked(holders[i], a)) { ++r.skippedParked; continue; }
            setEntry(entries, holders[i], a, assigned[i]);
            ++r.applied;
        }
    });
}

// -------------------------------------------------------------------- facade
Prog3Desk::Prog3Desk() { encoders.buildFromGroups(groups); }
EditReport Prog3Desk::turnEncoderAt(std::size_t indexOnPage, int detents, bool fine) {
    const EncoderSlot* slot = encoders.slotAt(indexOnPage);
    if (!slot) { EditReport r; r.blind = desk.blind(); return r; }
    return turnEncoder(desk, *slot, detents, fine, sensitivity);
}
EditReport Prog3Desk::pushEncoderAt(std::size_t indexOnPage) {
    const EncoderSlot* slot = encoders.slotAt(indexOnPage);
    if (!slot) { EditReport r; r.blind = desk.blind(); return r; }
    return pushEncoder(desk, *slot);
}
std::vector<EncoderReadout> Prog3Desk::pageReadouts() const {
    std::vector<EncoderReadout> out;
    for (const EncoderSlot* slot : encoders.pageSlots())
        out.push_back(encoderReadout(desk, *slot));
    return out;
}
void Prog3Desk::rebuildEncoders() {
    std::string group;
    if (const EncoderBank* bank = encoders.activeBank()) group = bank->group;
    encoders.buildFromGroups(groups);
    if (!group.empty()) encoders.selectGroup(group);
}
StoreReport Prog3Desk::storePreset(const std::string& pool, int id,
                                   const PresetStoreOptions& options) {
    return presets.store(pool, id, desk, groups, options);
}
PresetRecallReport Prog3Desk::recallPreset(const std::string& pool, int id,
                                           const PresetRecallOptions& options) {
    return presets.recall(pool, id, desk, groups, options);
}
ResolvedMap Prog3Desk::resolve(const ValueMap& base, bool previewBlind) const {
    ResolvedMap resolved = desk.resolve(base, previewBlind);
    solo.applyTo(resolved);
    highlight.applyTo(resolved, desk.activeProgrammer().selection());
    // Park always wins, including over solo/highlight overlays.
    prog2::overlay(resolved, desk.park.values(), prog2::ValueLayer::Park, "park");
    return resolved;
}

// ------------------------------------------------------------- JSON (mini)
// Small self-contained JSON value/parser/writer for prog3 persistence.
namespace {
struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object } type = Type::Null;
    bool boolean = false;
    double number = 0.0;
    std::string string;
    std::vector<Json> array;
    std::map<std::string, Json> object;
    static Json makeBool(bool b) { Json j; j.type = Type::Bool; j.boolean = b; return j; }
    static Json makeNumber(double n) { Json j; j.type = Type::Number; j.number = n; return j; }
    static Json makeString(std::string s) {
        Json j; j.type = Type::String; j.string = std::move(s); return j;
    }
    static Json makeArray() { Json j; j.type = Type::Array; return j; }
    static Json makeObject() { Json j; j.type = Type::Object; return j; }
    const Json* get(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = object.find(key);
        return it == object.end() ? nullptr : &it->second;
    }
    std::string asString(const std::string& fallback = "") const {
        return type == Type::String ? string : fallback;
    }
    double asNumber(double fallback = 0.0) const {
        return type == Type::Number ? number : fallback;
    }
    bool asBool(bool fallback = false) const {
        return type == Type::Bool ? boolean : fallback;
    }
};
struct JsonParser {
    const char* p;
    const char* end;
    bool ok = true;
    void ws() { while (p < end && std::isspace(static_cast<unsigned char>(*p))) ++p; }
    bool consume(char c) {
        ws();
        if (p < end && *p == c) { ++p; return true; }
        return false;
    }
    Json parseValue() {
        ws();
        if (p >= end) { ok = false; return {}; }
        if (*p == '{') return parseObject();
        if (*p == '[') return parseArray();
        if (*p == '"') { Json j; j.type = Json::Type::String; j.string = parseString(); return j; }
        if (std::strncmp(p, "true", 4) == 0 && end - p >= 4) {
            p += 4; return Json::makeBool(true);
        }
        if (std::strncmp(p, "false", 5) == 0 && end - p >= 5) {
            p += 5; return Json::makeBool(false);
        }
        if (std::strncmp(p, "null", 4) == 0 && end - p >= 4) { p += 4; return {}; }
        char* numEnd = nullptr;
        const double v = std::strtod(p, &numEnd);
        if (numEnd == p) { ok = false; return {}; }
        p = numEnd;
        return Json::makeNumber(v);
    }
    std::string parseString() {
        std::string out;
        if (p >= end || *p != '"') { ok = false; return out; }
        ++p;
        while (p < end && *p != '"') {
            if (*p == '\\' && p + 1 < end) {
                ++p;
                switch (*p) {
                    case 'n': out += '\n'; break;
                    case 't': out += '\t'; break;
                    case 'r': out += '\r'; break;
                    case 'u': {
                        if (end - p < 5) { ok = false; return out; }
                        unsigned code = 0;
                        for (int i = 1; i <= 4; ++i) {
                            code <<= 4;
                            const char c = p[i];
                            if (c >= '0' && c <= '9') code += static_cast<unsigned>(c - '0');
                            else if (c >= 'a' && c <= 'f') code += static_cast<unsigned>(c - 'a' + 10);
                            else if (c >= 'A' && c <= 'F') code += static_cast<unsigned>(c - 'A' + 10);
                            else { ok = false; return out; }
                        }
                        p += 4;
                        if (code < 0x80) out += static_cast<char>(code);
                        else if (code < 0x800) {
                            out += static_cast<char>(0xC0 | (code >> 6));
                            out += static_cast<char>(0x80 | (code & 0x3F));
                        } else {
                            out += static_cast<char>(0xE0 | (code >> 12));
                            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                            out += static_cast<char>(0x80 | (code & 0x3F));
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
        if (p >= end) { ok = false; return out; }
        ++p;  // closing quote
        return out;
    }
    Json parseObject() {
        Json j = Json::makeObject();
        ++p;  // {
        if (consume('}')) return j;
        while (ok) {
            ws();
            std::string key = parseString();
            if (!ok || !consume(':')) { ok = false; return j; }
            j.object[key] = parseValue();
            if (consume('}')) return j;
            if (!consume(',')) { ok = false; return j; }
        }
        return j;
    }
    Json parseArray() {
        Json j = Json::makeArray();
        ++p;  // [
        if (consume(']')) return j;
        while (ok) {
            j.array.push_back(parseValue());
            if (consume(']')) return j;
            if (!consume(',')) { ok = false; return j; }
        }
        return j;
    }
};
std::optional<Json> parseJson(const std::string& text) {
    JsonParser parser{text.data(), text.data() + text.size(), true};
    Json value = parser.parseValue();
    parser.ws();
    if (!parser.ok || parser.p != parser.end) return std::nullopt;
    return value;
}
void dumpJson(const Json& j, std::string& out) {
    switch (j.type) {
        case Json::Type::Null: out += "null"; break;
        case Json::Type::Bool: out += j.boolean ? "true" : "false"; break;
        case Json::Type::Number: {
            if (!finite(j.number)) { out += "0"; break; }
            char buf[40];
            std::snprintf(buf, sizeof(buf), "%.17g", j.number);
            out += buf;
            break;
        }
        case Json::Type::String: {
            out += '"';
            for (char c : j.string) {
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
                        } else out += c;
                }
            }
            out += '"';
            break;
        }
        case Json::Type::Array: {
            out += '[';
            bool first = true;
            for (const auto& item : j.array) {
                if (!first) out += ',';
                first = false;
                dumpJson(item, out);
            }
            out += ']';
            break;
        }
        case Json::Type::Object: {
            out += '{';
            bool first = true;
            for (const auto& [key, item] : j.object) {
                if (!first) out += ',';
                first = false;
                dumpJson(Json::makeString(key), out);
                out += ':';
                dumpJson(item, out);
            }
            out += '}';
            break;
        }
    }
}
std::string dumpJson(const Json& j) { std::string out; dumpJson(j, out); return out; }
Json valuesToJson(const ValueMap& values) {
    Json obj = Json::makeObject();
    for (const auto& [id, attrs] : values) {
        Json inner = Json::makeObject();
        for (const auto& [a, v] : attrs) inner.object[a] = Json::makeNumber(v);
        obj.object[std::to_string(id)] = std::move(inner);
    }
    return obj;
}
std::optional<ValueMap> valuesFromJson(const Json& j) {
    if (j.type != Json::Type::Object) return std::nullopt;
    ValueMap out;
    for (const auto& [key, inner] : j.object) {
        char* endPtr = nullptr;
        const long id = std::strtol(key.c_str(), &endPtr, 10);
        if (endPtr == key.c_str() || *endPtr != '\0' ||
            inner.type != Json::Type::Object)
            return std::nullopt;
        for (const auto& [a, v] : inner.object) {
            if (v.type != Json::Type::Number) return std::nullopt;
            const std::string attr = prog2::normalizeAttr(a);
            if (!attr.empty())
                out[static_cast<FixtureId>(id)][attr] = prog2::clamp01(v.number);
        }
    }
    pruneEmptyValues(out);
    return out;
}
std::string sensitivityName(EncoderSensitivity s) {
    switch (s) {
        case EncoderSensitivity::Fine: return "fine";
        case EncoderSensitivity::Normal: return "normal";
        case EncoderSensitivity::Coarse: return "coarse";
    }
    return "normal";
}
} // namespace

std::string Prog3Desk::toJson() const {
    Json root = Json::makeObject();
    root.object["version"] = Json::makeNumber(1);
    if (auto deskJson = parseJson(desk.toJson()))
        root.object["desk"] = std::move(*deskJson);
    Json groupsArr = Json::makeArray();
    for (const auto& g : groups.list()) {
        Json item = Json::makeObject();
        item.object["name"] = Json::makeString(g.name);
        item.object["feature"] = Json::makeString(prog2::featureName(g.feature));
        item.object["tag"] = Json::makeString(g.tag);
        item.object["order"] = Json::makeNumber(g.order);
        item.object["builtin"] = Json::makeBool(g.builtin);
        Json attrs = Json::makeArray();
        for (const auto& a : g.attributes) attrs.array.push_back(Json::makeString(a));
        item.object["attributes"] = std::move(attrs);
        groupsArr.array.push_back(std::move(item));
    }
    root.object["groups"] = std::move(groupsArr);
    Json act = Json::makeObject();
    act.object["allActive"] = Json::makeBool(activation.allActive);
    Json actList = Json::makeArray();
    for (const auto& g : activation.active) actList.array.push_back(Json::makeString(g));
    act.object["active"] = std::move(actList);
    root.object["activation"] = std::move(act);

    Json enc = Json::makeObject();
    enc.object["perPage"] = Json::makeNumber(static_cast<double>(encoders.encodersPerPage()));
    enc.object["activeBank"] = Json::makeNumber(encoders.activeBankId().value_or(0));
    enc.object["page"] = Json::makeNumber(static_cast<double>(encoders.page()));
    Json banksArr = Json::makeArray();
    for (const auto& bank : encoders.list()) {
        Json item = Json::makeObject();
        item.object["id"] = Json::makeNumber(bank.id);
        item.object["name"] = Json::makeString(bank.name);
        item.object["group"] = Json::makeString(bank.group);
        Json slots = Json::makeArray();
        for (const auto& s : bank.slots) {
            Json slot = Json::makeObject();
            slot.object["attribute"] = Json::makeString(s.attribute);
            slot.object["label"] = Json::makeString(s.label);
            slot.object["group"] = Json::makeString(s.group);
            slot.object["step"] = Json::makeNumber(s.step);
            slot.object["fineDivisor"] = Json::makeNumber(s.fineDivisor);
            slot.object["acceleration"] = Json::makeNumber(s.acceleration);
            slot.object["min"] = Json::makeNumber(s.minValue);
            slot.object["max"] = Json::makeNumber(s.maxValue);
            slot.object["default"] = Json::makeNumber(s.defaultValue);
            slot.object["bipolar"] = Json::makeBool(s.bipolar);
            slot.object["wrap"] = Json::makeBool(s.wrap);
            slot.object["invert"] = Json::makeBool(s.invert);
            slot.object["push"] = Json::makeString(encoderPushName(s.push));
            slots.array.push_back(std::move(slot));
        }
        item.object["slots"] = std::move(slots);
        banksArr.array.push_back(std::move(item));
    }
    enc.object["banks"] = std::move(banksArr);
    root.object["encoders"] = std::move(enc);
    root.object["sensitivity"] = Json::makeString(sensitivityName(sensitivity));

    Json presetsArr = Json::makeArray();
    for (const auto& [key, poolMap] : presets.pools()) {
        (void)key;
        for (const auto& [id, p] : poolMap) {
            (void)id;
            Json item = Json::makeObject();
            item.object["pool"] = Json::makeString(p.group);
            item.object["id"] = Json::makeNumber(p.id);
            item.object["name"] = Json::makeString(p.name);
            item.object["scope"] = Json::makeString(presetScopeName(p.scope));
            item.object["values"] = valuesToJson(p.values);
            item.object["fade"] = Json::makeNumber(p.fade);
            item.object["delay"] = Json::makeNumber(p.delay);
            item.object["tag"] = Json::makeString(p.tag);
            item.object["locked"] = Json::makeBool(p.locked);
            presetsArr.array.push_back(std::move(item));
        }
    }
    root.object["presets"] = std::move(presetsArr);

    Json soloObj = Json::makeObject();
    soloObj.object["lowlight"] = Json::makeNumber(solo.lowlight);
    Json soloIds = Json::makeArray();
    for (FixtureId id : solo.ids()) soloIds.array.push_back(Json::makeNumber(id));
    soloObj.object["ids"] = std::move(soloIds);
    root.object["solo"] = std::move(soloObj);

    Json hl = Json::makeObject();
    hl.object["enabled"] = Json::makeBool(highlight.enabled());
    hl.object["current"] = Json::makeNumber(highlight.current().value_or(0));
    hl.object["mode"] = Json::makeString(highlightModeName(highlight.config.mode));
    hl.object["lowlight"] = Json::makeNumber(highlight.config.lowlight);
    hl.object["wrap"] = Json::makeBool(highlight.config.wrap);
    hl.object["pingPong"] = Json::makeBool(highlight.config.pingPong);
    hl.object["autoInterval"] = Json::makeNumber(highlight.config.autoInterval);
    Json hlValues = Json::makeObject();
    for (const auto& [a, v] : highlight.config.values)
        hlValues.object[a] = Json::makeNumber(v);
    hl.object["values"] = std::move(hlValues);
    root.object["highlight"] = std::move(hl);

    Json snaps = Json::makeArray();
    for (const auto& [name, snap] : blindWorkspace.snapshots()) {
        Json item = Json::makeObject();
        item.object["name"] = Json::makeString(name);
        Json sel = Json::makeArray();
        for (FixtureId id : snap.state.selection.ids())
            sel.array.push_back(Json::makeNumber(id));
        item.object["selection"] = std::move(sel);
        Json entries = Json::makeObject();
        for (const auto& [fid, attrs] : snap.state.entries) {
            Json inner = Json::makeObject();
            for (const auto& [a, e] : attrs) {
                Json entry = Json::makeObject();
                entry.object["value"] = Json::makeNumber(e.value);
                entry.object["fade"] = Json::makeNumber(e.fade);
                entry.object["delay"] = Json::makeNumber(e.delay);
                entry.object["active"] = Json::makeBool(e.active);
                inner.object[a] = std::move(entry);
            }
            entries.object[std::to_string(fid)] = std::move(inner);
        }
        item.object["entries"] = std::move(entries);
        snaps.array.push_back(std::move(item));
    }
    root.object["blindSnapshots"] = std::move(snaps);
    return dumpJson(root);
}

bool Prog3Desk::fromJson(const std::string& json, std::string* error) {
    auto fail = [&](const std::string& message) {
        if (error) *error = message;
        return false;
    };
    const auto parsed = parseJson(json);
    if (!parsed || parsed->type != Json::Type::Object)
        return fail("malformed JSON");
    const Json& root = *parsed;
    if (const Json* v = root.get("version");
        v && (v->type != Json::Type::Number || v->number != 1.0))
        return fail("unsupported version");

    // Build everything into temporaries; commit only on full success.
    Prog3Desk next;
    next.groups.clear();
    next.encoders.clear();
    next.presets.clear();

    if (const Json* deskJson = root.get("desk")) {
        std::string deskError;
        if (!next.desk.fromJson(dumpJson(*deskJson), &deskError))
            return fail("desk: " + deskError);
    }
    if (const Json* groupsArr = root.get("groups")) {
        if (groupsArr->type != Json::Type::Array) return fail("groups not an array");
        for (const auto& item : groupsArr->array) {
            AttributeGroup g;
            g.name = item.get("name") ? item.get("name")->asString() : "";
            g.tag = item.get("tag") ? item.get("tag")->asString() : "";
            g.order = static_cast<int>(item.get("order") ? item.get("order")->asNumber() : 0);
            g.builtin = item.get("builtin") && item.get("builtin")->asBool();
            const std::string feature =
                item.get("feature") ? item.get("feature")->asString() : "other";
            for (prog2::FeatureGroup f :
                 {prog2::FeatureGroup::Dimmer, prog2::FeatureGroup::Position,
                  prog2::FeatureGroup::Color, prog2::FeatureGroup::Beam,
                  prog2::FeatureGroup::Focus, prog2::FeatureGroup::Control,
                  prog2::FeatureGroup::Other})
                if (prog2::featureName(f) == lowerTrim(feature)) g.feature = f;
            if (const Json* attrs = item.get("attributes");
                attrs && attrs->type == Json::Type::Array)
                for (const auto& a : attrs->array) g.attributes.push_back(a.asString());
            if (!next.groups.add(g, true)) return fail("invalid attribute group");
        }
    }
    if (next.groups.size() == 0) next.groups = AttributeGroupRegistry::makeDefault();
    if (const Json* act = root.get("activation")) {
        next.activation.allActive =
            !act->get("allActive") || act->get("allActive")->asBool(true);
        if (const Json* list = act->get("active");
            list && list->type == Json::Type::Array)
            for (const auto& g : list->array)
                next.activation.active.insert(lowerTrim(g.asString()));
    }
    if (const Json* enc = root.get("encoders")) {
        const double perPage = enc->get("perPage") ? enc->get("perPage")->asNumber(4) : 4;
        if (perPage < 1 || perPage > 64) return fail("bad encodersPerPage");
        next.encoders.setEncodersPerPage(static_cast<std::size_t>(perPage));
        if (const Json* banksArr = enc->get("banks");
            banksArr && banksArr->type == Json::Type::Array) {
            for (const auto& item : banksArr->array) {
                EncoderBank bank;
                bank.id = static_cast<int>(item.get("id") ? item.get("id")->asNumber() : 0);
                bank.name = item.get("name") ? item.get("name")->asString() : "";
                bank.group = item.get("group") ? item.get("group")->asString() : "";
                if (const Json* slots = item.get("slots");
                    slots && slots->type == Json::Type::Array) {
                    for (const auto& s : slots->array) {
                        EncoderSlot slot;
                        slot.attribute = s.get("attribute") ? s.get("attribute")->asString() : "";
                        slot.label = s.get("label") ? s.get("label")->asString() : "";
                        slot.group = s.get("group") ? s.get("group")->asString() : "";
                        slot.step = s.get("step") ? s.get("step")->asNumber(0.01) : 0.01;
                        slot.fineDivisor = s.get("fineDivisor") ? s.get("fineDivisor")->asNumber(10) : 10;
                        slot.acceleration = s.get("acceleration") ? s.get("acceleration")->asNumber(0.15) : 0.15;
                        slot.minValue = s.get("min") ? s.get("min")->asNumber(0) : 0;
                        slot.maxValue = s.get("max") ? s.get("max")->asNumber(1) : 1;
                        slot.defaultValue = s.get("default") ? s.get("default")->asNumber(0) : 0;
                        slot.bipolar = s.get("bipolar") && s.get("bipolar")->asBool();
                        slot.wrap = s.get("wrap") && s.get("wrap")->asBool();
                        slot.invert = s.get("invert") && s.get("invert")->asBool();
                        slot.push = encoderPushFromName(
                                        s.get("push") ? s.get("push")->asString() : "reset")
                                        .value_or(EncoderPush::ResetDefault);
                        bank.slots.push_back(std::move(slot));
                    }
                }
                if (!next.encoders.addBank(std::move(bank), true))
                    return fail("invalid encoder bank");
            }
        }
        const int activeBank =
            static_cast<int>(enc->get("activeBank") ? enc->get("activeBank")->asNumber() : 0);
        if (activeBank > 0) next.encoders.selectBank(activeBank);
        const double page = enc->get("page") ? enc->get("page")->asNumber() : 0;
        if (page >= 0) next.encoders.setPage(static_cast<std::size_t>(page));
    }
    if (next.encoders.bankCount() == 0) next.encoders.buildFromGroups(next.groups);
    if (const Json* sens = root.get("sensitivity")) {
        const std::string s = lowerTrim(sens->asString("normal"));
        next.sensitivity = s == "fine" ? EncoderSensitivity::Fine
                           : s == "coarse" ? EncoderSensitivity::Coarse
                                           : EncoderSensitivity::Normal;
    }
    if (const Json* presetsArr = root.get("presets")) {
        if (presetsArr->type != Json::Type::Array) return fail("presets not an array");
        for (const auto& item : presetsArr->array) {
            Preset p;
            p.id = static_cast<int>(item.get("id") ? item.get("id")->asNumber() : 0);
            p.name = item.get("name") ? item.get("name")->asString() : "";
            p.group = item.get("pool") ? item.get("pool")->asString() : "";
            p.scope = presetScopeFromName(
                          item.get("scope") ? item.get("scope")->asString() : "selective")
                          .value_or(PresetScope::Selective);
            p.fade = item.get("fade") ? item.get("fade")->asNumber() : 0;
            p.delay = item.get("delay") ? item.get("delay")->asNumber() : 0;
            p.tag = item.get("tag") ? item.get("tag")->asString() : "";
            p.locked = item.get("locked") && item.get("locked")->asBool();
            const Json* values = item.get("values");
            if (!values) return fail("preset without values");
            auto parsedValues = valuesFromJson(*values);
            if (!parsedValues) return fail("bad preset values");
            p.values = std::move(*parsedValues);
            const bool locked = p.locked;
            p.locked = false;
            StoreReport stored = next.presets.storeValues(
                p.group, p, next.groups, StoreMode::Overwrite);
            if (!stored.ok) return fail("preset store: " + stored.message);
            if (locked) next.presets.setLocked(p.group, p.id, true);
        }
    }
    if (const Json* soloObj = root.get("solo")) {
        next.solo.lowlight =
            prog2::clamp01(soloObj->get("lowlight") ? soloObj->get("lowlight")->asNumber() : 0);
        std::vector<FixtureId> ids;
        if (const Json* list = soloObj->get("ids");
            list && list->type == Json::Type::Array)
            for (const auto& v : list->array)
                ids.push_back(static_cast<FixtureId>(v.asNumber()));
        next.solo.set(ids);
    }
    if (const Json* hl = root.get("highlight")) {
        const std::string mode =
            lowerTrim(hl->get("mode") ? hl->get("mode")->asString() : "highlight");
        next.highlight.config.mode = mode == "solo" ? HighlightMode::Solo
                                     : mode == "lowlight" ? HighlightMode::Lowlight
                                                          : HighlightMode::Highlight;
        next.highlight.config.lowlight =
            prog2::clamp01(hl->get("lowlight") ? hl->get("lowlight")->asNumber() : 0);
        next.highlight.config.wrap = !hl->get("wrap") || hl->get("wrap")->asBool(true);
        next.highlight.config.pingPong = hl->get("pingPong") && hl->get("pingPong")->asBool();
        next.highlight.config.autoInterval =
            std::max(0.0, hl->get("autoInterval") ? hl->get("autoInterval")->asNumber() : 0);
        if (const Json* values = hl->get("values");
            values && values->type == Json::Type::Object) {
            next.highlight.config.values.clear();
            for (const auto& [a, v] : values->object)
                if (v.type == Json::Type::Number)
                    next.highlight.config.values[prog2::normalizeAttr(a)] =
                        prog2::clamp01(v.number);
        }
        const int current =
            static_cast<int>(hl->get("current") ? hl->get("current")->asNumber() : 0);
        if (hl->get("enabled") && hl->get("enabled")->asBool() && current > 0)
            next.highlight.setCurrent(current);
    }
    if (const Json* snaps = root.get("blindSnapshots")) {
        if (snaps->type != Json::Type::Array) return fail("blindSnapshots not an array");
        std::map<std::string, BlindWorkspace::Snapshot> restored;
        for (const auto& item : snaps->array) {
            BlindWorkspace::Snapshot snap;
            snap.name = trim(item.get("name") ? item.get("name")->asString() : "");
            if (snap.name.empty()) return fail("snapshot without name");
            std::vector<FixtureId> sel;
            if (const Json* list = item.get("selection");
                list && list->type == Json::Type::Array)
                for (const auto& v : list->array)
                    sel.push_back(static_cast<FixtureId>(v.asNumber()));
            snap.state.selection.set(sel);
            if (const Json* entries = item.get("entries");
                entries && entries->type == Json::Type::Object) {
                for (const auto& [key, inner] : entries->object) {
                    char* endPtr = nullptr;
                    const long fid = std::strtol(key.c_str(), &endPtr, 10);
                    if (endPtr == key.c_str() || *endPtr != '\0' || fid <= 0 ||
                        inner.type != Json::Type::Object)
                        return fail("bad snapshot entries");
                    for (const auto& [a, e] : inner.object) {
                        prog2::AttrEntry entry;
                        entry.value = prog2::clamp01(
                            e.get("value") ? e.get("value")->asNumber() : 0);
                        entry.fade = prog2::clampTime(
                            e.get("fade") ? e.get("fade")->asNumber() : 0);
                        entry.delay = prog2::clampTime(
                            e.get("delay") ? e.get("delay")->asNumber() : 0);
                        entry.active = !e.get("active") || e.get("active")->asBool(true);
                        snap.state.entries[static_cast<FixtureId>(fid)]
                                          [prog2::normalizeAttr(a)] = entry;
                    }
                }
            }
            restored[snap.name] = std::move(snap);
        }
        next.blindWorkspace.setSnapshots(std::move(restored));
    }

    desk = std::move(next.desk);
    groups = std::move(next.groups);
    activation = std::move(next.activation);
    encoders = std::move(next.encoders);
    presets = std::move(next.presets);
    blindWorkspace = std::move(next.blindWorkspace);
    highlight = std::move(next.highlight);
    solo = std::move(next.solo);
    sensitivity = next.sensitivity;
    if (error) error->clear();
    return true;
}

} // namespace lumen::prog3

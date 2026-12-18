#include "lumen/playinter/playinter.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <utility>

namespace lumen::playinter {
namespace {

std::string lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
bool containsCI(std::string_view hay, std::string_view needle) {
    return lower(hay).find(lower(needle)) != std::string::npos;
}
bool equalCI(std::string_view a, std::string_view b) { return lower(a) == lower(b); }
bool finiteIn(double v, double lo, double hi) {
    return std::isfinite(v) && v >= lo && v <= hi;
}
double clampLevel(double v) { return std::clamp(v, 0.0, 100.0); }

std::string escapeField(std::string_view s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '%': out += "%25"; break;
            case '|': out += "%7C"; break;
            case ',': out += "%2C"; break;
            case '\n': out += "%0A"; break;
            case '\r': out += "%0D"; break;
            default: out += c;
        }
    }
    return out;
}
std::optional<std::string> unescapeField(std::string_view s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') { out += s[i]; continue; }
        if (i + 2 >= s.size()) return std::nullopt;
        const std::string hex(s.substr(i + 1, 2));
        char* end = nullptr;
        const long v = std::strtol(hex.c_str(), &end, 16);
        if (!end || *end != '\0' || v < 0 || v > 255) return std::nullopt;
        out += static_cast<char>(v);
        i += 2;
    }
    return out;
}
std::vector<std::string> split(std::string_view s, char delim) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        const std::size_t pos = s.find(delim, start);
        if (pos == std::string_view::npos) { out.emplace_back(s.substr(start)); break; }
        out.emplace_back(s.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}
std::uint32_t checksum(std::string_view s) { // FNV-1a
    std::uint32_t h = 2166136261u;
    for (unsigned char c : s) { h ^= c; h *= 16777619u; }
    return h;
}
std::string fmt(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
std::optional<double> parseDouble(std::string_view s) {
    if (s.empty()) return std::nullopt;
    const std::string str(s);
    char* end = nullptr;
    const double v = std::strtod(str.c_str(), &end);
    if (!end || *end != '\0' || !std::isfinite(v)) return std::nullopt;
    return v;
}
std::optional<int> parseInt(std::string_view s) {
    const auto v = parseDouble(s);
    if (!v || std::floor(*v) != *v || *v < -1000000 || *v > 1000000) return std::nullopt;
    return static_cast<int>(*v);
}

} // namespace

std::string kindName(Kind kind) {
    switch (kind) {
        case Kind::Fader: return "fader";
        case Kind::Button: return "button";
        case Kind::Encoder: return "encoder";
        case Kind::Master: return "master";
        case Kind::GroupMaster: return "group-master";
        case Kind::Effect: return "effect";
    }
    return "fader";
}
std::optional<Kind> parseKind(std::string_view text) {
    for (Kind k : {Kind::Fader, Kind::Button, Kind::Encoder, Kind::Master,
                   Kind::GroupMaster, Kind::Effect})
        if (equalCI(text, kindName(k))) return k;
    return std::nullopt;
}
std::string stateName(State state) {
    switch (state) {
        case State::Off: return "off";
        case State::On: return "on";
        case State::Paused: return "paused";
        case State::Flashing: return "flashing";
    }
    return "off";
}
std::optional<State> parseState(std::string_view text) {
    for (State s : {State::Off, State::On, State::Paused, State::Flashing})
        if (equalCI(text, stateName(s))) return s;
    return std::nullopt;
}
bool validEntry(const Entry& e) {
    if (e.id.empty() || e.name.empty()) return false;
    if (e.page < 1 || e.page > 999 || e.slot < 1 || e.slot > 999) return false;
    if (!finiteIn(e.level, 0.0, 100.0)) return false;
    if (e.priority < -100 || e.priority > 100) return false;
    if (e.fadeMs < 0 || e.fadeMs > 600000) return false;
    if (!finiteIn(e.rate, 0.01, 10.0)) return false;
    for (const auto& t : e.tags) if (t.empty()) return false;
    return true;
}

// --- history ---------------------------------------------------------------
Registry::Snapshot Registry::snapshot() const { return {entries_, selection_, focus_}; }
void Registry::restore(const Snapshot& s) {
    entries_ = s.entries; selection_ = s.selection; focus_ = s.focus;
}
void Registry::pushHistory() {
    undo_.push_back(snapshot());
    if (undo_.size() > 100) undo_.erase(undo_.begin());
    redo_.clear();
}
bool Registry::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(snapshot());
    restore(undo_.back());
    undo_.pop_back();
    return true;
}
bool Registry::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(snapshot());
    restore(redo_.back());
    redo_.pop_back();
    return true;
}

// --- CRUD ------------------------------------------------------------------
std::optional<std::size_t> Registry::indexOf(std::string_view id) const {
    for (std::size_t i = 0; i < entries_.size(); ++i)
        if (entries_[i].id == id) return i;
    return std::nullopt;
}
Entry* Registry::findMut(std::string_view id) {
    const auto i = indexOf(id);
    return i ? &entries_[*i] : nullptr;
}
const Entry* Registry::find(std::string_view id) const {
    const auto i = indexOf(id);
    return i ? &entries_[*i] : nullptr;
}
bool Registry::add(Entry entry) {
    if (!validEntry(entry) || find(entry.id)) return false;
    pushHistory();
    entries_.push_back(std::move(entry));
    return true;
}
bool Registry::remove(std::string_view id) {
    const auto i = indexOf(id);
    if (!i || entries_[*i].locked) return false;
    pushHistory();
    entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(*i));
    selection_.erase(std::remove(selection_.begin(), selection_.end(), std::string(id)),
                     selection_.end());
    if (focus_ == id) focus_.clear();
    return true;
}
bool Registry::rename(std::string_view id, std::string name) {
    Entry* e = findMut(id);
    if (!e || e->locked || name.empty()) return false;
    pushHistory();
    e->name = std::move(name);
    return true;
}
bool Registry::duplicate(std::string_view id, std::string newId) {
    const Entry* src = find(id);
    if (!src || newId.empty() || find(newId)) return false;
    Entry copy = *src;
    copy.id = std::move(newId);
    copy.state = State::Off; // duplicates never start live
    copy.level = 0.0;
    pushHistory();
    entries_.push_back(std::move(copy));
    return true;
}
std::vector<std::string> Registry::ids() const {
    std::vector<std::string> out;
    for (const auto& e : entries_) out.push_back(e.id);
    return out;
}
int Registry::activeCount() const {
    int n = 0;
    for (const auto& e : entries_) if (e.state != State::Off) ++n;
    return n;
}
double Registry::highestLevel() const {
    double best = 0.0;
    for (const auto& e : entries_)
        if (e.state != State::Off) best = std::max(best, e.level);
    return best;
}

// --- search ----------------------------------------------------------------
std::vector<std::string> Registry::search(const Filter& f) const {
    std::vector<const Entry*> hits;
    for (const auto& e : entries_) {
        if (f.page && e.page != *f.page) continue;
        if (f.kind && e.kind != *f.kind) continue;
        if (f.state && e.state != *f.state) continue;
        if (f.activeOnly && e.state == State::Off) continue;
        if (f.pinnedOnly && !e.pinned) continue;
        if (!f.tag.empty() &&
            std::none_of(e.tags.begin(), e.tags.end(),
                         [&](const std::string& t) { return equalCI(t, f.tag); }))
            continue;
        if (!f.query.empty()) {
            bool hit = containsCI(e.id, f.query) || containsCI(e.name, f.query) ||
                       containsCI(e.cueList, f.query);
            if (!hit)
                hit = std::any_of(e.tags.begin(), e.tags.end(), [&](const std::string& t) {
                    return containsCI(t, f.query);
                });
            if (!hit) continue;
        }
        hits.push_back(&e);
    }
    if (f.sortByName)
        std::stable_sort(hits.begin(), hits.end(), [](const Entry* a, const Entry* b) {
            return lower(a->name) < lower(b->name);
        });
    std::vector<std::string> out;
    for (const Entry* e : hits) out.push_back(e->id);
    return out;
}

// --- selection / focus -----------------------------------------------------
bool Registry::isSelected(std::string_view id) const {
    return std::find(selection_.begin(), selection_.end(), id) != selection_.end();
}
bool Registry::select(std::string_view id, bool additive) {
    if (!find(id)) return false;
    if (!additive) selection_.clear();
    if (!isSelected(id)) selection_.emplace_back(id);
    focus_ = std::string(id);
    return true;
}
bool Registry::toggle(std::string_view id) {
    if (!find(id)) return false;
    if (isSelected(id))
        selection_.erase(std::remove(selection_.begin(), selection_.end(), std::string(id)),
                         selection_.end());
    else
        selection_.emplace_back(id);
    focus_ = std::string(id);
    return true;
}
int Registry::selectAll(const Filter& filter) {
    selection_ = search(filter);
    return static_cast<int>(selection_.size());
}
int Registry::selectRange(std::string_view anchorId, std::string_view targetId) {
    const auto a = indexOf(anchorId);
    const auto b = indexOf(targetId);
    if (!a || !b) return 0;
    const std::size_t lo = std::min(*a, *b), hi = std::max(*a, *b);
    selection_.clear();
    for (std::size_t i = lo; i <= hi; ++i) selection_.push_back(entries_[i].id);
    focus_ = std::string(targetId);
    return static_cast<int>(selection_.size());
}
int Registry::invertSelection() {
    std::vector<std::string> next;
    for (const auto& e : entries_)
        if (!isSelected(e.id)) next.push_back(e.id);
    selection_ = std::move(next);
    return static_cast<int>(selection_.size());
}
std::vector<std::string> Registry::selection() const {
    std::vector<std::string> out;
    for (const auto& e : entries_)
        if (isSelected(e.id)) out.push_back(e.id);
    return out;
}
bool Registry::setFocus(std::string_view id) {
    if (!find(id)) return false;
    focus_ = std::string(id);
    return true;
}
std::string Registry::moveFocus(int delta) {
    if (entries_.empty()) return "";
    const auto cur = indexOf(focus_);
    const long long n = static_cast<long long>(entries_.size());
    long long next = cur ? static_cast<long long>(*cur) + delta : (delta < 0 ? n - 1 : 0);
    next = ((next % n) + n) % n;
    focus_ = entries_[static_cast<std::size_t>(next)].id;
    return focus_;
}

// --- single playback -------------------------------------------------------
bool Registry::go(std::string_view id) {
    Entry* e = findMut(id);
    if (!e || e->locked) return false;
    pushHistory();
    e->state = State::On;
    if (e->level <= 0.0) e->level = 100.0;
    return true;
}
bool Registry::pause(std::string_view id) {
    Entry* e = findMut(id);
    if (!e || e->locked || e->state == State::Off || e->state == State::Paused) return false;
    pushHistory();
    e->state = State::Paused;
    return true;
}
bool Registry::release(std::string_view id) {
    Entry* e = findMut(id);
    if (!e || e->locked) return false;
    pushHistory();
    e->state = State::Off;
    e->level = 0.0;
    return true;
}
bool Registry::flash(std::string_view id, bool on) {
    Entry* e = findMut(id);
    if (!e || e->locked) return false;
    if (on == (e->state == State::Flashing)) return false;
    pushHistory();
    if (on) {
        e->state = State::Flashing;
        if (e->level <= 0.0) e->level = 100.0;
    } else {
        e->state = State::Off;
        e->level = 0.0;
    }
    return true;
}
bool Registry::setLevel(std::string_view id, double level) {
    Entry* e = findMut(id);
    if (!e || e->locked || !std::isfinite(level)) return false;
    pushHistory();
    e->level = clampLevel(level);
    if (e->level > 0.0 && e->state == State::Off) e->state = State::On;
    if (e->level == 0.0 && e->state == State::On) e->state = State::Off;
    return true;
}
bool Registry::nudgeLevel(std::string_view id, double delta) {
    const Entry* e = find(id);
    if (!e || !std::isfinite(delta)) return false;
    return setLevel(id, e->level + delta);
}

// --- batch -----------------------------------------------------------------
// Batch ops mutate through a history snapshot taken once, not per entry:
// implement directly instead of via single ops.
#define PLAYINTER_BATCH(ids, body)                                              \
    BatchResult r;                                                              \
    bool pushed = false;                                                        \
    for (const auto& id : (ids)) {                                              \
        Entry* e = findMut(id);                                                 \
        if (!e) { ++r.missing; continue; }                                      \
        if (e->locked) { ++r.skippedLocked; continue; }                         \
        if (!pushed) { pushHistory(); pushed = true; }                          \
        body;                                                                   \
        ++r.changed;                                                            \
    }                                                                           \
    return r

BatchResult Registry::batchSetState(const std::vector<std::string>& ids, State state) {
    PLAYINTER_BATCH(ids, {
        e->state = state;
        if (state == State::Off) e->level = 0.0;
        if ((state == State::On || state == State::Flashing) && e->level <= 0.0)
            e->level = 100.0;
    });
}
BatchResult Registry::batchSetLevel(const std::vector<std::string>& ids, double level) {
    if (!std::isfinite(level)) return {0, static_cast<int>(ids.size()), 0};
    PLAYINTER_BATCH(ids, {
        e->level = clampLevel(level);
        if (e->level > 0.0 && e->state == State::Off) e->state = State::On;
        if (e->level == 0.0 && e->state == State::On) e->state = State::Off;
    });
}
BatchResult Registry::batchNudgeLevel(const std::vector<std::string>& ids, double delta) {
    if (!std::isfinite(delta)) return {0, static_cast<int>(ids.size()), 0};
    PLAYINTER_BATCH(ids, {
        e->level = clampLevel(e->level + delta);
        if (e->level > 0.0 && e->state == State::Off) e->state = State::On;
        if (e->level == 0.0 && e->state == State::On) e->state = State::Off;
    });
}
BatchResult Registry::batchSetPriority(const std::vector<std::string>& ids, int priority) {
    PLAYINTER_BATCH(ids, { e->priority = std::clamp(priority, -100, 100); });
}
BatchResult Registry::batchAddTag(const std::vector<std::string>& ids, std::string tag) {
    if (tag.empty()) return {0, static_cast<int>(ids.size()), 0};
    PLAYINTER_BATCH(ids, {
        if (std::none_of(e->tags.begin(), e->tags.end(),
                         [&](const std::string& t) { return equalCI(t, tag); }))
            e->tags.push_back(tag);
    });
}
BatchResult Registry::batchRemoveTag(const std::vector<std::string>& ids,
                                     std::string_view tag) {
    PLAYINTER_BATCH(ids, {
        e->tags.erase(std::remove_if(e->tags.begin(), e->tags.end(),
                                     [&](const std::string& t) { return equalCI(t, tag); }),
                      e->tags.end());
    });
}
BatchResult Registry::batchMovePage(const std::vector<std::string>& ids, int page) {
    if (page < 1 || page > 999) return {0, static_cast<int>(ids.size()), 0};
    PLAYINTER_BATCH(ids, { e->page = page; });
}
BatchResult Registry::batchPrefixName(const std::vector<std::string>& ids,
                                      std::string_view prefix) {
    PLAYINTER_BATCH(ids, { e->name = std::string(prefix) + e->name; });
}
#undef PLAYINTER_BATCH

BatchResult Registry::batchDelete(const std::vector<std::string>& ids) {
    BatchResult r;
    bool pushed = false;
    for (const auto& id : ids) {
        const auto i = indexOf(id);
        if (!i) { ++r.missing; continue; }
        if (entries_[*i].locked) { ++r.skippedLocked; continue; }
        if (!pushed) { pushHistory(); pushed = true; }
        entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(*i));
        selection_.erase(std::remove(selection_.begin(), selection_.end(), id),
                         selection_.end());
        if (focus_ == id) focus_.clear();
        ++r.changed;
    }
    return r;
}
BatchResult Registry::releaseAll() {
    BatchResult r;
    bool pushed = false;
    for (auto& e : entries_) {
        if (e.state == State::Off) continue;
        if (e.locked) { ++r.skippedLocked; continue; }
        if (!pushed) { pushHistory(); pushed = true; }
        e.state = State::Off;
        e.level = 0.0;
        ++r.changed;
    }
    return r;
}

// --- clipboard / reorder / context -----------------------------------------
int Registry::copySelection() {
    clipboard_.clear();
    for (const auto& id : selection())
        if (const Entry* e = find(id)) clipboard_.push_back(*e);
    return static_cast<int>(clipboard_.size());
}
int Registry::paste() {
    if (clipboard_.empty()) return 0;
    pushHistory();
    int pasted = 0;
    std::vector<std::string> newSelection;
    for (Entry e : clipboard_) {
        std::string base = e.id + "-copy";
        std::string candidate = base;
        for (int n = 2; find(candidate); ++n) candidate = base + std::to_string(n);
        e.id = candidate;
        e.state = State::Off;
        e.level = 0.0;
        entries_.push_back(e);
        newSelection.push_back(candidate);
        ++pasted;
    }
    selection_ = std::move(newSelection);
    if (!selection_.empty()) focus_ = selection_.front();
    return pasted;
}
bool Registry::move(std::string_view id, std::size_t newIndex) {
    const auto i = indexOf(id);
    if (!i || newIndex >= entries_.size()) return false;
    if (*i == newIndex) return true;
    pushHistory();
    Entry e = entries_[*i];
    entries_.erase(entries_.begin() + static_cast<std::ptrdiff_t>(*i));
    entries_.insert(entries_.begin() + static_cast<std::ptrdiff_t>(newIndex), std::move(e));
    return true;
}
std::vector<std::string> Registry::contextActions() const {
    if (selection_.empty()) return {"select-all", "paste"};
    bool anyActive = false, anyLocked = false;
    for (const auto& id : selection()) {
        const Entry* e = find(id);
        if (!e) continue;
        if (e->state != State::Off) anyActive = true;
        if (e->locked) anyLocked = true;
    }
    std::vector<std::string> out = {"go", "flash", "set-level", "copy", "duplicate",
                                    "rename", "move-page", "toggle-pinned"};
    if (anyActive) { out.push_back("pause"); out.push_back("release"); }
    if (!anyLocked) out.push_back("delete");
    return out;
}

// --- input classification ----------------------------------------------------
KeyAction Registry::keyAction(std::string_view key, bool ctrl, bool shift) {
    const std::string k = lower(key);
    if (ctrl && k == "a") return KeyAction::SelectAll;
    if (ctrl && k == "c") return KeyAction::Copy;
    if (ctrl && k == "v") return KeyAction::Paste;
    if (ctrl && k == "d") return KeyAction::Duplicate;
    if (k == "delete" || k == "backspace") return KeyAction::Delete;
    if (k == "f2") return KeyAction::Rename;
    if (k == "escape") return KeyAction::ClearSelection;
    if (k == "tab") return shift ? KeyAction::FocusPrev : KeyAction::FocusNext;
    if (k == "arrowright" || k == "arrowdown") return KeyAction::FocusNext;
    if (k == "arrowleft" || k == "arrowup") return KeyAction::FocusPrev;
    if (k == "space" || k == "enter" || k == "g") return KeyAction::Go;
    if (k == "p") return KeyAction::Pause;
    if (k == "f") return KeyAction::Flash;
    if (k == "r" || k == "0") return KeyAction::Release;
    if (k == "b") return KeyAction::TogglePinned;
    return KeyAction::None;
}
Gesture Registry::classifyGesture(int durationMs, double distancePx, int pointers) {
    if (pointers >= 2) return Gesture::Pinch;
    if (pointers < 1 || durationMs < 0 || !std::isfinite(distancePx) || distancePx < 0)
        return Gesture::None;
    if (distancePx > 24.0) return Gesture::Drag;      // fader drag / reorder
    if (durationMs >= 500) return Gesture::LongPress; // flash / context menu
    if (durationMs >= 30) return Gesture::Tap;        // go
    return Gesture::None;
}
double Registry::wheelLevelDelta(int wheelSteps, bool fine) {
    return wheelSteps * (fine ? 0.5 : 5.0);
}

// --- accessibility -----------------------------------------------------------
std::vector<A11yNode> Registry::a11yNodes() const {
    std::vector<A11yNode> out;
    for (const auto& e : entries_) {
        A11yNode node;
        node.id = e.id;
        node.label = e.name;
        node.role = (e.kind == Kind::Fader || e.kind == Kind::Master ||
                     e.kind == Kind::GroupMaster)
                        ? "slider"
                        : "button";
        node.description = "page " + std::to_string(e.page) + " slot " +
                           std::to_string(e.slot) + ", " + kindName(e.kind) + ", " +
                           stateName(e.state) + ", level " +
                           std::to_string(static_cast<int>(std::lround(e.level))) + "%" +
                           (e.cueList.empty() ? "" : ", cue list " + e.cueList) +
                           (e.locked ? ", locked" : "");
        node.focusable = true;
        node.selected = isSelected(e.id);
        node.value = e.level;
        out.push_back(std::move(node));
    }
    return out;
}
std::string Registry::announceSelection() const {
    const auto sel = selection();
    if (sel.empty()) return "No executor selected";
    if (sel.size() == 1) {
        const Entry* e = find(sel.front());
        return e ? "Selected " + e->name + ", " + stateName(e->state) : "No executor selected";
    }
    return std::to_string(sel.size()) + " executors selected, " +
           std::to_string(activeCount()) + " active";
}

// --- AI hooks ------------------------------------------------------------------
Intent Registry::proposeGo(std::string_view id) const {
    Intent intent;
    const Entry* e = find(id);
    if (!e) {
        intent.explanation = "unknown executor";
        return intent;
    }
    if (e->locked) {
        intent.explanation = "executor is locked";
        intent.confidence = 0.1;
        return intent;
    }
    intent.valid = true;
    intent.confidence = e->state == State::On ? 0.5 : 0.85;
    intent.explanation = "preview: GO " + e->name + " on page " + std::to_string(e->page) +
                         (e->cueList.empty() ? "" : " (" + e->cueList + ")") +
                         "; physical output blocked in demo";
    return intent;
}
void Registry::teach(bool accepted, bool edited) {
    if (accepted) ++teach_.accepted; else ++teach_.rejected;
    if (edited) ++teach_.edited;
}

// --- codec ---------------------------------------------------------------------
std::string Registry::encode() const {
    std::string body = "LUMEN-PLAYINTER-1\n";
    body += "focus|" + escapeField(focus_) + "\n";
    body += "selection";
    for (const auto& id : selection()) body += "|" + escapeField(id);
    body += "\n";
    for (const auto& e : entries_) {
        body += "entry|" + escapeField(e.id) + "|" + escapeField(e.name) + "|" +
                escapeField(e.cueList) + "|" + kindName(e.kind) + "|" + stateName(e.state) +
                "|" + std::to_string(e.page) + "|" + std::to_string(e.slot) + "|" +
                (e.pinned ? "1" : "0") + "|" + (e.locked ? "1" : "0") + "|" + fmt(e.level) +
                "|" + std::to_string(e.priority) + "|" + std::to_string(e.fadeMs) + "|" +
                fmt(e.rate) + "|";
        for (std::size_t i = 0; i < e.tags.size(); ++i) {
            if (i) body += ",";
            body += escapeField(e.tags[i]);
        }
        body += "\n";
    }
    char tail[32];
    std::snprintf(tail, sizeof tail, "checksum|%08x\n", checksum(body));
    return body + tail;
}
bool Registry::decode(std::string_view text) {
    const std::string all(text);
    const std::size_t marker = all.rfind("checksum|");
    if (marker == std::string::npos) return false;
    const std::string body = all.substr(0, marker);
    std::string tail = all.substr(marker + 9);
    while (!tail.empty() && (tail.back() == '\n' || tail.back() == '\r')) tail.pop_back();
    char expected[16];
    std::snprintf(expected, sizeof expected, "%08x", checksum(body));
    if (tail != expected) return false;

    const auto lines = split(body, '\n');
    if (lines.empty() || lines[0] != "LUMEN-PLAYINTER-1") return false;
    Registry tmp;
    std::vector<std::string> sel;
    std::string focus;
    for (std::size_t li = 1; li < lines.size(); ++li) {
        const std::string& line = lines[li];
        if (line.empty()) continue;
        const auto parts = split(line, '|');
        if (parts[0] == "focus" && parts.size() == 2) {
            const auto v = unescapeField(parts[1]);
            if (!v) return false;
            focus = *v;
        } else if (parts[0] == "selection") {
            for (std::size_t i = 1; i < parts.size(); ++i) {
                const auto v = unescapeField(parts[i]);
                if (!v) return false;
                sel.push_back(*v);
            }
        } else if (parts[0] == "entry" && parts.size() == 15) {
            Entry e;
            const auto id = unescapeField(parts[1]);
            const auto name = unescapeField(parts[2]);
            const auto cue = unescapeField(parts[3]);
            const auto kind = parseKind(parts[4]);
            const auto state = parseState(parts[5]);
            const auto page = parseInt(parts[6]);
            const auto slot = parseInt(parts[7]);
            const auto level = parseDouble(parts[10]);
            const auto priority = parseInt(parts[11]);
            const auto fade = parseInt(parts[12]);
            const auto rate = parseDouble(parts[13]);
            if (!id || !name || !cue || !kind || !state || !page || !slot || !level ||
                !priority || !fade || !rate)
                return false;
            if ((parts[8] != "0" && parts[8] != "1") ||
                (parts[9] != "0" && parts[9] != "1"))
                return false;
            e.id = *id; e.name = *name; e.cueList = *cue;
            e.kind = *kind; e.state = *state;
            e.page = *page; e.slot = *slot;
            e.pinned = parts[8] == "1"; e.locked = parts[9] == "1";
            e.level = *level; e.priority = *priority; e.fadeMs = *fade; e.rate = *rate;
            if (!parts[14].empty())
                for (const auto& raw : split(parts[14], ',')) {
                    const auto tag = unescapeField(raw);
                    if (!tag) return false;
                    e.tags.push_back(*tag);
                }
            if (!tmp.add(std::move(e))) return false;
        } else {
            return false;
        }
    }
    for (const auto& id : sel)
        if (!tmp.find(id)) return false;
    if (!focus.empty() && !tmp.find(focus)) return false;
    tmp.selection_ = sel;
    tmp.focus_ = focus;
    tmp.undo_.clear();
    tmp.redo_.clear();
    *this = std::move(tmp);
    return true;
}

} // namespace lumen::playinter

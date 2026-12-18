#include "lumen/core/console.hpp"
#include "lumen/core/dmx_engine.hpp"
#include "lumen/core/fixture.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <limits>
#include <set>
#include <sstream>

namespace lumen::core {
namespace {
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
std::string upper(std::string s) {
    for (char& c : s) c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    return s;
}
} // namespace

// ---- Programmer ----
void Programmer::select(const std::vector<int>& ids, bool append) {
    if (!append) selection_.clear();
    for (int id : ids)
        if (id > 0 && !isSelected(id)) selection_.push_back(id);
}
void Programmer::deselect(const std::vector<int>& ids) {
    selection_.erase(std::remove_if(selection_.begin(), selection_.end(),
        [&](int id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }),
        selection_.end());
}
bool Programmer::isSelected(int id) const {
    return std::find(selection_.begin(), selection_.end(), id) != selection_.end();
}
std::size_t Programmer::setAttribute(const std::string& attribute, double v01) {
    for (int id : selection_) setAttribute(id, attribute, v01);
    return selection_.size();
}
void Programmer::setAttribute(int fixtureId, const std::string& attribute, double v01) {
    if (fixtureId > 0 && !attribute.empty())
        values_[fixtureId][upper(attribute)] = clamp01(v01);
}
void Programmer::releaseAttribute(int fixtureId, const std::string& attribute) {
    auto it = values_.find(fixtureId);
    if (it == values_.end()) return;
    it->second.erase(upper(attribute));
    if (it->second.empty()) values_.erase(it);
}
std::optional<double> Programmer::value(int fixtureId, const std::string& attribute) const {
    auto it = values_.find(fixtureId);
    if (it == values_.end()) return std::nullopt;
    auto jt = it->second.find(upper(attribute));
    return jt == it->second.end() ? std::nullopt : std::optional<double>(jt->second);
}

// ---- Presets ----
bool PresetManager::store(Preset preset) {
    if (preset.id <= 0) return false;
    preset.pool = upper(preset.pool.empty() ? "GENERAL" : preset.pool);
    for (auto& p : presets_)
        if (p.pool == preset.pool && p.id == preset.id) { p = std::move(preset); return true; }
    presets_.push_back(std::move(preset));
    return true;
}
bool PresetManager::remove(const std::string& pool, int id) {
    for (auto it = presets_.begin(); it != presets_.end(); ++it)
        if (it->pool == upper(pool) && it->id == id) { presets_.erase(it); return true; }
    return false;
}
const Preset* PresetManager::find(const std::string& pool, int id) const {
    for (const auto& p : presets_) if (p.pool == upper(pool) && p.id == id) return &p;
    return nullptr;
}
const Preset* PresetManager::findAnyPool(int id) const {
    for (const auto& p : presets_) if (p.id == id) return &p;
    return nullptr;
}
std::vector<Preset> PresetManager::presets() const { return presets_; }
std::vector<Preset> PresetManager::pool(const std::string& name) const {
    std::vector<Preset> out;
    for (const auto& p : presets_) if (p.pool == upper(name)) out.push_back(p);
    return out;
}
std::vector<std::string> PresetManager::poolNames() const {
    std::set<std::string> names;
    for (const auto& p : presets_) names.insert(p.pool);
    return {names.begin(), names.end()};
}
void PresetManager::setPresets(std::vector<Preset> p) { presets_ = std::move(p); }
std::size_t PresetManager::recall(const Preset& preset, Programmer& programmer) const {
    std::size_t applied = 0;
    const bool selective = preset.scope == PresetScope::Selective && !programmer.selection().empty();
    for (const auto& [fid, attrs] : preset.values) {
        if (selective && !programmer.isSelected(fid)) continue;
        for (const auto& [attr, v] : attrs) { programmer.setAttribute(fid, attr, v); ++applied; }
    }
    return applied;
}

// ---- Sequence ----
void Sequence::addCue(Cue cue) {
    for (auto& c : cues_) if (c.number == cue.number) { c = std::move(cue); return; }
    cues_.push_back(std::move(cue));
    std::sort(cues_.begin(), cues_.end(), [](const Cue& a, const Cue& b) { return a.number < b.number; });
}
bool Sequence::removeCue(int number) {
    for (auto it = cues_.begin(); it != cues_.end(); ++it)
        if (it->number == number) { cues_.erase(it); if (current_ >= static_cast<int>(cues_.size())) current_ = static_cast<int>(cues_.size()) - 1; return true; }
    return false;
}
const Cue* Sequence::cue(int number) const {
    for (const auto& c : cues_) if (c.number == number) return &c;
    return nullptr;
}
const Cue* Sequence::currentCue() const {
    return (current_ >= 0 && current_ < static_cast<int>(cues_.size()))
        ? &cues_[static_cast<std::size_t>(current_)] : nullptr;
}
AttributeValues Sequence::trackedValuesUpTo(int index) const {
    AttributeValues out;
    if (index < 0) return out;
    if (!tracking) return cues_[static_cast<std::size_t>(index)].values;
    for (int i = 0; i <= index; ++i)
        for (const auto& [fid, attrs] : cues_[static_cast<std::size_t>(i)].values)
            for (const auto& [attr, v] : attrs) out[fid][attr] = v;
    return out;
}
void Sequence::startTransition(double now) { transitionStart_ = now; }
bool Sequence::go(double now) {
    if (cues_.empty()) return false;
    fromValues_ = valuesAt(now);
    current_ = std::min(current_ + 1, static_cast<int>(cues_.size()) - 1);
    startTransition(now);
    return true;
}
bool Sequence::back(double now) {
    if (cues_.empty() || current_ <= 0) { if (current_ == 0) { fromValues_ = valuesAt(now); current_ = -1; startTransition(now); return true; } return false; }
    fromValues_ = valuesAt(now);
    --current_;
    startTransition(now);
    return true;
}
bool Sequence::gotoCue(int number, double now) {
    for (std::size_t i = 0; i < cues_.size(); ++i)
        if (cues_[i].number == number) {
            fromValues_ = valuesAt(now);
            current_ = static_cast<int>(i);
            startTransition(now);
            return true;
        }
    return false;
}
void Sequence::tick(double now) {
    const Cue* c = currentCue();
    if (!c || !c->follow) return;
    if (current_ + 1 >= static_cast<int>(cues_.size())) return;
    if (now >= transitionStart_ + c->delay + c->followTime) go(now);
}
AttributeValues Sequence::settledValues() const { return trackedValuesUpTo(current_); }
AttributeValues Sequence::valuesAt(double now) const {
    const Cue* c = currentCue();
    if (!c) return {};
    const AttributeValues target = settledValues();
    const double elapsed = now - transitionStart_ - c->delay;
    if (elapsed < 0) return fromValues_;
    const double fade = c->fadeIn;
    if (fade <= 0 || elapsed >= fade) return target;
    const double t = elapsed / fade;
    AttributeValues out = fromValues_;
    for (const auto& [fid, attrs] : target)
        for (const auto& [attr, v] : attrs) {
            double from = 0.0;
            auto it = fromValues_.find(fid);
            if (it != fromValues_.end()) { auto jt = it->second.find(attr); if (jt != it->second.end()) from = jt->second; }
            out[fid][attr] = clamp01(from + (v - from) * t);
        }
    return out;
}

// ---- Executors ----
bool ExecutorManager::assign(Executor executor) {
    if (executor.id <= 0 || executor.page <= 0) return false;
    executor.fader = clamp01(executor.fader);
    for (auto& e : executors_)
        if (e.page == executor.page && e.id == executor.id) { e = std::move(executor); return true; }
    executors_.push_back(std::move(executor));
    return true;
}
const Executor* ExecutorManager::find(int page, int id) const {
    for (const auto& e : executors_) if (e.page == page && e.id == id) return &e;
    return nullptr;
}
std::vector<Executor> ExecutorManager::executors() const { return executors_; }
std::vector<Executor> ExecutorManager::pageExecutors(int page) const {
    std::vector<Executor> out;
    for (const auto& e : executors_) if (e.page == page) out.push_back(e);
    std::sort(out.begin(), out.end(), [](const Executor& a, const Executor& b) { return a.id < b.id; });
    return out;
}
bool ExecutorManager::setFader(int page, int id, double v01) {
    for (auto& e : executors_) if (e.page == page && e.id == id) { e.fader = clamp01(v01); return true; }
    return false;
}
bool ExecutorManager::setFlash(int page, int id, bool on) {
    for (auto& e : executors_) if (e.page == page && e.id == id) { e.flash = on; return true; }
    return false;
}
void ExecutorManager::setExecutors(std::vector<Executor> e) { executors_ = std::move(e); }

Sequence& Console::sequence(int id) {
    auto it = sequences.find(id);
    if (it == sequences.end()) {
        Sequence s; s.id = id; s.name = "Sequence " + std::to_string(id);
        it = sequences.emplace(id, std::move(s)).first;
    }
    return it->second;
}

// ---- Command line ----
namespace {
struct Tokens {
    std::vector<std::string> t;
    std::size_t i = 0;
    bool eof() const { return i >= t.size(); }
    std::string peek() const { return eof() ? "" : upper(t[i]); }
    std::string next() { return eof() ? "" : t[i++]; }
    std::string nextUpper() { return upper(next()); }
    bool accept(const std::string& kw) { if (peek() == kw) { ++i; return true; } return false; }
};
bool parseNumber(const std::string& s, double& out) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0; out = std::stod(s, &used);
        return used == s.size() && std::isfinite(out);  // reject nan/inf
    } catch (...) { return false; }
}
bool parseIntToken(Tokens& tk, int& out) {
    double d; if (tk.eof() || !parseNumber(tk.t[tk.i], d)) return false;
    // KC6: range-check before llround/cast (1e20 was float-cast UB).
    if (d < std::numeric_limits<int>::min() ||
        d > std::numeric_limits<int>::max()) return false;
    ++tk.i; out = static_cast<int>(std::llround(d)); return true;
}
// Fixture ids: 1..100000, validated before any cast (KC6).
bool fixtureId(double d, int& out) {
    if (!std::isfinite(d) || d < 1 || d > 100000) return false;
    out = static_cast<int>(d); return true;
}
CommandResult fail(std::string msg) { return {false, msg, {msg}}; }
CommandResult ok(std::string msg) { return {true, std::move(msg), {}}; }

// fixtureList := item { ("+"|"-") item }, item := n [".." n]
bool parseFixtureList(Tokens& tk, std::vector<int>& add, std::vector<int>& remove, std::string& err) {
    bool subtracting = false;
    bool any = false;
    while (!tk.eof()) {
        if (tk.peek() == "AT") break;
        if (tk.peek() == "+") { tk.next(); subtracting = false; continue; }
        if (tk.peek() == "-") { tk.next(); subtracting = true; continue; }
        // token may be "1..10" or "1" possibly followed by ".." "10"
        std::string tok = tk.next();
        int lo = 0, hi = 0;
        const auto dots = tok.find("..");
        double d;
        if (dots != std::string::npos) {
            if (!parseNumber(tok.substr(0, dots), d) || !fixtureId(d, lo)) { err = "bad fixture range: " + tok; return false; }
            std::string rest = tok.substr(dots + 2);
            if (rest.empty()) { if (!parseIntToken(tk, hi)) { err = "range missing end"; return false; } }
            else { if (!parseNumber(rest, d) || !fixtureId(d, hi)) { err = "bad fixture range: " + tok; return false; } }
        } else {
            if (!parseNumber(tok, d) || !fixtureId(d, lo)) { err = "expected fixture number 1..100000, got: " + tok; return false; }
            hi = lo;
            if (tk.peek() == "..") { tk.next(); if (!parseIntToken(tk, hi)) { err = "range missing end"; return false; } }
        }
        if (lo <= 0 || hi <= 0 || hi > 100000) { err = "fixture numbers must be 1..100000"; return false; }
        if (hi < lo) std::swap(lo, hi);
        if (hi - lo > 10000) { err = "fixture range too large"; return false; }
        for (int id = lo; id <= hi; ++id) (subtracting ? remove : add).push_back(id);
        any = true;
    }
    if (!any) { err = "empty fixture list"; return false; }
    return true;
}
bool parsePercent(Tokens& tk, double& v01, std::string& err) {
    double d;
    if (tk.eof() || !parseNumber(tk.t[tk.i], d)) { err = "expected percent value"; return false; }
    ++tk.i;
    if (d < 0 || d > 100) { err = "percent out of range 0..100"; return false; }
    v01 = d / 100.0;
    return true;
}
} // namespace

CommandResult CommandLine::execute(const std::string& line, Console& console,
                                   PatchManager* patch, DmxEngine* engine, double now) {
    Tokens tk;
    { std::istringstream in(line); std::string w; while (in >> w) tk.t.push_back(w); }
    if (tk.eof()) return fail("empty command");
    const std::string cmd = tk.nextUpper();
    std::string err;

    auto applyAt = [&](const std::string& attribute) -> CommandResult {
        double v; if (!parsePercent(tk, v, err)) return fail(err);
        if (console.programmer.selection().empty()) return fail("no fixtures selected");
        const auto n = console.programmer.setAttribute(attribute, v);
        return ok(attribute + " at " + std::to_string(static_cast<int>(v * 100)) +
                  "% on " + std::to_string(n) + " fixture(s)");
    };

    if (cmd == "FIX" || cmd == "FIXTURE") {
        std::vector<int> add, remove;
        if (!parseFixtureList(tk, add, remove, err)) return fail(err);
        console.programmer.select(add);
        console.programmer.deselect(remove);
        if (tk.accept("AT")) return applyAt("DIMMER");
        return ok("selected " + std::to_string(console.programmer.selection().size()) + " fixture(s)");
    }
    if (cmd == "GROUP") {
        int gid; if (!parseIntToken(tk, gid)) return fail("GROUP needs a number");
        if (!patch) return fail("GROUP needs a patch (none attached)");
        const Group* g = patch->group(gid);
        if (!g) return fail("no group " + std::to_string(gid));
        console.programmer.select(g->fixtureIds);
        if (tk.accept("AT")) return applyAt("DIMMER");
        return ok("selected group " + std::to_string(gid));
    }
    if (cmd == "AT") return applyAt("DIMMER");
    if (cmd == "CLEAR") { console.programmer.clear(); return ok("programmer cleared"); }

    if (cmd == "STORE") {
        const std::string what = tk.nextUpper();
        if (what == "CUE") {
            int cueNo; if (!parseIntToken(tk, cueNo) || cueNo <= 0) return fail("STORE CUE needs a cue number");
            int seqId = console.activeSequenceId; double fade = 0.0;
            while (!tk.eof()) {
                if (tk.accept("SEQ") || tk.accept("SEQUENCE")) { if (!parseIntToken(tk, seqId)) return fail("SEQ needs a number"); }
                else if (tk.accept("FADE")) { double d; if (tk.eof() || !parseNumber(tk.t[tk.i], d)) return fail("FADE needs seconds"); ++tk.i; fade = std::max(0.0, d); }
                else return fail("unexpected token: " + tk.peek());
            }
            if (console.programmer.empty()) return fail("programmer is empty, nothing to store");
            Cue cue; cue.number = cueNo; cue.fadeIn = fade;
            cue.name = "Cue " + std::to_string(cueNo);
            cue.values = console.programmer.values();
            console.sequence(seqId).addCue(std::move(cue));
            return ok("stored cue " + std::to_string(cueNo) + " in sequence " + std::to_string(seqId));
        }
        if (what == "PRESET") {
            int id; if (!parseIntToken(tk, id) || id <= 0) return fail("STORE PRESET needs a number");
            std::string pool = "GENERAL";
            if (tk.accept("POOL")) { if (tk.eof()) return fail("POOL needs a name"); pool = upper(tk.next()); }
            if (console.programmer.empty()) return fail("programmer is empty, nothing to store");
            Preset p; p.id = id; p.pool = pool; p.name = "Preset " + std::to_string(id);
            p.values = console.programmer.values();
            console.presets.store(std::move(p));
            return ok("stored preset " + std::to_string(id) + " in pool " + pool);
        }
        if (what == "GROUP") {
            int id; if (!parseIntToken(tk, id)) return fail("STORE GROUP needs a number");
            if (!patch) return fail("STORE GROUP needs a patch (none attached)");
            if (console.programmer.selection().empty()) return fail("no fixtures selected");
            auto r = patch->createGroup(id, "Group " + std::to_string(id), console.programmer.selection());
            return r.ok ? ok("stored group " + std::to_string(id)) : fail(r.error);
        }
        return fail("STORE expects CUE, PRESET or GROUP");
    }

    if (cmd == "PRESET" || cmd == "RECALL") {
        if (cmd == "RECALL" && !tk.accept("PRESET")) return fail("RECALL expects PRESET");
        int id; if (!parseIntToken(tk, id)) return fail("PRESET needs a number");
        const Preset* p = console.presets.findAnyPool(id);
        if (!p) return fail("no preset " + std::to_string(id));
        const auto n = console.presets.recall(*p, console.programmer);
        return ok("recalled preset " + std::to_string(id) + " (" + std::to_string(n) + " values)");
    }

    if (cmd == "GO" || cmd == "BACK" || cmd == "GOTO") {
        int cueNo = -1;
        if (cmd == "GOTO") {
            tk.accept("CUE");
            if (!parseIntToken(tk, cueNo)) return fail("GOTO CUE needs a cue number");
        }
        int seqId = console.activeSequenceId;
        if (tk.accept("EXEC") || tk.accept("EXECUTOR")) {
            int execId; if (!parseIntToken(tk, execId)) return fail("EXEC needs a number");
            const Executor* e = console.executors.find(console.executors.currentPage(), execId);
            if (!e) return fail("no executor " + std::to_string(execId) + " on current page");
            if (e->sequenceId <= 0) return fail("executor " + std::to_string(execId) + " has no sequence");
            seqId = e->sequenceId;
        } else if (tk.accept("SEQ") || tk.accept("SEQUENCE")) {
            if (!parseIntToken(tk, seqId)) return fail("SEQ needs a number");
        }
        auto it = console.sequences.find(seqId);
        if (it == console.sequences.end() || it->second.cues().empty())
            return fail("sequence " + std::to_string(seqId) + " is empty");
        bool done = cmd == "GO" ? it->second.go(now)
                  : cmd == "BACK" ? it->second.back(now)
                  : it->second.gotoCue(cueNo, now);
        if (!done) return fail(cmd + " failed on sequence " + std::to_string(seqId));
        const Cue* cur = it->second.currentCue();
        return ok(cmd + " sequence " + std::to_string(seqId) +
                  (cur ? " -> cue " + std::to_string(cur->number) : " -> released"));
    }

    if (cmd == "FLASH" || cmd == "FADER") {
        tk.accept("EXEC"); tk.accept("EXECUTOR");
        int execId; if (!parseIntToken(tk, execId)) return fail(cmd + " EXEC needs a number");
        if (cmd == "FLASH") {
            const std::string onOff = tk.nextUpper();
            if (onOff != "ON" && onOff != "OFF") return fail("FLASH EXEC n ON|OFF");
            if (!console.executors.setFlash(console.executors.currentPage(), execId, onOff == "ON"))
                return fail("no executor " + std::to_string(execId));
            return ok("flash " + onOff);
        }
        double v; if (!parsePercent(tk, v, err)) return fail(err);
        if (!console.executors.setFader(console.executors.currentPage(), execId, v))
            return fail("no executor " + std::to_string(execId));
        return ok("fader set");
    }

    if (cmd == "PATCH") {
        tk.accept("FIX"); tk.accept("FIXTURE");
        int fid; if (!parseIntToken(tk, fid)) return fail("PATCH FIX needs a fixture number");
        if (!patch) return fail("PATCH needs a patch (none attached)");
        FixtureInstance f; f.id = fid; f.name = "Fixture " + std::to_string(fid);
        while (!tk.eof()) {
            if (tk.accept("PROFILE")) { if (tk.eof()) return fail("PROFILE needs an id"); f.profileId = tk.next(); }
            else if (tk.accept("MODE")) { if (tk.eof()) return fail("MODE needs a name"); f.modeName = tk.next(); }
            else if (tk.accept("UNIVERSE")) { if (!parseIntToken(tk, f.universe)) return fail("UNIVERSE needs a number"); }
            else if (tk.accept("ADDRESS")) { if (!parseIntToken(tk, f.address)) return fail("ADDRESS needs a number"); }
            else return fail("unexpected token: " + tk.peek());
        }
        if (f.profileId.empty()) return fail("PATCH needs PROFILE <id>");
        if (f.modeName.empty()) {
            const FixtureProfile* p = patch->profile(f.profileId);
            if (!p || p->modes.empty()) return fail("unknown profile " + f.profileId);
            f.modeName = p->modes.front().name;
        }
        auto r = patch->patch(f);
        return r.ok ? ok("patched fixture " + std::to_string(fid)) : fail(r.error);
    }
    if (cmd == "UNPATCH") {
        tk.accept("FIX"); tk.accept("FIXTURE");
        int fid; if (!parseIntToken(tk, fid)) return fail("UNPATCH FIX needs a number");
        if (!patch) return fail("UNPATCH needs a patch (none attached)");
        auto r = patch->unpatch(fid);
        return r.ok ? ok("unpatched fixture " + std::to_string(fid)) : fail(r.error);
    }

    if (cmd == "BLACKOUT") {
        const std::string onOff = tk.nextUpper();
        if (onOff != "ON" && onOff != "OFF") return fail("BLACKOUT ON|OFF");
        if (!engine) return fail("BLACKOUT needs a DMX engine (none attached)");
        engine->setBlackout(onOff == "ON");
        return ok("blackout " + onOff);
    }
    if (cmd == "GM" || cmd == "GRANDMASTER") {
        double v; if (!parsePercent(tk, v, err)) return fail(err);
        if (!engine) return fail("GM needs a DMX engine (none attached)");
        engine->setGrandMaster(v);
        return ok("grand master set");
    }

    // "<ATTRIBUTE> AT <percent>" e.g. PAN AT 50, RED AT 100
    if (tk.peek() == "AT") {
        tk.next();
        return applyAt(cmd);
    }
    return fail("unknown command: " + cmd);
}

} // namespace lumen::core

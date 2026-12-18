// S26.01 macro editor + step debugger (see macro_debug.hpp). Demo only.
#include "lumen/cmd3/macro_debug.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::cmd3 {
namespace {
std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (c == '\n') o += "\\n";
        else if (static_cast<unsigned char>(c) >= 0x20) o += c;
    }
    return o;
}
std::string num(double v) {
    char b[32]; std::snprintf(b, sizeof b, "%g", v); return b;
}
MacroParam param(const char* n, ParamType t, const char* dflt) {
    MacroParam p; p.name = n; p.type = t; p.defaultValue = dflt; return p;
}
}  // namespace

void MacroEditorDebugger::seedFixtures() {
    for (int id = 1; id <= 12; ++id) {
        exec.model.ensureFixture(id);
        exec.model.fixtures[id].type = id <= 6 ? "wash" : "spot";
        exec.model.fixtures[id].name =
            (id <= 6 ? "Front " : "Back ") + std::to_string(id);
    }
}
MacroEditorDebugger::MacroEditorDebugger(MacroLibrary library)
    : lib(std::move(library)) {
    seedFixtures();
    if (!lib.all().empty()) selected_ = lib.all().front().id;
}
MacroEditorDebugger::MacroEditorDebugger() {
    seedFixtures();
    MacroDef warm; warm.id = 2; warm.name = "warm"; warm.category = "color";
    warm.description = {"Warm wash", "Lavaggio caldo"};
    warm.params = {param("color", ParamType::Color, "rosso")};
    warm.lines = {"sel 1..2", "set color=$color dimmer=60"};
    MacroDef intro; intro.id = 1; intro.name = "intro";
    intro.category = "show"; intro.tags = {"opening", "apertura"};
    intro.description = {"Opening look", "Look di apertura"};
    intro.favorite = true;
    auto level = param("level", ParamType::Percent, "80");
    level.hasRange = true; level.minValue = 0; level.maxValue = 100;
    intro.params = {level, param("target", ParamType::Selection, "1..4")};
    intro.lines = {"sel $target", "set dimmer=$level", "wait 1",
                   "run macro warm color=blu"};
    MacroDef a; a.id = 3; a.name = "loopA"; a.category = "test";
    a.description = {"Cycle demo A", "Demo ciclo A"};
    a.lines = {"run macro loopB"};
    MacroDef b; b.id = 4; b.name = "loopB"; b.category = "test";
    b.description = {"Cycle demo B", "Demo ciclo B"};
    b.lines = {"run macro loopA"};
    lib.add(warm); lib.add(intro); lib.add(a); lib.add(b);
    selected_ = 1;
    message_ = "macro editor pronto (demo, DMX virtuale)";
}

bool MacroEditorDebugger::fail(const std::string& why) {
    error_ = why; return false;
}
bool MacroEditorDebugger::editable() {
    if (state_ == DebugState::Paused && executed_ > 0)
        return fail("sessione debug attiva: Stop prima di modificare");
    return true;
}
bool MacroEditorDebugger::select(int id) {
    if (!lib.find(id)) return fail("macro inesistente");
    if (state_ == DebugState::Paused && executed_ > 0)
        return fail("sessione debug attiva: Stop prima di cambiare macro");
    selected_ = id; args_.clear(); breakpoints_.clear();
    state_ = DebugState::Idle; pc_ = executed_ = hits_ = 0; vtime_ = 0;
    error_.clear(); message_ = "macro '" + lib.find(id)->name + "' selezionata";
    return true;
}

// Editor edits go through MacroLibrary validation (add replace / updateBody):
// an invalid body or param set is rejected and the stored macro is untouched.
bool MacroEditorDebugger::newMacro(const std::string& name) {
    if (!editable()) return false;
    MacroDef m; m.id = lib.nextFreeId(); m.name = name;
    m.lines = {"sel 1..4", "set dimmer=50"};
    auto issues = lib.add(m);
    if (hasErrors(issues)) return fail(issues.front().message.it);
    return select(m.id);
}
bool MacroEditorDebugger::duplicateSelected() {
    if (!editable() || !selected()) return false;
    std::vector<Issue> issues;
    int id = lib.duplicate(selected_, selected()->name + " copia", &issues);
    if (id < 0) return fail(issues.empty() ? "duplica fallita"
                                          : issues.front().message.it);
    return select(id);
}
bool MacroEditorDebugger::deleteSelected() {
    if (!editable() || !selected()) return false;
    if (lib.size() <= 1) return fail("ultima macro: non eliminabile");
    lib.remove(selected_);
    return select(lib.all().front().id);
}
bool MacroEditorDebugger::renameSelected(const std::string& name) {
    if (!editable()) return false;
    auto issues = lib.rename(selected_, name);
    if (hasErrors(issues)) return fail(issues.front().message.it);
    error_.clear(); return true;
}
static bool applyLines(MacroEditorDebugger& self, std::vector<std::string> lines,
                       std::string& err) {
    auto issues = self.lib.updateBody(self.selectedId(), std::move(lines),
                                      "editor");
    if (hasErrors(issues)) { err = issues.front().message.it; return false; }
    return true;
}
bool MacroEditorDebugger::setLine(int index, const std::string& text) {
    if (!editable() || !selected()) return false;
    auto lines = selected()->lines;
    if (index < 0 || index >= int(lines.size())) return fail("riga fuori range");
    lines[index] = text;
    if (!applyLines(*this, lines, error_)) return false;
    error_.clear(); message_ = "riga aggiornata (v" +
        std::to_string(selected()->version) + ")"; return true;
}
bool MacroEditorDebugger::addLine(const std::string& text) {
    if (!editable() || !selected()) return false;
    auto lines = selected()->lines; lines.push_back(text);
    if (!applyLines(*this, lines, error_)) return false;
    error_.clear(); return true;
}
bool MacroEditorDebugger::removeLine(int index) {
    if (!editable() || !selected()) return false;
    auto lines = selected()->lines;
    if (index < 0 || index >= int(lines.size())) return fail("riga fuori range");
    if (lines.size() <= 1) return fail("ultima riga: non eliminabile");
    lines.erase(lines.begin() + index);
    if (!applyLines(*this, lines, error_)) return false;
    error_.clear(); return true;
}
bool MacroEditorDebugger::moveLine(int index, int delta) {
    if (!editable() || !selected()) return false;
    auto lines = selected()->lines;
    int to = index + delta;
    if (index < 0 || index >= int(lines.size()) || to < 0 ||
        to >= int(lines.size())) return fail("spostamento fuori range");
    std::swap(lines[index], lines[to]);
    if (!applyLines(*this, lines, error_)) return false;
    error_.clear(); return true;
}
bool MacroEditorDebugger::addParam(const std::string& name,
                                   const std::string& type,
                                   const std::string& defaultValue,
                                   bool required, double minValue,
                                   double maxValue, bool hasRange) {
    if (!editable() || !selected()) return false;
    auto t = paramTypeFromName(type);
    if (!t) return fail("tipo parametro sconosciuto: " + type);
    MacroDef m = *selected();
    MacroParam p; p.name = name; p.type = *t; p.defaultValue = defaultValue;
    p.required = required; p.minValue = minValue; p.maxValue = maxValue;
    p.hasRange = hasRange;
    m.params.push_back(p);
    auto issues = lib.add(m, true);
    if (hasErrors(issues)) return fail(issues.front().message.it);
    error_.clear(); return true;
}
bool MacroEditorDebugger::removeParam(const std::string& name) {
    if (!editable() || !selected()) return false;
    MacroDef m = *selected();
    auto before = m.params.size();
    m.params.erase(std::remove_if(m.params.begin(), m.params.end(),
        [&](const MacroParam& p) { return p.name == name; }), m.params.end());
    if (m.params.size() == before) return fail("parametro inesistente");
    auto issues = lib.add(m, true);
    if (hasErrors(issues)) return fail(issues.front().message.it);
    args_.erase(name); error_.clear(); return true;
}
bool MacroEditorDebugger::setArg(const std::string& name,
                                 const std::string& value) {
    if (!selected() || !selected()->param(name))
        return fail("parametro sconosciuto: " + name);
    auto trial = args_; trial[name] = value;
    auto ex = lib.expand(selected_, trial);  // typed validation, no mutation
    if (!ex.ok) return fail(ex.issues.empty() ? "argomento non valido"
                                              : ex.issues.front().message.it);
    args_ = trial; error_.clear();
    message_ = "$" + name + "=" + value + " ok";
    return true;
}
std::vector<Issue> MacroEditorDebugger::validateSelected() const {
    if (!selected()) return {};
    auto issues = validateMacro(*selected());
    auto ex = preview();  // surfaces cycle/depth/arg errors too
    for (auto& i : ex.issues) issues.push_back(i);
    return issues;
}
Expansion MacroEditorDebugger::preview() const {
    return lib.expand(selected_, args_);
}
MacroSafety MacroEditorDebugger::safety() const {
    return selected() ? auditMacro(*selected()) : MacroSafety{};
}

// --- debugger ---
bool MacroEditorDebugger::toggleBreakpoint(int stepIndex) {
    auto ex = preview();
    if (stepIndex < 0 || stepIndex >= int(ex.steps.size()))
        return fail("breakpoint fuori range");
    if (breakpoints_.count(stepIndex)) breakpoints_.erase(stepIndex);
    else breakpoints_.insert(stepIndex);
    error_.clear(); return true;
}
bool MacroEditorDebugger::start() {
    if (state_ == DebugState::Paused && executed_ > 0)
        return fail("sessione gia' attiva: Stop per ripartire");
    session_ = preview();
    if (!session_.ok) {
        state_ = DebugState::Error;
        return fail(session_.issues.empty() ? "espansione fallita"
                                            : session_.issues.front().message.it);
    }
    pc_ = executed_ = hits_ = 0; vtime_ = 0; applied_ = false;
    state_ = session_.steps.empty() ? DebugState::Done : DebugState::Paused;
    if (hasBreakpoint(0)) ++hits_;
    error_.clear();
    message_ = "debug: pausa prima dello step 1/" +
               std::to_string(session_.steps.size());
    return true;
}
bool MacroEditorDebugger::execStep(int index) {
    const auto& s = session_.steps[index];
    auto r = exec.execute(s.text);  // real cmd2 programmer, one undo entry
    if (!r.ok) {
        state_ = DebugState::Error;
        return fail("step " + std::to_string(index + 1) + " fallito: " +
                    r.message);
    }
    ++executed_; vtime_ = s.atSeconds + (s.isWait ? r.waitedSeconds : 0);
    message_ = "step " + std::to_string(index + 1) + ": " + s.text;
    return true;
}
bool MacroEditorDebugger::step() {
    if (state_ == DebugState::Idle && !start()) return false;
    if (state_ != DebugState::Paused) return fail("nessuna sessione in pausa");
    if (!execStep(pc_)) return false;
    ++pc_;
    if (pc_ >= int(session_.steps.size())) state_ = DebugState::Done;
    else if (hasBreakpoint(pc_)) ++hits_;
    error_.clear(); return true;
}
bool MacroEditorDebugger::continueRun() {
    if (state_ == DebugState::Idle && !start()) return false;
    if (state_ != DebugState::Paused) return fail("nessuna sessione in pausa");
    bool first = true;  // stepping over the breakpoint we are paused on
    while (pc_ < int(session_.steps.size())) {
        if (!first && hasBreakpoint(pc_)) {
            ++hits_;
            message_ = "breakpoint allo step " + std::to_string(pc_ + 1);
            error_.clear(); return true;
        }
        first = false;
        if (!execStep(pc_)) return false;
        ++pc_;
    }
    state_ = DebugState::Done; error_.clear();
    message_ = "macro completata (" + std::to_string(executed_) + " step)";
    return true;
}
bool MacroEditorDebugger::apply() {
    if (state_ == DebugState::Paused) {  // finish, ignoring breakpoints
        while (pc_ < int(session_.steps.size())) {
            if (!execStep(pc_)) return false;
            ++pc_;
        }
        state_ = DebugState::Done; error_.clear();
        message_ = "applicata dal debugger (undo sessione disponibile)";
        return true;
    }
    auto ex = preview();
    if (!ex.ok) { state_ = DebugState::Error;
        return fail(ex.issues.empty() ? "espansione fallita"
                                      : ex.issues.front().message.it); }
    auto r = lib.run(exec, selected_, args_);  // ONE undoable transaction
    if (!r.ok) { state_ = DebugState::Error; return fail(r.message); }
    session_ = ex; pc_ = int(ex.steps.size()); executed_ = 0;
    applied_ = true; vtime_ = ex.totalWaitSeconds;
    state_ = DebugState::Done; error_.clear();
    message_ = "applicata in una transazione (undo disponibile)";
    return true;
}
bool MacroEditorDebugger::undoSession() {
    int n = applied_ ? 1 : executed_;
    if (n <= 0) return fail("niente da annullare");
    for (int i = 0; i < n; ++i)
        if (!exec.undo()) return fail("undo esaurito");
    executed_ = 0; applied_ = false; pc_ = 0; vtime_ = 0;
    state_ = DebugState::Idle; error_.clear();
    message_ = "undo: programmer ripristinato";
    return true;
}
bool MacroEditorDebugger::stop() {
    if (executed_ > 0 || applied_) return undoSession();
    state_ = DebugState::Idle; pc_ = 0; vtime_ = 0; error_.clear();
    message_ = "debug fermato";
    return true;
}

std::vector<int> MacroEditorDebugger::dmxFrame() const {
    static const char* attrs[8] = {"dimmer", "red", "green", "blue",
                                   "pan", "tilt", "zoom", "strobe"};
    std::vector<int> frame(96, 0);
    if (exec.model.blackout) return frame;
    for (int id = 1; id <= 12; ++id) {
        auto it = exec.model.fixtures.find(id);
        if (it == exec.model.fixtures.end()) continue;
        for (int a = 0; a < 8; ++a) {
            auto v = it->second.attrs.find(attrs[a]);
            if (v != it->second.attrs.end())
                frame[(id - 1) * 8 + a] =
                    int(std::lround(std::clamp(v->second, 0.0, 100.0) * 2.55));
        }
    }
    return frame;
}

std::string MacroEditorDebugger::stateJson() const {
    std::string o = "{\"macros\":[";
    bool first = true;
    for (auto& m : lib.all()) {
        if (!first) o += ","; first = false;
        o += "{\"id\":" + std::to_string(m.id) + ",\"name\":\"" + esc(m.name) +
             "\",\"category\":\"" + esc(m.category) + "\",\"favorite\":" +
             (m.favorite ? "true" : "false") + ",\"version\":" +
             std::to_string(m.version) + ",\"runCount\":" +
             std::to_string(m.runCount) + "}";
    }
    o += "],\"selectedId\":" + std::to_string(selected_);
    const MacroDef* m = selected();
    o += ",\"lines\":[";
    if (m) for (std::size_t i = 0; i < m->lines.size(); ++i) {
        if (i) o += ",";
        o += "\"" + esc(m->lines[i]) + "\"";
    }
    o += "],\"params\":[";
    if (m) for (std::size_t i = 0; i < m->params.size(); ++i) {
        const auto& p = m->params[i];
        if (i) o += ",";
        auto arg = args_.find(p.name);
        o += "{\"name\":\"" + esc(p.name) + "\",\"type\":\"" +
             paramTypeName(p.type) + "\",\"default\":\"" +
             esc(p.defaultValue) + "\",\"required\":" +
             (p.required ? "true" : "false") + ",\"min\":" + num(p.minValue) +
             ",\"max\":" + num(p.maxValue) + ",\"hasRange\":" +
             (p.hasRange ? "true" : "false") + ",\"value\":\"" +
             esc(arg != args_.end() ? arg->second : p.defaultValue) + "\"}";
    }
    auto ex = preview();
    o += "],\"issues\":[";
    auto issues = validateSelected();
    for (std::size_t i = 0; i < issues.size(); ++i) {
        if (i) o += ",";
        o += "{\"severity\":\"" +
             std::string(issues[i].isError() ? "error" : "warning") +
             "\",\"code\":\"" + esc(issues[i].code) + "\",\"message\":\"" +
             esc(issues[i].message.it) + "\",\"line\":" +
             std::to_string(issues[i].line) + "}";
    }
    auto sf = safety();
    o += "],\"safety\":\"" + esc(sf.summary().it) +
         "\",\"previewOk\":" + (ex.ok ? "true" : "false") +
         ",\"totalWait\":" + num(ex.totalWaitSeconds) + ",\"steps\":[";
    // While debugging show the session steps, else the timed preview plan.
    const Expansion& shown =
        (state_ == DebugState::Paused || state_ == DebugState::Done)
            ? session_ : ex;
    for (std::size_t i = 0; i < shown.steps.size(); ++i) {
        const auto& s = shown.steps[i];
        if (i) o += ",";
        o += "{\"index\":" + std::to_string(i) + ",\"depth\":" +
             std::to_string(s.depth) + ",\"macro\":\"" + esc(s.macroName) +
             "\",\"sourceLine\":" + std::to_string(s.sourceLine) +
             ",\"text\":\"" + esc(s.text) + "\",\"at\":" + num(s.atSeconds) +
             ",\"wait\":" + (s.isWait ? "true" : "false") +
             ",\"breakpoint\":" + (hasBreakpoint(int(i)) ? "true" : "false") +
             ",\"current\":" +
             ((state_ == DebugState::Paused && int(i) == pc_) ? "true"
                                                              : "false") +
             ",\"done\":" + (int(i) < pc_ ? "true" : "false") + "}";
    }
    const char* st = state_ == DebugState::Paused ? "paused"
                   : state_ == DebugState::Done ? "done"
                   : state_ == DebugState::Error ? "error" : "idle";
    o += "],\"debug\":{\"state\":\"" + std::string(st) +
         "\",\"pc\":" + std::to_string(pc_) + ",\"executed\":" +
         std::to_string(executed_) + ",\"hits\":" + std::to_string(hits_) +
         ",\"virtualTime\":" + num(vtime_) + ",\"canUndo\":" +
         (canUndoSession() ? "true" : "false") + "}";
    o += ",\"selection\":[";
    for (std::size_t i = 0; i < exec.model.selection.size(); ++i) {
        if (i) o += ",";
        o += std::to_string(exec.model.selection[i]);
    }
    o += "],\"blackout\":" +
         std::string(exec.model.blackout ? "true" : "false") +
         ",\"programmer\":{";
    first = true;
    for (auto& [id, f] : exec.model.fixtures)
        for (auto& [attr, v] : f.attrs) {
            if (!first) o += ","; first = false;
            o += "\"" + std::to_string(id) + "." + esc(attr) + "\":" + num(v);
        }
    auto frame = dmxFrame();
    int nz = 0, sum = 0;
    o += "},\"dmx\":[";
    for (std::size_t i = 0; i < frame.size(); ++i) {
        if (i) o += ",";
        o += std::to_string(frame[i]);
        if (frame[i]) ++nz;
        sum += frame[i];
    }
    o += "],\"dmxNonZero\":" + std::to_string(nz) +
         ",\"dmxSum\":" + std::to_string(sum) +
         ",\"error\":\"" + esc(error_) + "\",\"message\":\"" + esc(message_) +
         "\"}";
    return o;
}

}  // namespace lumen::cmd3

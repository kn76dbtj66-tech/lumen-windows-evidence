#pragma once
// S26.01 macro editor model + step debugger over the real cmd3 MacroLibrary
// and cmd2 Executor/programmer. Demo/virtual only: the DMX frame is a
// virtual readback derived from programmer values, nothing transmits.
#include "lumen/cmd3/cmd3.hpp"
#include <map>
#include <set>
#include <string>
#include <vector>

namespace lumen::cmd3 {

enum class DebugState { Idle, Paused, Done, Error };

class MacroEditorDebugger {
public:
    MacroLibrary lib;
    cmd2::Executor exec;

    MacroEditorDebugger();  // seeded demo: 12 fixtures + intro/warm/cycle pair
    explicit MacroEditorDebugger(MacroLibrary library);  // tests

    int selectedId() const { return selected_; }
    bool select(int id);
    const MacroDef* selected() const { return lib.find(selected_); }

    // --- editor (rejected while a debug session has executed steps) ---
    bool newMacro(const std::string& name);
    bool duplicateSelected();
    bool deleteSelected();
    bool renameSelected(const std::string& name);
    bool setLine(int index, const std::string& text);
    bool addLine(const std::string& text);
    bool removeLine(int index);
    bool moveLine(int index, int delta);
    bool addParam(const std::string& name, const std::string& type,
                  const std::string& defaultValue, bool required,
                  double minValue, double maxValue, bool hasRange);
    bool removeParam(const std::string& name);
    // Typed argument for the next preview/debug/apply; validated by expand().
    bool setArg(const std::string& name, const std::string& value);
    void clearArgs() { args_.clear(); }
    const std::map<std::string, std::string>& args() const { return args_; }
    std::vector<Issue> validateSelected() const;
    Expansion preview() const;  // timed plan, never mutates the programmer
    MacroSafety safety() const;

    // --- step debugger over the expanded (nested-inlined) steps ---
    bool toggleBreakpoint(int stepIndex);
    bool hasBreakpoint(int stepIndex) const {
        return breakpoints_.count(stepIndex) != 0;
    }
    bool start();       // expand + pause before step 0
    bool step();        // execute one step, pause at the next
    bool continueRun(); // run until next breakpoint (before it) or done
    bool apply();       // idle: one undoable library run; paused: finish rest
    bool stop();        // undo executed steps, back to idle
    bool undoSession(); // undo everything this session/apply executed
    DebugState state() const { return state_; }
    int pc() const { return pc_; }
    int executed() const { return executed_; }
    int breakpointHits() const { return hits_; }
    double virtualTime() const { return vtime_; }
    const Expansion& session() const { return session_; }
    const std::string& lastError() const { return error_; }
    const std::string& lastMessage() const { return message_; }
    bool canUndoSession() const { return executed_ > 0 || applied_; }

    // Virtual DMX readback: 12 fixtures x 8 ch (dimmer,R,G,B,pan,tilt,zoom,
    // strobe), programmer 0..100 -> 0..255, blackout zeroes the frame.
    std::vector<int> dmxFrame() const;
    std::string stateJson() const;

private:
    int selected_ = 0;
    std::map<std::string, std::string> args_;
    std::set<int> breakpoints_;
    Expansion session_;
    DebugState state_ = DebugState::Idle;
    int pc_ = 0, executed_ = 0, hits_ = 0;
    double vtime_ = 0;
    bool applied_ = false;  // idle apply() = single executor transaction
    std::string error_, message_;
    bool fail(const std::string& why);
    bool editable();
    bool execStep(int index);
    void seedFixtures();
};

}  // namespace lumen::cmd3

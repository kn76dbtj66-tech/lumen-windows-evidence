// S26.01 C ABI over MacroEditorDebugger (demo, virtual DMX only).
#include "lumen/cmd3/macro_c_api.h"
#include "lumen/cmd3/macro_debug.hpp"
#include <cstring>
#include <string>

struct LumenMacros { lumen::cmd3::MacroEditorDebugger dbg; };
namespace {
std::string s(const char* p) { return p ? p : ""; }
int writeOut(const std::string& text, char* buf, int cap) {
    if (!buf || cap <= 0) return 0;
    int n = int(std::min(text.size(), std::size_t(cap - 1)));
    std::memcpy(buf, text.data(), n); buf[n] = 0; return n;
}
}  // namespace
extern "C" {
LumenMacros* lumen_macros_create_demo(void) { return new LumenMacros(); }
void lumen_macros_destroy(LumenMacros* m) { delete m; }
int lumen_macros_select(LumenMacros* m, int id) { return m && m->dbg.select(id); }
int lumen_macros_new(LumenMacros* m, const char* n) { return m && m->dbg.newMacro(s(n)); }
int lumen_macros_duplicate(LumenMacros* m) { return m && m->dbg.duplicateSelected(); }
int lumen_macros_delete(LumenMacros* m) { return m && m->dbg.deleteSelected(); }
int lumen_macros_rename(LumenMacros* m, const char* n) { return m && m->dbg.renameSelected(s(n)); }
int lumen_macros_set_line(LumenMacros* m, int i, const char* t) { return m && m->dbg.setLine(i, s(t)); }
int lumen_macros_add_line(LumenMacros* m, const char* t) { return m && m->dbg.addLine(s(t)); }
int lumen_macros_remove_line(LumenMacros* m, int i) { return m && m->dbg.removeLine(i); }
int lumen_macros_move_line(LumenMacros* m, int i, int d) { return m && m->dbg.moveLine(i, d); }
int lumen_macros_add_param(LumenMacros* m, const char* n, const char* t,
                           const char* d, int req, double mn, double mx,
                           int range) {
    return m && m->dbg.addParam(s(n), s(t), s(d), req != 0, mn, mx, range != 0);
}
int lumen_macros_remove_param(LumenMacros* m, const char* n) { return m && m->dbg.removeParam(s(n)); }
int lumen_macros_set_arg(LumenMacros* m, const char* n, const char* v) { return m && m->dbg.setArg(s(n), s(v)); }
int lumen_macros_toggle_breakpoint(LumenMacros* m, int i) { return m && m->dbg.toggleBreakpoint(i); }
int lumen_macros_debug_start(LumenMacros* m) { return m && m->dbg.start(); }
int lumen_macros_debug_step(LumenMacros* m) { return m && m->dbg.step(); }
int lumen_macros_debug_continue(LumenMacros* m) { return m && m->dbg.continueRun(); }
int lumen_macros_apply(LumenMacros* m) { return m && m->dbg.apply(); }
int lumen_macros_stop(LumenMacros* m) { return m && m->dbg.stop(); }
int lumen_macros_undo(LumenMacros* m) { return m && m->dbg.undoSession(); }
int lumen_macros_state_json(LumenMacros* m, char* buf, int cap) {
    return m ? writeOut(m->dbg.stateJson(), buf, cap) : 0;
}
int lumen_macros_last_error(LumenMacros* m, char* buf, int cap) {
    return m ? writeOut(m->dbg.lastError(), buf, cap) : 0;
}
}  // extern "C"

/* LUMEN cmd3 macro editor + step debugger C ABI (S26.01) for the PySide6
 * app. Real MacroLibrary/cmd2 programmer; virtual DMX readback only,
 * nothing transmits (demo). All int returns: 1 ok, 0 rejected (see
 * lumen_macros_last_error / state "error"). */
#ifndef LUMEN_CMD3_MACRO_C_API_H
#define LUMEN_CMD3_MACRO_C_API_H
#ifdef __cplusplus
extern "C" {
#endif
typedef struct LumenMacros LumenMacros;
LumenMacros* lumen_macros_create_demo(void);
void lumen_macros_destroy(LumenMacros* m);
int lumen_macros_select(LumenMacros* m, int id);
int lumen_macros_new(LumenMacros* m, const char* name);
int lumen_macros_duplicate(LumenMacros* m);
int lumen_macros_delete(LumenMacros* m);
int lumen_macros_rename(LumenMacros* m, const char* name);
int lumen_macros_set_line(LumenMacros* m, int index, const char* text);
int lumen_macros_add_line(LumenMacros* m, const char* text);
int lumen_macros_remove_line(LumenMacros* m, int index);
int lumen_macros_move_line(LumenMacros* m, int index, int delta);
/* type: number|percent|text|selection|color|bool */
int lumen_macros_add_param(LumenMacros* m, const char* name, const char* type,
                           const char* default_value, int required,
                           double min_value, double max_value, int has_range);
int lumen_macros_remove_param(LumenMacros* m, const char* name);
int lumen_macros_set_arg(LumenMacros* m, const char* name, const char* value);
int lumen_macros_toggle_breakpoint(LumenMacros* m, int step_index);
int lumen_macros_debug_start(LumenMacros* m);
int lumen_macros_debug_step(LumenMacros* m);
int lumen_macros_debug_continue(LumenMacros* m);
int lumen_macros_apply(LumenMacros* m);
int lumen_macros_stop(LumenMacros* m);
int lumen_macros_undo(LumenMacros* m);
/* JSON state (macros, lines, params, issues, timed steps, debugger,
 * programmer, virtual DMX) into buf; returns length written. */
int lumen_macros_state_json(LumenMacros* m, char* buf, int cap);
int lumen_macros_last_error(LumenMacros* m, char* buf, int cap);
#ifdef __cplusplus
}
#endif
#endif

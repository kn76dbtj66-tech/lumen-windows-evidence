#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// C ABI over the showdiff core (M12.05). Stateless JSON-in / JSON-out:
// inputs are .lumen payload (or envelope) JSON texts; outputs are result
// JSON written into the caller buffer. Return value is the number of bytes
// needed excluding the NUL terminator (>= 0) — call with out=NULL/cap=0 to
// size the buffer — or a negative error code (see lumen_showdiff_last_error).
// policy: 0=ours, 1=theirs, 2=manual (manual_json: {"section/id/field":
// {"choice":"ours|theirs|base|custom","value":<any>}}, may be NULL).
int lumen_showdiff_diff(const char* a_json, const char* b_json,
                        char* out, int cap);
int lumen_showdiff_merge3(const char* base_json, const char* ours_json,
                          const char* theirs_json, int policy,
                          const char* manual_json, char* out, int cap);
int lumen_showdiff_validate(const char* doc_json, int strict_refs,
                            char* out, int cap);
// Apply a patch JSON ({"ops":[...]}) to a show document; out = merged doc.
int lumen_showdiff_apply_patch(const char* doc_json, const char* patch_json,
                               char* out, int cap);
int lumen_showdiff_last_error(char* out, int cap);
#ifdef __cplusplus
}
#endif

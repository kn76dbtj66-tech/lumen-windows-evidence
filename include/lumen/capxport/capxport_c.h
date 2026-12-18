#pragma once
/* S17.08 capxport C API (demo scenarios for the Python bridge). */
#ifdef __cplusplus
extern "C" {
#endif
/* Fills out[] with 8 doubles for a synthetic scenario and returns 8
   (0 on bad args). Scenarios: 0 = manual wins, capture present but NOT
   user-enabled (blocked, conflicts reported); 1 = capture user-enabled and
   preferred (capture wins); 2 = duplicate ids rejected.
   out = [ok, chosen_is_manual, chosen_is_capture, item_count,
          conflict_count, capture_blocked, checksum_roundtrip_ok, error_count] */
int lumen_capxport_demo(int scenario, double* out, int capacity);
#ifdef __cplusplus
}
#endif

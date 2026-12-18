#pragma once
/* C ABI over core2 pan/tilt calibration + undo history (S09.03).
   Demo/virtual only: transforms programmer values, opens no output. */
#ifdef __cplusplus
extern "C" {
#endif
typedef struct LumenPanTilt LumenPanTilt;
LumenPanTilt* lumen_pantilt_create(void);
void lumen_pantilt_destroy(LumenPanTilt* h);
/* 1 ok; invalid/unchanged JSON -> 0, state untouched. */
int lumen_pantilt_set_json(LumenPanTilt* h, const char* json);
int lumen_pantilt_get_json(LumenPanTilt* h, char* buf, int cap); /* bytes needed */
int lumen_pantilt_apply(LumenPanTilt* h, double pan_deg, double tilt_deg,
                        double* out_pan_deg, double* out_tilt_deg);
int lumen_pantilt_pad(LumenPanTilt* h, double x01, double y01,
                      double* logical_pan, double* logical_tilt,
                      double* out_pan, double* out_tilt);
int lumen_pantilt_home(LumenPanTilt* h, double* logical_pan, double* logical_tilt,
                       double* out_pan, double* out_tilt);
int lumen_pantilt_undo(LumenPanTilt* h);
int lumen_pantilt_redo(LumenPanTilt* h);
int lumen_pantilt_can_undo(LumenPanTilt* h);
int lumen_pantilt_can_redo(LumenPanTilt* h);
#ifdef __cplusplus
}
#endif

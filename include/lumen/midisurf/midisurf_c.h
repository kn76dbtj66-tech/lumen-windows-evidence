#pragma once
#ifdef __cplusplus
extern "C" {
#endif
// Coordinator C ABI over Codex Luna Max midisurf core (M10.05).
typedef struct lumen_midisurf lumen_midisurf;
lumen_midisurf* lumen_midisurf_create(void);
void lumen_midisurf_destroy(lumen_midisurf*);
// Feed raw MIDI bytes (synthetic/demo). Returns events parsed or -1.
int lumen_midisurf_feed(lumen_midisurf*, const unsigned char* bytes, int n, unsigned long long now);
// Demo bindings: 1=CC1 abs pickup fader, 2=note36 toggle, 3=CC2 relative.
double lumen_midisurf_value(lumen_midisurf*, int target);
int lumen_midisurf_feedback(lumen_midisurf*, int binding_id);
long long lumen_midisurf_events(lumen_midisurf*);
long long lumen_midisurf_errors(lumen_midisurf*);
long long lumen_midisurf_pickup_waits(lumen_midisurf*);
#ifdef __cplusplus
}
#endif

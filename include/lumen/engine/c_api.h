/* LUMEN ShowEngine C API bridge.
 *
 * Stable C ABI over lumen::engine::ShowEngine for UI shells (Qt/QML via a
 * thin wrapper, Python ctypes, other languages). Build as a shared library:
 *   g++ -std=c++20 -O2 -fPIC -shared -Iinclude \
 *       src/engine/ + src/core/ sources src/ai/neural_director.cpp \
 *       src/audio/director.cpp src/audio/audio_intelligence.cpp \
 *       -o liblumen_engine.so
 *
 * Conventions:
 *  - Handles are opaque; NULL handle / bad arguments return 0 / -1, never crash.
 *  - String outputs use snprintf semantics: the return value is the number
 *    of bytes needed excluding the NUL; if buf != NULL and buf_len > 0 the
 *    output is written NUL-terminated, truncated to buf_len-1 bytes.
 *  - Virtual 40 Hz time only advances via tick/advance/run_frames.
 *  - Demo mode: virtual DMX only, no physical output.
 *  - Not thread-safe per handle; use one handle per thread or external lock.
 */
#ifndef LUMEN_ENGINE_C_API_H
#define LUMEN_ENGINE_C_API_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct LumenEngine LumenEngine;

/* Lifecycle */
LumenEngine* lumen_engine_create_demo(void);
LumenEngine* lumen_engine_create_synthetic(int fixture_count);
void lumen_engine_destroy(LumenEngine* engine);
int lumen_engine_last_error(LumenEngine* engine, char* buf, int buf_len);

/* Cue playback */
int lumen_engine_go(LumenEngine* engine);          /* 1 if advanced */
int lumen_engine_back(LumenEngine* engine);
int lumen_engine_goto_cue(LumenEngine* engine, int cue_number);
int lumen_engine_current_cue(LumenEngine* engine); /* 0 = none */

/* Virtual time / frames (40 Hz) */
int lumen_engine_tick(LumenEngine* engine, double dt_seconds);
int lumen_engine_run_frames(LumenEngine* engine, int frames);
int lumen_engine_advance(LumenEngine* engine, double seconds);
double lumen_engine_time(LumenEngine* engine);
uint64_t lumen_engine_frame_count(LumenEngine* engine);

/* Programmer + master section */
int lumen_engine_set_programmer(LumenEngine* engine, int fixture_id,
                                const char* attribute, double value01);
int lumen_engine_clear_programmer(LumenEngine* engine);
int lumen_engine_set_grand_master(LumenEngine* engine, double value01);
int lumen_engine_set_blackout(LumenEngine* engine, int on);

/* Effects: phaser over a fixture id range. waveform: SINE/TRIANGLE/SAW/
 * SQUARE/PULSE/NOISE (case-insensitive). */
int lumen_engine_add_effect(LumenEngine* engine, int effect_id,
                            const char* attribute, int first_fixture,
                            int last_fixture, const char* waveform,
                            double speed_hz, double amplitude, double offset,
                            double phase_spread);
int lumen_engine_set_effect_running(LumenEngine* engine, int effect_id, int running);

/* Neural Director. section: 0 intro,1 build,2 drop,3 breakdown,4 outro,5 unknown.
 * use_neural=1 requires lumen_engine_director_load_neural first. */
int lumen_engine_director_load_neural(LumenEngine* engine, const char* model_json_path);
int lumen_engine_director_simulate(LumenEngine* engine, double bpm, double energy,
                                   double bass_ratio, int section, int use_neural);
int lumen_engine_director_set_enabled(LumenEngine* engine, int enabled);

/* DMX readback (effective = post grand-master/blackout) */
int lumen_engine_dmx_channel(LumenEngine* engine, int universe, int channel1to512);
int lumen_engine_requested_channel(LumenEngine* engine, int universe, int channel1to512);
/* Copies 512 effective bytes; returns 512, or 0 for unknown universe/bad args. */
int lumen_engine_universe_snapshot(LumenEngine* engine, int universe, uint8_t* out512);
int lumen_engine_fixture_count(LumenEngine* engine);

/* JSON listings / diagnostics (snprintf semantics, see header) */
int lumen_engine_fixture_list_json(LumenEngine* engine, char* buf, int buf_len);
int lumen_engine_cue_list_json(LumenEngine* engine, char* buf, int buf_len);
int lumen_engine_diagnostics_json(LumenEngine* engine, char* buf, int buf_len);
/* AI-hook state snapshot for one subsystem: programmer|cues|effects|patch|
 * stage|ledwall|audio|director. Returns -1 for an unknown subsystem. */
int lumen_engine_ai_snapshot_json(LumenEngine* engine, const char* subsystem,
                                  char* buf, int buf_len);


/* ---- UI-to-core binding layer (S02.10) ----
 * Per-domain monotonic version counters + optional change callback let a
 * Qt/QML model refresh only what moved. All reads below are allocation-free
 * (caller storage), safe to call per frame. Callback runs synchronously on
 * the mutating thread and must not call back into the engine. */
enum {
    LUMEN_CHANGE_PATCH = 1, LUMEN_CHANGE_PROGRAMMER = 2,
    LUMEN_CHANGE_CUE_LIST = 4, LUMEN_CHANGE_PLAYBACK = 8,
    LUMEN_CHANGE_EFFECTS = 16, LUMEN_CHANGE_MASTER = 32,
    LUMEN_CHANGE_DIRECTOR = 64, LUMEN_CHANGE_FRAME = 128
};
typedef struct {
    uint64_t patch, programmer, cue_list, playback;
    uint64_t effects, master, director, frame;
} LumenVersions;
typedef struct {
    int cue_number, cue_index, cue_count, next_cue_number;
    double transition_progress;   /* 0..1, 1 = settled */
    int transition_active, in_delay, follow;
    double follow_time, follow_remaining;  /* follow_remaining <0: none */
    double cue_level, grand_master;
    int blackout;
    double time_seconds;
    uint64_t frame;
} LumenPlaybackState;
typedef struct {
    int fixture_id;
    char attribute[32];
    int universe, channel, bits;  /* channel: 1-based start */
    double default_value, live_value, effective_value;
    int programmer_present;
    double programmer_value;
} LumenSlotValue;
typedef void (*LumenChangeCallback)(uint32_t domain_mask,
                                    const LumenVersions* versions,
                                    void* userdata);
int lumen_engine_versions(LumenEngine* engine, LumenVersions* out);
int lumen_engine_set_change_callback(LumenEngine* engine,
                                     LumenChangeCallback cb, void* userdata);
int lumen_engine_playback_state(LumenEngine* engine, LumenPlaybackState* out);
/* Fixture live values by flat slot index (model row) or fixture+attribute. */
int lumen_engine_slot_count(LumenEngine* engine);
int lumen_engine_slot_value(LumenEngine* engine, int index, LumenSlotValue* out);
int lumen_engine_fixture_attribute_value(LumenEngine* engine, int fixture_id,
                                         const char* attribute,
                                         LumenSlotValue* out);
/* 1 = programmer value present (*out set), 0 = absent, -1 = unknown. */
int lumen_engine_programmer_value(LumenEngine* engine, int fixture_id,
                                  const char* attribute, double* out);
int lumen_engine_release_programmer(LumenEngine* engine, int fixture_id,
                                    const char* attribute);
/* Executor / playback levels. */
int lumen_engine_set_cue_level(LumenEngine* engine, double value01);
double lumen_engine_cue_level(LumenEngine* engine);
double lumen_engine_grand_master(LumenEngine* engine);
int lumen_engine_blackout(LumenEngine* engine);
int lumen_engine_release_cues(LumenEngine* engine);
int lumen_engine_store_cue(LumenEngine* engine, int cue_number,
                           const char* name, double fade_in_seconds);
/* Patch through the bridge (demo/virtual only). 1 = ok, 0 = rejected
 * (reason in lumen_engine_last_error). */
int lumen_engine_patch_fixture(LumenEngine* engine, int fixture_id,
                               const char* name, const char* profile_id,
                               const char* mode_name, int universe, int address);
int lumen_engine_unpatch_fixture(LumenEngine* engine, int fixture_id);
int lumen_engine_move_fixture(LumenEngine* engine, int fixture_id,
                              int universe, int address);
/* DMX monitor. Either snapshot buffer may be NULL. Returns 512 or 0. */
int lumen_engine_universe_count(LumenEngine* engine);
int lumen_engine_universe_id_at(LumenEngine* engine, int index);
int lumen_engine_universe_snapshot2(LumenEngine* engine, int universe,
                                    uint8_t* requested512,
                                    uint8_t* effective512);
int lumen_engine_active_channels(LumenEngine* engine);
int lumen_engine_effect_count(LumenEngine* engine);
/* One-shot JSON of all bindable live values (see liveStateJson). */
int lumen_engine_live_state_json(LumenEngine* engine, char* buf, int buf_len);

#ifdef __cplusplus
} /* extern "C" */
#endif

#endif /* LUMEN_ENGINE_C_API_H */

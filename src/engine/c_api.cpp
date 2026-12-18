#include "lumen/engine/c_api.h"
#include "lumen/engine/show_engine.hpp"

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>

struct LumenEngine {
    lumen::engine::ShowEngine engine;
    std::string lastError;
    LumenChangeCallback changeCb = nullptr;
    void* changeUserdata = nullptr;
};

namespace {
using lumen::engine::ShowEngine;

int writeString(const std::string& s, char* buf, int bufLen) {
    const int needed = static_cast<int>(s.size());
    if (buf && bufLen > 0) {
        const int n = std::min(needed, bufLen - 1);
        std::memcpy(buf, s.data(), static_cast<std::size_t>(n));
        buf[n] = '\0';
    }
    return needed;
}
template <typename Fn>
int guard(LumenEngine* e, Fn&& fn) {
    if (!e) return 0;
    try {
        return fn(e->engine);
    } catch (const std::exception& ex) {
        e->lastError = ex.what();
        return 0;
    } catch (...) {
        e->lastError = "unknown exception";
        return 0;
    }
}
lumen::audio::Section sectionFromIndex(int i) {
    using lumen::audio::Section;
    switch (i) {
        case 0: return Section::Intro;
        case 1: return Section::Build;
        case 2: return Section::Drop;
        case 3: return Section::Breakdown;
        case 4: return Section::Outro;
        default: return Section::Unknown;
    }
}
} // namespace

extern "C" {

LumenEngine* lumen_engine_create_demo(void) {
    try {
        auto holder = std::make_unique<LumenEngine>();
        holder->engine = ShowEngine::createDemoShow();
        return holder.release();
    } catch (...) { return nullptr; }
}
LumenEngine* lumen_engine_create_synthetic(int fixture_count) {
    if (fixture_count < 0) return nullptr;
    try {
        auto holder = std::make_unique<LumenEngine>();
        holder->engine = ShowEngine::createSyntheticShow(fixture_count);
        return holder.release();
    } catch (...) { return nullptr; }
}
void lumen_engine_destroy(LumenEngine* engine) { delete engine; }
int lumen_engine_last_error(LumenEngine* engine, char* buf, int buf_len) {
    if (!engine) return writeString("null engine handle", buf, buf_len);
    return writeString(engine->lastError, buf, buf_len);
}

int lumen_engine_go(LumenEngine* e) {
    return guard(e, [](ShowEngine& s) { return s.go() ? 1 : 0; });
}
int lumen_engine_back(LumenEngine* e) {
    return guard(e, [](ShowEngine& s) { return s.back() ? 1 : 0; });
}
int lumen_engine_goto_cue(LumenEngine* e, int cue_number) {
    return guard(e, [&](ShowEngine& s) { return s.gotoCue(cue_number) ? 1 : 0; });
}
int lumen_engine_current_cue(LumenEngine* e) {
    return guard(e, [](ShowEngine& s) { return s.currentCueNumber(); });
}

int lumen_engine_tick(LumenEngine* e, double dt_seconds) {
    return guard(e, [&](ShowEngine& s) { s.tick(dt_seconds); return 1; });
}
int lumen_engine_run_frames(LumenEngine* e, int frames) {
    if (frames < 0) return 0;
    return guard(e, [&](ShowEngine& s) { s.runFrames(frames); return 1; });
}
int lumen_engine_advance(LumenEngine* e, double seconds) {
    if (seconds < 0) return 0;
    return guard(e, [&](ShowEngine& s) { s.advance(seconds); return 1; });
}
double lumen_engine_time(LumenEngine* e) { return e ? e->engine.now() : 0.0; }
uint64_t lumen_engine_frame_count(LumenEngine* e) {
    return e ? e->engine.frameCount() : 0;
}

int lumen_engine_set_programmer(LumenEngine* e, int fixture_id,
                                const char* attribute, double value01) {
    if (!attribute) return 0;
    return guard(e, [&](ShowEngine& s) {
        const bool ok = s.setProgrammerAttribute(fixture_id, attribute, value01);
        if (!ok && e) e->lastError = "unknown fixture/attribute";
        return ok ? 1 : 0;
    });
}
int lumen_engine_clear_programmer(LumenEngine* e) {
    return guard(e, [](ShowEngine& s) { s.clearProgrammer(); return 1; });
}
int lumen_engine_set_grand_master(LumenEngine* e, double value01) {
    return guard(e, [&](ShowEngine& s) { s.setGrandMaster(value01); return 1; });
}
int lumen_engine_set_blackout(LumenEngine* e, int on) {
    return guard(e, [&](ShowEngine& s) { s.setBlackout(on != 0); return 1; });
}

int lumen_engine_add_effect(LumenEngine* e, int effect_id, const char* attribute,
                            int first_fixture, int last_fixture,
                            const char* waveform, double speed_hz,
                            double amplitude, double offset, double phase_spread) {
    if (!attribute || !waveform) return 0;
    return guard(e, [&](ShowEngine& s) {
        lumen::engine::AiIntent intent;
        intent.subsystem = lumen::engine::kSubsystemEffects;
        intent.action = "add";
        intent.params = {{"id", effect_id}, {"firstFixture", first_fixture},
                         {"lastFixture", last_fixture}, {"speed", speed_hz},
                         {"amplitude", amplitude}, {"offset", offset},
                         {"phaseSpread", phase_spread}};
        intent.text = {{"attribute", attribute}, {"waveform", waveform}};
        std::vector<std::string> errors;
        auto rollback = s.applyAiIntentDirect(intent, &errors);
        if (!errors.empty()) { e->lastError = errors.front(); return 0; }
        return 1;
    });
}
int lumen_engine_set_effect_running(LumenEngine* e, int effect_id, int running) {
    return guard(e, [&](ShowEngine& s) {
        return s.setEffectRunning(effect_id, running != 0) ? 1 : 0;
    });
}

int lumen_engine_director_load_neural(LumenEngine* e, const char* model_json_path) {
    if (!model_json_path) return 0;
    return guard(e, [&](ShowEngine& s) {
        std::string error;
        const bool ok = s.loadNeuralModel(model_json_path, &error);
        if (!ok) e->lastError = error;
        return ok ? 1 : 0;
    });
}
int lumen_engine_director_simulate(LumenEngine* e, double bpm, double energy,
                                   double bass_ratio, int section, int use_neural) {
    return guard(e, [&](ShowEngine& s) {
        lumen::engine::AudioState audio = s.audioState();
        audio.bpm = bpm; audio.energy = energy; audio.bassRatio = bass_ratio;
        audio.section = sectionFromIndex(section);
        audio.silence = false;
        std::string error;
        const bool ok = s.directorSimulate(audio, use_neural != 0, &error);
        if (!ok) e->lastError = error;
        return ok ? 1 : 0;
    });
}
int lumen_engine_director_set_enabled(LumenEngine* e, int enabled) {
    return guard(e, [&](ShowEngine& s) { s.setDirectorEnabled(enabled != 0); return 1; });
}

int lumen_engine_dmx_channel(LumenEngine* e, int universe, int channel1to512) {
    return guard(e, [&](ShowEngine& s) {
        return static_cast<int>(s.dmxChannel(universe, channel1to512));
    });
}
int lumen_engine_requested_channel(LumenEngine* e, int universe, int channel1to512) {
    return guard(e, [&](ShowEngine& s) {
        return static_cast<int>(s.requestedChannel(universe, channel1to512));
    });
}
int lumen_engine_universe_snapshot(LumenEngine* e, int universe, uint8_t* out512) {
    if (!out512) return 0;
    return guard(e, [&](ShowEngine& s) {
        for (const auto& u : s.currentFrame().universes) {
            if (u.universe == universe) {
                std::memcpy(out512, u.effective.data(), 512);
                return 512;
            }
        }
        e->lastError = "unknown universe";
        return 0;
    });
}
int lumen_engine_fixture_count(LumenEngine* e) {
    return guard(e, [](ShowEngine& s) { return static_cast<int>(s.fixtureCount()); });
}

int lumen_engine_fixture_list_json(LumenEngine* e, char* buf, int buf_len) {
    if (!e) return -1;
    return guard(e, [&](ShowEngine& s) { return writeString(s.fixtureListJson(), buf, buf_len); });
}
int lumen_engine_cue_list_json(LumenEngine* e, char* buf, int buf_len) {
    if (!e) return -1;
    return guard(e, [&](ShowEngine& s) { return writeString(s.cueListJson(), buf, buf_len); });
}
int lumen_engine_diagnostics_json(LumenEngine* e, char* buf, int buf_len) {
    if (!e) return -1;
    return guard(e, [&](ShowEngine& s) { return writeString(s.diagnosticsJson(), buf, buf_len); });
}
int lumen_engine_ai_snapshot_json(LumenEngine* e, const char* subsystem,
                                  char* buf, int buf_len) {
    if (!e || !subsystem) return -1;
    if (!e->engine.aiHooks().hasHook(subsystem)) {
        e->lastError = std::string("unknown subsystem '") + subsystem + "'";
        return -1;
    }
    return writeString(e->engine.aiHooks().snapshot(subsystem), buf, buf_len);
}

} // extern "C"

namespace {
LumenVersions toCVersions(const lumen::engine::LiveVersions& v) {
    return {v.patch, v.programmer, v.cueList, v.playback,
            v.effects, v.master, v.director, v.frame};
}
void fillSlot(const lumen::engine::SlotValue& sv, LumenSlotValue* out) {
    *out = LumenSlotValue{};
    out->fixture_id = sv.fixtureId;
    const std::size_t n = std::min(sv.attribute.size(), sizeof(out->attribute) - 1);
    std::memcpy(out->attribute, sv.attribute.data(), n);
    out->attribute[n] = '\0';
    out->universe = sv.universe; out->channel = sv.channel; out->bits = sv.bits;
    out->default_value = sv.defaultValue;
    out->live_value = sv.liveValue; out->effective_value = sv.effectiveValue;
    out->programmer_present = sv.programmerPresent ? 1 : 0;
    out->programmer_value = sv.programmerValue;
}
} // namespace

extern "C" {
int lumen_engine_versions(LumenEngine* e, LumenVersions* out) {
    if (!e || !out) return 0;
    *out = toCVersions(e->engine.versions());
    return 1;
}
int lumen_engine_set_change_callback(LumenEngine* e, LumenChangeCallback cb,
                                     void* userdata) {
    if (!e) return 0;
    e->changeCb = cb; e->changeUserdata = userdata;
    if (!cb) { e->engine.setChangeCallback(nullptr); return 1; }
    e->engine.setChangeCallback(
        [e](std::uint32_t mask, const lumen::engine::LiveVersions& v) {
            if (e->changeCb) {
                const LumenVersions cv = toCVersions(v);
                e->changeCb(mask, &cv, e->changeUserdata);
            }
        });
    return 1;
}
int lumen_engine_playback_state(LumenEngine* e, LumenPlaybackState* out) {
    if (!e || !out) return 0;
    const auto pb = e->engine.playbackState();
    *out = LumenPlaybackState{};
    out->cue_number = pb.cueNumber; out->cue_index = pb.cueIndex;
    out->cue_count = pb.cueCount; out->next_cue_number = pb.nextCueNumber;
    out->transition_progress = pb.transitionProgress;
    out->transition_active = pb.transitionActive ? 1 : 0;
    out->in_delay = pb.inDelay ? 1 : 0;
    out->follow = pb.follow ? 1 : 0;
    out->follow_time = pb.followTime;
    out->follow_remaining = pb.followRemainingSeconds;
    out->cue_level = pb.cueLevel; out->grand_master = pb.grandMaster;
    out->blackout = pb.blackout ? 1 : 0;
    out->time_seconds = pb.timeSeconds; out->frame = pb.frame;
    return 1;
}
int lumen_engine_slot_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.slotCount()) : 0;
}
int lumen_engine_slot_value(LumenEngine* e, int index, LumenSlotValue* out) {
    if (!e || !out || index < 0) return 0;
    lumen::engine::SlotValue sv;
    if (!e->engine.slotValue(static_cast<std::size_t>(index), sv)) return 0;
    fillSlot(sv, out);
    return 1;
}
int lumen_engine_fixture_attribute_value(LumenEngine* e, int fixture_id,
                                         const char* attribute,
                                         LumenSlotValue* out) {
    if (!e || !attribute || !out) return 0;
    lumen::engine::SlotValue sv;
    if (!e->engine.fixtureAttributeValue(fixture_id, attribute, sv)) return 0;
    fillSlot(sv, out);
    return 1;
}
int lumen_engine_programmer_value(LumenEngine* e, int fixture_id,
                                  const char* attribute, double* out) {
    if (!e || !attribute) return -1;
    lumen::engine::SlotValue sv;
    if (!e->engine.fixtureAttributeValue(fixture_id, attribute, sv)) return -1;
    if (!sv.programmerPresent) return 0;
    if (out) *out = sv.programmerValue;
    return 1;
}
int lumen_engine_release_programmer(LumenEngine* e, int fixture_id,
                                    const char* attribute) {
    if (!attribute) return 0;
    return guard(e, [&](ShowEngine& s) {
        return s.releaseProgrammerAttribute(fixture_id, attribute) ? 1 : 0;
    });
}
int lumen_engine_set_cue_level(LumenEngine* e, double v) {
    return guard(e, [&](ShowEngine& s) { s.setCueLevel(v); return 1; });
}
double lumen_engine_cue_level(LumenEngine* e) { return e ? e->engine.cueLevel() : 0.0; }
double lumen_engine_grand_master(LumenEngine* e) { return e ? e->engine.grandMaster() : 0.0; }
int lumen_engine_blackout(LumenEngine* e) { return e && e->engine.blackout() ? 1 : 0; }
int lumen_engine_release_cues(LumenEngine* e) {
    return guard(e, [](ShowEngine& s) { s.releaseCues(); return 1; });
}
int lumen_engine_store_cue(LumenEngine* e, int cue_number, const char* name,
                           double fade_in) {
    return guard(e, [&](ShowEngine& s) {
        return s.storeCueFromProgrammer(cue_number, name ? name : "", fade_in) ? 1 : 0;
    });
}
int lumen_engine_patch_fixture(LumenEngine* e, int fixture_id, const char* name,
                               const char* profile_id, const char* mode_name,
                               int universe, int address) {
    if (!name || !profile_id || !mode_name) return 0;
    return guard(e, [&](ShowEngine& s) {
        auto r = s.patchFixture({fixture_id, name, profile_id, mode_name,
                                 universe, address});
        if (!r.ok) e->lastError = r.error;
        return r.ok ? 1 : 0;
    });
}
int lumen_engine_unpatch_fixture(LumenEngine* e, int fixture_id) {
    return guard(e, [&](ShowEngine& s) {
        auto r = s.unpatchFixture(fixture_id);
        if (!r.ok) e->lastError = r.error;
        return r.ok ? 1 : 0;
    });
}
int lumen_engine_move_fixture(LumenEngine* e, int fixture_id, int universe,
                              int address) {
    return guard(e, [&](ShowEngine& s) {
        auto r = s.moveFixture(fixture_id, universe, address);
        if (!r.ok) e->lastError = r.error;
        return r.ok ? 1 : 0;
    });
}
int lumen_engine_universe_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.universeCount()) : 0;
}
int lumen_engine_universe_id_at(LumenEngine* e, int index) {
    return (e && index >= 0)
        ? e->engine.universeIdAt(static_cast<std::size_t>(index)) : 0;
}
int lumen_engine_universe_snapshot2(LumenEngine* e, int universe,
                                    uint8_t* requested512, uint8_t* effective512) {
    if (!requested512 && !effective512) return 0;
    return guard(e, [&](ShowEngine& s) {
        const int n = s.universeSnapshot(universe, requested512, effective512);
        if (n == 0) e->lastError = "unknown universe";
        return n;
    });
}
int lumen_engine_active_channels(LumenEngine* e) {
    return e ? e->engine.activeChannels() : 0;
}
int lumen_engine_effect_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.effectCount()) : 0;
}
int lumen_engine_live_state_json(LumenEngine* e, char* buf, int buf_len) {
    if (!e) return -1;
    return guard(e, [&](ShowEngine& s) { return writeString(s.liveStateJson(), buf, buf_len); });
}
} // extern "C"

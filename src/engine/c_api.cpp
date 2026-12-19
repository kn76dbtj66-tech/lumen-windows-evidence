#include "lumen/engine/c_api.h"
#include "lumen/engine/show_engine.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <map>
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
        const bool ok = s.setEffectRunning(effect_id, running != 0);
        if (!ok) e->lastError = "no effect " + std::to_string(effect_id);
        return ok ? 1 : 0;
    });
}
namespace {
int effectExplicit(LumenEngine* e, const char* action, int effect_id,
                   const char* name, const char* attribute,
                   const char* fixture_ids_csv, const char* waveform,
                   double speed_hz, double amplitude, double offset,
                   double phase_spread, double phase_offset,
                   double pulse_width, int running) {
    if (!attribute || !fixture_ids_csv || !waveform) return 0;
    return guard(e, [&](ShowEngine& s) {
        lumen::engine::AiIntent intent;
        intent.subsystem = lumen::engine::kSubsystemEffects;
        intent.action = action;
        intent.params = {{"id", effect_id}, {"speed", speed_hz},
                         {"amplitude", amplitude}, {"offset", offset},
                         {"phaseSpread", phase_spread},
                         {"phaseOffset", phase_offset},
                         {"pulseWidth", pulse_width},
                         {"running", running != 0 ? 1.0 : 0.0}};
        intent.text = {{"name", name ? name : "Effect"},
                       {"attribute", attribute},
                       {"fixtures", fixture_ids_csv},
                       {"waveform", waveform}};
        std::vector<std::string> errors;
        auto rollback = s.applyAiIntentDirect(intent, &errors);
        (void)rollback;
        if (!errors.empty()) { e->lastError = errors.front(); return 0; }
        e->lastError.clear();
        return 1;
    });
}
} // namespace
int lumen_engine_add_effect_explicit(LumenEngine* e, int effect_id,
                                     const char* name, const char* attribute,
                                     const char* fixture_ids_csv,
                                     const char* waveform, double speed_hz,
                                     double amplitude, double offset,
                                     double phase_spread, double phase_offset,
                                     double pulse_width, int running) {
    return effectExplicit(e, "add", effect_id, name, attribute,
                          fixture_ids_csv, waveform, speed_hz, amplitude,
                          offset, phase_spread, phase_offset, pulse_width,
                          running);
}
int lumen_engine_update_effect_explicit(LumenEngine* e, int effect_id,
                                        const char* name, const char* attribute,
                                        const char* fixture_ids_csv,
                                        const char* waveform, double speed_hz,
                                        double amplitude, double offset,
                                        double phase_spread, double phase_offset,
                                        double pulse_width, int running) {
    return effectExplicit(e, "update", effect_id, name, attribute,
                          fixture_ids_csv, waveform, speed_hz, amplitude,
                          offset, phase_spread, phase_offset, pulse_width,
                          running);
}
int lumen_engine_remove_effect(LumenEngine* e, int effect_id) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = s.removeEffect(effect_id);
        if (!ok) e->lastError = "no effect " + std::to_string(effect_id);
        return ok ? 1 : 0;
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
int lumen_engine_group_list_json(LumenEngine* e, char* buf, int buf_len) {
    if (!e) return -1;
    return guard(e, [&](ShowEngine& s) { return writeString(s.groupListJson(), buf, buf_len); });
}
int lumen_engine_preset_list_json(LumenEngine* e, char* buf, int buf_len) {
    if (!e) return -1;
    return guard(e, [&](ShowEngine& s) { return writeString(s.presetListJson(), buf, buf_len); });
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
            v.effects, v.master, v.director, v.frame, v.park,
            v.highlight, v.fxSnapshot, v.sneak, v.blind, v.alignFan,
            v.home, v.clone, v.progdata, v.attrdata, v.paldata,
            v.macrodata, v.teachdata, v.userdata, v.tcdata,
            v.beatdata, v.cmddata};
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
    out->parked_present = sv.parkedPresent ? 1 : 0;
    out->parked_value = sv.parkedValue;
    out->highlight_present = sv.highlightPresent ? 1 : 0;
    out->highlight_value = sv.highlightValue;
    out->highlight_role = sv.highlightRole;
    out->fx_snapshot_present = sv.fxSnapshotPresent ? 1 : 0;
    out->fx_snapshot_value = sv.fxSnapshotValue;
    out->sneak_present = sv.sneakPresent ? 1 : 0;
    out->sneak_value = sv.sneakValue;
    out->sneak_from = sv.sneakFrom;
    out->sneak_base = sv.sneakBase;
    out->blind_present = sv.blindPresent ? 1 : 0;
    out->blind_value_present = sv.blindValuePresent ? 1 : 0;
    out->blind_value = sv.blindValue;
    out->blind_base_present = sv.blindBasePresent ? 1 : 0;
    out->blind_base_value = sv.blindBaseValue;
    out->blind_conflict = sv.blindConflict ? 1 : 0;
    out->blind_merged_present = sv.blindMergedPresent ? 1 : 0;
    out->blind_merged_value = sv.blindMergedValue;
    out->align_fan_present = sv.alignFanPresent ? 1 : 0;
    out->align_fan_index = sv.alignFanIndex;
    out->align_fan_base_present = sv.alignFanBasePresent ? 1 : 0;
    out->align_fan_base_value = sv.alignFanBaseValue;
    out->align_fan_preview_present = sv.alignFanPreviewPresent ? 1 : 0;
    out->align_fan_preview_value = sv.alignFanPreviewValue;
    out->align_fan_changed = sv.alignFanChanged ? 1 : 0;
    out->align_fan_clamped = sv.alignFanClamped ? 1 : 0;
    out->align_fan_stale = sv.alignFanStale ? 1 : 0;
    out->align_fan_phase_present = sv.alignFanPhasePresent ? 1 : 0;
    out->align_fan_phase_deg = sv.alignFanPhaseDeg;
    out->home_present = sv.homePresent ? 1 : 0;
    out->home_index = sv.homeIndex;
    out->home_base_present = sv.homeBasePresent ? 1 : 0;
    out->home_base_value = sv.homeBaseValue;
    out->home_preview_present = sv.homePreviewPresent ? 1 : 0;
    out->home_preview_value = sv.homePreviewValue;
    out->home_changed = sv.homeChanged ? 1 : 0;
    out->home_stale = sv.homeStale ? 1 : 0;
    out->home_role = sv.homeRole;
    out->clone_present = sv.clonePresent ? 1 : 0;
    out->clone_index = sv.cloneIndex;
    out->clone_base_present = sv.cloneBasePresent ? 1 : 0;
    out->clone_base_value = sv.cloneBaseValue;
    out->clone_source_base_present = sv.cloneSourceBasePresent ? 1 : 0;
    out->clone_source_base_value = sv.cloneSourceBaseValue;
    out->clone_preview_present = sv.clonePreviewPresent ? 1 : 0;
    out->clone_preview_value = sv.clonePreviewValue;
    out->clone_changed = sv.cloneChanged ? 1 : 0;
    out->clone_stale = sv.cloneStale ? 1 : 0;
    out->clone_role = sv.cloneRole;
    out->progdata_present = sv.progdataPresent ? 1 : 0;
    out->progdata_index = sv.progdataIndex;
    out->progdata_stored_value = sv.progdataStoredValue;
    out->progdata_base_present = sv.progdataBasePresent ? 1 : 0;
    out->progdata_base_value = sv.progdataBaseValue;
    out->progdata_preview_present = sv.progdataPreviewPresent ? 1 : 0;
    out->progdata_preview_value = sv.progdataPreviewValue;
    out->progdata_changed = sv.progdataChanged ? 1 : 0;
    out->progdata_stale = sv.progdataStale ? 1 : 0;
    out->progdata_role = sv.progdataRole;
    out->attrdata_present = sv.attrdataPresent ? 1 : 0;
    out->attrdata_index = sv.attrdataIndex;
    out->attrdata_base_present = sv.attrdataBasePresent ? 1 : 0;
    out->attrdata_base_value = sv.attrdataBaseValue;
    out->attrdata_preview_present = sv.attrdataPreviewPresent ? 1 : 0;
    out->attrdata_preview_value = sv.attrdataPreviewValue;
    out->attrdata_changed = sv.attrdataChanged ? 1 : 0;
    out->attrdata_stale = sv.attrdataStale ? 1 : 0;
    out->attrdata_role = sv.attrdataRole;
    out->paldata_present = sv.paldataPresent ? 1 : 0;
    out->paldata_index = sv.paldataIndex;
    out->paldata_position = sv.paldataPosition;
    out->paldata_base_present = sv.paldataBasePresent ? 1 : 0;
    out->paldata_base_value = sv.paldataBaseValue;
    out->paldata_preview_present = sv.paldataPreviewPresent ? 1 : 0;
    out->paldata_preview_value = sv.paldataPreviewValue;
    out->paldata_changed = sv.paldataChanged ? 1 : 0;
    out->paldata_stale = sv.paldataStale ? 1 : 0;
    out->paldata_role = sv.paldataRole;
}
// Strict ordered fixture-id CSV for sneak targets (no empty tokens,
// no trailing comma; duplicates/unpatched refused by the engine).
bool parseSneakTargets(LumenEngine* e, const char* csv,
                       std::vector<int>& out) {
    out.clear();
    if (!csv || !*csv) {
        if (e) e->lastError = "sneak refused (empty targets)";
        return false;
    }
    const std::string text(csv);
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t comma = text.find(',', pos);
        const std::string tok = text.substr(
            pos, comma == std::string::npos ? std::string::npos
                                            : comma - pos);
        char* end = nullptr;
        const long v = std::strtol(tok.c_str(), &end, 10);
        if (tok.empty() || !end || *end != '\0' || v <= 0 ||
            v > 1000000000L) {
            if (e) e->lastError =
                "sneak refused (bad target id '" + tok + "')";
            return false;
        }
        out.push_back(static_cast<int>(v));
        if (comma == std::string::npos) break;
        pos = comma + 1;
        if (pos == text.size()) {
            if (e) e->lastError = "sneak refused (trailing comma)";
            return false;
        }
    }
    return true;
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
int lumen_engine_park(LumenEngine* e, int fixture_id, const char* attribute,
                      double value01, const char* source) {
    if (!attribute) return 0;
    return guard(e, [&](ShowEngine& s) {
        const bool ok = s.parkAttribute(fixture_id, attribute, value01,
                                        source ? source : "manual");
        if (!ok && e) e->lastError = "park refused (unknown fixture/"
            "attribute, non-finite value or bad source)";
        return ok ? 1 : 0;
    });
}
int lumen_engine_unpark(LumenEngine* e, int fixture_id, const char* attribute) {
    if (!attribute) return 0;
    return guard(e, [&](ShowEngine& s) {
        return s.unparkAttribute(fixture_id, attribute) ? 1 : 0;
    });
}
int lumen_engine_unpark_fixture(LumenEngine* e, int fixture_id) {
    return guard(e, [&](ShowEngine& s) { return s.unparkFixture(fixture_id); });
}
int lumen_engine_clear_park(LumenEngine* e) {
    return guard(e, [](ShowEngine& s) { s.clearPark(); return 1; });
}
int lumen_engine_park_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.parkCount()) : 0;
}
int lumen_engine_park_value(LumenEngine* e, int fixture_id,
                            const char* attribute, double* out) {
    if (!e || !attribute) return -1;
    lumen::engine::SlotValue sv;
    if (!e->engine.fixtureAttributeValue(fixture_id, attribute, sv)) return -1;
    const auto v = e->engine.parkValue(fixture_id, attribute);
    if (!v) return 0;
    if (out) *out = *v;
    return 1;
}
int lumen_engine_park_state_json(LumenEngine* e, char* buf, int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.parkStateJson(), buf, buf_len);
}
int lumen_engine_set_highlight(LumenEngine* e, const char* mode,
                               const char* selection_csv, int step,
                               double level, double others_factor) {
    if (!mode) return 0;
    std::vector<int> selection;
    if (selection_csv && *selection_csv) {
        const std::string csv(selection_csv);
        std::size_t pos = 0;
        while (pos <= csv.size()) {
            const std::size_t comma = csv.find(',', pos);
            const std::string tok = csv.substr(
                pos, comma == std::string::npos ? std::string::npos
                                                : comma - pos);
            char* end = nullptr;
            const long v = std::strtol(tok.c_str(), &end, 10);
            if (tok.empty() || !end || *end != '\0' || v <= 0 ||
                v > 1000000000L) {
                if (e) e->lastError =
                    "highlight refused (bad selection id '" + tok + "')";
                return 0;
            }
            selection.push_back(static_cast<int>(v));
            if (comma == std::string::npos) break;
            pos = comma + 1;
            if (pos == csv.size()) {  // trailing comma = empty token
                if (e) e->lastError = "highlight refused (trailing comma)";
                return 0;
            }
        }
    }
    return guard(e, [&](ShowEngine& s) {
        const bool ok = s.setHighlight(mode, selection, step, level,
                                       others_factor);
        if (!ok && e) e->lastError = "highlight refused (bad mode/levels/"
            "selection/step; state unchanged)";
        return ok ? 1 : 0;
    });
}
int lumen_engine_clear_highlight(LumenEngine* e) {
    return guard(e, [](ShowEngine& s) { s.clearHighlight(); return 1; });
}
int lumen_engine_highlight_active(LumenEngine* e) {
    return e && e->engine.highlightActive() ? 1 : 0;
}
int lumen_engine_highlight_selection_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.highlightState().selection.size())
             : 0;
}
int lumen_engine_highlight_state_json(LumenEngine* e, char* buf, int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.highlightStateJson(), buf, buf_len);
}
int lumen_engine_adopt_fx_snapshot(LumenEngine* e, const char* entries,
                                   const char* source, double phase) {
    if (!entries || !*entries) {
        if (e) e->lastError = "fx snapshot refused (empty entries)";
        return 0;
    }
    // Strict "fixture:ATTR=value;..." parse; any malformed token
    // refuses the whole adopt before the engine is touched.
    std::vector<lumen::engine::FxSnapshotEntry> parsed;
    const std::string text(entries);
    std::size_t pos = 0;
    while (pos <= text.size()) {
        const std::size_t semi = text.find(';', pos);
        const std::string tok = text.substr(
            pos, semi == std::string::npos ? std::string::npos : semi - pos);
        const std::size_t colon = tok.find(':');
        const std::size_t eq = tok.find('=', colon == std::string::npos
                                                 ? 0 : colon);
        char* end = nullptr;
        const std::string fidText =
            colon == std::string::npos ? std::string()
                                       : tok.substr(0, colon);
        const long fid = colon == std::string::npos
            ? 0 : std::strtol(fidText.c_str(), &end, 10);
        const bool fidOk = colon != std::string::npos && end &&
            *end == '\0' && fid > 0 && fid <= 1000000000L;
        double value = 0.0;
        bool valueOk = false;
        if (eq != std::string::npos && eq + 1 < tok.size()) {
            char* vend = nullptr;
            value = std::strtod(tok.c_str() + eq + 1, &vend);
            valueOk = vend && *vend == '\0';
        }
        if (!fidOk || eq == std::string::npos || eq <= colon + 1 ||
            !valueOk) {
            if (e) e->lastError =
                "fx snapshot refused (bad entry '" + tok + "')";
            return 0;
        }
        lumen::engine::FxSnapshotEntry entry;
        entry.fixtureId = static_cast<int>(fid);
        entry.attribute = tok.substr(colon + 1, eq - colon - 1);
        entry.value = value;
        parsed.push_back(entry);
        if (semi == std::string::npos) break;
        pos = semi + 1;
        if (pos == text.size()) {
            if (e) e->lastError = "fx snapshot refused (trailing ';')";
            return 0;
        }
    }
    return guard(e, [&](ShowEngine& s) {
        const bool ok = s.adoptFxSnapshot(parsed, source ? source : "fx2",
                                          phase);
        if (!ok && e) e->lastError = "fx snapshot refused (unknown "
            "fixture/attribute, duplicate, bad value/source/phase; "
            "previous snapshot retained)";
        return ok ? 1 : 0;
    });
}
int lumen_engine_clear_fx_snapshot(LumenEngine* e) {
    return guard(e, [](ShowEngine& s) { s.clearFxSnapshot(); return 1; });
}
int lumen_engine_fx_snapshot_active(LumenEngine* e) {
    return e && e->engine.fxSnapshotActive() ? 1 : 0;
}
int lumen_engine_fx_snapshot_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.fxSnapshotCount()) : 0;
}
int lumen_engine_fx_snapshot_value(LumenEngine* e, int fixture_id,
                                   const char* attribute, double* out) {
    if (!e || !attribute) return -1;
    const auto v = e->engine.fxSnapshotValue(fixture_id, attribute);
    if (v) {
        if (out) *out = *v;
        return 1;
    }
    lumen::engine::SlotValue sv;
    return e->engine.fixtureAttributeValue(fixture_id, attribute, sv)
        ? 0 : -1;
}
int lumen_engine_fx_snapshot_state_json(LumenEngine* e, char* buf,
                                        int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.fxSnapshotStateJson(), buf, buf_len);
}
int lumen_engine_sneak_preview_json(LumenEngine* e, const char* targets_csv,
                                    const char* scope, const char* curve,
                                    double duration, double stagger,
                                    char* buf, int buf_len) {
    if (!e || !scope || !curve) return -1;
    std::vector<int> targets;
    if (!parseSneakTargets(e, targets_csv, targets)) return -1;
    auto preview = e->engine.sneakPreviewJson(targets, scope, curve,
                                              duration, stagger);
    if (!preview) {
        e->lastError = "sneak preview refused (bad targets/scope/curve/"
            "timing or no programmer values in scope)";
        return -1;
    }
    return writeString(*preview, buf, buf_len);
}
int lumen_engine_sneak_start(LumenEngine* e, const char* targets_csv,
                             const char* scope, const char* curve,
                             double duration, double stagger) {
    if (!scope || !curve) return 0;
    std::vector<int> targets;
    if (!parseSneakTargets(e, targets_csv, targets)) return 0;
    return guard(e, [&](ShowEngine& s) {
        const bool ok = s.startSneak(targets, scope, curve, duration,
                                     stagger);
        if (!ok && e) e->lastError = "sneak refused (bad targets/scope/"
            "curve/timing, no programmer values in scope, or already "
            "running; state unchanged)";
        return ok ? 1 : 0;
    });
}
int lumen_engine_sneak_cancel(LumenEngine* e) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = s.cancelSneak();
        if (!ok && e) e->lastError = "sneak cancel refused (not running)";
        return ok ? 1 : 0;
    });
}
int lumen_engine_sneak_complete(LumenEngine* e) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = s.completeSneak();
        if (!ok && e) e->lastError = "sneak complete refused (not running)";
        return ok ? 1 : 0;
    });
}
int lumen_engine_sneak_undo(LumenEngine* e) {
    return guard(e, [](ShowEngine& s) { return s.sneakUndo() ? 1 : 0; });
}
int lumen_engine_sneak_redo(LumenEngine* e) {
    return guard(e, [](ShowEngine& s) { return s.sneakRedo() ? 1 : 0; });
}
int lumen_engine_sneak_running(LumenEngine* e) {
    return e && e->engine.sneakRunning() ? 1 : 0;
}
int lumen_engine_sneak_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.sneakState().entries.size()) : 0;
}
int lumen_engine_sneak_value(LumenEngine* e, int fixture_id,
                             const char* attribute, double* out) {
    if (!e || !attribute) return -1;
    const auto v = e->engine.sneakValue(fixture_id, attribute);
    if (v) {
        if (out) *out = *v;
        return 1;
    }
    lumen::engine::SlotValue sv;
    return e->engine.fixtureAttributeValue(fixture_id, attribute, sv)
        ? 0 : -1;
}
int lumen_engine_sneak_state_json(LumenEngine* e, char* buf, int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.sneakStateJson(), buf, buf_len);
}
namespace {
int blindCall(LumenEngine* e, const char* what,
              const std::function<bool(ShowEngine&)>& fn) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = fn(s);
        if (!ok && e)
            e->lastError = std::string("blind ") + what +
                " refused (no session, bad value/strategy/side, "
                "unknown identity, non-diff resolve, or unresolved "
                "conflicts; state unchanged)";
        return ok ? 1 : 0;
    });
}
}  // namespace
int lumen_engine_blind_capture(LumenEngine* e) {
    return blindCall(e, "capture",
                     [](ShowEngine& s) { return s.blindCapture(); });
}
int lumen_engine_blind_set(LumenEngine* e, int fixture_id,
                           const char* attribute, double value01) {
    if (!attribute) return 0;
    return blindCall(e, "set", [&](ShowEngine& s) {
        return s.blindSet(fixture_id, attribute, value01);
    });
}
int lumen_engine_blind_remove(LumenEngine* e, int fixture_id,
                              const char* attribute) {
    if (!attribute) return 0;
    return blindCall(e, "remove", [&](ShowEngine& s) {
        return s.blindRemove(fixture_id, attribute);
    });
}
int lumen_engine_blind_reset(LumenEngine* e) {
    return blindCall(e, "reset",
                     [](ShowEngine& s) { return s.blindReset(); });
}
int lumen_engine_blind_set_strategy(LumenEngine* e, const char* strategy) {
    if (!strategy) return 0;
    return blindCall(e, "strategy", [&](ShowEngine& s) {
        return s.blindSetStrategy(strategy);
    });
}
int lumen_engine_blind_resolve(LumenEngine* e, int fixture_id,
                               const char* attribute, const char* side) {
    if (!attribute || !side) return 0;
    return blindCall(e, "resolve", [&](ShowEngine& s) {
        return s.blindResolve(fixture_id, attribute, side);
    });
}
int lumen_engine_blind_resolve_all(LumenEngine* e, const char* side) {
    if (!e || !side) return -1;
    return guard(e, [&](ShowEngine& s) {
        const int n = s.blindResolveAll(side);
        if (n < 0) e->lastError = "blind resolve-all refused (bad side)";
        return n;
    });
}
int lumen_engine_blind_apply(LumenEngine* e) {
    return blindCall(e, "apply",
                     [](ShowEngine& s) { return s.blindApply(); });
}
int lumen_engine_blind_discard(LumenEngine* e) {
    return blindCall(e, "discard",
                     [](ShowEngine& s) { return s.blindDiscard(); });
}
int lumen_engine_blind_undo(LumenEngine* e) {
    return blindCall(e, "undo",
                     [](ShowEngine& s) { return s.blindUndo(); });
}
int lumen_engine_blind_redo(LumenEngine* e) {
    return blindCall(e, "redo",
                     [](ShowEngine& s) { return s.blindRedo(); });
}
int lumen_engine_blind_captured(LumenEngine* e) {
    return e && e->engine.blindCaptured() ? 1 : 0;
}
int lumen_engine_blind_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.blindState().entries.size()) : 0;
}
int lumen_engine_blind_conflict_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.blindState().conflictCount) : 0;
}
int lumen_engine_blind_value(LumenEngine* e, int fixture_id,
                             const char* attribute, double* out) {
    if (!e || !attribute) return -1;
    const auto v = e->engine.blindValue(fixture_id, attribute);
    if (v) {
        if (out) *out = *v;
        return 1;
    }
    lumen::engine::SlotValue sv;
    if (e->engine.fixtureAttributeValue(fixture_id, attribute, sv))
        return 0;
    // Inactive session identity (unpatched): known, blind-absent.
    for (const auto& entry : e->engine.blindState().entries) {
        std::string attr(attribute);
        for (char& c : attr)
            c = static_cast<char>(std::toupper(
                static_cast<unsigned char>(c)));
        if (entry.fixtureId == fixture_id && entry.attribute == attr)
            return 0;
    }
    return -1;
}
int lumen_engine_blind_state_json(LumenEngine* e, char* buf, int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.blindStateJson(), buf, buf_len);
}

namespace {
int alignFanCall(LumenEngine* e, const char* what,
                 const std::function<bool(ShowEngine&)>& fn) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = fn(s);
        if (!ok && e)
            e->lastError = std::string("align/fan ") + what +
                " refused (no session, bad op/params, missing "
                "values/grid, phase apply, or stale preview; "
                "state unchanged)";
        return ok ? 1 : 0;
    });
}
bool parseAlignFanCapture(
    const char* idsCsv, const char* gridCsv,
    std::vector<lumen::engine::AlignFanCaptureRow>& rows) {
    rows.clear();
    if (!idsCsv || !*idsCsv) return false;
    std::vector<std::pair<double, double>> grid;
    const bool hasGrid = gridCsv && *gridCsv;
    if (hasGrid) {
        const std::string text(gridCsv);
        std::size_t pos = 0;
        while (pos < text.size()) {
            const std::size_t comma = text.find(',', pos);
            const std::string tok = text.substr(
                pos, comma == std::string::npos ? std::string::npos
                                                : comma - pos);
            const std::size_t colon = tok.find(':');
            if (colon == std::string::npos) return false;
            const std::string xs = tok.substr(0, colon);
            const std::string ys = tok.substr(colon + 1);
            char* end = nullptr;
            const double x = std::strtod(xs.c_str(), &end);
            if (!end || *end != '\0') return false;
            const double y = std::strtod(ys.c_str(), &end);
            if (!end || *end != '\0') return false;
            grid.push_back({x, y});
            if (comma == std::string::npos) break;
            pos = comma + 1;
            if (pos == text.size()) return false;
        }
    }
    const std::string text(idsCsv);
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t comma = text.find(',', pos);
        const std::string tok = text.substr(
            pos, comma == std::string::npos ? std::string::npos
                                            : comma - pos);
        if (tok.empty()) return false;
        char* end = nullptr;
        const long v = std::strtol(tok.c_str(), &end, 10);
        if (!end || *end != '\0' || v <= 0 || v > 100000) return false;
        lumen::engine::AlignFanCaptureRow row;
        row.fixtureId = static_cast<int>(v);
        rows.push_back(row);
        if (comma == std::string::npos) break;
        pos = comma + 1;
        if (pos == text.size()) return false;
    }
    if (hasGrid) {
        if (grid.size() != rows.size()) return false;
        for (std::size_t i = 0; i < rows.size(); ++i) {
            rows[i].hasGrid = true;
            rows[i].gridX = grid[i].first;
            rows[i].gridY = grid[i].second;
        }
    }
    return !rows.empty();
}
}  // namespace
int lumen_engine_align_fan_capture(LumenEngine* e, const char* attribute,
                                   const char* ids_csv,
                                   const char* grid_csv) {
    if (!attribute) return 0;
    std::vector<lumen::engine::AlignFanCaptureRow> rows;
    if (!parseAlignFanCapture(ids_csv, grid_csv, rows)) {
        if (e) e->lastError = "align/fan capture refused (bad ids/grid CSV)";
        return 0;
    }
    return alignFanCall(e, "capture", [&](ShowEngine& s) {
        return s.alignFanCapture(attribute, rows);
    });
}
int lumen_engine_align_fan_op(LumenEngine* e, const char* op, double a,
                              double b, uint32_t seed) {
    if (!op) return 0;
    return alignFanCall(e, "op", [&](ShowEngine& s) {
        return s.alignFanOp(op, a, b, seed);
    });
}
int lumen_engine_align_fan_clear_preview(LumenEngine* e) {
    return alignFanCall(e, "clear-preview",
                        [](ShowEngine& s) { return s.alignFanClearPreview(); });
}
int lumen_engine_align_fan_apply(LumenEngine* e) {
    return alignFanCall(e, "apply",
                        [](ShowEngine& s) { return s.alignFanApply(); });
}
int lumen_engine_align_fan_discard(LumenEngine* e) {
    return alignFanCall(e, "discard",
                        [](ShowEngine& s) { return s.alignFanDiscard(); });
}
int lumen_engine_align_fan_undo(LumenEngine* e) {
    return alignFanCall(e, "undo",
                        [](ShowEngine& s) { return s.alignFanUndo(); });
}
int lumen_engine_align_fan_redo(LumenEngine* e) {
    return alignFanCall(e, "redo",
                        [](ShowEngine& s) { return s.alignFanRedo(); });
}
int lumen_engine_align_fan_captured(LumenEngine* e) {
    return e && e->engine.alignFanCaptured() ? 1 : 0;
}
int lumen_engine_align_fan_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.alignFanState().entries.size()) : 0;
}
int lumen_engine_align_fan_changed_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.alignFanState().changedCount) : 0;
}
int lumen_engine_align_fan_stale_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.alignFanState().staleCount) : 0;
}
int lumen_engine_align_fan_preview_value(LumenEngine* e, int fixture_id,
                                         double* out) {
    if (!e) return -1;
    for (const auto& entry : e->engine.alignFanState().entries)
        if (entry.fixtureId == fixture_id) {
            if (!entry.previewPresent) return 0;
            if (out) *out = entry.previewValue;
            return 1;
        }
    return -1;
}
int lumen_engine_align_fan_state_json(LumenEngine* e, char* buf,
                                      int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.alignFanStateJson(), buf, buf_len);
}
namespace {
// Strict ordered fixture-id CSV for home/clone capture.
bool parseHomeCloneIds(LumenEngine* e, const char* csv,
                       std::vector<int>& out) {
    out.clear();
    if (!csv || !*csv) {
        if (e) e->lastError = "home/clone refused (empty ids)";
        return false;
    }
    const std::string text(csv);
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t comma = text.find(',', pos);
        const std::string tok = text.substr(
            pos, comma == std::string::npos ? std::string::npos
                                            : comma - pos);
        char* end = nullptr;
        const long v = std::strtol(tok.c_str(), &end, 10);
        if (tok.empty() || !end || *end != '\0' || v <= 0 ||
            v > 100000) {
            if (e) e->lastError =
                "home/clone refused (bad fixture id '" + tok + "')";
            return false;
        }
        out.push_back(static_cast<int>(v));
        if (comma == std::string::npos) break;
        pos = comma + 1;
        if (pos == text.size()) {
            if (e) e->lastError = "home/clone refused (trailing comma)";
            return false;
        }
    }
    return !out.empty();
}
int homeCall(LumenEngine* e, const char* what,
             const std::function<bool(ShowEngine&)>& fn) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = fn(s);
        if (!ok && e)
            e->lastError = std::string("home ") + what +
                " refused (no session, bad selection/scope/default, "
                "or stale preview; state unchanged)";
        return ok ? 1 : 0;
    });
}
int cloneCall(LumenEngine* e, const char* what,
              const std::function<bool(ShowEngine&)>& fn) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = fn(s);
        if (!ok && e)
            e->lastError = std::string("clone ") + what +
                " refused (no session, bad source/targets/scope/mode, "
                "or stale preview; state unchanged)";
        return ok ? 1 : 0;
    });
}
}  // namespace
int lumen_engine_home_set_default(LumenEngine* e, const char* attribute,
                                  double value01) {
    if (!attribute) return 0;
    return homeCall(e, "set-default", [&](ShowEngine& s) {
        return s.homeSetDefault(attribute, value01);
    });
}
int lumen_engine_home_remove_default(LumenEngine* e,
                                     const char* attribute) {
    if (!attribute) return 0;
    return homeCall(e, "remove-default", [&](ShowEngine& s) {
        return s.homeRemoveDefault(attribute);
    });
}
int lumen_engine_home_reset_defaults(LumenEngine* e) {
    return homeCall(e, "reset-defaults",
                    [](ShowEngine& s) { return s.homeResetDefaults(); });
}
int lumen_engine_home_default_value(LumenEngine* e, const char* attribute,
                                    double* out) {
    if (!e || !attribute) return -1;
    const auto v = e->engine.homeDefaultValue(attribute);
    if (!v) return 0;
    if (out) *out = *v;
    return 1;
}
int lumen_engine_home_capture(LumenEngine* e, const char* ids_csv,
                              const char* scope) {
    if (!scope) return 0;
    std::vector<int> ids;
    if (!parseHomeCloneIds(e, ids_csv, ids)) return 0;
    return homeCall(e, "capture", [&](ShowEngine& s) {
        return s.homeCapture(ids, scope);
    });
}
int lumen_engine_home_preview(LumenEngine* e, const char* scope) {
    if (!scope) return 0;
    return homeCall(e, "preview", [&](ShowEngine& s) {
        return s.homePreview(scope);
    });
}
int lumen_engine_home_clear_preview(LumenEngine* e) {
    return homeCall(e, "clear-preview",
                    [](ShowEngine& s) { return s.homeClearPreview(); });
}
int lumen_engine_home_apply(LumenEngine* e) {
    return homeCall(e, "apply",
                    [](ShowEngine& s) { return s.homeApply(); });
}
int lumen_engine_home_discard(LumenEngine* e) {
    return homeCall(e, "discard",
                    [](ShowEngine& s) { return s.homeDiscard(); });
}
int lumen_engine_home_undo(LumenEngine* e) {
    return homeCall(e, "undo", [](ShowEngine& s) { return s.homeUndo(); });
}
int lumen_engine_home_redo(LumenEngine* e) {
    return homeCall(e, "redo", [](ShowEngine& s) { return s.homeRedo(); });
}
int lumen_engine_home_captured(LumenEngine* e) {
    return e && e->engine.homeCaptured() ? 1 : 0;
}
int lumen_engine_home_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.homeState().entries.size()) : 0;
}
int lumen_engine_home_changed_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.homeState().changedCount) : 0;
}
int lumen_engine_home_stale_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.homeState().staleCount) : 0;
}
int lumen_engine_home_preview_value(LumenEngine* e, int fixture_id,
                                    const char* attribute, double* out) {
    if (!e || !attribute) return -1;
    std::string attr(attribute);
    for (char& c : attr)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (const auto& entry : e->engine.homeState().entries)
        if (entry.fixtureId == fixture_id && entry.attribute == attr) {
            const auto v = e->engine.homePreviewValue(fixture_id,
                                                      attribute);
            if (!v) return 0;
            if (out) *out = *v;
            return 1;
        }
    return -1;
}
int lumen_engine_home_state_json(LumenEngine* e, char* buf, int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.homeStateJson(), buf, buf_len);
}
int lumen_engine_clone_capture(LumenEngine* e, int source_fixture,
                               const char* targets_csv, const char* scope,
                               const char* mode) {
    if (!scope || !mode) return 0;
    std::vector<int> ids;
    if (!parseHomeCloneIds(e, targets_csv, ids)) return 0;
    return cloneCall(e, "capture", [&](ShowEngine& s) {
        return s.cloneCapture(source_fixture, ids, scope, mode);
    });
}
int lumen_engine_clone_preview(LumenEngine* e, const char* scope,
                               const char* mode) {
    if (!scope || !mode) return 0;
    return cloneCall(e, "preview", [&](ShowEngine& s) {
        return s.clonePreview(scope, mode);
    });
}
int lumen_engine_clone_clear_preview(LumenEngine* e) {
    return cloneCall(e, "clear-preview",
                     [](ShowEngine& s) { return s.cloneClearPreview(); });
}
int lumen_engine_clone_apply(LumenEngine* e) {
    return cloneCall(e, "apply",
                     [](ShowEngine& s) { return s.cloneApply(); });
}
int lumen_engine_clone_discard(LumenEngine* e) {
    return cloneCall(e, "discard",
                     [](ShowEngine& s) { return s.cloneDiscard(); });
}
int lumen_engine_clone_undo(LumenEngine* e) {
    return cloneCall(e, "undo",
                     [](ShowEngine& s) { return s.cloneUndo(); });
}
int lumen_engine_clone_redo(LumenEngine* e) {
    return cloneCall(e, "redo",
                     [](ShowEngine& s) { return s.cloneRedo(); });
}
int lumen_engine_clone_captured(LumenEngine* e) {
    return e && e->engine.cloneCaptured() ? 1 : 0;
}
int lumen_engine_clone_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.cloneState().entries.size()) : 0;
}
int lumen_engine_clone_changed_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.cloneState().changedCount) : 0;
}
int lumen_engine_clone_stale_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.cloneState().staleCount) : 0;
}
int lumen_engine_clone_preview_value(LumenEngine* e, int fixture_id,
                                     const char* attribute, double* out) {
    if (!e || !attribute) return -1;
    std::string attr(attribute);
    for (char& c : attr)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (const auto& entry : e->engine.cloneState().entries)
        if (entry.fixtureId == fixture_id && entry.attribute == attr) {
            const auto v = e->engine.clonePreviewValue(fixture_id,
                                                       attribute);
            if (!v) return 0;
            if (out) *out = *v;
            return 1;
        }
    return -1;
}
int lumen_engine_clone_state_json(LumenEngine* e, char* buf, int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.cloneStateJson(), buf, buf_len);
}
namespace {
// Strict fixture-id CSV for progdata registry/template apply.
// Empty text = empty set (registry only; template apply refuses
// empty in the engine). Duplicates collapse in the engine.
bool parseProgdataIds(LumenEngine* e, const char* csv,
                      std::vector<int>& out) {
    out.clear();
    if (!csv) {
        if (e) e->lastError = "progdata refused (null fixture list)";
        return false;
    }
    const std::string text(csv);
    if (text.empty()) return true;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t comma = text.find(',', pos);
        std::string tok = text.substr(
            pos, comma == std::string::npos ? std::string::npos
                                            : comma - pos);
        const auto begin = tok.find_first_not_of(" \t");
        const auto end = tok.find_last_not_of(" \t");
        tok = begin == std::string::npos
                  ? std::string()
                  : tok.substr(begin, end - begin + 1);
        char* endPtr = nullptr;
        const long v = std::strtol(tok.c_str(), &endPtr, 10);
        if (tok.empty() || !endPtr || *endPtr != '\0' || v <= 0 ||
            v > 100000) {
            if (e)
                e->lastError =
                    "progdata refused (bad fixture id '" + tok + "')";
            return false;
        }
        out.push_back(static_cast<int>(v));
        if (comma == std::string::npos) break;
        pos = comma + 1;
        if (pos == text.size()) {
            if (e) e->lastError = "progdata refused (trailing comma)";
            return false;
        }
    }
    return true;
}
// Template values "attribute=value,..." (strict int; range and
// normalization collisions are refused by the engine).
bool parseProgdataValues(LumenEngine* e, const char* csv,
                         std::map<std::string, int>& out) {
    out.clear();
    if (!csv) {
        if (e) e->lastError = "progdata refused (null template values)";
        return false;
    }
    const std::string text(csv);
    if (text.empty()) return true;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t comma = text.find(',', pos);
        const std::string item = text.substr(
            pos, comma == std::string::npos ? std::string::npos
                                            : comma - pos);
        const std::size_t eq = item.find('=');
        auto trim = [](std::string value) {
            const auto begin = value.find_first_not_of(" \t");
            const auto end = value.find_last_not_of(" \t");
            return begin == std::string::npos
                       ? std::string()
                       : value.substr(begin, end - begin + 1);
        };
        const std::string key =
            eq == std::string::npos ? std::string() : trim(item.substr(0, eq));
        const std::string num =
            eq == std::string::npos ? std::string() : trim(item.substr(eq + 1));
        char* endPtr = nullptr;
        const long v = std::strtol(num.c_str(), &endPtr, 10);
        if (eq == std::string::npos || key.empty() || num.empty() ||
            !endPtr || *endPtr != '\0' || v < -1000000 || v > 1000000 ||
            !out.emplace(key, static_cast<int>(v)).second) {
            if (e)
                e->lastError =
                    "progdata refused (bad template value '" + item + "')";
            return false;
        }
        if (comma == std::string::npos) break;
        pos = comma + 1;
        if (pos == text.size()) {
            if (e) e->lastError = "progdata refused (trailing comma)";
            return false;
        }
    }
    return true;
}
int progdataCall(LumenEngine* e, const char* what,
                 const std::function<bool(ShowEngine&)>& fn) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = fn(s);
        if (!ok && e)
            e->lastError = std::string("progdata ") + what +
                " refused (bad id/name/fixtures/values, missing "
                "template/group/selection, empty stored values, or "
                "stale preview; state unchanged)";
        return ok ? 1 : 0;
    });
}
}  // namespace
int lumen_engine_progdata_add_group(LumenEngine* e, const char* id,
                                    const char* name,
                                    const char* fixtures_csv) {
    if (!id || !name) return 0;
    std::vector<int> ids;
    if (!parseProgdataIds(e, fixtures_csv, ids)) return 0;
    return progdataCall(e, "add-group", [&](ShowEngine& s) {
        return s.progdataAddGroup(id, name, ids);
    });
}
int lumen_engine_progdata_replace_group(LumenEngine* e, const char* id,
                                        const char* name,
                                        const char* fixtures_csv) {
    if (!id || !name) return 0;
    std::vector<int> ids;
    if (!parseProgdataIds(e, fixtures_csv, ids)) return 0;
    return progdataCall(e, "replace-group", [&](ShowEngine& s) {
        return s.progdataReplaceGroup(id, name, ids);
    });
}
int lumen_engine_progdata_remove_group(LumenEngine* e, const char* id) {
    if (!id) return 0;
    return progdataCall(e, "remove-group", [&](ShowEngine& s) {
        return s.progdataRemoveGroup(id);
    });
}
int lumen_engine_progdata_add_selection(LumenEngine* e, const char* id,
                                        const char* name,
                                        const char* fixtures_csv) {
    if (!id || !name) return 0;
    std::vector<int> ids;
    if (!parseProgdataIds(e, fixtures_csv, ids)) return 0;
    return progdataCall(e, "add-selection", [&](ShowEngine& s) {
        return s.progdataAddSelection(id, name, ids);
    });
}
int lumen_engine_progdata_replace_selection(LumenEngine* e, const char* id,
                                            const char* name,
                                            const char* fixtures_csv) {
    if (!id || !name) return 0;
    std::vector<int> ids;
    if (!parseProgdataIds(e, fixtures_csv, ids)) return 0;
    return progdataCall(e, "replace-selection", [&](ShowEngine& s) {
        return s.progdataReplaceSelection(id, name, ids);
    });
}
int lumen_engine_progdata_remove_selection(LumenEngine* e, const char* id) {
    if (!id) return 0;
    return progdataCall(e, "remove-selection", [&](ShowEngine& s) {
        return s.progdataRemoveSelection(id);
    });
}
int lumen_engine_progdata_add_template(LumenEngine* e, const char* id,
                                       const char* name,
                                       const char* values_csv) {
    if (!id || !name) return 0;
    std::map<std::string, int> values;
    if (!parseProgdataValues(e, values_csv, values)) return 0;
    return progdataCall(e, "add-template", [&](ShowEngine& s) {
        return s.progdataAddTemplate(id, name, values);
    });
}
int lumen_engine_progdata_replace_template(LumenEngine* e, const char* id,
                                           const char* name,
                                           const char* values_csv) {
    if (!id || !name) return 0;
    std::map<std::string, int> values;
    if (!parseProgdataValues(e, values_csv, values)) return 0;
    return progdataCall(e, "replace-template", [&](ShowEngine& s) {
        return s.progdataReplaceTemplate(id, name, values);
    });
}
int lumen_engine_progdata_remove_template(LumenEngine* e, const char* id) {
    if (!id) return 0;
    return progdataCall(e, "remove-template", [&](ShowEngine& s) {
        return s.progdataRemoveTemplate(id);
    });
}
int lumen_engine_progdata_apply_template_stored(
    LumenEngine* e, const char* template_id, const char* fixtures_csv) {
    if (!template_id) return 0;
    std::vector<int> ids;
    if (!parseProgdataIds(e, fixtures_csv, ids)) return 0;
    return progdataCall(e, "apply-template-stored", [&](ShowEngine& s) {
        return s.progdataApplyTemplateToStored(template_id, ids);
    });
}
int lumen_engine_progdata_apply_template_group_stored(
    LumenEngine* e, const char* template_id, const char* group_id) {
    if (!template_id || !group_id) return 0;
    return progdataCall(e, "apply-template-group-stored",
                        [&](ShowEngine& s) {
                            return s.progdataApplyTemplateGroupToStored(
                                template_id, group_id);
                        });
}
int lumen_engine_progdata_apply_template_selection_stored(
    LumenEngine* e, const char* template_id, const char* selection_id) {
    if (!template_id || !selection_id) return 0;
    return progdataCall(e, "apply-template-selection-stored",
                        [&](ShowEngine& s) {
                            return s.progdataApplyTemplateSelectionToStored(
                                template_id, selection_id);
                        });
}
int lumen_engine_progdata_set_stored_value(LumenEngine* e, int fixture_id,
                                           const char* attribute,
                                           int value) {
    if (!attribute) return 0;
    return progdataCall(e, "set-stored-value", [&](ShowEngine& s) {
        return s.progdataSetStoredValue(fixture_id, attribute, value);
    });
}
int lumen_engine_progdata_remove_stored_value(LumenEngine* e,
                                              int fixture_id,
                                              const char* attribute) {
    if (!attribute) return 0;
    return progdataCall(e, "remove-stored-value", [&](ShowEngine& s) {
        return s.progdataRemoveStoredValue(fixture_id, attribute);
    });
}
int lumen_engine_progdata_clear_stored_values(LumenEngine* e) {
    return progdataCall(e, "clear-stored-values", [](ShowEngine& s) {
        return s.progdataClearStoredValues();
    });
}
int lumen_engine_progdata_set_profile_name(LumenEngine* e,
                                           const char* name) {
    if (!name) return 0;
    return progdataCall(e, "set-profile-name", [&](ShowEngine& s) {
        return s.progdataSetProfileName(name);
    });
}
int lumen_engine_progdata_import_profile(LumenEngine* e,
                                         const char* encoded) {
    if (!encoded) return 0;
    return progdataCall(e, "import-profile", [&](ShowEngine& s) {
        return s.progdataImportProfile(encoded);
    });
}
int lumen_engine_progdata_export_profile(LumenEngine* e, char* buf,
                                         int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.progdataExportProfile(), buf, buf_len);
}
int lumen_engine_progdata_search_groups(LumenEngine* e, const char* text,
                                        int fixture, int min_count,
                                        int max_count, int sort_idx,
                                        int descending) {
    if (!text) return 0;
    return progdataCall(e, "search-groups", [&](ShowEngine& s) {
        return s.progdataSearchGroups(text, fixture, min_count, max_count,
                                      sort_idx, descending != 0);
    });
}
int lumen_engine_progdata_search_selections(LumenEngine* e,
                                            const char* text,
                                            int fixture, int min_count,
                                            int max_count, int sort_idx,
                                            int descending) {
    if (!text) return 0;
    return progdataCall(e, "search-selections", [&](ShowEngine& s) {
        return s.progdataSearchSelections(text, fixture, min_count,
                                          max_count, sort_idx,
                                          descending != 0);
    });
}
int lumen_engine_progdata_capture_stored(LumenEngine* e) {
    return progdataCall(e, "capture-stored", [](ShowEngine& s) {
        return s.progdataCaptureStored();
    });
}
int lumen_engine_progdata_preview(LumenEngine* e) {
    return progdataCall(e, "preview",
                        [](ShowEngine& s) { return s.progdataPreview(); });
}
int lumen_engine_progdata_clear_preview(LumenEngine* e) {
    return progdataCall(e, "clear-preview", [](ShowEngine& s) {
        return s.progdataClearPreview();
    });
}
int lumen_engine_progdata_apply(LumenEngine* e) {
    return progdataCall(e, "apply",
                        [](ShowEngine& s) { return s.progdataApply(); });
}
int lumen_engine_progdata_discard(LumenEngine* e) {
    return progdataCall(e, "discard",
                        [](ShowEngine& s) { return s.progdataDiscard(); });
}
int lumen_engine_progdata_session_undo(LumenEngine* e) {
    return progdataCall(e, "session-undo", [](ShowEngine& s) {
        return s.progdataSessionUndo();
    });
}
int lumen_engine_progdata_session_redo(LumenEngine* e) {
    return progdataCall(e, "session-redo", [](ShowEngine& s) {
        return s.progdataSessionRedo();
    });
}
int lumen_engine_progdata_undo(LumenEngine* e) {
    return progdataCall(e, "undo",
                        [](ShowEngine& s) { return s.progdataUndo(); });
}
int lumen_engine_progdata_redo(LumenEngine* e) {
    return progdataCall(e, "redo",
                        [](ShowEngine& s) { return s.progdataRedo(); });
}
int lumen_engine_progdata_captured(LumenEngine* e) {
    return e && e->engine.progdataCaptured() ? 1 : 0;
}
int lumen_engine_progdata_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.progdataState().entries.size())
             : 0;
}
int lumen_engine_progdata_changed_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.progdataState().changedCount)
             : 0;
}
int lumen_engine_progdata_stale_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.progdataState().staleCount) : 0;
}
int lumen_engine_progdata_preview_value(LumenEngine* e, int fixture_id,
                                        const char* attribute,
                                        double* out) {
    if (!e || !attribute) return -1;
    std::string attr(attribute);
    for (char& c : attr)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (const auto& entry : e->engine.progdataState().entries)
        if (entry.fixtureId == fixture_id && entry.attribute == attr) {
            const auto v =
                e->engine.progdataPreviewValue(fixture_id, attribute);
            if (!v) return 0;
            if (out) *out = *v;
            return 1;
        }
    return -1;
}
int lumen_engine_progdata_state_json(LumenEngine* e, char* buf,
                                     int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.progdataStateJson(), buf, buf_len);
}
namespace {
// Strict CSV helpers for the attrdata C API (no empty tokens, no
// trailing comma; engine validation remains the authority).
bool parseAttrdataIds(LumenEngine* e, const char* csv,
                      std::vector<std::string>& out) {
    out.clear();
    if (!csv) {
        if (e) e->lastError = "attrdata refused (null id list)";
        return false;
    }
    const std::string text(csv);
    if (text.empty()) return true;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t comma = text.find(',', pos);
        std::string tok = text.substr(
            pos, comma == std::string::npos ? std::string::npos
                                            : comma - pos);
        const auto begin = tok.find_first_not_of(" \t");
        const auto end = tok.find_last_not_of(" \t");
        tok = begin == std::string::npos
                  ? std::string()
                  : tok.substr(begin, end - begin + 1);
        if (tok.empty()) {
            if (e) e->lastError = "attrdata refused (empty id in list)";
            return false;
        }
        out.push_back(tok);
        if (comma == std::string::npos) break;
        pos = comma + 1;
        if (pos == text.size()) {
            if (e) e->lastError = "attrdata refused (trailing comma)";
            return false;
        }
    }
    return true;
}
bool parseAttrdataValue(LumenEngine* e, const char* kind, const char* csv,
                        lumen::attrdata::Value& out) {
    if (!kind || !csv) {
        if (e) e->lastError = "attrdata refused (null kind/value)";
        return false;
    }
    std::vector<std::string> parts;
    const std::string text(csv);
    std::size_t pos = 0;
    while (true) {
        const std::size_t comma = text.find(',', pos);
        std::string tok = text.substr(
            pos, comma == std::string::npos ? std::string::npos
                                            : comma - pos);
        const auto begin = tok.find_first_not_of(" \t");
        const auto end = tok.find_last_not_of(" \t");
        tok = begin == std::string::npos
                  ? std::string()
                  : tok.substr(begin, end - begin + 1);
        parts.push_back(tok);
        if (comma == std::string::npos) break;
        pos = comma + 1;
    }
    auto doubles = [&](std::size_t count, double* values) {
        if (parts.size() != count) return false;
        for (std::size_t i = 0; i < count; ++i) {
            if (parts[i].empty()) return false;
            char* endPtr = nullptr;
            values[i] = std::strtod(parts[i].c_str(), &endPtr);
            if (endPtr == parts[i].c_str() || *endPtr != '\0' ||
                !std::isfinite(values[i]))
                return false;
        }
        return true;
    };
    const std::string kindText(kind);
    bool ok = false;
    if (kindText == "scalar") {
        double value = 0.0;
        ok = doubles(1, &value);
        if (ok) out = value;
    } else if (kindText == "color") {
        ok = parts.size() == 4;
        std::array<unsigned int, 4> channels{};
        for (std::size_t i = 0; ok && i < 4; ++i) {
            char* endPtr = nullptr;
            const long value = std::strtol(parts[i].c_str(), &endPtr, 10);
            ok = !parts[i].empty() && endPtr != parts[i].c_str() &&
                 *endPtr == '\0' && value >= 0 && value <= 255;
            if (ok) channels[i] = static_cast<unsigned int>(value);
        }
        if (ok)
            out = lumen::attrdata::Color{
                static_cast<std::uint8_t>(channels[0]),
                static_cast<std::uint8_t>(channels[1]),
                static_cast<std::uint8_t>(channels[2]),
                static_cast<std::uint8_t>(channels[3])};
    } else if (kindText == "beam") {
        std::array<double, 6> values{};
        ok = doubles(6, values.data());
        if (ok)
            out = lumen::attrdata::Beam{values[0], values[1], values[2],
                                        values[3], values[4], values[5]};
    } else if (kindText == "depth") {
        std::array<double, 3> values{};
        ok = doubles(3, values.data());
        if (ok)
            out = lumen::attrdata::Depth{values[0], values[1], values[2]};
    }
    if (!ok && e)
        e->lastError = "attrdata refused (bad kind/value '" + kindText +
                       "' / '" + text + "')";
    return ok;
}
bool attrdataColorArgs(int r, int g, int b, int w,
                       lumen::attrdata::Color& out) {
    for (const int channel : {r, g, b, w})
        if (channel < 0 || channel > 255) return false;
    out = lumen::attrdata::Color{static_cast<std::uint8_t>(r),
                                 static_cast<std::uint8_t>(g),
                                 static_cast<std::uint8_t>(b),
                                 static_cast<std::uint8_t>(w)};
    return true;
}
int attrdataCall(LumenEngine* e, const char* what,
                 const std::function<bool(ShowEngine&)>& fn) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = fn(s);
        if (!ok && e)
            e->lastError = std::string("attrdata ") + what +
                " refused (bad id/name/value, missing color/preset/"
                "template, empty registry/selection, duplicate "
                "identity, or stale preview; state unchanged)";
        return ok ? 1 : 0;
    });
}
}  // namespace
int lumen_engine_attrdata_set_attribute(LumenEngine* e, const char* id,
                                        const char* label,
                                        const char* unit,
                                        const char* kind,
                                        const char* value_csv) {
    if (!id || !label || !unit) return 0;
    lumen::attrdata::Value value;
    if (!parseAttrdataValue(e, kind, value_csv, value)) return 0;
    return attrdataCall(e, "set-attribute", [&](ShowEngine& s) {
        return s.attrdataSetAttribute(
            lumen::attrdata::Attribute{id, label, unit, value});
    });
}
int lumen_engine_attrdata_remove_attribute(LumenEngine* e,
                                           const char* id) {
    if (!id) return 0;
    return attrdataCall(e, "remove-attribute", [&](ShowEngine& s) {
        return s.attrdataRemoveAttribute(id);
    });
}
int lumen_engine_attrdata_clear_attributes(LumenEngine* e) {
    return attrdataCall(e, "clear-attributes", [](ShowEngine& s) {
        return s.attrdataClearAttributes();
    });
}
int lumen_engine_attrdata_add_color(LumenEngine* e, const char* name,
                                    int r, int g, int b, int w) {
    if (!name) return 0;
    lumen::attrdata::Color color;
    if (!attrdataColorArgs(r, g, b, w, color)) return 0;
    return attrdataCall(e, "add-color", [&](ShowEngine& s) {
        return s.attrdataAddColor(name, color);
    });
}
int lumen_engine_attrdata_replace_color(LumenEngine* e, const char* name,
                                        int r, int g, int b, int w) {
    if (!name) return 0;
    lumen::attrdata::Color color;
    if (!attrdataColorArgs(r, g, b, w, color)) return 0;
    return attrdataCall(e, "replace-color", [&](ShowEngine& s) {
        return s.attrdataReplaceColor(name, color);
    });
}
int lumen_engine_attrdata_remove_color(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return attrdataCall(e, "remove-color", [&](ShowEngine& s) {
        return s.attrdataRemoveColor(name);
    });
}
int lumen_engine_attrdata_apply_color_stored(LumenEngine* e,
                                             const char* name,
                                             const char* attribute_id) {
    if (!name || !attribute_id) return 0;
    return attrdataCall(e, "apply-color-stored", [&](ShowEngine& s) {
        return s.attrdataApplyColorToStored(name, attribute_id);
    });
}
int lumen_engine_attrdata_save_preset(LumenEngine* e, const char* id,
                                      const char* name,
                                      const char* attribute_ids_csv) {
    if (!id || !name) return 0;
    std::vector<std::string> ids;
    if (!parseAttrdataIds(e, attribute_ids_csv, ids)) return 0;
    return attrdataCall(e, "save-preset", [&](ShowEngine& s) {
        return s.attrdataSavePreset(id, name, ids);
    });
}
int lumen_engine_attrdata_replace_preset(LumenEngine* e, const char* id,
                                         const char* name,
                                         const char* attribute_ids_csv) {
    if (!id || !name) return 0;
    std::vector<std::string> ids;
    if (!parseAttrdataIds(e, attribute_ids_csv, ids)) return 0;
    return attrdataCall(e, "replace-preset", [&](ShowEngine& s) {
        return s.attrdataReplacePreset(id, name, ids);
    });
}
int lumen_engine_attrdata_remove_preset(LumenEngine* e, const char* id) {
    if (!id) return 0;
    return attrdataCall(e, "remove-preset", [&](ShowEngine& s) {
        return s.attrdataRemovePreset(id);
    });
}
int lumen_engine_attrdata_apply_preset_stored(LumenEngine* e,
                                              const char* id) {
    if (!id) return 0;
    return attrdataCall(e, "apply-preset-stored", [&](ShowEngine& s) {
        return s.attrdataApplyPresetToStored(id);
    });
}
int lumen_engine_attrdata_save_template(LumenEngine* e, const char* id,
                                        const char* name,
                                        const char* attribute_ids_csv) {
    if (!id || !name) return 0;
    std::vector<std::string> ids;
    if (!parseAttrdataIds(e, attribute_ids_csv, ids)) return 0;
    return attrdataCall(e, "save-template", [&](ShowEngine& s) {
        return s.attrdataSaveTemplate(id, name, ids);
    });
}
int lumen_engine_attrdata_replace_template(
    LumenEngine* e, const char* id, const char* name,
    const char* attribute_ids_csv) {
    if (!id || !name) return 0;
    std::vector<std::string> ids;
    if (!parseAttrdataIds(e, attribute_ids_csv, ids)) return 0;
    return attrdataCall(e, "replace-template", [&](ShowEngine& s) {
        return s.attrdataReplaceTemplate(id, name, ids);
    });
}
int lumen_engine_attrdata_remove_template(LumenEngine* e, const char* id) {
    if (!id) return 0;
    return attrdataCall(e, "remove-template", [&](ShowEngine& s) {
        return s.attrdataRemoveTemplate(id);
    });
}
int lumen_engine_attrdata_apply_template_stored(LumenEngine* e,
                                                const char* id) {
    if (!id) return 0;
    return attrdataCall(e, "apply-template-stored", [&](ShowEngine& s) {
        return s.attrdataApplyTemplateToStored(id);
    });
}
int lumen_engine_attrdata_set_profile_name(LumenEngine* e,
                                           const char* name) {
    if (!name) return 0;
    return attrdataCall(e, "set-profile-name", [&](ShowEngine& s) {
        return s.attrdataSetProfileName(name);
    });
}
int lumen_engine_attrdata_import_profile(LumenEngine* e,
                                         const char* encoded) {
    if (!encoded) return 0;
    return attrdataCall(e, "import-profile", [&](ShowEngine& s) {
        return s.attrdataImportProfile(encoded);
    });
}
int lumen_engine_attrdata_export_profile(LumenEngine* e, char* buf,
                                         int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.attrdataExportProfile(), buf, buf_len);
}
int lumen_engine_attrdata_search_attributes(LumenEngine* e,
                                            const char* text,
                                            int kind_idx, int sort_idx,
                                            int descending) {
    if (!text) return 0;
    return attrdataCall(e, "search-attributes", [&](ShowEngine& s) {
        return s.attrdataSearchAttributes(text, kind_idx, sort_idx,
                                          descending != 0);
    });
}
int lumen_engine_attrdata_search_colors(LumenEngine* e, const char* text,
                                        int descending) {
    if (!text) return 0;
    return attrdataCall(e, "search-colors", [&](ShowEngine& s) {
        return s.attrdataSearchColors(text, descending != 0);
    });
}
int lumen_engine_attrdata_search_presets(LumenEngine* e, const char* text,
                                         int descending) {
    if (!text) return 0;
    return attrdataCall(e, "search-presets", [&](ShowEngine& s) {
        return s.attrdataSearchPresets(text, descending != 0);
    });
}
int lumen_engine_attrdata_capture(LumenEngine* e,
                                  const char* selection_csv) {
    std::vector<int> ids;
    if (!parseProgdataIds(e, selection_csv, ids)) return 0;
    return attrdataCall(e, "capture", [&](ShowEngine& s) {
        return s.attrdataCapture(ids);
    });
}
int lumen_engine_attrdata_preview(LumenEngine* e) {
    return attrdataCall(e, "preview",
                        [](ShowEngine& s) { return s.attrdataPreview(); });
}
int lumen_engine_attrdata_clear_preview(LumenEngine* e) {
    return attrdataCall(e, "clear-preview", [](ShowEngine& s) {
        return s.attrdataClearPreview();
    });
}
int lumen_engine_attrdata_apply(LumenEngine* e) {
    return attrdataCall(e, "apply",
                        [](ShowEngine& s) { return s.attrdataApply(); });
}
int lumen_engine_attrdata_discard(LumenEngine* e) {
    return attrdataCall(e, "discard",
                        [](ShowEngine& s) { return s.attrdataDiscard(); });
}
int lumen_engine_attrdata_session_undo(LumenEngine* e) {
    return attrdataCall(e, "session-undo", [](ShowEngine& s) {
        return s.attrdataSessionUndo();
    });
}
int lumen_engine_attrdata_session_redo(LumenEngine* e) {
    return attrdataCall(e, "session-redo", [](ShowEngine& s) {
        return s.attrdataSessionRedo();
    });
}
int lumen_engine_attrdata_undo(LumenEngine* e) {
    return attrdataCall(e, "undo",
                        [](ShowEngine& s) { return s.attrdataUndo(); });
}
int lumen_engine_attrdata_redo(LumenEngine* e) {
    return attrdataCall(e, "redo",
                        [](ShowEngine& s) { return s.attrdataRedo(); });
}
int lumen_engine_attrdata_captured(LumenEngine* e) {
    return e && e->engine.attrdataCaptured() ? 1 : 0;
}
int lumen_engine_attrdata_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.attrdataState().entries.size())
             : 0;
}
int lumen_engine_attrdata_changed_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.attrdataState().changedCount)
             : 0;
}
int lumen_engine_attrdata_stale_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.attrdataState().staleCount) : 0;
}
int lumen_engine_attrdata_preview_value(LumenEngine* e, int fixture_id,
                                        const char* attribute,
                                        double* out) {
    if (!e || !attribute) return -1;
    std::string attr(attribute);
    for (char& c : attr)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (const auto& entry : e->engine.attrdataState().entries)
        if (entry.fixtureId == fixture_id && entry.attribute == attr) {
            const auto v =
                e->engine.attrdataPreviewValue(fixture_id, attribute);
            if (!v) return 0;
            if (out) *out = *v;
            return 1;
        }
    return -1;
}
int lumen_engine_attrdata_state_json(LumenEngine* e, char* buf,
                                     int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.attrdataStateJson(), buf, buf_len);
}
// Paldata C API helpers: lenient CSV (trim, skip empty) for
// tags/ids, strict stops "pos:#RRGGBB[AA]" (core validates order).
std::vector<std::string> paldataCsv(const char* csv) {
    std::vector<std::string> out;
    if (!csv) return out;
    const std::string text(csv);
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t comma = text.find(',', start);
        std::string item = text.substr(
            start, comma == std::string::npos ? std::string::npos
                                              : comma - start);
        const std::size_t first = item.find_first_not_of(" \t\r\n");
        const std::size_t last = item.find_last_not_of(" \t\r\n");
        if (first != std::string::npos)
            out.push_back(item.substr(first, last - first + 1));
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return out;
}
bool paldataBuildPalette(LumenEngine* e, const char* id,
                         const char* name, const char* tags_csv,
                         const char* stops_csv, int interpolation,
                         int color_space, int cyclic,
                         lumen::paldata::Palette& out) {
    if (!id || !name || !stops_csv || interpolation < 0 ||
        interpolation > 1 || color_space < 0 || color_space > 1) {
        if (e) e->lastError = "paldata refused (bad palette args)";
        return false;
    }
    out.id = id;
    out.name = name;
    out.tags = paldataCsv(tags_csv);
    out.profile = lumen::paldata::Profile{
        static_cast<lumen::paldata::Interpolation>(interpolation),
        static_cast<lumen::paldata::ColorSpace>(color_space),
        cyclic != 0};
    out.stops.clear();
    for (const std::string& item : paldataCsv(stops_csv)) {
        const std::size_t colon = item.find(':');
        if (colon == std::string::npos) {
            if (e) e->lastError = "paldata refused (bad stop " + item + ")";
            return false;
        }
        const std::string posText = item.substr(0, colon);
        const std::string colorText = item.substr(colon + 1);
        std::uint32_t pos = 0;
        bool ok = !posText.empty();
        for (const char c : posText) {
            if (c < '0' || c > '9') ok = false;
            else {
                pos = pos * 10u + static_cast<std::uint32_t>(c - '0');
                if (pos > 10000u) ok = false;
            }
        }
        std::uint32_t rgba = 0;
        if (colorText.size() != 7 && colorText.size() != 9) ok = false;
        if (ok && colorText.front() != '#') ok = false;
        if (ok) {
            for (std::size_t i = 1; i < colorText.size(); ++i) {
                const char c = colorText[i];
                int digit = -1;
                if (c >= '0' && c <= '9') digit = c - '0';
                else if (c >= 'a' && c <= 'f') digit = c - 'a' + 10;
                else if (c >= 'A' && c <= 'F') digit = c - 'A' + 10;
                if (digit < 0) { ok = false; break; }
                rgba = (rgba << 4u) | static_cast<std::uint32_t>(digit);
            }
            if (colorText.size() == 7) rgba = (rgba << 8u) | 0xFFu;
        }
        if (!ok) {
            if (e) e->lastError = "paldata refused (bad stop " + item + ")";
            return false;
        }
        out.stops.push_back(
            lumen::paldata::Stop{static_cast<std::uint16_t>(pos), rgba});
    }
    if (out.stops.empty()) {
        if (e) e->lastError = "paldata refused (no stops)";
        return false;
    }
    return true;
}
int paldataCall(LumenEngine* e, const char* what,
                const std::function<bool(ShowEngine&)>& fn) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = fn(s);
        if (!ok)
            e->lastError = std::string("paldata ") + what + " refused";
        return ok ? 1 : 0;
    });
}
int lumen_engine_paldata_add_palette(LumenEngine* e, const char* id,
                                     const char* name,
                                     const char* tags_csv,
                                     const char* stops_csv,
                                     int interpolation,
                                     int color_space, int cyclic) {
    lumen::paldata::Palette palette;
    if (!paldataBuildPalette(e, id, name, tags_csv, stops_csv,
                             interpolation, color_space, cyclic,
                             palette))
        return 0;
    return paldataCall(e, "add-palette", [&](ShowEngine& s) {
        return s.paldataAddPalette(palette);
    });
}
int lumen_engine_paldata_replace_palette(LumenEngine* e, const char* id,
                                         const char* name,
                                         const char* tags_csv,
                                         const char* stops_csv,
                                         int interpolation,
                                         int color_space, int cyclic) {
    lumen::paldata::Palette palette;
    if (!paldataBuildPalette(e, id, name, tags_csv, stops_csv,
                             interpolation, color_space, cyclic,
                             palette))
        return 0;
    return paldataCall(e, "replace-palette", [&](ShowEngine& s) {
        return s.paldataReplacePalette(palette);
    });
}
int lumen_engine_paldata_remove_palette(LumenEngine* e, const char* id) {
    if (!id) return 0;
    return paldataCall(e, "remove-palette", [&](ShowEngine& s) {
        return s.paldataRemovePalette(id);
    });
}
int lumen_engine_paldata_instantiate_preset(LumenEngine* e,
                                            const char* key,
                                            const char* new_id) {
    if (!key || !new_id) return 0;
    return paldataCall(e, "instantiate-preset", [&](ShowEngine& s) {
        return s.paldataInstantiatePreset(key, new_id);
    });
}
int lumen_engine_paldata_set_locked(LumenEngine* e, const char* id,
                                    int value) {
    if (!id) return 0;
    return paldataCall(e, "set-locked", [&](ShowEngine& s) {
        return s.paldataSetLocked(id, value != 0);
    });
}
int lumen_engine_paldata_set_favorite(LumenEngine* e, const char* id,
                                      int value) {
    if (!id) return 0;
    return paldataCall(e, "set-favorite", [&](ShowEngine& s) {
        return s.paldataSetFavorite(id, value != 0);
    });
}
int lumen_engine_paldata_set_note(LumenEngine* e, const char* id,
                                  const char* note) {
    if (!id || !note) return 0;
    return paldataCall(e, "set-note", [&](ShowEngine& s) {
        return s.paldataSetNote(id, note);
    });
}
int lumen_engine_paldata_move_palette(LumenEngine* e, const char* id,
                                      int new_index) {
    if (!id) return 0;
    return paldataCall(e, "move-palette", [&](ShowEngine& s) {
        return s.paldataMovePalette(id, new_index);
    });
}
int lumen_engine_paldata_rename_palette(LumenEngine* e, const char* id,
                                        const char* new_id) {
    if (!id || !new_id) return 0;
    return paldataCall(e, "rename-palette", [&](ShowEngine& s) {
        return s.paldataRenamePalette(id, new_id);
    });
}
int lumen_engine_paldata_duplicate_palette(LumenEngine* e,
                                           const char* id,
                                           const char* new_id) {
    if (!id || !new_id) return 0;
    return paldataCall(e, "duplicate-palette", [&](ShowEngine& s) {
        return s.paldataDuplicatePalette(id, new_id);
    });
}
int lumen_engine_paldata_add_template(LumenEngine* e, const char* name,
                                      const char* palette_id) {
    if (!name || !palette_id) return 0;
    return paldataCall(e, "add-template", [&](ShowEngine& s) {
        return s.paldataAddTemplate(name, palette_id);
    });
}
int lumen_engine_paldata_instantiate_template(LumenEngine* e,
                                              const char* name,
                                              const char* new_id) {
    if (!name || !new_id) return 0;
    return paldataCall(e, "instantiate-template", [&](ShowEngine& s) {
        return s.paldataInstantiateTemplate(name, new_id);
    });
}
int lumen_engine_paldata_remove_template(LumenEngine* e,
                                         const char* name) {
    if (!name) return 0;
    return paldataCall(e, "remove-template", [&](ShowEngine& s) {
        return s.paldataRemoveTemplate(name);
    });
}
int lumen_engine_paldata_rename_template(LumenEngine* e,
                                         const char* name,
                                         const char* new_name) {
    if (!name || !new_name) return 0;
    return paldataCall(e, "rename-template", [&](ShowEngine& s) {
        return s.paldataRenameTemplate(name, new_name);
    });
}
int lumen_engine_paldata_batch(LumenEngine* e, const char* op,
                               const char* ids_csv,
                               const char* value_text, int value_int) {
    if (!op) return 0;
    const std::vector<std::string> ids = paldataCsv(ids_csv);
    const std::string value = value_text ? value_text : "";
    return paldataCall(e, "batch", [&](ShowEngine& s) {
        return s.paldataBatch(ids, op, value, value_int);
    });
}
int lumen_engine_paldata_report(LumenEngine* e, int format_idx) {
    return paldataCall(e, "report", [&](ShowEngine& s) {
        return s.paldataReport(format_idx);
    });
}
int lumen_engine_paldata_import_data(LumenEngine* e,
                                     const char* encoded,
                                     int policy_idx) {
    if (!encoded) return 0;
    return paldataCall(e, "import-data", [&](ShowEngine& s) {
        return s.paldataImportData(encoded, policy_idx);
    });
}
int lumen_engine_paldata_export_data(LumenEngine* e, char* buf,
                                     int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.paldataExportData(), buf, buf_len);
}
int lumen_engine_paldata_set_profile_name(LumenEngine* e,
                                          const char* name) {
    if (!name) return 0;
    return paldataCall(e, "set-profile-name", [&](ShowEngine& s) {
        return s.paldataSetProfileName(name);
    });
}
int lumen_engine_paldata_search(LumenEngine* e, const char* text,
                                const char* tags_csv, int sort_idx,
                                int descending, int favorites_only,
                                int locked_only) {
    if (!text) return 0;
    const std::vector<std::string> tags = paldataCsv(tags_csv);
    return paldataCall(e, "search", [&](ShowEngine& s) {
        return s.paldataSearch(text, tags, sort_idx, descending != 0,
                               favorites_only != 0, locked_only != 0);
    });
}
int lumen_engine_paldata_save_search(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return paldataCall(e, "save-search", [&](ShowEngine& s) {
        return s.paldataSaveSearch(name);
    });
}
int lumen_engine_paldata_apply_saved_search(LumenEngine* e,
                                            const char* name) {
    if (!name) return 0;
    return paldataCall(e, "apply-saved-search", [&](ShowEngine& s) {
        return s.paldataApplySavedSearch(name);
    });
}
int lumen_engine_paldata_delete_saved_search(LumenEngine* e,
                                             const char* name) {
    if (!name) return 0;
    return paldataCall(e, "delete-saved-search", [&](ShowEngine& s) {
        return s.paldataDeleteSavedSearch(name);
    });
}
int lumen_engine_paldata_propose(LumenEngine* e, const char* mood,
                                 const char* tags_csv, int stop_count,
                                 int cyclic, int interpolation) {
    if (!mood) return 0;
    const std::vector<std::string> tags = paldataCsv(tags_csv);
    return paldataCall(e, "propose", [&](ShowEngine& s) {
        return s.paldataPropose(mood, tags, stop_count, cyclic != 0,
                                interpolation);
    });
}
int lumen_engine_paldata_preview_proposal(LumenEngine* e,
                                          const char* palette_id) {
    const std::string id = palette_id ? palette_id : "";
    return paldataCall(e, "preview-proposal", [&](ShowEngine& s) {
        return s.paldataPreviewProposal(id);
    });
}
int lumen_engine_paldata_apply_proposal(LumenEngine* e,
                                        const char* palette_id) {
    const std::string id = palette_id ? palette_id : "";
    return paldataCall(e, "apply-proposal", [&](ShowEngine& s) {
        return s.paldataApplyProposal(id);
    });
}
int lumen_engine_paldata_teach(LumenEngine* e, int mode) {
    return paldataCall(e, "teach", [&](ShowEngine& s) {
        return s.paldataTeach(mode);
    });
}
int lumen_engine_paldata_capture(LumenEngine* e,
                                 const char* selection_csv,
                                 const char* palette_id, double offset,
                                 double spread, int reverse) {
    if (!palette_id) return 0;
    std::vector<int> ids;
    if (!parseProgdataIds(e, selection_csv, ids)) return 0;
    return paldataCall(e, "capture", [&](ShowEngine& s) {
        return s.paldataCapture(ids, palette_id, offset, spread,
                                reverse != 0);
    });
}
int lumen_engine_paldata_preview(LumenEngine* e) {
    return paldataCall(e, "preview",
                       [](ShowEngine& s) { return s.paldataPreview(); });
}
int lumen_engine_paldata_clear_preview(LumenEngine* e) {
    return paldataCall(e, "clear-preview", [](ShowEngine& s) {
        return s.paldataClearPreview();
    });
}
int lumen_engine_paldata_apply(LumenEngine* e) {
    return paldataCall(e, "apply",
                       [](ShowEngine& s) { return s.paldataApply(); });
}
int lumen_engine_paldata_discard(LumenEngine* e) {
    return paldataCall(e, "discard",
                       [](ShowEngine& s) { return s.paldataDiscard(); });
}
int lumen_engine_paldata_session_undo(LumenEngine* e) {
    return paldataCall(e, "session-undo", [](ShowEngine& s) {
        return s.paldataSessionUndo();
    });
}
int lumen_engine_paldata_session_redo(LumenEngine* e) {
    return paldataCall(e, "session-redo", [](ShowEngine& s) {
        return s.paldataSessionRedo();
    });
}
int lumen_engine_paldata_undo(LumenEngine* e) {
    return paldataCall(e, "undo",
                       [](ShowEngine& s) { return s.paldataUndo(); });
}
int lumen_engine_paldata_redo(LumenEngine* e) {
    return paldataCall(e, "redo",
                       [](ShowEngine& s) { return s.paldataRedo(); });
}
int lumen_engine_paldata_captured(LumenEngine* e) {
    return e && e->engine.paldataCaptured() ? 1 : 0;
}
int lumen_engine_paldata_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.paldataState().entries.size())
             : 0;
}
int lumen_engine_paldata_changed_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.paldataState().changedCount)
             : 0;
}
int lumen_engine_paldata_stale_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.paldataState().staleCount) : 0;
}
int lumen_engine_paldata_preview_value(LumenEngine* e, int fixture_id,
                                       const char* attribute,
                                       double* out) {
    if (!e || !attribute) return -1;
    std::string attr(attribute);
    for (char& c : attr)
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    for (const auto& entry : e->engine.paldataState().entries)
        if (entry.fixtureId == fixture_id && entry.attribute == attr) {
            const auto v =
                e->engine.paldataPreviewValue(fixture_id, attribute);
            if (!v) return 0;
            if (out) *out = *v;
            return 1;
        }
    return -1;
}
int lumen_engine_paldata_state_json(LumenEngine* e, char* buf,
                                    int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.paldataStateJson(), buf, buf_len);
}

// Macrodata C API helpers: lenient CSV for tags/ids; one optional
// trigger (id "t1") mirroring the core C API. Macros are data only.
int macrodataCall(LumenEngine* e, const char* what,
                  const std::function<bool(ShowEngine&)>& fn) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = fn(s);
        if (!ok)
            e->lastError = std::string("macrodata ") + what + " refused";
        return ok ? 1 : 0;
    });
}
bool macrodataBuildMacro(LumenEngine* e, const char* id,
                         const char* name, const char* description,
                         const char* tags_csv, int enabled,
                         const char* trigger_type,
                         const char* trigger_value,
                         lumen::macrodata::Macro& out) {
    if (!id || !name) {
        if (e) e->lastError = "macrodata refused (bad macro args)";
        return false;
    }
    out.id = id;
    out.name = name;
    out.description = description ? description : "";
    out.tags = paldataCsv(tags_csv);
    out.enabled = enabled != 0;
    out.triggers.clear();
    if (trigger_type && *trigger_type)
        out.triggers = {{"t1", trigger_type,
                         trigger_value ? trigger_value : "", true}};
    return true;
}
int lumen_engine_macrodata_add_macro(LumenEngine* e, const char* id,
                                     const char* name,
                                     const char* description,
                                     const char* tags_csv, int enabled,
                                     const char* trigger_type,
                                     const char* trigger_value) {
    lumen::macrodata::Macro macro;
    if (!macrodataBuildMacro(e, id, name, description, tags_csv,
                             enabled, trigger_type, trigger_value,
                             macro))
        return 0;
    return macrodataCall(e, "add-macro", [&](ShowEngine& s) {
        return s.macrodataAddMacro(macro);
    });
}
int lumen_engine_macrodata_replace_macro(LumenEngine* e, const char* id,
                                         const char* name,
                                         const char* description,
                                         const char* tags_csv, int enabled,
                                         const char* trigger_type,
                                         const char* trigger_value) {
    lumen::macrodata::Macro macro;
    if (!macrodataBuildMacro(e, id, name, description, tags_csv,
                             enabled, trigger_type, trigger_value,
                             macro))
        return 0;
    return macrodataCall(e, "replace-macro", [&](ShowEngine& s) {
        return s.macrodataReplaceMacro(macro);
    });
}
int lumen_engine_macrodata_remove_macro(LumenEngine* e, const char* id) {
    if (!id) return 0;
    return macrodataCall(e, "remove-macro", [&](ShowEngine& s) {
        return s.macrodataRemoveMacro(id);
    });
}
int lumen_engine_macrodata_set_enabled(LumenEngine* e, const char* id,
                                       int value) {
    if (!id) return 0;
    return macrodataCall(e, "set-enabled", [&](ShowEngine& s) {
        return s.macrodataSetEnabled(id, value != 0);
    });
}
int lumen_engine_macrodata_set_locked(LumenEngine* e, const char* id,
                                      int value) {
    if (!id) return 0;
    return macrodataCall(e, "set-locked", [&](ShowEngine& s) {
        return s.macrodataSetLocked(id, value != 0);
    });
}
int lumen_engine_macrodata_set_favorite(LumenEngine* e, const char* id,
                                        int value) {
    if (!id) return 0;
    return macrodataCall(e, "set-favorite", [&](ShowEngine& s) {
        return s.macrodataSetFavorite(id, value != 0);
    });
}
int lumen_engine_macrodata_set_note(LumenEngine* e, const char* id,
                                    const char* note) {
    if (!id || !note) return 0;
    return macrodataCall(e, "set-note", [&](ShowEngine& s) {
        return s.macrodataSetNote(id, note);
    });
}
int lumen_engine_macrodata_move_macro(LumenEngine* e, const char* id,
                                      int new_index) {
    if (!id) return 0;
    return macrodataCall(e, "move-macro", [&](ShowEngine& s) {
        return s.macrodataMoveMacro(id, new_index);
    });
}
int lumen_engine_macrodata_rename_macro(LumenEngine* e, const char* id,
                                        const char* new_id) {
    if (!id || !new_id) return 0;
    return macrodataCall(e, "rename-macro", [&](ShowEngine& s) {
        return s.macrodataRenameMacro(id, new_id);
    });
}
int lumen_engine_macrodata_duplicate_macro(LumenEngine* e,
                                           const char* id,
                                           const char* new_id) {
    if (!id || !new_id) return 0;
    return macrodataCall(e, "duplicate-macro", [&](ShowEngine& s) {
        return s.macrodataDuplicateMacro(id, new_id);
    });
}
int lumen_engine_macrodata_add_template(LumenEngine* e,
                                        const char* template_id,
                                        const char* name,
                                        const char* macro_id) {
    if (!template_id || !name || !macro_id) return 0;
    return macrodataCall(e, "add-template", [&](ShowEngine& s) {
        return s.macrodataAddTemplate(template_id, name, macro_id);
    });
}
int lumen_engine_macrodata_instantiate_template(LumenEngine* e,
                                                const char* template_id,
                                                const char* new_id) {
    if (!template_id || !new_id) return 0;
    return macrodataCall(e, "instantiate-template",
                         [&](ShowEngine& s) {
        return s.macrodataInstantiateTemplate(template_id, new_id);
    });
}
int lumen_engine_macrodata_remove_template(LumenEngine* e,
                                           const char* template_id) {
    if (!template_id) return 0;
    return macrodataCall(e, "remove-template", [&](ShowEngine& s) {
        return s.macrodataRemoveTemplate(template_id);
    });
}
int lumen_engine_macrodata_rename_template(LumenEngine* e,
                                           const char* template_id,
                                           const char* new_name) {
    if (!template_id || !new_name) return 0;
    return macrodataCall(e, "rename-template", [&](ShowEngine& s) {
        return s.macrodataRenameTemplate(template_id, new_name);
    });
}
int lumen_engine_macrodata_apply_preset(LumenEngine* e,
                                        const char* preset_id,
                                        int replace) {
    if (!preset_id) return 0;
    return macrodataCall(e, "apply-preset", [&](ShowEngine& s) {
        return s.macrodataApplyPreset(preset_id, replace != 0);
    });
}
int lumen_engine_macrodata_batch(LumenEngine* e, const char* op,
                                 const char* ids_csv,
                                 const char* value_text, int value_int) {
    if (!op) return 0;
    const std::vector<std::string> ids = paldataCsv(ids_csv);
    const std::string value = value_text ? value_text : "";
    return macrodataCall(e, "batch", [&](ShowEngine& s) {
        return s.macrodataBatch(ids, op, value, value_int);
    });
}
int lumen_engine_macrodata_report(LumenEngine* e, int format_idx) {
    return macrodataCall(e, "report", [&](ShowEngine& s) {
        return s.macrodataReport(format_idx);
    });
}
int lumen_engine_macrodata_import_data(LumenEngine* e,
                                       const char* encoded,
                                       int policy_idx) {
    if (!encoded) return 0;
    return macrodataCall(e, "import-data", [&](ShowEngine& s) {
        return s.macrodataImportData(encoded, policy_idx);
    });
}
int lumen_engine_macrodata_export_data(LumenEngine* e, char* buf,
                                       int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.macrodataExportData(), buf, buf_len);
}
int lumen_engine_macrodata_set_profile_name(LumenEngine* e,
                                            const char* name) {
    if (!name) return 0;
    return macrodataCall(e, "set-profile-name", [&](ShowEngine& s) {
        return s.macrodataSetProfileName(name);
    });
}
int lumen_engine_macrodata_search(LumenEngine* e, const char* text,
                                  const char* tag, int enabled_filter,
                                  int sort_idx, int descending,
                                  int favorites_only, int locked_only) {
    if (!text) return 0;
    const std::string tagText = tag ? tag : "";
    return macrodataCall(e, "search", [&](ShowEngine& s) {
        return s.macrodataSearch(text, tagText, enabled_filter, sort_idx,
                                 descending != 0, favorites_only != 0,
                                 locked_only != 0);
    });
}
int lumen_engine_macrodata_save_search(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return macrodataCall(e, "save-search", [&](ShowEngine& s) {
        return s.macrodataSaveSearch(name);
    });
}
int lumen_engine_macrodata_apply_saved_search(LumenEngine* e,
                                              const char* name) {
    if (!name) return 0;
    return macrodataCall(e, "apply-saved-search", [&](ShowEngine& s) {
        return s.macrodataApplySavedSearch(name);
    });
}
int lumen_engine_macrodata_delete_saved_search(LumenEngine* e,
                                               const char* name) {
    if (!name) return 0;
    return macrodataCall(e, "delete-saved-search", [&](ShowEngine& s) {
        return s.macrodataDeleteSavedSearch(name);
    });
}
int lumen_engine_macrodata_propose(LumenEngine* e, const char* purpose,
                                   const char* tags_csv,
                                   int trigger_count, int enabled) {
    if (!purpose) return 0;
    const std::vector<std::string> tags = paldataCsv(tags_csv);
    return macrodataCall(e, "propose", [&](ShowEngine& s) {
        return s.macrodataPropose(purpose, tags, trigger_count,
                                  enabled != 0);
    });
}
int lumen_engine_macrodata_preview_proposal(LumenEngine* e,
                                            const char* macro_id) {
    const std::string id = macro_id ? macro_id : "";
    return macrodataCall(e, "preview-proposal", [&](ShowEngine& s) {
        return s.macrodataPreviewProposal(id);
    });
}
int lumen_engine_macrodata_apply_proposal(LumenEngine* e,
                                          const char* macro_id) {
    const std::string id = macro_id ? macro_id : "";
    return macrodataCall(e, "apply-proposal", [&](ShowEngine& s) {
        return s.macrodataApplyProposal(id);
    });
}
int lumen_engine_macrodata_teach(LumenEngine* e, int mode) {
    return macrodataCall(e, "teach", [&](ShowEngine& s) {
        return s.macrodataTeach(mode);
    });
}
int lumen_engine_macrodata_capture(LumenEngine* e) {
    return macrodataCall(e, "capture",
                         [](ShowEngine& s) {
                             return s.macrodataCapture();
                         });
}
int lumen_engine_macrodata_preview(LumenEngine* e) {
    return macrodataCall(e, "preview",
                         [](ShowEngine& s) {
                             return s.macrodataPreview();
                         });
}
int lumen_engine_macrodata_clear_preview(LumenEngine* e) {
    return macrodataCall(e, "clear-preview", [](ShowEngine& s) {
        return s.macrodataClearPreview();
    });
}
int lumen_engine_macrodata_apply(LumenEngine* e) {
    return macrodataCall(e, "apply",
                         [](ShowEngine& s) {
                             return s.macrodataApply();
                         });
}
int lumen_engine_macrodata_discard(LumenEngine* e) {
    return macrodataCall(e, "discard",
                         [](ShowEngine& s) {
                             return s.macrodataDiscard();
                         });
}
int lumen_engine_macrodata_session_undo(LumenEngine* e) {
    return macrodataCall(e, "session-undo", [](ShowEngine& s) {
        return s.macrodataSessionUndo();
    });
}
int lumen_engine_macrodata_session_redo(LumenEngine* e) {
    return macrodataCall(e, "session-redo", [](ShowEngine& s) {
        return s.macrodataSessionRedo();
    });
}
int lumen_engine_macrodata_undo(LumenEngine* e) {
    return macrodataCall(e, "undo",
                         [](ShowEngine& s) {
                             return s.macrodataUndo();
                         });
}
int lumen_engine_macrodata_redo(LumenEngine* e) {
    return macrodataCall(e, "redo",
                         [](ShowEngine& s) {
                             return s.macrodataRedo();
                         });
}
int lumen_engine_macrodata_captured(LumenEngine* e) {
    return e && e->engine.macrodataCaptured() ? 1 : 0;
}
int lumen_engine_macrodata_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.macrodataState().entries.size())
             : 0;
}
int lumen_engine_macrodata_changed_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.macrodataState().changedCount)
             : 0;
}
int lumen_engine_macrodata_stale_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.macrodataState().staleCount)
             : 0;
}
int lumen_engine_macrodata_live_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.macrodataLive().size()) : 0;
}
int lumen_engine_macrodata_state_json(LumenEngine* e, char* buf,
                                      int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.macrodataStateJson(), buf, buf_len);
}

// Teachdata C API helpers: strict CSV for tags/palette/ids
// mirroring the core C API (empty segments kept so the core
// refuses them; entirely empty field = empty list). Examples
// are data only, TX OFF.
std::vector<std::string> teachdataCsv(const char* csv) {
    std::vector<std::string> out;
    if (!csv) return out;
    const std::string text(csv);
    const std::size_t first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return out;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t comma = text.find(',', start);
        std::string item = text.substr(
            start, comma == std::string::npos ? std::string::npos
                                              : comma - start);
        const std::size_t b = item.find_first_not_of(" \t\r\n");
        const std::size_t e = item.find_last_not_of(" \t\r\n");
        out.push_back(b == std::string::npos
                          ? std::string()
                          : item.substr(b, e - b + 1));
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return out;
}
int teachdataCall(LumenEngine* e, const char* what,
                  const std::function<bool(ShowEngine&)>& fn) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = fn(s);
        if (!ok)
            e->lastError = std::string("teachdata ") + what +
                           " refused";
        return ok ? 1 : 0;
    });
}
int lumen_engine_teachdata_set_example(
    LumenEngine* e, const char* id, const char* name,
    const char* session, const char* description,
    const char* situation, const char* tags_csv,
    const char* palette_csv, double energy, double intensity,
    double movement, double confidence, int tempo_bpm, int rating,
    const char* feedback, const char* feedback_note,
    const char* source, int favorite, int is_template) {
    if (!id || !name || !session || !situation || !feedback ||
        !source) {
        if (e) e->lastError = "teachdata refused (bad example args)";
        return 0;
    }
    lumen::teachdata::Example ex;
    ex.id = id;
    ex.name = name;
    ex.session = session;
    ex.description = description ? description : "";
    const auto sit = lumen::teachdata::parseSituation(situation);
    const auto fb = lumen::teachdata::parseFeedback(feedback);
    const auto src = lumen::teachdata::parseSource(source);
    if (!sit || !fb || !src) {
        if (e)
            e->lastError =
                "teachdata refused (unknown situation/feedback/"
                "source; external dataset provenance is blocked)";
        return 0;
    }
    ex.situation = *sit;
    ex.styleTags = teachdataCsv(tags_csv);
    ex.palette = teachdataCsv(palette_csv);
    ex.energy = energy;
    ex.intensity = intensity;
    ex.movement = movement;
    ex.confidence = confidence;
    ex.tempoBpm = tempo_bpm;
    ex.rating = rating;
    ex.feedback = *fb;
    ex.feedbackNote = feedback_note ? feedback_note : "";
    ex.source = *src;
    ex.favorite = favorite != 0;
    ex.isTemplate = is_template != 0;
    return teachdataCall(e, "set-example", [&](ShowEngine& s) {
        return s.teachdataSetExample(ex);
    });
}
int lumen_engine_teachdata_remove_example(LumenEngine* e,
                                          const char* id) {
    if (!id) return 0;
    return teachdataCall(e, "remove-example", [&](ShowEngine& s) {
        return s.teachdataRemoveExample(id);
    });
}
int lumen_engine_teachdata_move_example(LumenEngine* e,
                                        const char* id,
                                        int new_index) {
    if (!id) return 0;
    return teachdataCall(e, "move-example", [&](ShowEngine& s) {
        return s.teachdataMoveExample(id, new_index);
    });
}
int lumen_engine_teachdata_duplicate_example(LumenEngine* e,
                                             const char* id,
                                             const char* new_id) {
    if (!id || !new_id) return 0;
    return teachdataCall(e, "duplicate-example",
                         [&](ShowEngine& s) {
        return s.teachdataDuplicateExample(id, new_id);
    });
}
int lumen_engine_teachdata_set_locked(LumenEngine* e, const char* id,
                                      int value) {
    if (!id) return 0;
    return teachdataCall(e, "set-locked", [&](ShowEngine& s) {
        return s.teachdataSetLocked(id, value != 0);
    });
}
int lumen_engine_teachdata_set_favorite(LumenEngine* e,
                                        const char* id, int value) {
    if (!id) return 0;
    return teachdataCall(e, "set-favorite", [&](ShowEngine& s) {
        return s.teachdataSetFavorite(id, value != 0);
    });
}
int lumen_engine_teachdata_load_templates(LumenEngine* e) {
    return teachdataCall(e, "load-templates", [](ShowEngine& s) {
        return s.teachdataLoadTemplates();
    });
}
int lumen_engine_teachdata_instantiate_template(
    LumenEngine* e, const char* template_id, const char* new_id,
    const char* name, int day) {
    if (!template_id || !new_id || !name) return 0;
    return teachdataCall(e, "instantiate-template",
                         [&](ShowEngine& s) {
        return s.teachdataInstantiateTemplate(template_id, new_id,
                                              name, day);
    });
}
int lumen_engine_teachdata_record_use(LumenEngine* e, const char* id,
                                      int day) {
    if (!id) return 0;
    return teachdataCall(e, "record-use", [&](ShowEngine& s) {
        return s.teachdataRecordUse(id, day);
    });
}
int lumen_engine_teachdata_teach(LumenEngine* e, const char* id,
                                 int mode) {
    if (!id) return 0;
    return teachdataCall(e, "teach", [&](ShowEngine& s) {
        return s.teachdataTeachFeedback(id, mode);
    });
}
int lumen_engine_teachdata_preview_example(LumenEngine* e,
                                           const char* id) {
    if (!id) return 0;
    return teachdataCall(e, "preview-example", [&](ShowEngine& s) {
        return s.teachdataPreviewExample(id);
    });
}
int lumen_engine_teachdata_apply_intent(LumenEngine* e,
                                        const char* id, int day) {
    if (!id) return 0;
    return teachdataCall(e, "apply-intent", [&](ShowEngine& s) {
        return s.teachdataApplyIntent(id, day);
    });
}
int lumen_engine_teachdata_preview_situation(LumenEngine* e,
                                             const char* situation,
                                             int min_rating) {
    if (!situation) return 0;
    return teachdataCall(e, "preview-situation",
                         [&](ShowEngine& s) {
        return s.teachdataPreviewSituation(situation, min_rating);
    });
}
int lumen_engine_teachdata_batch(LumenEngine* e, const char* op,
                                 const char* ids_csv,
                                 const char* value_text,
                                 int value_int) {
    if (!op) return 0;
    const std::vector<std::string> ids = teachdataCsv(ids_csv);
    const std::string value = value_text ? value_text : "";
    return teachdataCall(e, "batch", [&](ShowEngine& s) {
        return s.teachdataBatch(ids, op, value, value_int);
    });
}
int lumen_engine_teachdata_report(LumenEngine* e, int format_idx) {
    return teachdataCall(e, "report", [&](ShowEngine& s) {
        return s.teachdataReport(format_idx);
    });
}
int lumen_engine_teachdata_import_data(LumenEngine* e,
                                       const char* encoded,
                                       int policy_idx) {
    if (!encoded) return 0;
    return teachdataCall(e, "import-data", [&](ShowEngine& s) {
        return s.teachdataImportData(encoded, policy_idx);
    });
}
int lumen_engine_teachdata_export_data(LumenEngine* e, char* buf,
                                       int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.teachdataExportData(), buf,
                       buf_len);
}
int lumen_engine_teachdata_set_profile_name(LumenEngine* e,
                                            const char* name) {
    if (!name) return 0;
    return teachdataCall(e, "set-profile-name",
                         [&](ShowEngine& s) {
        return s.teachdataSetProfileName(name);
    });
}
int lumen_engine_teachdata_search(
    LumenEngine* e, const char* text, const char* tag,
    const char* session, const char* situation,
    const char* feedback, int favorites_only, int templates_only,
    int builtin_only, int min_rating, double min_energy,
    double max_energy, int sort_idx, int descending) {
    return teachdataCall(e, "search", [&](ShowEngine& s) {
        return s.teachdataSearch(
            text ? text : "", tag ? tag : "",
            session ? session : "", situation ? situation : "",
            feedback ? feedback : "", favorites_only != 0,
            templates_only != 0, builtin_only != 0, min_rating,
            min_energy, max_energy, sort_idx, descending != 0);
    });
}
int lumen_engine_teachdata_save_search(LumenEngine* e,
                                       const char* name) {
    if (!name) return 0;
    return teachdataCall(e, "save-search", [&](ShowEngine& s) {
        return s.teachdataSaveSearch(name);
    });
}
int lumen_engine_teachdata_apply_saved_search(LumenEngine* e,
                                              const char* name) {
    if (!name) return 0;
    return teachdataCall(e, "apply-saved-search",
                         [&](ShowEngine& s) {
        return s.teachdataApplySavedSearch(name);
    });
}
int lumen_engine_teachdata_delete_saved_search(LumenEngine* e,
                                               const char* name) {
    if (!name) return 0;
    return teachdataCall(e, "delete-saved-search",
                         [&](ShowEngine& s) {
        return s.teachdataDeleteSavedSearch(name);
    });
}
int lumen_engine_teachdata_capture(LumenEngine* e) {
    return teachdataCall(e, "capture", [](ShowEngine& s) {
        return s.teachdataCapture();
    });
}
int lumen_engine_teachdata_preview(LumenEngine* e) {
    return teachdataCall(e, "preview", [](ShowEngine& s) {
        return s.teachdataPreview();
    });
}
int lumen_engine_teachdata_clear_preview(LumenEngine* e) {
    return teachdataCall(e, "clear-preview", [](ShowEngine& s) {
        return s.teachdataClearPreview();
    });
}
int lumen_engine_teachdata_apply(LumenEngine* e) {
    return teachdataCall(e, "apply", [](ShowEngine& s) {
        return s.teachdataApply();
    });
}
int lumen_engine_teachdata_discard(LumenEngine* e) {
    return teachdataCall(e, "discard", [](ShowEngine& s) {
        return s.teachdataDiscard();
    });
}
int lumen_engine_teachdata_session_undo(LumenEngine* e) {
    return teachdataCall(e, "session-undo", [](ShowEngine& s) {
        return s.teachdataSessionUndo();
    });
}
int lumen_engine_teachdata_session_redo(LumenEngine* e) {
    return teachdataCall(e, "session-redo", [](ShowEngine& s) {
        return s.teachdataSessionRedo();
    });
}
int lumen_engine_teachdata_undo(LumenEngine* e) {
    return teachdataCall(e, "undo", [](ShowEngine& s) {
        return s.teachdataUndo();
    });
}
int lumen_engine_teachdata_redo(LumenEngine* e) {
    return teachdataCall(e, "redo", [](ShowEngine& s) {
        return s.teachdataRedo();
    });
}
int lumen_engine_teachdata_captured(LumenEngine* e) {
    return e && e->engine.teachdataCaptured() ? 1 : 0;
}
int lumen_engine_teachdata_count(LumenEngine* e) {
    return e
               ? static_cast<int>(
                     e->engine.teachdataState().entries.size())
               : 0;
}
int lumen_engine_teachdata_changed_count(LumenEngine* e) {
    return e ? static_cast<int>(
                   e->engine.teachdataState().changedCount)
             : 0;
}
int lumen_engine_teachdata_stale_count(LumenEngine* e) {
    return e ? static_cast<int>(
                   e->engine.teachdataState().staleCount)
             : 0;
}
int lumen_engine_teachdata_live_count(LumenEngine* e) {
    return e ? static_cast<int>(e->engine.teachdataLive().size())
             : 0;
}
int lumen_engine_teachdata_state_json(LumenEngine* e, char* buf,
                                      int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.teachdataStateJson(), buf, buf_len);
}


// Userdata C API helpers: strict CSV/preferences mirroring the
// core C API (empty segments / duplicate keys refused, never
// silently dropped; credential-like keys stay core refusals).
// Records are data only: no login/auth, TX OFF.
std::vector<std::string> userdataCsv(const char* csv) {
    return teachdataCsv(csv);
}
bool userdataPrefs(const char* text,
                   lumen::userdata::StringMap& out) {
    out.clear();
    if (!text) return false;
    const std::string all(text);
    const std::size_t first = all.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return true;
    std::size_t start = 0;
    while (start <= all.size()) {
        const std::size_t semi = all.find(';', start);
        std::string row = all.substr(
            start, semi == std::string::npos ? std::string::npos
                                             : semi - start);
        const std::size_t b = row.find_first_not_of(" \t\r\n");
        const std::size_t e = row.find_last_not_of(" \t\r\n");
        row = b == std::string::npos
                  ? std::string()
                  : row.substr(b, e - b + 1);
        const std::size_t eq = row.find('=');
        if (eq == std::string::npos) return false;
        auto trimPart = [](const std::string& v) {
            const std::size_t bb = v.find_first_not_of(" \t\r\n");
            if (bb == std::string::npos) return std::string();
            const std::size_t ee = v.find_last_not_of(" \t\r\n");
            return v.substr(bb, ee - bb + 1);
        };
        if (!out.emplace(trimPart(row.substr(0, eq)),
                         trimPart(row.substr(eq + 1)))
                 .second)
            return false;  // duplicate key
        if (semi == std::string::npos) break;
        start = semi + 1;
    }
    return true;
}
int userdataCall(LumenEngine* e, const char* what,
                 const std::function<bool(ShowEngine&)>& fn) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = fn(s);
        if (!ok)
            e->lastError = std::string("userdata ") + what +
                           " refused";
        return ok ? 1 : 0;
    });
}
int lumen_engine_userdata_set_profile(
    LumenEngine* e, const char* id, const char* display_name,
    const char* locale, const char* theme, const char* tags_csv,
    const char* preferences) {
    lumen::userdata::Profile profile;
    if (!id || !display_name || !locale || !theme || !tags_csv ||
        !userdataPrefs(preferences, profile.preferences)) {
        if (e) e->lastError = "userdata refused (bad profile args)";
        return 0;
    }
    profile.id = id;
    profile.display_name = display_name;
    profile.locale = locale;
    profile.theme = theme;
    profile.tags = userdataCsv(tags_csv);
    return userdataCall(e, "set-profile", [&](ShowEngine& s) {
        return s.userdataSetProfile(profile);
    });
}
int lumen_engine_userdata_remove_profile(LumenEngine* e,
                                         const char* id) {
    if (!id) return 0;
    return userdataCall(e, "remove-profile", [&](ShowEngine& s) {
        return s.userdataRemoveProfile(id);
    });
}
int lumen_engine_userdata_set_template(
    LumenEngine* e, const char* id, const char* name,
    const char* locale, const char* theme, const char* tags_csv,
    const char* preferences) {
    lumen::userdata::ProfileTemplate value;
    if (!id || !name || !locale || !theme || !tags_csv ||
        !userdataPrefs(preferences, value.preferences)) {
        if (e) e->lastError = "userdata refused (bad template args)";
        return 0;
    }
    value.id = id;
    value.name = name;
    value.locale = locale;
    value.theme = theme;
    value.tags = userdataCsv(tags_csv);
    return userdataCall(e, "set-template", [&](ShowEngine& s) {
        return s.userdataSetTemplate(value);
    });
}
int lumen_engine_userdata_remove_template(LumenEngine* e,
                                          const char* id) {
    if (!id) return 0;
    return userdataCall(e, "remove-template", [&](ShowEngine& s) {
        return s.userdataRemoveTemplate(id);
    });
}
int lumen_engine_userdata_apply_template(LumenEngine* e,
                                         const char* profile_id,
                                         const char* template_id) {
    if (!profile_id || !template_id) return 0;
    return userdataCall(e, "apply-template", [&](ShowEngine& s) {
        return s.userdataApplyTemplate(profile_id, template_id);
    });
}
int lumen_engine_userdata_set_session(LumenEngine* e,
                                      const char* id,
                                      const char* profile_id,
                                      const char* started_at,
                                      const char* last_seen_at) {
    if (!id || !profile_id || !started_at || !last_seen_at)
        return 0;
    lumen::userdata::Session session;
    session.id = id;
    session.profile_id = profile_id;
    session.started_at = started_at;
    session.last_seen_at = last_seen_at;
    return userdataCall(e, "set-session", [&](ShowEngine& s) {
        return s.userdataSetSession(session);
    });
}
int lumen_engine_userdata_remove_session(LumenEngine* e,
                                         const char* id) {
    if (!id) return 0;
    return userdataCall(e, "remove-session", [&](ShowEngine& s) {
        return s.userdataRemoveSession(id);
    });
}
int lumen_engine_userdata_preview_profile_codec(LumenEngine* e,
                                                const char* id) {
    if (!id) return 0;
    return userdataCall(e, "preview-profile-codec",
                        [&](ShowEngine& s) {
        return s.userdataPreviewProfileCodec(id);
    });
}
int lumen_engine_userdata_set_locked(LumenEngine* e,
                                     const char* id, int value) {
    if (!id) return 0;
    return userdataCall(e, "set-locked", [&](ShowEngine& s) {
        return s.userdataSetLocked(id, value != 0);
    });
}
int lumen_engine_userdata_set_favorite(LumenEngine* e,
                                       const char* id, int value) {
    if (!id) return 0;
    return userdataCall(e, "set-favorite", [&](ShowEngine& s) {
        return s.userdataSetFavorite(id, value != 0);
    });
}
int lumen_engine_userdata_set_note(LumenEngine* e, const char* id,
                                   const char* note) {
    if (!id || !note) return 0;
    return userdataCall(e, "set-note", [&](ShowEngine& s) {
        return s.userdataSetNote(id, note);
    });
}
int lumen_engine_userdata_move_profile(LumenEngine* e,
                                       const char* id,
                                       int new_index) {
    if (!id) return 0;
    return userdataCall(e, "move-profile", [&](ShowEngine& s) {
        return s.userdataMoveProfile(id, new_index);
    });
}
int lumen_engine_userdata_rename_profile(LumenEngine* e,
                                         const char* id,
                                         const char* new_id) {
    if (!id || !new_id) return 0;
    return userdataCall(e, "rename-profile", [&](ShowEngine& s) {
        return s.userdataRenameProfile(id, new_id);
    });
}
int lumen_engine_userdata_duplicate_profile(LumenEngine* e,
                                            const char* id,
                                            const char* new_id) {
    if (!id || !new_id) return 0;
    return userdataCall(e, "duplicate-profile",
                        [&](ShowEngine& s) {
        return s.userdataDuplicateProfile(id, new_id);
    });
}
int lumen_engine_userdata_add_template_from_profile(
    LumenEngine* e, const char* template_id, const char* name,
    const char* profile_id) {
    if (!template_id || !name || !profile_id) return 0;
    return userdataCall(e, "add-template-from-profile",
                        [&](ShowEngine& s) {
        return s.userdataAddTemplateFromProfile(template_id, name,
                                                profile_id);
    });
}
int lumen_engine_userdata_rename_template(LumenEngine* e,
                                          const char* template_id,
                                          const char* new_name) {
    if (!template_id || !new_name) return 0;
    return userdataCall(e, "rename-template", [&](ShowEngine& s) {
        return s.userdataRenameTemplate(template_id, new_name);
    });
}
int lumen_engine_userdata_instantiate_template(
    LumenEngine* e, const char* template_id,
    const char* profile_id, const char* display_name) {
    if (!template_id || !profile_id || !display_name) return 0;
    return userdataCall(e, "instantiate-template",
                        [&](ShowEngine& s) {
        return s.userdataInstantiateTemplate(template_id,
                                             profile_id,
                                             display_name);
    });
}
int lumen_engine_userdata_batch(LumenEngine* e, const char* op,
                                const char* ids_csv,
                                const char* value_text,
                                int value_int) {
    if (!op || !ids_csv || !value_text) return 0;
    std::vector<std::string> ids;
    for (const std::string& id : userdataCsv(ids_csv))
        if (!id.empty()) ids.push_back(id);
    return userdataCall(e, "batch", [&](ShowEngine& s) {
        return s.userdataBatch(ids, op, value_text, value_int);
    });
}
int lumen_engine_userdata_report(LumenEngine* e, int format_idx) {
    return userdataCall(e, "report", [&](ShowEngine& s) {
        return s.userdataReport(format_idx);
    });
}
int lumen_engine_userdata_import_data(LumenEngine* e,
                                      const char* encoded) {
    if (!encoded) return 0;
    return userdataCall(e, "import-data", [&](ShowEngine& s) {
        return s.userdataImportData(encoded);
    });
}
int lumen_engine_userdata_import_policy(LumenEngine* e,
                                        const char* encoded,
                                        int policy_idx) {
    if (!encoded) return 0;
    return userdataCall(e, "import-policy", [&](ShowEngine& s) {
        return s.userdataImportPolicy(encoded, policy_idx);
    });
}
int lumen_engine_userdata_export_data(LumenEngine* e, char* buf,
                                      int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.userdataExportData(), buf,
                       buf_len);
}
int lumen_engine_userdata_set_profile_name(LumenEngine* e,
                                           const char* name) {
    if (!name) return 0;
    return userdataCall(e, "set-profile-name", [&](ShowEngine& s) {
        return s.userdataSetProfileName(name);
    });
}
int lumen_engine_userdata_search(LumenEngine* e, const char* text,
                                 const char* locale,
                                 const char* tag, int sort_idx,
                                 int descending,
                                 int favorites_only,
                                 int locked_only,
                                 int has_sessions_only) {
    if (!text || !locale || !tag) return 0;
    return userdataCall(e, "search", [&](ShowEngine& s) {
        return s.userdataSearch(text, locale, tag, sort_idx,
                                descending != 0,
                                favorites_only != 0,
                                locked_only != 0,
                                has_sessions_only != 0);
    });
}
int lumen_engine_userdata_save_search(LumenEngine* e,
                                      const char* name) {
    if (!name) return 0;
    return userdataCall(e, "save-search", [&](ShowEngine& s) {
        return s.userdataSaveSearch(name);
    });
}
int lumen_engine_userdata_apply_saved_search(LumenEngine* e,
                                             const char* name) {
    if (!name) return 0;
    return userdataCall(e, "apply-saved-search",
                        [&](ShowEngine& s) {
        return s.userdataApplySavedSearch(name);
    });
}
int lumen_engine_userdata_delete_saved_search(LumenEngine* e,
                                              const char* name) {
    if (!name) return 0;
    return userdataCall(e, "delete-saved-search",
                        [&](ShowEngine& s) {
        return s.userdataDeleteSavedSearch(name);
    });
}
int lumen_engine_userdata_propose(LumenEngine* e,
                                  const char* purpose,
                                  const char* tags_csv,
                                  int favorite,
                                  const char* locale) {
    if (!purpose || !tags_csv || !locale) return 0;
    return userdataCall(e, "propose", [&](ShowEngine& s) {
        return s.userdataPropose(purpose, userdataCsv(tags_csv),
                                 favorite != 0, locale);
    });
}
int lumen_engine_userdata_preview_proposal(LumenEngine* e,
                                           const char* profile_id) {
    if (!profile_id) return 0;
    return userdataCall(e, "preview-proposal", [&](ShowEngine& s) {
        return s.userdataPreviewProposal(profile_id);
    });
}
int lumen_engine_userdata_apply_proposal(LumenEngine* e,
                                         const char* profile_id) {
    if (!profile_id) return 0;
    return userdataCall(e, "apply-proposal", [&](ShowEngine& s) {
        return s.userdataApplyProposal(profile_id);
    });
}
int lumen_engine_userdata_teach(LumenEngine* e, int mode) {
    return userdataCall(e, "teach", [&](ShowEngine& s) {
        return s.userdataTeachFeedback(mode);
    });
}
int lumen_engine_userdata_capture(LumenEngine* e) {
    return userdataCall(e, "capture", [](ShowEngine& s) {
        return s.userdataCapture();
    });
}
int lumen_engine_userdata_preview(LumenEngine* e) {
    return userdataCall(e, "preview", [](ShowEngine& s) {
        return s.userdataPreview();
    });
}
int lumen_engine_userdata_clear_preview(LumenEngine* e) {
    return userdataCall(e, "clear-preview", [](ShowEngine& s) {
        return s.userdataClearPreview();
    });
}
int lumen_engine_userdata_apply(LumenEngine* e) {
    return userdataCall(e, "apply", [](ShowEngine& s) {
        return s.userdataApply();
    });
}
int lumen_engine_userdata_discard(LumenEngine* e) {
    return userdataCall(e, "discard", [](ShowEngine& s) {
        return s.userdataDiscard();
    });
}
int lumen_engine_userdata_session_undo(LumenEngine* e) {
    return userdataCall(e, "session-undo", [](ShowEngine& s) {
        return s.userdataSessionUndo();
    });
}
int lumen_engine_userdata_session_redo(LumenEngine* e) {
    return userdataCall(e, "session-redo", [](ShowEngine& s) {
        return s.userdataSessionRedo();
    });
}
int lumen_engine_userdata_undo(LumenEngine* e) {
    return userdataCall(e, "undo", [](ShowEngine& s) {
        return s.userdataUndo();
    });
}
int lumen_engine_userdata_redo(LumenEngine* e) {
    return userdataCall(e, "redo", [](ShowEngine& s) {
        return s.userdataRedo();
    });
}
int lumen_engine_userdata_captured(LumenEngine* e) {
    return e && e->engine.userdataCaptured() ? 1 : 0;
}
int lumen_engine_userdata_count(LumenEngine* e) {
    return e ? static_cast<int>(
                   e->engine.userdataState().entries.size())
             : 0;
}
int lumen_engine_userdata_changed_count(LumenEngine* e) {
    return e ? static_cast<int>(
                   e->engine.userdataState().changedCount)
             : 0;
}
int lumen_engine_userdata_stale_count(LumenEngine* e) {
    return e ? static_cast<int>(
                   e->engine.userdataState().staleCount)
             : 0;
}
int lumen_engine_userdata_live_count(LumenEngine* e) {
    if (!e) return 0;
    const auto& live = e->engine.userdataLive();
    return static_cast<int>(live.profile_count() +
                            live.template_count() +
                            live.session_count());
}
int lumen_engine_userdata_state_json(LumenEngine* e, char* buf,
                                     int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.userdataStateJson(), buf, buf_len);
}

// Tcdata C API helpers: strict CSV mirroring the core C API
// (empty segments kept so the core/engine refuses them;
// entirely empty field = empty list). Records are a static
// catalog only: no device/source/clock, nothing fired, TX OFF.
std::vector<std::string> tcdataCsv(const char* csv) {
    return teachdataCsv(csv);
}
int tcdataCall(LumenEngine* e, const char* what,
               const std::function<bool(ShowEngine&)>& fn) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = fn(s);
        if (!ok)
            e->lastError = std::string("tcdata ") + what +
                           " refused";
        return ok ? 1 : 0;
    });
}
int lumen_engine_tcdata_set_encode_profile_preset(
    LumenEngine* e, const char* name) {
    if (!name) {
        if (e) e->lastError = "tcdata refused (null preset)";
        return 0;
    }
    return tcdataCall(e, "set-encode-profile-preset",
                      [&](ShowEngine& s) {
                          return s.tcdataSetEncodeProfilePreset(
                              name);
                      });
}
int lumen_engine_tcdata_set_encode_profile(
    LumenEngine* e, int fps_num, int fps_den, int drop_frame) {
    return tcdataCall(e, "set-encode-profile",
                      [&](ShowEngine& s) {
                          return s.tcdataSetEncodeProfile(
                              fps_num, fps_den, drop_frame != 0);
                      });
}
int lumen_engine_tcdata_set_cue(LumenEngine* e, const char* id,
                                const char* label,
                                const char* timecode_text,
                                int enabled, const char* tags_csv) {
    if (!e || !id || !label || !timecode_text || !tags_csv) {
        if (e) e->lastError = "tcdata refused (bad cue args)";
        return 0;
    }
    lumen::tcdata::Cue cue;
    cue.id = id;
    cue.label = label;
    if (!lumen::tcdata::decode_timecode(
            timecode_text,
            e->engine.tcdataProfile().registry.profile(),
            cue.timecode)) {
        e->lastError = "tcdata refused (bad timecode)";
        return 0;
    }
    cue.enabled = enabled != 0;
    cue.tags = tcdataCsv(tags_csv);
    return tcdataCall(e, "set-cue", [&](ShowEngine& s) {
        return s.tcdataSetCue(cue);
    });
}
int lumen_engine_tcdata_remove_cue(LumenEngine* e,
                                   const char* id) {
    if (!id) return 0;
    return tcdataCall(e, "remove-cue", [&](ShowEngine& s) {
        return s.tcdataRemoveCue(id);
    });
}
int lumen_engine_tcdata_apply_template(
    LumenEngine* e, const char* template_name, const char* id) {
    if (!template_name || !id) return 0;
    return tcdataCall(e, "apply-template", [&](ShowEngine& s) {
        return s.tcdataApplyTemplate(template_name, id);
    });
}
int lumen_engine_tcdata_set_locked(LumenEngine* e,
                                   const char* id, int value) {
    if (!id) return 0;
    return tcdataCall(e, "set-locked", [&](ShowEngine& s) {
        return s.tcdataSetLocked(id, value != 0);
    });
}
int lumen_engine_tcdata_set_favorite(LumenEngine* e,
                                     const char* id, int value) {
    if (!id) return 0;
    return tcdataCall(e, "set-favorite", [&](ShowEngine& s) {
        return s.tcdataSetFavorite(id, value != 0);
    });
}
int lumen_engine_tcdata_set_note(LumenEngine* e, const char* id,
                                 const char* note) {
    if (!id || !note) return 0;
    return tcdataCall(e, "set-note", [&](ShowEngine& s) {
        return s.tcdataSetNote(id, note);
    });
}
int lumen_engine_tcdata_set_tags(LumenEngine* e, const char* id,
                                 const char* tags_csv) {
    if (!id || !tags_csv) return 0;
    const std::vector<std::string> tags = tcdataCsv(tags_csv);
    return tcdataCall(e, "set-tags", [&](ShowEngine& s) {
        return s.tcdataSetTags(id, tags);
    });
}
int lumen_engine_tcdata_move_cue(LumenEngine* e, const char* id,
                                 int new_index) {
    if (!id) return 0;
    return tcdataCall(e, "move-cue", [&](ShowEngine& s) {
        return s.tcdataMoveCue(id, new_index);
    });
}
int lumen_engine_tcdata_rename_cue(LumenEngine* e,
                                   const char* id,
                                   const char* new_id) {
    if (!id || !new_id) return 0;
    return tcdataCall(e, "rename-cue", [&](ShowEngine& s) {
        return s.tcdataRenameCue(id, new_id);
    });
}
int lumen_engine_tcdata_duplicate_cue(LumenEngine* e,
                                      const char* id,
                                      const char* new_id) {
    if (!id || !new_id) return 0;
    return tcdataCall(e, "duplicate-cue", [&](ShowEngine& s) {
        return s.tcdataDuplicateCue(id, new_id);
    });
}
int lumen_engine_tcdata_set_template(
    LumenEngine* e, const char* id, const char* name,
    const char* label, const char* timecode_text, int enabled,
    const char* tags_csv) {
    if (!e || !id || !name || !label || !timecode_text ||
        !tags_csv) {
        if (e) e->lastError = "tcdata refused (bad template args)";
        return 0;
    }
    lumen::tcdata::CueTemplate value;
    value.id = id;
    value.name = name;
    value.label = label;
    if (!lumen::tcdata::decode_timecode(
            timecode_text,
            e->engine.tcdataProfile().registry.profile(),
            value.timecode)) {
        e->lastError = "tcdata refused (bad timecode)";
        return 0;
    }
    value.enabled = enabled != 0;
    value.tags = tcdataCsv(tags_csv);
    return tcdataCall(e, "set-template", [&](ShowEngine& s) {
        return s.tcdataSetTemplate(value);
    });
}
int lumen_engine_tcdata_remove_template(LumenEngine* e,
                                        const char* id) {
    if (!id) return 0;
    return tcdataCall(e, "remove-template", [&](ShowEngine& s) {
        return s.tcdataRemoveTemplate(id);
    });
}
int lumen_engine_tcdata_rename_template(
    LumenEngine* e, const char* template_id,
    const char* new_name) {
    if (!template_id || !new_name) return 0;
    return tcdataCall(e, "rename-template", [&](ShowEngine& s) {
        return s.tcdataRenameTemplate(template_id, new_name);
    });
}
int lumen_engine_tcdata_add_template_from_cue(
    LumenEngine* e, const char* template_id, const char* name,
    const char* cue_id) {
    if (!template_id || !name || !cue_id) return 0;
    return tcdataCall(e, "add-template-from-cue",
                      [&](ShowEngine& s) {
                          return s.tcdataAddTemplateFromCue(
                              template_id, name, cue_id);
                      });
}
int lumen_engine_tcdata_batch(LumenEngine* e, const char* op,
                              const char* ids_csv,
                              const char* value_text,
                              int value_int) {
    if (!op || !ids_csv || !value_text) return 0;
    const std::vector<std::string> ids = tcdataCsv(ids_csv);
    return tcdataCall(e, "batch", [&](ShowEngine& s) {
        return s.tcdataBatch(ids, op, value_text, value_int);
    });
}
int lumen_engine_tcdata_report(LumenEngine* e, int format_idx) {
    return tcdataCall(e, "report", [&](ShowEngine& s) {
        return s.tcdataReport(format_idx);
    });
}
int lumen_engine_tcdata_import_data(LumenEngine* e,
                                    const char* encoded) {
    if (!encoded) return 0;
    return tcdataCall(e, "import-data", [&](ShowEngine& s) {
        return s.tcdataImportData(encoded);
    });
}
int lumen_engine_tcdata_import_policy(LumenEngine* e,
                                      const char* encoded,
                                      int policy_idx) {
    if (!encoded) return 0;
    return tcdataCall(e, "import-policy", [&](ShowEngine& s) {
        return s.tcdataImportPolicy(encoded, policy_idx);
    });
}
int lumen_engine_tcdata_export_data(LumenEngine* e, char* buf,
                                    int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.tcdataExportData(), buf, buf_len);
}
int lumen_engine_tcdata_set_profile_name(LumenEngine* e,
                                         const char* name) {
    if (!name) return 0;
    return tcdataCall(e, "set-profile-name", [&](ShowEngine& s) {
        return s.tcdataSetProfileName(name);
    });
}
int lumen_engine_tcdata_request_output(LumenEngine* e,
                                       int enabled) {
    return tcdataCall(e, "request-output", [&](ShowEngine& s) {
        return s.tcdataRequestOutput(enabled != 0);
    });
}
int lumen_engine_tcdata_search(LumenEngine* e, const char* text,
                               int enabled_idx,
                               const char* from_text,
                               const char* through_text,
                               const char* tags_csv, int sort_idx,
                               int descending, int favorites_only,
                               int locked_only) {
    if (!text || !from_text || !through_text || !tags_csv)
        return 0;
    const std::vector<std::string> tags = tcdataCsv(tags_csv);
    return tcdataCall(e, "search", [&](ShowEngine& s) {
        return s.tcdataSearch(text, enabled_idx, from_text,
                              through_text, tags, sort_idx,
                              descending != 0,
                              favorites_only != 0,
                              locked_only != 0);
    });
}
int lumen_engine_tcdata_save_search(LumenEngine* e,
                                    const char* name) {
    if (!name) return 0;
    return tcdataCall(e, "save-search", [&](ShowEngine& s) {
        return s.tcdataSaveSearch(name);
    });
}
int lumen_engine_tcdata_apply_saved_search(LumenEngine* e,
                                           const char* name) {
    if (!name) return 0;
    return tcdataCall(e, "apply-saved-search",
                      [&](ShowEngine& s) {
                          return s.tcdataApplySavedSearch(name);
                      });
}
int lumen_engine_tcdata_delete_saved_search(LumenEngine* e,
                                            const char* name) {
    if (!name) return 0;
    return tcdataCall(e, "delete-saved-search",
                      [&](ShowEngine& s) {
                          return s.tcdataDeleteSavedSearch(name);
                      });
}
int lumen_engine_tcdata_propose(LumenEngine* e,
                                const char* purpose,
                                const char* tags_csv,
                                int favorite) {
    if (!purpose || !tags_csv) return 0;
    const std::vector<std::string> tags = tcdataCsv(tags_csv);
    return tcdataCall(e, "propose", [&](ShowEngine& s) {
        return s.tcdataPropose(purpose, tags, favorite != 0);
    });
}
int lumen_engine_tcdata_preview_proposal(LumenEngine* e,
                                         const char* cue_id) {
    if (!cue_id) return 0;
    return tcdataCall(e, "preview-proposal", [&](ShowEngine& s) {
        return s.tcdataPreviewProposal(cue_id);
    });
}
int lumen_engine_tcdata_apply_proposal(LumenEngine* e,
                                       const char* cue_id) {
    if (!cue_id) return 0;
    return tcdataCall(e, "apply-proposal", [&](ShowEngine& s) {
        return s.tcdataApplyProposal(cue_id);
    });
}
int lumen_engine_tcdata_teach(LumenEngine* e, int mode) {
    return tcdataCall(e, "teach", [&](ShowEngine& s) {
        return s.tcdataTeachFeedback(mode);
    });
}
int lumen_engine_tcdata_capture(LumenEngine* e) {
    return tcdataCall(e, "capture", [&](ShowEngine& s) {
        return s.tcdataCapture();
    });
}
int lumen_engine_tcdata_preview(LumenEngine* e) {
    return tcdataCall(e, "preview", [&](ShowEngine& s) {
        return s.tcdataPreview();
    });
}
int lumen_engine_tcdata_clear_preview(LumenEngine* e) {
    return tcdataCall(e, "clear-preview", [&](ShowEngine& s) {
        return s.tcdataClearPreview();
    });
}
int lumen_engine_tcdata_apply(LumenEngine* e) {
    return tcdataCall(e, "apply", [&](ShowEngine& s) {
        return s.tcdataApply();
    });
}
int lumen_engine_tcdata_discard(LumenEngine* e) {
    return tcdataCall(e, "discard", [&](ShowEngine& s) {
        return s.tcdataDiscard();
    });
}
int lumen_engine_tcdata_session_undo(LumenEngine* e) {
    return tcdataCall(e, "session-undo", [&](ShowEngine& s) {
        return s.tcdataSessionUndo();
    });
}
int lumen_engine_tcdata_session_redo(LumenEngine* e) {
    return tcdataCall(e, "session-redo", [&](ShowEngine& s) {
        return s.tcdataSessionRedo();
    });
}
int lumen_engine_tcdata_undo(LumenEngine* e) {
    return tcdataCall(e, "undo", [&](ShowEngine& s) {
        return s.tcdataUndo();
    });
}
int lumen_engine_tcdata_redo(LumenEngine* e) {
    return tcdataCall(e, "redo", [&](ShowEngine& s) {
        return s.tcdataRedo();
    });
}
int lumen_engine_tcdata_captured(LumenEngine* e) {
    return e && e->engine.tcdataCaptured() ? 1 : 0;
}
int lumen_engine_tcdata_count(LumenEngine* e) {
    return e ? static_cast<int>(
                   e->engine.tcdataState().entries.size())
             : 0;
}
int lumen_engine_tcdata_changed_count(LumenEngine* e) {
    return e ? static_cast<int>(
                   e->engine.tcdataState().changedCount)
             : 0;
}
int lumen_engine_tcdata_stale_count(LumenEngine* e) {
    return e ? static_cast<int>(
                   e->engine.tcdataState().staleCount)
             : 0;
}
int lumen_engine_tcdata_live_count(LumenEngine* e) {
    if (!e) return 0;
    const auto& live = e->engine.tcdataLive();
    return static_cast<int>(1 + live.size() +
                            live.templates().size());
}
int lumen_engine_tcdata_state_json(LumenEngine* e, char* buf,
                                   int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.tcdataStateJson(), buf, buf_len);
}

// Beatdata C API helpers: strict CSV mirroring the core C API
// (empty segments kept so the core/engine refuses them;
// entirely empty field = empty list). Records are a static
// catalog only: no audio device/file, no playback, TX OFF.
std::vector<std::string> beatdataCsv(const char* csv) {
    return teachdataCsv(csv);
}
int beatdataCall(LumenEngine* e, const char* what,
                 const std::function<bool(ShowEngine&)>& fn) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = fn(s);
        if (!ok)
            e->lastError = std::string("beatdata ") + what +
                           " refused";
        return ok ? 1 : 0;
    });
}
bool beatdataMarkers(const char* csv,
                     std::vector<std::int64_t>& out) {
    out.clear();
    for (const std::string& raw : beatdataCsv(csv)) {
        if (raw.empty()) return false;
        char* end = nullptr;
        const long long value = std::strtoll(raw.c_str(), &end, 10);
        if (end == raw.c_str() || *end != '\0') return false;
        out.push_back(static_cast<std::int64_t>(value));
    }
    return true;
}
int lumen_engine_beatdata_set_profile(
    LumenEngine* e, const char* id, const char* title,
    const char* artist, long long duration_ms,
    const char* tags_csv, const char* notes) {
    if (!id || !title || !artist || !tags_csv || !notes) return 0;
    const std::vector<std::string> tags = beatdataCsv(tags_csv);
    return beatdataCall(e, "set-profile", [&](ShowEngine& s) {
        return s.beatdataSetProfile(id, title, artist, duration_ms,
                                    tags, notes);
    });
}
int lumen_engine_beatdata_remove_profile(LumenEngine* e,
                                         const char* id) {
    if (!id) return 0;
    return beatdataCall(e, "remove-profile", [&](ShowEngine& s) {
        return s.beatdataRemoveProfile(id);
    });
}
int lumen_engine_beatdata_set_grid(
    LumenEngine* e, const char* profile_id, const char* grid_id,
    double bpm, int beats_per_bar, long long offset_ms,
    double confidence, const char* markers_csv) {
    if (!e || !profile_id || !grid_id || !markers_csv ||
        beats_per_bar < 0)
        return 0;
    lumen::beatdata::BeatGrid grid;
    grid.id = grid_id;
    grid.bpm = bpm;
    grid.beats_per_bar = static_cast<std::uint32_t>(beats_per_bar);
    grid.offset_ms = offset_ms;
    grid.confidence = confidence;
    if (!beatdataMarkers(markers_csv, grid.beat_markers_ms)) {
        e->lastError = "beatdata refused (bad markers)";
        return 0;
    }
    return beatdataCall(e, "set-grid", [&](ShowEngine& s) {
        return s.beatdataSetGrid(profile_id, grid);
    });
}
int lumen_engine_beatdata_remove_grid(LumenEngine* e,
                                      const char* profile_id,
                                      const char* grid_id) {
    if (!profile_id || !grid_id) return 0;
    return beatdataCall(e, "remove-grid", [&](ShowEngine& s) {
        return s.beatdataRemoveGrid(profile_id, grid_id);
    });
}
int lumen_engine_beatdata_set_preset(
    LumenEngine* e, const char* id, const char* name, double bpm,
    int beats_per_bar, long long offset_ms, double confidence,
    const char* tags_csv) {
    if (!id || !name || !tags_csv || beats_per_bar < 0) return 0;
    lumen::beatdata::BeatGridPreset preset;
    preset.id = id;
    preset.name = name;
    preset.bpm = bpm;
    preset.beats_per_bar =
        static_cast<std::uint32_t>(beats_per_bar);
    preset.offset_ms = offset_ms;
    preset.confidence = confidence;
    preset.tags = beatdataCsv(tags_csv);
    return beatdataCall(e, "set-preset", [&](ShowEngine& s) {
        return s.beatdataSetPreset(preset);
    });
}
int lumen_engine_beatdata_remove_preset(LumenEngine* e,
                                        const char* id) {
    if (!id) return 0;
    return beatdataCall(e, "remove-preset", [&](ShowEngine& s) {
        return s.beatdataRemovePreset(id);
    });
}
int lumen_engine_beatdata_apply_preset(LumenEngine* e,
                                       const char* profile_id,
                                       const char* preset_id,
                                       const char* grid_id) {
    if (!profile_id || !preset_id || !grid_id) return 0;
    return beatdataCall(e, "apply-preset", [&](ShowEngine& s) {
        return s.beatdataApplyPreset(profile_id, preset_id,
                                     grid_id);
    });
}
int lumen_engine_beatdata_set_locked(LumenEngine* e, const char* id, int value) {
    if (!id) return 0;
    return beatdataCall(e, "set-locked", [&](ShowEngine& s) {
        return s.beatdataSetLocked(id, value != 0);
    });
}
int lumen_engine_beatdata_set_favorite(LumenEngine* e, const char* id, int value) {
    if (!id) return 0;
    return beatdataCall(e, "set-favorite", [&](ShowEngine& s) {
        return s.beatdataSetFavorite(id, value != 0);
    });
}
int lumen_engine_beatdata_set_note(LumenEngine* e, const char* id, const char* note) {
    if (!id || !note) return 0;
    return beatdataCall(e, "set-note", [&](ShowEngine& s) {
        return s.beatdataSetNote(id, note);
    });
}
int lumen_engine_beatdata_move_profile(LumenEngine* e, const char* id, int new_index) {
    if (!id) return 0;
    return beatdataCall(e, "move-profile", [&](ShowEngine& s) {
        return s.beatdataMoveProfile(id, new_index);
    });
}
int lumen_engine_beatdata_rename_profile(LumenEngine* e, const char* id, const char* new_id) {
    if (!id || !new_id) return 0;
    return beatdataCall(e, "rename-profile", [&](ShowEngine& s) {
        return s.beatdataRenameProfile(id, new_id);
    });
}
int lumen_engine_beatdata_duplicate_profile(LumenEngine* e, const char* id, const char* new_id) {
    if (!id || !new_id) return 0;
    return beatdataCall(e, "duplicate-profile", [&](ShowEngine& s) {
        return s.beatdataDuplicateProfile(id, new_id);
    });
}
int lumen_engine_beatdata_set_preset_locked(LumenEngine* e, const char* id, int value) {
    if (!id) return 0;
    return beatdataCall(e, "set-preset-locked", [&](ShowEngine& s) {
        return s.beatdataSetPresetLocked(id, value != 0);
    });
}
int lumen_engine_beatdata_set_preset_favorite(LumenEngine* e, const char* id, int value) {
    if (!id) return 0;
    return beatdataCall(e, "set-preset-favorite", [&](ShowEngine& s) {
        return s.beatdataSetPresetFavorite(id, value != 0);
    });
}
int lumen_engine_beatdata_set_preset_note(LumenEngine* e, const char* id, const char* note) {
    if (!id || !note) return 0;
    return beatdataCall(e, "set-preset-note", [&](ShowEngine& s) {
        return s.beatdataSetPresetNote(id, note);
    });
}
int lumen_engine_beatdata_move_preset(LumenEngine* e, const char* id, int new_index) {
    if (!id) return 0;
    return beatdataCall(e, "move-preset", [&](ShowEngine& s) {
        return s.beatdataMovePreset(id, new_index);
    });
}
int lumen_engine_beatdata_rename_preset(LumenEngine* e, const char* id, const char* new_name) {
    if (!id || !new_name) return 0;
    return beatdataCall(e, "rename-preset", [&](ShowEngine& s) {
        return s.beatdataRenamePreset(id, new_name);
    });
}
int lumen_engine_beatdata_duplicate_preset(LumenEngine* e, const char* id, const char* new_id) {
    if (!id || !new_id) return 0;
    return beatdataCall(e, "duplicate-preset", [&](ShowEngine& s) {
        return s.beatdataDuplicatePreset(id, new_id);
    });
}
int lumen_engine_beatdata_add_preset_from_grid(LumenEngine* e, const char* preset_id, const char* name, const char* profile_id, const char* grid_id) {
    if (!preset_id || !name || !profile_id || !grid_id) return 0;
    return beatdataCall(e, "add-preset-from-grid", [&](ShowEngine& s) {
        return s.beatdataAddPresetFromGrid(preset_id, name, profile_id, grid_id);
    });
}
int lumen_engine_beatdata_report(LumenEngine* e, int format_idx) {
    return beatdataCall(e, "report", [&](ShowEngine& s) {
        return s.beatdataReport(format_idx);
    });
}
int lumen_engine_beatdata_import_profile(LumenEngine* e, const char* encoded) {
    if (!encoded) return 0;
    return beatdataCall(e, "import-profile", [&](ShowEngine& s) {
        return s.beatdataImportProfile(encoded);
    });
}
int lumen_engine_beatdata_import_data(LumenEngine* e, const char* encoded) {
    if (!encoded) return 0;
    return beatdataCall(e, "import-data", [&](ShowEngine& s) {
        return s.beatdataImportData(encoded);
    });
}
int lumen_engine_beatdata_import_policy(LumenEngine* e, const char* encoded, int policy_idx) {
    if (!encoded) return 0;
    return beatdataCall(e, "import-policy", [&](ShowEngine& s) {
        return s.beatdataImportPolicy(encoded, policy_idx);
    });
}
int lumen_engine_beatdata_set_profile_name(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return beatdataCall(e, "set-profile-name", [&](ShowEngine& s) {
        return s.beatdataSetProfileName(name);
    });
}
int lumen_engine_beatdata_request_output(LumenEngine* e, int enabled) {
    return beatdataCall(e, "request-output", [&](ShowEngine& s) {
        return s.beatdataRequestOutput(enabled != 0);
    });
}
int lumen_engine_beatdata_save_search(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return beatdataCall(e, "save-search", [&](ShowEngine& s) {
        return s.beatdataSaveSearch(name);
    });
}
int lumen_engine_beatdata_apply_saved_search(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return beatdataCall(e, "apply-saved-search", [&](ShowEngine& s) {
        return s.beatdataApplySavedSearch(name);
    });
}
int lumen_engine_beatdata_delete_saved_search(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return beatdataCall(e, "delete-saved-search", [&](ShowEngine& s) {
        return s.beatdataDeleteSavedSearch(name);
    });
}
int lumen_engine_beatdata_preview_proposal(LumenEngine* e, const char* profile_id) {
    if (!profile_id) return 0;
    return beatdataCall(e, "preview-proposal", [&](ShowEngine& s) {
        return s.beatdataPreviewProposal(profile_id);
    });
}
int lumen_engine_beatdata_apply_proposal(LumenEngine* e, const char* profile_id) {
    if (!profile_id) return 0;
    return beatdataCall(e, "apply-proposal", [&](ShowEngine& s) {
        return s.beatdataApplyProposal(profile_id);
    });
}
int lumen_engine_beatdata_teach(LumenEngine* e, int mode) {
    return beatdataCall(e, "teach", [&](ShowEngine& s) {
        return s.beatdataTeachFeedback(mode);
    });
}
int lumen_engine_beatdata_capture(LumenEngine* e) {
    return beatdataCall(e, "capture", [&](ShowEngine& s) {
        return s.beatdataCapture();
    });
}
int lumen_engine_beatdata_preview(LumenEngine* e) {
    return beatdataCall(e, "preview", [&](ShowEngine& s) {
        return s.beatdataPreview();
    });
}
int lumen_engine_beatdata_clear_preview(LumenEngine* e) {
    return beatdataCall(e, "clear-preview", [&](ShowEngine& s) {
        return s.beatdataClearPreview();
    });
}
int lumen_engine_beatdata_apply(LumenEngine* e) {
    return beatdataCall(e, "apply", [&](ShowEngine& s) {
        return s.beatdataApply();
    });
}
int lumen_engine_beatdata_discard(LumenEngine* e) {
    return beatdataCall(e, "discard", [&](ShowEngine& s) {
        return s.beatdataDiscard();
    });
}
int lumen_engine_beatdata_session_undo(LumenEngine* e) {
    return beatdataCall(e, "session-undo", [&](ShowEngine& s) {
        return s.beatdataSessionUndo();
    });
}
int lumen_engine_beatdata_session_redo(LumenEngine* e) {
    return beatdataCall(e, "session-redo", [&](ShowEngine& s) {
        return s.beatdataSessionRedo();
    });
}
int lumen_engine_beatdata_undo(LumenEngine* e) {
    return beatdataCall(e, "undo", [&](ShowEngine& s) {
        return s.beatdataUndo();
    });
}
int lumen_engine_beatdata_redo(LumenEngine* e) {
    return beatdataCall(e, "redo", [&](ShowEngine& s) {
        return s.beatdataRedo();
    });
}

int lumen_engine_beatdata_set_tags(LumenEngine* e, const char* id,
                                   const char* tags_csv) {
    if (!id || !tags_csv) return 0;
    const std::vector<std::string> tags = beatdataCsv(tags_csv);
    return beatdataCall(e, "set-tags", [&](ShowEngine& s) {
        return s.beatdataSetTags(id, tags);
    });
}
int lumen_engine_beatdata_batch(LumenEngine* e, const char* op,
                                const char* ids_csv,
                                const char* value_text,
                                int value_int) {
    if (!op || !ids_csv || !value_text) return 0;
    const std::vector<std::string> ids = beatdataCsv(ids_csv);
    return beatdataCall(e, "batch", [&](ShowEngine& s) {
        return s.beatdataBatch(ids, op, value_text, value_int);
    });
}
int lumen_engine_beatdata_export_data(LumenEngine* e, char* buf,
                                      int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.beatdataExportData(), buf,
                       buf_len);
}
int lumen_engine_beatdata_search(
    LumenEngine* e, const char* text, const char* tag,
    long long min_ms, long long max_ms, double min_bpm,
    double max_bpm, int sort_idx, int descending,
    const char* tags_any_csv, int favorites_only,
    int locked_only) {
    if (!text || !tag || !tags_any_csv) return 0;
    const std::vector<std::string> tags =
        beatdataCsv(tags_any_csv);
    return beatdataCall(e, "search", [&](ShowEngine& s) {
        return s.beatdataSearch(text, tag, min_ms, max_ms, min_bpm,
                                max_bpm, sort_idx,
                                descending != 0, tags,
                                favorites_only != 0,
                                locked_only != 0);
    });
}
int lumen_engine_beatdata_propose(LumenEngine* e,
                                  const char* purpose,
                                  const char* tags_csv,
                                  int favorite) {
    if (!purpose || !tags_csv) return 0;
    const std::vector<std::string> tags = beatdataCsv(tags_csv);
    return beatdataCall(e, "propose", [&](ShowEngine& s) {
        return s.beatdataPropose(purpose, tags, favorite != 0);
    });
}
int lumen_engine_beatdata_captured(LumenEngine* e) {
    return e && e->engine.beatdataCaptured() ? 1 : 0;
}
int lumen_engine_beatdata_count(LumenEngine* e) {
    return e ? static_cast<int>(
                   e->engine.beatdataState().entries.size())
             : 0;
}
int lumen_engine_beatdata_changed_count(LumenEngine* e) {
    return e ? static_cast<int>(
                   e->engine.beatdataState().changedCount)
             : 0;
}
int lumen_engine_beatdata_stale_count(LumenEngine* e) {
    return e ? static_cast<int>(
                   e->engine.beatdataState().staleCount)
             : 0;
}
int lumen_engine_beatdata_live_count(LumenEngine* e) {
    if (!e) return 0;
    const auto& live = e->engine.beatdataLive();
    return static_cast<int>(live.profile_count() +
                            live.presets().size());
}
int lumen_engine_beatdata_state_json(LumenEngine* e, char* buf,
                                     int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.beatdataStateJson(), buf,
                       buf_len);
}


// Cmddata C API helpers: strict CSV mirroring the core C API;
// lines_text is newline-separated. Records are static text
// only: no line executed, no credential stored, TX OFF.
std::vector<std::string> cmddataCsv(const char* csv) {
    return teachdataCsv(csv);
}
std::vector<std::string> cmddataLines(const char* text) {
    std::vector<std::string> out;
    std::string cur;
    for (const char* p = text ? text : ""; ; ++p) {
        if (*p == '\n' || *p == '\0') {
            out.push_back(cur);
            cur.clear();
            if (*p == '\0') break;
        } else {
            cur.push_back(*p);
        }
    }
    return out;
}
int cmddataCall(LumenEngine* e, const char* what,
                const std::function<bool(ShowEngine&)>& fn) {
    return guard(e, [&](ShowEngine& s) {
        const bool ok = fn(s);
        if (!ok)
            e->lastError = std::string("cmddata ") + what +
                           " refused";
        return ok ? 1 : 0;
    });
}

int lumen_engine_cmddata_set_command(LumenEngine* e, const char* name, const char* description) {
    if (!name || !description) return 0;
    return cmddataCall(e, "set-command", [&](ShowEngine& s) {
        return s.cmddataSetCommand(name, description);
    });
}
int lumen_engine_cmddata_remove_command(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return cmddataCall(e, "remove-command", [&](ShowEngine& s) {
        return s.cmddataRemoveCommand(name);
    });
}
int lumen_engine_cmddata_set_macro(LumenEngine* e, const char* name, const char* description, const char* lines_text) {
    if (!name || !description || !lines_text) return 0;
    return cmddataCall(e, "set-macro", [&](ShowEngine& s) {
        return s.cmddataSetMacro(name, description, cmddataLines(lines_text));
    });
}
int lumen_engine_cmddata_remove_macro(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return cmddataCall(e, "remove-macro", [&](ShowEngine& s) {
        return s.cmddataRemoveMacro(name);
    });
}
int lumen_engine_cmddata_set_preset(LumenEngine* e, const char* name, const char* description, const char* lines_text) {
    if (!name || !description || !lines_text) return 0;
    return cmddataCall(e, "set-preset", [&](ShowEngine& s) {
        return s.cmddataSetPreset(name, description, cmddataLines(lines_text));
    });
}
int lumen_engine_cmddata_remove_preset(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return cmddataCall(e, "remove-preset", [&](ShowEngine& s) {
        return s.cmddataRemovePreset(name);
    });
}
int lumen_engine_cmddata_expand_preset(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return cmddataCall(e, "expand-preset", [&](ShowEngine& s) {
        return s.cmddataExpandPreset(name);
    });
}
int lumen_engine_cmddata_set_template(LumenEngine* e, const char* name, const char* description, const char* body) {
    if (!name || !description || !body) return 0;
    return cmddataCall(e, "set-template", [&](ShowEngine& s) {
        return s.cmddataSetTemplate(name, description, body);
    });
}
int lumen_engine_cmddata_remove_template(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return cmddataCall(e, "remove-template", [&](ShowEngine& s) {
        return s.cmddataRemoveTemplate(name);
    });
}
int lumen_engine_cmddata_expand_script(LumenEngine* e, const char* script) {
    if (!script) return 0;
    return cmddataCall(e, "expand-script", [&](ShowEngine& s) {
        return s.cmddataExpandScript(script);
    });
}
int lumen_engine_cmddata_render_template(LumenEngine* e, const char* name, const char* values_csv) {
    if (!name || !values_csv) return 0;
    return cmddataCall(e, "render-template", [&](ShowEngine& s) {
        return s.cmddataRenderTemplate(name, values_csv);
    });
}
int lumen_engine_cmddata_set_locked(LumenEngine* e, int kind_idx, const char* name, int value) {
    if (!name) return 0;
    return cmddataCall(e, "set-locked", [&](ShowEngine& s) {
        return s.cmddataSetLocked(kind_idx, name, value != 0);
    });
}
int lumen_engine_cmddata_set_favorite(LumenEngine* e, int kind_idx, const char* name, int value) {
    if (!name) return 0;
    return cmddataCall(e, "set-favorite", [&](ShowEngine& s) {
        return s.cmddataSetFavorite(kind_idx, name, value != 0);
    });
}
int lumen_engine_cmddata_set_note(LumenEngine* e, int kind_idx, const char* name, const char* note) {
    if (!name || !note) return 0;
    return cmddataCall(e, "set-note", [&](ShowEngine& s) {
        return s.cmddataSetNote(kind_idx, name, note);
    });
}
int lumen_engine_cmddata_move_entry(LumenEngine* e, int kind_idx, const char* name, int new_index) {
    if (!name) return 0;
    return cmddataCall(e, "move-entry", [&](ShowEngine& s) {
        return s.cmddataMoveEntry(kind_idx, name, new_index);
    });
}
int lumen_engine_cmddata_rename_entry(LumenEngine* e, int kind_idx, const char* name, const char* new_name) {
    if (!name || !new_name) return 0;
    return cmddataCall(e, "rename-entry", [&](ShowEngine& s) {
        return s.cmddataRenameEntry(kind_idx, name, new_name);
    });
}
int lumen_engine_cmddata_duplicate_entry(LumenEngine* e, int kind_idx, const char* name, const char* new_name) {
    if (!name || !new_name) return 0;
    return cmddataCall(e, "duplicate-entry", [&](ShowEngine& s) {
        return s.cmddataDuplicateEntry(kind_idx, name, new_name);
    });
}
int lumen_engine_cmddata_add_preset_from_macro(LumenEngine* e, const char* name, const char* macro_name) {
    if (!name || !macro_name) return 0;
    return cmddataCall(e, "add-preset-from-macro", [&](ShowEngine& s) {
        return s.cmddataAddPresetFromMacro(name, macro_name);
    });
}
int lumen_engine_cmddata_add_template_from_preset(LumenEngine* e, const char* name, const char* preset_name) {
    if (!name || !preset_name) return 0;
    return cmddataCall(e, "add-template-from-preset", [&](ShowEngine& s) {
        return s.cmddataAddTemplateFromPreset(name, preset_name);
    });
}
int lumen_engine_cmddata_report(LumenEngine* e, int format_idx) {
    return cmddataCall(e, "report", [&](ShowEngine& s) {
        return s.cmddataReport(format_idx);
    });
}
int lumen_engine_cmddata_import_profile(LumenEngine* e, const char* encoded) {
    if (!encoded) return 0;
    return cmddataCall(e, "import-profile", [&](ShowEngine& s) {
        return s.cmddataImportProfile(encoded);
    });
}
int lumen_engine_cmddata_import_data(LumenEngine* e, const char* encoded) {
    if (!encoded) return 0;
    return cmddataCall(e, "import-data", [&](ShowEngine& s) {
        return s.cmddataImportData(encoded);
    });
}
int lumen_engine_cmddata_import_policy(LumenEngine* e, const char* encoded, int policy_idx) {
    if (!encoded) return 0;
    return cmddataCall(e, "import-policy", [&](ShowEngine& s) {
        return s.cmddataImportPolicy(encoded, policy_idx);
    });
}
int lumen_engine_cmddata_set_profile_name(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return cmddataCall(e, "set-profile-name", [&](ShowEngine& s) {
        return s.cmddataSetProfileName(name);
    });
}
int lumen_engine_cmddata_request_output(LumenEngine* e, int enabled) {
    return cmddataCall(e, "request-output", [&](ShowEngine& s) {
        return s.cmddataRequestOutput(enabled != 0);
    });
}
int lumen_engine_cmddata_save_search(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return cmddataCall(e, "save-search", [&](ShowEngine& s) {
        return s.cmddataSaveSearch(name);
    });
}
int lumen_engine_cmddata_apply_saved_search(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return cmddataCall(e, "apply-saved-search", [&](ShowEngine& s) {
        return s.cmddataApplySavedSearch(name);
    });
}
int lumen_engine_cmddata_delete_saved_search(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return cmddataCall(e, "delete-saved-search", [&](ShowEngine& s) {
        return s.cmddataDeleteSavedSearch(name);
    });
}
int lumen_engine_cmddata_preview_proposal(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return cmddataCall(e, "preview-proposal", [&](ShowEngine& s) {
        return s.cmddataPreviewProposal(name);
    });
}
int lumen_engine_cmddata_apply_proposal(LumenEngine* e, const char* name) {
    if (!name) return 0;
    return cmddataCall(e, "apply-proposal", [&](ShowEngine& s) {
        return s.cmddataApplyProposal(name);
    });
}
int lumen_engine_cmddata_teach(LumenEngine* e, int mode) {
    return cmddataCall(e, "teach", [&](ShowEngine& s) {
        return s.cmddataTeachFeedback(mode);
    });
}
int lumen_engine_cmddata_capture(LumenEngine* e) {
    return cmddataCall(e, "capture", [&](ShowEngine& s) {
        return s.cmddataCapture();
    });
}
int lumen_engine_cmddata_preview(LumenEngine* e) {
    return cmddataCall(e, "preview", [&](ShowEngine& s) {
        return s.cmddataPreview();
    });
}
int lumen_engine_cmddata_clear_preview(LumenEngine* e) {
    return cmddataCall(e, "clear-preview", [&](ShowEngine& s) {
        return s.cmddataClearPreview();
    });
}
int lumen_engine_cmddata_apply(LumenEngine* e) {
    return cmddataCall(e, "apply", [&](ShowEngine& s) {
        return s.cmddataApply();
    });
}
int lumen_engine_cmddata_discard(LumenEngine* e) {
    return cmddataCall(e, "discard", [&](ShowEngine& s) {
        return s.cmddataDiscard();
    });
}
int lumen_engine_cmddata_session_undo(LumenEngine* e) {
    return cmddataCall(e, "session-undo", [&](ShowEngine& s) {
        return s.cmddataSessionUndo();
    });
}
int lumen_engine_cmddata_session_redo(LumenEngine* e) {
    return cmddataCall(e, "session-redo", [&](ShowEngine& s) {
        return s.cmddataSessionRedo();
    });
}
int lumen_engine_cmddata_undo(LumenEngine* e) {
    return cmddataCall(e, "undo", [&](ShowEngine& s) {
        return s.cmddataUndo();
    });
}
int lumen_engine_cmddata_redo(LumenEngine* e) {
    return cmddataCall(e, "redo", [&](ShowEngine& s) {
        return s.cmddataRedo();
    });
}

int lumen_engine_cmddata_set_tags(LumenEngine* e, int kind_idx,
                                  const char* name,
                                  const char* tags_csv) {
    if (!name || !tags_csv) return 0;
    const std::vector<std::string> tags = cmddataCsv(tags_csv);
    return cmddataCall(e, "set-tags", [&](ShowEngine& s) {
        return s.cmddataSetTags(kind_idx, name, tags);
    });
}
int lumen_engine_cmddata_batch(LumenEngine* e, const char* op,
                               const char* ids_csv,
                               const char* value_text,
                               int value_int) {
    if (!op || !ids_csv || !value_text) return 0;
    const std::vector<std::string> ids = cmddataCsv(ids_csv);
    return cmddataCall(e, "batch", [&](ShowEngine& s) {
        return s.cmddataBatch(ids, op, value_text, value_int);
    });
}
int lumen_engine_cmddata_export_data(LumenEngine* e, char* buf,
                                     int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.cmddataExportData(), buf,
                       buf_len);
}
int lumen_engine_cmddata_search(
    LumenEngine* e, const char* text, int kind_idx,
    int sort_idx, const char* tags_any_csv, int favorites_only,
    int locked_only) {
    if (!text || !tags_any_csv) return 0;
    const std::vector<std::string> tags = cmddataCsv(tags_any_csv);
    return cmddataCall(e, "search", [&](ShowEngine& s) {
        return s.cmddataSearch(text, kind_idx, sort_idx, tags,
                               favorites_only != 0,
                               locked_only != 0);
    });
}
int lumen_engine_cmddata_propose(LumenEngine* e,
                                 const char* purpose,
                                 const char* tags_csv,
                                 int favorite) {
    if (!purpose || !tags_csv) return 0;
    const std::vector<std::string> tags = cmddataCsv(tags_csv);
    return cmddataCall(e, "propose", [&](ShowEngine& s) {
        return s.cmddataPropose(purpose, tags, favorite != 0);
    });
}
int lumen_engine_cmddata_captured(LumenEngine* e) {
    return e && e->engine.cmddataCaptured() ? 1 : 0;
}
int lumen_engine_cmddata_count(LumenEngine* e) {
    return e ? static_cast<int>(
                   e->engine.cmddataState().entries.size())
             : 0;
}
int lumen_engine_cmddata_changed_count(LumenEngine* e) {
    return e ? static_cast<int>(
                   e->engine.cmddataState().changedCount)
             : 0;
}
int lumen_engine_cmddata_stale_count(LumenEngine* e) {
    return e ? static_cast<int>(
                   e->engine.cmddataState().staleCount)
             : 0;
}
int lumen_engine_cmddata_live_count(LumenEngine* e) {
    if (!e) return 0;
    const auto& live = e->engine.cmddataLive();
    return static_cast<int>(live.commands.size() +
                            live.macros.size() +
                            live.presets.size() +
                            live.templates.size());
}
int lumen_engine_cmddata_state_json(LumenEngine* e, char* buf,
                                    int buf_len) {
    if (!e) return -1;
    return writeString(e->engine.cmddataStateJson(), buf,
                       buf_len);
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

#include <cerrno>
#include <cctype>
#include <climits>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <type_traits>
#include <vector>

namespace {

using CueValues = std::vector<lumen::engine::ExecutorOutput::AttrValue>;
using CueValue = lumen::engine::ExecutorOutput::AttrValue;

int statusToInt(LumenEngine* e, lumen::playback2::Status status) {
    if (e != nullptr) {
        e->lastError = status.error;
    }
    return status.ok ? 1 : 0;
}

void setLastError(LumenEngine* e, const std::string& message) {
    if (e != nullptr) {
        e->lastError = message;
    }
}

bool pageChangeModeFromInt(int value, lumen::playback2::PageChangeMode& mode) {
    switch (value) {
    case 0:
        mode = lumen::playback2::PageChangeMode::KeepActive;
        return true;
    case 1:
        mode = lumen::playback2::PageChangeMode::ReleaseNonFixed;
        return true;
    case 2:
        mode = lumen::playback2::PageChangeMode::FadeNonFixed;
        return true;
    default:
        return false;
    }
}

std::string trimCopy(const std::string& value) {
    std::size_t first = 0;
    while (first < value.size() &&
           std::isspace(static_cast<unsigned char>(value[first])) != 0) {
        ++first;
    }

    std::size_t last = value.size();
    while (last > first &&
           std::isspace(static_cast<unsigned char>(value[last - 1])) != 0) {
        --last;
    }
    return value.substr(first, last - first);
}

bool parseCueValues(const char* csv, CueValues& values, std::string& error) {
    if (csv == nullptr) {
        error = "cue values CSV is null";
        return false;
    }

    const std::string input = trimCopy(csv);
    if (input.empty()) {
        error = "cue values CSV is empty";
        return false;
    }

    std::size_t begin = 0;
    while (begin <= input.size()) {
        const std::size_t end = input.find(';', begin);
        const std::string entry =
            trimCopy(input.substr(begin, end == std::string::npos
                                            ? std::string::npos
                                            : end - begin));
        if (entry.empty()) {
            error = "cue values CSV contains an empty entry";
            return false;
        }

        const std::size_t colon = entry.find(':');
        const std::size_t equals =
            colon == std::string::npos ? std::string::npos
                                       : entry.find('=', colon + 1);
        if (colon == std::string::npos || equals == std::string::npos) {
            error = "invalid cue value entry; expected fixture:ATTR=value";
            return false;
        }

        const std::string fixtureText = trimCopy(entry.substr(0, colon));
        const std::string attribute =
            trimCopy(entry.substr(colon + 1, equals - colon - 1));
        const std::string valueText = trimCopy(entry.substr(equals + 1));
        if (fixtureText.empty() || attribute.empty() || valueText.empty()) {
            error = "cue value entry has an empty fixture, attribute, or value";
            return false;
        }

        errno = 0;
        char* fixtureEnd = nullptr;
        const long fixtureLong =
            std::strtol(fixtureText.c_str(), &fixtureEnd, 10);
        if (fixtureEnd == fixtureText.c_str() || *fixtureEnd != '\0' ||
            errno == ERANGE || fixtureLong < 1 || fixtureLong > INT_MAX) {
            error = "fixture id must be an integer greater than zero";
            return false;
        }

        char* valueEnd = nullptr;
        const double parsedValue = std::strtod(valueText.c_str(), &valueEnd);
        if (valueEnd == valueText.c_str() || *valueEnd != '\0' ||
            !std::isfinite(parsedValue)) {
            error = "cue value must be a finite number";
            return false;
        }

        values.emplace_back(CueValue{static_cast<int>(fixtureLong), attribute,
                                     parsedValue});

        if (end == std::string::npos) {
            break;
        }
        begin = end + 1;
    }
    return true;
}

void appendInt(std::string& out, int value) {
    out += std::to_string(value);
}

void appendSize(std::string& out, std::size_t value) {
    out += std::to_string(value);
}

void appendBool(std::string& out, bool value) {
    out += value ? "true" : "false";
}

void appendDouble(std::string& out, double value) {
    if (!std::isfinite(value)) {
        out += "null";
        return;
    }

    char buffer[64];
    std::snprintf(buffer, sizeof(buffer), "%.6g", value);
    out += buffer;
}

void appendQuoted(std::string& out, const std::string& value) {
    static constexpr char hex[] = "0123456789abcdef";
    out.push_back('"');
    for (unsigned char ch : value) {
        switch (ch) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (ch < 0x20U) {
                out += "\\u00";
                out.push_back(hex[(ch >> 4U) & 0x0fU]);
                out.push_back(hex[ch & 0x0fU]);
            } else {
                out.push_back(static_cast<char>(ch));
            }
            break;
        }
    }
    out.push_back('"');
}

const char* faderModeName(lumen::playback2::FaderMode mode) {
    using lumen::playback2::FaderMode;
    switch (mode) {
    case FaderMode::Master: return "master";
    case FaderMode::Crossfade: return "crossfade";
    case FaderMode::Temp: return "temp";
    case FaderMode::Speed: return "speed";
    case FaderMode::Rate: return "rate";
    case FaderMode::Inhibit: return "inhibit";
    case FaderMode::GrandMaster: return "grandMaster";
    }
    return "unknown";
}

const char* buttonModeName(lumen::playback2::ButtonMode mode) {
    using lumen::playback2::ButtonMode;
    switch (mode) {
    case ButtonMode::Go: return "go";
    case ButtonMode::Toggle: return "toggle";
    case ButtonMode::Flash: return "flash";
    case ButtonMode::Swap: return "swap";
    case ButtonMode::Temp: return "temp";
    case ButtonMode::Release: return "release";
    case ButtonMode::GoBack: return "goBack";
    case ButtonMode::Pause: return "pause";
    case ButtonMode::Tap: return "tap";
    case ButtonMode::KillOthers: return "killOthers";
    }
    return "unknown";
}

const char* releaseModeName(lumen::playback2::ReleaseMode mode) {
    using lumen::playback2::ReleaseMode;
    switch (mode) {
    case ReleaseMode::Instant: return "instant";
    case ReleaseMode::Fade: return "fade";
    case ReleaseMode::CueTiming: return "cueTiming";
    case ReleaseMode::FaderZero: return "faderZero";
    }
    return "unknown";
}

const char* execStateName(lumen::playback2::ExecState state) {
    using lumen::playback2::ExecState;
    switch (state) {
    case ExecState::Off: return "off";
    case ExecState::FadingIn: return "fadingIn";
    case ExecState::Active: return "active";
    case ExecState::Paused: return "paused";
    case ExecState::Releasing: return "releasing";
    }
    return "unknown";
}

} // namespace

extern "C" {

int lumen_engine_executor_import_project(LumenEngine* e) {
    return guard(e, [&](ShowEngine&) -> int {
        if (e->engine.executorCount() > 0U) {
            return static_cast<int>(e->engine.executorCount());
        }
        const auto status = e->engine.importProjectExecutors();
        if (statusToInt(e, status) == 0) {
            return 0;
        }
        return static_cast<int>(e->engine.executorCount());
    });
}

int lumen_engine_executor_count(LumenEngine* e) {
    return guard(e, [&](ShowEngine&) -> int {
        return static_cast<int>(e->engine.executorCount());
    });
}

int lumen_engine_executor_active_count(LumenEngine* e) {
    return guard(e, [&](ShowEngine&) -> int {
        return static_cast<int>(e->engine.activeExecutorCount());
    });
}

int lumen_engine_executor_current_page(LumenEngine* e) {
    return guard(e, [&](ShowEngine&) -> int {
        return e->engine.currentExecutorPage();
    });
}

int lumen_engine_executor_list_json(LumenEngine* e, char* buf, int bufLen) {
    if (e == nullptr) {
        return -1;
    }
    return guard(e, [&](ShowEngine&) -> int {
        std::string json = "{\"currentPage\":";
        appendInt(json, e->engine.currentExecutorPage());
        json += ",\"count\":";
        appendSize(json, e->engine.executorCount());
        json += ",\"active\":";
        appendSize(json, e->engine.activeExecutorCount());
        json += ",\"globalBpm\":";
        appendDouble(json, e->engine.executorGlobalBpm());
        json += ",\"globalRate\":";
        appendDouble(json, e->engine.executorGlobalRate());
        json += ",\"executors\":[";

        const auto views = e->engine.executorViews();
        for (std::size_t i = 0; i < views.size(); ++i) {
            if (i != 0U) {
                json.push_back(',');
            }

            const auto& view = views[i];
            const auto& config = view.config;
            json += "{\"page\":";
            appendInt(json, config.id.page);
            json += ",\"slot\":";
            appendInt(json, config.id.slot);
            json += ",\"name\":";
            appendQuoted(json, config.name);
            json += ",\"sequenceId\":";
            appendInt(json, config.sequenceId);
            json += ",\"priority\":";
            appendInt(json, config.priority);
            json += ",\"faderMode\":";
            appendQuoted(json, faderModeName(config.faderMode));
            json += ",\"buttonMode\":";
            appendQuoted(json, buttonModeName(config.buttonMode));
            json += ",\"releaseMode\":";
            appendQuoted(json, releaseModeName(config.releaseMode));
            json += ",\"state\":";
            appendQuoted(json, execStateName(view.state));
            json += ",\"fader\":";
            appendDouble(json, view.fader);
            json += ",\"level\":";
            appendDouble(json, view.level);
            json += ",\"currentCue\":";
            appendDouble(json, view.currentCue);
            json += ",\"nextCue\":";
            appendDouble(json, view.nextCue);
            json += ",\"fadeProgress\":";
            appendDouble(json, view.fadeProgress);
            json += ",\"flash\":";
            appendBool(json, view.flash);
            json += ",\"swap\":";
            appendBool(json, view.swap);
            json += ",\"paused\":";
            appendBool(json, view.paused);
            json += ",\"chaseRunning\":";
            appendBool(json, view.chaseRunning);
            json += ",\"chaseBpm\":";
            appendDouble(json, view.chaseBpm);
            json += ",\"rate\":";
            appendDouble(json, view.rate);
            json += ",\"fixed\":";
            appendBool(json, config.fixed);
            json += ",\"killProtect\":";
            appendBool(json, config.killProtect);
            json += ",\"exclusiveGroup\":";
            appendInt(json, config.exclusiveGroup);
            json += ",\"autoStart\":";
            appendBool(json, config.autoStart);
            json += ",\"autoStop\":";
            appendBool(json, config.autoStop);
            json += ",\"releaseFade\":";
            appendDouble(json, config.releaseFade);
            json += ",\"defaultFade\":";
            appendDouble(json, config.defaultFade);
            json.push_back('}');
        }

        json += "]}";
        return writeString(json, buf, bufLen);
    });
}

int lumen_engine_executor_go(LumenEngine* e, int page, int slot) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorGo(page, slot));
    });
}

int lumen_engine_executor_go_back(LumenEngine* e, int page, int slot) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorGoBack(page, slot));
    });
}

int lumen_engine_executor_goto_cue(LumenEngine* e, int page, int slot,
                                    double cue) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorGotoCue(page, slot, cue));
    });
}

int lumen_engine_executor_assert(LumenEngine* e, int page, int slot) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorAssertCue(page, slot));
    });
}

int lumen_engine_executor_release(LumenEngine* e, int page, int slot) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorRelease(page, slot));
    });
}

int lumen_engine_executor_release_all(LumenEngine* e) {
    return guard(e, [&](ShowEngine&) -> int {
        return e->engine.executorReleaseAll();
    });
}

int lumen_engine_executor_pause(LumenEngine* e, int page, int slot, int paused) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorPause(page, slot, paused != 0));
    });
}

int lumen_engine_executor_button(LumenEngine* e, int page, int slot,
                                 int pressed) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorButton(page, slot, pressed != 0));
    });
}

int lumen_engine_executor_set_flash(LumenEngine* e, int page, int slot,
                                    int enabled) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorSetFlash(page, slot, enabled != 0));
    });
}

int lumen_engine_executor_set_swap(LumenEngine* e, int page, int slot,
                                   int enabled) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorSetSwap(page, slot, enabled != 0));
    });
}

int lumen_engine_executor_set_temp(LumenEngine* e, int page, int slot,
                                   int enabled) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorSetTemp(page, slot, enabled != 0));
    });
}

int lumen_engine_executor_set_fader(LumenEngine* e, int page, int slot,
                                    double value) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorSetFader(page, slot, value));
    });
}

int lumen_engine_executor_set_fader_physical(LumenEngine* e, int page, int slot,
                                             double value) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorSetFaderPhysical(page, slot, value));
    });
}

int lumen_engine_executor_kill_others(LumenEngine* e, int page, int slot) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorKillOthers(page, slot));
    });
}

int lumen_engine_executor_set_chase_running(LumenEngine* e, int page, int slot,
                                            int running) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(
            e, e->engine.executorSetChaseRunning(page, slot, running != 0));
    });
}

int lumen_engine_executor_chase_step(LumenEngine* e, int page, int slot) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorChaseStep(page, slot));
    });
}

int lumen_engine_executor_tap(LumenEngine* e, int page, int slot) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorTap(page, slot));
    });
}

int lumen_engine_executor_set_chase_bpm(LumenEngine* e, int page, int slot,
                                        double bpm) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.executorSetChaseBpm(page, slot, bpm));
    });
}

int lumen_engine_executor_set_page(LumenEngine* e, int page, int mode) {
    return guard(e, [&](ShowEngine&) -> int {
        lumen::playback2::PageChangeMode pageMode;
        if (!pageChangeModeFromInt(mode, pageMode)) {
            setLastError(e, "invalid page change mode");
            return 0;
        }
        return statusToInt(e, e->engine.setExecutorPage(page, pageMode));
    });
}

int lumen_engine_executor_next_page(LumenEngine* e, int mode) {
    return guard(e, [&](ShowEngine&) -> int {
        lumen::playback2::PageChangeMode pageMode;
        if (!pageChangeModeFromInt(mode, pageMode)) {
            setLastError(e, "invalid page change mode");
            return 0;
        }
        return statusToInt(e, e->engine.nextExecutorPage(pageMode));
    });
}

int lumen_engine_executor_prev_page(LumenEngine* e, int mode) {
    return guard(e, [&](ShowEngine&) -> int {
        lumen::playback2::PageChangeMode pageMode;
        if (!pageChangeModeFromInt(mode, pageMode)) {
            setLastError(e, "invalid page change mode");
            return 0;
        }
        return statusToInt(e, e->engine.prevExecutorPage(pageMode));
    });
}

int lumen_engine_executor_add_page(LumenEngine* e, int page, const char* name) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(
            e, e->engine.addExecutorPage(
                   lumen::playback2::Page{page, name == nullptr ? "" : name}));
    });
}

int lumen_engine_executor_remove_page(LumenEngine* e, int page) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.removeExecutorPage(page));
    });
}

int lumen_engine_executor_copy_page(LumenEngine* e, int from, int to,
                                    int overwrite) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(
            e, e->engine.copyExecutorPage(from, to, overwrite != 0));
    });
}

int lumen_engine_executor_assign(LumenEngine* e, int page, int slot, int seq_id,
                                 const char* name, int priority) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(
            e, e->engine.assignExecutor(page, slot, seq_id,
                                       name == nullptr ? "" : name, priority));
    });
}

int lumen_engine_executor_unassign(LumenEngine* e, int page, int slot) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.unassignExecutor(page, slot));
    });
}

int lumen_engine_executor_move(LumenEngine* e, int from_page, int from_slot,
                               int to_page, int to_slot, int overwrite) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(
            e, e->engine.moveExecutor(
                   lumen::playback2::ExecId{from_page, from_slot},
                   lumen::playback2::ExecId{to_page, to_slot},
                   overwrite != 0));
    });
}

int lumen_engine_executor_swap(LumenEngine* e, int a_page, int a_slot,
                               int b_page, int b_slot) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(
            e, e->engine.swapExecutors(
                   lumen::playback2::ExecId{a_page, a_slot},
                   lumen::playback2::ExecId{b_page, b_slot}));
    });
}

int lumen_engine_executor_import_sequence(LumenEngine* e, int seq_id, int page,
                                          int slot, int priority) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(
            e, e->engine.importProjectSequence(seq_id, page, slot, priority));
    });
}

int lumen_engine_executor_remove_sequence(LumenEngine* e, int seq_id) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.removeExecutorSequence(seq_id));
    });
}

int lumen_engine_executor_remove_cue(LumenEngine* e, int seq_id, double cue) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.removeExecutorCue(seq_id, cue));
    });
}

int lumen_engine_executor_store_cue(LumenEngine* e, int seq_id, double cue,
                                    const char* name, double fade_in,
                                    const char* values_csv) {
    return guard(e, [&](ShowEngine&) -> int {
        CueValues values;
        std::string error;
        if (!parseCueValues(values_csv, values, error)) {
            setLastError(e, error);
            return 0;
        }
        return statusToInt(
            e, e->engine.storeExecutorCue(
                   seq_id, cue, name == nullptr ? "" : name, values, fade_in));
    });
}

int lumen_engine_executor_set_group_master(LumenEngine* e, int group_id,
                                           double value) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(e, e->engine.setGroupMaster(group_id, value));
    });
}

int lumen_engine_executor_set_group_position_master(LumenEngine* e,
                                                    int group_id, double value) {
    return guard(e, [&](ShowEngine&) -> int {
        return statusToInt(
            e, e->engine.setGroupPositionMaster(group_id, value));
    });
}

double lumen_engine_executor_group_master(LumenEngine* e, int group_id) {
    if (e == nullptr) {
        return 0.0;
    }
    return e->engine.groupMaster(group_id);
}

double lumen_engine_executor_group_position_master(LumenEngine* e,
                                                   int group_id) {
    if (e == nullptr) {
        return 0.0;
    }
    return e->engine.groupPositionMaster(group_id);
}

int lumen_engine_group_masters_json(LumenEngine* e, char* buf, int bufLen) {
    if (e == nullptr) {
        return -1;
    }
    return guard(e, [&](ShowEngine&) -> int {
        std::string json = "[";
        const auto& groups = e->engine.project().patch.groups();
        for (std::size_t i = 0; i < groups.size(); ++i) {
            if (i != 0U) {
                json.push_back(',');
            }
            const auto& group = groups[i];
            json += "{\"id\":";
            appendInt(json, group.id);
            json += ",\"name\":";
            appendQuoted(json, group.name);
            json += ",\"master\":";
            appendDouble(json, e->engine.groupMaster(group.id));
            json += ",\"positionMaster\":";
            appendDouble(json, e->engine.groupPositionMaster(group.id));
            json += ",\"fixtureCount\":";
            appendSize(json, group.fixtureIds.size());
            json.push_back('}');
        }
        json.push_back(']');
        return writeString(json, buf, bufLen);
    });
}

int lumen_engine_executor_explain(LumenEngine* e, int fixture_id,
                                  const char* attribute, char* buf, int bufLen) {
    if (e == nullptr || attribute == nullptr) {
        return -1;
    }
    return guard(e, [&](ShowEngine&) -> int {
        return writeString(
            e->engine.executorExplain(fixture_id, attribute), buf, bufLen);
    });
}

int lumen_engine_executor_state_export(LumenEngine* e, char* buf,
                                       int bufLen) {
    if (e == nullptr) return -1;
    return guard(e, [&](ShowEngine&) -> int {
        return writeString(e->engine.executorStateSerialize(), buf, bufLen);
    });
}

int lumen_engine_executor_state_import(LumenEngine* e, const char* text) {
    return guard(e, [&](ShowEngine&) -> int {
        if (text == nullptr) {
            setLastError(e, "null executor state");
            return 0;
        }
        return statusToInt(e, e->engine.executorStateDeserialize(text));
    });
}

int lumen_engine_executor_state_last_dropped(LumenEngine* e) {
    return guard(e, [&](ShowEngine&) -> int {
        return e->engine.executorStateLastDropped();
    });
}

int lumen_engine_show_save(LumenEngine* e, const char* path) {
    return guard(e, [&](ShowEngine&) -> int {
        if (path == nullptr) {
            setLastError(e, "null show path");
            return 0;
        }
        return statusToInt(e, e->engine.saveShowFile(path));
    });
}

int lumen_engine_show_load(LumenEngine* e, const char* path) {
    return guard(e, [&](ShowEngine&) -> int {
        if (path == nullptr) {
            setLastError(e, "null show path");
            return 0;
        }
        return statusToInt(e, e->engine.loadShowFile(path));
    });
}

int lumen_engine_executor_tap_global(LumenEngine* e) {
    return guard(e, [&](ShowEngine&) -> int {
        e->engine.executorTapGlobal();
        return 1;
    });
}

double lumen_engine_executor_global_bpm(LumenEngine* e) {
    if (e == nullptr) {
        return 0.0;
    }
    return e->engine.executorGlobalBpm();
}

int lumen_engine_executor_sync_beat(LumenEngine* e, double beat) {
    return guard(e, [&](ShowEngine&) -> int {
        e->engine.executorSyncBeat(beat);
        return 1;
    });
}

int lumen_engine_executor_set_global_rate(LumenEngine* e, double rate) {
    return guard(e, [&](ShowEngine&) -> int {
        e->engine.executorSetGlobalRate(rate);
        return 1;
    });
}

double lumen_engine_executor_global_rate(LumenEngine* e) {
    if (e == nullptr) {
        return 0.0;
    }
    return e->engine.executorGlobalRate();
}

} // extern "C"

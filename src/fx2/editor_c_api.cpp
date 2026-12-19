// LUMEN fx2 editor C ABI implementation. Demo only: in-memory snapshots.
#include "lumen/fx2/editor_c_api.h"
#include "lumen/fx2/editor.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

using namespace lumen::fx2;
using namespace lumen::fx2::editor;

struct LumenFxEditor {
    EffectEditor editor;
    SimulatedFeatureStream sim{7, 124.0};
    std::string lastError;
    int fixtures = 0;
    std::vector<GridPhase> stagedPhases;  // CP379 grid-phase staging
    bool stagingPhases = false;
    std::vector<PatchEntry> stagedPatch;  // CP384 real-patch staging
    std::vector<FixtureCtx> stagedSelection;
    bool stagingBind = false;
    LumenFxEditor(std::vector<FixtureCtx> sel, std::vector<PatchEntry> patch)
        : editor(std::move(sel), std::move(patch), 1) {}
};

namespace {
Phaser demoDraft(const char* name, int wave, double speed, double size, double spread) {
    Phaser p;
    p.name = name && *name ? name : "Editor FX";
    p.mode = PhaserMode::Waveform;
    p.speedHz = speed > 0 ? speed : 0.5;
    p.size = std::clamp(size, 0.0, 2.0);
    p.distribution.mode = DistributionMode::Selection;
    p.distribution.spread = spread;
    AttributeTrack dim;
    dim.attribute = attr::Dimmer; dim.low = 0.0; dim.high = 1.0;
    dim.wave.kind = static_cast<WaveKind>(std::clamp(wave, 0, 6));
    p.tracks.push_back(dim);
    AttributeTrack pan;
    pan.attribute = attr::Pan; pan.low = 0.25; pan.high = 0.75;
    pan.wave.kind = WaveKind::Triangle; pan.phaseShift = 0.25;
    p.tracks.push_back(pan);
    return p;
}
int finish(LumenFxEditor* e, const EditResult& r) {
    e->lastError.clear();
    for (const auto& i : r.issues) if (i.error) { e->lastError = i.message; break; }
    return r.ok ? 1 : 0;
}
int writeBuf(const std::string& s, char* buf, int len) {
    if (!buf || len <= 0) return -1;
    const int n = std::min<int>(len - 1, static_cast<int>(s.size()));
    std::memcpy(buf, s.data(), static_cast<std::size_t>(n));
    buf[n] = '\0';
    return n;
}
} // namespace

extern "C" {

LumenFxEditor* lumen_fx_editor_create_demo(int fixtures) {
    const int n = std::clamp(fixtures, 1, 64);
    std::vector<FixtureCtx> sel;
    std::vector<PatchEntry> patch;
    for (int i = 0; i < n; ++i) {
        FixtureCtx f;
        f.fixtureId = i + 1;
        f.x = n > 1 ? -7.0 + 14.0 * i / (n - 1) : 0.0;
        f.y = 4.0; f.z = 3.0;
        sel.push_back(f);
        PatchEntry pe;
        pe.fixtureId = i + 1; pe.universe = 0; pe.startChannel = 1 + i * 8;
        pe.channels = {{attr::Dimmer, 0, false}, {attr::Pan, 1, true}, {attr::Tilt, 3, true}};
        patch.push_back(pe);
    }
    auto* e = new LumenFxEditor(std::move(sel), std::move(patch));
    e->fixtures = n;
    e->editor.createEffect(demoDraft("Editor FX", 0, 0.5, 1.0, 1.0));
    return e;
}
void lumen_fx_editor_destroy(LumenFxEditor* e) { delete e; }

int lumen_fx_editor_create_effect(LumenFxEditor* e, const char* name, int wave,
                                  double speed_hz, double size, double spread) {
    if (!e) return 0;
    e->editor.createEffect(demoDraft(name, wave, speed_hz, size, spread));
    e->lastError.clear();
    return 1;
}

int lumen_fx_editor_edit(LumenFxEditor* e, int kind, double a, double b, int index) {
    if (!e) return 0;
    EditIntent in;
    switch (kind) {
    case 0: in = EditIntent::size(a); break;
    case 1: in = EditIntent::speedHz(a); break;
    case 2: in.kind = EditKind::SetDistribution;
            // Preserve the current mode: in grid-phase (Explicit) mode the
            // spread slider scales the grid degrees instead of dropping them.
            in.distribution = e->editor.draft().distribution.mode;
            in.a = a; in.b = e->editor.draft().distribution.offset; break;
    case 3: in.kind = EditKind::SetPhaseOffset; in.a = a; break;
    case 4: in = EditIntent::trackBounds(index, a, b); break;
    case 5: in.kind = EditKind::SetWaveKind; in.index = index;
            in.wave = static_cast<WaveKind>(std::clamp(static_cast<int>(std::lround(a)), 0, 7)); break;
    case 6: in.kind = EditKind::AddTrack; in.attribute = static_cast<AttributeId>(index);
            in.a = a; in.b = b; break;
    case 7: in.kind = EditKind::RemoveTrack; in.index = index; break;
    case 9: {
        in.kind = EditKind::AddModRoute;
        in.route.source = static_cast<ModSource>(std::clamp(index, 0, 7));
        in.route.target = static_cast<ModTarget>(std::clamp(static_cast<int>(std::lround(b)), 0, 5));
        in.route.depth = a;
        in.route.trackIndex = 0;
        if (in.route.source == ModSource::Onset) { in.route.attack = 1.0; in.route.release = 0.25; }
        break;
    }
    case 10: in.kind = EditKind::RemoveModRoute; in.index = index; break;
    case 11: in.kind = EditKind::SetModDepth; in.index = index; in.a = a; break;
    default: e->lastError = "unknown edit kind"; return 0;
    }
    return finish(e, e->editor.edit(in));
}
int lumen_fx_editor_begin_patch_bind(LumenFxEditor* e) {
    if (!e) return 0;
    e->stagedPatch.clear();
    e->stagedSelection.clear();
    e->stagingBind = true;
    e->lastError.clear();
    return 1;
}
int lumen_fx_editor_add_patch_entry(LumenFxEditor* e, int fixture_id,
                                    int universe0, int start_channel) {
    if (!e || !e->stagingBind) {
        if (e) e->lastError = "patch bind: staging non aperto";
        return 0;
    }
    PatchEntry pe;
    pe.fixtureId = fixture_id;
    pe.universe = universe0;
    pe.startChannel = start_channel;
    e->stagedPatch.push_back(pe);
    return 1;
}
int lumen_fx_editor_add_patch_channel(LumenFxEditor* e, int fixture_id,
                                      int attribute_id, int offset,
                                      int bits16) {
    if (!e || !e->stagingBind) {
        if (e) e->lastError = "patch bind: staging non aperto";
        return 0;
    }
    for (auto& pe : e->stagedPatch)
        if (pe.fixtureId == fixture_id) {
            pe.channels.push_back({static_cast<AttributeId>(attribute_id),
                                   offset, bits16 != 0});
            return 1;
        }
    e->lastError = "patch bind: canale per fixture non staged";
    return 0;
}
int lumen_fx_editor_add_selection_fixture(LumenFxEditor* e, int fixture_id,
                                          double x, double y) {
    if (!e || !e->stagingBind) {
        if (e) e->lastError = "patch bind: staging non aperto";
        return 0;
    }
    FixtureCtx f;
    f.fixtureId = fixture_id;
    f.x = x; f.y = y; f.z = 0.0;
    e->stagedSelection.push_back(f);
    return 1;
}
int lumen_fx_editor_commit_patch_bind(LumenFxEditor* e) {
    if (!e || !e->stagingBind) {
        if (e) e->lastError = "patch bind: staging non aperto";
        return 0;
    }
    e->stagingBind = false;
    const EditResult r = e->editor.bindSelection(
        std::move(e->stagedSelection), std::move(e->stagedPatch));
    e->stagedSelection.clear(); e->stagedPatch.clear();
    return finish(e, r);
}
int lumen_fx_editor_commit_patch_only(LumenFxEditor* e) {
    if (!e || !e->stagingBind) {
        if (e) e->lastError = "patch bind: staging non aperto";
        return 0;
    }
    e->stagingBind = false;
    const EditResult r = e->editor.bindPatch(std::move(e->stagedPatch));
    e->stagedSelection.clear(); e->stagedPatch.clear();
    return finish(e, r);
}
int lumen_fx_editor_begin_grid_phases(LumenFxEditor* e) {
    if (!e) return 0;
    e->stagedPhases.clear();
    e->stagingPhases = true;
    e->lastError.clear();
    return 1;
}
int lumen_fx_editor_add_grid_phase(LumenFxEditor* e, int fixture_id,
                                   double phase_deg, double grid_x,
                                   double grid_y) {
    if (!e || !e->stagingPhases) {
        if (e) e->lastError = "grid phase: staging non aperto";
        return 0;
    }
    e->stagedPhases.push_back({fixture_id, phase_deg, grid_x, grid_y});
    return 1;
}
int lumen_fx_editor_commit_grid_phases(LumenFxEditor* e) {
    if (!e || !e->stagingPhases) {
        if (e) e->lastError = "grid phase: staging non aperto";
        return 0;
    }
    e->stagingPhases = false;
    // CP384: render through the BOUND real patch only. No patch bound
    // (still the sequential demo session) or a grid fixture missing
    // from it refuses the send -- demo addresses are never invented.
    if (!e->editor.patchBound()) {
        e->stagedPhases.clear();
        e->lastError = "patch reale non collegata all'editor effetti: "
                       "collega selezione Programmer/patch prima della fase";
        return 0;
    }
    std::vector<PatchEntry> patch(e->editor.patch().begin(),
                                  e->editor.patch().end());
    const EditResult r = e->editor.applyGridPhases(e->stagedPhases,
                                                   std::move(patch));
    e->stagedPhases.clear();
    return finish(e, r);
}
int lumen_fx_editor_clear_grid_phases(LumenFxEditor* e) {
    if (!e) return 0;
    return finish(e, e->editor.clearGridPhases());
}

void lumen_fx_editor_begin_gesture(LumenFxEditor* e) { if (e) e->editor.beginGesture(); }
void lumen_fx_editor_end_gesture(LumenFxEditor* e) { if (e) e->editor.endGesture(); }
int lumen_fx_editor_apply(LumenFxEditor* e) { return e ? finish(e, e->editor.apply()) : 0; }
int lumen_fx_editor_discard(LumenFxEditor* e) {
    if (!e || !e->editor.hasApplied()) return 0;
    e->editor.discardDraft();
    return 1;
}
int lumen_fx_editor_undo(LumenFxEditor* e) { return e && e->editor.undo() ? 1 : 0; }
int lumen_fx_editor_redo(LumenFxEditor* e) { return e && e->editor.redo() ? 1 : 0; }
void lumen_fx_editor_advance(LumenFxEditor* e, double dt) { if (e) e->editor.advance(dt); }

void lumen_fx_editor_process_audio(LumenFxEditor* e, double rms, double bass,
                                   double mid, double high, double onset, double dt) {
    if (!e) return;
    AudioFeatures f;
    f.rms = rms; f.peak = rms; f.bass = bass; f.mid = mid; f.high = high;
    f.onset = onset; f.centroid = high;
    e->editor.processAudio(f, dt);
}
void lumen_fx_editor_process_audio_sim(LumenFxEditor* e, double t, double dt) {
    if (e) e->editor.processAudio(e->sim.at(t), dt);
}

int lumen_fx_editor_render(LumenFxEditor* e, int which, uint8_t* out512,
                           double* dimmer_values, int max_values) {
    if (!e || !out512) return -1;
    std::vector<double> values;
    const DmxSnapshot snap = which == 1 ? e->editor.renderApplied(&values)
                             : which == 2 ? e->editor.renderModulated(&values)
                                          : e->editor.renderDraft(&values);
    std::memcpy(out512, snap.data()[0].data(), 512);
    if (dimmer_values && max_values > 0) {
        // Dimmer column of the row-major [fixtures x attributes] values.
        const auto attrs = (which == 1 && e->editor.hasApplied() ? e->editor.applied()
                                                                 : e->editor.draft())
                               .attributeList();
        std::size_t col = attrs.size();
        for (std::size_t i = 0; i < attrs.size(); ++i)
            if (attrs[i] == attr::Dimmer) col = i;
        const int nf = static_cast<int>(e->editor.selection().size());
        for (int i = 0; i < std::min(nf, max_values); ++i) {
            const std::size_t at = static_cast<std::size_t>(i) * attrs.size() + col;
            dimmer_values[i] = (col < attrs.size() && at < values.size()) ? values[at] : 0.0;
        }
    }
    return snap.activeChannels();
}
int lumen_fx_editor_render_universe(LumenFxEditor* e, int which,
                                    int universe0, uint8_t* out512) {
    if (!e || !out512 || universe0 < 0 || universe0 > 31) return -1;
    const DmxSnapshot snap = which == 1 ? e->editor.renderApplied()
                             : which == 2 ? e->editor.renderModulated()
                                          : e->editor.renderDraft();
    if (universe0 < snap.universes())
        std::memcpy(out512,
                    snap.data()[static_cast<std::size_t>(universe0)].data(),
                    512);
    else
        std::memset(out512, 0, 512);
    return snap.activeChannels();
}

int lumen_fx_editor_state_json(LumenFxEditor* e, char* buf, int buf_len) {
    if (!e) return -1;
    const Phaser& d = e->editor.draft();
    const auto& mod = e->editor.lastModulated();
    std::string routes;
    for (std::size_t i = 0; i < e->editor.modRoutes().size(); ++i) {
        const auto& r = e->editor.modRoutes()[i];
        char tmp[192];
        std::snprintf(tmp, sizeof tmp,
                      "%s{\"source\":\"%s\",\"target\":\"%s\",\"depth\":%.3f,\"value\":%.3f}",
                      i ? "," : "", std::string(modSourceName(r.source)).c_str(),
                      std::string(modTargetName(r.target)).c_str(), r.depth,
                      i < mod.routeValues.size() ? mod.routeValues[i] : 0.0);
        routes += tmp;
    }
    // CP379: distribution + consumed grid phases (fixture/deg/x/y).
    std::string grid;
    if (e->editor.gridPhaseActive()) {
        for (std::size_t i = 0; i < e->editor.selection().size(); ++i) {
            const auto& f = e->editor.selection()[i];
            char tmp[160];
            std::snprintf(tmp, sizeof tmp,
                          "%s{\"fixture\":%d,\"phaseDeg\":%.2f,"
                          "\"x\":%.4f,\"y\":%.4f}",
                          i ? "," : "", f.fixtureId,
                          wrapPhase(f.explicitPhase) * 360.0, f.x, f.y);
            grid += tmp;
        }
    }
    // CP384: bound-patch view of the current selection (1-based
    // universe for the UI; address 0 = fixture not in the patch).
    std::string selIds, selPatch;
    for (std::size_t i = 0; i < e->editor.selection().size(); ++i) {
        const int id = e->editor.selection()[i].fixtureId;
        const PatchEntry* pe = nullptr;
        for (const auto& cand : e->editor.patch())
            if (cand.fixtureId == id) { pe = &cand; break; }
        char tmp[192];
        std::snprintf(tmp, sizeof tmp, "%s%d", i ? "," : "", id);
        selIds += tmp;
        std::snprintf(tmp, sizeof tmp,
                      "%s{\"fixture\":%d,\"universe\":%d,\"address\":%d,"
                      "\"channels\":%zu}",
                      i ? "," : "", id, pe ? pe->universe + 1 : 0,
                      pe ? pe->startChannel : 0,
                      pe ? pe->channels.size() : std::size_t{0});
        selPatch += tmp;
    }
    // CP388: attribute ids the draft render actually writes (union of
    // track/step attributes, sorted). Bake-to-Programmer must touch
    // only these: every other patch channel renders 0 in the snapshot
    // and writing it would silently zero live programmer values.
    std::string attrIds;
    for (const AttributeId a : d.attributeList()) {
        char tmp[32];
        std::snprintf(tmp, sizeof tmp, "%s%u", attrIds.empty() ? "" : ",",
                      static_cast<unsigned>(a));
        attrIds += tmp;
    }
    char head[32768];
    std::snprintf(head, sizeof head,
                  "{\"name\":\"%s\",\"dirty\":%s,\"applied\":%s,\"canUndo\":%s,"
                  "\"canRedo\":%s,\"size\":%.4f,\"speedHz\":%.4f,\"spread\":%.4f,"
                  "\"phase\":%.4f,\"wave\":%d,\"tracks\":%zu,\"selection\":%zu,"
                  "\"modSize\":%.4f,\"modSpeedHz\":%.4f,\"routes\":[%s],"
                  "\"distribution\":\"%s\",\"gridPhaseCount\":%d,"
                  "\"gridPhases\":[%s],\"patchBound\":%s,\"patchCount\":%zu,"
                  "\"selectionIds\":[%s],\"selectionPatched\":%d,"
                  "\"universes\":%d,\"patch\":[%s],\"attributes\":[%s]}",
                  d.name.c_str(), e->editor.dirty() ? "true" : "false",
                  e->editor.hasApplied() ? "true" : "false",
                  e->editor.canUndo() ? "true" : "false",
                  e->editor.canRedo() ? "true" : "false", d.size, d.speedHz,
                  d.distribution.spread, e->editor.phase(),
                  d.tracks.empty() ? 0 : static_cast<int>(d.tracks[0].wave.kind),
                  d.tracks.size(), e->editor.selection().size(), mod.size,
                  mod.speedHz, routes.c_str(),
                  e->editor.gridPhaseActive() ? "explicit-grid" : "selection",
                  e->editor.gridPhaseCount(), grid.c_str(),
                  e->editor.patchBound() ? "true" : "false",
                  e->editor.patch().size(), selIds.c_str(),
                  e->editor.selectionPatchedCount(), e->editor.universes(),
                  selPatch.c_str(), attrIds.c_str());
    return writeBuf(head, buf, buf_len);
}
int lumen_fx_editor_last_error(LumenFxEditor* e, char* buf, int buf_len) {
    return e ? writeBuf(e->lastError, buf, buf_len) : -1;
}

} // extern "C"

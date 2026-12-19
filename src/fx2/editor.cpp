// LUMEN fx2 editor implementation. Demo only: snapshots are in-memory data.
#include "lumen/fx2/editor.hpp"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::fx2::editor {
namespace {
double clamp01(double v) noexcept { return std::clamp(std::isfinite(v) ? v : 0.0, 0.0, 1.0); }
double sourceValue(ModSource s, const AudioFeatures& f) noexcept {
    switch (s) {
    case ModSource::Rms: return clamp01(f.rms);
    case ModSource::Peak: return clamp01(f.peak);
    case ModSource::Bass: return clamp01(f.bass);
    case ModSource::Mid: return clamp01(f.mid);
    case ModSource::High: return clamp01(f.high);
    case ModSource::Centroid: return clamp01(f.centroid);
    case ModSource::Onset: return clamp01(f.onset);
    case ModSource::BeatPhase: return clamp01(f.beatPhase);
    }
    return 0;
}
double applyCurve(ModCurve c, double v) noexcept {
    switch (c) {
    case ModCurve::Linear: return v;
    case ModCurve::Square: return v * v;
    case ModCurve::Sqrt: return std::sqrt(v);
    case ModCurve::Invert: return 1.0 - v;
    }
    return v;
}
bool routeValid(const ModRoute& r, std::size_t trackCount, std::string& why) {
    if (!std::isfinite(r.depth) || std::abs(r.depth) > 2.0) { why = "mod depth out of -2..2"; return false; }
    if (r.gate < 0 || r.gate >= 1) { why = "mod gate out of 0..1"; return false; }
    if (r.attack < 0 || r.attack > 1 || r.release < 0 || r.release > 1) { why = "mod smoothing out of 0..1"; return false; }
    if ((r.target == ModTarget::TrackHigh || r.target == ModTarget::TrackLow) &&
        (r.trackIndex < 0 || static_cast<std::size_t>(r.trackIndex) >= trackCount)) {
        why = "mod route track index out of range"; return false;
    }
    return true;
}
std::string lower(std::string s) { for (char& c : s) c = static_cast<char>(std::tolower((unsigned char)c)); return s; }
bool has(const std::string& s, const char* w) { return s.find(w) != std::string::npos; }
} // namespace

// ---------------------------------------------------------------- snapshot
DmxSnapshot::DmxSnapshot(int universes) : data_(static_cast<std::size_t>(std::clamp(universes, 1, 32))) {
    for (auto& u : data_) u.fill(0);
}
std::uint8_t DmxSnapshot::at(int universe, int channel1) const noexcept {
    if (universe < 0 || universe >= universes() || channel1 < 1 || channel1 > 512) return 0;
    return data_[static_cast<std::size_t>(universe)][static_cast<std::size_t>(channel1 - 1)];
}
void DmxSnapshot::set(int universe, int channel1, std::uint8_t v) noexcept {
    if (universe < 0 || universe >= universes() || channel1 < 1 || channel1 > 512) return;
    data_[static_cast<std::size_t>(universe)][static_cast<std::size_t>(channel1 - 1)] = v;
}
std::uint64_t DmxSnapshot::hash() const noexcept {
    std::uint64_t h = 1469598103934665603ull;
    for (const auto& u : data_) for (std::uint8_t b : u) { h ^= b; h *= 1099511628211ull; }
    return h;
}
int DmxSnapshot::diffCount(const DmxSnapshot& o) const noexcept {
    int n = 0;
    const std::size_t m = std::min(data_.size(), o.data_.size());
    for (std::size_t i = 0; i < m; ++i)
        for (int c = 0; c < 512; ++c) if (data_[i][c] != o.data_[i][c]) ++n;
    return n;
}
int DmxSnapshot::activeChannels() const noexcept {
    int n = 0;
    for (const auto& u : data_) for (std::uint8_t b : u) if (b) ++n;
    return n;
}

// ------------------------------------------------------- simulated stream
SimulatedFeatureStream::SimulatedFeatureStream(std::uint32_t seed, double bpm)
    : seed_(seed ? seed : 1), bpm_(bpm > 0 ? bpm : 120.0) {}
AudioFeatures SimulatedFeatureStream::at(double t) const noexcept {
    // Deterministic pseudo-music: beat grid, bar envelope, seeded wobble.
    const double beat = t * bpm_ / 60.0;
    const double beatPhase = beat - std::floor(beat);
    const double bar = std::fmod(beat / 4.0, 1.0);
    const double wob = std::sin(t * 0.7 + (seed_ % 17)) * 0.5 + 0.5;
    const double kick = std::exp(-beatPhase * 6.0);                 // on every beat
    const double off = std::exp(-std::abs(beatPhase - 0.5) * 10.0); // off-beat hat
    AudioFeatures f;
    f.timeSec = t; f.bpm = bpm_; f.beatPhase = beatPhase;
    f.bass = clamp01(0.25 + 0.7 * kick * (0.6 + 0.4 * wob));
    f.mid = clamp01(0.3 + 0.4 * std::sin(t * 1.3 + seed_) * std::sin(t * 1.3 + seed_) + 0.2 * bar);
    f.high = clamp01(0.15 + 0.65 * off);
    f.rms = clamp01(0.35 * f.bass + 0.35 * f.mid + 0.3 * f.high + 0.1);
    f.peak = clamp01(f.rms + 0.25 * kick);
    f.centroid = clamp01(0.3 + 0.5 * f.high);
    f.onset = beatPhase < 0.03 ? 1.0 : (std::abs(beatPhase - 0.5) < 0.03 ? 0.6 : 0.0);
    return f;
}
std::vector<AudioFeatures> SimulatedFeatureStream::render(double start, double dt, int frames) const {
    std::vector<AudioFeatures> out;
    out.reserve(static_cast<std::size_t>(std::max(0, frames)));
    for (int i = 0; i < frames; ++i) out.push_back(at(start + i * dt));
    return out;
}

// ------------------------------------------------------------------- editor
EffectEditor::EffectEditor(std::vector<FixtureCtx> selection, std::vector<PatchEntry> patch, int universes)
    : selection_(std::move(selection)), patch_(std::move(patch)),
      universes_(std::clamp(universes, 1, 32)) {
    for (std::size_t i = 0; i < selection_.size(); ++i) {
        selection_[i].index = i;
        selection_[i].count = selection_.size();
    }
    bounds_ = SelectionBounds::compute(selection_);
}
void EffectEditor::createEffect(Phaser draft) {
    draft_ = std::move(draft);
    applied_ = Phaser{}; hasApplied_ = false; dirty_ = true;
    routes_.clear(); smoothed_.clear(); undo_.clear(); redo_.clear();
    phase_ = 0; resetModulation();
}
void EffectEditor::restoreState(State s) {
    draft_ = std::move(s.draft); applied_ = std::move(s.applied);
    hasApplied_ = s.hasApplied; dirty_ = s.dirty; routes_ = std::move(s.routes);
    selection_ = std::move(s.selection); patch_ = std::move(s.patch);
    patchBound_ = s.patchBound; universes_ = std::clamp(s.universes, 1, 32);
    bounds_ = SelectionBounds::compute(selection_);
    smoothed_.assign(routes_.size(), 0.0);
}
void EffectEditor::pushUndo() {
    if (inGesture_) { if (gesturePushed_) return; gesturePushed_ = true; }
    undo_.push_back(snapshotState());
    if (undo_.size() > 128) undo_.erase(undo_.begin());
    redo_.clear();
}
bool EffectEditor::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(snapshotState());
    State s = std::move(undo_.back()); undo_.pop_back();
    restoreState(std::move(s));
    return true;
}
bool EffectEditor::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(snapshotState());
    State s = std::move(redo_.back()); redo_.pop_back();
    restoreState(std::move(s));
    return true;
}
void EffectEditor::beginGesture() { inGesture_ = true; gesturePushed_ = false; }
void EffectEditor::endGesture() { inGesture_ = false; gesturePushed_ = false; }

std::vector<Issue> EffectEditor::validateDraft() const {
    auto issues = validate(draft_);
    std::string why;
    for (const auto& r : routes_)
        if (!routeValid(r, draft_.tracks.size(), why)) issues.push_back({true, why});
    if (selection_.empty()) issues.push_back({false, "empty selection: preview renders nothing"});
    // Flash-rate guidance (warning only, NOT a certified safeguard).
    if (draft_.speedHz > 3.0 && draft_.size > 0.5)
        for (const auto& t : draft_.tracks)
            if (t.attribute == attr::Dimmer && t.high - t.low > 0.7)
                issues.push_back({false, "fast full-swing dimmer effect: check flash rate"});
    return issues;
}

EditResult EffectEditor::edit(const EditIntent& e) {
    Phaser next = draft_;
    std::vector<ModRoute> nextRoutes = routes_;
    auto bad = [](const char* m) { return EditResult{false, {{true, m}}}; };
    switch (e.kind) {
    case EditKind::Rename: if (e.text.empty()) return bad("empty name"); next.name = e.text; break;
    case EditKind::SetSpeedHz: next.speedHz = e.a; break;
    case EditKind::SetSize: next.size = e.a; break;
    case EditKind::SetPhaseOffset: next.phaseOffset = e.a; break;
    case EditKind::SetRate: next.rate = e.a; break;
    case EditKind::SetBlend: next.blend = e.blend; break;
    case EditKind::SetMode: next.mode = e.mode; break;
    case EditKind::SetDistribution:
        next.distribution.mode = e.distribution; next.distribution.spread = e.a; next.distribution.offset = e.b; break;
    case EditKind::AddTrack: {
        AttributeTrack t; t.attribute = e.attribute; t.low = e.a; t.high = e.b; t.wave.kind = e.wave;
        next.tracks.push_back(t); break;
    }
    case EditKind::RemoveTrack:
        if (e.index < 0 || static_cast<std::size_t>(e.index) >= next.tracks.size()) return bad("track index OOB");
        next.tracks.erase(next.tracks.begin() + e.index); break;
    case EditKind::SetTrackBounds:
        if (e.index < 0 || static_cast<std::size_t>(e.index) >= next.tracks.size()) return bad("track index OOB");
        next.tracks[static_cast<std::size_t>(e.index)].low = e.a;
        next.tracks[static_cast<std::size_t>(e.index)].high = e.b; break;
    case EditKind::SetWaveKind:
        if (e.index < 0 || static_cast<std::size_t>(e.index) >= next.tracks.size()) return bad("track index OOB");
        next.tracks[static_cast<std::size_t>(e.index)].wave.kind = e.wave; break;
    case EditKind::AddStep: {
        PhaserStep s; s.width = e.a > 0 ? e.a : 1.0; s.transition = std::clamp(e.b, 0.0, 1.0);
        s.values.push_back({e.attribute, e.c});
        next.steps.push_back(std::move(s)); break;
    }
    case EditKind::SetStepValue: {
        if (e.index < 0 || static_cast<std::size_t>(e.index) >= next.steps.size()) return bad("step index OOB");
        auto& vals = next.steps[static_cast<std::size_t>(e.index)].values;
        auto it = std::find_if(vals.begin(), vals.end(), [&](const StepValue& v) { return v.attribute == e.attribute; });
        if (it == vals.end()) vals.push_back({e.attribute, e.a}); else it->value = e.a;
        break;
    }
    case EditKind::AddModRoute: {
        std::string why;
        if (!routeValid(e.route, next.tracks.size(), why)) return bad(why.c_str());
        nextRoutes.push_back(e.route); break;
    }
    case EditKind::RemoveModRoute:
        if (e.index < 0 || static_cast<std::size_t>(e.index) >= nextRoutes.size()) return bad("route index OOB");
        nextRoutes.erase(nextRoutes.begin() + e.index); break;
    case EditKind::SetModDepth: {
        if (e.index < 0 || static_cast<std::size_t>(e.index) >= nextRoutes.size()) return bad("route index OOB");
        std::string why; ModRoute r = nextRoutes[static_cast<std::size_t>(e.index)]; r.depth = e.a;
        if (!routeValid(r, next.tracks.size(), why)) return bad(why.c_str());
        nextRoutes[static_cast<std::size_t>(e.index)] = r; break;
    }
    }
    // Validate tentative state as a whole; atomic on error.
    Phaser savedDraft = draft_; std::vector<ModRoute> savedRoutes = routes_;
    draft_ = next; routes_ = nextRoutes;
    auto issues = validateDraft();
    draft_ = savedDraft; routes_ = savedRoutes;
    if (hasErrors(issues)) return {false, issues};
    pushUndo();
    draft_ = std::move(next); routes_ = std::move(nextRoutes);
    smoothed_.resize(routes_.size(), 0.0);
    dirty_ = true;
    return {true, issues};
}

EditResult EffectEditor::apply() {
    auto issues = validateDraft();
    if (hasErrors(issues)) return {false, issues};
    pushUndo();
    applied_ = draft_; hasApplied_ = true; dirty_ = false;
    return {true, issues};
}
void EffectEditor::discardDraft() {
    if (!hasApplied_) return;
    pushUndo();
    draft_ = applied_; dirty_ = false;
}

void EffectEditor::setSelection(std::vector<FixtureCtx> selection) {
    selection_ = std::move(selection);
    for (std::size_t i = 0; i < selection_.size(); ++i) { selection_[i].index = i; selection_[i].count = selection_.size(); }
    bounds_ = SelectionBounds::compute(selection_);
}
bool EffectEditor::addToSelection(FixtureCtx f) {
    for (const auto& s : selection_) if (s.fixtureId == f.fixtureId) return false;
    selection_.push_back(f); setSelection(selection_); return true;
}
bool EffectEditor::removeFromSelection(int fixtureId) {
    auto it = std::find_if(selection_.begin(), selection_.end(),
                           [&](const FixtureCtx& s) { return s.fixtureId == fixtureId; });
    if (it == selection_.end()) return false;
    selection_.erase(it); setSelection(selection_); return true;
}

// ------------------------------------------- real patch binding (CP384)
namespace {
// Validate patch entries alone; returns "" or the refusal reason.
// Universe is the 0-based snapshot index (UI shows universe+1).
std::string patchError(const std::vector<PatchEntry>& patch) {
    if (patch.empty()) return "patch: nessuna fixture patchata";
    if (patch.size() > 4096) return "patch: troppe fixture (max 4096)";
    for (std::size_t i = 0; i < patch.size(); ++i) {
        const PatchEntry& pe = patch[i];
        if (pe.fixtureId <= 0) return "patch: id fixture non positivo";
        for (std::size_t j = 0; j < i; ++j)
            if (patch[j].fixtureId == pe.fixtureId)
                return "patch: fixture duplicata " + std::to_string(pe.fixtureId);
        if (pe.universe < 0 || pe.universe > 31)
            return "patch: universo fuori 1..32 (fixture " +
                   std::to_string(pe.fixtureId) + ")";
        if (pe.startChannel < 1 || pe.startChannel > 512)
            return "patch: indirizzo fuori 1..512 (fixture " +
                   std::to_string(pe.fixtureId) + ")";
        for (std::size_t c = 0; c < pe.channels.size(); ++c) {
            const AttrChannel& ch = pe.channels[c];
            for (std::size_t k = 0; k < c; ++k)
                if (pe.channels[k].attribute == ch.attribute)
                    return "patch: attributo duplicato (fixture " +
                           std::to_string(pe.fixtureId) + ")";
            if (ch.offset < 0 ||
                pe.startChannel + ch.offset + (ch.bits16 ? 1 : 0) > 512)
                return "patch: canale oltre 512 (fixture " +
                       std::to_string(pe.fixtureId) + ")";
        }
    }
    return "";
}
int patchUniverses(const std::vector<PatchEntry>& patch) {
    int n = 1;
    for (const auto& pe : patch) n = std::max(n, pe.universe + 1);
    return std::clamp(n, 1, 32);
}
bool patched(const std::vector<PatchEntry>& patch, int fixtureId) {
    for (const auto& pe : patch) if (pe.fixtureId == fixtureId) return true;
    return false;
}
} // namespace

int EffectEditor::selectionPatchedCount() const noexcept {
    int n = 0;
    for (const auto& f : selection_) if (patched(patch_, f.fixtureId)) ++n;
    return n;
}

EditResult EffectEditor::bindPatch(std::vector<PatchEntry> patch) {
    if (const std::string err = patchError(patch); !err.empty())
        return {false, {{true, err}}};
    pushUndo();
    universes_ = std::max(universes_, patchUniverses(patch));
    patch_ = std::move(patch);
    patchBound_ = true;
    dirty_ = true;
    return {true, {}};
}

EditResult EffectEditor::bindSelection(std::vector<FixtureCtx> selection,
                                       std::vector<PatchEntry> patch) {
    auto bad = [](const std::string& m) { return EditResult{false, {{true, m}}}; };
    if (selection.empty()) return bad("selezione Programmer vuota");
    if (selection.size() > 64) return bad("selezione: max 64 fixture");
    if (const std::string err = patchError(patch); !err.empty()) return bad(err);
    for (std::size_t i = 0; i < selection.size(); ++i) {
        const int id = selection[i].fixtureId;
        if (id <= 0) return bad("selezione: id fixture non positivo");
        for (std::size_t j = 0; j < i; ++j)
            if (selection[j].fixtureId == id)
                return bad("selezione: fixture duplicata " + std::to_string(id));
        if (!patched(patch, id))
            return bad("fixture " + std::to_string(id) +
                       " non nella patch reale: collegamento rifiutato");
        if (!std::isfinite(selection[i].x) || !std::isfinite(selection[i].y))
            return bad("selezione: coordinate non finite");
        selection[i].explicitPhase = 0.0;
    }
    pushUndo();
    universes_ = std::max(universes_, patchUniverses(patch));
    patch_ = std::move(patch);
    patchBound_ = true;
    setSelection(std::move(selection));
    draft_.distribution.mode = DistributionMode::Selection;
    draft_.distribution.offset = 0.0;
    dirty_ = true;
    return {true, {}};
}

// ------------------------------------------------------- grid phase (CP379)
EditResult EffectEditor::applyGridPhases(std::span<const GridPhase> phases,
                                         std::vector<PatchEntry> patch) {
    auto bad = [](const char* m) { return EditResult{false, {{true, m}}}; };
    if (phases.empty()) return bad("grid phase: nessuna fixture");
    if (phases.size() > 64) return bad("grid phase: max 64 fixture");
    std::vector<FixtureCtx> sel;
    sel.reserve(phases.size());
    for (const auto& g : phases) {
        if (g.fixtureId <= 0) return bad("grid phase: id fixture non positivo");
        if (!std::isfinite(g.phaseDeg)) return bad("grid phase: fase non finita");
        if (!std::isfinite(g.gridX) || !std::isfinite(g.gridY) ||
            g.gridX < 0.0 || g.gridX > 1.0 || g.gridY < 0.0 || g.gridY > 1.0)
            return bad("grid phase: coordinate x/y fuori 0..1");
        for (const auto& s : sel)
            if (s.fixtureId == g.fixtureId)
                return bad("grid phase: fixture duplicata");
        FixtureCtx f;
        f.fixtureId = g.fixtureId;
        f.x = g.gridX; f.y = g.gridY; f.z = 0.0;  // normalized selgrid coords
        f.explicitPhase = wrapPhase(g.phaseDeg / 360.0);
        sel.push_back(f);
    }
    // CP384: the patch is the caller's real mapping, never invented
    // here -- every grid fixture must be patched, entries valid.
    if (const std::string err = patchError(patch); !err.empty()) return bad(err.c_str());
    for (const auto& g : phases)
        if (!patched(patch, g.fixtureId))
            return bad(("fixture " + std::to_string(g.fixtureId) +
                        " non nella patch reale: invio fase rifiutato").c_str());
    Phaser next = draft_;
    next.distribution.mode = DistributionMode::Explicit;
    next.distribution.spread = 1.0;
    next.distribution.offset = 0.0;
    next.distribution.from = 0.0;
    next.distribution.to = 1.0;
    next.distribution.reverse = false;
    // Validate the tentative draft as a whole; atomic on error.
    Phaser saved = draft_; draft_ = next;
    auto issues = validateDraft();
    draft_ = saved;
    if (hasErrors(issues)) return {false, issues};
    pushUndo();
    draft_ = std::move(next);
    universes_ = std::max(universes_, patchUniverses(patch));
    patch_ = std::move(patch);
    patchBound_ = true;
    setSelection(std::move(sel));  // fixes index/count + bounds
    dirty_ = true;
    return {true, issues};
}

EditResult EffectEditor::clearGridPhases() {
    if (!gridPhaseActive())
        return {false, {{true, "grid phase: non attiva"}}};
    pushUndo();
    draft_.distribution.mode = DistributionMode::Selection;
    draft_.distribution.spread = 1.0;
    draft_.distribution.offset = 0.0;
    for (auto& f : selection_) f.explicitPhase = 0.0;
    dirty_ = true;
    return {true, {}};
}

void EffectEditor::advance(double dtSec) noexcept {
    if (!draft_.running || !std::isfinite(dtSec)) return;
    double hz = draft_.speedHz;
    if (draft_.beatsPerCycle > 0) hz = (draft_.fallbackBpm / 60.0) / draft_.beatsPerCycle;
    phase_ += hz * draft_.rate * (draft_.reverse ? -1.0 : 1.0) * dtSec;
}

DmxSnapshot EffectEditor::render(const Phaser& p, double cyclePhase, double sizeScale,
                                 std::vector<double>* values) const {
    DmxSnapshot snap(universes_);
    const auto compiled = CompiledPhaser::compile(p);
    if (!compiled.valid() || selection_.empty()) { if (values) values->clear(); return snap; }
    const std::size_t na = compiled.attributeCount(), nf = selection_.size();
    std::vector<double> base(nf * na, 0.0), out(nf * na, 0.0);
    if (base_.size() == nf * na) base = base_;
    compiled.evaluateBatch(selection_, bounds_, base, out, cyclePhase, sizeScale);
    if (values) *values = out;
    // Map attribute values through the patch into DMX bytes.
    for (std::size_t i = 0; i < nf; ++i) {
        const PatchEntry* pe = nullptr;
        for (const auto& cand : patch_) if (cand.fixtureId == selection_[i].fixtureId) { pe = &cand; break; }
        if (!pe) continue;
        for (const auto& ch : pe->channels) {
            std::size_t ai = na;
            for (std::size_t k = 0; k < na; ++k) if (compiled.attributes()[k] == ch.attribute) ai = k;
            if (ai == na) continue;
            const double v = clamp01(out[i * na + ai]);
            const int chan = pe->startChannel + ch.offset;
            if (ch.bits16) {
                const int v16 = static_cast<int>(std::lround(v * 65535.0));
                snap.set(pe->universe, chan, static_cast<std::uint8_t>(v16 >> 8));
                snap.set(pe->universe, chan + 1, static_cast<std::uint8_t>(v16 & 0xff));
            } else {
                snap.set(pe->universe, chan, static_cast<std::uint8_t>(std::lround(v * 255.0)));
            }
        }
    }
    return snap;
}
DmxSnapshot EffectEditor::renderDraft(std::vector<double>* v) const { return render(draft_, phase_, 1.0, v); }
DmxSnapshot EffectEditor::renderDraftAt(double p, std::vector<double>* v) const { return render(draft_, p, 1.0, v); }
DmxSnapshot EffectEditor::renderApplied(std::vector<double>* v) const {
    return hasApplied_ ? render(applied_, phase_, 1.0, v) : DmxSnapshot(universes_);
}

// -------------------------------------------------------------- modulation
void EffectEditor::resetModulation() noexcept {
    std::fill(smoothed_.begin(), smoothed_.end(), 0.0);
    onsetEnvelope_ = 0; haveMod_ = false; lastMod_ = {};
}
ModulatedParams EffectEditor::processAudio(const AudioFeatures& f, double dtSec) {
    smoothed_.resize(routes_.size(), 0.0);
    ModulatedParams mp;
    mp.size = draft_.size; mp.speedHz = draft_.speedHz;
    mp.phaseOffset = draft_.phaseOffset; mp.spread = draft_.distribution.spread;
    mp.routeValues.assign(routes_.size(), 0.0);
    // Onset envelope decays with dt (deterministic given the dt sequence).
    onsetEnvelope_ *= std::exp(-std::max(0.0, dtSec) * 8.0);
    if (f.onset > 0.7) onsetEnvelope_ = std::max(onsetEnvelope_, clamp01(f.onset));
    for (std::size_t i = 0; i < routes_.size(); ++i) {
        const ModRoute& r = routes_[i];
        if (!r.enabled) continue;
        double raw = (r.source == ModSource::Onset) ? onsetEnvelope_ : sourceValue(r.source, f);
        if (raw < r.gate) raw = 0; else if (r.gate > 0) raw = (raw - r.gate) / (1.0 - r.gate);
        raw = applyCurve(r.curve, clamp01(raw));
        const double coeff = raw > smoothed_[i] ? r.attack : r.release;
        smoothed_[i] += coeff * (raw - smoothed_[i]); // one-pole, dt-independent coeff by design
        mp.routeValues[i] = smoothed_[i];
        const double amt = r.offset + r.depth * smoothed_[i];
        switch (r.target) {
        case ModTarget::Size: mp.size = std::clamp(mp.size + amt, 0.0, 2.0); break; // routes accumulate
        case ModTarget::SpeedHz: mp.speedHz = std::clamp(mp.speedHz * (1.0 + amt), 0.0, 30.0); break;
        case ModTarget::PhaseOffset: mp.phaseOffset += amt; break;
        case ModTarget::Spread: mp.spread = std::clamp(mp.spread + amt, -4.0, 4.0); break;
        case ModTarget::TrackHigh: case ModTarget::TrackLow: break; // applied in modulatedPhaser()
        }
        if (r.onsetRetrigger && f.onset > 0.7) { phase_ = 0; mp.retriggered = true; }
    }
    lastMod_ = mp; haveMod_ = true;
    return mp;
}
Phaser EffectEditor::modulatedPhaser() const {
    Phaser p = draft_;
    if (!haveMod_) return p;
    p.size = lastMod_.size; p.speedHz = lastMod_.speedHz;
    p.phaseOffset = lastMod_.phaseOffset; p.distribution.spread = lastMod_.spread;
    for (std::size_t i = 0; i < routes_.size() && i < lastMod_.routeValues.size(); ++i) {
        const ModRoute& r = routes_[i];
        if (!r.enabled || r.trackIndex < 0 || static_cast<std::size_t>(r.trackIndex) >= p.tracks.size()) continue;
        const double amt = r.offset + r.depth * lastMod_.routeValues[i];
        auto& t = p.tracks[static_cast<std::size_t>(r.trackIndex)];
        if (r.target == ModTarget::TrackHigh) t.high = clamp01(draft_.tracks[static_cast<std::size_t>(r.trackIndex)].high + amt);
        if (r.target == ModTarget::TrackLow) t.low = clamp01(draft_.tracks[static_cast<std::size_t>(r.trackIndex)].low + amt);
    }
    return p;
}
DmxSnapshot EffectEditor::renderModulated(std::vector<double>* v) const {
    return render(modulatedPhaser(), phase_, 1.0, v);
}

// ---------------------------------------------------------------- AI hooks
std::string_view modSourceName(ModSource s) noexcept {
    switch (s) {
    case ModSource::Rms: return "rms"; case ModSource::Peak: return "peak";
    case ModSource::Bass: return "bass"; case ModSource::Mid: return "mid";
    case ModSource::High: return "high"; case ModSource::Centroid: return "centroid";
    case ModSource::Onset: return "onset"; case ModSource::BeatPhase: return "beat";
    }
    return "?";
}
std::string_view modTargetName(ModTarget t) noexcept {
    switch (t) {
    case ModTarget::Size: return "size"; case ModTarget::SpeedHz: return "speed";
    case ModTarget::PhaseOffset: return "phase"; case ModTarget::Spread: return "spread";
    case ModTarget::TrackHigh: return "track-high"; case ModTarget::TrackLow: return "track-low";
    }
    return "?";
}
std::string EffectEditor::aiRead() const {
    std::ostringstream o;
    o << "effect '" << draft_.name << "' mode=" << (draft_.mode == PhaserMode::Waveform ? "waveform" : "steps")
      << " tracks=" << draft_.tracks.size() << " steps=" << draft_.steps.size()
      << " speedHz=" << draft_.speedHz << " size=" << draft_.size
      << " selection=" << selection_.size() << " routes=" << routes_.size()
      << " dirty=" << dirty_ << " applied=" << hasApplied_;
    return o.str();
}
EffectEditor::RouteSuggestion EffectEditor::aiSuggestRoutes(const std::string& intentText) const {
    const std::string s = lower(intentText);
    RouteSuggestion out; out.confidence = 0.4;
    auto add = [&](ModSource src, ModTarget tgt, double depth, const char* why) {
        ModRoute r; r.source = src; r.target = tgt; r.depth = depth;
        out.routes.push_back(r); out.rationale += why; out.rationale += "; ";
        out.confidence = std::min(0.95, out.confidence + 0.2);
    };
    if (has(s, "bass") || has(s, "kick") || has(s, "pump")) add(ModSource::Bass, ModTarget::Size, 0.8, "bass drives size");
    if (has(s, "onset") || has(s, "flash") || has(s, "hit") || has(s, "strobe")) {
        ModRoute r; r.source = ModSource::Onset; r.target = ModTarget::Size; r.depth = 0.9;
        r.attack = 1.0; r.release = 0.25; r.onsetRetrigger = has(s, "restart") || has(s, "flash");
        out.routes.push_back(r); out.rationale += "onset flash envelope; ";
        out.confidence = std::min(0.95, out.confidence + 0.2);
    }
    if (has(s, "speed") || has(s, "faster") || has(s, "energy")) add(ModSource::Rms, ModTarget::SpeedHz, 0.6, "energy drives speed");
    if (has(s, "bright") || has(s, "high") || has(s, "hat")) add(ModSource::High, ModTarget::TrackHigh, 0.5, "highs lift track high");
    if (out.routes.empty()) add(ModSource::Rms, ModTarget::Size, 0.5, "default: level drives size");
    for (auto& r : out.routes)
        if (r.target == ModTarget::TrackHigh) r.trackIndex = draft_.tracks.empty() ? -1 : 0;
    out.routes.erase(std::remove_if(out.routes.begin(), out.routes.end(),
                     [&](const ModRoute& r) { std::string w; return !routeValid(r, draft_.tracks.size(), w); }),
                     out.routes.end());
    return out;
}
EffectEditor::RoutePreview EffectEditor::aiPreviewRoutes(const RouteSuggestion& s, const AudioFeatures& loud) const {
    EffectEditor copy = *this; // preview on a copy: no state mutated
    RoutePreview p;
    copy.processAudio(loud, 1.0 / 60.0);
    const auto before = copy.renderModulated();
    p.hashBefore = before.hash(); p.activeBefore = before.activeChannels();
    for (const auto& r : s.routes) { EditIntent e; e.kind = EditKind::AddModRoute; e.route = r; copy.edit(e); }
    copy.resetModulation(); copy.processAudio(loud, 1.0 / 60.0);
    const auto after = copy.renderModulated();
    p.hashAfter = after.hash(); p.activeAfter = after.activeChannels();
    return p;
}
EditResult EffectEditor::aiApplyRoutes(const RouteSuggestion& s) {
    // All-or-nothing: validate every route first, then one undo entry.
    for (const auto& r : s.routes) {
        std::string why;
        if (!routeValid(r, draft_.tracks.size(), why)) return {false, {{true, why}}};
    }
    pushUndo();
    for (const auto& r : s.routes) routes_.push_back(r);
    smoothed_.resize(routes_.size(), 0.0);
    dirty_ = true;
    return {true, {}};
}
std::string EffectEditor::aiExplain() const {
    std::ostringstream o;
    o << aiRead() << " | routes:";
    if (routes_.empty()) o << " none";
    for (const auto& r : routes_)
        o << " " << modSourceName(r.source) << "->" << modTargetName(r.target)
          << " depth=" << r.depth << (r.enabled ? "" : " (off)");
    o << " | modulation is non-destructive; apply is undoable; demo snapshot only";
    return o.str();
}

} // namespace lumen::fx2::editor

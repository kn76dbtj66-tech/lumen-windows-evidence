#pragma once
// Fixture Studio depth: builder sessions, materials, emitters/optics, LOD,
// animated preview, GLB import validation, local AI hooks. Demo mode only.
#include "lumen/fstudio/geometry.hpp"
#include "lumen/modules/fixture_studio.hpp"
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace lumen::fstudio {
using modules::BuilderMode;
using modules::ColorRgb;
using modules::EmitterDef;
using modules::FixtureDefinition;
using modules::GltfInfo;
using modules::MaterialDef;
using modules::PartRole;

// ---------- builder state machine ----------
enum class Step { Identity, Geometry, Materials, Emitters, Optics, Dmx, Review };
std::string stepName(Step s);
std::vector<Step> stepsForMode(BuilderMode m); // Quick: Identity,Review

struct Issue { bool error = true; Step step = Step::Review; std::string message; };

// Session: mode-gated steps, per-step validation, bounded undo/redo of
// definition snapshots, dirty tracking. Edits go through mutate() so every
// change is one undoable, labelled checkpoint (also the AI apply path).
class BuilderSession {
public:
    BuilderSession(FixtureDefinition def, BuilderMode mode);
    static std::optional<BuilderSession> fromTemplate(const std::string& templateId,
                                                      const std::string& manufacturer,
                                                      const std::string& model, BuilderMode mode);
    [[nodiscard]] const FixtureDefinition& definition() const { return def_; }
    [[nodiscard]] BuilderMode mode() const { return mode_; }
    [[nodiscard]] Step step() const { return steps_[index_]; }
    [[nodiscard]] const std::vector<Step>& steps() const { return steps_; }
    [[nodiscard]] double progress01() const; // valid steps / total steps
    [[nodiscard]] bool dirty() const { return dirty_; }
    void markSaved() { dirty_ = false; }
    // Quick locks everything except Identity; Guided locks Review edits;
    // Advanced edits all. Mode switch keeps data, clamps current step.
    [[nodiscard]] bool canEdit(Step s) const;
    void setMode(BuilderMode m);
    [[nodiscard]] std::vector<Issue> issuesFor(Step s) const;
    [[nodiscard]] std::vector<Issue> allIssues() const;
    [[nodiscard]] bool stepValid(Step s) const;
    bool canAdvance() const { return stepValid(step()) && index_ + 1 < steps_.size(); }
    bool advance();                 // only if current step valid
    bool back();
    bool jumpTo(Step s);            // Guided: visited-or-next only; Advanced/Quick: any in mode
    // Apply an edit as one undoable checkpoint. Rejected (returns false, no
    // state change) when the current step is not editable in this mode,
    // unless `force` (template/AI-proposal application, still undoable).
    bool mutate(const std::string& label, const std::function<void(FixtureDefinition&)>& fn,
                bool force = false);
    bool undo(); bool redo();
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redo_.empty(); }
    [[nodiscard]] std::string lastLabel() const { return lastLabel_; }
    // Finalize: definition iff no error issues anywhere.
    [[nodiscard]] std::optional<FixtureDefinition> finalize(std::vector<Issue>* issues = nullptr) const;
private:
    FixtureDefinition def_;
    BuilderMode mode_;
    std::vector<Step> steps_;
    std::size_t index_ = 0, furthest_ = 0;
    std::vector<FixtureDefinition> undo_, redo_;
    std::string lastLabel_;
    bool dirty_ = false;
    static constexpr std::size_t kMaxUndo = 100;
};

// ---------- material editor model ----------
enum class BlendMode { Opaque, AlphaBlend, Additive };
enum class CullSide { Back, Front, None };
struct TextureSlot { std::string path; double uvScale = 1, uvOffsetU = 0, uvOffsetV = 0, uvRotationDeg = 0; };
struct StudioMaterial {
    std::string name = "matte-black";
    ColorRgb baseColor{0.08, 0.08, 0.09};
    double roughness = 0.7, metalness = 0.2, opacity = 1.0;
    ColorRgb emissiveColor{0, 0, 0};
    double emissiveIntensity = 0;   // 0 = not emissive
    double clearcoat = 0, ior = 1.5, transmission = 0;
    BlendMode blend = BlendMode::Opaque;
    CullSide side = CullSide::Back;
    TextureSlot albedo, normal, roughnessMap, emissiveMap;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] bool transparent() const { return opacity < 0.999 || blend != BlendMode::Opaque; }
    [[nodiscard]] ColorRgb f0() const; // specular reflectance at normal incidence
    [[nodiscard]] MaterialDef toModule() const;
    static StudioMaterial fromModule(const MaterialDef& m);
};
std::vector<StudioMaterial> materialPresets(); // matte-black, lens-glass, metal-dark, white-diffuser, chrome, rubber, emissive-lens
class MaterialLibrary {
public:
    bool add(StudioMaterial m, std::string* error = nullptr);       // unique name
    bool rename(const std::string& from, const std::string& to, FixtureDefinition* def = nullptr,
                std::string* error = nullptr);                      // rewrites part refs
    bool remove(const std::string& name, const FixtureDefinition* def = nullptr,
                std::string* error = nullptr);                      // refuses if in use
    [[nodiscard]] const StudioMaterial* find(const std::string& name) const;
    [[nodiscard]] std::vector<std::string> unusedIn(const FixtureDefinition& def) const;
    [[nodiscard]] const std::vector<StudioMaterial>& all() const { return mats_; }
    void syncTo(FixtureDefinition& def) const; // write module-level materials
private:
    std::vector<StudioMaterial> mats_;
};

// ---------- emitters & optics ----------
struct OpticsResult {
    double beamRadiusM = 0, fieldRadiusM = 0; // at distance
    double illuminanceLux = 0;                // on-axis, inverse-square
    double peakCandela = 0;
};
double beamRadiusM(double angleDeg, double distanceM);
double candelaFromLumens(double lumens, double fieldAngleDeg); // uniform cone approx
double lumensFromCandela(double candela, double fieldAngleDeg);
OpticsResult opticsAt(const EmitterDef& e, double lumens, double distanceM);
double throwDistanceM(double lumens, double fieldAngleDeg, double targetLux);
double zoomBeamAngleDeg(const FixtureDefinition& d, double zoom01); // log interp min..max
ColorRgb kelvinToRgb(double kelvin); // 1000..12000 approx, clamped
std::vector<std::string> validateEmitterDeep(const EmitterDef& e);
// Array generators: pixel emitters on a part, ids px0..pxN, positions local.
std::vector<EmitterDef> emitterGrid(const std::string& partId, int cols, int rows,
                                    double spacingXM, double spacingYM, double beamDeg = 30);
std::vector<EmitterDef> emitterRing(const std::string& partId, int count, double radiusM,
                                    double beamDeg = 20);
std::vector<EmitterDef> emitterLine(const std::string& partId, int count, double spacingM,
                                    double beamDeg = 30);
// Nearest Lens-role part to an emitter's part (by world distance); "" if none.
std::string nearestLens(const FixtureDefinition& d, const EmitterDef& e);
struct OpticsSummary { int emitters = 0, pixels = 0; double minBeamDeg = 0, maxFieldDeg = 0; bool allLensed = false; };
OpticsSummary summarizeOptics(const FixtureDefinition& d);

// ---------- LOD ----------
struct LodLevel {
    double maxDistanceM = 10;     // use this level up to here
    int radialSegments = 24, rings = 16;
    double minPartFraction = 0;   // drop parts smaller than this fraction of fixture volume
    bool mergePixels = false;     // collapse pixel emitters to one in preview
};
std::vector<LodLevel> defaultLodChain(); // near/mid/far, ascending distance
std::size_t lodTriangleBudget(const FixtureDefinition& d, const LodLevel& lod);
int chooseLod(const std::vector<LodLevel>& chain, double distanceM,
              int current = -1, double hysteresisM = 1.0); // index, -1 empty
// Screen-space: projected height px for fixture height at distance.
double projectedHeightPx(double heightM, double distanceM, double fovDeg, double viewportPx);
int chooseLodByScreenSize(const std::vector<LodLevel>& chain, double projectedPx);
// Parts surviving a LOD (small accessories dropped at far levels).
std::vector<std::string> lodVisibleParts(const FixtureDefinition& d, const LodLevel& lod);

// ---------- animated preview (depth) ----------
enum class Interp { Linear, Smoothstep, Hermite };
enum class LoopMode { Once, Loop, PingPong };
double easeInOut(double t); double easeOut(double t); double easeIn(double t);
struct Keyframe { double timeSec = 0, value = 0; Interp interp = Interp::Smoothstep; };
struct Track {
    std::string channel; // pan/tilt/dimmer/zoom/focus/red/green/blue/white/strobe
    std::vector<Keyframe> keys; // kept sorted; same-time insert replaces
    void setKey(double timeSec, double value, Interp interp = Interp::Smoothstep);
    bool removeKey(double timeSec);
    bool moveKey(double fromSec, double toSec);
    [[nodiscard]] double evaluate(double timeSec, double fallback = 0) const;
};
struct AnimClip {
    std::string name;
    double durationSec = 4;
    LoopMode loop = LoopMode::Loop;
    std::vector<Track> tracks;
    Track& track(const std::string& channel); // get-or-create
    [[nodiscard]] double evaluate(const std::string& channel, double timeSec, double fallback = 0) const;
    [[nodiscard]] double wrapTime(double timeSec) const;
    [[nodiscard]] std::vector<std::string> validate() const;
    // Bake N evenly spaced samples of one channel (for graph/export).
    [[nodiscard]] std::vector<double> bake(const std::string& channel, int samples) const;
};
AnimClip blendClips(const AnimClip& a, const AnimClip& b, double weightB, int samplesPerTrack = 17);
// Apply a pose to a copy: pan -> Yoke rotation.y (clamped to panRange),
// tilt -> Head rotation.x (clamped), zoom -> emitter beam/field scaled,
// dimmer/color recorded in returned pose map only (no geometry change).
struct PoseResult { FixtureDefinition def; std::vector<std::pair<std::string, double>> channels; };
PoseResult applyPose(const FixtureDefinition& d, const AnimClip& clip, double timeSec);
AnimClip makeAnimClip(const std::string& name); // pan-sweep/tilt-nod/dimmer-pulse/zoom-breath/orbit-show

// ---------- GLB import validation / integration ----------
struct ImportOptions {
    double maxSizeM = 5.0, minSizeM = 0.01;
    bool autoScaleToHeightM = false; double targetHeightM = 0.6;
    std::string manufacturer = "Imported", model = "GLB Fixture";
};
struct ImportReport {
    bool ok = false;
    std::vector<std::string> errors, warnings;
    double detectedScale = 1;      // multiplier applied to node translations
    std::string unitGuess = "m";   // m/cm/mm from bbox magnitude
    FixtureDefinition proposal;    // parts/materials/emitter stub when ok
};
PartRole inferRoleFromName(const std::string& nodeName);
ImportReport importGlb(const std::vector<std::uint8_t>& bytes, const ImportOptions& opts = {});
ImportReport importGltfJson(const std::string& text, const ImportOptions& opts = {});
ImportReport validateGltfForFixture(const GltfInfo& info, const ImportOptions& opts = {});

// ---------- AI hooks (local, deterministic, no network) ----------
// Describe-fixture -> builder proposal. Keyword/number parsing over the
// template catalogue; every applied change is listed in `explanation`,
// confidence reflects matched signals, alternatives are other templates.
struct AiProposal {
    bool ok = false;
    double confidence = 0; // 0..1
    std::string templateId;
    FixtureDefinition definition;
    std::vector<std::string> explanation;
    std::vector<std::string> alternatives;
    std::string diffSummary; // vs empty/template baseline counts
};
AiProposal describeToProposal(const std::string& description);
// Apply as one undoable checkpoint; refuses invalid proposals.
bool applyProposal(BuilderSession& session, const AiProposal& p, std::string* error = nullptr);
// Improvement suggestions for an existing definition (read/suggest hook).
std::vector<std::string> suggestImprovements(const FixtureDefinition& d);

} // namespace lumen::fstudio

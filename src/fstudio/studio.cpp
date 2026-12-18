#include "lumen/fstudio/studio.hpp"
#include <algorithm>
#include <cmath>
#include <set>

namespace lumen::fstudio {
using modules::clamp01;
using modules::clampd;
using modules::deg2rad;
using modules::kPi;
using modules::toLower;

// ---------- builder ----------
std::string stepName(Step s) {
    switch (s) {
        case Step::Identity: return "identity";
        case Step::Geometry: return "geometry";
        case Step::Materials: return "materials";
        case Step::Emitters: return "emitters";
        case Step::Optics: return "optics";
        case Step::Dmx: return "dmx";
        case Step::Review: return "review";
    }
    return "?";
}
std::vector<Step> stepsForMode(BuilderMode m) {
    if (m == BuilderMode::Quick) return {Step::Identity, Step::Review};
    return {Step::Identity, Step::Geometry, Step::Materials, Step::Emitters,
            Step::Optics, Step::Dmx, Step::Review};
}
BuilderSession::BuilderSession(FixtureDefinition def, BuilderMode mode)
    : def_(std::move(def)), mode_(mode), steps_(stepsForMode(mode)) {
    def_.mode = mode;
}
std::optional<BuilderSession> BuilderSession::fromTemplate(const std::string& t,
                                                           const std::string& mfr,
                                                           const std::string& model, BuilderMode mode) {
    auto d = modules::FixtureBuilder::fromTemplate(t, mfr, model, mode);
    if (!d) return std::nullopt;
    return BuilderSession(*d, mode);
}
bool BuilderSession::canEdit(Step s) const {
    if (s == Step::Review) return false;
    if (mode_ == BuilderMode::Quick) return s == Step::Identity;
    return true; // Guided + Advanced edit all content steps
}
void BuilderSession::setMode(BuilderMode m) {
    Step cur = step();
    mode_ = m;
    def_.mode = m;
    steps_ = stepsForMode(m);
    index_ = 0;
    for (std::size_t i = 0; i < steps_.size(); ++i) if (steps_[i] == cur) index_ = i;
    furthest_ = std::max(furthest_, index_);
    if (furthest_ >= steps_.size()) furthest_ = steps_.size() - 1;
}
std::vector<Issue> BuilderSession::issuesFor(Step s) const {
    std::vector<Issue> out;
    auto err = [&](std::string m) { out.push_back({true, s, std::move(m)}); };
    auto warn = [&](std::string m) { out.push_back({false, s, std::move(m)}); };
    const auto& d = def_;
    switch (s) {
    case Step::Identity:
        if (d.manufacturer.empty()) err("manufacturer required");
        if (d.model.empty()) err("model required");
        if (d.category.empty()) warn("category empty (beam/spot/wash/...)");
        if (d.weightKg < 0 || d.powerW < 0) err("negative weight/power");
        if (d.weightKg == 0) warn("weight not set");
        if (d.powerW == 0) warn("power not set");
        break;
    case Step::Geometry: {
        if (d.parts.empty()) err("no geometry parts");
        auto hr = resolveWorld(d.parts);
        for (auto& e : hr.errors) err(e);
        for (auto& p : d.parts) {
            auto pp = paramsForPart(p);
            for (auto& e : pp.validate()) err("part " + p.id + ": " + e);
            if (p.primitive == PrimitiveKind::CustomMesh && p.meshRef.empty())
                err("part " + p.id + " CustomMesh without meshRef");
        }
        Aabb b = worldBounds(d.parts);
        if (b.valid) {
            Vec3 sz = b.size();
            if (std::max({sz.x, sz.y, sz.z}) > 5) warn("fixture larger than 5 m (unit error?)");
            if (std::max({sz.x, sz.y, sz.z}) < 0.01) warn("fixture smaller than 1 cm (unit error?)");
        }
        break;
    }
    case Step::Materials: {
        if (d.materials.empty()) err("no materials");
        std::set<std::string> names;
        for (auto& m : d.materials) {
            if (!names.insert(m.name).second) err("duplicate material: " + m.name);
            if (m.roughness < 0 || m.roughness > 1) err("material " + m.name + " roughness outside 0..1");
            if (m.metalness < 0 || m.metalness > 1) err("material " + m.name + " metalness outside 0..1");
            if (m.opacity < 0 || m.opacity > 1) err("material " + m.name + " opacity outside 0..1");
        }
        for (auto& p : d.parts)
            if (!p.material.empty() && !names.count(p.material))
                err("part " + p.id + " unknown material " + p.material);
        break;
    }
    case Step::Emitters: {
        if (d.emitters.empty()) warn("no emitters (hazer/accessory only?)");
        std::set<std::string> ids; std::set<int> pixels;
        for (auto& e : d.emitters) {
            if (!ids.insert(e.id).second) err("duplicate emitter id: " + e.id);
            if (!d.part(e.partId)) err("emitter " + e.id + " part missing");
            for (auto& m : validateEmitterDeep(e)) err(m);
            if (e.pixelIndex >= 0 && !pixels.insert(e.pixelIndex).second)
                err("duplicate pixelIndex " + std::to_string(e.pixelIndex));
            if (e.lensPartId.empty() && e.pixelIndex < 0) warn("emitter " + e.id + " has no lens");
        }
        break;
    }
    case Step::Optics:
        if (d.zoomMinDeg <= 0 || d.zoomMaxDeg < d.zoomMinDeg || d.zoomMaxDeg > 180)
            err("zoom range invalid");
        if (d.panRangeDeg < 0 || d.panRangeDeg > 720) err("pan range outside 0..720");
        if (d.tiltRangeDeg < 0 || d.tiltRangeDeg > 360) err("tilt range outside 0..360");
        for (auto& e : d.emitters)
            if (e.beamAngleDeg < d.zoomMinDeg - 1e-9 || e.beamAngleDeg > d.zoomMaxDeg + 1e-9)
                warn("emitter " + e.id + " beam outside zoom range");
        break;
    case Step::Dmx: {
        if (d.dmxAttributes.empty()) err("no DMX attributes");
        std::set<std::string> names;
        bool hasDimmer = false;
        for (auto& a : d.dmxAttributes) {
            if (!names.insert(toLower(a.name)).second) err("duplicate DMX attribute: " + a.name);
            if (a.bits != 8 && a.bits != 16 && a.bits != 24 && a.bits != 32)
                err("DMX attribute " + a.name + " bits must be 8/16/24/32");
            if (a.rangeMax < a.rangeMin) err("DMX attribute " + a.name + " range inverted");
            if (a.defaultValue < 0 || a.defaultValue > 1) err("DMX attribute " + a.name + " default outside 0..1");
            if (toLower(a.name).find("dimmer") != std::string::npos) hasDimmer = true;
        }
        if (d.dmxFootprintChannels() > 512) err("DMX footprint exceeds one universe");
        if (!hasDimmer && !d.emitters.empty()) warn("no Dimmer attribute");
        break;
    }
    case Step::Review:
        for (auto& e : d.validate()) err(e);
        break;
    }
    return out;
}
std::vector<Issue> BuilderSession::allIssues() const {
    std::vector<Issue> out;
    std::set<std::string> seen;
    for (Step s : stepsForMode(BuilderMode::Advanced))
        for (auto& i : issuesFor(s))
            if (seen.insert(i.message).second) out.push_back(i);
    return out;
}
bool BuilderSession::stepValid(Step s) const {
    for (auto& i : issuesFor(s)) if (i.error) return false;
    return true;
}
double BuilderSession::progress01() const {
    if (steps_.empty()) return 1;
    int ok = 0;
    for (Step s : steps_) if (stepValid(s)) ++ok;
    return (double)ok / steps_.size();
}
bool BuilderSession::advance() {
    if (!canAdvance()) return false;
    ++index_;
    furthest_ = std::max(furthest_, index_);
    return true;
}
bool BuilderSession::back() {
    if (index_ == 0) return false;
    --index_;
    return true;
}
bool BuilderSession::jumpTo(Step s) {
    for (std::size_t i = 0; i < steps_.size(); ++i) {
        if (steps_[i] != s) continue;
        if (mode_ == BuilderMode::Guided && i > furthest_ + 1) return false;
        if (mode_ == BuilderMode::Guided && i > furthest_) {
            // jumping one ahead requires all previous steps valid
            for (std::size_t j = 0; j < i; ++j) if (!stepValid(steps_[j])) return false;
        }
        index_ = i;
        furthest_ = std::max(furthest_, i);
        return true;
    }
    return false;
}
bool BuilderSession::mutate(const std::string& label,
                            const std::function<void(FixtureDefinition&)>& fn, bool force) {
    if (!force && !canEdit(step())) return false;
    undo_.push_back(def_);
    if (undo_.size() > kMaxUndo) undo_.erase(undo_.begin());
    redo_.clear();
    fn(def_);
    lastLabel_ = label;
    dirty_ = true;
    return true;
}
bool BuilderSession::undo() {
    if (undo_.empty()) return false;
    redo_.push_back(def_);
    def_ = undo_.back(); undo_.pop_back();
    dirty_ = true;
    return true;
}
bool BuilderSession::redo() {
    if (redo_.empty()) return false;
    undo_.push_back(def_);
    def_ = redo_.back(); redo_.pop_back();
    dirty_ = true;
    return true;
}
std::optional<FixtureDefinition> BuilderSession::finalize(std::vector<Issue>* issues) const {
    auto all = allIssues();
    if (issues) *issues = all;
    for (auto& i : all) if (i.error) return std::nullopt;
    return def_;
}

// ---------- materials ----------
std::vector<std::string> StudioMaterial::validate() const {
    std::vector<std::string> e;
    if (name.empty()) e.push_back("material name empty");
    auto range = [&](double v, const char* what) {
        if (v < 0 || v > 1) e.push_back(std::string(what) + " outside 0..1");
    };
    range(roughness, "roughness"); range(metalness, "metalness"); range(opacity, "opacity");
    range(clearcoat, "clearcoat"); range(transmission, "transmission");
    if (ior < 1 || ior > 2.5) e.push_back("ior outside 1..2.5");
    if (emissiveIntensity < 0) e.push_back("negative emissiveIntensity");
    for (auto* slot : {&albedo, &normal, &roughnessMap, &emissiveMap})
        if (slot->uvScale <= 0) e.push_back("texture uvScale must be > 0");
    return e;
}
ColorRgb StudioMaterial::f0() const {
    double dielectric = std::pow((ior - 1) / (ior + 1), 2);
    ColorRgb d{dielectric, dielectric, dielectric};
    return {d.r + (baseColor.r - d.r) * metalness,
            d.g + (baseColor.g - d.g) * metalness,
            d.b + (baseColor.b - d.b) * metalness};
}
MaterialDef StudioMaterial::toModule() const {
    MaterialDef m;
    m.name = name; m.baseColor = baseColor; m.roughness = roughness;
    m.metalness = metalness; m.opacity = opacity;
    m.emissive = emissiveIntensity > 0;
    return m;
}
StudioMaterial StudioMaterial::fromModule(const MaterialDef& m) {
    StudioMaterial s;
    s.name = m.name; s.baseColor = m.baseColor; s.roughness = m.roughness;
    s.metalness = m.metalness; s.opacity = m.opacity;
    if (m.emissive) { s.emissiveColor = m.baseColor; s.emissiveIntensity = 1; }
    if (m.opacity < 0.999) s.blend = BlendMode::AlphaBlend;
    return s;
}
std::vector<StudioMaterial> materialPresets() {
    std::vector<StudioMaterial> out;
    auto mk = [&](std::string name, ColorRgb c, double rough, double metal, double op = 1) {
        StudioMaterial m; m.name = std::move(name); m.baseColor = c;
        m.roughness = rough; m.metalness = metal; m.opacity = op;
        if (op < 1) m.blend = BlendMode::AlphaBlend;
        out.push_back(m);
        return &out.back();
    };
    mk("matte-black", {0.08, 0.08, 0.09}, 0.7, 0.2);
    auto* lens = mk("lens-glass", {0.6, 0.8, 1.0}, 0.1, 0.0, 0.35);
    lens->transmission = 0.9; lens->ior = 1.52;
    mk("metal-dark", {0.15, 0.15, 0.17}, 0.4, 0.8);
    mk("white-diffuser", {0.95, 0.95, 0.95}, 0.9, 0.0, 0.85);
    mk("chrome", {0.9, 0.9, 0.92}, 0.05, 1.0);
    mk("rubber", {0.03, 0.03, 0.03}, 0.95, 0.0);
    auto* em = mk("emissive-lens", {1, 0.95, 0.85}, 0.3, 0.0, 0.9);
    em->emissiveColor = {1, 0.95, 0.85}; em->emissiveIntensity = 2;
    return out;
}
bool MaterialLibrary::add(StudioMaterial m, std::string* error) {
    if (find(m.name)) { if (error) *error = "duplicate material: " + m.name; return false; }
    auto errs = m.validate();
    if (!errs.empty()) { if (error) *error = errs.front(); return false; }
    mats_.push_back(std::move(m));
    return true;
}
const StudioMaterial* MaterialLibrary::find(const std::string& name) const {
    for (auto& m : mats_) if (m.name == name) return &m;
    return nullptr;
}
bool MaterialLibrary::rename(const std::string& from, const std::string& to,
                             FixtureDefinition* def, std::string* error) {
    if (to.empty() || find(to)) { if (error) *error = "target name empty/taken"; return false; }
    for (auto& m : mats_) if (m.name == from) {
        m.name = to;
        if (def) for (auto& p : def->parts) if (p.material == from) p.material = to;
        return true;
    }
    if (error) *error = "material missing: " + from;
    return false;
}
bool MaterialLibrary::remove(const std::string& name, const FixtureDefinition* def,
                             std::string* error) {
    if (def) for (auto& p : def->parts)
        if (p.material == name) {
            if (error) *error = "material in use by part " + p.id;
            return false;
        }
    auto it = std::remove_if(mats_.begin(), mats_.end(),
                             [&](const StudioMaterial& m) { return m.name == name; });
    if (it == mats_.end()) { if (error) *error = "material missing: " + name; return false; }
    mats_.erase(it, mats_.end());
    return true;
}
std::vector<std::string> MaterialLibrary::unusedIn(const FixtureDefinition& def) const {
    std::set<std::string> used;
    for (auto& p : def.parts) used.insert(p.material);
    std::vector<std::string> out;
    for (auto& m : mats_) if (!used.count(m.name)) out.push_back(m.name);
    return out;
}
void MaterialLibrary::syncTo(FixtureDefinition& def) const {
    def.materials.clear();
    for (auto& m : mats_) def.materials.push_back(m.toModule());
}

// ---------- optics ----------
double beamRadiusM(double angleDeg, double distanceM) {
    return std::tan(deg2rad(clampd(angleDeg, 0, 179) / 2)) * std::max(0.0, distanceM);
}
double candelaFromLumens(double lumens, double fieldAngleDeg) {
    double half = deg2rad(clampd(fieldAngleDeg, 0.1, 180) / 2);
    double solid = 2 * kPi * (1 - std::cos(half)); // steradians
    return solid > 1e-12 ? lumens / solid : 0;
}
double lumensFromCandela(double candela, double fieldAngleDeg) {
    double half = deg2rad(clampd(fieldAngleDeg, 0.1, 180) / 2);
    return candela * 2 * kPi * (1 - std::cos(half));
}
OpticsResult opticsAt(const EmitterDef& e, double lumens, double distanceM) {
    OpticsResult r;
    r.beamRadiusM = beamRadiusM(e.beamAngleDeg, distanceM);
    r.fieldRadiusM = beamRadiusM(e.fieldAngleDeg, distanceM);
    r.peakCandela = candelaFromLumens(lumens, e.fieldAngleDeg);
    r.illuminanceLux = distanceM > 0 ? r.peakCandela / (distanceM * distanceM) : 0;
    return r;
}
double throwDistanceM(double lumens, double fieldAngleDeg, double targetLux) {
    if (targetLux <= 0) return 0;
    return std::sqrt(candelaFromLumens(lumens, fieldAngleDeg) / targetLux);
}
double zoomBeamAngleDeg(const FixtureDefinition& d, double zoom01) {
    double lo = std::max(0.1, d.zoomMinDeg), hi = std::max(lo, d.zoomMaxDeg);
    return std::exp(modules::lerp(std::log(lo), std::log(hi), clamp01(zoom01)));
}
ColorRgb kelvinToRgb(double kelvin) {
    double t = clampd(kelvin, 1000, 12000) / 100;
    double r = t <= 66 ? 255 : 329.698727446 * std::pow(t - 60, -0.1332047592);
    double g = t <= 66 ? 99.4708025861 * std::log(t) - 161.1195681661
                       : 288.1221695283 * std::pow(t - 60, -0.0755148492);
    double b = t >= 66 ? 255 : (t <= 19 ? 0 : 138.5177312231 * std::log(t - 10) - 305.0447927307);
    return ColorRgb{r / 255, g / 255, b / 255}.clamped();
}
std::vector<std::string> validateEmitterDeep(const EmitterDef& e) {
    std::vector<std::string> errs;
    if (e.id.empty()) errs.push_back("emitter id empty");
    if (e.beamAngleDeg <= 0 || e.beamAngleDeg > 180) errs.push_back("emitter " + e.id + " beam angle outside (0,180]");
    if (e.fieldAngleDeg < e.beamAngleDeg || e.fieldAngleDeg > 180)
        errs.push_back("emitter " + e.id + " field angle < beam or > 180");
    if (e.colorTempK < 1000 || e.colorTempK > 12000)
        errs.push_back("emitter " + e.id + " colorTempK outside 1000..12000");
    double dl = e.direction.length();
    if (dl < 1e-9) errs.push_back("emitter " + e.id + " direction zero");
    else if (std::abs(dl - 1) > 0.01) errs.push_back("emitter " + e.id + " direction not normalized");
    if (e.pixelIndex < -1) errs.push_back("emitter " + e.id + " pixelIndex < -1");
    return errs;
}
namespace {
EmitterDef pixelEmitter(const std::string& partId, int idx, Vec3 pos, double beamDeg) {
    EmitterDef e;
    e.id = "px" + std::to_string(idx);
    e.partId = partId;
    e.localPosition = pos;
    e.pixelIndex = idx;
    e.beamAngleDeg = beamDeg;
    e.fieldAngleDeg = std::min(180.0, beamDeg * 2);
    return e;
}
} // namespace
std::vector<EmitterDef> emitterGrid(const std::string& partId, int cols, int rows,
                                    double sx, double sy, double beamDeg) {
    std::vector<EmitterDef> out;
    cols = std::clamp(cols, 1, 128); rows = std::clamp(rows, 1, 128);
    int idx = 0;
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c)
            out.push_back(pixelEmitter(partId, idx++,
                {(c - (cols - 1) / 2.0) * sx, ((rows - 1) / 2.0 - r) * sy, 0}, beamDeg));
    return out;
}
std::vector<EmitterDef> emitterRing(const std::string& partId, int count, double radiusM,
                                    double beamDeg) {
    std::vector<EmitterDef> out;
    count = std::clamp(count, 1, 512);
    for (int i = 0; i < count; ++i) {
        double a = 2 * kPi * i / count;
        out.push_back(pixelEmitter(partId, i,
            {radiusM * std::sin(a), radiusM * std::cos(a), 0}, beamDeg));
    }
    return out;
}
std::vector<EmitterDef> emitterLine(const std::string& partId, int count, double spacingM,
                                    double beamDeg) {
    std::vector<EmitterDef> out;
    count = std::clamp(count, 1, 512);
    for (int i = 0; i < count; ++i)
        out.push_back(pixelEmitter(partId, i, {(i - (count - 1) / 2.0) * spacingM, 0, 0}, beamDeg));
    return out;
}
std::string nearestLens(const FixtureDefinition& d, const EmitterDef& e) {
    auto from = worldMatrix(d.parts, e.partId);
    if (!from) return "";
    Vec3 origin = from->point(e.localPosition);
    std::string best; double bestDist = 1e30;
    for (auto& p : d.parts) {
        if (p.role != PartRole::Lens) continue;
        auto w = worldMatrix(d.parts, p.id);
        if (!w) continue;
        double dist = (w->point({}) - origin).length();
        if (dist < bestDist) { bestDist = dist; best = p.id; }
    }
    return best;
}
OpticsSummary summarizeOptics(const FixtureDefinition& d) {
    OpticsSummary s;
    s.emitters = (int)d.emitters.size();
    s.allLensed = !d.emitters.empty();
    bool first = true;
    for (auto& e : d.emitters) {
        if (e.pixelIndex >= 0) ++s.pixels;
        if (e.lensPartId.empty()) s.allLensed = false;
        if (first) { s.minBeamDeg = e.beamAngleDeg; first = false; }
        s.minBeamDeg = std::min(s.minBeamDeg, e.beamAngleDeg);
        s.maxFieldDeg = std::max(s.maxFieldDeg, e.fieldAngleDeg);
    }
    return s;
}

// ---------- LOD ----------
std::vector<LodLevel> defaultLodChain() {
    return {{8, 32, 24, 0.0, false}, {25, 16, 12, 0.001, false}, {1e9, 8, 6, 0.01, true}};
}
std::size_t lodTriangleBudget(const FixtureDefinition& d, const LodLevel& lod) {
    auto visible = lodVisibleParts(d, lod);
    std::set<std::string> vis(visible.begin(), visible.end());
    std::size_t total = 0;
    for (auto& p : d.parts)
        if (vis.count(p.id))
            total += estimateTriangles(paramsForPart(p, lod.radialSegments, lod.rings));
    return total;
}
int chooseLod(const std::vector<LodLevel>& chain, double distanceM, int current,
              double hysteresisM) {
    if (chain.empty()) return -1;
    int want = (int)chain.size() - 1;
    for (std::size_t i = 0; i < chain.size(); ++i)
        if (distanceM <= chain[i].maxDistanceM) { want = (int)i; break; }
    if (current >= 0 && current < (int)chain.size() && want != current) {
        // stay unless clearly past the boundary (anti-flicker)
        double boundary = want > current ? chain[current].maxDistanceM
                                         : chain[want].maxDistanceM;
        if (std::abs(distanceM - boundary) < hysteresisM) return current;
    }
    return want;
}
double projectedHeightPx(double heightM, double distanceM, double fovDeg, double viewportPx) {
    if (distanceM <= 0 || fovDeg <= 0) return viewportPx;
    double visibleH = 2 * distanceM * std::tan(deg2rad(fovDeg) / 2);
    return visibleH > 0 ? heightM / visibleH * viewportPx : 0;
}
int chooseLodByScreenSize(const std::vector<LodLevel>& chain, double projectedPx) {
    if (chain.empty()) return -1;
    if (projectedPx >= 300) return 0;
    if (projectedPx >= 80) return std::min(1, (int)chain.size() - 1);
    return (int)chain.size() - 1;
}
std::vector<std::string> lodVisibleParts(const FixtureDefinition& d, const LodLevel& lod) {
    std::vector<std::string> out;
    Aabb whole = worldBounds(d.parts);
    double wholeVol = whole.valid ? std::max(1e-12, whole.size().x * whole.size().y * whole.size().z) : 1;
    for (auto& p : d.parts) {
        if (lod.minPartFraction > 0 && p.role == PartRole::Accessory) {
            Vec3 sz = p.sizeM;
            double vol = std::abs(sz.x * sz.y * sz.z);
            if (vol / wholeVol < lod.minPartFraction) continue;
        }
        out.push_back(p.id);
    }
    return out;
}

} // namespace lumen::fstudio

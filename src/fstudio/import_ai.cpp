#include "lumen/fstudio/studio.hpp"
#include <algorithm>
#include <cmath>
#include <regex>
#include <map>
#include <set>

namespace lumen::fstudio {
using modules::clampd;
using modules::containsCi;
using modules::toLower;

// ---------- GLB import ----------
PartRole inferRoleFromName(const std::string& nodeName) {
    std::string n = toLower(nodeName);
    auto has = [&](const char* s) { return n.find(s) != std::string::npos; };
    if (has("lens") || has("glass") || has("optic")) return PartRole::Lens;
    if (has("yoke") || has("arm") || has("fork")) return PartRole::Yoke;
    if (has("head")) return PartRole::Head;
    if (has("base") || has("foot") || has("stand")) return PartRole::Base;
    if (has("emitter") || has("led") || has("lamp") || has("bulb")) return PartRole::Emitter;
    if (has("body") || has("housing") || has("chassis")) return PartRole::Body;
    if (has("handle") || has("knob") || has("bracket") || has("clamp")) return PartRole::Accessory;
    return PartRole::Generic;
}
namespace {
std::string slug(const std::string& s, const std::string& fallback) {
    std::string out;
    for (char c : toLower(s)) {
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) out += c;
        else if (!out.empty() && out.back() != '-') out += '-';
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out.empty() ? fallback : out;
}
} // namespace

ImportReport validateGltfForFixture(const GltfInfo& info, const ImportOptions& opts) {
    ImportReport rep;
    for (auto& w : info.warnings) rep.warnings.push_back(w);
    if (!info.ok) {
        rep.errors.push_back(info.error.empty() ? "glTF parse failed" : info.error);
        return rep;
    }
    if (!info.assetVersion.empty() && info.assetVersion.rfind("2", 0) != 0)
        rep.warnings.push_back("glTF asset version " + info.assetVersion + " (expected 2.x)");
    if (info.nodes.empty()) rep.errors.push_back("no nodes in glTF");
    if (info.meshes.empty()) rep.errors.push_back("no meshes in glTF");
    if (info.accessorCount == 0) rep.warnings.push_back("no accessors (geometry may be external)");
    if (!rep.errors.empty()) return rep;

    // Unit guess from bbox magnitude: fixtures are ~0.05..2 m.
    double scale = 1;
    std::string unit = "m";
    if (info.bbox.valid) {
        Vec3 sz = info.bbox.size();
        double biggest = std::max({sz.x, sz.y, sz.z});
        if (biggest > 50) { scale = 0.001; unit = "mm"; }
        else if (biggest > 5) { scale = 0.01; unit = "cm"; }
        else if (biggest > 0 && biggest < opts.minSizeM) {
            rep.warnings.push_back("bbox smaller than minSizeM; possible unit/scale issue");
        }
        if (opts.autoScaleToHeightM && sz.y > 0) {
            scale = opts.targetHeightM / sz.y;
            unit = "auto-height";
        }
        double scaledBig = biggest * scale;
        if (scaledBig > opts.maxSizeM)
            rep.warnings.push_back("scaled fixture larger than maxSizeM (" +
                                   std::to_string(scaledBig) + " m)");
        if (sz.x == 0 || sz.y == 0 || sz.z == 0)
            rep.warnings.push_back("bbox has a zero dimension (flat/degenerate geometry?)");
    } else {
        rep.warnings.push_back("no POSITION bbox in glTF; size unknown");
    }
    rep.detectedScale = scale;
    rep.unitGuess = unit;

    FixtureDefinition d;
    d.manufacturer = opts.manufacturer;
    d.model = opts.model;
    d.id = slug(opts.manufacturer + "-" + opts.model, "imported-glb");
    d.category = "imported";
    d.mode = BuilderMode::Advanced;
    d.templateId = "glb-import";

    // Materials (dedupe names)
    std::set<std::string> matNames;
    for (std::size_t i = 0; i < info.materials.size(); ++i) {
        auto& gm = info.materials[i];
        MaterialDef m;
        m.name = slug(gm.name, "material-" + std::to_string(i));
        std::string base = m.name;
        int k = 2;
        while (!matNames.insert(m.name).second) m.name = base + "-" + std::to_string(k++);
        m.baseColor = gm.baseColor;
        m.opacity = clampd(gm.opacity, 0, 1);
        d.materials.push_back(m);
    }
    if (d.materials.empty()) d.materials.push_back(MaterialDef{});

    // Parts from nodes carrying meshes (hierarchy flattened to roots when the
    // glTF parent carries no mesh; role inferred from node name).
    std::map<int, std::string> nodePartId;
    std::set<std::string> usedIds;
    for (std::size_t i = 0; i < info.nodes.size(); ++i) {
        const auto& node = info.nodes[i];
        if (node.mesh < 0) continue;
        GeometryPart p;
        std::string base = slug(node.name, "part-" + std::to_string(i));
        p.id = base;
        int k = 2;
        while (!usedIds.insert(p.id).second) p.id = base + "-" + std::to_string(k++);
        nodePartId[(int)i] = p.id;
        p.role = inferRoleFromName(node.name);
        p.primitive = PrimitiveKind::CustomMesh;
        p.meshRef = node.name.empty() ? ("mesh-" + std::to_string(node.mesh)) : node.name;
        p.transform.position = node.translation * scale;
        p.transform.scale = node.scale;
        // Size estimate: share of bbox (per-node bounds not in GltfInfo)
        if (info.bbox.valid) {
            Vec3 sz = info.bbox.size() * scale;
            double share = 1.0 / std::max<std::size_t>(1, info.meshes.size());
            p.sizeM = {std::max(0.01, sz.x * share), std::max(0.01, sz.y * share),
                       std::max(0.01, sz.z * share)};
        } else p.sizeM = {0.3, 0.3, 0.3};
        if (node.mesh < (int)info.meshes.size() &&
            !info.meshes[node.mesh].materialIndices.empty()) {
            int mi = info.meshes[node.mesh].materialIndices.front();
            if (mi >= 0 && mi < (int)d.materials.size()) p.material = d.materials[mi].name;
        }
        if (p.material.empty()) p.material = d.materials.front().name;
        d.parts.push_back(p);
    }
    if (d.parts.empty()) {
        rep.errors.push_back("no mesh-bearing nodes to convert to parts");
        return rep;
    }
    // Parent links where both parent and child became parts.
    for (std::size_t i = 0; i < info.nodes.size(); ++i) {
        auto self = nodePartId.find((int)i);
        if (self == nodePartId.end()) continue;
        for (int child : info.nodes[i].children) {
            auto c = nodePartId.find(child);
            if (c == nodePartId.end()) continue;
            for (auto& p : d.parts) if (p.id == c->second) p.parentId = self->second;
        }
    }
    // Emitter stub on head/body/first part, lens = first Lens part.
    EmitterDef e;
    e.id = "main";
    e.partId = d.parts.front().id;
    for (auto& p : d.parts) if (p.role == PartRole::Head || p.role == PartRole::Body) { e.partId = p.id; break; }
    for (auto& p : d.parts) if (p.role == PartRole::Lens) { e.lensPartId = p.id; break; }
    if (e.lensPartId.empty())
        rep.warnings.push_back("no lens-like node found; emitter has no lens association");
    d.emitters.push_back(e);
    modules::DmxAttributeDef dim; dim.name = "Dimmer";
    d.dmxAttributes.push_back(dim);
    rep.warnings.push_back("DMX map is a stub (Dimmer only); complete it in the builder");

    for (auto& err : d.validate()) rep.errors.push_back(err);
    rep.proposal = d;
    rep.ok = rep.errors.empty();
    return rep;
}
ImportReport importGlb(const std::vector<std::uint8_t>& bytes, const ImportOptions& opts) {
    return validateGltfForFixture(modules::parseGlb(bytes), opts);
}
ImportReport importGltfJson(const std::string& text, const ImportOptions& opts) {
    return validateGltfForFixture(modules::parseGltfJson(text), opts);
}

// ---------- AI hooks ----------
namespace {
bool hasAny(const std::string& text, std::initializer_list<const char*> words) {
    for (auto* w : words) if (containsCi(text, w)) return true;
    return false;
}
std::optional<double> numberNear(const std::string& text, const std::string& pattern) {
    static std::map<std::string, std::regex> cache; // compile once (perf)
    auto it = cache.find(pattern);
    if (it == cache.end())
        it = cache.emplace(pattern, std::regex(pattern, std::regex::icase)).first;
    const std::regex& re = it->second;
    std::smatch m;
    if (std::regex_search(text, m, re) && m.size() > 1) {
        try { return std::stod(m[1].str()); } catch (...) { return std::nullopt; }
    }
    return std::nullopt;
}
} // namespace

AiProposal describeToProposal(const std::string& description) {
    AiProposal p;
    std::string text = toLower(description);
    struct Cand { std::string templ; double score; std::string why; };
    std::vector<Cand> cands;
    auto add = [&](std::string t, double s, std::string why) { cands.push_back({t, s, why}); };
    bool moving = hasAny(text, {"moving head", "moving-head", "testa mobile", "lyre", "moving"});
    if (hasAny(text, {"beam"})) add("moving-head-beam", moving ? 0.95 : 0.7, "'beam' keyword");
    if (hasAny(text, {"spot", "profile spot"}) && moving) add("moving-head-spot", 0.9, "moving + spot");
    if (hasAny(text, {"wash"}) && moving) add("moving-head-wash", 0.9, "moving + wash");
    if (moving && cands.empty()) add("moving-head-spot", 0.6, "moving head, type unspecified");
    if (hasAny(text, {"par", "parcan", "uplight"})) add("led-par", 0.85, "'par' keyword");
    if (hasAny(text, {"bar", "batten", "strip", "barra"})) add("led-bar", 0.85, "bar/batten keyword");
    if (hasAny(text, {"matrix", "panel", "pannello"})) add("matrix-panel", 0.85, "matrix/panel keyword");
    if (hasAny(text, {"fresnel"})) add("fresnel", 0.9, "'fresnel' keyword");
    if (hasAny(text, {"profile", "ellipsoidal", "leko", "sagomatore"}) && !moving)
        add("profile", 0.85, "profile keyword");
    if (hasAny(text, {"blinder", "audience"})) add("blinder", 0.85, "blinder keyword");
    if (hasAny(text, {"strobe", "strobo"})) add("strobe", 0.9, "strobe keyword");
    if (hasAny(text, {"hazer", "haze", "fog", "fumo"})) add("hazer", 0.9, "hazer keyword");
    if (hasAny(text, {"wash"}) && !moving) add("led-par", 0.55, "static wash -> led-par");
    if (cands.empty()) {
        p.explanation.push_back("no fixture-type keyword recognized");
        p.alternatives = modules::FixtureBuilder::templateIds();
        return p;
    }
    std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) { return a.score > b.score; });
    p.templateId = cands.front().templ;
    p.confidence = cands.front().score;
    p.explanation.push_back("template " + p.templateId + ": " + cands.front().why);
    for (std::size_t i = 1; i < cands.size() && p.alternatives.size() < 3; ++i)
        if (cands[i].templ != p.templateId) p.alternatives.push_back(cands[i].templ);

    auto def = modules::FixtureBuilder::fromTemplate(p.templateId, "AI Proposal", "Described Fixture",
                                                     BuilderMode::Guided);
    if (!def) return p;
    FixtureDefinition d = *def;
    double signals = 1, matched = 1;
    auto note = [&](bool cond, const std::string& msg) {
        ++signals;
        if (cond) { ++matched; p.explanation.push_back(msg); }
    };
    if (auto w = numberNear(text, R"((\d+(?:\.\d+)?)\s*w(?:att)?\b)")) {
        d.powerW = *w; note(true, "power " + std::to_string((int)*w) + " W parsed");
    }
    if (auto kg = numberNear(text, R"((\d+(?:\.\d+)?)\s*kg\b)")) {
        d.weightKg = *kg; note(true, "weight parsed");
    }
    if (auto beam = numberNear(text, R"((\d+(?:\.\d+)?)\s*(?:°|deg|degree|gradi))")) {
        for (auto& e : d.emitters) {
            e.beamAngleDeg = clampd(*beam, 0.5, 120);
            e.fieldAngleDeg = std::min(180.0, e.beamAngleDeg * 1.6);
        }
        d.zoomMinDeg = std::min(d.zoomMinDeg, *beam);
        d.zoomMaxDeg = std::max(d.zoomMaxDeg, *beam);
        note(true, "beam angle parsed");
    }
    if (auto pan = numberNear(text, R"(pan\D{0,12}(\d+(?:\.\d+)?))")) {
        d.panRangeDeg = clampd(*pan, 0, 720); note(true, "pan range parsed");
    }
    if (auto tilt = numberNear(text, R"(tilt\D{0,12}(\d+(?:\.\d+)?))")) {
        d.tiltRangeDeg = clampd(*tilt, 0, 360); note(true, "tilt range parsed");
    }
    if (auto px = numberNear(text, R"((\d+)\s*(?:pixel|px|led))")) {
        int n = std::clamp((int)*px, 1, 256);
        bool pixelTempl = p.templateId == "led-bar" || p.templateId == "matrix-panel";
        if (pixelTempl && !d.parts.empty()) {
            d.emitters = (p.templateId == "matrix-panel")
                ? emitterGrid(d.parts.front().id, (int)std::ceil(std::sqrt(n)),
                              (int)std::ceil(n / std::ceil(std::sqrt(n))), 0.08, 0.08)
                : emitterLine(d.parts.front().id, n, 0.08);
            // rebuild pixel DMX
            d.dmxAttributes.erase(std::remove_if(d.dmxAttributes.begin(), d.dmxAttributes.end(),
                [](const modules::DmxAttributeDef& a) { return a.name.rfind("Pixel", 0) == 0; }),
                d.dmxAttributes.end());
            for (auto& e : d.emitters)
                for (const char* ch : {"_R", "_G", "_B"}) {
                    modules::DmxAttributeDef a;
                    a.name = "Pixel" + std::to_string(e.pixelIndex) + ch;
                    d.dmxAttributes.push_back(a);
                }
            note(true, std::to_string(n) + " pixels generated");
        } else note(false, "pixel count ignored for non-pixel template");
    }
    if (hasAny(text, {"rgbw", "rgb+w"})) {
        bool hasW = false;
        for (auto& a : d.dmxAttributes) if (a.name == "ColorRGB_W") hasW = true;
        if (!hasW) { modules::DmxAttributeDef a; a.name = "ColorRGB_W"; d.dmxAttributes.push_back(a); }
        note(true, "RGBW ensured");
    } else if (hasAny(text, {"rgb"})) note(true, "RGB noted (template default)");
    if (hasAny(text, {"zoom"})) note(true, "zoom noted (template range kept)");
    p.confidence = clampd(p.confidence * (0.7 + 0.3 * matched / signals), 0, 0.99);
    p.definition = d;
    p.ok = d.validate().empty();
    p.diffSummary = "parts=" + std::to_string(d.parts.size()) +
                    " emitters=" + std::to_string(d.emitters.size()) +
                    " dmxChannels=" + std::to_string(d.dmxFootprintChannels()) +
                    " template=" + p.templateId;
    if (!p.ok) p.explanation.push_back("proposal failed validation; not applyable");
    return p;
}
bool applyProposal(BuilderSession& session, const AiProposal& p, std::string* error) {
    if (!p.ok) { if (error) *error = "proposal not valid"; return false; }
    auto errs = p.definition.validate();
    if (!errs.empty()) { if (error) *error = errs.front(); return false; }
    return session.mutate("AI proposal: " + p.templateId,
                          [&](FixtureDefinition& d) { d = p.definition; }, /*force=*/true);
}
std::vector<std::string> suggestImprovements(const FixtureDefinition& d) {
    std::vector<std::string> out;
    auto summary = summarizeOptics(d);
    if (!d.emitters.empty() && !summary.allLensed)
        out.push_back("associate a lens part with every main emitter (nearestLens can auto-pick)");
    bool hasDimmer = false, hasPan = false, hasTilt = false;
    for (auto& a : d.dmxAttributes) {
        std::string n = toLower(a.name);
        if (n.find("dimmer") != std::string::npos) hasDimmer = true;
        if (n == "pan") hasPan = true;
        if (n == "tilt") hasTilt = true;
    }
    if (!d.emitters.empty() && !hasDimmer) out.push_back("add a Dimmer DMX attribute");
    bool hasYoke = false, hasHead = false;
    for (auto& part : d.parts) {
        if (part.role == PartRole::Yoke) hasYoke = true;
        if (part.role == PartRole::Head) hasHead = true;
    }
    if (hasYoke && !hasPan) out.push_back("yoke present but no Pan attribute");
    if (hasHead && !hasTilt) out.push_back("head present but no Tilt attribute");
    if (d.weightKg == 0) out.push_back("set weight (rigging calculations need it)");
    if (d.powerW == 0) out.push_back("set power draw (circuit planning needs it)");
    Aabb b = worldBounds(d.parts);
    if (b.valid && b.min.y < -0.001)
        out.push_back("geometry extends below floor; consider restOnFloor()");
    if (d.dmxFootprintChannels() > 256)
        out.push_back("DMX footprint > 256 channels; consider a reduced mode");
    std::set<std::string> usedMats;
    for (auto& part : d.parts) usedMats.insert(part.material);
    for (auto& m : d.materials)
        if (!usedMats.count(m.name)) out.push_back("unused material: " + m.name);
    return out;
}

} // namespace lumen::fstudio

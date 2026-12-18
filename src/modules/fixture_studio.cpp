#include "lumen/modules/fixture_studio.hpp"
#include "lumen/core/json.hpp"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>

namespace lumen::modules {
namespace json = lumen::core::json;

// ---------- definition ----------
int FixtureDefinition::dmxFootprintChannels() const {
    int n = 0;
    for (auto& a : dmxAttributes) n += a.bits / 8;
    return n;
}
const GeometryPart* FixtureDefinition::part(const std::string& id) const {
    for (auto& p : parts) if (p.id == id) return &p;
    return nullptr;
}
Aabb GeometryPart::localBounds() const {
    Vec3 h = sizeM * 0.5;
    if (primitive == PrimitiveKind::Sphere || primitive == PrimitiveKind::Cylinder ||
        primitive == PrimitiveKind::Cone || primitive == PrimitiveKind::Torus) {
        double r = radiusM > 0 ? radiusM : std::max({h.x, h.y, h.z});
        if (primitive == PrimitiveKind::Sphere) h = {r, r, r};
        else { h.x = std::max(h.x, r); h.z = std::max(h.z, r); }
    }
    Aabb box;
    box.expand(transform.position - h);
    box.expand(transform.position + h);
    return box;
}
Aabb FixtureDefinition::bounds() const {
    Aabb box;
    for (auto& p : parts) box.expand(p.localBounds());
    return box;
}

std::vector<std::string> FixtureDefinition::validate() const {
    std::vector<std::string> errs;
    if (manufacturer.empty()) errs.push_back("manufacturer empty");
    if (model.empty()) errs.push_back("model empty");
    if (parts.empty()) errs.push_back("no geometry parts");
    std::set<std::string> partIds, matNames;
    for (auto& m : materials) matNames.insert(m.name);
    for (auto& p : parts) {
        if (p.id.empty() || !partIds.insert(p.id).second) errs.push_back("duplicate/empty part id: " + p.id);
        if (!p.material.empty() && !matNames.count(p.material))
            errs.push_back("part " + p.id + " uses unknown material " + p.material);
        if (p.sizeM.x < 0 || p.sizeM.y < 0 || p.sizeM.z < 0) errs.push_back("part " + p.id + " negative size");
    }
    for (auto& p : parts)
        if (!p.parentId.empty() && !partIds.count(p.parentId))
            errs.push_back("part " + p.id + " parent missing: " + p.parentId);
    // cycle check via ancestor walk
    for (auto& p : parts) {
        std::set<std::string> seen{p.id};
        std::string cur = p.parentId;
        while (!cur.empty()) {
            if (!seen.insert(cur).second) { errs.push_back("part hierarchy cycle at " + p.id); break; }
            const auto* par = part(cur);
            cur = par ? par->parentId : "";
        }
    }
    std::set<std::string> emitterIds;
    for (auto& e : emitters) {
        if (!emitterIds.insert(e.id).second) errs.push_back("duplicate emitter id: " + e.id);
        if (!partIds.count(e.partId)) errs.push_back("emitter " + e.id + " part missing");
        if (!e.lensPartId.empty()) {
            const auto* lens = part(e.lensPartId);
            if (!lens) errs.push_back("emitter " + e.id + " lens missing");
            else if (lens->role != PartRole::Lens) errs.push_back("emitter " + e.id + " lens part role is not Lens");
        }
        if (e.fieldAngleDeg < e.beamAngleDeg) errs.push_back("emitter " + e.id + " field < beam angle");
    }
    std::set<std::string> attrNames;
    for (auto& a : dmxAttributes) {
        if (!attrNames.insert(a.name).second) errs.push_back("duplicate DMX attribute: " + a.name);
        if (a.bits != 8 && a.bits != 16 && a.bits != 24 && a.bits != 32)
            errs.push_back("DMX attribute " + a.name + " bits must be 8/16/24/32");
    }
    if (dmxFootprintChannels() > 512) errs.push_back("DMX footprint exceeds one universe");
    if (zoomMaxDeg < zoomMinDeg) errs.push_back("zoom range inverted");
    return errs;
}

// ---------- builder ----------
std::vector<std::string> FixtureBuilder::templateIds() {
    return {"moving-head-beam", "moving-head-spot", "moving-head-wash", "led-par",
            "led-bar", "matrix-panel", "fresnel", "profile", "blinder", "strobe", "hazer"};
}

namespace {
GeometryPart mkPart(std::string id, std::string parent, PartRole role, PrimitiveKind prim,
                    Vec3 size, Vec3 pos, std::string mat = "matte-black") {
    GeometryPart p;
    p.id = std::move(id); p.parentId = std::move(parent); p.role = role; p.primitive = prim;
    p.sizeM = size; p.transform.position = pos; p.material = std::move(mat);
    return p;
}
DmxAttributeDef attr(std::string name, int bits = 8, double lo = 0, double hi = 1, std::string unit = "") {
    DmxAttributeDef a; a.name = std::move(name); a.bits = bits; a.rangeMin = lo; a.rangeMax = hi;
    a.unit = std::move(unit); return a;
}
} // namespace

std::optional<FixtureDefinition> FixtureBuilder::fromTemplate(const std::string& templateId,
                                                              const std::string& manufacturer,
                                                              const std::string& model,
                                                              BuilderMode mode) {
    auto ids = templateIds();
    if (std::find(ids.begin(), ids.end(), templateId) == ids.end()) return std::nullopt;
    FixtureDefinition d;
    d.templateId = templateId; d.mode = mode;
    d.manufacturer = manufacturer; d.model = model;
    d.id = toLower(manufacturer + "-" + model);
    d.materials = {MaterialDef{}, MaterialDef{"lens-glass", {0.6, 0.8, 1.0}, 0.1, 0.0, 0.35, true},
                   MaterialDef{"metal-dark", {0.15, 0.15, 0.17}, 0.4, 0.8, 1.0, false}};
    const bool moving = templateId.rfind("moving-head", 0) == 0;
    if (moving) {
        d.category = templateId.substr(std::string("moving-head-").size());
        d.parts.push_back(mkPart("base", "", PartRole::Base, PrimitiveKind::Box, {0.35, 0.12, 0.35}, {0, 0.06, 0}));
        auto yoke = mkPart("yoke", "base", PartRole::Yoke, PrimitiveKind::Box, {0.42, 0.45, 0.1}, {0, 0.35, 0});
        yoke.pivot = {0, -0.2, 0}; // pan axis at base top
        d.parts.push_back(yoke);
        auto head = mkPart("head", "yoke", PartRole::Head, PrimitiveKind::Cylinder, {0.28, 0.5, 0.28}, {0, 0.45, 0});
        head.radiusM = 0.14; head.pivot = {0, 0, 0}; // tilt axis through head centre
        d.parts.push_back(head);
        auto lens = mkPart("lens", "head", PartRole::Lens, PrimitiveKind::Cylinder, {0.2, 0.05, 0.2}, {0, 0.45, 0.16}, "lens-glass");
        lens.radiusM = 0.1;
        d.parts.push_back(lens);
        EmitterDef e; e.id = "main"; e.partId = "head"; e.lensPartId = "lens";
        e.localPosition = {0, 0, 0.14};
        if (d.category == "beam") { e.beamAngleDeg = 2.5; e.fieldAngleDeg = 4; d.zoomMinDeg = 2; d.zoomMaxDeg = 8; }
        if (d.category == "wash") { e.beamAngleDeg = 25; e.fieldAngleDeg = 45; d.zoomMinDeg = 10; d.zoomMaxDeg = 60; }
        d.emitters.push_back(e);
        d.dmxAttributes = {attr("Pan", 16, -270, 270, "deg"), attr("Tilt", 16, -135, 135, "deg"),
                           attr("Dimmer"), attr("Shutter"), attr("ColorRGB_R"), attr("ColorRGB_G"),
                           attr("ColorRGB_B"), attr("ColorRGB_W"), attr("Zoom"), attr("Focus"),
                           attr("Iris"), attr("Frost"), attr("Gobo"), attr("Prism")};
    } else if (templateId == "led-par" || templateId == "fresnel" || templateId == "profile") {
        d.category = templateId;
        d.panRangeDeg = 0; d.tiltRangeDeg = 90;
        d.parts.push_back(mkPart("body", "", PartRole::Body, PrimitiveKind::Cylinder, {0.25, 0.3, 0.25}, {0, 0.15, 0}));
        d.parts.back().radiusM = 0.125;
        auto lens = mkPart("lens", "body", PartRole::Lens, PrimitiveKind::Cylinder, {0.22, 0.03, 0.22}, {0, 0.15, 0.15}, "lens-glass");
        lens.radiusM = 0.11; d.parts.push_back(lens);
        EmitterDef e; e.id = "main"; e.partId = "body"; e.lensPartId = "lens";
        e.beamAngleDeg = templateId == "profile" ? 19 : 25;
        e.fieldAngleDeg = templateId == "profile" ? 26 : 40;
        d.emitters.push_back(e);
        d.dmxAttributes = {attr("Dimmer"), attr("ColorRGB_R"), attr("ColorRGB_G"),
                           attr("ColorRGB_B"), attr("ColorRGB_W"), attr("Strobe")};
    } else if (templateId == "led-bar" || templateId == "matrix-panel") {
        d.category = templateId;
        int pixels = templateId == "led-bar" ? 12 : 25;
        d.parts.push_back(mkPart("body", "", PartRole::Body, PrimitiveKind::Box,
                                 templateId == "led-bar" ? Vec3{1.0, 0.08, 0.08} : Vec3{0.5, 0.5, 0.08}, {0, 0.25, 0}));
        for (int i = 0; i < pixels; ++i) {
            EmitterDef e; e.id = "px" + std::to_string(i); e.partId = "body"; e.pixelIndex = i;
            e.beamAngleDeg = 30; e.fieldAngleDeg = 60;
            d.emitters.push_back(e);
            d.dmxAttributes.push_back(attr("Pixel" + std::to_string(i) + "_R"));
            d.dmxAttributes.push_back(attr("Pixel" + std::to_string(i) + "_G"));
            d.dmxAttributes.push_back(attr("Pixel" + std::to_string(i) + "_B"));
        }
        d.dmxAttributes.insert(d.dmxAttributes.begin(), attr("Dimmer"));
    } else { // blinder / strobe / hazer
        d.category = templateId;
        d.parts.push_back(mkPart("body", "", PartRole::Body, PrimitiveKind::Box, {0.45, 0.3, 0.2}, {0, 0.15, 0}));
        EmitterDef e; e.id = "main"; e.partId = "body";
        e.beamAngleDeg = templateId == "strobe" ? 60 : 40;
        e.fieldAngleDeg = templateId == "strobe" ? 100 : 70;
        e.colorTempK = 3200;
        d.emitters.push_back(e);
        d.dmxAttributes = templateId == "hazer"
            ? std::vector<DmxAttributeDef>{attr("HazeOutput"), attr("Fan")}
            : std::vector<DmxAttributeDef>{attr("Dimmer"), attr("Strobe"), attr("Duration")};
    }
    if (mode == BuilderMode::Quick) {
        // Quick keeps template defaults as-is; identity already set.
    }
    return d;
}

bool FixtureBuilder::setIdentity(FixtureDefinition& d, std::string manufacturer, std::string model,
                                 std::string category, std::string* error) {
    if (manufacturer.empty() || model.empty()) {
        if (error) *error = "manufacturer/model required";
        return false;
    }
    d.manufacturer = std::move(manufacturer); d.model = std::move(model);
    if (!category.empty()) d.category = std::move(category);
    d.id = toLower(d.manufacturer + "-" + d.model);
    return true;
}
bool FixtureBuilder::addPart(FixtureDefinition& d, GeometryPart part, std::string* error) {
    if (part.id.empty() || d.part(part.id)) { if (error) *error = "duplicate/empty part id"; return false; }
    if (!part.parentId.empty() && !d.part(part.parentId)) { if (error) *error = "parent missing"; return false; }
    d.parts.push_back(std::move(part));
    return true;
}
bool FixtureBuilder::addEmitter(FixtureDefinition& d, EmitterDef e, std::string* error) {
    for (auto& x : d.emitters) if (x.id == e.id) { if (error) *error = "duplicate emitter"; return false; }
    if (!d.part(e.partId)) { if (error) *error = "emitter part missing"; return false; }
    d.emitters.push_back(std::move(e));
    return true;
}
bool FixtureBuilder::associateLens(FixtureDefinition& d, const std::string& emitterId,
                                   const std::string& lensPartId, std::string* error) {
    const auto* lens = d.part(lensPartId);
    if (!lens || lens->role != PartRole::Lens) { if (error) *error = "lens part missing or wrong role"; return false; }
    for (auto& e : d.emitters) if (e.id == emitterId) { e.lensPartId = lensPartId; return true; }
    if (error) *error = "emitter missing";
    return false;
}
bool FixtureBuilder::addDmxAttribute(FixtureDefinition& d, DmxAttributeDef a, std::string* error) {
    if (a.bits != 8 && a.bits != 16 && a.bits != 24 && a.bits != 32) {
        if (error) *error = "bits must be 8/16/24/32";
        return false;
    }
    for (auto& x : d.dmxAttributes) if (x.name == a.name) { if (error) *error = "duplicate attribute"; return false; }
    d.dmxAttributes.push_back(std::move(a));
    return true;
}
bool FixtureBuilder::setOptics(FixtureDefinition& d, double beamDeg, double fieldDeg,
                               double zoomMin, double zoomMax, std::string* error) {
    if (beamDeg <= 0 || fieldDeg < beamDeg || zoomMin <= 0 || zoomMax < zoomMin) {
        if (error) *error = "invalid optics angles";
        return false;
    }
    d.zoomMinDeg = zoomMin; d.zoomMaxDeg = zoomMax;
    for (auto& e : d.emitters) if (e.pixelIndex < 0) { e.beamAngleDeg = beamDeg; e.fieldAngleDeg = fieldDeg; }
    return true;
}

// ---------- JSON ----------
namespace {
json::Value vecJ(const Vec3& v) {
    return json::Value(json::Value::Array{json::Value(v.x), json::Value(v.y), json::Value(v.z)});
}
Vec3 vecF(const json::Value* v, Vec3 fb = {}) {
    if (!v || !v->isArray() || v->asArray().size() != 3) return fb;
    return {v->asArray()[0].asNumber(), v->asArray()[1].asNumber(), v->asArray()[2].asNumber()};
}
const char* primName(PrimitiveKind p) {
    switch (p) {
        case PrimitiveKind::Box: return "box"; case PrimitiveKind::Cylinder: return "cylinder";
        case PrimitiveKind::Sphere: return "sphere"; case PrimitiveKind::Cone: return "cone";
        case PrimitiveKind::Torus: return "torus"; case PrimitiveKind::Plane: return "plane";
        case PrimitiveKind::CustomMesh: return "custom";
    } return "box";
}
const char* roleName(PartRole r) {
    switch (r) {
        case PartRole::Body: return "body"; case PartRole::Yoke: return "yoke";
        case PartRole::Head: return "head"; case PartRole::Lens: return "lens";
        case PartRole::Emitter: return "emitter"; case PartRole::Base: return "base";
        case PartRole::Accessory: return "accessory"; case PartRole::Generic: return "generic";
    } return "generic";
}
} // namespace

std::string FixtureDefinition::toJson() const {
    json::Value root(json::Value::Object{});
    root.set("format", "lumen-fixture");
    root.set("id", id); root.set("manufacturer", manufacturer); root.set("model", model);
    root.set("category", category); root.set("templateId", templateId);
    root.set("weightKg", weightKg); root.set("powerW", powerW);
    root.set("panRangeDeg", panRangeDeg); root.set("tiltRangeDeg", tiltRangeDeg);
    root.set("zoomMinDeg", zoomMinDeg); root.set("zoomMaxDeg", zoomMaxDeg);
    json::Value mats(json::Value::Array{});
    for (auto& m : materials) {
        json::Value j(json::Value::Object{});
        j.set("name", m.name);
        j.set("baseColor", json::Value(json::Value::Array{json::Value(m.baseColor.r),
                                                          json::Value(m.baseColor.g), json::Value(m.baseColor.b)}));
        j.set("roughness", m.roughness); j.set("metalness", m.metalness);
        j.set("opacity", m.opacity); j.set("emissive", m.emissive);
        mats.push(std::move(j));
    }
    root.set("materials", std::move(mats));
    json::Value partsJ(json::Value::Array{});
    for (auto& p : parts) {
        json::Value j(json::Value::Object{});
        j.set("id", p.id); j.set("parentId", p.parentId);
        j.set("role", roleName(p.role)); j.set("primitive", primName(p.primitive));
        j.set("sizeM", vecJ(p.sizeM)); j.set("radiusM", p.radiusM);
        j.set("position", vecJ(p.transform.position));
        j.set("rotationDeg", vecJ(p.transform.rotationDeg));
        j.set("pivot", vecJ(p.pivot)); j.set("material", p.material); j.set("meshRef", p.meshRef);
        partsJ.push(std::move(j));
    }
    root.set("parts", std::move(partsJ));
    json::Value ems(json::Value::Array{});
    for (auto& e : emitters) {
        json::Value j(json::Value::Object{});
        j.set("id", e.id); j.set("partId", e.partId); j.set("lensPartId", e.lensPartId);
        j.set("localPosition", vecJ(e.localPosition)); j.set("direction", vecJ(e.direction));
        j.set("beamAngleDeg", e.beamAngleDeg); j.set("fieldAngleDeg", e.fieldAngleDeg);
        j.set("colorTempK", e.colorTempK); j.set("pixelIndex", e.pixelIndex);
        ems.push(std::move(j));
    }
    root.set("emitters", std::move(ems));
    json::Value attrs(json::Value::Array{});
    for (auto& a : dmxAttributes) {
        json::Value j(json::Value::Object{});
        j.set("name", a.name); j.set("bits", a.bits);
        j.set("rangeMin", a.rangeMin); j.set("rangeMax", a.rangeMax);
        j.set("unit", a.unit); j.set("defaultValue", a.defaultValue);
        attrs.push(std::move(j));
    }
    root.set("dmxAttributes", std::move(attrs));
    return root.dump(true);
}

std::optional<FixtureDefinition> FixtureDefinition::fromJson(const std::string& text, std::string* error) {
    auto parsed = json::parse(text);
    if (!parsed.ok) { if (error) *error = parsed.error; return std::nullopt; }
    const auto& r = parsed.value;
    FixtureDefinition d;
    auto str = [&](const char* k) { const auto* v = r.find(k); return v ? v->asString() : std::string{}; };
    auto num = [&](const char* k, double fb) { const auto* v = r.find(k); return v ? v->asNumber(fb) : fb; };
    d.id = str("id"); d.manufacturer = str("manufacturer"); d.model = str("model");
    d.category = str("category"); d.templateId = str("templateId");
    d.weightKg = num("weightKg", 0); d.powerW = num("powerW", 0);
    d.panRangeDeg = num("panRangeDeg", 540); d.tiltRangeDeg = num("tiltRangeDeg", 270);
    d.zoomMinDeg = num("zoomMinDeg", 5); d.zoomMaxDeg = num("zoomMaxDeg", 40);
    if (const auto* mats = r.find("materials"); mats && mats->isArray())
        for (auto& j : mats->asArray()) {
            MaterialDef m;
            m.name = j.find("name") ? j.find("name")->asString() : "";
            Vec3 c = vecF(j.find("baseColor"), {0.08, 0.08, 0.09});
            m.baseColor = {c.x, c.y, c.z};
            m.roughness = j.find("roughness") ? j.find("roughness")->asNumber(0.7) : 0.7;
            m.metalness = j.find("metalness") ? j.find("metalness")->asNumber(0.2) : 0.2;
            m.opacity = j.find("opacity") ? j.find("opacity")->asNumber(1) : 1;
            m.emissive = j.find("emissive") ? j.find("emissive")->asBool() : false;
            d.materials.push_back(m);
        }
    if (const auto* ps = r.find("parts"); ps && ps->isArray())
        for (auto& j : ps->asArray()) {
            GeometryPart p;
            p.id = j.find("id") ? j.find("id")->asString() : "";
            p.parentId = j.find("parentId") ? j.find("parentId")->asString() : "";
            std::string role = j.find("role") ? j.find("role")->asString() : "generic";
            for (auto cand : {PartRole::Body, PartRole::Yoke, PartRole::Head, PartRole::Lens,
                              PartRole::Emitter, PartRole::Base, PartRole::Accessory, PartRole::Generic})
                if (role == roleName(cand)) p.role = cand;
            std::string prim = j.find("primitive") ? j.find("primitive")->asString() : "box";
            for (auto cand : {PrimitiveKind::Box, PrimitiveKind::Cylinder, PrimitiveKind::Sphere,
                              PrimitiveKind::Cone, PrimitiveKind::Torus, PrimitiveKind::Plane,
                              PrimitiveKind::CustomMesh})
                if (prim == primName(cand)) p.primitive = cand;
            p.sizeM = vecF(j.find("sizeM"), {0.3, 0.3, 0.3});
            p.radiusM = j.find("radiusM") ? j.find("radiusM")->asNumber() : 0;
            p.transform.position = vecF(j.find("position"));
            p.transform.rotationDeg = vecF(j.find("rotationDeg"));
            p.pivot = vecF(j.find("pivot"));
            p.material = j.find("material") ? j.find("material")->asString() : "";
            p.meshRef = j.find("meshRef") ? j.find("meshRef")->asString() : "";
            d.parts.push_back(p);
        }
    if (const auto* ems = r.find("emitters"); ems && ems->isArray())
        for (auto& j : ems->asArray()) {
            EmitterDef e;
            e.id = j.find("id") ? j.find("id")->asString() : "";
            e.partId = j.find("partId") ? j.find("partId")->asString() : "";
            e.lensPartId = j.find("lensPartId") ? j.find("lensPartId")->asString() : "";
            e.localPosition = vecF(j.find("localPosition"));
            e.direction = vecF(j.find("direction"), {0, 0, 1});
            e.beamAngleDeg = j.find("beamAngleDeg") ? j.find("beamAngleDeg")->asNumber(15) : 15;
            e.fieldAngleDeg = j.find("fieldAngleDeg") ? j.find("fieldAngleDeg")->asNumber(24) : 24;
            e.colorTempK = j.find("colorTempK") ? j.find("colorTempK")->asNumber(6500) : 6500;
            e.pixelIndex = j.find("pixelIndex") ? j.find("pixelIndex")->asInt(-1) : -1;
            d.emitters.push_back(e);
        }
    if (const auto* as = r.find("dmxAttributes"); as && as->isArray())
        for (auto& j : as->asArray()) {
            DmxAttributeDef a;
            a.name = j.find("name") ? j.find("name")->asString() : "";
            a.bits = j.find("bits") ? j.find("bits")->asInt(8) : 8;
            a.rangeMin = j.find("rangeMin") ? j.find("rangeMin")->asNumber() : 0;
            a.rangeMax = j.find("rangeMax") ? j.find("rangeMax")->asNumber(1) : 1;
            a.unit = j.find("unit") ? j.find("unit")->asString() : "";
            a.defaultValue = j.find("defaultValue") ? j.find("defaultValue")->asNumber() : 0;
            d.dmxAttributes.push_back(a);
        }
    auto errs = d.validate();
    if (!errs.empty()) { if (error) *error = errs.front(); return std::nullopt; }
    return d;
}

// ---------- preview clips ----------
std::vector<std::string> PreviewClip::channels() const {
    std::set<std::string> s;
    for (auto& k : keys) s.insert(k.channel);
    return {s.begin(), s.end()};
}
double PreviewClip::evaluate(const std::string& channel, double timeSec, double fallback) const {
    std::vector<const PreviewKeyframe*> ks;
    for (auto& k : keys) if (k.channel == channel) ks.push_back(&k);
    if (ks.empty()) return fallback;
    std::sort(ks.begin(), ks.end(), [](auto* a, auto* b) { return a->timeSec < b->timeSec; });
    double t = timeSec;
    if (loop && durationSec > 0) {
        t = std::fmod(t, durationSec);
        if (t < 0) t += durationSec;
    } else {
        t = clampd(t, 0, durationSec);
    }
    if (t <= ks.front()->timeSec) return ks.front()->value;
    if (t >= ks.back()->timeSec) {
        if (loop && ks.size() > 1 && ks.back()->timeSec < durationSec) {
            // wrap segment back to first key
            double span = (durationSec - ks.back()->timeSec) + ks.front()->timeSec;
            double u = span > 0 ? (t - ks.back()->timeSec) / span : 0;
            if (smooth) u = u * u * (3 - 2 * u);
            return lerp(ks.back()->value, ks.front()->value, clamp01(u));
        }
        return ks.back()->value;
    }
    for (std::size_t i = 1; i < ks.size(); ++i) {
        if (t <= ks[i]->timeSec) {
            double span = ks[i]->timeSec - ks[i - 1]->timeSec;
            double u = span > 0 ? (t - ks[i - 1]->timeSec) / span : 0;
            if (smooth) u = u * u * (3 - 2 * u);
            return lerp(ks[i - 1]->value, ks[i]->value, clamp01(u));
        }
    }
    return ks.back()->value;
}

PreviewClip makePreviewClip(const std::string& name) {
    PreviewClip c; c.name = name; c.durationSec = 4; c.loop = true; c.smooth = true;
    if (name == "pan-sweep") {
        c.keys = {{0, "pan", 0.15}, {2, "pan", 0.85}, {4, "pan", 0.15}, {0, "dimmer", 1}};
    } else if (name == "tilt-nod") {
        c.keys = {{0, "tilt", 0.3}, {1, "tilt", 0.7}, {2, "tilt", 0.3}, {3, "tilt", 0.7}, {4, "tilt", 0.3}};
    } else if (name == "dimmer-pulse") {
        c.keys = {{0, "dimmer", 0}, {1, "dimmer", 1}, {2, "dimmer", 0}, {3, "dimmer", 1}, {4, "dimmer", 0}};
    } else if (name == "zoom-breath") {
        c.keys = {{0, "zoom", 0}, {2, "zoom", 1}, {4, "zoom", 0}, {0, "frost", 0}, {2, "frost", 0.4}, {4, "frost", 0}};
    }
    return c;
}

// ---------- GLB / glTF ----------
namespace {
std::uint32_t readU32le(const std::uint8_t* p) {
    return static_cast<std::uint32_t>(p[0]) | (static_cast<std::uint32_t>(p[1]) << 8) |
           (static_cast<std::uint32_t>(p[2]) << 16) | (static_cast<std::uint32_t>(p[3]) << 24);
}
void appendU32le(std::vector<std::uint8_t>& v, std::uint32_t x) {
    v.push_back(x & 0xFF); v.push_back((x >> 8) & 0xFF);
    v.push_back((x >> 16) & 0xFF); v.push_back((x >> 24) & 0xFF);
}
} // namespace

GltfInfo parseGltfJson(const std::string& text) {
    GltfInfo info;
    auto parsed = json::parse(text);
    if (!parsed.ok) { info.error = "JSON parse error: " + parsed.error; return info; }
    const auto& r = parsed.value;
    if (!r.isObject()) { info.error = "glTF root is not an object"; return info; }
    if (const auto* asset = r.find("asset")) {
        info.assetVersion = asset->find("version") ? asset->find("version")->asString() : "";
        info.generator = asset->find("generator") ? asset->find("generator")->asString() : "";
    }
    if (info.assetVersion.empty()) info.warnings.push_back("missing asset.version");
    else if (info.assetVersion != "2.0") info.warnings.push_back("unsupported glTF version: " + info.assetVersion);

    // accessors first (for bbox)
    struct Acc { Vec3 mn, mx; bool hasMinMax = false; std::string type; };
    std::vector<Acc> accessors;
    if (const auto* accs = r.find("accessors"); accs && accs->isArray()) {
        info.accessorCount = static_cast<int>(accs->asArray().size());
        for (auto& a : accs->asArray()) {
            Acc acc;
            acc.type = a.find("type") ? a.find("type")->asString() : "";
            const auto* mn = a.find("min"); const auto* mx = a.find("max");
            if (mn && mx && mn->isArray() && mx->isArray() && mn->asArray().size() >= 3 &&
                mx->asArray().size() >= 3) {
                acc.hasMinMax = true;
                acc.mn = {mn->asArray()[0].asNumber(), mn->asArray()[1].asNumber(), mn->asArray()[2].asNumber()};
                acc.mx = {mx->asArray()[0].asNumber(), mx->asArray()[1].asNumber(), mx->asArray()[2].asNumber()};
            }
            accessors.push_back(acc);
        }
    }
    if (const auto* bv = r.find("bufferViews"); bv && bv->isArray())
        info.bufferViewCount = static_cast<int>(bv->asArray().size());
    if (const auto* sc = r.find("scenes"); sc && sc->isArray())
        info.sceneCount = static_cast<int>(sc->asArray().size());

    if (const auto* mats = r.find("materials"); mats && mats->isArray())
        for (auto& m : mats->asArray()) {
            GltfMaterial mat;
            mat.name = m.find("name") ? m.find("name")->asString() : "";
            if (const auto* pbr = m.find("pbrMetallicRoughness"))
                if (const auto* bc = pbr->find("baseColorFactor"); bc && bc->isArray() && bc->asArray().size() >= 3) {
                    mat.baseColor = {bc->asArray()[0].asNumber(), bc->asArray()[1].asNumber(),
                                     bc->asArray()[2].asNumber()};
                    if (bc->asArray().size() >= 4) mat.opacity = bc->asArray()[3].asNumber(1);
                }
            info.materials.push_back(mat);
        }

    // meshes + per-mesh local bbox from POSITION accessors
    std::vector<Aabb> meshBounds;
    if (const auto* meshes = r.find("meshes"); meshes && meshes->isArray())
        for (auto& m : meshes->asArray()) {
            GltfMesh mesh;
            mesh.name = m.find("name") ? m.find("name")->asString() : "";
            Aabb box;
            if (const auto* prims = m.find("primitives"); prims && prims->isArray()) {
                mesh.primitiveCount = static_cast<int>(prims->asArray().size());
                for (auto& prim : prims->asArray()) {
                    if (const auto* mat = prim.find("material")) {
                        int mi = mat->asInt(-1);
                        mesh.materialIndices.push_back(mi);
                        if (mi < 0 || mi >= static_cast<int>(info.materials.size()))
                            info.warnings.push_back("mesh " + mesh.name + " material index out of range");
                    }
                    if (const auto* attrs = prim.find("attributes"))
                        if (const auto* pos = attrs->find("POSITION")) {
                            int ai = pos->asInt(-1);
                            if (ai >= 0 && ai < static_cast<int>(accessors.size()) && accessors[ai].hasMinMax) {
                                box.expand(accessors[ai].mn);
                                box.expand(accessors[ai].mx);
                            } else {
                                info.warnings.push_back("mesh " + mesh.name + " POSITION accessor missing min/max");
                            }
                        }
                }
            }
            info.meshes.push_back(mesh);
            meshBounds.push_back(box);
        }

    if (const auto* nodes = r.find("nodes"); nodes && nodes->isArray())
        for (auto& n : nodes->asArray()) {
            GltfNode node;
            node.name = n.find("name") ? n.find("name")->asString() : "";
            node.mesh = n.find("mesh") ? n.find("mesh")->asInt(-1) : -1;
            if (const auto* ch = n.find("children"); ch && ch->isArray())
                for (auto& c : ch->asArray()) node.children.push_back(c.asInt());
            node.translation = vecF(n.find("translation"));
            node.scale = vecF(n.find("scale"), {1, 1, 1});
            if (node.mesh >= static_cast<int>(info.meshes.size()))
                info.warnings.push_back("node " + node.name + " mesh index out of range");
            info.nodes.push_back(node);
        }
    for (auto& node : info.nodes)
        for (int c : node.children)
            if (c < 0 || c >= static_cast<int>(info.nodes.size()))
                info.warnings.push_back("node " + node.name + " child index out of range");

    // World bbox: node translation/scale applied to mesh bounds (rotation ignored, noted).
    for (auto& node : info.nodes) {
        if (node.mesh < 0 || node.mesh >= static_cast<int>(meshBounds.size())) continue;
        const Aabb& b = meshBounds[node.mesh];
        if (!b.valid) continue;
        for (Vec3 corner : {b.min, b.max}) {
            Vec3 scaled{corner.x * node.scale.x, corner.y * node.scale.y, corner.z * node.scale.z};
            info.bbox.expand(node.translation + scaled);
        }
    }
    if (!info.bbox.valid) info.warnings.push_back("no bounding box derivable (no POSITION min/max)");
    info.ok = true;
    return info;
}

GltfInfo parseGlb(const std::vector<std::uint8_t>& bytes) {
    GltfInfo info;
    if (bytes.size() < 12) { info.error = "GLB too small for header"; return info; }
    if (std::memcmp(bytes.data(), "glTF", 4) != 0) { info.error = "bad GLB magic (expected glTF)"; return info; }
    std::uint32_t version = readU32le(bytes.data() + 4);
    std::uint32_t length = readU32le(bytes.data() + 8);
    if (version != 2) { info.error = "unsupported GLB version " + std::to_string(version); return info; }
    if (length > bytes.size()) { info.error = "GLB declared length exceeds data"; return info; }
    if (length < bytes.size()) info.warnings.push_back("trailing bytes after GLB payload");
    std::size_t off = 12;
    bool sawJson = false, sawBin = false;
    std::string jsonText;
    while (off + 8 <= length) {
        std::uint32_t chunkLen = readU32le(bytes.data() + off);
        std::string type(reinterpret_cast<const char*>(bytes.data() + off + 4), 4);
        off += 8;
        if (off + chunkLen > length) { info.error = "GLB chunk overruns file"; return info; }
        if (type == "JSON") {
            if (sawJson) info.warnings.push_back("multiple JSON chunks");
            sawJson = true;
            jsonText.assign(reinterpret_cast<const char*>(bytes.data() + off), chunkLen);
        } else if (type == "BIN\0") {
            sawBin = true; // not decoded by design
        } else {
            info.warnings.push_back("unknown GLB chunk type ignored");
        }
        off += chunkLen;
    }
    if (!sawJson) { info.error = "GLB has no JSON chunk"; return info; }
    auto inner = parseGltfJson(jsonText);
    inner.warnings.insert(inner.warnings.begin(), info.warnings.begin(), info.warnings.end());
    if (!sawBin) inner.warnings.push_back("no BIN chunk (geometry buffers external/absent)");
    return inner;
}

std::vector<std::uint8_t> makeSyntheticGlb(const std::string& nodeName, const Vec3& bboxMin, const Vec3& bboxMax) {
    json::Value root(json::Value::Object{});
    json::Value asset(json::Value::Object{});
    asset.set("version", "2.0"); asset.set("generator", "LUMEN FixtureStudio synthetic");
    root.set("asset", asset);
    json::Value scene(json::Value::Object{});
    scene.set("nodes", json::Value(json::Value::Array{json::Value(0)}));
    root.set("scenes", json::Value(json::Value::Array{scene}));
    root.set("scene", 0);
    json::Value node(json::Value::Object{});
    node.set("name", nodeName); node.set("mesh", 0);
    root.set("nodes", json::Value(json::Value::Array{node}));
    json::Value prim(json::Value::Object{});
    json::Value attrs(json::Value::Object{});
    attrs.set("POSITION", 0);
    prim.set("attributes", attrs); prim.set("material", 0);
    json::Value mesh(json::Value::Object{});
    mesh.set("name", nodeName + "-mesh");
    mesh.set("primitives", json::Value(json::Value::Array{prim}));
    root.set("meshes", json::Value(json::Value::Array{mesh}));
    json::Value acc(json::Value::Object{});
    acc.set("componentType", 5126); acc.set("count", 8); acc.set("type", "VEC3");
    acc.set("min", vecJ(bboxMin)); acc.set("max", vecJ(bboxMax));
    root.set("accessors", json::Value(json::Value::Array{acc}));
    json::Value mat(json::Value::Object{});
    mat.set("name", "matte-black");
    json::Value pbr(json::Value::Object{});
    pbr.set("baseColorFactor", json::Value(json::Value::Array{json::Value(0.08), json::Value(0.08),
                                                              json::Value(0.09), json::Value(1.0)}));
    mat.set("pbrMetallicRoughness", pbr);
    root.set("materials", json::Value(json::Value::Array{mat}));

    std::string text = root.dump();
    while (text.size() % 4 != 0) text.push_back(' '); // JSON chunk padded with spaces
    std::vector<std::uint8_t> out;
    out.insert(out.end(), {'g', 'l', 'T', 'F'});
    appendU32le(out, 2);
    appendU32le(out, static_cast<std::uint32_t>(12 + 8 + text.size() + 8 + 4));
    appendU32le(out, static_cast<std::uint32_t>(text.size()));
    out.insert(out.end(), {'J', 'S', 'O', 'N'});
    out.insert(out.end(), text.begin(), text.end());
    appendU32le(out, 4);
    out.insert(out.end(), {'B', 'I', 'N', '\0'});
    out.insert(out.end(), {0, 0, 0, 0});
    return out;
}

} // namespace lumen::modules

#include "lumen/fixtures/fixture.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>

namespace lumen::fixtures {
namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool containsCi(const std::string& hay, const std::string& needle) {
    return lower(hay).find(lower(needle)) != std::string::npos;
}

json::Value optNum(const std::optional<double>& v) {
    return v ? json::Value(*v) : json::Value(nullptr);
}
std::optional<double> readOptNum(const json::Value* v) {
    if (v && v->isNumber()) return v->asNumber();
    return std::nullopt;
}
// KC5: clamp in double domain before lround/cast.
int clampedRound(double v, int lo, int hi) {
    if (!std::isfinite(v)) return lo;
    return static_cast<int>(std::lround(std::clamp(v, double(lo), double(hi))));
}
std::optional<int> readOptInt(const json::Value* v) {
    if (v && v->isNumber() && std::isfinite(v->asNumber()))
        return clampedRound(v->asNumber(), std::numeric_limits<int>::min(),
                            std::numeric_limits<int>::max());
    return std::nullopt;
}
std::string readStr(const json::Value& obj, const char* key) {
    const json::Value* v = obj.find(key);
    return v ? v->asString() : std::string{};
}
std::vector<std::string> readStrArray(const json::Value* v) {
    std::vector<std::string> out;
    if (v && v->isArray())
        for (const auto& e : v->asArray())
            if (e.isString()) out.push_back(e.asString());
    return out;
}
json::Value strArray(const std::vector<std::string>& in) {
    json::Value::Array arr;
    for (const auto& s : in) arr.emplace_back(s);
    return json::Value(std::move(arr));
}

json::Value functionToJson(const ChannelFunction& fn) {
    json::Value o(json::Value::Object{});
    o.set("type", fn.type);
    o.set("dmxRange", json::Value(json::Value::Array{json::Value(fn.dmxRange[0]),
                                                      json::Value(fn.dmxRange[1])}));
    if (!fn.color.empty()) o.set("color", fn.color);
    if (!fn.wheel.empty()) o.set("wheel", fn.wheel);
    if (fn.slotNumber) o.set("slotNumber", *fn.slotNumber);
    if (fn.angleStartDeg) o.set("angleStartDeg", *fn.angleStartDeg);
    if (fn.angleEndDeg) o.set("angleEndDeg", *fn.angleEndDeg);
    if (fn.speedStartHz) o.set("speedStartHz", *fn.speedStartHz);
    if (fn.speedEndHz) o.set("speedEndHz", *fn.speedEndHz);
    if (fn.brightnessStartPct) o.set("brightnessStartPct", *fn.brightnessStartPct);
    if (fn.brightnessEndPct) o.set("brightnessEndPct", *fn.brightnessEndPct);
    if (fn.colorTemperatureStartK) o.set("colorTemperatureStartK", *fn.colorTemperatureStartK);
    if (fn.colorTemperatureEndK) o.set("colorTemperatureEndK", *fn.colorTemperatureEndK);
    if (fn.distanceStartM) o.set("distanceStartM", *fn.distanceStartM);
    if (fn.distanceEndM) o.set("distanceEndM", *fn.distanceEndM);
    if (fn.shutterOpen) o.set("shutterOpen", true);
    if (fn.shutterClosed) o.set("shutterClosed", true);
    if (!fn.comment.empty()) o.set("comment", fn.comment);
    if (!fn.extra.empty()) {
        json::Value extra(json::Value::Object{});
        for (const auto& [k, v] : fn.extra) {
            auto parsed = json::parse(v);
            extra.set(k, parsed.ok() ? *parsed.value : json::Value(v));
        }
        o.set("extra", std::move(extra));
    }
    return o;
}

ChannelFunction functionFromJson(const json::Value& o) {
    ChannelFunction fn;
    fn.type = readStr(o, "type");
    if (const json::Value* r = o.find("dmxRange"); r && r->isArray() && r->asArray().size() == 2)
        fn.dmxRange = {clampedRound(r->asArray()[0].asNumber(), 0, 255),
                       clampedRound(r->asArray()[1].asNumber(), 0, 255)};
    fn.color = readStr(o, "color");
    fn.wheel = readStr(o, "wheel");
    fn.slotNumber = readOptInt(o.find("slotNumber"));
    fn.angleStartDeg = readOptNum(o.find("angleStartDeg"));
    fn.angleEndDeg = readOptNum(o.find("angleEndDeg"));
    fn.speedStartHz = readOptNum(o.find("speedStartHz"));
    fn.speedEndHz = readOptNum(o.find("speedEndHz"));
    fn.brightnessStartPct = readOptNum(o.find("brightnessStartPct"));
    fn.brightnessEndPct = readOptNum(o.find("brightnessEndPct"));
    fn.colorTemperatureStartK = readOptNum(o.find("colorTemperatureStartK"));
    fn.colorTemperatureEndK = readOptNum(o.find("colorTemperatureEndK"));
    fn.distanceStartM = readOptNum(o.find("distanceStartM"));
    fn.distanceEndM = readOptNum(o.find("distanceEndM"));
    if (const json::Value* v = o.find("shutterOpen")) fn.shutterOpen = v->asBool();
    if (const json::Value* v = o.find("shutterClosed")) fn.shutterClosed = v->asBool();
    fn.comment = readStr(o, "comment");
    if (const json::Value* extra = o.find("extra"); extra && extra->isObject())
        for (const auto& [k, v] : extra->asObject()) fn.extra[k] = json::stringify(v, -1);
    return fn;
}

json::Value channelToJson(const Channel& ch) {
    json::Value o(json::Value::Object{});
    o.set("key", ch.key);
    o.set("attribute", ch.attribute);
    json::Value::Array fns;
    for (const auto& fn : ch.functions) fns.push_back(functionToJson(fn));
    o.set("functions", json::Value(std::move(fns)));
    if (!ch.fineChannelAliases.empty()) o.set("fineChannelAliases", strArray(ch.fineChannelAliases));
    if (!ch.fineOf.empty()) o.set("fineOf", ch.fineOf);
    o.set("resolutionBits", ch.resolutionBits);
    if (ch.defaultValue) o.set("defaultValue", *ch.defaultValue);
    if (ch.highlightValue) o.set("highlightValue", *ch.highlightValue);
    if (ch.invert) o.set("invert", true);
    if (ch.constant) o.set("constant", true);
    if (ch.pixelKey) o.set("pixelKey", *ch.pixelKey);
    if (!ch.comment.empty()) o.set("comment", ch.comment);
    return o;
}

Channel channelFromJson(const json::Value& o) {
    Channel ch;
    ch.key = readStr(o, "key");
    ch.attribute = readStr(o, "attribute");
    if (const json::Value* fns = o.find("functions"); fns && fns->isArray())
        for (const auto& f : fns->asArray()) ch.functions.push_back(functionFromJson(f));
    ch.fineChannelAliases = readStrArray(o.find("fineChannelAliases"));
    ch.fineOf = readStr(o, "fineOf");
    if (auto bits = readOptInt(o.find("resolutionBits"))) ch.resolutionBits = *bits;
    ch.defaultValue = readOptInt(o.find("defaultValue"));
    ch.highlightValue = readOptInt(o.find("highlightValue"));
    if (const json::Value* v = o.find("invert")) ch.invert = v->asBool();
    if (const json::Value* v = o.find("constant")) ch.constant = v->asBool();
    if (const json::Value* v = o.find("pixelKey"); v && v->isString()) ch.pixelKey = v->asString();
    ch.comment = readStr(o, "comment");
    if (ch.attribute.empty() && !ch.functions.empty())
        ch.attribute = attributeForFunction(ch.functions.front(), ch.key);
    return ch;
}

} // namespace

// ------------------------------------------------------------------- channel
std::string Channel::primaryFunctionType() const {
    if (functions.empty()) return {};
    const ChannelFunction* best = &functions.front();
    for (const auto& fn : functions)
        if (fn.dmxRange[1] - fn.dmxRange[0] > best->dmxRange[1] - best->dmxRange[0]) best = &fn;
    return best->type;
}

// ----------------------------------------------------------------- attribute
std::string attributeForFunction(const ChannelFunction& fn, const std::string& channelKey) {
    const std::string& t = fn.type;
    if (t == "Intensity") return "Dimmer";
    if (t == "ColorIntensity") {
        const std::string c = lower(fn.color);
        if (c == "red") return "ColorAdd_R";
        if (c == "green") return "ColorAdd_G";
        if (c == "blue") return "ColorAdd_B";
        if (c == "white") return "ColorAdd_W";
        if (c == "amber") return "ColorAdd_A";
        if (c == "uv") return "ColorAdd_UV";
        if (c == "lime") return "ColorAdd_Lime";
        if (c == "cyan") return "ColorAdd_C";
        if (c == "magenta") return "ColorAdd_M";
        if (c == "yellow") return "ColorAdd_Y";
        if (c == "warm white") return "ColorAdd_WW";
        if (c == "cold white") return "ColorAdd_CW";
        return "ColorAdd_" + (fn.color.empty() ? std::string("Generic") : fn.color);
    }
    if (t == "Cyan") return "ColorSub_C";
    if (t == "Magenta") return "ColorSub_M";
    if (t == "Yellow") return "ColorSub_Y";
    if (t == "CTO") return "CTO";
    if (t == "CTC") return "CTC";
    if (t == "CTB") return "CTB";
    if (t == "ColorTemperature") return "ColorTemp";
    if (t == "ColorPreset") return "ColorPreset";
    if (t == "Pan") return "Pan";
    if (t == "PanContinuous") return "PanRotate";
    if (t == "Tilt") return "Tilt";
    if (t == "TiltContinuous") return "TiltRotate";
    if (t == "PanTiltSpeed") return "PanTiltSpeed";
    if (t == "ShutterStrobe") return "Shutter";
    if (t == "StrobeSpeed") return "StrobeRate";
    if (t == "StrobeDuration") return "StrobeDuration";
    if (t == "WheelSlot" || t == "WheelShake" || t == "WheelRotation" ||
        t == "WheelSlotRotation" || t == "WheelSlotRotationSpeed") {
        const std::string w = fn.wheel.empty() ? channelKey : fn.wheel;
        if (containsCi(w, "gobo")) return t == "WheelSlot" ? "Gobo" : "GoboRot";
        if (containsCi(w, "color") || containsCi(w, "colour")) return "ColorWheel";
        if (containsCi(w, "animation")) return "AnimationWheel";
        return "Wheel_" + w;
    }
    if (t == "BeamAngle") return "BeamAngle";
    if (t == "BeamPosition") return "BeamPosition";
    if (t == "Zoom") return "Zoom";
    if (t == "Focus") return "Focus";
    if (t == "Iris") return "Iris";
    if (t == "IrisEffect") return "IrisEffect";
    if (t == "Frost") return "Frost";
    if (t == "FrostEffect") return "FrostEffect";
    if (t == "Prism") return "Prism";
    if (t == "PrismRotation") return "PrismRot";
    if (t == "BladeInsertion") return "Blade";
    if (t == "BladeRotation") return "BladeRot";
    if (t == "Fog") return "Fog";
    if (t == "FogOutput") return "FogOutput";
    if (t == "FogType") return "FogType";
    if (t == "Effect") return "Effect";
    if (t == "EffectSpeed") return "EffectSpeed";
    if (t == "EffectDuration") return "EffectDuration";
    if (t == "EffectParameter") return "EffectParam";
    if (t == "SoundSensitivity") return "SoundSensitivity";
    if (t == "Rotation") return "Rotation";
    if (t == "Speed") return "Speed";
    if (t == "Time") return "Time";
    if (t == "Maintenance") return "Maintenance";
    if (t == "NoFunction") return "NoFunction";
    if (t == "Generic") return "Generic_" + channelKey;
    if (t.empty()) return "Generic_" + channelKey;
    return "Generic_" + t;
}

// ---------------------------------------------------------------- definition
const Channel* FixtureDefinition::channel(const std::string& key) const {
    const auto it = channels.find(key);
    return it == channels.end() ? nullptr : &it->second;
}
const Mode* FixtureDefinition::mode(const std::string& nameOrShortName) const {
    for (const auto& m : modes)
        if (m.name == nameOrShortName || (!m.shortName.empty() && m.shortName == nameOrShortName))
            return &m;
    return nullptr;
}
bool FixtureDefinition::hasCategory(const std::string& category) const {
    return std::any_of(categories.begin(), categories.end(),
                       [&](const std::string& c) { return lower(c) == lower(category); });
}
bool FixtureDefinition::isMovingHead() const {
    if (hasCategory("Moving Head")) return true;
    const auto attrs = distinctAttributes();
    const auto has = [&](const char* a) {
        return std::find(attrs.begin(), attrs.end(), a) != attrs.end();
    };
    return has("Pan") && has("Tilt");
}
std::vector<std::string> FixtureDefinition::modeAttributes(const Mode& mode) const {
    std::vector<std::string> out;
    for (const auto& key : mode.channels) {
        if (!key) { out.push_back("NoFunction"); continue; }
        const Channel* ch = channel(*key);
        if (!ch) { out.push_back("Unknown"); continue; }
        if (ch->isFine()) continue; // fine refines the coarse attribute, not a new one
        out.push_back(ch->attribute);
    }
    return out;
}
std::vector<std::string> FixtureDefinition::distinctAttributes(const Mode* onlyMode) const {
    std::vector<std::string> out;
    std::set<std::string> seen;
    const auto add = [&](const std::string& a) {
        if (seen.insert(a).second) out.push_back(a);
    };
    if (onlyMode) {
        for (const auto& a : modeAttributes(*onlyMode)) add(a);
    } else {
        for (const auto& [key, ch] : channels)
            if (!ch.isFine()) add(ch.attribute);
    }
    return out;
}
int FixtureDefinition::minFootprint() const {
    int best = 0;
    for (const auto& m : modes) best = best == 0 ? m.footprint() : std::min(best, m.footprint());
    return best;
}
int FixtureDefinition::maxFootprint() const {
    int best = 0;
    for (const auto& m : modes) best = std::max(best, m.footprint());
    return best;
}
std::string FixtureDefinition::displayName() const {
    if (manufacturer.empty()) return model;
    if (model.empty()) return manufacturer;
    return manufacturer + " " + model;
}

// ------------------------------------------------------------ derived optics
void deriveOpticsAndEmitters(FixtureDefinition& f) {
    Optics o;
    o.beamAngleMinDeg = f.physical.lensDegreesMin;
    o.beamAngleMaxDeg = f.physical.lensDegreesMax;
    for (const auto& [key, ch] : f.channels) {
        (void)key;
        for (const auto& fn : ch.functions) {
            const auto widen = [](std::optional<double>& lo, std::optional<double>& hi,
                                  const std::optional<double>& a, const std::optional<double>& b) {
                if (a && b) {
                    const double mn = std::min(*a, *b), mx = std::max(*a, *b);
                    lo = lo ? std::min(*lo, mn) : mn;
                    hi = hi ? std::max(*hi, mx) : mx;
                }
            };
            if (fn.type == "Pan" && fn.angleStartDeg && fn.angleEndDeg)
                o.panRangeDeg = std::abs(*fn.angleEndDeg - *fn.angleStartDeg);
            if (fn.type == "Tilt" && fn.angleStartDeg && fn.angleEndDeg)
                o.tiltRangeDeg = std::abs(*fn.angleEndDeg - *fn.angleStartDeg);
            if (fn.type == "BeamAngle" || fn.type == "Zoom")
                widen(o.beamAngleMinDeg, o.beamAngleMaxDeg, fn.angleStartDeg, fn.angleEndDeg);
            if (fn.type == "Zoom") o.hasZoom = true;
            if (fn.type == "Focus") o.hasFocus = true;
            if (fn.type == "Iris" || fn.type == "IrisEffect") o.hasIris = true;
            if (fn.type == "Frost" || fn.type == "FrostEffect") o.hasFrost = true;
            if (fn.type == "Prism" || fn.type == "PrismRotation") o.hasPrism = true;
            if (fn.type == "ShutterStrobe") {
                o.hasShutter = true;
                if (!fn.shutterOpen && !fn.shutterClosed) o.hasStrobe = true;
            }
            if (fn.type == "StrobeSpeed" || fn.type == "StrobeDuration") o.hasStrobe = true;
            if (ch.attribute == "Gobo" || ch.attribute == "GoboRot") o.hasGoboWheel = true;
            if (ch.attribute == "ColorWheel") o.hasColorWheel = true;
        }
    }
    f.optics = o;

    // Emitters: one per pixel when a matrix exists, else a single source.
    // Colours come from the pixel's colour channels when known.
    f.emitters.clear();
    const std::string kind = f.physical.bulbType.empty() ? "unknown" : f.physical.bulbType;
    if (f.matrix && !f.matrix->pixelKeys.empty()) {
        for (const auto& pk : f.matrix->pixelKeys) {
            Emitter e;
            e.id = "pixel-" + pk;
            e.kind = kind;
            e.pixelKey = pk;
            std::set<std::string> colours;
            for (const auto& [key, ch] : f.channels) {
                (void)key;
                if (ch.pixelKey && *ch.pixelKey == pk)
                    for (const auto& fn : ch.functions)
                        if (fn.type == "ColorIntensity" && !fn.color.empty()) colours.insert(fn.color);
            }
            if (colours.size() == 1) e.color = *colours.begin();
            e.beamAngleDeg = o.beamAngleMaxDeg;
            f.emitters.push_back(std::move(e));
        }
    } else if (!f.channels.empty()) {
        Emitter e;
        e.id = "main";
        e.kind = kind;
        e.beamAngleDeg = o.beamAngleMaxDeg;
        e.lumens = f.physical.lumens;
        f.emitters.push_back(std::move(e));
    }
}

// ---------------------------------------------------------- universal export
json::Value toUniversalJson(const FixtureDefinition& f) {
    json::Value root(json::Value::Object{});
    root.set("format", "lumen-fixture/1");
    root.set("manufacturer", f.manufacturer);
    root.set("model", f.model);
    if (!f.shortName.empty()) root.set("shortName", f.shortName);
    root.set("categories", strArray(f.categories));
    if (!f.comment.empty()) root.set("comment", f.comment);
    if (!f.links.empty()) {
        json::Value links(json::Value::Object{});
        for (const auto& [k, v] : f.links) links.set(k, v);
        root.set("links", std::move(links));
    }
    {
        json::Value p(json::Value::Object{});
        p.set("source", f.provenance.source);
        p.set("license", f.provenance.license);
        p.set("revision", f.provenance.revision);
        p.set("authors", strArray(f.provenance.authors));
        p.set("created", f.provenance.created);
        p.set("modified", f.provenance.modified);
        p.set("original", f.provenance.original);
        root.set("provenance", std::move(p));
    }
    {
        json::Value p(json::Value::Object{});
        if (f.physical.dimensionsMm)
            p.set("dimensionsMm", json::Value(json::Value::Array{
                                      json::Value((*f.physical.dimensionsMm)[0]),
                                      json::Value((*f.physical.dimensionsMm)[1]),
                                      json::Value((*f.physical.dimensionsMm)[2])}));
        p.set("weightKg", optNum(f.physical.weightKg));
        p.set("powerW", optNum(f.physical.powerW));
        p.set("dmxConnector", f.physical.dmxConnector);
        p.set("bulbType", f.physical.bulbType);
        p.set("colorTemperatureK", optNum(f.physical.colorTemperatureK));
        p.set("lumens", optNum(f.physical.lumens));
        p.set("lensName", f.physical.lensName);
        p.set("lensDegreesMin", optNum(f.physical.lensDegreesMin));
        p.set("lensDegreesMax", optNum(f.physical.lensDegreesMax));
        root.set("physical", std::move(p));
    }
    {
        json::Value o(json::Value::Object{});
        o.set("panRangeDeg", optNum(f.optics.panRangeDeg));
        o.set("tiltRangeDeg", optNum(f.optics.tiltRangeDeg));
        o.set("beamAngleMinDeg", optNum(f.optics.beamAngleMinDeg));
        o.set("beamAngleMaxDeg", optNum(f.optics.beamAngleMaxDeg));
        o.set("hasZoom", f.optics.hasZoom);
        o.set("hasFocus", f.optics.hasFocus);
        o.set("hasIris", f.optics.hasIris);
        o.set("hasFrost", f.optics.hasFrost);
        o.set("hasPrism", f.optics.hasPrism);
        o.set("hasGoboWheel", f.optics.hasGoboWheel);
        o.set("hasColorWheel", f.optics.hasColorWheel);
        o.set("hasShutter", f.optics.hasShutter);
        o.set("hasStrobe", f.optics.hasStrobe);
        root.set("optics", std::move(o));
    }
    if (f.matrix) {
        json::Value m(json::Value::Object{});
        m.set("pixelCount", json::Value(json::Value::Array{json::Value(f.matrix->pixelCount[0]),
                                                           json::Value(f.matrix->pixelCount[1]),
                                                           json::Value(f.matrix->pixelCount[2])}));
        m.set("pixelKeys", strArray(f.matrix->pixelKeys));
        json::Value groups(json::Value::Object{});
        for (const auto& [k, v] : f.matrix->pixelGroups) groups.set(k, strArray(v));
        m.set("pixelGroups", std::move(groups));
        root.set("matrix", std::move(m));
    }
    {
        json::Value::Array arr;
        for (const auto& e : f.emitters) {
            json::Value o(json::Value::Object{});
            o.set("id", e.id);
            o.set("kind", e.kind);
            if (!e.color.empty()) o.set("color", e.color);
            if (e.pixelKey) o.set("pixelKey", *e.pixelKey);
            o.set("beamAngleDeg", optNum(e.beamAngleDeg));
            o.set("lumens", optNum(e.lumens));
            arr.push_back(std::move(o));
        }
        root.set("emitters", json::Value(std::move(arr)));
    }
    {
        json::Value::Array arr;
        for (const auto& [key, ch] : f.channels) { (void)key; arr.push_back(channelToJson(ch)); }
        root.set("channels", json::Value(std::move(arr)));
    }
    if (!f.templateChannels.empty()) {
        json::Value::Array arr;
        for (const auto& [key, ch] : f.templateChannels) { (void)key; arr.push_back(channelToJson(ch)); }
        root.set("templateChannels", json::Value(std::move(arr)));
    }
    {
        json::Value::Array arr;
        for (const auto& m : f.modes) {
            json::Value o(json::Value::Object{});
            o.set("name", m.name);
            if (!m.shortName.empty()) o.set("shortName", m.shortName);
            json::Value::Array chans;
            for (const auto& c : m.channels)
                chans.push_back(c ? json::Value(*c) : json::Value(nullptr));
            o.set("channels", json::Value(std::move(chans)));
            o.set("footprint", m.footprint());
            arr.push_back(std::move(o));
        }
        root.set("modes", json::Value(std::move(arr)));
    }
    return root;
}

std::string exportUniversalJson(const FixtureDefinition& fixture, int indent) {
    return json::stringify(toUniversalJson(fixture), indent);
}

ImportResult importUniversalJson(const std::string& text) {
    ImportResult result;
    const auto parsed = json::parse(text);
    if (!parsed.ok()) {
        result.errors.push_back("JSON parse error at line " + std::to_string(parsed.line) +
                                ", column " + std::to_string(parsed.column) + ": " + parsed.error);
        return result;
    }
    const json::Value& root = *parsed.value;
    if (!root.isObject()) {
        result.errors.push_back("universal fixture JSON must be an object");
        return result;
    }
    const std::string format = readStr(root, "format");
    if (format != "lumen-fixture/1")
        result.warnings.push_back("unexpected format tag '" + format + "' (expected lumen-fixture/1)");

    FixtureDefinition f;
    f.manufacturer = readStr(root, "manufacturer");
    f.model = readStr(root, "model");
    f.shortName = readStr(root, "shortName");
    f.categories = readStrArray(root.find("categories"));
    f.comment = readStr(root, "comment");
    if (const json::Value* links = root.find("links"); links && links->isObject())
        for (const auto& [k, v] : links->asObject())
            if (v.isString()) f.links[k] = v.asString();
    if (const json::Value* p = root.find("provenance"); p && p->isObject()) {
        f.provenance.source = readStr(*p, "source");
        f.provenance.license = readStr(*p, "license");
        f.provenance.revision = readStr(*p, "revision");
        f.provenance.authors = readStrArray(p->find("authors"));
        f.provenance.created = readStr(*p, "created");
        f.provenance.modified = readStr(*p, "modified");
        if (const json::Value* v = p->find("original")) f.provenance.original = v->asBool();
    }
    if (const json::Value* p = root.find("physical"); p && p->isObject()) {
        if (const json::Value* d = p->find("dimensionsMm");
            d && d->isArray() && d->asArray().size() == 3)
            f.physical.dimensionsMm = std::array<double, 3>{d->asArray()[0].asNumber(),
                                                            d->asArray()[1].asNumber(),
                                                            d->asArray()[2].asNumber()};
        f.physical.weightKg = readOptNum(p->find("weightKg"));
        f.physical.powerW = readOptNum(p->find("powerW"));
        f.physical.dmxConnector = readStr(*p, "dmxConnector");
        f.physical.bulbType = readStr(*p, "bulbType");
        f.physical.colorTemperatureK = readOptNum(p->find("colorTemperatureK"));
        f.physical.lumens = readOptNum(p->find("lumens"));
        f.physical.lensName = readStr(*p, "lensName");
        f.physical.lensDegreesMin = readOptNum(p->find("lensDegreesMin"));
        f.physical.lensDegreesMax = readOptNum(p->find("lensDegreesMax"));
    }
    if (const json::Value* m = root.find("matrix"); m && m->isObject()) {
        PixelMatrix matrix;
        if (const json::Value* pc = m->find("pixelCount");
            pc && pc->isArray() && pc->asArray().size() == 3)
            matrix.pixelCount = {clampedRound(pc->asArray()[0].asNumber(), 0, 100000),
                                 clampedRound(pc->asArray()[1].asNumber(), 0, 100000),
                                 clampedRound(pc->asArray()[2].asNumber(), 0, 100000)};
        matrix.pixelKeys = readStrArray(m->find("pixelKeys"));
        if (const json::Value* g = m->find("pixelGroups"); g && g->isObject())
            for (const auto& [k, v] : g->asObject()) matrix.pixelGroups[k] = readStrArray(&v);
        f.matrix = std::move(matrix);
    }
    if (const json::Value* chans = root.find("channels"); chans && chans->isArray())
        for (const auto& c : chans->asArray()) {
            Channel ch = channelFromJson(c);
            if (!ch.key.empty()) f.channels[ch.key] = std::move(ch);
        }
    if (const json::Value* chans = root.find("templateChannels"); chans && chans->isArray())
        for (const auto& c : chans->asArray()) {
            Channel ch = channelFromJson(c);
            if (!ch.key.empty()) f.templateChannels[ch.key] = std::move(ch);
        }
    if (const json::Value* modes = root.find("modes"); modes && modes->isArray())
        for (const auto& mv : modes->asArray()) {
            Mode mode;
            mode.name = readStr(mv, "name");
            mode.shortName = readStr(mv, "shortName");
            if (const json::Value* chans = mv.find("channels"); chans && chans->isArray())
                for (const auto& c : chans->asArray()) {
                    if (c.isString()) mode.channels.push_back(c.asString());
                    else mode.channels.push_back(std::nullopt);
                }
            f.modes.push_back(std::move(mode));
        }
    if (f.model.empty()) result.errors.push_back("universal fixture JSON has no model");
    if (f.modes.empty()) result.errors.push_back("universal fixture JSON has no modes");
    if (!result.errors.empty()) return result;
    deriveOpticsAndEmitters(f);
    result.fixture = std::move(f);
    return result;
}

} // namespace lumen::fixtures

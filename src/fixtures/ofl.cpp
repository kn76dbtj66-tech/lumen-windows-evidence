#include "lumen/fixtures/ofl.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>

namespace lumen::fixtures {
namespace {

const std::vector<std::string>& knownCategories() {
    static const std::vector<std::string> cats = {
        "Barrel Scanner", "Blinder", "Color Changer", "Dimmer", "Effect", "Fan",
        "Flower", "Hazer", "Laser", "Matrix", "Moving Head", "Other", "Pixel Bar",
        "Scanner", "Smoke", "Stand", "Strobe"};
    return cats;
}

std::string str(const json::Value& obj, const char* key) {
    const json::Value* v = obj.find(key);
    return v ? v->asString() : std::string{};
}

// OFL quantities are numbers or unit strings: "540deg", "0.1Hz", "50%",
// "3200K", "2.5m", "1000lm". Extract the leading numeric part.
std::optional<double> quantity(const json::Value* v) {
    if (!v) return std::nullopt;
    if (v->isNumber()) return v->asNumber();
    if (v->isString()) {
        const std::string& s = v->asString();
        std::size_t i = 0;
        while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i;
        const std::size_t start = i;
        if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
        bool anyDigit = false;
        while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '.')) {
            if (std::isdigit(static_cast<unsigned char>(s[i]))) anyDigit = true;
            ++i;
        }
        if (!anyDigit) return std::nullopt;
        try {
            return std::stod(s.substr(start, i - start));
        } catch (...) {
            return std::nullopt;
        }
    }
    return std::nullopt;
}

// KC5: clamp in double domain before lround/cast (huge values were UB).
int clampedRound(double v, int lo, int hi) {
    if (!std::isfinite(v)) return lo;
    return static_cast<int>(std::lround(std::clamp(v, double(lo), double(hi))));
}
// defaultValue/highlightValue: 0-255 number or percentage string.
std::optional<int> dmxValue(const json::Value* v) {
    if (!v) return std::nullopt;
    if (v->isNumber()) return clampedRound(v->asNumber(), 0, 255);
    if (v->isString() && v->asString().find('%') != std::string::npos) {
        if (auto pct = quantity(v))
            return clampedRound(std::clamp(*pct, 0.0, 100.0) * 255.0 / 100.0, 0, 255);
    }
    return std::nullopt;
}

ChannelFunction parseCapability(const json::Value& cap, std::vector<std::string>& warnings,
                                const std::string& channelKey) {
    ChannelFunction fn;
    fn.type = str(cap, "type");
    if (const json::Value* r = cap.find("dmxRange")) {
        if (r->isArray() && r->asArray().size() == 2) {
            const double lo = r->asArray()[0].asNumber();
            const double hi = r->asArray()[1].asNumber();
            if (!std::isfinite(lo) || !std::isfinite(hi) || lo < 0 || hi > 255 || lo > hi)
                warnings.push_back("channel '" + channelKey + "': invalid dmxRange");
            fn.dmxRange = {clampedRound(lo, 0, 255), clampedRound(hi, 0, 255)};
        } else {
            warnings.push_back("channel '" + channelKey + "': malformed dmxRange");
        }
    }
    fn.color = str(cap, "color");
    fn.wheel = str(cap, "wheel");
    if (auto slot = quantity(cap.find("slotNumber")))
        fn.slotNumber = clampedRound(*slot, 0, 100000);
    fn.angleStartDeg = quantity(cap.find("angleStart"));
    fn.angleEndDeg = quantity(cap.find("angleEnd"));
    fn.speedStartHz = quantity(cap.find("speedStart"));
    fn.speedEndHz = quantity(cap.find("speedEnd"));
    fn.brightnessStartPct = quantity(cap.find("brightnessStart"));
    fn.brightnessEndPct = quantity(cap.find("brightnessEnd"));
    fn.colorTemperatureStartK = quantity(cap.find("colorTemperatureStart"));
    fn.colorTemperatureEndK = quantity(cap.find("colorTemperatureEnd"));
    fn.distanceStartM = quantity(cap.find("distanceStart"));
    fn.distanceEndM = quantity(cap.find("distanceEnd"));
    const std::string shutter = str(cap, "shutterEffect");
    fn.shutterOpen = shutter == "Open";
    fn.shutterClosed = shutter == "Closed";
    fn.comment = str(cap, "comment");
    static const std::set<std::string> modelled = {
        "type", "dmxRange", "color", "wheel", "slotNumber", "angleStart", "angleEnd",
        "speedStart", "speedEnd", "brightnessStart", "brightnessEnd",
        "colorTemperatureStart", "colorTemperatureEnd", "distanceStart", "distanceEnd",
        "shutterEffect", "comment"};
    for (const auto& [k, v] : cap.asObject())
        if (!modelled.count(k)) fn.extra[k] = json::stringify(v, -1);
    return fn;
}

Channel parseChannel(const std::string& key, const json::Value& def,
                     std::vector<std::string>& warnings) {
    Channel ch;
    ch.key = key;
    if (const json::Value* cap = def.find("capability"); cap && cap->isObject()) {
        ch.functions.push_back(parseCapability(*cap, warnings, key));
    }
    if (const json::Value* caps = def.find("capabilities"); caps && caps->isArray()) {
        for (const auto& cap : caps->asArray())
            if (cap.isObject()) ch.functions.push_back(parseCapability(cap, warnings, key));
    }
    // Overlapping function ranges are legal in some real files (priority by
    // order) but worth surfacing.
    for (std::size_t i = 0; i < ch.functions.size(); ++i)
        for (std::size_t j = i + 1; j < ch.functions.size(); ++j)
            if (ch.functions[i].dmxRange[0] <= ch.functions[j].dmxRange[1] &&
                ch.functions[j].dmxRange[0] <= ch.functions[i].dmxRange[1])
                warnings.push_back("channel '" + key + "': overlapping capability ranges");
    if (const json::Value* fine = def.find("fineChannelAliases"); fine && fine->isArray())
        for (const auto& a : fine->asArray())
            if (a.isString()) ch.fineChannelAliases.push_back(a.asString());
    ch.resolutionBits = 8 * (1 + static_cast<int>(ch.fineChannelAliases.size()));
    ch.defaultValue = dmxValue(def.find("defaultValue"));
    ch.highlightValue = dmxValue(def.find("highlightValue"));
    if (const json::Value* v = def.find("invert")) ch.invert = v->asBool();
    if (const json::Value* v = def.find("constant")) ch.constant = v->asBool();
    if (const json::Value* v = def.find("pixelKey"); v && v->isString()) ch.pixelKey = v->asString();
    if (!ch.functions.empty()) ch.attribute = attributeForFunction(ch.functions.front(), key);
    else ch.attribute = "Generic_" + key;
    // A channel whose functions disagree on attribute (e.g. dimmer + strobe
    // ranges on one channel) keeps the widest function's attribute.
    if (ch.functions.size() > 1) {
        const ChannelFunction* widest = &ch.functions.front();
        for (const auto& fn : ch.functions)
            if (fn.dmxRange[1] - fn.dmxRange[0] > widest->dmxRange[1] - widest->dmxRange[0])
                widest = &fn;
        ch.attribute = attributeForFunction(*widest, key);
    }
    return ch;
}

void flattenPixelKeys(const json::Value& v, std::vector<std::string>& out) {
    if (v.isString()) { out.push_back(v.asString()); return; }
    if (v.isArray())
        for (const auto& e : v.asArray()) flattenPixelKeys(e, out);
}

std::string replacePixelKey(std::string text, const std::string& pixelKey) {
    const std::string token = "$pixelKey";
    std::size_t at = 0;
    while ((at = text.find(token, at)) != std::string::npos) {
        text.replace(at, token.size(), pixelKey);
        at += pixelKey.size();
    }
    return text;
}

} // namespace

bool isKnownOflCategory(const std::string& category) {
    const auto& cats = knownCategories();
    return std::find(cats.begin(), cats.end(), category) != cats.end();
}

ImportResult parseOflJson(const std::string& text, const std::string& manufacturerHint) {
    ImportResult result;
    const auto parsed = json::parse(text);
    if (!parsed.ok()) {
        result.errors.push_back("JSON parse error at line " + std::to_string(parsed.line) +
                                ", column " + std::to_string(parsed.column) + ": " + parsed.error);
        return result;
    }
    const json::Value& root = *parsed.value;
    if (!root.isObject()) {
        result.errors.push_back("OFL fixture JSON must be an object");
        return result;
    }
    auto& warnings = result.warnings;
    FixtureDefinition f;

    f.model = str(root, "name");
    f.shortName = str(root, "shortName");
    f.manufacturer = !manufacturerHint.empty() ? manufacturerHint : str(root, "manufacturer");
    f.comment = str(root, "comment");
    if (const json::Value* cats = root.find("categories"); cats && cats->isArray())
        for (const auto& c : cats->asArray())
            if (c.isString()) {
                f.categories.push_back(c.asString());
                if (!isKnownOflCategory(c.asString()))
                    warnings.push_back("unknown OFL category '" + c.asString() + "'");
            }
    if (const json::Value* links = root.find("links"); links && links->isObject())
        for (const auto& [kind, urls] : links->asObject()) {
            if (urls.isArray() && !urls.asArray().empty() && urls.asArray()[0].isString())
                f.links[kind] = urls.asArray()[0].asString();
            else if (urls.isString())
                f.links[kind] = urls.asString();
        }

    // Provenance: OFL meta + optional LUMEN extension fields.
    f.provenance.source = "Open Fixture Library";
    if (const json::Value* meta = root.find("meta"); meta && meta->isObject()) {
        if (const json::Value* authors = meta->find("authors"); authors && authors->isArray())
            for (const auto& a : authors->asArray())
                if (a.isString()) f.provenance.authors.push_back(a.asString());
        f.provenance.created = str(*meta, "createDate");
        f.provenance.modified = str(*meta, "lastModifyDate");
    }
    f.provenance.license = str(root, "license");
    f.provenance.revision = str(root, "revision");
    if (const json::Value* prov = root.find("provenance"); prov && prov->isObject()) {
        if (!str(*prov, "source").empty()) f.provenance.source = str(*prov, "source");
        if (!str(*prov, "license").empty()) f.provenance.license = str(*prov, "license");
        if (!str(*prov, "revision").empty()) f.provenance.revision = str(*prov, "revision");
        if (const json::Value* v = prov->find("original")) f.provenance.original = v->asBool();
    }

    // Physical.
    if (const json::Value* phys = root.find("physical"); phys && phys->isObject()) {
        if (const json::Value* dims = phys->find("dimensions");
            dims && dims->isArray() && dims->asArray().size() == 3)
            f.physical.dimensionsMm = std::array<double, 3>{dims->asArray()[0].asNumber(),
                                                            dims->asArray()[1].asNumber(),
                                                            dims->asArray()[2].asNumber()};
        f.physical.weightKg = quantity(phys->find("weight"));
        f.physical.powerW = quantity(phys->find("power"));
        f.physical.dmxConnector = str(*phys, "DMXconnector");
        if (const json::Value* bulb = phys->find("bulb"); bulb && bulb->isObject()) {
            f.physical.bulbType = str(*bulb, "type");
            f.physical.colorTemperatureK = quantity(bulb->find("colorTemperature"));
            f.physical.lumens = quantity(bulb->find("lumens"));
        }
        if (const json::Value* lens = phys->find("lens"); lens && lens->isObject()) {
            f.physical.lensName = str(*lens, "name");
            if (const json::Value* deg = lens->find("degreesMinMax");
                deg && deg->isArray() && deg->asArray().size() == 2) {
                f.physical.lensDegreesMin = quantity(&deg->asArray()[0]);
                f.physical.lensDegreesMax = quantity(&deg->asArray()[1]);
            }
        }
    }

    // Matrix.
    if (const json::Value* matrix = root.find("matrix"); matrix && matrix->isObject()) {
        PixelMatrix m;
        if (const json::Value* pc = matrix->find("pixelCount"); pc && pc->isArray()) {
            for (std::size_t i = 0; i < pc->asArray().size() && i < 3; ++i)
                m.pixelCount[i] = clampedRound(pc->asArray()[i].asNumber(), 0, 100000);
        }
        if (const json::Value* keys = matrix->find("pixelKeys")) flattenPixelKeys(*keys, m.pixelKeys);
        if (const json::Value* groups = matrix->find("pixelGroups"); groups && groups->isObject())
            for (const auto& [name, keys] : groups->asObject())
                flattenPixelKeys(keys, m.pixelGroups[name]);
        f.matrix = std::move(m);
    }

    // Channels: available + template (insertion order kept for templates).
    std::vector<std::string> templateOrder;
    if (const json::Value* avail = root.find("availableChannels"); avail && avail->isObject())
        for (const auto& [key, def] : avail->asObject())
            if (def.isObject()) f.channels[key] = parseChannel(key, def, warnings);
    if (const json::Value* templ = root.find("templateChannels"); templ && templ->isObject())
        for (const auto& [key, def] : templ->asObject())
            if (def.isObject()) {
                f.templateChannels[key] = parseChannel(key, def, warnings);
                templateOrder.push_back(key);
            }

    // Expand template channels for every pixel (and pixel group) so modes
    // and attribute queries see concrete channels.
    const auto expandTemplate = [&](const std::string& templateKey, const std::string& pixelKey) {
        const std::string concreteKey = replacePixelKey(templateKey, pixelKey);
        if (f.channels.count(concreteKey)) return concreteKey;
        const auto it = f.templateChannels.find(templateKey);
        if (it == f.templateChannels.end()) {
            warnings.push_back("mode references unknown template channel '" + templateKey + "'");
            Channel placeholder;
            placeholder.key = concreteKey;
            placeholder.attribute = "Generic_" + concreteKey;
            placeholder.pixelKey = pixelKey;
            f.channels[concreteKey] = placeholder;
            return concreteKey;
        }
        Channel ch = it->second;
        ch.key = concreteKey;
        ch.pixelKey = pixelKey;
        for (auto& alias : ch.fineChannelAliases) alias = replacePixelKey(alias, pixelKey);
        f.channels[concreteKey] = ch;
        return concreteKey;
    };
    if (f.matrix) {
        for (const auto& pk : f.matrix->pixelKeys)
            for (const auto& tk : templateOrder) expandTemplate(tk, pk);
        for (const auto& [group, keys] : f.matrix->pixelGroups) {
            (void)keys;
            for (const auto& tk : templateOrder) expandTemplate(tk, group);
        }
    }

    // Fine channels declared only as aliases get concrete channel entries.
    {
        std::vector<std::pair<std::string, Channel>> coarse;
        for (const auto& [key, ch] : f.channels) coarse.emplace_back(key, ch);
        for (const auto& [key, ch] : coarse) {
            for (const auto& alias : ch.fineChannelAliases) {
                if (f.channels.count(alias)) {
                    if (f.channels[alias].fineOf.empty()) f.channels[alias].fineOf = key;
                    continue;
                }
                Channel fine;
                fine.key = alias;
                fine.attribute = ch.attribute;
                fine.fineOf = key;
                fine.pixelKey = ch.pixelKey;
                fine.resolutionBits = 8;
                f.channels[alias] = fine;
            }
        }
    }

    // Modes.
    const json::Value* modes = root.find("modes");
    if (!modes || !modes->isArray() || modes->asArray().empty()) {
        result.errors.push_back("OFL fixture has no modes");
    } else {
        std::set<std::string> modeNames;
        for (const auto& mv : modes->asArray()) {
            if (!mv.isObject()) continue;
            Mode mode;
            mode.name = str(mv, "name");
            mode.shortName = str(mv, "shortName");
            if (!mode.name.empty() && !modeNames.insert(mode.name).second)
                warnings.push_back("duplicate mode name '" + mode.name + "'");
            const json::Value* chans = mv.find("channels");
            if (chans && chans->isArray()) {
                for (const auto& entry : chans->asArray()) {
                    if (entry.isNull()) {
                        mode.channels.push_back(std::nullopt);
                    } else if (entry.isString()) {
                        const std::string key = entry.asString();
                        if (!f.channels.count(key)) {
                            warnings.push_back("mode '" + mode.name +
                                               "' references undefined channel '" + key + "'");
                            Channel placeholder;
                            placeholder.key = key;
                            placeholder.attribute = "Generic_" + key;
                            f.channels[key] = placeholder;
                        }
                        mode.channels.push_back(key);
                    } else if (entry.isObject() && str(entry, "insert") == "matrixChannels") {
                        const std::string repeatFor = str(entry, "repeatFor");
                        const std::string order = str(entry, "channelOrder");
                        std::vector<std::string> templates = templateOrder;
                        if (const json::Value* t = entry.find("templateChannels");
                            t && t->isArray() && !t->asArray().empty()) {
                            templates.clear();
                            for (const auto& e : t->asArray())
                                if (e.isString()) templates.push_back(e.asString());
                        }
                        std::vector<std::string> pixels;
                        if (f.matrix) {
                            if (repeatFor == "eachPixelGroup") {
                                for (const auto& [group, keys] : f.matrix->pixelGroups) {
                                    (void)keys;
                                    pixels.push_back(group);
                                }
                            } else if (repeatFor == "eachPixelXYZ" && f.matrix->pixelCount[0] > 0 &&
                                       f.matrix->pixelCount[1] > 0) {
                                // pixelKeys are row-major (y rows of x keys);
                                // XYZ order walks x first, then y, then z.
                                // KC4: derive each key's coordinates and sort
                                // the keys present instead of looping over
                                // x*y*z (a tiny file could claim 1e10 pixels).
                                const std::size_t xCount =
                                    static_cast<std::size_t>(f.matrix->pixelCount[0]);
                                const std::size_t yCount =
                                    static_cast<std::size_t>(f.matrix->pixelCount[1]);
                                const std::size_t zCount = static_cast<std::size_t>(
                                    std::max(1, f.matrix->pixelCount[2]));
                                std::vector<std::size_t> order;
                                for (std::size_t idx = 0;
                                     idx < f.matrix->pixelKeys.size(); ++idx)
                                    if (idx / (xCount * yCount) < zCount)
                                        order.push_back(idx);
                                std::sort(order.begin(), order.end(),
                                          [&](std::size_t a, std::size_t b) {
                                              const std::size_t az = a / (xCount * yCount);
                                              const std::size_t bz = b / (xCount * yCount);
                                              if (az != bz) return az < bz;
                                              const std::size_t ax = a % xCount;
                                              const std::size_t bx = b % xCount;
                                              if (ax != bx) return ax < bx;
                                              return (a / xCount) % yCount <
                                                     (b / xCount) % yCount;
                                          });
                                for (std::size_t idx : order)
                                    pixels.push_back(f.matrix->pixelKeys[idx]);
                            } else { // eachPixelABC: order as listed
                                pixels = f.matrix->pixelKeys;
                            }
                        }
                        if (pixels.empty())
                            warnings.push_back("mode '" + mode.name +
                                               "': matrixChannels insert but no pixels defined");
                        if (order == "perChannel") {
                            for (const auto& tk : templates)
                                for (const auto& pk : pixels)
                                    mode.channels.push_back(expandTemplate(tk, pk));
                        } else { // perPixel (default)
                            for (const auto& pk : pixels)
                                for (const auto& tk : templates)
                                    mode.channels.push_back(expandTemplate(tk, pk));
                        }
                    } else {
                        warnings.push_back("mode '" + mode.name + "': unsupported channel entry");
                        mode.channels.push_back(std::nullopt);
                    }
                }
            }
            if (mode.footprint() > 512)
                warnings.push_back("mode '" + mode.name + "' footprint " +
                                   std::to_string(mode.footprint()) + " exceeds one DMX universe");
            f.modes.push_back(std::move(mode));
        }
    }

    if (f.model.empty()) result.errors.push_back("OFL fixture has no name");
    if (!result.errors.empty()) return result;
    deriveOpticsAndEmitters(f);
    result.fixture = std::move(f);
    return result;
}

} // namespace lumen::fixtures

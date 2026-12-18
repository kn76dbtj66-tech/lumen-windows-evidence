#include "lumen/fixtures/matching.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

#include "lumen/fixtures/browser.hpp" // fuzzyTokenScore
#include "lumen/fixtures/finder.hpp"  // normaliseFunctionWord

namespace lumen::fixtures {
namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
std::string squash(const std::string& s) {
    std::string out;
    for (const char c : s)
        if (std::isalnum(static_cast<unsigned char>(c)))
            out += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
bool sameName(const std::string& a, const std::string& b) {
    return !a.empty() && squash(a) == squash(b);
}
double nameSimilarity(const std::string& a, const std::string& b) {
    if (a.empty() || b.empty()) return 0.0;
    if (sameName(a, b)) return 1.0;
    double best = fuzzyTokenScore(a, b);
    std::string word;
    for (const char c : b + " ") {
        if (std::isalnum(static_cast<unsigned char>(c))) word += c;
        else {
            if (!word.empty()) best = std::max(best, fuzzyTokenScore(a, word));
            word.clear();
        }
    }
    return best;
}

std::vector<std::string> normalisedAttributes(const std::vector<std::string>& in) {
    std::vector<std::string> out;
    for (const auto& a : in) {
        std::string n = normaliseFunctionWord(a);
        if (!n.empty()) out.push_back(n);
    }
    return out;
}

// Best mode of a fixture for this request, and how well it covers the
// requested attributes/footprint.
struct ModeFit {
    const Mode* mode = nullptr;
    double attributeCoverage = 0.0; // fraction of requested attributes present
    bool footprintMatch = false;
    std::vector<std::string> missingAttributes;
    std::vector<std::string> extraAttributes;
};
ModeFit bestMode(const FixtureDefinition& f, const MatchRequest& req,
                 const std::vector<std::string>& wantedAttrs) {
    ModeFit best;
    double bestScore = -1;
    for (const auto& mode : f.modes) {
        if (req.modeName && mode.name != *req.modeName && mode.shortName != *req.modeName)
            continue;
        const auto attrs = f.distinctAttributes(&mode);
        const std::set<std::string> have(attrs.begin(), attrs.end());
        ModeFit fit;
        fit.mode = &mode;
        int covered = 0;
        for (const auto& want : wantedAttrs) {
            if (have.count(want)) ++covered;
            else fit.missingAttributes.push_back(want);
        }
        fit.attributeCoverage =
            wantedAttrs.empty() ? 1.0 : static_cast<double>(covered) / wantedAttrs.size();
        const std::set<std::string> wantSet(wantedAttrs.begin(), wantedAttrs.end());
        for (const auto& a : attrs)
            if (!wantSet.count(a) && a != "NoFunction") fit.extraAttributes.push_back(a);
        fit.footprintMatch = req.footprint && mode.footprint() == *req.footprint;
        double score = fit.attributeCoverage * 2.0;
        if (req.footprint) score += fit.footprintMatch ? 1.0 : 0.0;
        if (req.modeName) score += 1.0;
        if (score > bestScore) { bestScore = score; best = std::move(fit); }
    }
    if (!best.mode && !f.modes.empty()) { // requested mode absent: fall back to first
        best.mode = &f.modes.front();
        best.missingAttributes = wantedAttrs;
    }
    return best;
}

bool categoryMatches(const FixtureDefinition& f, const std::string& category) {
    const std::string d = lower(category);
    for (const auto& c : f.categories)
        if (lower(c) == d || lower(c).find(d) != std::string::npos) return true;
    if (lower(f.model).find(d) != std::string::npos) return true;
    if (d == "moving head" && f.isMovingHead()) return true;
    return false;
}

Channel makeChannel(const std::string& key, const std::string& attribute,
                    const std::string& functionType, const std::string& color = "") {
    Channel ch;
    ch.key = key;
    ch.attribute = attribute;
    ChannelFunction fn;
    fn.type = functionType;
    fn.color = color;
    ch.functions.push_back(fn);
    return ch;
}

// Conventional channel layout order for synthesised definitions.
int attributeOrder(const std::string& attr) {
    static const std::vector<std::string> order = {
        "Pan", "Tilt", "PanTiltSpeed", "Dimmer", "Shutter", "StrobeRate",
        "ColorAdd_R", "ColorAdd_G", "ColorAdd_B", "ColorAdd_W", "ColorAdd_A",
        "ColorAdd_UV", "ColorAdd_Lime", "ColorAdd_C", "ColorAdd_M", "ColorAdd_Y",
        "ColorAdd_WW", "ColorAdd_CW", "ColorTemp", "CTO", "ColorWheel",
        "ColorPreset", "Gobo", "GoboRot", "Prism", "PrismRot", "Frost",
        "Iris", "Zoom", "Focus", "BeamAngle", "Effect", "EffectSpeed",
        "FogOutput", "Fog", "Rotation", "Speed", "Maintenance"};
    const auto it = std::find(order.begin(), order.end(), attr);
    return it == order.end() ? 100 : static_cast<int>(it - order.begin());
}

std::string functionTypeForAttribute(const std::string& attr, std::string& color) {
    color.clear();
    if (attr == "Dimmer") return "Intensity";
    if (attr.rfind("ColorAdd_", 0) == 0) {
        static const std::map<std::string, std::string> colours = {
            {"R", "Red"}, {"G", "Green"}, {"B", "Blue"}, {"W", "White"},
            {"A", "Amber"}, {"UV", "UV"}, {"Lime", "Lime"}, {"C", "Cyan"},
            {"M", "Magenta"}, {"Y", "Yellow"}, {"WW", "Warm White"}, {"CW", "Cold White"}};
        const auto it = colours.find(attr.substr(9));
        color = it == colours.end() ? "" : it->second;
        return "ColorIntensity";
    }
    if (attr == "Shutter") return "ShutterStrobe";
    if (attr == "StrobeRate") return "StrobeSpeed";
    if (attr == "Gobo" || attr == "ColorWheel") return "WheelSlot";
    if (attr == "GoboRot" || attr == "PrismRot") return "WheelRotation";
    if (attr == "FogOutput" || attr == "Fog") return "FogOutput";
    if (attr == "Maintenance") return "Maintenance";
    return attr; // Pan, Tilt, Zoom, Focus, Iris, Frost, Prism, CTO, ...
}

} // namespace

const char* toString(MatchKind kind) {
    switch (kind) {
        case MatchKind::Exact: return "Exact";
        case MatchKind::Equivalent: return "Equivalent";
        case MatchKind::Similar: return "Similar";
        case MatchKind::Parametric: return "Parametric";
        case MatchKind::GenericFallback: return "GenericFallback";
        case MatchKind::None: return "None";
    }
    return "None";
}

FixtureDefinition buildParametricFixture(const MatchRequest& request) {
    FixtureDefinition f;
    f.manufacturer = request.manufacturer.empty() ? "Generic" : request.manufacturer;
    f.model = (request.model.empty() ? std::string("Parametric fixture") : request.model) +
              " (parametric)";
    f.shortName = "Parametric";
    if (request.category) f.categories.push_back(*request.category);
    f.comment = "Parametric approximation synthesised by LUMEN from the requested "
                "parameters; channel layout is conventional, not manufacturer data. "
                "Verify against the real fixture before use.";
    f.provenance.source = "LUMEN parametric synthesis";
    f.provenance.license = "CC0-1.0";
    f.provenance.original = true;

    std::vector<std::string> attrs = normalisedAttributes(request.attributes);
    if (attrs.empty()) {
        // Family defaults when only a category was requested.
        const std::string cat = lower(request.category.value_or(""));
        if (cat.find("moving") != std::string::npos)
            attrs = {"Pan", "Tilt", "Dimmer", "Shutter", "ColorAdd_R", "ColorAdd_G",
                     "ColorAdd_B", "ColorAdd_W", "Zoom"};
        else if (cat.find("strobe") != std::string::npos)
            attrs = {"Dimmer", "Shutter", "StrobeRate"};
        else if (cat.find("hazer") != std::string::npos || cat.find("smoke") != std::string::npos)
            attrs = {"FogOutput", "Speed"};
        else
            attrs = {"Dimmer", "ColorAdd_R", "ColorAdd_G", "ColorAdd_B", "ColorAdd_W"};
    }
    std::sort(attrs.begin(), attrs.end(),
              [](const std::string& a, const std::string& b) {
                  return attributeOrder(a) < attributeOrder(b);
              });
    attrs.erase(std::unique(attrs.begin(), attrs.end()), attrs.end());

    const int pixels = request.pixelCount.value_or(1);
    Mode mode;
    mode.name = "Parametric";
    if (pixels > 1) {
        PixelMatrix matrix;
        matrix.pixelCount = {pixels, 1, 1};
        for (int i = 1; i <= pixels; ++i) matrix.pixelKeys.push_back(std::to_string(i));
        f.matrix = matrix;
        // Global (non-pixel) attributes first, then per-pixel colour.
        std::vector<std::string> global, perPixel;
        for (const auto& a : attrs)
            (a.rfind("ColorAdd_", 0) == 0 ? perPixel : global).push_back(a);
        if (perPixel.empty()) perPixel = {"ColorAdd_R", "ColorAdd_G", "ColorAdd_B"};
        for (const auto& a : global) {
            std::string color;
            Channel ch = makeChannel(a, a, functionTypeForAttribute(a, color), color);
            f.channels[ch.key] = ch;
            mode.channels.push_back(ch.key);
        }
        for (int p = 1; p <= pixels; ++p)
            for (const auto& a : perPixel) {
                std::string color;
                Channel ch = makeChannel(a + " " + std::to_string(p), a,
                                         functionTypeForAttribute(a, color), color);
                ch.pixelKey = std::to_string(p);
                f.channels[ch.key] = ch;
                mode.channels.push_back(ch.key);
            }
    } else {
        for (const auto& a : attrs) {
            std::string color;
            Channel ch = makeChannel(a, a, functionTypeForAttribute(a, color), color);
            if (a == "Pan" || a == "Tilt") { // 16-bit position by convention
                ch.fineChannelAliases = {a + " fine"};
                ch.resolutionBits = 16;
                Channel fine;
                fine.key = a + " fine";
                fine.attribute = a;
                fine.fineOf = a;
                f.channels[fine.key] = fine;
                f.channels[ch.key] = ch;
                mode.channels.push_back(ch.key);
                mode.channels.push_back(fine.key);
            } else {
                f.channels[ch.key] = ch;
                mode.channels.push_back(ch.key);
            }
        }
    }
    // Pad with NoFunction slots to the requested footprint, never truncate
    // requested attributes to fit it.
    if (request.footprint) {
        int n = 1;
        while (mode.footprint() < *request.footprint) {
            const std::string key = "Unused " + std::to_string(n++);
            f.channels[key] = makeChannel(key, "NoFunction", "NoFunction");
            mode.channels.push_back(key);
        }
    }
    f.modes.push_back(std::move(mode));
    deriveOpticsAndEmitters(f);
    return f;
}

MatchResult matchModel(const std::vector<FixtureDefinition>& library,
                       const MatchRequest& request) {
    MatchResult result;
    const std::vector<std::string> wanted = normalisedAttributes(request.attributes);

    struct Scored {
        const FixtureDefinition* fixture;
        ModeFit fit;
        double nameScore = 0;   // manufacturer+model similarity
        double layoutScore = 0; // attribute coverage + footprint
        bool exactName = false;
        bool categoryOk = false;
    };
    std::vector<Scored> scored;
    for (const auto& f : library) {
        Scored s;
        s.fixture = &f;
        s.fit = bestMode(f, request, wanted);
        const double manSim = request.manufacturer.empty()
                                  ? 0.5
                                  : nameSimilarity(request.manufacturer, f.manufacturer);
        const double modelSim =
            request.model.empty() ? 0.5 : nameSimilarity(request.model, f.model);
        s.nameScore = 0.4 * manSim + 0.6 * modelSim;
        s.exactName = sameName(request.manufacturer, f.manufacturer) &&
                      sameName(request.model, f.model) && !request.model.empty();
        s.layoutScore = s.fit.attributeCoverage;
        if (request.footprint) s.layoutScore = 0.7 * s.layoutScore + (s.fit.footprintMatch ? 0.3 : 0.0);
        s.categoryOk = !request.category || categoryMatches(f, *request.category);
        scored.push_back(std::move(s));
    }
    const auto total = [](const Scored& s) { return 0.55 * s.nameScore + 0.45 * s.layoutScore; };
    std::stable_sort(scored.begin(), scored.end(),
                     [&](const Scored& a, const Scored& b) { return total(a) > total(b); });

    const auto fillFrom = [&](const Scored& s, MatchKind kind, double score) {
        result.kind = kind;
        result.fixture = s.fixture;
        result.modeName = s.fit.mode ? s.fit.mode->name : "";
        result.score = score;
        result.isApproximate = kind != MatchKind::Exact;
        if (request.modeName && s.fit.mode && s.fit.mode->name != *request.modeName &&
            s.fit.mode->shortName != *request.modeName)
            result.differences.push_back("requested mode '" + *request.modeName +
                                         "' not present; using '" + s.fit.mode->name + "'");
        if (request.footprint && s.fit.mode && s.fit.mode->footprint() != *request.footprint)
            result.differences.push_back("footprint " + std::to_string(s.fit.mode->footprint()) +
                                         "ch instead of requested " +
                                         std::to_string(*request.footprint) + "ch");
        for (const auto& missing : s.fit.missingAttributes)
            result.differences.push_back("requested attribute " + missing + " not available");
        if (!wanted.empty())
            for (const auto& extra : s.fit.extraAttributes)
                result.differences.push_back("extra attribute " + extra + " not in request");
        if (request.pixelCount) {
            const int have = s.fixture->matrix ? s.fixture->matrix->pixelTotal() : 0;
            if (have != *request.pixelCount)
                result.differences.push_back("pixel count " + std::to_string(have) +
                                             " instead of requested " +
                                             std::to_string(*request.pixelCount));
        }
    };

    // 1. Exact: same manufacturer and model; mode/footprint disagreements
    //    are declared but do not demote identity.
    for (const auto& s : scored) {
        if (!s.exactName) continue;
        fillFrom(s, MatchKind::Exact, 1.0);
        result.explanations.push_back("manufacturer and model match exactly: " +
                                      s.fixture->displayName());
        if (!result.differences.empty()) {
            result.isApproximate = true;
            result.approximation =
                "Exact model, but the requested mode/footprint/attributes differ as listed.";
        }
        return result;
    }

    // 2. Equivalent: different model, but every requested attribute present,
    //    footprint equal (when requested) and no extra attributes.
    if (!wanted.empty() || request.footprint) {
        for (const auto& s : scored) {
            const bool footprintOk = !request.footprint || s.fit.footprintMatch;
            const bool pixelsOk = !request.pixelCount ||
                                  (s.fixture->matrix &&
                                   s.fixture->matrix->pixelTotal() == *request.pixelCount);
            if (s.fit.attributeCoverage >= 1.0 && footprintOk && pixelsOk &&
                s.fit.extraAttributes.empty()) {
                fillFrom(s, MatchKind::Equivalent, 0.9);
                result.approximation =
                    "Equivalent layout: '" + s.fixture->displayName() +
                    "' is not the requested '" +
                    (request.manufacturer + " " + request.model) +
                    "', but exposes the same attributes" +
                    (request.footprint ? " at the same footprint" : "") +
                    ". DMX channel order and value ranges may differ.";
                result.explanations.push_back("all requested attributes present, no extras");
                return result;
            }
        }
    }

    // 3. Similar: strong name and/or layout resemblance.
    if (!scored.empty()) {
        const Scored& best = scored.front();
        const bool strongName = best.nameScore >= 0.65;
        const bool strongLayout = best.layoutScore >= 0.75 && best.categoryOk;
        if (strongName || strongLayout) {
            fillFrom(best, MatchKind::Similar, std::clamp(total(best), 0.0, 0.89));
            result.approximation =
                "Similar fixture substituted: '" + best.fixture->displayName() +
                "' instead of requested '" + (request.manufacturer + " " + request.model) +
                "'. Differences are listed; verify channel layout and ranges.";
            if (strongName) result.explanations.push_back("manufacturer/model name is similar");
            if (strongLayout) result.explanations.push_back("channel layout largely overlaps");
            return result;
        }
    }

    // 4. Parametric synthesis from the requested parameters.
    if (request.allowParametric && (!wanted.empty() || request.category || request.pixelCount)) {
        result.kind = MatchKind::Parametric;
        result.generated = buildParametricFixture(request);
        result.modeName = result.generated->modes.front().name;
        result.score = 0.5;
        result.isApproximate = true;
        result.approximation =
            "Parametric approximation: no library model matched '" +
            (request.manufacturer + " " + request.model) +
            "', so a definition was synthesised from the requested parameters with a "
            "conventional channel order. It is NOT manufacturer data.";
        result.differences.push_back("channel order, ranges and physical data are assumed");
        result.explanations.push_back("synthesised from requested attributes/category/pixels");
        return result;
    }

    // 5. Generic fallback: bundled generic of the right family, else a
    //    minimal synthesised generic.
    if (request.allowGenericFallback) {
        const Scored* generic = nullptr;
        for (const auto& s : scored) {
            const bool isGeneric = s.fixture->provenance.original ||
                                   lower(s.fixture->manufacturer).find("generic") != std::string::npos ||
                                   lower(s.fixture->manufacturer).find("lumen") != std::string::npos;
            if (isGeneric && s.categoryOk) { generic = &s; break; }
        }
        if (generic) {
            fillFrom(*generic, MatchKind::GenericFallback, 0.35);
            result.approximation =
                "Generic fallback: '" + generic->fixture->displayName() +
                "' stands in for requested '" + (request.manufacturer + " " + request.model) +
                "'. Only basic control should be assumed.";
            result.explanations.push_back("bundled generic definition of the requested family");
            return result;
        }
        MatchRequest minimal = request;
        if (minimal.attributes.empty()) minimal.attributes = {"Dimmer"};
        result.kind = MatchKind::GenericFallback;
        result.generated = buildParametricFixture(minimal);
        result.generated->model = "Generic fixture (fallback)";
        result.modeName = result.generated->modes.front().name;
        result.score = 0.2;
        result.isApproximate = true;
        result.approximation =
            "Generic fallback: minimal synthesised definition for requested '" +
            (request.manufacturer + " " + request.model) + "'; no library fixture matched.";
        result.differences.push_back("only the requested/basic attributes are present");
        return result;
    }

    result.kind = MatchKind::None;
    result.approximation = "No match found and fallbacks are disabled.";
    return result;
}

} // namespace lumen::fixtures

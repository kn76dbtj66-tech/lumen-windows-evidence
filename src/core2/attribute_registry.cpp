#include "lumen/core2/attribute_registry.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>

namespace lumen::core2 {
namespace {

std::string lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}
std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}

// Damerau-Levenshtein (adjacent transposition = one typo: "pna" -> "pan").
// Inputs are short vocabulary keys, so the full matrix is fine.
std::size_t editDistance(const std::string& a, const std::string& b) {
    const std::size_t n = a.size(), m = b.size();
    std::vector<std::vector<std::size_t>> d(n + 1, std::vector<std::size_t>(m + 1));
    for (std::size_t i = 0; i <= n; ++i) d[i][0] = i;
    for (std::size_t j = 0; j <= m; ++j) d[0][j] = j;
    for (std::size_t i = 1; i <= n; ++i)
        for (std::size_t j = 1; j <= m; ++j) {
            const std::size_t sub = d[i - 1][j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1);
            d[i][j] = std::min({d[i - 1][j] + 1, d[i][j - 1] + 1, sub});
            if (i > 1 && j > 1 && a[i - 1] == b[j - 2] && a[i - 2] == b[j - 1])
                d[i][j] = std::min(d[i][j], d[i - 2][j - 2] + 1);
        }
    return d[n][m];
}

bool byEncoderOrder(const AttributeDef& a, const AttributeDef& b) {
    if (familyOrder(a.family) != familyOrder(b.family))
        return familyOrder(a.family) < familyOrder(b.family);
    if (a.sortOrder != b.sortOrder) return a.sortOrder < b.sortOrder;
    return lower(a.name) < lower(b.name);
}

} // namespace

std::string toString(AttributeFamily family) {
    switch (family) {
        case AttributeFamily::Intensity: return "Intensity";
        case AttributeFamily::Position: return "Position";
        case AttributeFamily::Color: return "Color";
        case AttributeFamily::Beam: return "Beam";
        case AttributeFamily::Effect: return "Effect";
        case AttributeFamily::Control: return "Control";
        case AttributeFamily::Generic: return "Generic";
    }
    return "Generic";
}

std::optional<AttributeFamily> familyFromString(const std::string& text) {
    const std::string t = lower(trim(text));
    for (auto f : {AttributeFamily::Intensity, AttributeFamily::Position, AttributeFamily::Color,
                   AttributeFamily::Beam, AttributeFamily::Effect, AttributeFamily::Control,
                   AttributeFamily::Generic})
        if (lower(toString(f)) == t) return f;
    if (t == "colour") return AttributeFamily::Color;
    return std::nullopt;
}

int familyOrder(AttributeFamily family) {
    switch (family) {
        case AttributeFamily::Intensity: return 0;
        case AttributeFamily::Position: return 1;
        case AttributeFamily::Color: return 2;
        case AttributeFamily::Beam: return 3;
        case AttributeFamily::Effect: return 4;
        case AttributeFamily::Control: return 5;
        case AttributeFamily::Generic: return 6;
    }
    return 6;
}

std::string toString(AttributeUnit unit) {
    switch (unit) {
        case AttributeUnit::None: return "";
        case AttributeUnit::Percent: return "%";
        case AttributeUnit::Degree: return "deg";
        case AttributeUnit::Hertz: return "Hz";
        case AttributeUnit::Kelvin: return "K";
        case AttributeUnit::Rpm: return "rpm";
        case AttributeUnit::Millimetre: return "mm";
    }
    return "";
}

std::optional<AttributeUnit> unitFromString(const std::string& text) {
    const std::string t = lower(trim(text));
    if (t.empty() || t == "none") return AttributeUnit::None;
    if (t == "%" || t == "percent" || t == "pct") return AttributeUnit::Percent;
    if (t == "deg" || t == "degree" || t == "degrees" || t == "\xC2\xB0") return AttributeUnit::Degree;
    if (t == "hz" || t == "hertz") return AttributeUnit::Hertz;
    if (t == "k" || t == "kelvin") return AttributeUnit::Kelvin;
    if (t == "rpm") return AttributeUnit::Rpm;
    if (t == "mm" || t == "millimetre" || t == "millimeter") return AttributeUnit::Millimetre;
    return std::nullopt;
}

std::string toString(MergeMode mode) { return mode == MergeMode::Htp ? "HTP" : "LTP"; }

std::string attributeKey(const std::string& nameOrAlias) {
    std::string key;
    key.reserve(nameOrAlias.size());
    for (unsigned char c : nameOrAlias)
        if (std::isalnum(c)) key += static_cast<char>(std::tolower(c));
    return key;
}

std::string normalizeAttributeName(const std::string& raw) {
    std::string out;
    bool pendingSep = false;
    for (unsigned char c : trim(raw)) {
        if (std::isalnum(c)) {
            if (pendingSep && !out.empty()) out += '_';
            pendingSep = false;
            out += static_cast<char>(c);
        } else {
            pendingSep = true;
        }
    }
    return out;
}

bool isValidAttributeName(const std::string& name) {
    if (name.empty() || name.size() > 48) return false;
    if (!std::isalpha(static_cast<unsigned char>(name.front()))) return false;
    return std::all_of(name.begin(), name.end(), [](unsigned char c) {
        return std::isalnum(c) || c == '_';
    });
}

std::vector<std::string> AttributeRegistry::validateDef(const AttributeDef& def) {
    std::vector<std::string> errors;
    if (!isValidAttributeName(def.name))
        errors.push_back("invalid attribute name '" + def.name +
                         "' (letters/digits/underscore, must start with a letter)");
    if (!std::isfinite(def.defaultNormalized) || def.defaultNormalized < 0.0 ||
        def.defaultNormalized > 1.0)
        errors.push_back("default for '" + def.name + "' must be within 0..1");
    if (def.bipolar && std::abs(def.defaultNormalized - 0.5) > 1e-9)
        errors.push_back("bipolar attribute '" + def.name + "' must default to 0.5 (centre)");
    if (def.hasPhysicalRange) {
        if (!std::isfinite(def.physicalMin) || !std::isfinite(def.physicalMax))
            errors.push_back("physical range for '" + def.name + "' must be finite");
        else if (!(def.physicalMin < def.physicalMax))
            errors.push_back("physical range for '" + def.name + "' must have min < max");
    }
    std::set<std::string> seen{attributeKey(def.name)};
    for (const auto& alias : def.aliases) {
        const std::string key = attributeKey(alias);
        if (key.empty())
            errors.push_back("empty alias on '" + def.name + "'");
        else if (!seen.insert(key).second)
            errors.push_back("alias '" + alias + "' duplicates the name or another alias of '" +
                             def.name + "'");
    }
    return errors;
}

Result AttributeRegistry::registerAttribute(AttributeDef def, bool replace) {
    if (def.displayName.empty()) def.displayName = def.name;
    if (def.encoderGroup.empty()) def.encoderGroup = toString(def.family);
    if (auto errors = validateDef(def); !errors.empty()) return Result::fail(errors.front());

    const std::string nameKey = attributeKey(def.name);
    std::size_t existing = defs_.size();
    for (std::size_t i = 0; i < defs_.size(); ++i) {
        const bool isSelf = attributeKey(defs_[i].name) == nameKey;
        if (isSelf) {
            existing = i;
            if (!replace)
                return Result::fail("attribute '" + defs_[i].name + "' is already registered");
            continue; // replacing: own old aliases are free to reuse
        }
        if (attributeKey(defs_[i].name) == nameKey)
            return Result::fail("name collides with '" + defs_[i].name + "'");
        for (const auto& alias : defs_[i].aliases)
            if (attributeKey(alias) == nameKey)
                return Result::fail("name '" + def.name + "' is an alias of '" + defs_[i].name + "'");
        for (const auto& alias : def.aliases) {
            const std::string key = attributeKey(alias);
            if (attributeKey(defs_[i].name) == key)
                return Result::fail("alias '" + alias + "' collides with attribute '" +
                                    defs_[i].name + "'");
            for (const auto& other : defs_[i].aliases)
                if (attributeKey(other) == key)
                    return Result::fail("alias '" + alias + "' is already used by '" +
                                        defs_[i].name + "'");
        }
    }
    if (existing < defs_.size()) {
        def.builtin = defs_[existing].builtin; // replacement cannot shed protection
        defs_[existing] = std::move(def);
    } else {
        defs_.push_back(std::move(def));
    }
    return Result::success();
}

Result AttributeRegistry::unregisterAttribute(const std::string& nameOrAlias, bool force) {
    const AttributeDef* def = find(nameOrAlias);
    if (!def) return Result::fail("unknown attribute '" + nameOrAlias + "'");
    if (def->builtin && !force)
        return Result::fail("builtin attribute '" + def->name + "' cannot be removed");
    const std::string name = def->name;
    defs_.erase(std::remove_if(defs_.begin(), defs_.end(),
                               [&](const AttributeDef& d) { return d.name == name; }),
                defs_.end());
    return Result::success();
}

void AttributeRegistry::clearUserAttributes() {
    defs_.erase(std::remove_if(defs_.begin(), defs_.end(),
                               [](const AttributeDef& d) { return !d.builtin; }),
                defs_.end());
}
void AttributeRegistry::clear() { defs_.clear(); }

const AttributeDef* AttributeRegistry::find(const std::string& nameOrAlias) const {
    const std::string key = attributeKey(nameOrAlias);
    if (key.empty()) return nullptr;
    for (const auto& def : defs_)
        if (attributeKey(def.name) == key) return &def;
    for (const auto& def : defs_)
        for (const auto& alias : def.aliases)
            if (attributeKey(alias) == key) return &def;
    return nullptr;
}

std::optional<std::string> AttributeRegistry::canonicalName(const std::string& nameOrAlias) const {
    if (const AttributeDef* def = find(nameOrAlias)) return def->name;
    return std::nullopt;
}

std::vector<AttributeDef> AttributeRegistry::all() const {
    auto out = defs_;
    std::sort(out.begin(), out.end(), byEncoderOrder);
    return out;
}

std::vector<AttributeDef> AttributeRegistry::byFamily(AttributeFamily family) const {
    std::vector<AttributeDef> out;
    for (const auto& def : all())
        if (def.family == family) out.push_back(def);
    return out;
}

std::vector<AttributeFamily> AttributeRegistry::familiesPresent() const {
    std::vector<AttributeFamily> out;
    for (const auto& def : all())
        if (std::find(out.begin(), out.end(), def.family) == out.end()) out.push_back(def.family);
    return out;
}

std::vector<AttributeDef> AttributeRegistry::search(const std::string& query) const {
    const std::string q = lower(trim(query));
    if (q.empty()) return all();
    std::vector<AttributeDef> out;
    for (const auto& def : all()) {
        bool hit = lower(def.name).find(q) != std::string::npos ||
                   lower(def.displayName).find(q) != std::string::npos ||
                   lower(def.description).find(q) != std::string::npos;
        for (const auto& alias : def.aliases)
            hit = hit || lower(alias).find(q) != std::string::npos;
        if (hit) out.push_back(def);
    }
    return out;
}

std::vector<std::string> AttributeRegistry::suggest(const std::string& input,
                                                    std::size_t maxResults) const {
    const std::string key = attributeKey(input);
    if (key.empty() || maxResults == 0) return {};
    struct Candidate { std::size_t distance; std::string name; };
    std::vector<Candidate> candidates;
    for (const auto& def : defs_) {
        std::size_t best = editDistance(key, attributeKey(def.name));
        for (const auto& alias : def.aliases)
            best = std::min(best, editDistance(key, attributeKey(alias)));
        // Honest threshold: allow ~1 typo per 3 characters, at least 1.
        const std::size_t allowed = std::max<std::size_t>(1, key.size() / 3);
        if (best > 0 && best <= allowed) candidates.push_back({best, def.name});
    }
    std::sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        return a.distance != b.distance ? a.distance < b.distance : a.name < b.name;
    });
    std::vector<std::string> out;
    for (const auto& c : candidates) {
        if (out.size() >= maxResults) break;
        out.push_back(c.name);
    }
    return out;
}

AttributeRegistry makeDefaultRegistry() {
    AttributeRegistry reg;
    int order = 0;
    auto add = [&](AttributeDef def) {
        def.builtin = true;
        def.sortOrder = order++;
        reg.registerAttribute(std::move(def)); // builtins are valid by construction; tests assert size
    };
    using F = AttributeFamily;
    using U = AttributeUnit;
    auto base = [](const char* name, const char* display, F family, U unit) {
        AttributeDef d;
        d.name = name; d.displayName = display; d.family = family; d.unit = unit;
        return d;
    };
    auto ranged = [](AttributeDef d, double lo, double hi) {
        d.hasPhysicalRange = true; d.physicalMin = lo; d.physicalMax = hi;
        return d;
    };

    // Intensity
    { auto d = ranged(base("Dimmer", "Dimmer", F::Intensity, U::Percent), 0, 100);
      d.merge = MergeMode::Htp; d.aliases = {"intensity", "level"};
      d.description = "Overall intensity"; add(d); }
    { auto d = base("Shutter", "Shutter", F::Intensity, U::Percent);
      d.defaultNormalized = 1.0; d.aliases = {"shutter open"};
      d.description = "Shutter open amount (1 = fully open)"; add(d); }
    { auto d = ranged(base("Strobe", "Strobe", F::Intensity, U::Hertz), 0, 25);
      d.aliases = {"strobe rate"}; d.description = "Strobe rate"; add(d); }

    // Position (bipolar, centre default)
    { auto d = ranged(base("Pan", "Pan", F::Position, U::Degree), -270, 270);
      d.bipolar = true; d.defaultNormalized = 0.5; add(d); }
    { auto d = ranged(base("Tilt", "Tilt", F::Position, U::Degree), -135, 135);
      d.bipolar = true; d.defaultNormalized = 0.5; add(d); }
    { auto d = base("PanRot", "Pan Rotate", F::Position, U::Rpm);
      d.wrap = true; d.aliases = {"pan rotation"}; add(d); }
    { auto d = base("TiltRot", "Tilt Rotate", F::Position, U::Rpm);
      d.wrap = true; d.aliases = {"tilt rotation"}; add(d); }
    { auto d = base("PositionSpeed", "Position Speed", F::Position, U::Percent);
      d.defaultNormalized = 1.0; d.aliases = {"pt speed", "movement speed"}; add(d); }

    // Colour: additive components (HTP so colour mixing stacks like light)
    struct Comp { const char* name; const char* display; const char* alias; };
    for (auto c : {Comp{"ColorAdd_R", "Red", "red"}, Comp{"ColorAdd_G", "Green", "green"},
                   Comp{"ColorAdd_B", "Blue", "blue"}, Comp{"ColorAdd_W", "White", "white"},
                   Comp{"ColorAdd_A", "Amber", "amber"}, Comp{"ColorAdd_UV", "UV", "uv"},
                   Comp{"ColorAdd_C", "Cyan", "cyan add"}, Comp{"ColorAdd_M", "Magenta", "magenta add"},
                   Comp{"ColorAdd_Y", "Yellow", "yellow add"},
                   Comp{"ColorAdd_WW", "Warm White", "warm white"},
                   Comp{"ColorAdd_CW", "Cool White", "cool white"},
                   Comp{"ColorAdd_L", "Lime", "lime"}, Comp{"ColorAdd_P", "Pink", "pink"}}) {
        auto d = ranged(base(c.name, c.display, F::Color, U::Percent), 0, 100);
        d.merge = MergeMode::Htp; d.aliases = {c.alias}; d.encoderGroup = "Color Mix";
        add(d);
    }
    for (auto c : {Comp{"ColorSub_C", "Cyan Flag", "cyan"}, Comp{"ColorSub_M", "Magenta Flag", "magenta"},
                   Comp{"ColorSub_Y", "Yellow Flag", "yellow"}}) {
        auto d = ranged(base(c.name, c.display, F::Color, U::Percent), 0, 100);
        d.aliases = {c.alias}; d.encoderGroup = "Color Flags"; add(d);
    }
    { auto d = ranged(base("CTO", "CTO", F::Color, U::Kelvin), 2700, 6500);
      d.aliases = {"color temperature orange", "colour temperature orange"}; add(d); }
    { auto d = ranged(base("CTC", "CTC", F::Color, U::Kelvin), 2700, 6500);
      d.aliases = {"color temperature correction"}; add(d); }
    { auto d = base("ColorWheel", "Color Wheel", F::Color, U::None);
      d.aliases = {"colour wheel", "color"}; add(d); }
    { auto d = base("ColorWheelRot", "Color Wheel Rotate", F::Color, U::Rpm);
      d.wrap = true; add(d); }
    { auto d = base("ColorWheel2", "Color Wheel 2", F::Color, U::None); add(d); }
    { auto d = ranged(base("Hue", "Hue", F::Color, U::Degree), 0, 360);
      d.wrap = true; d.encoderGroup = "Color Mix"; add(d); }
    { auto d = ranged(base("Saturation", "Saturation", F::Color, U::Percent), 0, 100);
      d.encoderGroup = "Color Mix"; add(d); }

    // Beam
    { auto d = ranged(base("Zoom", "Zoom", F::Beam, U::Degree), 5, 50);
      d.aliases = {"beam angle"}; add(d); }
    { auto d = base("Focus", "Focus", F::Beam, U::Percent); d.defaultNormalized = 0.5; add(d); }
    { auto d = base("Iris", "Iris", F::Beam, U::Percent); d.defaultNormalized = 1.0; add(d); }
    { auto d = base("Frost", "Frost", F::Beam, U::Percent); add(d); }
    { auto d = base("Gobo", "Gobo", F::Beam, U::None); d.aliases = {"gobo wheel", "gobo1"}; add(d); }
    { auto d = base("GoboRot", "Gobo Rotate", F::Beam, U::Rpm);
      d.wrap = true; d.aliases = {"gobo rotation", "gobo1 rotation"}; add(d); }
    { auto d = base("Gobo2", "Gobo 2", F::Beam, U::None); add(d); }
    { auto d = base("Gobo2Rot", "Gobo 2 Rotate", F::Beam, U::Rpm); d.wrap = true; add(d); }
    { auto d = base("Prism", "Prism", F::Beam, U::None); d.aliases = {"prism1"}; add(d); }
    { auto d = base("PrismRot", "Prism Rotate", F::Beam, U::Rpm);
      d.wrap = true; d.aliases = {"prism rotation", "prism1 rotation"}; add(d); }
    { auto d = base("AnimationWheel", "Animation Wheel", F::Beam, U::None); add(d); }
    { auto d = base("AnimationRot", "Animation Rotate", F::Beam, U::Rpm); d.wrap = true; add(d); }
    for (int i = 1; i <= 4; ++i) {
        auto d = base(("Blade" + std::to_string(i)).c_str(), ("Blade " + std::to_string(i)).c_str(),
                      F::Beam, U::Percent);
        d.defaultNormalized = 1.0; d.encoderGroup = "Framing"; add(d);
    }
    { auto d = base("BladeRot", "Framing Rotate", F::Beam, U::Degree);
      d.bipolar = true; d.defaultNormalized = 0.5; d.encoderGroup = "Framing";
      d.aliases = {"framing rotation"}; add(d); }

    // Effect / Control / Generic
    { auto d = base("EffectSelect", "Effect Select", F::Effect, U::None); add(d); }
    { auto d = ranged(base("EffectSpeed", "Effect Speed", F::Effect, U::Hertz), 0, 10);
      d.aliases = {"fx speed"}; add(d); }
    { auto d = base("Macro", "Macro", F::Effect, U::None); add(d); }
    { auto d = base("Speed", "Speed", F::Effect, U::Percent); d.defaultNormalized = 0.5; add(d); }
    { auto d = base("Control", "Control", F::Control, U::None);
      d.invertable = false; d.aliases = {"fixture control"}; add(d); }
    { auto d = base("Reset", "Reset", F::Control, U::None); d.invertable = false; add(d); }
    { auto d = base("LampControl", "Lamp Control", F::Control, U::None);
      d.invertable = false; d.aliases = {"lamp on off"}; add(d); }
    { auto d = base("FanSpeed", "Fan Speed", F::Control, U::Percent); add(d); }
    { auto d = base("Generic", "Generic", F::Generic, U::Percent); add(d); }
    return reg;
}

} // namespace lumen::core2

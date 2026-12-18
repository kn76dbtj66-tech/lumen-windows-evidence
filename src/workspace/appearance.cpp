// Themes (Photon identity), density/motion profiles, accessibility settings,
// and the aggregate versioned WorkspaceSettings persistence (atomic file save).
#include "lumen/workspace/workspace.hpp"
#include "json_util.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace lumen::workspace {
using namespace detail;

const char* toString(Density d) {
    switch (d) {
    case Density::Compact: return "compact";
    case Density::Comfortable: return "comfortable";
    case Density::Touch: return "touch";
    }
    return "comfortable";
}
const char* toString(Motion m) {
    switch (m) {
    case Motion::Full: return "full";
    case Motion::Reduced: return "reduced";
    case Motion::None: return "none";
    }
    return "full";
}
std::optional<Density> densityFromString(const std::string& s) {
    if (s == "compact") return Density::Compact;
    if (s == "comfortable") return Density::Comfortable;
    if (s == "touch") return Density::Touch;
    return std::nullopt;
}
std::optional<Motion> motionFromString(const std::string& s) {
    if (s == "full") return Motion::Full;
    if (s == "reduced") return Motion::Reduced;
    if (s == "none") return Motion::None;
    return std::nullopt;
}

bool isHexColor(const std::string& s) {
    if (s.size() != 7 || s[0] != '#') return false;
    return std::all_of(s.begin() + 1, s.end(),
                       [](unsigned char c) { return std::isxdigit(c); });
}
namespace {
bool rgbOf(const std::string& hex, double& r, double& g, double& b) {
    if (!isHexColor(hex)) return false;
    auto chan = [&](int i) { return std::stoi(hex.substr(i, 2), nullptr, 16) / 255.0; };
    r = chan(1); g = chan(3); b = chan(5);
    return true;
}
double luminance(const std::string& hex) {
    double r, g, b;
    if (!rgbOf(hex, r, g, b)) return -1;
    auto lin = [](double c) { return c <= 0.03928 ? c / 12.92 : std::pow((c + 0.055) / 1.055, 2.4); };
    return 0.2126 * lin(r) + 0.7152 * lin(g) + 0.0722 * lin(b);
}
} // namespace
double contrastRatio(const std::string& hexA, const std::string& hexB) {
    double la = luminance(hexA), lb = luminance(hexB);
    if (la < 0 || lb < 0) return 0;
    double hi = std::max(la, lb), lo = std::min(la, lb);
    return (hi + 0.05) / (lo + 0.05);
}

std::vector<Theme> builtInThemes() {
    Theme dark; // Photon defaults from struct
    Theme light;
    light.id = "photon-light"; light.name = "Photon Light"; light.dark = false;
    light.background = "#f4f5fa"; light.surface = "#ffffff"; light.text = "#16182b";
    light.mutedText = "#565d75"; light.accent = "#4f46e5"; light.accentAlt = "#0284c7";
    Theme contrast;
    contrast.id = "photon-contrast"; contrast.name = "Photon High Contrast";
    contrast.background = "#000000"; contrast.surface = "#0a0a12"; contrast.text = "#ffffff";
    contrast.mutedText = "#d6dae8"; contrast.accent = "#a5b4fc"; contrast.accentAlt = "#67e8f9";
    contrast.danger = "#fb7185"; contrast.warning = "#fbbf24"; contrast.ok = "#6ee7b7";
    Theme red; // night / FOH friendly: deep red, preserves dark adaptation
    red.id = "stage-red"; red.name = "Stage Red (Night)";
    red.background = "#14060a"; red.surface = "#200a10"; red.text = "#ffd9de";
    red.mutedText = "#c98a94"; red.accent = "#f43f5e"; red.accentAlt = "#fb923c";
    return {dark, light, contrast, red};
}
std::optional<Theme> themeById(const std::string& id) {
    for (const auto& t : builtInThemes())
        if (t.id == id) return t;
    return std::nullopt;
}
std::vector<std::string> Theme::validate() const {
    std::vector<std::string> problems;
    const std::pair<const char*, const std::string*> fields[] = {
        {"background", &background}, {"surface", &surface}, {"text", &text},
        {"mutedText", &mutedText}, {"accent", &accent}, {"accentAlt", &accentAlt},
        {"danger", &danger}, {"warning", &warning}, {"ok", &ok}};
    for (const auto& [name, value] : fields)
        if (!isHexColor(*value))
            problems.push_back(std::string(name) + " is not a #rrggbb color: " + *value);
    if (problems.empty()) {
        if (contrastRatio(text, background) < 4.5)
            problems.push_back("text/background contrast below WCAG AA 4.5:1");
        if (contrastRatio(text, surface) < 4.5)
            problems.push_back("text/surface contrast below WCAG AA 4.5:1");
        if (contrastRatio(mutedText, background) < 3.0)
            problems.push_back("muted text contrast below 3:1");
        if (contrastRatio(accent, background) < 3.0)
            problems.push_back("accent contrast below 3:1 (UI components)");
    }
    return problems;
}

DensityMetrics metricsFor(Density d) {
    switch (d) {
    case Density::Compact: return {28, 6, 0.92, 32, 16};
    case Density::Comfortable: return {36, 10, 1.0, 40, 20};
    case Density::Touch: return {48, 14, 1.08, 48, 24}; // >=44px targets
    }
    return {36, 10, 1.0, 40, 20};
}
MotionProfile motionProfileFor(Motion m) {
    switch (m) {
    case Motion::Full: return {Motion::Full, 180, 240, 90, true, true};
    case Motion::Reduced: return {Motion::Reduced, 60, 80, 0, false, false};
    case Motion::None: return {Motion::None, 0, 0, 0, false, false};
    }
    return {Motion::Full, 180, 240, 90, true, true};
}

// ------------------------------------------------------------- accessibility
std::vector<std::string> AccessibilitySettings::sanitize() {
    std::vector<std::string> fixes;
    auto clampD = [&](double& v, double lo, double hi, const char* what) {
        double c = std::clamp(v, lo, hi);
        if (c != v) { v = c; fixes.push_back(std::string(what) + " clamped"); }
    };
    clampD(fontScale, 0.8, 2.0, "font scale");
    clampD(focusRingWidthPx, 1.0, 6.0, "focus ring width");
    clampD(cursorScale, 1.0, 3.0, "cursor scale");
    int verb = std::clamp(screenReaderVerbosity, 0, 2);
    if (verb != screenReaderVerbosity) { screenReaderVerbosity = verb; fixes.push_back("verbosity clamped"); }
    if (screenReaderVerbosity > 0 && !screenReaderHints) {
        // verbosity implies hints; keep user's explicit off only at verbosity 0
    }
    return fixes;
}
std::string AccessibilitySettings::toJson() const {
    Value::Object o;
    o.emplace_back("fontScale", Value(fontScale));
    o.emplace_back("highContrast", Value(highContrast));
    o.emplace_back("colorVision", Value(static_cast<int>(colorVision)));
    o.emplace_back("colorSafeStatusIcons", Value(colorSafeStatusIcons));
    o.emplace_back("focusRingWidthPx", Value(focusRingWidthPx));
    o.emplace_back("keyboardNavigation", Value(keyboardNavigation));
    o.emplace_back("screenReaderHints", Value(screenReaderHints));
    o.emplace_back("screenReaderVerbosity", Value(screenReaderVerbosity));
    o.emplace_back("reduceMotion", Value(reduceMotion));
    o.emplace_back("reduceFlashing", Value(reduceFlashing));
    o.emplace_back("captionsForAudioCues", Value(captionsForAudioCues));
    o.emplace_back("largeTargets", Value(largeTargets));
    o.emplace_back("cursorScale", Value(cursorScale));
    o.emplace_back("confirmDestructive", Value(confirmDestructive));
    return Value(std::move(o)).dump(true);
}
AccessibilitySettings AccessibilitySettings::fromJson(const std::string& text, std::string* error) {
    auto parsed = lumen::core::json::parse(text);
    AccessibilitySettings a;
    if (!parsed.ok || !parsed.value.isObject()) {
        if (error) *error = parsed.ok ? "accessibility JSON is not an object" : parsed.error;
        return a;
    }
    const Value& o = parsed.value;
    a.fontScale = getD(o, "fontScale", 1.0);
    a.highContrast = getB(o, "highContrast");
    a.colorVision = static_cast<ColorVision>(std::clamp(getI(o, "colorVision"), 0, 4));
    a.colorSafeStatusIcons = getB(o, "colorSafeStatusIcons", true);
    a.focusRingWidthPx = getD(o, "focusRingWidthPx", 2.0);
    a.keyboardNavigation = getB(o, "keyboardNavigation", true);
    a.screenReaderHints = getB(o, "screenReaderHints");
    a.screenReaderVerbosity = getI(o, "screenReaderVerbosity", 1);
    a.reduceMotion = getB(o, "reduceMotion");
    a.reduceFlashing = getB(o, "reduceFlashing", true);
    a.captionsForAudioCues = getB(o, "captionsForAudioCues");
    a.largeTargets = getB(o, "largeTargets");
    a.cursorScale = getD(o, "cursorScale", 1.0);
    a.confirmDestructive = getB(o, "confirmDestructive", true);
    a.sanitize();
    return a;
}

// ---------------------------------------------------------------- appearance
std::vector<std::string> AppearanceSettings::sanitize() {
    std::vector<std::string> fixes;
    if (themeId != "custom" && !themeById(themeId)) {
        themeId = "photon-dark";
        fixes.push_back("unknown theme reset to photon-dark");
    }
    if (themeId == "custom") {
        Theme fallback;
        auto fixField = [&](std::string& v, const std::string& fb, const char* what) {
            if (!isHexColor(v)) { v = fb; fixes.push_back(std::string("custom ") + what + " reset"); }
        };
        fixField(customTheme.background, fallback.background, "background");
        fixField(customTheme.surface, fallback.surface, "surface");
        fixField(customTheme.text, fallback.text, "text");
        fixField(customTheme.mutedText, fallback.mutedText, "mutedText");
        fixField(customTheme.accent, fallback.accent, "accent");
        fixField(customTheme.accentAlt, fallback.accentAlt, "accentAlt");
        fixField(customTheme.danger, fallback.danger, "danger");
        fixField(customTheme.warning, fallback.warning, "warning");
        fixField(customTheme.ok, fallback.ok, "ok");
    }
    double s = std::clamp(uiScale, 0.75, 2.0);
    if (s != uiScale) { uiScale = s; fixes.push_back("ui scale clamped"); }
    return fixes;
}
Theme AppearanceSettings::effectiveTheme(const AccessibilitySettings& a11y) const {
    if (a11y.highContrast) return themeById("photon-contrast").value_or(Theme{});
    if (themeId == "custom") return customTheme;
    return themeById(themeId).value_or(Theme{});
}
MotionProfile AppearanceSettings::effectiveMotion(const AccessibilitySettings& a11y) const {
    if (a11y.reduceMotion && motion == Motion::Full)
        return motionProfileFor(Motion::Reduced);
    return motionProfileFor(motion);
}
DensityMetrics AppearanceSettings::effectiveMetrics(const AccessibilitySettings& a11y) const {
    Density d = density;
    if (a11y.largeTargets && d != Density::Touch) d = Density::Touch;
    DensityMetrics m = metricsFor(d);
    m.rowHeightPx *= uiScale;
    m.paddingPx *= uiScale;
    m.iconPx *= uiScale;
    m.minTouchTargetPx = std::max(m.minTouchTargetPx * uiScale, a11y.largeTargets ? 44.0 : 0.0);
    m.fontScale *= uiScale * a11y.fontScale;
    return m;
}
std::string AppearanceSettings::toJson() const {
    Value::Object o;
    o.emplace_back("themeId", Value(themeId));
    Value::Object ct;
    ct.emplace_back("id", Value(customTheme.id));
    ct.emplace_back("name", Value(customTheme.name));
    ct.emplace_back("background", Value(customTheme.background));
    ct.emplace_back("surface", Value(customTheme.surface));
    ct.emplace_back("text", Value(customTheme.text));
    ct.emplace_back("mutedText", Value(customTheme.mutedText));
    ct.emplace_back("accent", Value(customTheme.accent));
    ct.emplace_back("accentAlt", Value(customTheme.accentAlt));
    ct.emplace_back("danger", Value(customTheme.danger));
    ct.emplace_back("warning", Value(customTheme.warning));
    ct.emplace_back("ok", Value(customTheme.ok));
    ct.emplace_back("dark", Value(customTheme.dark));
    o.emplace_back("customTheme", Value(std::move(ct)));
    o.emplace_back("density", Value(toString(density)));
    o.emplace_back("motion", Value(toString(motion)));
    o.emplace_back("uiScale", Value(uiScale));
    o.emplace_back("showPanelTitles", Value(showPanelTitles));
    o.emplace_back("showShortcutHints", Value(showShortcutHints));
    return Value(std::move(o)).dump(true);
}
AppearanceSettings AppearanceSettings::fromJson(const std::string& text, std::string* error) {
    auto parsed = lumen::core::json::parse(text);
    AppearanceSettings a;
    if (!parsed.ok || !parsed.value.isObject()) {
        if (error) *error = parsed.ok ? "appearance JSON is not an object" : parsed.error;
        return a;
    }
    const Value& o = parsed.value;
    a.themeId = getS(o, "themeId", "photon-dark");
    if (const Value* ct = get(o, "customTheme"); ct && ct->isObject()) {
        a.customTheme.id = getS(*ct, "id", "custom");
        a.customTheme.name = getS(*ct, "name", "Custom");
        a.customTheme.background = getS(*ct, "background", a.customTheme.background);
        a.customTheme.surface = getS(*ct, "surface", a.customTheme.surface);
        a.customTheme.text = getS(*ct, "text", a.customTheme.text);
        a.customTheme.mutedText = getS(*ct, "mutedText", a.customTheme.mutedText);
        a.customTheme.accent = getS(*ct, "accent", a.customTheme.accent);
        a.customTheme.accentAlt = getS(*ct, "accentAlt", a.customTheme.accentAlt);
        a.customTheme.danger = getS(*ct, "danger", a.customTheme.danger);
        a.customTheme.warning = getS(*ct, "warning", a.customTheme.warning);
        a.customTheme.ok = getS(*ct, "ok", a.customTheme.ok);
        a.customTheme.dark = getB(*ct, "dark", true);
    }
    a.density = densityFromString(getS(o, "density")).value_or(Density::Comfortable);
    a.motion = motionFromString(getS(o, "motion")).value_or(Motion::Full);
    a.uiScale = getD(o, "uiScale", 1.0);
    a.showPanelTitles = getB(o, "showPanelTitles", true);
    a.showShortcutHints = getB(o, "showShortcutHints", true);
    a.sanitize();
    return a;
}

// ------------------------------------------------------- aggregate settings
void WorkspaceSettings::touchRecentProject(const std::string& path) {
    if (path.empty()) return;
    recentProjects.erase(std::remove(recentProjects.begin(), recentProjects.end(), path),
                         recentProjects.end());
    recentProjects.insert(recentProjects.begin(), path);
    if (recentProjects.size() > 12) recentProjects.resize(12);
    lastProjectPath = path;
}
std::vector<std::string> WorkspaceSettings::sanitize() {
    std::vector<std::string> fixes;
    auto add = [&](std::vector<std::string> v) { fixes.insert(fixes.end(), v.begin(), v.end()); };
    add(onboarding.sanitize());
    add(appearance.sanitize());
    add(accessibility.sanitize());
    for (auto& l : layouts.layouts) add(l.repair());
    if (!layouts.find(layouts.activeLayoutId)) {
        layouts.activeLayoutId = "programming";
        fixes.push_back("active layout reset to programming");
    }
    palette.demoMode = true; // this build: always demo
    // dedupe recents, cap
    std::vector<std::string> clean;
    for (const auto& p : recentProjects)
        if (!p.empty() && std::find(clean.begin(), clean.end(), p) == clean.end())
            clean.push_back(p);
    if (clean.size() > 12) clean.resize(12);
    if (clean != recentProjects) { recentProjects = clean; fixes.push_back("recent projects cleaned"); }
    return fixes;
}

std::string WorkspaceSettings::toJson() const {
    Value::Object o;
    o.emplace_back("version", Value(kVersion));
    o.emplace_back("demoMode", Value(true));
    auto embed = [&](const char* key, const std::string& json) {
        auto parsed = lumen::core::json::parse(json);
        o.emplace_back(key, parsed.ok ? parsed.value : Value());
    };
    embed("onboarding", onboarding.toJson());
    embed("appearance", appearance.toJson());
    embed("accessibility", accessibility.toJson());
    embed("layouts", layouts.toJson());
    embed("shortcuts", shortcuts.toJson());
    embed("palette", palette.toJson());
    o.emplace_back("lastProjectPath", Value(lastProjectPath));
    o.emplace_back("recentProjects", strArray(recentProjects));
    return Value(std::move(o)).dump(true);
}

WorkspaceSettings WorkspaceSettings::fromJson(const std::string& text, std::string* error) {
    auto parsed = lumen::core::json::parse(text);
    WorkspaceSettings s;
    if (!parsed.ok || !parsed.value.isObject()) {
        if (error) *error = parsed.ok ? "workspace settings JSON is not an object" : parsed.error;
        return s;
    }
    const Value& o = parsed.value;
    int version = getI(o, "version", 1);
    if (version > kVersion && error)
        *error = "settings version " + std::to_string(version) +
                 " newer than supported " + std::to_string(kVersion) + "; loading known fields";
    // v1 migration: flat {language, theme, experience} at top level (early slice)
    if (version < 2 && !get(o, "onboarding")) {
        s.onboarding.language = getS(o, "language", s.onboarding.language);
        s.appearance.themeId = getS(o, "theme", s.appearance.themeId);
        s.lastProjectPath = getS(o, "lastProjectPath");
        s.recentProjects = toStrVec(o, "recentProjects");
        s.sanitize();
        return s;
    }
    if (const Value* v = get(o, "onboarding"); v && v->isObject())
        s.onboarding = OnboardingFlow::fromJson(v->dump());
    if (const Value* v = get(o, "appearance"); v && v->isObject())
        s.appearance = AppearanceSettings::fromJson(v->dump());
    if (const Value* v = get(o, "accessibility"); v && v->isObject())
        s.accessibility = AccessibilitySettings::fromJson(v->dump());
    if (const Value* v = get(o, "layouts"); v && v->isObject())
        s.layouts = LayoutStore::fromJson(v->dump());
    if (const Value* v = get(o, "shortcuts"); v && v->isObject())
        s.shortcuts = ShortcutRegistry::fromJson(v->dump());
    if (const Value* v = get(o, "palette"); v && v->isObject())
        s.palette.loadStateJson(v->dump());
    s.lastProjectPath = getS(o, "lastProjectPath");
    s.recentProjects = toStrVec(o, "recentProjects");
    s.sanitize(); // enforces demo invariant even if file was hand-edited
    return s;
}

bool WorkspaceSettings::saveToFile(const std::string& path, std::string* error) const {
    std::filesystem::path target(path);
    std::filesystem::path tmp = target;
    tmp += ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            if (error) *error = "cannot open for writing: " + tmp.string();
            return false;
        }
        out << toJson() << "\n";
        out.flush();
        if (!out) {
            if (error) *error = "write failed: " + tmp.string();
            return false;
        }
    }
    std::error_code ec;
    std::filesystem::rename(tmp, target, ec);
    if (ec) { // cross-device / existing-target fallback
        std::filesystem::copy_file(tmp, target,
                                   std::filesystem::copy_options::overwrite_existing, ec);
        std::filesystem::remove(tmp, ec);
        if (ec) {
            if (error) *error = "cannot move settings into place: " + ec.message();
            return false;
        }
    }
    return true;
}
WorkspaceSettings WorkspaceSettings::loadFromFile(const std::string& path, std::string* error) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);  // stat first (F1)
    if (ec) {
        if (error) *error = "settings file not found: " + path;
        return WorkspaceSettings{}; // first run: defaults
    }
    if (size > kMaxWorkspaceSettingsFileBytes) {
        if (error) *error =
            "file too large: " + path + " is " + std::to_string(size) +
                    " bytes, cap is " + std::to_string(kMaxWorkspaceSettingsFileBytes) +
                    " bytes (kMaxWorkspaceSettingsFileBytes)";
        return WorkspaceSettings{};
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        if (error) *error = "settings file not found: " + path;
        return WorkspaceSettings{};
    }
    std::string text(static_cast<std::size_t>(size), '\0');
    if (size > 0) in.read(text.data(), static_cast<std::streamsize>(size));
    if (static_cast<std::uintmax_t>(in.gcount()) != size || in.peek() != EOF) {
        if (error) *error = "cannot read: " + path;  // truncated or grew
        return WorkspaceSettings{};
    }
    return fromJson(text, error);
}

std::vector<std::string> WorkspaceSettings::applyRecommendation(
    const WorkspaceRecommendation& rec) {
    std::vector<std::string> applied;
    if (layouts.activate(rec.layoutPreset))
        applied.push_back("layout preset: " + rec.layoutPreset);
    shortcuts.applyScheme(rec.shortcutScheme);
    applied.push_back("shortcut scheme: " + rec.shortcutScheme);
    if (auto d = densityFromString(rec.density)) {
        appearance.density = *d;
        applied.push_back("density: " + rec.density);
    }
    if (themeById(rec.themeId)) {
        appearance.themeId = rec.themeId;
        applied.push_back("theme: " + rec.themeId);
    }
    onboarding.performance = rec.performance;
    applied.push_back(std::string("performance tier: ") + toString(rec.performance));
    return applied;
}

} // namespace lumen::workspace

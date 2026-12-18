// Onboarding flow state machine + first-run recommendation.
#include "lumen/workspace/workspace.hpp"
#include "json_util.hpp"
#include <algorithm>
#include <cmath>

namespace lumen::workspace {
using namespace detail;

const char* toString(FlowStep s) {
    switch (s) {
    case FlowStep::Language: return "language";
    case FlowStep::Experience: return "experience";
    case FlowStep::OriginConsole: return "origin-console";
    case FlowStep::Profile: return "profile";
    case FlowStep::Performance: return "performance";
    case FlowStep::Audio: return "audio";
    case FlowStep::Ai: return "ai";
    case FlowStep::DemoSafety: return "demo-safety";
    case FlowStep::FirstProject: return "first-project";
    case FlowStep::FixtureSetup: return "fixture-setup";
    case FlowStep::Review: return "review";
    case FlowStep::Done: return "done";
    }
    return "language";
}
const char* toString(Experience e) {
    switch (e) {
    case Experience::FirstTime: return "first-time";
    case Experience::Hobbyist: return "hobbyist";
    case Experience::WorkingOperator: return "working-operator";
    case Experience::Designer: return "designer";
    case Experience::TouringProfessional: return "touring-professional";
    }
    return "first-time";
}
const char* toString(OriginConsole o) {
    switch (o) {
    case OriginConsole::None: return "none";
    case OriginConsole::TheatreDesk: return "theatre-desk";
    case OriginConsole::LiveConsole: return "live-console";
    case OriginConsole::PcSoftware: return "pc-software";
    case OriginConsole::Hybrid: return "hybrid";
    case OriginConsole::Other: return "other";
    }
    return "none";
}
const char* toString(PerformanceTier p) {
    switch (p) {
    case PerformanceTier::Auto: return "auto";
    case PerformanceTier::Low: return "low";
    case PerformanceTier::Balanced: return "balanced";
    case PerformanceTier::High: return "high";
    case PerformanceTier::Ultra: return "ultra";
    }
    return "auto";
}
const char* toString(AiAutonomy a) {
    switch (a) {
    case AiAutonomy::Off: return "off";
    case AiAutonomy::SuggestOnly: return "suggest-only";
    case AiAutonomy::PreviewAndConfirm: return "preview-and-confirm";
    case AiAutonomy::AutoVirtualOnly: return "auto-virtual-only";
    }
    return "preview-and-confirm";
}
std::optional<FlowStep> flowStepFromString(const std::string& s) {
    for (int i = 0; i <= static_cast<int>(FlowStep::Done); ++i) {
        auto step = static_cast<FlowStep>(i);
        if (s == toString(step)) return step;
    }
    return std::nullopt;
}

namespace {
const std::vector<std::pair<std::string, Experience>>& expTable() {
    static const std::vector<std::pair<std::string, Experience>> t = {
        {"first-time", Experience::FirstTime}, {"hobbyist", Experience::Hobbyist},
        {"working-operator", Experience::WorkingOperator}, {"designer", Experience::Designer},
        {"touring-professional", Experience::TouringProfessional}};
    return t;
}
bool validLanguage(const std::string& s) {
    if (s.size() < 2 || s.size() > 8) return false;
    for (char c : s)
        if (!(std::isalpha(static_cast<unsigned char>(c)) || c == '-')) return false;
    return std::isalpha(static_cast<unsigned char>(s[0])) &&
           std::isalpha(static_cast<unsigned char>(s[1]));
}
bool isPow2(int v) { return v > 0 && (v & (v - 1)) == 0; }
} // namespace

bool OnboardingFlow::isOptional(FlowStep s) const {
    return s == FlowStep::OriginConsole || s == FlowStep::Profile ||
           s == FlowStep::Audio || s == FlowStep::Ai || s == FlowStep::FixtureSetup;
}

std::vector<std::string> OnboardingFlow::validateStep(FlowStep s) const {
    std::vector<std::string> errs;
    switch (s) {
    case FlowStep::Language:
        if (!followSystemLanguage && !validLanguage(language))
            errs.push_back("language must be a code like 'it' or 'en-GB'");
        break;
    case FlowStep::Experience: break; // any level is valid
    case FlowStep::OriginConsole:
        if (origin == OriginConsole::Other && trim(originDetail).empty())
            errs.push_back("describe your previous console/software or pick a category");
        if (importShortcutsFromOrigin && origin == OriginConsole::None)
            errs.push_back("no origin console selected to import shortcuts from");
        break;
    case FlowStep::Profile:
        if (displayName.size() > 64) errs.push_back("display name too long (max 64)");
        break;
    case FlowStep::Performance:
        if (targetFps < 15 || targetFps > 240) errs.push_back("target fps must be 15..240");
        if (renderScale < 0.5 || renderScale > 2.0) errs.push_back("render scale must be 0.5..2.0");
        if (performance == PerformanceTier::Low && gpuVisualizer && renderScale > 1.0)
            errs.push_back("low tier with GPU visualizer above 100% render scale will stutter");
        break;
    case FlowStep::Audio:
        if (audioAnalysisEnabled) {
            static const int rates[] = {22050, 32000, 44100, 48000, 88200, 96000, 192000};
            if (std::find(std::begin(rates), std::end(rates), sampleRate) == std::end(rates))
                errs.push_back("unsupported sample rate");
            if (!isPow2(bufferFrames) || bufferFrames < 64 || bufferFrames > 4096)
                errs.push_back("buffer must be a power of two, 64..4096 frames");
            if (inputChannels < 1 || inputChannels > 64)
                errs.push_back("input channels must be 1..64");
        }
        break;
    case FlowStep::Ai:
        if (!aiDirectorEnabled && !aiCopilotEnabled && aiAutonomy != AiAutonomy::Off)
            errs.push_back("AI autonomy set but both director and copilot are off");
        if (aiAutonomy == AiAutonomy::AutoVirtualOnly && experience == Experience::FirstTime)
            errs.push_back("auto mode needs at least hobbyist experience; use preview-and-confirm");
        break;
    case FlowStep::DemoSafety:
        if (!demoAcknowledged)
            errs.push_back("acknowledge demo mode: virtual output only, no physical DMX/network transmit");
        if (physicalOutputEnabled)
            errs.push_back("physical output cannot be enabled in this build");
        break;
    case FlowStep::FirstProject:
        if (trim(projectName).empty()) errs.push_back("give the first project a name");
        if (projectName.size() > 96) errs.push_back("project name too long (max 96)");
        break;
    case FlowStep::FixtureSetup:
        if (plannedFixtures < 0 || plannedFixtures > 10000)
            errs.push_back("planned fixtures must be 0..10000");
        if (plannedUniverses < 1 || plannedUniverses > 256)
            errs.push_back("planned universes must be 1..256");
        if (fixtureSource != FixtureSource::Empty && plannedFixtures == 0)
            errs.push_back("fixture source selected but planned fixture count is 0");
        if (plannedFixtures > plannedUniverses * 512)
            errs.push_back("more fixtures than channels in planned universes (512/universe)");
        break;
    case FlowStep::Review: {
        auto all = validateAll();
        errs.insert(errs.end(), all.begin(), all.end());
        break;
    }
    case FlowStep::Done: break;
    }
    return errs;
}

std::vector<std::string> OnboardingFlow::validateAll() const {
    std::vector<std::string> errs;
    for (int i = 0; i < static_cast<int>(FlowStep::Review); ++i) {
        auto e = validateStep(static_cast<FlowStep>(i));
        errs.insert(errs.end(), e.begin(), e.end());
    }
    return errs;
}

bool OnboardingFlow::canAdvance(std::string* reason) const {
    if (step == FlowStep::Done) {
        if (reason) *reason = "onboarding already complete";
        return false;
    }
    auto errs = validateStep(step);
    if (!errs.empty()) {
        if (reason) *reason = errs.front();
        return false;
    }
    return true;
}

bool OnboardingFlow::advance() {
    if (!canAdvance()) return false;
    if (std::find(visited.begin(), visited.end(), step) == visited.end())
        visited.push_back(step);
    step = static_cast<FlowStep>(static_cast<int>(step) + 1);
    if (step == FlowStep::Done) completed = true;
    return true;
}
bool OnboardingFlow::back() {
    if (step == FlowStep::Language) return false;
    step = static_cast<FlowStep>(static_cast<int>(step) - 1);
    completed = false;
    return true;
}
bool OnboardingFlow::skip() {
    if (!isOptional(step)) return false; // DemoSafety/Language/etc. can never be skipped
    skippedOptional = true;
    if (std::find(visited.begin(), visited.end(), step) == visited.end())
        visited.push_back(step);
    step = static_cast<FlowStep>(static_cast<int>(step) + 1);
    return true;
}
bool OnboardingFlow::goTo(FlowStep s) {
    bool seen = std::find(visited.begin(), visited.end(), s) != visited.end();
    bool isNext = static_cast<int>(s) == static_cast<int>(step) + 1;
    if (!seen && s != step && !isNext) return false;
    if (isNext && !canAdvance()) return false;
    step = s;
    if (s != FlowStep::Done) completed = false;
    return true;
}
void OnboardingFlow::reset() { *this = OnboardingFlow{}; }
double OnboardingFlow::progress01() const {
    if (completed || step == FlowStep::Done) return 1.0;
    return static_cast<double>(static_cast<int>(step)) /
           static_cast<double>(static_cast<int>(FlowStep::Done));
}

std::vector<std::string> OnboardingFlow::sanitize() {
    std::vector<std::string> fixes;
    if (physicalOutputEnabled) {
        physicalOutputEnabled = false;
        fixes.push_back("physical output forced off (demo mode)");
    }
    auto clampI = [&](int& v, int lo, int hi, const char* what) {
        int c = std::clamp(v, lo, hi);
        if (c != v) { v = c; fixes.push_back(std::string(what) + " clamped"); }
    };
    clampI(targetFps, 15, 240, "target fps");
    clampI(inputChannels, 1, 64, "input channels");
    clampI(plannedFixtures, 0, 10000, "planned fixtures");
    clampI(plannedUniverses, 1, 256, "planned universes");
    double rs = std::clamp(renderScale, 0.5, 2.0);
    if (rs != renderScale) { renderScale = rs; fixes.push_back("render scale clamped"); }
    if (!isPow2(bufferFrames)) {
        int p = 64;
        while (p < bufferFrames && p < 4096) p <<= 1;
        bufferFrames = std::clamp(p, 64, 4096);
        fixes.push_back("audio buffer rounded to power of two");
    }
    if (language.empty()) { language = "it"; fixes.push_back("language defaulted to it"); }
    // visited: dedupe + drop Done
    std::vector<FlowStep> clean;
    for (auto s : visited)
        if (s != FlowStep::Done && std::find(clean.begin(), clean.end(), s) == clean.end())
            clean.push_back(s);
    if (clean.size() != visited.size()) { visited = clean; fixes.push_back("visited steps cleaned"); }
    if (completed && step != FlowStep::Done) { step = FlowStep::Done; fixes.push_back("completed flow moved to done"); }
    return fixes;
}

std::string OnboardingFlow::toJson() const {
    Value::Object o;
    o.emplace_back("step", Value(toString(step)));
    o.emplace_back("completed", Value(completed));
    o.emplace_back("skippedOptional", Value(skippedOptional));
    Value::Array vis;
    for (auto s : visited) vis.push_back(Value(toString(s)));
    o.emplace_back("visited", Value(std::move(vis)));
    o.emplace_back("language", Value(language));
    o.emplace_back("followSystemLanguage", Value(followSystemLanguage));
    o.emplace_back("experience", Value(toString(experience)));
    o.emplace_back("origin", Value(toString(origin)));
    o.emplace_back("originDetail", Value(originDetail));
    o.emplace_back("importShortcutsFromOrigin", Value(importShortcutsFromOrigin));
    o.emplace_back("displayName", Value(displayName));
    o.emplace_back("role", Value(static_cast<int>(role)));
    o.emplace_back("venue", Value(static_cast<int>(venue)));
    o.emplace_back("performance", Value(toString(performance)));
    o.emplace_back("targetFps", Value(targetFps));
    o.emplace_back("renderScale", Value(renderScale));
    o.emplace_back("gpuVisualizer", Value(gpuVisualizer));
    o.emplace_back("audioAnalysisEnabled", Value(audioAnalysisEnabled));
    o.emplace_back("audioDeviceId", Value(audioDeviceId));
    o.emplace_back("sampleRate", Value(sampleRate));
    o.emplace_back("bufferFrames", Value(bufferFrames));
    o.emplace_back("inputChannels", Value(inputChannels));
    o.emplace_back("aiDirectorEnabled", Value(aiDirectorEnabled));
    o.emplace_back("aiCopilotEnabled", Value(aiCopilotEnabled));
    o.emplace_back("aiAutonomy", Value(toString(aiAutonomy)));
    o.emplace_back("teachFeedbackOptIn", Value(teachFeedbackOptIn));
    o.emplace_back("demoAcknowledged", Value(demoAcknowledged));
    o.emplace_back("physicalOutputEnabled", Value(false)); // never persisted as true
    o.emplace_back("projectName", Value(projectName));
    o.emplace_back("projectTemplate", Value(static_cast<int>(projectTemplate)));
    o.emplace_back("fixtureSource", Value(static_cast<int>(fixtureSource)));
    o.emplace_back("plannedFixtures", Value(plannedFixtures));
    o.emplace_back("plannedUniverses", Value(plannedUniverses));
    return Value(std::move(o)).dump(true);
}

OnboardingFlow OnboardingFlow::fromJson(const std::string& text, std::string* error) {
    auto parsed = lumen::core::json::parse(text);
    OnboardingFlow f;
    if (!parsed.ok || !parsed.value.isObject()) {
        if (error) *error = parsed.ok ? "onboarding JSON is not an object" : parsed.error;
        return f;
    }
    const Value& o = parsed.value;
    f.step = flowStepFromString(getS(o, "step", "language")).value_or(FlowStep::Language);
    f.completed = getB(o, "completed");
    f.skippedOptional = getB(o, "skippedOptional");
    for (const auto& s : toStrVec(o, "visited"))
        if (auto step = flowStepFromString(s)) f.visited.push_back(*step);
    f.language = getS(o, "language", "it");
    f.followSystemLanguage = getB(o, "followSystemLanguage");
    f.experience = enumFrom(getS(o, "experience"), expTable(), Experience::FirstTime);
    static const std::vector<std::pair<std::string, OriginConsole>> origins = {
        {"none", OriginConsole::None}, {"theatre-desk", OriginConsole::TheatreDesk},
        {"live-console", OriginConsole::LiveConsole}, {"pc-software", OriginConsole::PcSoftware},
        {"hybrid", OriginConsole::Hybrid}, {"other", OriginConsole::Other}};
    f.origin = enumFrom(getS(o, "origin"), origins, OriginConsole::None);
    f.originDetail = getS(o, "originDetail");
    f.importShortcutsFromOrigin = getB(o, "importShortcutsFromOrigin");
    f.displayName = getS(o, "displayName");
    f.role = static_cast<Role>(std::clamp(getI(o, "role"), 0, 5));
    f.venue = static_cast<VenueKind>(std::clamp(getI(o, "venue"), 0, 7));
    static const std::vector<std::pair<std::string, PerformanceTier>> tiers = {
        {"auto", PerformanceTier::Auto}, {"low", PerformanceTier::Low},
        {"balanced", PerformanceTier::Balanced}, {"high", PerformanceTier::High},
        {"ultra", PerformanceTier::Ultra}};
    f.performance = enumFrom(getS(o, "performance"), tiers, PerformanceTier::Auto);
    f.targetFps = getI(o, "targetFps", 60);
    f.renderScale = getD(o, "renderScale", 1.0);
    f.gpuVisualizer = getB(o, "gpuVisualizer", true);
    f.audioAnalysisEnabled = getB(o, "audioAnalysisEnabled", true);
    f.audioDeviceId = getS(o, "audioDeviceId");
    f.sampleRate = getI(o, "sampleRate", 48000);
    f.bufferFrames = getI(o, "bufferFrames", 512);
    f.inputChannels = getI(o, "inputChannels", 2);
    f.aiDirectorEnabled = getB(o, "aiDirectorEnabled", true);
    f.aiCopilotEnabled = getB(o, "aiCopilotEnabled", true);
    static const std::vector<std::pair<std::string, AiAutonomy>> autos = {
        {"off", AiAutonomy::Off}, {"suggest-only", AiAutonomy::SuggestOnly},
        {"preview-and-confirm", AiAutonomy::PreviewAndConfirm},
        {"auto-virtual-only", AiAutonomy::AutoVirtualOnly}};
    f.aiAutonomy = enumFrom(getS(o, "aiAutonomy"), autos, AiAutonomy::PreviewAndConfirm);
    f.teachFeedbackOptIn = getB(o, "teachFeedbackOptIn");
    f.demoAcknowledged = getB(o, "demoAcknowledged");
    f.physicalOutputEnabled = getB(o, "physicalOutputEnabled"); // sanitize() will force off
    f.projectName = getS(o, "projectName");
    f.projectTemplate = static_cast<ProjectTemplate>(std::clamp(getI(o, "projectTemplate", 5), 0, 5));
    f.fixtureSource = static_cast<FixtureSource>(std::clamp(getI(o, "fixtureSource"), 0, 3));
    f.plannedFixtures = getI(o, "plannedFixtures", 24);
    f.plannedUniverses = getI(o, "plannedUniverses", 2);
    f.sanitize();
    return f;
}

WorkspaceRecommendation recommendWorkspace(const OnboardingFlow& flow) {
    WorkspaceRecommendation r;
    r.themeId = "photon-dark";
    r.performance = flow.performance == PerformanceTier::Auto ? PerformanceTier::Balanced
                                                              : flow.performance;
    double conf = 0.55;
    // Layout by role/venue/experience
    if (flow.experience == Experience::FirstTime) {
        r.layoutPreset = "minimal"; r.density = "comfortable";
        r.rationale.push_back("first-time operator: minimal layout, fewer panels to learn");
    } else if (flow.role == Role::Designer || flow.venue == VenueKind::Theatre) {
        r.layoutPreset = "stage-design"; r.density = "comfortable";
        r.rationale.push_back("design/theatre work: stage designer + cue list forward");
        conf += 0.1;
    } else if (flow.aiDirectorEnabled && flow.audioAnalysisEnabled &&
               (flow.venue == VenueKind::Club || flow.venue == VenueKind::Festival)) {
        r.layoutPreset = "audio-ai"; r.density = "compact";
        r.rationale.push_back("club/festival with audio + AI director: audio/AI panels forward");
        conf += 0.1;
    } else if (flow.experience == Experience::TouringProfessional ||
               flow.experience == Experience::WorkingOperator) {
        r.layoutPreset = "live"; r.density = "compact";
        r.rationale.push_back("working operator: playback-first live layout, compact density");
        conf += 0.1;
    } else {
        r.layoutPreset = "programming"; r.density = "comfortable";
        r.rationale.push_back("balanced programming layout as a safe default");
    }
    if (flow.plannedFixtures > 200) {
        r.density = "compact";
        r.rationale.push_back("large rig (>200 fixtures): compact density for grid work");
        conf += 0.05;
    }
    // Shortcut scheme from origin (generic ergonomic families, no copied syntax)
    if (flow.importShortcutsFromOrigin) {
        switch (flow.origin) {
        case OriginConsole::TheatreDesk: r.shortcutScheme = "theatre"; break;
        case OriginConsole::LiveConsole: r.shortcutScheme = "live"; break;
        case OriginConsole::PcSoftware: r.shortcutScheme = "pc"; break;
        default: r.shortcutScheme = "lumen"; break;
        }
        r.rationale.push_back("shortcut scheme matched to previous console family");
        conf += 0.1;
    } else {
        r.shortcutScheme = "lumen";
    }
    if (flow.performance == PerformanceTier::Low) {
        r.rationale.push_back("low performance tier kept; visualizer render scale should stay <= 1.0");
    }
    r.confidence = std::clamp(conf, 0.0, 0.95);
    return r;
}

} // namespace lumen::workspace

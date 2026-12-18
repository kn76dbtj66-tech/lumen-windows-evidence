#include "lumen/modules/onboarding.hpp"
#include "lumen/core/json.hpp"
#include "lumen/modules/common.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace lumen::modules {
namespace json = lumen::core::json;

const char* toString(OnboardingStep s) {
    switch (s) {
        case OnboardingStep::Welcome: return "welcome";
        case OnboardingStep::Experience: return "experience";
        case OnboardingStep::Venue: return "venue";
        case OnboardingStep::Rig: return "rig";
        case OnboardingStep::Video: return "video";
        case OnboardingStep::AiDirector: return "ai-director";
        case OnboardingStep::Safety: return "safety";
        case OnboardingStep::Done: return "done";
    } return "welcome";
}
const char* toString(ExperienceLevel e) {
    switch (e) {
        case ExperienceLevel::Beginner: return "beginner";
        case ExperienceLevel::Intermediate: return "intermediate";
        case ExperienceLevel::Professional: return "professional";
    } return "beginner";
}

std::vector<std::string> AppSettings::sanitize() {
    std::vector<std::string> fixes;
    if (!demoMode) { demoMode = true; fixes.push_back("demoMode forced true (demo-only build)"); }
    if (physicalOutputEnabled) {
        physicalOutputEnabled = false;
        fixes.push_back("physicalOutputEnabled forced false (blocked pending safety review)");
    }
    if (gridStepM < 0.01 || gridStepM > 5) { gridStepM = clampd(gridStepM, 0.01, 5); fixes.push_back("gridStepM clamped"); }
    grandMasterDefault = clamp01(grandMasterDefault);
    autosaveMinutes = std::clamp(autosaveMinutes, 0, 120);
    if (qualityProfile != "draft" && qualityProfile != "balanced" &&
        qualityProfile != "high" && qualityProfile != "ultra") {
        qualityProfile = "balanced"; fixes.push_back("qualityProfile reset to balanced");
    }
    if (language.empty()) language = "it";
    if (recentProjects.size() > 10) recentProjects.resize(10);
    return fixes;
}

std::string AppSettings::toJson() const {
    AppSettings copy = *this;
    copy.sanitize();
    json::Value root(json::Value::Object{});
    root.set("format", "lumen-settings");
    root.set("language", copy.language);
    root.set("theme", copy.theme);
    root.set("experience", toString(copy.experience));
    root.set("demoMode", copy.demoMode);
    root.set("physicalOutputEnabled", copy.physicalOutputEnabled);
    root.set("gridStepM", copy.gridStepM);
    root.set("snapEnabled", copy.snapEnabled);
    root.set("qualityProfile", copy.qualityProfile);
    root.set("grandMasterDefault", copy.grandMasterDefault);
    root.set("strobeSafetyLimiter", copy.strobeSafetyLimiter);
    root.set("autosaveMinutes", copy.autosaveMinutes);
    root.set("lastProjectPath", copy.lastProjectPath);
    json::Value recent(json::Value::Array{});
    for (auto& p : copy.recentProjects) recent.push(json::Value(p));
    root.set("recentProjects", std::move(recent));
    return root.dump(true);
}

AppSettings AppSettings::fromJson(const std::string& text, std::string* error) {
    AppSettings s;
    auto parsed = json::parse(text);
    if (!parsed.ok) { if (error) *error = parsed.error; return s; }
    const auto& r = parsed.value;
    auto str = [&](const char* k, std::string fb) {
        const auto* v = r.find(k); return v ? v->asString(fb) : fb;
    };
    s.language = str("language", s.language);
    s.theme = str("theme", s.theme);
    std::string exp = str("experience", "beginner");
    s.experience = exp == "professional" ? ExperienceLevel::Professional
                 : exp == "intermediate" ? ExperienceLevel::Intermediate
                                          : ExperienceLevel::Beginner;
    s.demoMode = r.find("demoMode") ? r.find("demoMode")->asBool(true) : true;
    s.physicalOutputEnabled = r.find("physicalOutputEnabled")
                                  ? r.find("physicalOutputEnabled")->asBool(false) : false;
    s.gridStepM = r.find("gridStepM") ? r.find("gridStepM")->asNumber(0.25) : 0.25;
    s.snapEnabled = r.find("snapEnabled") ? r.find("snapEnabled")->asBool(true) : true;
    s.qualityProfile = str("qualityProfile", s.qualityProfile);
    s.grandMasterDefault = r.find("grandMasterDefault") ? r.find("grandMasterDefault")->asNumber(1) : 1;
    s.strobeSafetyLimiter = r.find("strobeSafetyLimiter") ? r.find("strobeSafetyLimiter")->asBool(true) : true;
    s.autosaveMinutes = r.find("autosaveMinutes") ? r.find("autosaveMinutes")->asInt(5) : 5;
    s.lastProjectPath = str("lastProjectPath", "");
    if (const auto* recent = r.find("recentProjects"); recent && recent->isArray())
        for (auto& p : recent->asArray()) s.recentProjects.push_back(p.asString());
    s.sanitize(); // safety invariants win over file contents
    return s;
}

bool AppSettings::saveToFile(const std::string& path, std::string* error) const {
    std::ofstream out(path);
    if (!out) { if (error) *error = "cannot open for writing: " + path; return false; }
    out << toJson() << "\n";
    return static_cast<bool>(out);
}
AppSettings AppSettings::loadFromFile(const std::string& path, std::string* error) {
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);  // stat first (F1)
    if (ec) { if (error) *error = "cannot open: " + path; return AppSettings{}; }
    if (size > kMaxSettingsFileBytes) {
        if (error) *error =
            "file too large: " + path + " is " + std::to_string(size) +
                    " bytes, cap is " + std::to_string(kMaxSettingsFileBytes) +
                    " bytes (kMaxSettingsFileBytes)";
        return AppSettings{};
    }
    std::ifstream in(path, std::ios::binary);
    if (!in) { if (error) *error = "cannot open: " + path; return AppSettings{}; }
    std::string text(static_cast<std::size_t>(size), '\0');
    if (size > 0) in.read(text.data(), static_cast<std::streamsize>(size));
    if (static_cast<std::uintmax_t>(in.gcount()) != size || in.peek() != EOF) {
        if (error) *error = "cannot read: " + path;  // truncated or grew
        return AppSettings{};
    }
    return fromJson(text, error);
}

// ---------- onboarding ----------
double OnboardingState::progress01() const {
    if (completed) return 1.0;
    return static_cast<double>(static_cast<int>(step)) /
           static_cast<double>(static_cast<int>(OnboardingStep::Done));
}
bool OnboardingState::canAdvance(std::string* reason) const {
    if (completed) { if (reason) *reason = "already completed"; return false; }
    if (step == OnboardingStep::Safety && !safetyAcknowledged) {
        if (reason) *reason = "demo-mode safety notice must be acknowledged";
        return false;
    }
    if (step == OnboardingStep::Rig && fixtureCountPlanned < 0) {
        if (reason) *reason = "fixture count cannot be negative";
        return false;
    }
    return true;
}
bool OnboardingState::advance() {
    if (!canAdvance()) return false;
    if (step == OnboardingStep::Done) { completed = true; return true; }
    step = static_cast<OnboardingStep>(static_cast<int>(step) + 1);
    if (step == OnboardingStep::Done) completed = true;
    return true;
}
bool OnboardingState::back() {
    if (step == OnboardingStep::Welcome) return false;
    completed = false;
    step = static_cast<OnboardingStep>(static_cast<int>(step) - 1);
    return true;
}
void OnboardingState::skip() {
    if (!safetyAcknowledged) {
        // Skipping never bypasses the safety notice.
        step = OnboardingStep::Safety;
        skipped = true;
        return;
    }
    skipped = true;
    step = OnboardingStep::Done;
    completed = true;
}
void OnboardingState::reset() { *this = OnboardingState{}; }

std::string OnboardingState::toJson() const {
    json::Value root(json::Value::Object{});
    root.set("format", "lumen-onboarding");
    root.set("step", toString(step));
    root.set("completed", completed);
    root.set("skipped", skipped);
    root.set("venueName", venueName);
    root.set("fixtureCountPlanned", fixtureCountPlanned);
    root.set("wantsLedWall", wantsLedWall);
    root.set("wantsAiDirector", wantsAiDirector);
    root.set("safetyAcknowledged", safetyAcknowledged);
    return root.dump(true);
}
OnboardingState OnboardingState::fromJson(const std::string& text, std::string* error) {
    OnboardingState s;
    auto parsed = json::parse(text);
    if (!parsed.ok) { if (error) *error = parsed.error; return s; }
    const auto& r = parsed.value;
    std::string step = r.find("step") ? r.find("step")->asString() : "welcome";
    for (int i = 0; i <= static_cast<int>(OnboardingStep::Done); ++i) {
        auto cand = static_cast<OnboardingStep>(i);
        if (step == toString(cand)) s.step = cand;
    }
    s.completed = r.find("completed") ? r.find("completed")->asBool() : false;
    s.skipped = r.find("skipped") ? r.find("skipped")->asBool() : false;
    s.venueName = r.find("venueName") ? r.find("venueName")->asString() : "";
    s.fixtureCountPlanned = r.find("fixtureCountPlanned") ? r.find("fixtureCountPlanned")->asInt(24) : 24;
    s.wantsLedWall = r.find("wantsLedWall") ? r.find("wantsLedWall")->asBool() : false;
    s.wantsAiDirector = r.find("wantsAiDirector") ? r.find("wantsAiDirector")->asBool(true) : true;
    s.safetyAcknowledged = r.find("safetyAcknowledged") ? r.find("safetyAcknowledged")->asBool() : false;
    if (s.completed && !s.safetyAcknowledged) {
        // Tampered/legacy state: completion without safety ack is not honoured.
        s.completed = false;
        s.step = OnboardingStep::Safety;
    }
    return s;
}

} // namespace lumen::modules

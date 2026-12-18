#pragma once
// Setup/onboarding state model + settings persistence (JSON file).
// Demo mode is a hard default: physical output cannot be enabled here.
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::modules {
// F1 loader cap: app settings JSON is a few KB; 1 MiB is ample headroom.
inline constexpr std::uintmax_t kMaxSettingsFileBytes = 1u * 1024 * 1024;

enum class ExperienceLevel { Beginner, Intermediate, Professional };
enum class OnboardingStep { Welcome, Experience, Venue, Rig, Video, AiDirector, Safety, Done };

struct AppSettings {
    std::string language = "it";
    std::string theme = "photon-dark";       // graphite/indigo/cyan
    ExperienceLevel experience = ExperienceLevel::Beginner;
    bool demoMode = true;                    // HARD: always true in this build
    bool physicalOutputEnabled = false;      // HARD: cannot be set true (see sanitize)
    double gridStepM = 0.25;
    bool snapEnabled = true;
    std::string qualityProfile = "balanced"; // draft/balanced/high/ultra
    double grandMasterDefault = 1.0;
    bool strobeSafetyLimiter = true;
    int autosaveMinutes = 5;
    std::string lastProjectPath;
    std::vector<std::string> recentProjects;
    // Force safety invariants; returns list of corrections applied.
    std::vector<std::string> sanitize();
    [[nodiscard]] std::string toJson() const;
    static AppSettings fromJson(const std::string& text, std::string* error = nullptr);
    bool saveToFile(const std::string& path, std::string* error = nullptr) const;
    static AppSettings loadFromFile(const std::string& path, std::string* error = nullptr);
};

struct OnboardingState {
    OnboardingStep step = OnboardingStep::Welcome;
    bool completed = false;
    bool skipped = false;
    std::string venueName;
    int fixtureCountPlanned = 24;
    bool wantsLedWall = false;
    bool wantsAiDirector = true;
    bool safetyAcknowledged = false; // demo-mode / no-physical-output notice
    [[nodiscard]] double progress01() const;
    [[nodiscard]] bool canAdvance(std::string* reason = nullptr) const;
    bool advance();   // false if blocked (e.g. safety not acknowledged)
    bool back();
    void skip();      // allowed except safety step must be acknowledged first
    void reset();
    [[nodiscard]] std::string toJson() const;
    static OnboardingState fromJson(const std::string& text, std::string* error = nullptr);
};
const char* toString(OnboardingStep s);
const char* toString(ExperienceLevel e);

} // namespace lumen::modules

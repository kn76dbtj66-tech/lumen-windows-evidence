#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace lumen::onboard {

enum class TutorialId : std::uint8_t {
    patch_first_fixture,
    build_cue,
    safety_envelope,
    director_handoff,
    count
};

enum class Language : std::uint8_t { en, it };

enum class Check : std::uint8_t {
    fixture_selected,
    fixture_patched,
    patch_verified,
    cue_created,
    cue_has_look,
    cue_previewed,
    safety_limit_set,
    virtual_blackout_verified,
    safety_envelope_enabled,
    handoff_prepared,
    handoff_acknowledged
};

enum class TutorialStatus : std::uint8_t {
    locked,
    not_started,
    in_progress,
    skipped,
    completed
};

struct SimulatedProgramState {
    bool fixture_selected = false;
    bool fixture_patched = false;
    bool patch_verified = false;
    bool cue_created = false;
    bool cue_has_look = false;
    bool cue_previewed = false;
    bool safety_limit_set = false;
    bool virtual_blackout_verified = false;
    bool safety_envelope_enabled = false;
    bool handoff_prepared = false;
    bool handoff_acknowledged = false;
};

struct Step {
    std::string_view key;
    std::string_view label_en;
    std::string_view label_it;
    Check completion;
};

struct Tutorial {
    TutorialId id;
    std::string_view key;
    std::string_view title_en;
    std::string_view title_it;
    std::string_view intro_en;
    std::string_view intro_it;
    std::array<TutorialId, 2> prerequisites;
    std::uint8_t prerequisite_count;
    std::array<Step, 4> steps;
    std::uint8_t step_count;
};

struct TutorialProgress {
    std::uint8_t cursor = 0;
    bool started = false;
    bool skipped = false;
    std::uint32_t skipped_steps = 0;

    friend bool operator==(const TutorialProgress&,
                           const TutorialProgress&) = default;
};

struct Progress {
    std::array<TutorialProgress,
               static_cast<std::size_t>(TutorialId::count)> tutorials{};

    friend bool operator==(const Progress&, const Progress&) = default;
};

inline constexpr std::size_t tutorial_count =
    static_cast<std::size_t>(TutorialId::count);

const std::array<Tutorial, tutorial_count>& catalog() noexcept;
const Tutorial* find_tutorial(TutorialId id) noexcept;
std::string_view localized_title(const Tutorial& tutorial,
                                 Language language) noexcept;
std::string_view localized_intro(const Tutorial& tutorial,
                                 Language language) noexcept;
std::string_view localized_label(const Step& step,
                                 Language language) noexcept;

bool check_satisfied(Check check,
                     const SimulatedProgramState& state) noexcept;
bool completion_satisfied(TutorialId id,
                          const SimulatedProgramState& state) noexcept;
bool is_available(TutorialId id,
                  const SimulatedProgramState& state) noexcept;

TutorialStatus status(TutorialId id, const Progress& progress,
                      const SimulatedProgramState& state) noexcept;
const Step* current_step(TutorialId id, const Progress& progress,
                         const SimulatedProgramState& state) noexcept;

bool start(TutorialId id, Progress& progress,
           const SimulatedProgramState& state) noexcept;
void refresh(TutorialId id, Progress& progress,
             const SimulatedProgramState& state) noexcept;
bool skip_current_step(TutorialId id, Progress& progress,
                       const SimulatedProgramState& state) noexcept;
bool skip_tutorial(TutorialId id, Progress& progress,
                   const SimulatedProgramState& state) noexcept;
bool resume(TutorialId id, Progress& progress,
            const SimulatedProgramState& state) noexcept;

// Stable, versioned text form for storing and restoring tutorial progress.
std::string encode_progress(const Progress& progress);
bool decode_progress(std::string_view encoded, Progress& progress) noexcept;

}  // namespace lumen::onboard

#include "lumen/onboard/onboard.hpp"

#include <limits>

namespace lumen::onboard {
namespace {

constexpr std::size_t index_of(TutorialId id) noexcept {
    return static_cast<std::size_t>(id);
}

constexpr Step make_step(std::string_view key, std::string_view en,
                         std::string_view it, Check completion) noexcept {
    return Step{key, en, it, completion};
}

constexpr Tutorial make_tutorial(
    TutorialId id, std::string_view key, std::string_view title_en,
    std::string_view title_it, std::string_view intro_en,
    std::string_view intro_it, std::array<TutorialId, 2> prerequisites,
    std::uint8_t prerequisite_count, std::array<Step, 4> steps,
    std::uint8_t step_count) noexcept {
    return Tutorial{id, key, title_en, title_it, intro_en, intro_it,
                    prerequisites, prerequisite_count, steps, step_count};
}

constexpr std::array<Tutorial, tutorial_count> kCatalog{
    make_tutorial(
        TutorialId::patch_first_fixture, "patch_first_fixture",
        "Patch your first fixture", "Esegui il patch del primo fixture",
        "Practice fixture patching in the virtual demo. No hardware output is sent.",
        "Fai pratica con il patch in modalità demo virtuale. Non viene inviato output hardware.",
        {}, 0,
        std::array<Step, 4>{
            make_step("select_fixture", "Select a fixture", "Seleziona un fixture",
                      Check::fixture_selected),
            make_step("assign_addresses", "Assign its addresses", "Assegna gli indirizzi",
                      Check::fixture_patched),
            make_step("verify_patch", "Verify the patch", "Verifica il patch",
                      Check::patch_verified),
            Step{}},
        3),
    make_tutorial(
        TutorialId::build_cue, "build_cue",
        "Build a cue", "Crea una cue",
        "Create and preview a cue using the patched virtual fixture.",
        "Crea e visualizza un'anteprima della cue con il fixture virtuale.",
        std::array<TutorialId, 2>{TutorialId::patch_first_fixture,
                                   TutorialId::build_cue},
        1,
        std::array<Step, 4>{
            make_step("create_cue", "Create a cue", "Crea una cue",
                      Check::cue_created),
            make_step("add_look", "Add a look", "Aggiungi un look",
                      Check::cue_has_look),
            make_step("preview_cue", "Preview the cue", "Visualizza l'anteprima",
                      Check::cue_previewed),
            Step{}},
        3),
    make_tutorial(
        TutorialId::safety_envelope, "safety_envelope",
        "Set the safety envelope", "Imposta i limiti di sicurezza",
        "Configure demo limits and verify the virtual blackout. This tutorial never enables physical output.",
        "Configura i limiti demo e verifica il blackout virtuale. Questo tutorial non abilita l'output fisico.",
        std::array<TutorialId, 2>{TutorialId::build_cue,
                                   TutorialId::patch_first_fixture},
        1,
        std::array<Step, 4>{
            make_step("set_limit", "Set an intensity limit", "Imposta un limite di intensità",
                      Check::safety_limit_set),
            make_step("verify_blackout", "Verify virtual blackout", "Verifica il blackout virtuale",
                      Check::virtual_blackout_verified),
            make_step("enable_envelope", "Enable the demo safety envelope",
                      "Attiva i limiti di sicurezza demo",
                      Check::safety_envelope_enabled),
            Step{}},
        3),
    make_tutorial(
        TutorialId::director_handoff, "director_handoff",
        "Hand off to the director", "Consegna la scena al direttore",
        "Prepare a simulated handoff and acknowledge it in the demo program.",
        "Prepara una consegna simulata e confermala nel programma demo.",
        std::array<TutorialId, 2>{TutorialId::build_cue,
                                   TutorialId::safety_envelope},
        2,
        std::array<Step, 4>{
            make_step("prepare_handoff", "Prepare the handoff", "Prepara la consegna",
                      Check::handoff_prepared),
            make_step("acknowledge_handoff", "Acknowledge the handoff",
                      "Conferma la consegna", Check::handoff_acknowledged),
            Step{},
            Step{}},
        2)};

constexpr std::string_view kHeader = "LUMEN_ONBOARD_1\n";

bool valid_progress(const Progress& progress) noexcept {
    for (std::size_t i = 0; i < tutorial_count; ++i) {
        const Tutorial& item = kCatalog[i];
        const TutorialProgress& entry = progress.tutorials[i];
        const std::uint32_t valid_mask =
            (std::uint32_t{1} << item.step_count) - std::uint32_t{1};

        if (entry.cursor > item.step_count ||
            (entry.skipped_steps & ~valid_mask) != 0 ||
            ((!entry.started) &&
             (entry.skipped || entry.cursor != 0 ||
              entry.skipped_steps != 0))) {
            return false;
        }
    }
    return true;
}

bool parse_uint(std::string_view token, std::uint32_t& value) noexcept {
    if (token.empty()) {
        return false;
    }

    std::uint32_t parsed = 0;
    for (const char character : token) {
        if (character < '0' || character > '9') {
            return false;
        }
        const auto digit = static_cast<std::uint32_t>(character - '0');
        if (parsed > (std::numeric_limits<std::uint32_t>::max() - digit) / 10) {
            return false;
        }
        parsed = parsed * 10 + digit;
    }

    value = parsed;
    return true;
}

bool parse_progress_line(std::string_view line, std::size_t expected_index,
                         TutorialProgress& entry) noexcept {
    std::array<std::uint32_t, 5> fields{};
    std::size_t position = 0;

    for (std::size_t i = 0; i < fields.size(); ++i) {
        const std::size_t delimiter = line.find(',', position);
        if ((i < fields.size() - 1 && delimiter == std::string_view::npos) ||
            (i == fields.size() - 1 && delimiter != std::string_view::npos)) {
            return false;
        }

        const std::size_t end =
            delimiter == std::string_view::npos ? line.size() : delimiter;
        if (!parse_uint(line.substr(position, end - position), fields[i])) {
            return false;
        }
        position = end + 1;
    }

    if (fields[0] != expected_index || fields[1] > 1 || fields[2] > 1) {
        return false;
    }

    const Tutorial& item = kCatalog[expected_index];
    const std::uint32_t valid_mask =
        (std::uint32_t{1} << item.step_count) - std::uint32_t{1};
    if (fields[3] > item.step_count || (fields[4] & ~valid_mask) != 0) {
        return false;
    }

    entry.cursor = static_cast<std::uint8_t>(fields[3]);
    entry.started = fields[1] != 0;
    entry.skipped = fields[2] != 0;
    entry.skipped_steps = fields[4];
    return true;
}

bool all_steps_satisfied(const Tutorial& item,
                         const SimulatedProgramState& state) noexcept {
    for (std::size_t i = 0; i < item.step_count; ++i) {
        if (!check_satisfied(item.steps[i].completion, state)) {
            return false;
        }
    }
    return true;
}

}  // namespace

const std::array<Tutorial, tutorial_count>& catalog() noexcept {
    return kCatalog;
}

const Tutorial* find_tutorial(TutorialId id) noexcept {
    const std::size_t index = index_of(id);
    return index < kCatalog.size() ? &kCatalog[index] : nullptr;
}

std::string_view localized_title(const Tutorial& tutorial,
                                 Language language) noexcept {
    return language == Language::it ? tutorial.title_it : tutorial.title_en;
}

std::string_view localized_intro(const Tutorial& tutorial,
                                 Language language) noexcept {
    return language == Language::it ? tutorial.intro_it : tutorial.intro_en;
}

std::string_view localized_label(const Step& step,
                                 Language language) noexcept {
    return language == Language::it ? step.label_it : step.label_en;
}

bool check_satisfied(Check check,
                     const SimulatedProgramState& state) noexcept {
    switch (check) {
        case Check::fixture_selected:
            return state.fixture_selected;
        case Check::fixture_patched:
            return state.fixture_patched;
        case Check::patch_verified:
            return state.patch_verified;
        case Check::cue_created:
            return state.cue_created;
        case Check::cue_has_look:
            return state.cue_has_look;
        case Check::cue_previewed:
            return state.cue_previewed;
        case Check::safety_limit_set:
            return state.safety_limit_set;
        case Check::virtual_blackout_verified:
            return state.virtual_blackout_verified;
        case Check::safety_envelope_enabled:
            return state.safety_envelope_enabled;
        case Check::handoff_prepared:
            return state.handoff_prepared;
        case Check::handoff_acknowledged:
            return state.handoff_acknowledged;
    }
    return false;
}

bool completion_satisfied(TutorialId id,
                          const SimulatedProgramState& state) noexcept {
    const Tutorial* item = find_tutorial(id);
    return item != nullptr && all_steps_satisfied(*item, state);
}

bool is_available(TutorialId id,
                  const SimulatedProgramState& state) noexcept {
    const Tutorial* item = find_tutorial(id);
    if (item == nullptr) {
        return false;
    }

    for (std::size_t i = 0; i < item->prerequisite_count; ++i) {
        if (!completion_satisfied(item->prerequisites[i], state)) {
            return false;
        }
    }
    return true;
}

TutorialStatus status(TutorialId id, const Progress& progress,
                      const SimulatedProgramState& state) noexcept {
    const Tutorial* item = find_tutorial(id);
    if (item == nullptr) {
        return TutorialStatus::locked;
    }
    if (completion_satisfied(id, state)) {
        return TutorialStatus::completed;
    }
    if (!is_available(id, state)) {
        return TutorialStatus::locked;
    }

    const TutorialProgress& entry = progress.tutorials[index_of(id)];
    if (entry.skipped) {
        return TutorialStatus::skipped;
    }
    return entry.started ? TutorialStatus::in_progress
                         : TutorialStatus::not_started;
}

const Step* current_step(TutorialId id, const Progress& progress,
                         const SimulatedProgramState& state) noexcept {
    const Tutorial* item = find_tutorial(id);
    if (item == nullptr || !is_available(id, state) ||
        completion_satisfied(id, state)) {
        return nullptr;
    }

    const TutorialProgress& entry = progress.tutorials[index_of(id)];
    if (!entry.started || entry.skipped) {
        return nullptr;
    }

    for (std::size_t i = entry.cursor; i < item->step_count; ++i) {
        if (!check_satisfied(item->steps[i].completion, state)) {
            return &item->steps[i];
        }
    }
    return nullptr;
}

bool start(TutorialId id, Progress& progress,
           const SimulatedProgramState& state) noexcept {
    if (!is_available(id, state)) {
        return false;
    }

    const std::size_t index = index_of(id);
    TutorialProgress& entry = progress.tutorials[index];
    if (completion_satisfied(id, state)) {
        refresh(id, progress, state);
        return true;
    }
    entry.started = true;
    entry.skipped = false;
    refresh(id, progress, state);
    return true;
}

void refresh(TutorialId id, Progress& progress,
             const SimulatedProgramState& state) noexcept {
    const Tutorial* item = find_tutorial(id);
    if (item == nullptr) {
        return;
    }

    TutorialProgress& entry = progress.tutorials[index_of(id)];
    if (all_steps_satisfied(*item, state)) {
        entry.started = true;
        entry.cursor = item->step_count;
        entry.skipped = false;
        return;
    }
    if (!entry.started) {
        return;
    }

    while (entry.cursor < item->step_count &&
           check_satisfied(item->steps[entry.cursor].completion, state)) {
        ++entry.cursor;
    }
}

bool skip_current_step(TutorialId id, Progress& progress,
                       const SimulatedProgramState& state) noexcept {
    if (!is_available(id, state)) {
        return false;
    }
    refresh(id, progress, state);

    const Tutorial* item = find_tutorial(id);
    const Step* step = current_step(id, progress, state);
    if (item == nullptr || step == nullptr) {
        return false;
    }

    TutorialProgress& entry = progress.tutorials[index_of(id)];
    if (entry.cursor >= item->step_count) {
        return false;
    }
    entry.skipped_steps |= std::uint32_t{1} << entry.cursor;
    ++entry.cursor;
    return true;
}

bool skip_tutorial(TutorialId id, Progress& progress,
                   const SimulatedProgramState& state) noexcept {
    if (!is_available(id, state) || completion_satisfied(id, state)) {
        return false;
    }

    TutorialProgress& entry = progress.tutorials[index_of(id)];
    entry.started = true;
    entry.skipped = true;
    return true;
}

bool resume(TutorialId id, Progress& progress,
            const SimulatedProgramState& state) noexcept {
    const Tutorial* item = find_tutorial(id);
    if (item == nullptr || !is_available(id, state) ||
        completion_satisfied(id, state)) {
        return false;
    }

    TutorialProgress& entry = progress.tutorials[index_of(id)];
    entry.started = true;
    entry.skipped = false;
    entry.cursor = 0;
    while (entry.cursor < item->step_count &&
           check_satisfied(item->steps[entry.cursor].completion, state)) {
        ++entry.cursor;
    }
    return true;
}

std::string encode_progress(const Progress& progress) {
    if (!valid_progress(progress)) {
        return {};
    }

    std::string encoded{kHeader};
    for (std::size_t i = 0; i < tutorial_count; ++i) {
        const TutorialProgress& entry = progress.tutorials[i];
        encoded += std::to_string(i);
        encoded += ',';
        encoded += entry.started ? '1' : '0';
        encoded += ',';
        encoded += entry.skipped ? '1' : '0';
        encoded += ',';
        encoded += std::to_string(entry.cursor);
        encoded += ',';
        encoded += std::to_string(entry.skipped_steps);
        encoded += '\n';
    }
    return encoded;
}

bool decode_progress(std::string_view encoded, Progress& progress) noexcept {
    if (encoded.size() < kHeader.size() ||
        encoded.substr(0, kHeader.size()) != kHeader) {
        return false;
    }

    Progress parsed{};
    std::size_t position = kHeader.size();
    for (std::size_t i = 0; i < tutorial_count; ++i) {
        const std::size_t newline = encoded.find('\n', position);
        if (newline == std::string_view::npos ||
            !parse_progress_line(encoded.substr(position, newline - position),
                                 i, parsed.tutorials[i])) {
            return false;
        }
        position = newline + 1;
    }

    if (position != encoded.size() || !valid_progress(parsed)) {
        return false;
    }
    progress = parsed;
    return true;
}

}  // namespace lumen::onboard

#include "lumen/onboard/onboard.hpp"

#include <iostream>
#include <string>

using namespace lumen::onboard;

namespace {
int checks = 0;
int failures = 0;

#define CHECK(condition)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(condition)) {                                                   \
            ++failures;                                                       \
            std::cerr << "CHECK FAIL " << #condition << '\n';                 \
        }                                                                     \
    } while (false)
}  // namespace

int main() {
    CHECK(catalog().size() == 4);
    CHECK(find_tutorial(TutorialId::patch_first_fixture) != nullptr);
    CHECK(find_tutorial(static_cast<TutorialId>(99)) == nullptr);

    const Tutorial* patch =
        find_tutorial(TutorialId::patch_first_fixture);
    const Tutorial* build = find_tutorial(TutorialId::build_cue);
    const Tutorial* safety = find_tutorial(TutorialId::safety_envelope);
    const Tutorial* handoff = find_tutorial(TutorialId::director_handoff);
    CHECK(build != nullptr && handoff != nullptr); // coordinator fix unused

    CHECK(localized_title(*patch, Language::en) !=
          localized_title(*patch, Language::it));
    CHECK(!localized_intro(*safety, Language::it).empty());
    CHECK(localized_label(patch->steps[0], Language::it) !=
          localized_label(patch->steps[0], Language::en));

    Progress progress{};
    SimulatedProgramState state{};

    CHECK(status(TutorialId::patch_first_fixture, progress, state) ==
          TutorialStatus::not_started);
    CHECK(status(TutorialId::build_cue, progress, state) ==
          TutorialStatus::locked);
    CHECK(!start(TutorialId::build_cue, progress, state));
    CHECK(!is_available(TutorialId::safety_envelope, state));
    CHECK(!is_available(TutorialId::director_handoff, state));

    CHECK(start(TutorialId::patch_first_fixture, progress, state));
    CHECK(current_step(TutorialId::patch_first_fixture, progress, state)->key ==
          "select_fixture");
    CHECK(skip_tutorial(TutorialId::patch_first_fixture, progress, state));
    CHECK(status(TutorialId::patch_first_fixture, progress, state) ==
          TutorialStatus::skipped);
    CHECK(resume(TutorialId::patch_first_fixture, progress, state));
    CHECK(current_step(TutorialId::patch_first_fixture, progress, state)->key ==
          "select_fixture");

    state.fixture_selected = true;
    refresh(TutorialId::patch_first_fixture, progress, state);
    CHECK(current_step(TutorialId::patch_first_fixture, progress, state)->key ==
          "assign_addresses");
    CHECK(skip_current_step(TutorialId::patch_first_fixture, progress, state));
    CHECK(progress.tutorials[0].cursor == 2);

    const std::string encoded = encode_progress(progress);
    Progress restored{};
    CHECK(!encoded.empty());
    CHECK(decode_progress(encoded, restored));
    CHECK(restored == progress);

    state.fixture_patched = true;
    state.patch_verified = true;
    refresh(TutorialId::patch_first_fixture, progress, state);
    CHECK(completion_satisfied(TutorialId::patch_first_fixture, state));
    CHECK(status(TutorialId::patch_first_fixture, progress, state) ==
          TutorialStatus::completed);
    CHECK(is_available(TutorialId::build_cue, state));
    CHECK(start(TutorialId::build_cue, progress, state));
    CHECK(current_step(TutorialId::build_cue, progress, state)->key ==
          "create_cue");

    state.cue_created = true;
    state.cue_has_look = true;
    state.cue_previewed = true;
    refresh(TutorialId::build_cue, progress, state);
    CHECK(completion_satisfied(TutorialId::build_cue, state));
    CHECK(status(TutorialId::build_cue, progress, state) ==
          TutorialStatus::completed);
    CHECK(is_available(TutorialId::safety_envelope, state));
    CHECK(start(TutorialId::safety_envelope, progress, state));

    state.safety_limit_set = true;
    state.virtual_blackout_verified = true;
    state.safety_envelope_enabled = true;
    refresh(TutorialId::safety_envelope, progress, state);
    CHECK(status(TutorialId::safety_envelope, progress, state) ==
          TutorialStatus::completed);
    CHECK(is_available(TutorialId::director_handoff, state));
    CHECK(start(TutorialId::director_handoff, progress, state));

    state.handoff_prepared = true;
    state.handoff_acknowledged = true;
    refresh(TutorialId::director_handoff, progress, state);
    CHECK(status(TutorialId::director_handoff, progress, state) ==
          TutorialStatus::completed);
    CHECK(current_step(TutorialId::director_handoff, progress, state) == nullptr);

    std::string malformed = encoded + "extra";
    const Progress before_malformed = restored; // coordinator fix: progress advanced since restore
    CHECK(!decode_progress(malformed, restored));
    CHECK(restored == before_malformed);
    CHECK(!encode_progress(Progress{}).empty());

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}

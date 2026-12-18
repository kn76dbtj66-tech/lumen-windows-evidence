// Coordinator C ABI for Luna Max S34.04 onboarding tutorials.
#include "lumen/onboard/onboard.hpp"
using namespace lumen::onboard;
extern "C" {
int lumen_onboard_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Progress progress{}; SimulatedProgramState state{};
    bool locked = status(TutorialId::build_cue, progress, state) ==
                  TutorialStatus::locked;
    start(TutorialId::patch_first_fixture, progress, state);
    state.fixture_selected = true;
    state.fixture_patched = true;
    state.patch_verified = true;
    refresh(TutorialId::patch_first_fixture, progress, state);
    bool completed = status(TutorialId::patch_first_fixture, progress, state) ==
                     TutorialStatus::completed;
    bool unlocked = is_available(TutorialId::build_cue, state);
    std::string enc = encode_progress(progress);
    Progress restored{};
    bool rt = decode_progress(enc, restored) && restored == progress;
    const Tutorial* t = find_tutorial(TutorialId::patch_first_fixture);
    out[0] = static_cast<double>(catalog().size());
    out[1] = locked ? 1 : 0;
    out[2] = completed ? 1 : 0;
    out[3] = unlocked ? 1 : 0;
    out[4] = rt ? 1 : 0;
    out[5] = t && localized_title(*t, Language::it) !=
                 localized_title(*t, Language::en) ? 1 : 0;
    out[6] = static_cast<double>(enc.size());
    return 7;
}
}

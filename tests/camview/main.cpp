#include "lumen/camview/camview.hpp"

#include <cmath>
#include <iostream>

namespace {

int checks = 0;
int passed = 0;

#define CHECK(...) do { \
    ++checks; \
    if ((__VA_ARGS__)) { \
        ++passed; \
    } else { \
        std::cerr << "FAIL line " << __LINE__ << ": " << #__VA_ARGS__ << '\n'; \
    } \
} while (false)

bool near(double a, double b, double epsilon = 1.0e-8) {
    return std::abs(a - b) <= epsilon;
}

bool near_vec(lumen::camview::Vec3 a, lumen::camview::Vec3 b,
              double epsilon = 1.0e-8) {
    return near(a.x, b.x, epsilon) &&
           near(a.y, b.y, epsilon) &&
           near(a.z, b.z, epsilon);
}

} // namespace

int main() {
    using namespace lumen::camview;

    CameraView view;
    CHECK(is_valid_state(view.state()));

    for (const Preset preset : {Preset::Front, Preset::Top, Preset::Iso,
                                Preset::Audience}) {
        const auto state = make_preset(preset);
        CHECK(state.has_value());
        CHECK(state && is_valid_state(*state));
    }
    CHECK(!make_preset(Preset::Front, 0.0).has_value());

    const double initial_radius = std::sqrt(
        std::pow(view.state().position.x - view.state().target.x, 2.0) +
        std::pow(view.state().position.y - view.state().target.y, 2.0) +
        std::pow(view.state().position.z - view.state().target.z, 2.0));
    view.orbit(0.25, 0.1);
    const double orbit_radius = std::sqrt(
        std::pow(view.state().position.x - view.state().target.x, 2.0) +
        std::pow(view.state().position.y - view.state().target.y, 2.0) +
        std::pow(view.state().position.z - view.state().target.z, 2.0));
    CHECK(near(initial_radius, orbit_radius));

    const Vec3 before_pan = view.state().position;
    view.pan(1.0, 0.5);
    CHECK(!near_vec(before_pan, view.state().position));

    const double before_zoom = std::sqrt(
        std::pow(view.state().position.x - view.state().target.x, 2.0) +
        std::pow(view.state().position.y - view.state().target.y, 2.0) +
        std::pow(view.state().position.z - view.state().target.z, 2.0));
    view.zoom(0.5);
    const double after_zoom = std::sqrt(
        std::pow(view.state().position.x - view.state().target.x, 2.0) +
        std::pow(view.state().position.y - view.state().target.y, 2.0) +
        std::pow(view.state().position.z - view.state().target.z, 2.0));
    CHECK(near(after_zoom, before_zoom * 0.5));

    CameraState walk_state{
        {0.0, 2.0, 0.0}, {0.0, 2.0, -4.0}, {0.0, 1.0, 0.0}, 60.0
    };
    CHECK(view.set_state(walk_state));
    CHECK(view.set_floor_height(0.0));
    CHECK(view.set_mode(Mode::Walk));
    view.move({1.0, -9.0, 0.0});
    CHECK(near(view.state().position.y, 2.0));
    CHECK(near(view.state().position.x, 1.0));

    CameraState below_floor{
        {0.0, -2.0, 0.0}, {0.0, -2.0, -4.0}, {0.0, 1.0, 0.0}, 60.0
    };
    CHECK(view.set_state(below_floor));
    CHECK(near(view.state().position.y, 0.0));
    CHECK(near(view.state().target.y, 0.0));

    CHECK(view.set_mode(Mode::Fly));
    view.move({0.0, -3.0, 0.0});
    CHECK(near(view.state().position.y, -3.0));

    CHECK(view.set_state(walk_state));
    CHECK(view.set_mode(Mode::Walk));
    view.move_local(1.0, 0.0, 5.0);
    CHECK(near(view.state().position.y, walk_state.position.y));

    CHECK(view.save_slot(0));
    CHECK(!view.save_slot(4));
    const CameraState saved = view.state();
    view.pan(2.0, 0.0);
    CHECK(view.recall_slot(0));
    CHECK(near_vec(view.state().position, saved.position));
    CHECK(!view.recall_slot(1));

    const auto target = make_preset(Preset::Iso);
    CHECK(target.has_value());
    CHECK(target && view.start_transition(*target, 6.0));
    CHECK(view.transition_active());
    const auto plan = view.active_transition();
    CHECK(plan.has_value());
    const CameraState halfway = plan->sample(3.0);
    view.advance_transition(3.0);
    CHECK(near_vec(view.state().position, halfway.position));
    CHECK(view.transition_active());
    view.advance_transition(3.0);
    CHECK(!view.transition_active());
    CHECK(near_vec(view.state().position, target->position));

    const std::string state_data = encode(view.state());
    const auto decoded_state = decode_state(state_data);
    CHECK(decoded_state.has_value());
    CHECK(decoded_state && near_vec(decoded_state->position, view.state().position));
    CHECK(!decode_state("not,a,camera,state").has_value());

    CHECK(view.save_slot(2));
    const std::string model_data = view.encode();
    CameraView restored;
    CHECK(CameraView::decode(model_data, restored));
    CHECK(near_vec(restored.state().position, view.state().position));
    CHECK(restored.slots()[2].valid);
    CHECK(near_vec(restored.slots()[2].state.position,
                   view.slots()[2].state.position));
    CHECK(!CameraView::decode("LCV0", restored));

    std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
    return passed == checks ? 0 : 1;
}

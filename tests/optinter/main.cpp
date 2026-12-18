#include "lumen/optinter/optinter.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace lumen::optinter;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                      \
  do {                                                          \
    ++checks;                                                    \
    if (!(expression)) {                                         \
      ++failures;                                                \
      std::cerr << "FAIL line " << __LINE__ << ": " #expression \
                << '\n';                                        \
    }                                                           \
  } while (false)

bool near(double left, double right) {
  return std::abs(left - right) < 1e-10;
}

bool same_profile(const BeamProfile& left, const BeamProfile& right) {
  return near(left.wavelength_nm, right.wavelength_nm) &&
         near(left.divergence_mrad, right.divergence_mrad) &&
         near(left.intensity, right.intensity) && near(left.focus, right.focus) &&
         left.shutter_open == right.shutter_open && left.gobo == right.gobo;
}

}  // namespace

int main() {
  BeamEngine engine;
  CHECK(engine.interactions().all().size() == 7);
  CHECK(kPerfBudget.max_beams >= 2);

  BeamProfile first{520.0, 2.0, 0.4, 0.3, false, "star field"};
  BeamProfile second{620.0, 3.0, 0.8, 0.7, true, "dots"};
  CHECK(engine.add_beam({"beam-a", "Amber", first}));
  CHECK(engine.add_beam({"beam-b", "Blue", second}));
  CHECK(!engine.add_beam({"beam-a", "Duplicate", first}));
  CHECK(!engine.add_beam(
      {"bad", "Invalid", BeamProfile{900.0, 1.0, 0.5, 0.5, false, {}}}));

  CHECK(engine.set_selection({"beam-b", "beam-a", "beam-a"}));
  CHECK(engine.selected_ids().size() == 2);
  CHECK(!engine.set_selection({"missing"}));
  CHECK(engine.selected_ids().size() == 2);

  BeamFilter filter;
  filter.query = "AMBER";
  CHECK(engine.search(filter) == std::vector<std::string>{"beam-a"});
  filter.query.clear();
  filter.min_wavelength_nm = 600.0;
  filter.shutter_open = true;
  CHECK(engine.search(filter) == std::vector<std::string>{"beam-b"});
  filter.min_wavelength_nm = 700.0;
  filter.max_wavelength_nm = 600.0;
  CHECK(engine.search(filter).empty());

  const BatchPreview preview =
      engine.preview_batch({"beam-a", "beam-b"},
                           {"intensity.set", 0.6, false, {}});
  CHECK(preview.ok && preview.before.size() == 2 && preview.after.size() == 2);
  CHECK(near(engine.find_beam("beam-a")->profile.intensity, 0.4));
  const BatchResult applied =
      engine.apply_selected({"intensity.set", 0.6, false, {}});
  CHECK(applied.ok && applied.affected == 2);
  CHECK(near(engine.find_beam("beam-b")->profile.intensity, 0.6));
  CHECK(engine.undo());
  CHECK(near(engine.find_beam("beam-a")->profile.intensity, 0.4));
  CHECK(engine.redo());
  CHECK(near(engine.find_beam("beam-a")->profile.intensity, 0.6));

  const BatchResult rejected =
      engine.apply_batch({"beam-a", "missing"},
                         {"intensity.set", 0.9, false, {}});
  CHECK(!rejected.ok);
  CHECK(near(engine.find_beam("beam-a")->profile.intensity, 0.6));
  CHECK(!engine.apply_batch({"beam-a"}, {"intensity.set", 2.0, false, {}}).ok);

  const auto info = engine.accessibility("beam-a");
  CHECK(info.has_value() && info->selected && info->actions.size() == 2);
  CHECK(engine.invoke_accessible_action("beam-a", "shutter.toggle"));
  CHECK(engine.find_beam("beam-a")->profile.shutter_open);
  CHECK(engine.invoke_accessible_action("beam-a", "selection.toggle"));
  CHECK(!engine.accessibility("beam-a")->selected);

  const auto rendered = engine.render_model(10.0);
  CHECK(rendered.size() == 2);
  CHECK(near(rendered[0].footprint_diameter_m, 0.02));
  CHECK(near(rendered[0].brightness, 0.6));
  CHECK(engine.render_model(-1.0).empty());

  std::string encoded;
  CHECK(ProfileCodec::encode(first, encoded));
  BeamProfile decoded;
  CHECK(ProfileCodec::decode(encoded, decoded));
  CHECK(same_profile(first, decoded));
  BeamProfile unchanged = second;
  CHECK(!ProfileCodec::decode("v1|bad", unchanged));
  CHECK(same_profile(second, unchanged));

  std::vector<Beam> ai_read;
  CHECK(engine.read_for_ai({}, ai_read));
  CHECK(ai_read.size() == 2);
  const auto suggestion = engine.suggest_balanced_intensity(
      "intent-1", {"beam-a", "beam-b"}, "Balance the selected beams.");
  CHECK(suggestion.has_value());
  CHECK(near(suggestion->request.number, 0.6));
  const AiPreview ai_preview = engine.preview_ai_intent(*suggestion);
  CHECK(ai_preview.ok && ai_preview.before.size() == 2);
  CHECK(near(engine.find_beam("beam-b")->profile.intensity, 0.6));
  const BatchResult ai_applied = engine.apply_ai_intent(*suggestion);
  CHECK(ai_applied.ok && ai_applied.affected == 2);
  CHECK(near(engine.find_beam("beam-b")->profile.intensity, 0.6));
  CHECK(engine.explainability("intent-1") != nullptr);
  CHECK(engine.teach_ai_intent("intent-1", "Good balance."));
  CHECK(engine.explainability("intent-1")->taught);
  CHECK(!engine.apply_ai_intent(*suggestion).ok);

  if (failures == 0) {
    std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
    return 0;
  }
  std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
  return 1;
}

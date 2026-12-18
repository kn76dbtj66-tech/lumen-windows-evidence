#include "lumen/datainter/datainter.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace lumen::datainter;

int main() {
  std::size_t checks = 0;
#define CHECK(condition)                                                     \
  do {                                                                       \
    ++checks;                                                                \
    if (!(condition)) {                                                      \
      std::cerr << "CHECK FAIL at " << checks << ": " << #condition << '\n'; \
      return 1;                                                              \
    }                                                                        \
  } while (false)

  Registry registry;
  CHECK(!registry.add_dataset({"", "Missing id", "", "", ""}));
  CHECK(registry.add_dataset(
      {"set-a", "Moon collection", "manual entry", "CC0", "metadata only"}));
  CHECK(!registry.add_dataset(
      {"set-a", "Duplicate", "manual entry", "CC0", ""}));

  const auto status = registry.dataset_status("set-a");
  CHECK(status.has_value());
  CHECK(status->provenance == ProvenanceStatus::unverified);
  CHECK(status->training_blocked);
  CHECK(!registry.dataset_status("missing").has_value());

  CHECK(registry.add_sample({"s-1", "set-a", "Moon surface",
                             {"moon", "image"}, SampleSplit::train, false}));
  CHECK(registry.add_sample({"s-2", "set-a", "Mars surface",
                             {"mars"}, SampleSplit::validation, false}));
  CHECK(registry.add_sample({"s-3", "set-a", "Moon horizon",
                             {"moon"}, SampleSplit::test, true}));
  CHECK(!registry.add_sample({"s-4", "missing", "Invalid owner", {},
                              SampleSplit::unspecified, false}));
  CHECK(!registry.add_sample({"s-1", "set-a", "Duplicate id", {},
                              SampleSplit::unspecified, false}));
  CHECK(registry.dataset_count() == 1U);
  CHECK(registry.sample_count() == 3U);

  Filter filter;
  filter.query = "moon";
  filter.tag = "moon";
  filter.split = SampleSplit::test;
  CHECK(registry.set_filter(filter));
  CHECK(registry.filtered_samples().size() == 1U);
  filter.dataset_id = "missing";
  CHECK(!registry.set_filter(filter));

  const std::vector<std::string> pair{"s-1", "s-2"};
  CHECK(registry.apply_batch(BatchAction::select, pair));
  CHECK(registry.selection_count() == 2U);
  const std::vector<std::string> duplicate_toggle{"s-2", "s-2"};
  CHECK(registry.apply_batch(BatchAction::toggle, duplicate_toggle));
  CHECK(registry.selection_count() == 1U);
  CHECK(registry.is_selected("s-1"));
  CHECK(!registry.is_selected("s-2"));

  CHECK(registry.apply_batch(BatchAction::add_tag, pair, "reviewed"));
  CHECK(registry.sample("s-1")->tags.size() == 3U);
  const std::string original_label = registry.sample("s-1")->label;
  const std::vector<std::string> invalid_batch{"s-1", "absent"};
  CHECK(!registry.apply_batch(BatchAction::set_label, invalid_batch, "changed"));
  CHECK(registry.sample("s-1")->label == original_label);
  CHECK(registry.apply_batch(BatchAction::assign_test, pair));
  CHECK(registry.sample("s-1")->split == SampleSplit::test);
  CHECK(registry.filtered_samples().size() == 2U);

  CHECK(registry.apply_input(
      {InputDevice::keyboard, InputAction::clear_selection, "", false}));
  CHECK(registry.last_input_device() == InputDevice::keyboard);
  CHECK(registry.apply_input(
      {InputDevice::mouse, InputAction::focus, "s-3", false}));
  CHECK(registry.focused_id() == "s-3");
  CHECK(registry.apply_input(
      {InputDevice::touch, InputAction::activate, "s-3", false}));
  CHECK(registry.last_input_device() == InputDevice::touch);
  CHECK(registry.apply_input(
      {InputDevice::keyboard, InputAction::select_visible, "", true}));
  CHECK(registry.selection_count() == 2U);

  registry.set_accessibility({true, false, true});
  const auto accessible = registry.accessibility_items();
  CHECK(accessible.size() == 2U);
  CHECK(accessible[0].role == "option");
  CHECK(accessible[0].set_size == 2U);
  CHECK(accessible[1].disabled);

  const Profile saved = registry.profile();
  const std::string encoded = encode_profile(saved);
  const auto decoded = decode_profile(encoded);
  CHECK(decoded.has_value());
  CHECK(encode_profile(*decoded) == encoded);
  Registry restored;
  CHECK(restored.add_dataset(
      {"set-a", "Moon collection", "manual entry", "CC0", "metadata only"}));
  CHECK(restored.add_sample({"s-1", "set-a", "Moon surface",
                             {"moon", "image", "reviewed"}, SampleSplit::test,
                             false}));
  CHECK(restored.add_sample({"s-2", "set-a", "Mars surface",
                             {"mars", "reviewed"}, SampleSplit::test, false}));
  CHECK(restored.add_sample({"s-3", "set-a", "Moon horizon",
                             {"moon"}, SampleSplit::test, true}));
  CHECK(restored.set_profile(*decoded));
  CHECK(restored.profile().selected_ids == saved.selected_ids);
  CHECK(!decode_profile("bad"));

  std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
  return 0;
}

#pragma once

#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::datainter {

enum class ProvenanceStatus { unverified };
enum class SampleSplit { unspecified, train, validation, test };
enum class InputDevice { keyboard, mouse, touch };
enum class InputAction { activate, toggle, clear_selection, select_visible, focus };
enum class BatchAction {
  select,
  deselect,
  toggle,
  assign_train,
  assign_validation,
  assign_test,
  clear_split,
  exclude,
  include,
  add_tag,
  remove_tag,
  set_label
};

struct DatasetMetadata {
  std::string id;
  std::string name;
  std::string source;
  std::string license;
  std::string notes;
};

struct DatasetStatus {
  ProvenanceStatus provenance{ProvenanceStatus::unverified};
  bool training_blocked{true};
};

struct SampleMetadata {
  std::string id;
  std::string dataset_id;
  std::string label;
  std::vector<std::string> tags;
  SampleSplit split{SampleSplit::unspecified};
  bool excluded_from_training{false};
};

struct Filter {
  std::string query;
  std::string dataset_id;
  std::string tag;
  std::optional<SampleSplit> split;
  bool include_excluded{true};
  bool selected_only{false};
};

struct AccessibilitySettings {
  bool announce_selection{true};
  bool announce_filter_results{true};
  bool include_dataset_in_label{true};
};

struct Profile {
  Filter filter;
  std::vector<std::string> selected_ids;
  std::string focused_id;
  AccessibilitySettings accessibility;
};

struct InputEvent {
  InputDevice device{InputDevice::keyboard};
  InputAction action{InputAction::activate};
  std::string target_id;
  bool additive{false};
};

struct AccessibleItem {
  std::string id;
  std::string role{"option"};
  std::string label;
  std::string description;
  bool selected{false};
  bool focused{false};
  bool disabled{false};
  std::size_t position{0};
  std::size_t set_size{0};
};

class Registry {
 public:
  bool add_dataset(DatasetMetadata metadata);
  bool add_sample(SampleMetadata metadata);

  const DatasetMetadata* dataset(std::string_view id) const noexcept;
  const SampleMetadata* sample(std::string_view id) const noexcept;
  std::optional<DatasetStatus> dataset_status(std::string_view id) const noexcept;

  std::size_t dataset_count() const noexcept;
  std::size_t sample_count() const noexcept;
  const std::vector<DatasetMetadata>& datasets() const noexcept;
  const std::vector<SampleMetadata>& samples() const noexcept;

  bool set_filter(Filter filter);
  const Filter& filter() const noexcept;
  std::vector<const SampleMetadata*> filtered_samples() const;

  bool select(std::string_view id, bool additive = false);
  bool deselect(std::string_view id);
  bool toggle(std::string_view id);
  void clear_selection() noexcept;
  bool select_visible(bool additive = false);
  bool apply_batch(BatchAction action,
                   const std::vector<std::string>& ids,
                   std::string_view value = {});
  bool is_selected(std::string_view id) const noexcept;
  std::size_t selection_count() const noexcept;
  std::vector<std::string> selected_ids() const;

  bool apply_input(const InputEvent& event);
  std::optional<InputDevice> last_input_device() const noexcept;
  const std::string& focused_id() const noexcept;

  void set_accessibility(AccessibilitySettings settings) noexcept;
  const AccessibilitySettings& accessibility() const noexcept;
  std::vector<AccessibleItem> accessibility_items() const;

  Profile profile() const;
  bool set_profile(const Profile& profile);

 private:
  const DatasetMetadata* find_dataset(std::string_view id) const noexcept;
  SampleMetadata* find_sample_mutable(std::string_view id) noexcept;
  const SampleMetadata* find_sample(std::string_view id) const noexcept;
  bool matches(const SampleMetadata& sample) const;

  std::vector<DatasetMetadata> datasets_;
  std::vector<SampleMetadata> samples_;
  std::set<std::string> selected_;
  Filter filter_;
  AccessibilitySettings accessibility_;
  std::string focused_id_;
  std::optional<InputDevice> last_input_device_;
};

std::string encode_profile(const Profile& profile);
std::optional<Profile> decode_profile(std::string_view encoded);

}  // namespace lumen::datainter

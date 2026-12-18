#include "lumen/datainter/datainter.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <string>
#include <system_error>
#include <utility>

namespace lumen::datainter {
namespace {

char fold_ascii(char value) noexcept {
  if (value >= 'A' && value <= 'Z') {
    return static_cast<char>(value - 'A' + 'a');
  }
  return value;
}

bool equal_folded(std::string_view left, std::string_view right) noexcept {
  if (left.size() != right.size()) {
    return false;
  }
  for (std::size_t i = 0; i < left.size(); ++i) {
    if (fold_ascii(left[i]) != fold_ascii(right[i])) {
      return false;
    }
  }
  return true;
}

bool contains_folded(std::string_view text, std::string_view query) noexcept {
  if (query.empty()) {
    return true;
  }
  if (query.size() > text.size()) {
    return false;
  }
  for (std::size_t i = 0; i <= text.size() - query.size(); ++i) {
    bool matches = true;
    for (std::size_t j = 0; j < query.size(); ++j) {
      if (fold_ascii(text[i + j]) != fold_ascii(query[j])) {
        matches = false;
        break;
      }
    }
    if (matches) {
      return true;
    }
  }
  return false;
}

bool valid_split(SampleSplit split) noexcept {
  switch (split) {
    case SampleSplit::unspecified:
    case SampleSplit::train:
    case SampleSplit::validation:
    case SampleSplit::test:
      return true;
  }
  return false;
}

std::string split_token(SampleSplit split) {
  switch (split) {
    case SampleSplit::unspecified:
      return "unspecified";
    case SampleSplit::train:
      return "train";
    case SampleSplit::validation:
      return "validation";
    case SampleSplit::test:
      return "test";
  }
  return "invalid";
}

bool parse_split(std::string_view token, SampleSplit& split) noexcept {
  if (token == "unspecified") {
    split = SampleSplit::unspecified;
  } else if (token == "train") {
    split = SampleSplit::train;
  } else if (token == "validation") {
    split = SampleSplit::validation;
  } else if (token == "test") {
    split = SampleSplit::test;
  } else {
    return false;
  }
  return true;
}

void append_field(std::string& output, std::string_view value) {
  output += std::to_string(value.size());
  output.push_back(':');
  if (!value.empty()) {
    output.append(value.data(), value.size());
  }
}

bool read_field(std::string_view encoded, std::size_t& cursor,
                std::string& value) {
  const std::size_t start = cursor;
  std::size_t length = 0;
  bool has_digit = false;

  while (cursor < encoded.size() && encoded[cursor] >= '0' &&
         encoded[cursor] <= '9') {
    has_digit = true;
    const std::size_t digit =
        static_cast<std::size_t>(encoded[cursor] - '0');
    if (length > (std::numeric_limits<std::size_t>::max() - digit) / 10U) {
      return false;
    }
    length = length * 10U + digit;
    ++cursor;
  }

  if (!has_digit || cursor >= encoded.size() || encoded[cursor] != ':') {
    cursor = start;
    return false;
  }
  ++cursor;
  if (length > encoded.size() - cursor) {
    cursor = start;
    return false;
  }

  value.assign(encoded.substr(cursor, length));
  cursor += length;
  return true;
}

bool parse_size(std::string_view text, std::size_t& value) noexcept {
  if (text.empty()) {
    return false;
  }
  const char* begin = text.data();
  const char* end = begin + text.size();
  const auto result = std::from_chars(begin, end, value);
  return result.ec == std::errc{} && result.ptr == end;
}

bool parse_bool(std::string_view text, bool& value) noexcept {
  if (text == "0") {
    value = false;
    return true;
  }
  if (text == "1") {
    value = true;
    return true;
  }
  return false;
}

bool valid_device(InputDevice device) noexcept {
  switch (device) {
    case InputDevice::keyboard:
    case InputDevice::mouse:
    case InputDevice::touch:
      return true;
  }
  return false;
}

}  // namespace

bool Registry::add_dataset(DatasetMetadata metadata) {
  if (metadata.id.empty() || metadata.name.empty() ||
      find_dataset(metadata.id) != nullptr) {
    return false;
  }
  datasets_.push_back(std::move(metadata));
  return true;
}

bool Registry::add_sample(SampleMetadata metadata) {
  if (metadata.id.empty() || metadata.dataset_id.empty() ||
      find_dataset(metadata.dataset_id) == nullptr ||
      find_sample(metadata.id) != nullptr || !valid_split(metadata.split)) {
    return false;
  }
  samples_.push_back(std::move(metadata));
  return true;
}

const DatasetMetadata* Registry::find_dataset(std::string_view id) const noexcept {
  for (const auto& item : datasets_) {
    if (std::string_view(item.id) == id) {
      return &item;
    }
  }
  return nullptr;
}

const DatasetMetadata* Registry::dataset(std::string_view id) const noexcept {
  return find_dataset(id);
}

SampleMetadata* Registry::find_sample_mutable(std::string_view id) noexcept {
  for (auto& item : samples_) {
    if (std::string_view(item.id) == id) {
      return &item;
    }
  }
  return nullptr;
}

const SampleMetadata* Registry::find_sample(std::string_view id) const noexcept {
  for (const auto& item : samples_) {
    if (std::string_view(item.id) == id) {
      return &item;
    }
  }
  return nullptr;
}

const SampleMetadata* Registry::sample(std::string_view id) const noexcept {
  return find_sample(id);
}

std::optional<DatasetStatus> Registry::dataset_status(
    std::string_view id) const noexcept {
  if (find_dataset(id) == nullptr) {
    return std::nullopt;
  }
  return DatasetStatus{};
}

std::size_t Registry::dataset_count() const noexcept {
  return datasets_.size();
}

std::size_t Registry::sample_count() const noexcept {
  return samples_.size();
}

const std::vector<DatasetMetadata>& Registry::datasets() const noexcept {
  return datasets_;
}

const std::vector<SampleMetadata>& Registry::samples() const noexcept {
  return samples_;
}

bool Registry::set_filter(Filter filter) {
  if ((!filter.dataset_id.empty() && find_dataset(filter.dataset_id) == nullptr) ||
      (filter.split.has_value() && !valid_split(*filter.split))) {
    return false;
  }
  filter_ = std::move(filter);
  return true;
}

const Filter& Registry::filter() const noexcept {
  return filter_;
}

bool Registry::matches(const SampleMetadata& item) const {
  if (!filter_.dataset_id.empty() && item.dataset_id != filter_.dataset_id) {
    return false;
  }
  if (filter_.split.has_value() && item.split != *filter_.split) {
    return false;
  }
  if (!filter_.include_excluded && item.excluded_from_training) {
    return false;
  }
  if (filter_.selected_only && selected_.find(item.id) == selected_.end()) {
    return false;
  }
  if (!filter_.tag.empty()) {
    const bool has_tag = std::any_of(
        item.tags.begin(), item.tags.end(),
        [this](const std::string& tag) {
          return equal_folded(tag, filter_.tag);
        });
    if (!has_tag) {
      return false;
    }
  }
  if (filter_.query.empty()) {
    return true;
  }

  const auto* owner = find_dataset(item.dataset_id);
  if (contains_folded(item.id, filter_.query) ||
      contains_folded(item.label, filter_.query)) {
    return true;
  }
  for (const auto& tag : item.tags) {
    if (contains_folded(tag, filter_.query)) {
      return true;
    }
  }
  return owner != nullptr &&
         (contains_folded(owner->name, filter_.query) ||
          contains_folded(owner->source, filter_.query) ||
          contains_folded(owner->license, filter_.query) ||
          contains_folded(owner->notes, filter_.query));
}

std::vector<const SampleMetadata*> Registry::filtered_samples() const {
  std::vector<const SampleMetadata*> result;
  for (const auto& item : samples_) {
    if (matches(item)) {
      result.push_back(&item);
    }
  }
  return result;
}

bool Registry::select(std::string_view id, bool additive) {
  const auto* item = find_sample(id);
  if (item == nullptr) {
    return false;
  }
  if (!additive) {
    selected_.clear();
  }
  selected_.insert(item->id);
  return true;
}

bool Registry::deselect(std::string_view id) {
  const auto* item = find_sample(id);
  if (item == nullptr) {
    return false;
  }
  selected_.erase(item->id);
  return true;
}

bool Registry::toggle(std::string_view id) {
  const auto* item = find_sample(id);
  if (item == nullptr) {
    return false;
  }
  const auto selected = selected_.find(item->id);
  if (selected == selected_.end()) {
    selected_.insert(item->id);
  } else {
    selected_.erase(selected);
  }
  return true;
}

void Registry::clear_selection() noexcept {
  selected_.clear();
}

bool Registry::select_visible(bool additive) {
  const auto visible = filtered_samples();
  std::vector<std::string> ids;
  ids.reserve(visible.size());
  for (const auto* item : visible) {
    ids.push_back(item->id);
  }
  if (!additive) {
    clear_selection();
  }
  return apply_batch(BatchAction::select, ids);
}

bool Registry::apply_batch(BatchAction action,
                           const std::vector<std::string>& ids,
                           std::string_view value) {
  switch (action) {
    case BatchAction::select:
    case BatchAction::deselect:
    case BatchAction::toggle:
    case BatchAction::assign_train:
    case BatchAction::assign_validation:
    case BatchAction::assign_test:
    case BatchAction::clear_split:
    case BatchAction::exclude:
    case BatchAction::include:
    case BatchAction::add_tag:
    case BatchAction::remove_tag:
    case BatchAction::set_label:
      break;
    default:
      return false;
  }

  if ((action == BatchAction::add_tag || action == BatchAction::remove_tag) &&
      value.empty()) {
    return false;
  }

  std::set<std::string> seen;
  std::vector<SampleMetadata*> targets;
  targets.reserve(ids.size());
  for (const auto& id : ids) {
    auto* item = find_sample_mutable(id);
    if (item == nullptr) {
      return false;
    }
    if (seen.insert(id).second) {
      targets.push_back(item);
    }
  }

  for (auto* item : targets) {
    switch (action) {
      case BatchAction::select:
        selected_.insert(item->id);
        break;
      case BatchAction::deselect:
        selected_.erase(item->id);
        break;
      case BatchAction::toggle: {
        const auto selected = selected_.find(item->id);
        if (selected == selected_.end()) {
          selected_.insert(item->id);
        } else {
          selected_.erase(selected);
        }
        break;
      }
      case BatchAction::assign_train:
        item->split = SampleSplit::train;
        break;
      case BatchAction::assign_validation:
        item->split = SampleSplit::validation;
        break;
      case BatchAction::assign_test:
        item->split = SampleSplit::test;
        break;
      case BatchAction::clear_split:
        item->split = SampleSplit::unspecified;
        break;
      case BatchAction::exclude:
        item->excluded_from_training = true;
        break;
      case BatchAction::include:
        item->excluded_from_training = false;
        break;
      case BatchAction::add_tag:
        if (std::find(item->tags.begin(), item->tags.end(), value) ==
            item->tags.end()) {
          item->tags.emplace_back(value);
        }
        break;
      case BatchAction::remove_tag:
        item->tags.erase(
            std::remove(item->tags.begin(), item->tags.end(), value),
            item->tags.end());
        break;
      case BatchAction::set_label:
        item->label.assign(value);
        break;
      default:
        return false;
    }
  }
  return true;
}

bool Registry::is_selected(std::string_view id) const noexcept {
  return selected_.find(std::string(id)) != selected_.end();
}

std::size_t Registry::selection_count() const noexcept {
  return selected_.size();
}

std::vector<std::string> Registry::selected_ids() const {
  return {selected_.begin(), selected_.end()};
}

bool Registry::apply_input(const InputEvent& event) {
  if (!valid_device(event.device)) {
    return false;
  }

  bool handled = false;
  switch (event.action) {
    case InputAction::activate:
      if (event.target_id.empty()) {
        return false;
      }
      handled = event.additive ? toggle(event.target_id)
                               : select(event.target_id);
      break;
    case InputAction::toggle:
      handled = !event.target_id.empty() && toggle(event.target_id);
      break;
    case InputAction::clear_selection:
      clear_selection();
      handled = true;
      break;
    case InputAction::select_visible:
      handled = select_visible(event.additive);
      break;
    case InputAction::focus:
      if (find_sample(event.target_id) == nullptr) {
        return false;
      }
      focused_id_ = event.target_id;
      handled = true;
      break;
    default:
      return false;
  }

  if (handled) {
    last_input_device_ = event.device;
  }
  return handled;
}

std::optional<InputDevice> Registry::last_input_device() const noexcept {
  return last_input_device_;
}

const std::string& Registry::focused_id() const noexcept {
  return focused_id_;
}

void Registry::set_accessibility(AccessibilitySettings settings) noexcept {
  accessibility_ = settings;
}

const AccessibilitySettings& Registry::accessibility() const noexcept {
  return accessibility_;
}

std::vector<AccessibleItem> Registry::accessibility_items() const {
  const auto visible = filtered_samples();
  std::vector<AccessibleItem> result;
  result.reserve(visible.size());

  for (std::size_t i = 0; i < visible.size(); ++i) {
    const auto& item = *visible[i];
    const auto* owner = find_dataset(item.dataset_id);
    AccessibleItem accessible;
    accessible.id = item.id;
    accessible.label = item.label.empty() ? item.id : item.label;
    if (accessibility_.include_dataset_in_label && owner != nullptr) {
      accessible.label += " (" + owner->name + ")";
    }
    accessible.description = "split: " + split_token(item.split);
    if (item.excluded_from_training) {
      accessible.description += "; excluded from training";
    }
    accessible.selected = is_selected(item.id);
    accessible.focused = item.id == focused_id_;
    accessible.disabled = item.excluded_from_training;
    accessible.position = i + 1U;
    accessible.set_size = visible.size();
    result.push_back(std::move(accessible));
  }
  return result;
}

Profile Registry::profile() const {
  Profile result;
  result.filter = filter_;
  result.selected_ids = selected_ids();
  result.focused_id = focused_id_;
  result.accessibility = accessibility_;
  return result;
}

bool Registry::set_profile(const Profile& value) {
  if ((!value.filter.dataset_id.empty() &&
       find_dataset(value.filter.dataset_id) == nullptr) ||
      (value.filter.split.has_value() &&
       !valid_split(*value.filter.split))) {
    return false;
  }

  std::set<std::string> next_selection;
  for (const auto& id : value.selected_ids) {
    if (find_sample(id) == nullptr) {
      return false;
    }
    next_selection.insert(id);
  }
  if (!value.focused_id.empty() && find_sample(value.focused_id) == nullptr) {
    return false;
  }

  filter_ = value.filter;
  selected_ = std::move(next_selection);
  focused_id_ = value.focused_id;
  accessibility_ = value.accessibility;
  return true;
}

std::string encode_profile(const Profile& profile) {
  std::string encoded{"LDP1"};
  append_field(encoded, profile.filter.query);
  append_field(encoded, profile.filter.dataset_id);
  append_field(encoded, profile.filter.tag);

  const std::string split =
      profile.filter.split.has_value()
          ? split_token(*profile.filter.split)
          : std::string{};
  append_field(encoded, split);
  append_field(encoded, profile.filter.include_excluded ? "1" : "0");
  append_field(encoded, profile.filter.selected_only ? "1" : "0");

  std::vector<std::string> ids = profile.selected_ids;
  std::sort(ids.begin(), ids.end());
  ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
  append_field(encoded, std::to_string(ids.size()));
  for (const auto& id : ids) {
    append_field(encoded, id);
  }

  append_field(encoded, profile.focused_id);
  append_field(encoded, profile.accessibility.announce_selection ? "1" : "0");
  append_field(encoded,
               profile.accessibility.announce_filter_results ? "1" : "0");
  append_field(encoded,
               profile.accessibility.include_dataset_in_label ? "1" : "0");
  return encoded;
}

std::optional<Profile> decode_profile(std::string_view encoded) {
  if (encoded.substr(0, 4) != "LDP1") {
    return std::nullopt;
  }

  std::size_t cursor = 4;
  std::string query;
  std::string dataset_id;
  std::string tag;
  std::string split_text;
  std::string include_excluded_text;
  std::string selected_only_text;
  std::string count_text;

  if (!read_field(encoded, cursor, query) ||
      !read_field(encoded, cursor, dataset_id) ||
      !read_field(encoded, cursor, tag) ||
      !read_field(encoded, cursor, split_text) ||
      !read_field(encoded, cursor, include_excluded_text) ||
      !read_field(encoded, cursor, selected_only_text) ||
      !read_field(encoded, cursor, count_text)) {
    return std::nullopt;
  }

  Profile result;
  result.filter.query = std::move(query);
  result.filter.dataset_id = std::move(dataset_id);
  result.filter.tag = std::move(tag);
  if (!split_text.empty()) {
    SampleSplit split{};
    if (!parse_split(split_text, split)) {
      return std::nullopt;
    }
    result.filter.split = split;
  }

  if (!parse_bool(include_excluded_text,
                  result.filter.include_excluded) ||
      !parse_bool(selected_only_text, result.filter.selected_only)) {
    return std::nullopt;
  }

  std::size_t count = 0;
  if (!parse_size(count_text, count) ||
      count > (encoded.size() - cursor) / 2U) {
    return std::nullopt;
  }

  std::set<std::string> unique_ids;
  result.selected_ids.reserve(count);
  for (std::size_t i = 0; i < count; ++i) {
    std::string id;
    if (!read_field(encoded, cursor, id) || id.empty() ||
        !unique_ids.insert(id).second) {
      return std::nullopt;
    }
    result.selected_ids.push_back(std::move(id));
  }

  std::string focus;
  std::string announce_selection;
  std::string announce_results;
  std::string include_dataset;
  if (!read_field(encoded, cursor, focus) ||
      !read_field(encoded, cursor, announce_selection) ||
      !read_field(encoded, cursor, announce_results) ||
      !read_field(encoded, cursor, include_dataset) ||
      cursor != encoded.size()) {
    return std::nullopt;
  }
  result.focused_id = std::move(focus);
  if (!parse_bool(announce_selection,
                  result.accessibility.announce_selection) ||
      !parse_bool(announce_results,
                  result.accessibility.announce_filter_results) ||
      !parse_bool(include_dataset,
                  result.accessibility.include_dataset_in_label)) {
    return std::nullopt;
  }
  return result;
}

}  // namespace lumen::datainter

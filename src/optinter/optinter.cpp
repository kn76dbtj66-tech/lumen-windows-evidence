#include "lumen/optinter/optinter.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <limits>
#include <system_error>
#include <utility>

namespace lumen::optinter {
namespace {

void set_error(std::string* output, std::string message) {
  if (output != nullptr) {
    *output = std::move(message);
  }
}

std::string lower_ascii(std::string_view value) {
  std::string result(value);
  for (char& ch : result) {
    if (ch >= 'A' && ch <= 'Z') {
      ch = static_cast<char>(ch - 'A' + 'a');
    }
  }
  return result;
}

bool contains(std::string_view value, std::string_view query) {
  return value.find(query) != std::string_view::npos;
}

bool parse_number(std::string_view text, double& value) {
  if (text.empty()) {
    return false;
  }
  const auto result =
      std::from_chars(text.data(), text.data() + text.size(), value,
                      std::chars_format::general);
  return result.ec == std::errc{} &&
         result.ptr == text.data() + text.size() && std::isfinite(value);
}

bool format_number(double value, std::string& output) {
  std::array<char, 64> buffer{};
  const auto result = std::to_chars(
      buffer.data(), buffer.data() + buffer.size(), value,
      std::chars_format::general, std::numeric_limits<double>::max_digits10);
  if (result.ec != std::errc{}) {
    return false;
  }
  output.assign(buffer.data(), result.ptr);
  return true;
}

bool safe_gobo_char(unsigned char ch) {
  return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') ||
         (ch >= '0' && ch <= '9') || ch == '_' || ch == '-' || ch == '.';
}

std::string encode_gobo(std::string_view value) {
  static constexpr char hex[] = "0123456789ABCDEF";
  std::string result;
  for (const unsigned char ch : value) {
    if (safe_gobo_char(ch)) {
      result.push_back(static_cast<char>(ch));
    } else {
      result.push_back('%');
      result.push_back(hex[ch >> 4U]);
      result.push_back(hex[ch & 0x0FU]);
    }
  }
  return result;
}

int hex_value(char ch) {
  if (ch >= '0' && ch <= '9') {
    return ch - '0';
  }
  if (ch >= 'A' && ch <= 'F') {
    return ch - 'A' + 10;
  }
  if (ch >= 'a' && ch <= 'f') {
    return ch - 'a' + 10;
  }
  return -1;
}

bool decode_gobo(std::string_view value, std::string& output) {
  std::string decoded;
  for (std::size_t i = 0; i < value.size(); ++i) {
    if (value[i] != '%') {
      decoded.push_back(value[i]);
      continue;
    }
    if (i + 2 >= value.size()) {
      return false;
    }
    const int high = hex_value(value[i + 1]);
    const int low = hex_value(value[i + 2]);
    if (high < 0 || low < 0) {
      return false;
    }
    decoded.push_back(static_cast<char>((high << 4) | low));
    i += 2;
  }
  output = std::move(decoded);
  return true;
}

bool value_after(std::string_view field, std::string_view key,
                 std::string_view& value) {
  if (!field.starts_with(key)) {
    return false;
  }
  value = field.substr(key.size());
  return true;
}

bool apply_to_profile(BeamProfile& profile, const Interaction& interaction,
                      const InteractionRequest& request) {
  switch (interaction.kind) {
    case InteractionKind::SetIntensity:
      profile.intensity = request.number;
      break;
    case InteractionKind::AddIntensity:
      profile.intensity += request.number;
      break;
    case InteractionKind::SetFocus:
      profile.focus = request.number;
      break;
    case InteractionKind::SetDivergence:
      profile.divergence_mrad = request.number;
      break;
    case InteractionKind::SetShutter:
      profile.shutter_open = request.flag;
      break;
    case InteractionKind::ToggleShutter:
      profile.shutter_open = !profile.shutter_open;
      break;
    case InteractionKind::SetGobo:
      profile.gobo = request.text;
      break;
  }
  return valid_profile(profile);
}

}  // namespace

bool InteractionRegistry::add(Interaction interaction, std::string* error) {
  if (interaction.key.empty() || interaction.label.empty()) {
    set_error(error, "interaction key and label are required");
    return false;
  }
  if (entries_.find(interaction.key) != entries_.end()) {
    set_error(error, "interaction key already exists");
    return false;
  }
  entries_.emplace(interaction.key, std::move(interaction));
  if (error != nullptr) {
    error->clear();
  }
  return true;
}

const Interaction* InteractionRegistry::find(std::string_view key) const noexcept {
  const auto found = entries_.find(key);
  return found == entries_.end() ? nullptr : &found->second;
}

std::vector<Interaction> InteractionRegistry::all() const {
  std::vector<Interaction> result;
  result.reserve(entries_.size());
  for (const auto& [key, interaction] : entries_) {
    static_cast<void>(key);
    result.push_back(interaction);
  }
  return result;
}

bool valid_profile(const BeamProfile& profile) noexcept {
  return std::isfinite(profile.wavelength_nm) &&
         profile.wavelength_nm >= 380.0 && profile.wavelength_nm <= 780.0 &&
         std::isfinite(profile.divergence_mrad) &&
         profile.divergence_mrad >= 0.01 &&
         profile.divergence_mrad <= 50.0 &&
         std::isfinite(profile.intensity) && profile.intensity >= 0.0 &&
         profile.intensity <= 1.0 && std::isfinite(profile.focus) &&
         profile.focus >= 0.0 && profile.focus <= 1.0 &&
         profile.gobo.size() <= 64;
}

bool ProfileCodec::encode(const BeamProfile& profile, std::string& output,
                          std::string* error) {
  if (!valid_profile(profile)) {
    set_error(error, "profile is outside supported ranges");
    return false;
  }
  std::string wavelength;
  std::string divergence;
  std::string intensity;
  std::string focus;
  if (!format_number(profile.wavelength_nm, wavelength) ||
      !format_number(profile.divergence_mrad, divergence) ||
      !format_number(profile.intensity, intensity) ||
      !format_number(profile.focus, focus)) {
    set_error(error, "number formatting failed");
    return false;
  }
  output = "v1|wavelength_nm=" + wavelength +
           "|divergence_mrad=" + divergence + "|intensity=" + intensity +
           "|focus=" + focus +
           "|shutter_open=" + (profile.shutter_open ? "1" : "0") +
           "|gobo=" + encode_gobo(profile.gobo);
  if (error != nullptr) {
    error->clear();
  }
  return true;
}

bool ProfileCodec::decode(std::string_view input, BeamProfile& output,
                          std::string* error) {
  std::array<std::string_view, 7> fields{};
  std::size_t start = 0;
  for (std::size_t i = 0; i < fields.size(); ++i) {
    const std::size_t end = input.find('|', start);
    if (i + 1 < fields.size()) {
      if (end == std::string_view::npos) {
        set_error(error, "profile field count is invalid");
        return false;
      }
      fields[i] = input.substr(start, end - start);
      start = end + 1;
    } else {
      if (end != std::string_view::npos) {
        set_error(error, "profile field count is invalid");
        return false;
      }
      fields[i] = input.substr(start);
    }
  }
  if (fields[0] != "v1") {
    set_error(error, "unsupported profile version");
    return false;
  }

  std::string_view wavelength_text;
  std::string_view divergence_text;
  std::string_view intensity_text;
  std::string_view focus_text;
  std::string_view shutter_text;
  std::string_view gobo_text;
  if (!value_after(fields[1], "wavelength_nm=", wavelength_text) ||
      !value_after(fields[2], "divergence_mrad=", divergence_text) ||
      !value_after(fields[3], "intensity=", intensity_text) ||
      !value_after(fields[4], "focus=", focus_text) ||
      !value_after(fields[5], "shutter_open=", shutter_text) ||
      !value_after(fields[6], "gobo=", gobo_text)) {
    set_error(error, "profile fields are missing or out of order");
    return false;
  }

  BeamProfile candidate;
  if (!parse_number(wavelength_text, candidate.wavelength_nm) ||
      !parse_number(divergence_text, candidate.divergence_mrad) ||
      !parse_number(intensity_text, candidate.intensity) ||
      !parse_number(focus_text, candidate.focus) ||
      (shutter_text != "0" && shutter_text != "1") ||
      !decode_gobo(gobo_text, candidate.gobo)) {
    set_error(error, "profile field value is invalid");
    return false;
  }
  candidate.shutter_open = shutter_text == "1";
  if (!valid_profile(candidate)) {
    set_error(error, "profile is outside supported ranges");
    return false;
  }
  output = std::move(candidate);
  if (error != nullptr) {
    error->clear();
  }
  return true;
}

BeamEngine::BeamEngine() {
  const std::array<Interaction, 7> builtins{{
      {"intensity.set", "Set intensity", "Set beam intensity from 0 to 1.",
       InteractionKind::SetIntensity},
      {"intensity.add", "Adjust intensity",
       "Add a value to beam intensity; result must remain from 0 to 1.",
       InteractionKind::AddIntensity},
      {"focus.set", "Set focus", "Set focus from 0 to 1.",
       InteractionKind::SetFocus},
      {"divergence.set", "Set divergence",
       "Set divergence in milliradians from 0.01 to 50.",
       InteractionKind::SetDivergence},
      {"shutter.set", "Set shutter", "Open or close the virtual shutter.",
       InteractionKind::SetShutter},
      {"shutter.toggle", "Toggle shutter", "Toggle the virtual shutter.",
       InteractionKind::ToggleShutter},
      {"gobo.set", "Set gobo", "Set the profile gobo name.",
       InteractionKind::SetGobo},
  }};
  for (const Interaction& interaction : builtins) {
    interactions_.add(interaction);
  }
}

bool BeamEngine::register_interaction(Interaction interaction,
                                      std::string* error) {
  return interactions_.add(std::move(interaction), error);
}

const InteractionRegistry& BeamEngine::interactions() const noexcept {
  return interactions_;
}

bool BeamEngine::add_beam(Beam beam, std::string* error) {
  if (beam.id.empty() || beam.id.size() > 128 || beam.name.size() > 256 ||
      !valid_profile(beam.profile)) {
    set_error(error, "beam identity or profile is invalid");
    return false;
  }
  if (beams_.size() >= kPerfBudget.max_beams) {
    set_error(error, "beam capacity reached");
    return false;
  }
  if (beams_.find(beam.id) != beams_.end()) {
    set_error(error, "beam id already exists");
    return false;
  }
  std::string key = beam.id;
  beams_.emplace(std::move(key), std::move(beam));
  clear_history();
  if (error != nullptr) {
    error->clear();
  }
  return true;
}

bool BeamEngine::remove_beam(std::string_view id) {
  const auto found = beams_.find(id);
  if (found == beams_.end()) {
    return false;
  }
  selected_.erase(found->first);
  beams_.erase(found);
  clear_history();
  return true;
}

const Beam* BeamEngine::find_beam(std::string_view id) const noexcept {
  const auto found = beams_.find(id);
  return found == beams_.end() ? nullptr : &found->second;
}

std::vector<Beam> BeamEngine::all_beams() const {
  std::vector<Beam> result;
  result.reserve(beams_.size());
  for (const auto& [id, beam] : beams_) {
    static_cast<void>(id);
    result.push_back(beam);
  }
  return result;
}

bool BeamEngine::set_selection(const std::vector<std::string>& ids,
                               std::string* error) {
  std::set<std::string, std::less<>> candidate;
  for (const std::string& id : ids) {
    if (beams_.find(id) == beams_.end()) {
      set_error(error, "selection contains an unknown beam");
      return false;
    }
    candidate.insert(id);
  }
  if (candidate.size() > kPerfBudget.max_batch_targets) {
    set_error(error, "selection capacity reached");
    return false;
  }
  selected_ = std::move(candidate);
  if (error != nullptr) {
    error->clear();
  }
  return true;
}

void BeamEngine::select_all() {
  selected_.clear();
  for (const auto& [id, beam] : beams_) {
    static_cast<void>(beam);
    selected_.insert(id);
  }
}

void BeamEngine::clear_selection() noexcept {
  selected_.clear();
}

std::vector<std::string> BeamEngine::selected_ids() const {
  return {selected_.begin(), selected_.end()};
}

BatchPreview BeamEngine::preview_batch(
    const std::vector<std::string>& targets,
    const InteractionRequest& request) const {
  BatchPreview preview;
  const Interaction* interaction = interactions_.find(request.key);
  if (interaction == nullptr) {
    preview.error = "unknown interaction";
    return preview;
  }
  std::set<std::string, std::less<>> unique_targets(targets.begin(),
                                                    targets.end());
  if (unique_targets.empty()) {
    preview.error = "batch has no targets";
    return preview;
  }
  if (unique_targets.size() > kPerfBudget.max_batch_targets) {
    preview.error = "batch capacity reached";
    return preview;
  }

  for (const std::string& id : unique_targets) {
    const Beam* beam = find_beam(id);
    if (beam == nullptr) {
      preview.before.clear();
      preview.after.clear();
      preview.error = "batch contains an unknown beam";
      return preview;
    }
    Beam updated = *beam;
    if (!apply_to_profile(updated.profile, *interaction, request)) {
      preview.before.clear();
      preview.after.clear();
      preview.error = "operation would create an invalid profile";
      return preview;
    }
    preview.before.push_back(*beam);
    preview.after.push_back(std::move(updated));
  }
  preview.ok = true;
  return preview;
}

BatchResult BeamEngine::apply_batch(
    const std::vector<std::string>& targets,
    const InteractionRequest& request) {
  BatchPreview preview = preview_batch(targets, request);
  if (!preview.ok) {
    return {false, 0, std::move(preview.error)};
  }

  HistoryEntry entry;
  entry.before.reserve(preview.before.size());
  entry.after.reserve(preview.after.size());
  for (std::size_t i = 0; i < preview.before.size(); ++i) {
    entry.before.emplace_back(preview.before[i].id, preview.before[i].profile);
    entry.after.emplace_back(preview.after[i].id, preview.after[i].profile);
  }
  for (const Beam& beam : preview.after) {
    beams_.find(beam.id)->second.profile = beam.profile;
  }
  const std::size_t affected = preview.after.size();
  undo_.push_back(std::move(entry));
  redo_.clear();
  return {true, affected, {}};
}

BatchResult BeamEngine::apply_selected(const InteractionRequest& request) {
  return apply_batch(selected_ids(), request);
}

bool BeamEngine::undo() {
  if (undo_.empty()) {
    return false;
  }
  for (const auto& [id, profile] : undo_.back().before) {
    static_cast<void>(profile);
    if (beams_.find(id) == beams_.end()) {
      return false;
    }
  }
  HistoryEntry entry = std::move(undo_.back());
  undo_.pop_back();
  for (const auto& [id, profile] : entry.before) {
    beams_.find(id)->second.profile = profile;
  }
  redo_.push_back(std::move(entry));
  return true;
}

bool BeamEngine::redo() {
  if (redo_.empty()) {
    return false;
  }
  for (const auto& [id, profile] : redo_.back().after) {
    static_cast<void>(profile);
    if (beams_.find(id) == beams_.end()) {
      return false;
    }
  }
  HistoryEntry entry = std::move(redo_.back());
  redo_.pop_back();
  for (const auto& [id, profile] : entry.after) {
    beams_.find(id)->second.profile = profile;
  }
  undo_.push_back(std::move(entry));
  return true;
}

std::vector<std::string> BeamEngine::search(const BeamFilter& filter) const {
  if ((filter.min_wavelength_nm &&
       !std::isfinite(*filter.min_wavelength_nm)) ||
      (filter.max_wavelength_nm &&
       !std::isfinite(*filter.max_wavelength_nm)) ||
      (filter.min_wavelength_nm && filter.max_wavelength_nm &&
       *filter.min_wavelength_nm > *filter.max_wavelength_nm)) {
    return {};
  }
  const std::string query = lower_ascii(filter.query);
  std::vector<std::string> result;
  for (const auto& [id, beam] : beams_) {
    const BeamProfile& profile = beam.profile;
    if (filter.min_wavelength_nm &&
        profile.wavelength_nm < *filter.min_wavelength_nm) {
      continue;
    }
    if (filter.max_wavelength_nm &&
        profile.wavelength_nm > *filter.max_wavelength_nm) {
      continue;
    }
    if (filter.shutter_open &&
        profile.shutter_open != *filter.shutter_open) {
      continue;
    }
    if (filter.selected && selected_.contains(id) != *filter.selected) {
      continue;
    }
    if (filter.gobo && profile.gobo != *filter.gobo) {
      continue;
    }
    if (!query.empty() &&
        !contains(lower_ascii(id), query) &&
        !contains(lower_ascii(beam.name), query) &&
        !contains(lower_ascii(profile.gobo), query)) {
      continue;
    }
    result.push_back(id);
  }
  return result;
}

std::vector<BeamRenderModel> BeamEngine::render_model(
    double distance_m) const {
  std::vector<BeamRenderModel> result;
  if (!std::isfinite(distance_m) || distance_m < 0.0 ||
      distance_m > 10000.0) {
    return result;
  }
  result.reserve(beams_.size());
  for (const auto& [id, beam] : beams_) {
    const BeamProfile& profile = beam.profile;
    result.push_back(
        {id, distance_m * profile.divergence_mrad / 1000.0,
         profile.shutter_open ? profile.intensity : 0.0, 1.0 - profile.focus,
         profile.wavelength_nm});
  }
  return result;
}

std::optional<AccessibilityInfo> BeamEngine::accessibility(
    std::string_view id) const {
  const Beam* beam = find_beam(id);
  if (beam == nullptr) {
    return std::nullopt;
  }
  AccessibilityInfo info;
  info.label = beam->name.empty() ? beam->id : beam->name;
  info.description = "Beam " + beam->id + ", wavelength " +
                     std::to_string(beam->profile.wavelength_nm) +
                     " nm, intensity " +
                     std::to_string(beam->profile.intensity) +
                     (beam->profile.shutter_open ? ", shutter open"
                                                 : ", shutter closed");
  info.selected = selected_.contains(beam->id);
  info.actions.push_back({"selection.toggle", "Toggle batch selection"});
  info.actions.push_back({"shutter.toggle", "Toggle virtual shutter"});
  return info;
}

bool BeamEngine::invoke_accessible_action(std::string_view id,
                                          std::string_view action_key) {
  const Beam* beam = find_beam(id);
  if (beam == nullptr) {
    return false;
  }
  if (action_key == "selection.toggle") {
    if (selected_.contains(id)) {
      selected_.erase(std::string(id));
    } else {
      if (selected_.size() >= kPerfBudget.max_batch_targets) {
        return false;
      }
      selected_.insert(std::string(id));
    }
    return true;
  }
  if (action_key == "shutter.toggle") {
    return apply_batch({std::string(id)}, {"shutter.toggle", 0.0, false, {}})
        .ok;
  }
  return false;
}

bool BeamEngine::read_for_ai(const std::vector<std::string>& ids,
                             std::vector<Beam>& output,
                             std::string* error) const {
  std::vector<Beam> candidate;
  if (ids.empty()) {
    candidate = all_beams();
  } else {
    std::set<std::string, std::less<>> unique_ids(ids.begin(), ids.end());
    if (unique_ids.size() > kPerfBudget.max_batch_targets) {
      set_error(error, "AI read capacity reached");
      return false;
    }
    for (const std::string& id : unique_ids) {
      const Beam* beam = find_beam(id);
      if (beam == nullptr) {
        set_error(error, "AI read contains an unknown beam");
        return false;
      }
      candidate.push_back(*beam);
    }
  }
  output = std::move(candidate);
  if (error != nullptr) {
    error->clear();
  }
  return true;
}

std::optional<AiIntent> BeamEngine::suggest_balanced_intensity(
    std::string intent_id, const std::vector<std::string>& targets,
    std::string rationale, std::string* error) const {
  if (intent_id.empty()) {
    set_error(error, "intent id is required");
    return std::nullopt;
  }
  std::set<std::string, std::less<>> unique_targets(targets.begin(),
                                                    targets.end());
  if (unique_targets.empty() ||
      unique_targets.size() > kPerfBudget.max_batch_targets) {
    set_error(error, "suggestion target count is invalid");
    return std::nullopt;
  }
  double sum = 0.0;
  for (const std::string& id : unique_targets) {
    const Beam* beam = find_beam(id);
    if (beam == nullptr) {
      set_error(error, "suggestion contains an unknown beam");
      return std::nullopt;
    }
    sum += beam->profile.intensity;
  }
  AiIntent intent;
  intent.id = std::move(intent_id);
  intent.targets.assign(unique_targets.begin(), unique_targets.end());
  intent.request = {"intensity.set",
                    sum / static_cast<double>(unique_targets.size()), false,
                    {}};
  intent.confidence = 1.0;
  intent.rationale = std::move(rationale);
  if (error != nullptr) {
    error->clear();
  }
  return intent;
}

bool BeamEngine::valid_ai_intent(const AiIntent& intent,
                                 std::string& error) const {
  if (intent.id.empty()) {
    error = "intent id is required";
    return false;
  }
  if (!std::isfinite(intent.confidence) || intent.confidence < 0.0 ||
      intent.confidence > 1.0) {
    error = "intent confidence must be from 0 to 1";
    return false;
  }
  if (explainability(intent.id) != nullptr) {
    error = "intent id already exists";
    return false;
  }
  return true;
}

AiPreview BeamEngine::preview_ai_intent(const AiIntent& intent) const {
  AiPreview result;
  if (!valid_ai_intent(intent, result.error)) {
    return result;
  }
  BatchPreview preview = preview_batch(intent.targets, intent.request);
  if (!preview.ok) {
    result.error = std::move(preview.error);
    return result;
  }
  result.ok = true;
  result.explanation = intent.rationale;
  result.before = std::move(preview.before);
  result.after = std::move(preview.after);
  return result;
}

BatchResult BeamEngine::apply_ai_intent(const AiIntent& intent) {
  AiPreview preview = preview_ai_intent(intent);
  if (!preview.ok) {
    return {false, 0, std::move(preview.error)};
  }
  BatchResult result = apply_batch(intent.targets, intent.request);
  if (!result.ok) {
    return result;
  }
  explainability_.push_back({intent, true, false, {}});
  return result;
}

bool BeamEngine::teach_ai_intent(std::string_view intent_id,
                                 std::string feedback) {
  for (ExplainabilityRecord& record : explainability_) {
    if (record.intent.id == intent_id) {
      record.feedback = std::move(feedback);
      record.taught = true;
      return true;
    }
  }
  return false;
}

const ExplainabilityRecord* BeamEngine::explainability(
    std::string_view intent_id) const noexcept {
  for (const ExplainabilityRecord& record : explainability_) {
    if (record.intent.id == intent_id) {
      return &record;
    }
  }
  return nullptr;
}

const std::vector<ExplainabilityRecord>& BeamEngine::explainability_log()
    const noexcept {
  return explainability_;
}

void BeamEngine::clear_history() noexcept {
  undo_.clear();
  redo_.clear();
}

}  // namespace lumen::optinter

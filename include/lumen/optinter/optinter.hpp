#pragma once

#include <array>
#include <cstddef>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::optinter {

struct PerfBudget {
  std::size_t max_beams;
  std::size_t max_batch_targets;
};

inline constexpr PerfBudget kPerfBudget{4096, 4096};

enum class InteractionKind {
  SetIntensity,
  AddIntensity,
  SetFocus,
  SetDivergence,
  SetShutter,
  ToggleShutter,
  SetGobo
};

struct Interaction {
  std::string key;
  std::string label;
  std::string accessible_hint;
  InteractionKind kind;
};

class InteractionRegistry {
 public:
  bool add(Interaction interaction, std::string* error = nullptr);
  const Interaction* find(std::string_view key) const noexcept;
  std::vector<Interaction> all() const;

 private:
  std::map<std::string, Interaction, std::less<>> entries_;
};

struct BeamProfile {
  double wavelength_nm = 560.0;
  double divergence_mrad = 2.0;
  double intensity = 1.0;
  double focus = 0.5;
  bool shutter_open = false;
  std::string gobo;
};

bool valid_profile(const BeamProfile& profile) noexcept;

class ProfileCodec {
 public:
  static bool encode(const BeamProfile& profile, std::string& output,
                     std::string* error = nullptr);
  static bool decode(std::string_view input, BeamProfile& output,
                     std::string* error = nullptr);
};

struct Beam {
  std::string id;
  std::string name;
  BeamProfile profile;
};

struct BeamRenderModel {
  std::string id;
  double footprint_diameter_m = 0.0;
  double brightness = 0.0;
  double edge_softness = 0.0;
  double wavelength_nm = 0.0;
};

struct BeamFilter {
  std::string query;
  std::optional<double> min_wavelength_nm;
  std::optional<double> max_wavelength_nm;
  std::optional<bool> shutter_open;
  std::optional<bool> selected;
  std::optional<std::string> gobo;
};

struct InteractionRequest {
  std::string key;
  double number = 0.0;
  bool flag = false;
  std::string text;
};

struct BatchPreview {
  bool ok = false;
  std::string error;
  std::vector<Beam> before;
  std::vector<Beam> after;
};

struct BatchResult {
  bool ok = false;
  std::size_t affected = 0;
  std::string error;
};

struct AccessibleAction {
  std::string key;
  std::string label;
};

struct AccessibilityInfo {
  std::string label;
  std::string description;
  bool selected = false;
  std::vector<AccessibleAction> actions;
};

struct AiIntent {
  std::string id;
  std::vector<std::string> targets;
  InteractionRequest request;
  double confidence = 1.0;
  std::string rationale;
};

struct AiPreview {
  bool ok = false;
  std::string error;
  std::string explanation;
  std::vector<Beam> before;
  std::vector<Beam> after;
};

struct ExplainabilityRecord {
  AiIntent intent;
  bool applied = false;
  bool taught = false;
  std::string feedback;
};

class BeamEngine {
 public:
  BeamEngine();

  bool register_interaction(Interaction interaction,
                           std::string* error = nullptr);
  const InteractionRegistry& interactions() const noexcept;

  bool add_beam(Beam beam, std::string* error = nullptr);
  bool remove_beam(std::string_view id);
  const Beam* find_beam(std::string_view id) const noexcept;
  std::vector<Beam> all_beams() const;

  bool set_selection(const std::vector<std::string>& ids,
                     std::string* error = nullptr);
  void select_all();
  void clear_selection() noexcept;
  std::vector<std::string> selected_ids() const;

  BatchPreview preview_batch(const std::vector<std::string>& targets,
                             const InteractionRequest& request) const;
  BatchResult apply_batch(const std::vector<std::string>& targets,
                          const InteractionRequest& request);
  BatchResult apply_selected(const InteractionRequest& request);
  bool undo();
  bool redo();

  std::vector<std::string> search(const BeamFilter& filter) const;
  std::vector<BeamRenderModel> render_model(double distance_m) const;

  std::optional<AccessibilityInfo> accessibility(
      std::string_view id) const;
  bool invoke_accessible_action(std::string_view id,
                                std::string_view action_key);

  bool read_for_ai(const std::vector<std::string>& ids,
                   std::vector<Beam>& output,
                   std::string* error = nullptr) const;
  std::optional<AiIntent> suggest_balanced_intensity(
      std::string intent_id, const std::vector<std::string>& targets,
      std::string rationale, std::string* error = nullptr) const;
  AiPreview preview_ai_intent(const AiIntent& intent) const;
  BatchResult apply_ai_intent(const AiIntent& intent);
  bool teach_ai_intent(std::string_view intent_id, std::string feedback);
  const ExplainabilityRecord* explainability(
      std::string_view intent_id) const noexcept;
  const std::vector<ExplainabilityRecord>& explainability_log() const noexcept;

 private:
  struct HistoryEntry {
    std::vector<std::pair<std::string, BeamProfile>> before;
    std::vector<std::pair<std::string, BeamProfile>> after;
  };

  bool valid_ai_intent(const AiIntent& intent, std::string& error) const;
  void clear_history() noexcept;

  std::map<std::string, Beam, std::less<>> beams_;
  std::set<std::string, std::less<>> selected_;
  InteractionRegistry interactions_;
  std::vector<HistoryEntry> undo_;
  std::vector<HistoryEntry> redo_;
  std::vector<ExplainabilityRecord> explainability_;
};

}  // namespace lumen::optinter

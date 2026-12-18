#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::talkplan {

enum class Intent { unknown, director_request, how_to, find_feature, diagnose_problem };
enum class DegradeLevel { none, low, medium, high };
enum class SortField { id, name, intent, venue };

std::string_view intent_name(Intent intent) noexcept;
bool parse_intent(std::string_view text, Intent& intent) noexcept;
Intent extract_intent(std::string_view text);
std::string_view degrade_level_name(DegradeLevel level) noexcept;
bool parse_degrade_level(std::string_view text, DegradeLevel& level) noexcept;

struct Fixture {
    std::string id;
    std::string kind;
    std::vector<std::string> tags;
    bool operator==(const Fixture&) const = default;
};

struct SituationProfile {
    std::string venue;
    std::string event_type;
    std::string mood;
    std::vector<Fixture> fixtures;
    bool operator==(const SituationProfile&) const = default;
};

struct LocalModelBudget {
    int quantized_size_mb{0};
    int context_tokens{0};
    int latency_budget_ms{0};
    DegradeLevel degrade_level{DegradeLevel::none};
    bool operator==(const LocalModelBudget&) const = default;
};

struct ConversationSession {
    std::string id;
    std::string name;
    std::string user_explanation;
    std::vector<std::string> technician_questions;
    Intent intent{Intent::unknown};
    SituationProfile situation;
    LocalModelBudget budget;
    bool operator==(const ConversationSession&) const = default;
};

struct HandoffEvaluation {
    bool ready{false};
    std::vector<std::string> missing;
};

HandoffEvaluation evaluate_director_handoff(const ConversationSession& session);
void merge_fixture(Fixture& destination, const Fixture& incoming);
void merge_session(ConversationSession& destination, const ConversationSession& incoming);

struct TemplateCriteria {
    std::optional<Intent> intent{};
    std::optional<std::string> venue{};
    std::optional<std::string> event_type{};
    std::optional<int> minimum_fixtures{};
};

struct TemplateEvaluation {
    bool passed{false};
    // Unspecified template criteria are reported here.
    std::vector<std::string> missing;
    // A specified criterion that does not match is reported here.
    std::vector<std::string> failed;
};

struct SessionTemplate {
    std::string id;
    std::string name;
    ConversationSession defaults;
    TemplateCriteria criteria;
};

struct BudgetPreset {
    std::string id;
    std::string name;
    LocalModelBudget budget;
};

struct SearchOptions {
    std::string text;
    std::optional<Intent> intent{};
    std::optional<std::string> venue{};
    SortField sort{SortField::name};
    bool descending{false};
};

std::string encode_session(const ConversationSession& session);
bool decode_session(std::string_view encoded, ConversationSession& session,
                    std::string* error = nullptr);
std::string encode_sessions(const std::vector<ConversationSession>& sessions);

class Planner {
public:
    bool upsert_session(ConversationSession session);
    bool merge_into_session(const ConversationSession& session);
    bool erase_session(std::string_view id);
    std::optional<ConversationSession> find_session(std::string_view id) const;
    std::vector<ConversationSession> all_sessions() const;
    std::vector<ConversationSession> search(const SearchOptions& options = {}) const;

    bool upsert_template(SessionTemplate value);
    std::optional<SessionTemplate> find_template(std::string_view id) const;
    TemplateEvaluation evaluate_template(std::string_view session_id,
                                        std::string_view template_id) const;
    bool apply_template(std::string_view session_id, std::string_view template_id);

    bool upsert_preset(BudgetPreset value);
    std::optional<BudgetPreset> find_preset(std::string_view id) const;
    bool apply_preset(std::string_view session_id, std::string_view preset_id);

    std::string export_data() const;
    bool import_data(std::string_view data, bool merge_existing = true,
                     std::string* error = nullptr);

private:
    std::map<std::string, ConversationSession, std::less<>> sessions_;
    std::map<std::string, SessionTemplate, std::less<>> templates_;
    std::map<std::string, BudgetPreset, std::less<>> presets_;
};

}  // namespace lumen::talkplan

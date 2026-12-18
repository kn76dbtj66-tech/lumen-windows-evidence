#include "lumen/talkplan/talkplan.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <system_error>
#include <utility>

namespace lumen::talkplan {
namespace {

void set_error(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

std::string lower_ascii(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const unsigned char ch : text) {
        result.push_back(ch >= 'A' && ch <= 'Z'
                             ? static_cast<char>(ch - 'A' + 'a')
                             : static_cast<char>(ch));
    }
    return result;
}

bool equal_folded(std::string_view left, std::string_view right) {
    return lower_ascii(left) == lower_ascii(right);
}

std::vector<std::string_view> split_view(std::string_view text, char separator) {
    std::vector<std::string_view> parts;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t next = text.find(separator, start);
        if (next == std::string_view::npos) {
            parts.push_back(text.substr(start));
            break;
        }
        parts.push_back(text.substr(start, next - start));
        start = next + 1;
    }
    return parts;
}

bool is_safe(unsigned char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
           ch == '.' || ch == '~';
}

std::string encode_component(std::string_view value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char ch : value) {
        if (is_safe(ch)) {
            result.push_back(static_cast<char>(ch));
        } else {
            result.push_back('%');
            result.push_back(hex[ch >> 4]);
            result.push_back(hex[ch & 0x0F]);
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

bool decode_component(std::string_view value, std::string& result,
                      std::string* error) {
    result.clear();
    for (std::size_t index = 0; index < value.size(); ++index) {
        if (value[index] != '%') {
            result.push_back(value[index]);
            continue;
        }
        if (index + 2 >= value.size()) {
            set_error(error, "incomplete percent escape");
            return false;
        }
        const int high = hex_value(value[index + 1]);
        const int low = hex_value(value[index + 2]);
        if (high < 0 || low < 0) {
            set_error(error, "invalid percent escape");
            return false;
        }
        result.push_back(static_cast<char>((high << 4) | low));
        index += 2;
    }
    return true;
}

void canonicalize_tags(std::vector<std::string>& tags) {
    std::sort(tags.begin(), tags.end());
    tags.erase(std::unique(tags.begin(), tags.end()), tags.end());
}

void canonicalize_fixtures(std::vector<Fixture>& fixtures) {
    for (Fixture& fixture : fixtures) {
        canonicalize_tags(fixture.tags);
    }
    std::sort(fixtures.begin(), fixtures.end(),
              [](const Fixture& left, const Fixture& right) {
                  if (left.id != right.id) {
                      return left.id < right.id;
                  }
                  if (left.kind != right.kind) {
                      return left.kind < right.kind;
                  }
                  return left.tags < right.tags;
              });
}

std::string encode_fixture_list(const std::vector<Fixture>& fixtures) {
    std::vector<Fixture> canonical = fixtures;
    canonicalize_fixtures(canonical);
    std::string result;
    for (const Fixture& fixture : canonical) {
        if (!result.empty()) {
            result.push_back(';');
        }
        result += encode_component(fixture.id);
        result.push_back(',');
        result += encode_component(fixture.kind);
        result.push_back(',');
        for (std::size_t index = 0; index < fixture.tags.size(); ++index) {
            if (index != 0) {
                result.push_back(',');
            }
            result += encode_component(fixture.tags[index]);
        }
    }
    return result;
}

std::string encode_questions(const std::vector<std::string>& questions) {
    std::string result;
    for (std::size_t index = 0; index < questions.size(); ++index) {
        if (index != 0) {
            result.push_back(';');
        }
        result += encode_component(questions[index]);
    }
    return result;
}

bool decode_fixture_list(std::string_view value, std::vector<Fixture>& fixtures,
                         std::string* error) {
    fixtures.clear();
    if (value.empty()) {
        return true;
    }
    for (const std::string_view item : split_view(value, ';')) {
        const std::vector<std::string_view> fields = split_view(item, ',');
        if (fields.size() < 3) {
            set_error(error, "fixture record has too few fields");
            return false;
        }
        Fixture fixture;
        if (!decode_component(fields[0], fixture.id, error) ||
            !decode_component(fields[1], fixture.kind, error)) {
            return false;
        }
        for (std::size_t index = 2; index < fields.size(); ++index) {
            std::string tag;
            if (!decode_component(fields[index], tag, error)) {
                return false;
            }
            fixture.tags.push_back(std::move(tag));
        }
        canonicalize_tags(fixture.tags);
        fixtures.push_back(std::move(fixture));
    }
    canonicalize_fixtures(fixtures);
    return true;
}

bool decode_questions(std::string_view value, std::vector<std::string>& questions,
                      std::string* error) {
    questions.clear();
    if (value.empty()) {
        return true;
    }
    for (const std::string_view item : split_view(value, ';')) {
        std::string question;
        if (!decode_component(item, question, error)) {
            return false;
        }
        questions.push_back(std::move(question));
    }
    return true;
}

bool parse_nonnegative_int(std::string_view text, int& value,
                           std::string* error) {
    int parsed = 0;
    const char* const first = text.data();
    const char* const last = text.data() + text.size();
    const auto result = std::from_chars(first, last, parsed);
    if (result.ec != std::errc{} || result.ptr != last || parsed < 0) {
        set_error(error, "invalid nonnegative integer");
        return false;
    }
    value = parsed;
    return true;
}

std::string join_fields(const std::array<std::string, 14>& fields) {
    std::string result;
    for (std::size_t index = 0; index < fields.size(); ++index) {
        if (index != 0) {
            result.push_back('|');
        }
        result += fields[index];
    }
    return result;
}

bool contains_text(const ConversationSession& session, std::string_view query) {
    if (query.empty()) {
        return true;
    }
    const std::string folded_query = lower_ascii(query);
    const auto matches = [&folded_query](std::string_view value) {
        return lower_ascii(value).find(folded_query) != std::string::npos;
    };
    if (matches(session.id) || matches(session.name) ||
        matches(session.user_explanation) || matches(session.situation.venue) ||
        matches(session.situation.event_type) || matches(session.situation.mood)) {
        return true;
    }
    for (const std::string& question : session.technician_questions) {
        if (matches(question)) {
            return true;
        }
    }
    for (const Fixture& fixture : session.situation.fixtures) {
        if (matches(fixture.id) || matches(fixture.kind)) {
            return true;
        }
        for (const std::string& tag : fixture.tags) {
            if (matches(tag)) {
                return true;
            }
        }
    }
    return false;
}

std::string sort_value(const ConversationSession& session, SortField field) {
    switch (field) {
        case SortField::id:
            return session.id;
        case SortField::name:
            return session.name;
        case SortField::intent:
            return std::string(intent_name(session.intent));
        case SortField::venue:
            return session.situation.venue;
    }
    return session.name;
}

bool criterion_matches(std::string_view expected, std::string_view actual) {
    return equal_folded(expected, actual);
}

void append_unique(std::vector<std::string>& values, const std::string& value) {
    if (std::find(values.begin(), values.end(), value) == values.end()) {
        values.push_back(value);
    }
}

}  // namespace

std::string_view intent_name(Intent intent) noexcept {
    switch (intent) {
        case Intent::director_request:
            return "director_request";
        case Intent::how_to:
            return "how_to";
        case Intent::find_feature:
            return "find_feature";
        case Intent::diagnose_problem:
            return "diagnose_problem";
        case Intent::unknown:
            return "unknown";
    }
    return "unknown";
}

bool parse_intent(std::string_view text, Intent& intent) noexcept {
    if (text == "director_request") {
        intent = Intent::director_request;
    } else if (text == "how_to") {
        intent = Intent::how_to;
    } else if (text == "find_feature") {
        intent = Intent::find_feature;
    } else if (text == "diagnose_problem") {
        intent = Intent::diagnose_problem;
    } else if (text == "unknown") {
        intent = Intent::unknown;
    } else {
        return false;
    }
    return true;
}

Intent extract_intent(std::string_view text) {
    const std::string folded = lower_ascii(text);
    if (folded.find("director mode") != std::string::npos ||
        folded.find("program this") != std::string::npos ||
        folded.find("program the scene") != std::string::npos) {
        return Intent::director_request;
    }
    if (folded.find("diagnos") != std::string::npos ||
        folded.find("not working") != std::string::npos ||
        folded.find("broken") != std::string::npos ||
        folded.find("error") != std::string::npos) {
        return Intent::diagnose_problem;
    }
    if (folded.find("how to") != std::string::npos ||
        folded.find("how do i") != std::string::npos ||
        folded.find("steps to") != std::string::npos) {
        return Intent::how_to;
    }
    if (folded.find("find feature") != std::string::npos ||
        folded.find("where is") != std::string::npos ||
        folded.find("locate") != std::string::npos) {
        return Intent::find_feature;
    }
    return Intent::unknown;
}

std::string_view degrade_level_name(DegradeLevel level) noexcept {
    switch (level) {
        case DegradeLevel::none:
            return "none";
        case DegradeLevel::low:
            return "low";
        case DegradeLevel::medium:
            return "medium";
        case DegradeLevel::high:
            return "high";
    }
    return "none";
}

bool parse_degrade_level(std::string_view text, DegradeLevel& level) noexcept {
    if (text == "none") {
        level = DegradeLevel::none;
    } else if (text == "low") {
        level = DegradeLevel::low;
    } else if (text == "medium") {
        level = DegradeLevel::medium;
    } else if (text == "high") {
        level = DegradeLevel::high;
    } else {
        return false;
    }
    return true;
}

HandoffEvaluation evaluate_director_handoff(const ConversationSession& session) {
    HandoffEvaluation result;
    if (session.situation.venue.empty()) {
        result.missing.push_back("venue");
    }
    if (session.situation.event_type.empty()) {
        result.missing.push_back("event_type");
    }
    if (session.situation.fixtures.empty()) {
        result.missing.push_back("fixtures");
    }
    result.ready = result.missing.empty();
    return result;
}

void merge_fixture(Fixture& destination, const Fixture& incoming) {
    if (destination.id.empty()) {
        destination.id = incoming.id;
    }
    if (!incoming.kind.empty()) {
        destination.kind = incoming.kind;
    }
    for (const std::string& tag : incoming.tags) {
        append_unique(destination.tags, tag);
    }
    canonicalize_tags(destination.tags);
}

void merge_session(ConversationSession& destination,
                   const ConversationSession& incoming) {
    if (destination.id.empty()) {
        destination.id = incoming.id;
    }
    if (!incoming.name.empty()) {
        destination.name = incoming.name;
    }
    if (!incoming.user_explanation.empty()) {
        destination.user_explanation = incoming.user_explanation;
    }
    if (incoming.intent != Intent::unknown) {
        destination.intent = incoming.intent;
    }
    if (!incoming.situation.venue.empty()) {
        destination.situation.venue = incoming.situation.venue;
    }
    if (!incoming.situation.event_type.empty()) {
        destination.situation.event_type = incoming.situation.event_type;
    }
    if (!incoming.situation.mood.empty()) {
        destination.situation.mood = incoming.situation.mood;
    }
    if (incoming.budget.quantized_size_mb > 0) {
        destination.budget.quantized_size_mb = incoming.budget.quantized_size_mb;
    }
    if (incoming.budget.context_tokens > 0) {
        destination.budget.context_tokens = incoming.budget.context_tokens;
    }
    if (incoming.budget.latency_budget_ms > 0) {
        destination.budget.latency_budget_ms = incoming.budget.latency_budget_ms;
    }
    if (incoming.budget.degrade_level != DegradeLevel::none) {
        destination.budget.degrade_level = incoming.budget.degrade_level;
    }
    for (const std::string& question : incoming.technician_questions) {
        append_unique(destination.technician_questions, question);
    }
    for (const Fixture& incoming_fixture : incoming.situation.fixtures) {
        const auto existing = std::find_if(
            destination.situation.fixtures.begin(),
            destination.situation.fixtures.end(),
            [&incoming_fixture](const Fixture& fixture) {
                return fixture.id == incoming_fixture.id;
            });
        if (existing == destination.situation.fixtures.end()) {
            destination.situation.fixtures.push_back(incoming_fixture);
        } else {
            merge_fixture(*existing, incoming_fixture);
        }
    }
    canonicalize_fixtures(destination.situation.fixtures);
}

std::string encode_session(const ConversationSession& session) {
    std::array<std::string, 14> fields{
        "v1",
        encode_component(session.id),
        encode_component(session.name),
        encode_component(session.user_explanation),
        encode_component(intent_name(session.intent)),
        encode_component(session.situation.venue),
        encode_component(session.situation.event_type),
        encode_component(session.situation.mood),
        encode_fixture_list(session.situation.fixtures),
        encode_questions(session.technician_questions),
        std::to_string(session.budget.quantized_size_mb),
        std::to_string(session.budget.context_tokens),
        std::to_string(session.budget.latency_budget_ms),
        encode_component(degrade_level_name(session.budget.degrade_level))};
    return join_fields(fields);
}

bool decode_session(std::string_view encoded, ConversationSession& session,
                    std::string* error) {
    const std::vector<std::string_view> fields = split_view(encoded, '|');
    if (fields.size() != 14 || fields[0] != "v1") {
        set_error(error, "expected v1 record with 14 fields");
        return false;
    }

    ConversationSession decoded;
    if (!decode_component(fields[1], decoded.id, error) ||
        !decode_component(fields[2], decoded.name, error) ||
        !decode_component(fields[3], decoded.user_explanation, error)) {
        return false;
    }

    std::string intent_text;
    if (!decode_component(fields[4], intent_text, error) ||
        !parse_intent(intent_text, decoded.intent)) {
        set_error(error, "invalid intent");
        return false;
    }
    if (!decode_component(fields[5], decoded.situation.venue, error) ||
        !decode_component(fields[6], decoded.situation.event_type, error) ||
        !decode_component(fields[7], decoded.situation.mood, error)) {
        return false;
    }
    if (!decode_fixture_list(fields[8], decoded.situation.fixtures, error) ||
        !decode_questions(fields[9], decoded.technician_questions, error)) {
        return false;
    }

    std::array<std::string, 4> budget_fields;
    for (std::size_t index = 0; index < budget_fields.size(); ++index) {
        if (!decode_component(fields[index + 10], budget_fields[index], error)) {
            return false;
        }
    }
    if (!parse_nonnegative_int(budget_fields[0],
                               decoded.budget.quantized_size_mb, error) ||
        !parse_nonnegative_int(budget_fields[1],
                               decoded.budget.context_tokens, error) ||
        !parse_nonnegative_int(budget_fields[2],
                               decoded.budget.latency_budget_ms, error) ||
        !parse_degrade_level(budget_fields[3], decoded.budget.degrade_level)) {
        set_error(error, "invalid budget field");
        return false;
    }
    session = std::move(decoded);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

std::string encode_sessions(const std::vector<ConversationSession>& sessions) {
    std::vector<ConversationSession> ordered = sessions;
    std::sort(ordered.begin(), ordered.end(),
              [](const ConversationSession& left,
                 const ConversationSession& right) {
                  if (left.id != right.id) {
                      return left.id < right.id;
                  }
                  return encode_session(left) < encode_session(right);
              });
    std::string result;
    for (const ConversationSession& session : ordered) {
        if (!result.empty()) {
            result.push_back('\n');
        }
        result += encode_session(session);
    }
    return result;
}

bool Planner::upsert_session(ConversationSession session) {
    if (session.id.empty()) {
        return false;
    }
    std::string id = session.id;
    sessions_.insert_or_assign(std::move(id), std::move(session));
    return true;
}

bool Planner::merge_into_session(const ConversationSession& session) {
    if (session.id.empty()) {
        return false;
    }
    const auto found = sessions_.find(session.id);
    if (found == sessions_.end()) {
        return upsert_session(session);
    }
    merge_session(found->second, session);
    return true;
}

bool Planner::erase_session(std::string_view id) {
    return sessions_.erase(std::string(id)) != 0;
}

std::optional<ConversationSession> Planner::find_session(std::string_view id) const {
    const auto found = sessions_.find(id);
    if (found == sessions_.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::vector<ConversationSession> Planner::all_sessions() const {
    std::vector<ConversationSession> result;
    result.reserve(sessions_.size());
    for (const auto& [id, session] : sessions_) {
        (void)id;
        result.push_back(session);
    }
    return result;
}

std::vector<ConversationSession> Planner::search(const SearchOptions& options) const {
    std::vector<ConversationSession> result;
    for (const auto& [id, session] : sessions_) {
        (void)id;
        if (options.intent.has_value() && session.intent != *options.intent) {
            continue;
        }
        if (options.venue.has_value() &&
            !equal_folded(session.situation.venue, *options.venue)) {
            continue;
        }
        if (!contains_text(session, options.text)) {
            continue;
        }
        result.push_back(session);
    }

    std::sort(result.begin(), result.end(),
              [&options](const ConversationSession& left,
                         const ConversationSession& right) {
                  const std::string left_value =
                      lower_ascii(sort_value(left, options.sort));
                  const std::string right_value =
                      lower_ascii(sort_value(right, options.sort));
                  if (left_value != right_value) {
                      return options.descending ? left_value > right_value
                                                : left_value < right_value;
                  }
                  return left.id < right.id;
              });
    return result;
}

bool Planner::upsert_template(SessionTemplate value) {
    if (value.id.empty()) {
        return false;
    }
    std::string id = value.id;
    templates_.insert_or_assign(std::move(id), std::move(value));
    return true;
}

std::optional<SessionTemplate> Planner::find_template(std::string_view id) const {
    const auto found = templates_.find(id);
    if (found == templates_.end()) {
        return std::nullopt;
    }
    return found->second;
}

TemplateEvaluation Planner::evaluate_template(std::string_view session_id,
                                               std::string_view template_id) const {
    const auto session = find_session(session_id);
    const auto value = find_template(template_id);
    if (!session.has_value() || !value.has_value()) {
        TemplateEvaluation result;
        result.failed.push_back(!session.has_value() ? "session" : "template");
        return result;
    }

    TemplateEvaluation result;
    const TemplateCriteria& criteria = value->criteria;
    if (criteria.intent.has_value()) {
        if (session->intent != *criteria.intent) {
            result.failed.push_back("intent");
        }
    } else {
        result.missing.push_back("intent");
    }
    if (criteria.venue.has_value()) {
        if (!criterion_matches(*criteria.venue, session->situation.venue)) {
            result.failed.push_back("venue");
        }
    } else {
        result.missing.push_back("venue");
    }
    if (criteria.event_type.has_value()) {
        if (!criterion_matches(*criteria.event_type,
                               session->situation.event_type)) {
            result.failed.push_back("event_type");
        }
    } else {
        result.missing.push_back("event_type");
    }
    if (criteria.minimum_fixtures.has_value()) {
        const int minimum = *criteria.minimum_fixtures;
        if (minimum < 0 ||
            session->situation.fixtures.size() <
                static_cast<std::size_t>(minimum)) {
            result.failed.push_back("minimum_fixtures");
        }
    } else {
        result.missing.push_back("minimum_fixtures");
    }
    result.passed = result.failed.empty();
    return result;
}

bool Planner::apply_template(std::string_view session_id,
                             std::string_view template_id) {
    const TemplateEvaluation evaluation =
        evaluate_template(session_id, template_id);
    if (!evaluation.passed) {
        return false;
    }
    auto session = find_session(session_id);
    const auto value = find_template(template_id);
    if (!session.has_value() || !value.has_value()) {
        return false;
    }
    ConversationSession defaults = value->defaults;
    defaults.id = session->id;
    merge_session(*session, defaults);
    return upsert_session(std::move(*session));
}

bool Planner::upsert_preset(BudgetPreset value) {
    if (value.id.empty()) {
        return false;
    }
    std::string id = value.id;
    presets_.insert_or_assign(std::move(id), std::move(value));
    return true;
}

std::optional<BudgetPreset> Planner::find_preset(std::string_view id) const {
    const auto found = presets_.find(id);
    if (found == presets_.end()) {
        return std::nullopt;
    }
    return found->second;
}

bool Planner::apply_preset(std::string_view session_id,
                           std::string_view preset_id) {
    auto session = find_session(session_id);
    const auto preset = find_preset(preset_id);
    if (!session.has_value() || !preset.has_value()) {
        return false;
    }
    session->budget = preset->budget;
    return upsert_session(std::move(*session));
}

std::string Planner::export_data() const {
    return encode_sessions(all_sessions());
}

bool Planner::import_data(std::string_view data, bool merge_existing,
                          std::string* error) {
    std::vector<ConversationSession> parsed;
    const std::vector<std::string_view> lines = split_view(data, '\n');
    for (std::size_t index = 0; index < lines.size(); ++index) {
        std::string_view line = lines[index];
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (line.empty()) {
            continue;
        }
        ConversationSession session;
        std::string decode_error;
        if (!decode_session(line, session, &decode_error)) {
            set_error(error, "record " + std::to_string(index + 1) + ": " +
                                 decode_error);
            return false;
        }
        parsed.push_back(std::move(session));
    }

    for (const ConversationSession& session : parsed) {
        if (merge_existing) {
            merge_into_session(session);
        } else {
            upsert_session(session);
        }
    }
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

}  // namespace lumen::talkplan

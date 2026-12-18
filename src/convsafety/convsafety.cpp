#include "lumen/convsafety/convsafety.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <system_error>
#include <utility>

namespace lumen::convsafety {
namespace {

constexpr std::uint64_t kRateWindowMs = 60'000;

[[nodiscard]] bool valid_action(Action action) noexcept {
    switch (action) {
    case Action::read:
    case Action::suggest:
    case Action::preview:
    case Action::apply:
    case Action::physical_tx:
    case Action::laser:
    case Action::blackout:
        return true;
    }
    return false;
}

[[nodiscard]] bool hard_forbidden(Action action) noexcept {
    return action == Action::physical_tx ||
           action == Action::laser ||
           action == Action::blackout;
}

[[nodiscard]] std::string_view action_name(Action action) noexcept {
    switch (action) {
    case Action::read: return "read";
    case Action::suggest: return "suggest";
    case Action::preview: return "preview";
    case Action::apply: return "apply";
    case Action::physical_tx: return "physical_tx";
    case Action::laser: return "laser";
    case Action::blackout: return "blackout";
    }
    return {};
}

[[nodiscard]] bool parse_action(std::string_view value, Action& action) noexcept {
    constexpr std::array<Action, 7> actions{
        Action::read, Action::suggest, Action::preview, Action::apply,
        Action::physical_tx, Action::laser, Action::blackout
    };
    for (const Action candidate : actions) {
        if (action_name(candidate) == value) {
            action = candidate;
            return true;
        }
    }
    return false;
}

[[nodiscard]] std::string_view confirmation_name(
    ConfirmationPolicy confirmation) noexcept {
    switch (confirmation) {
    case ConfirmationPolicy::none: return "none";
    case ConfirmationPolicy::caution_or_higher: return "caution_or_higher";
    case ConfirmationPolicy::every_action: return "every_action";
    }
    return {};
}

[[nodiscard]] bool parse_confirmation(
    std::string_view value,
    ConfirmationPolicy& confirmation) noexcept {
    if (value == "none") {
        confirmation = ConfirmationPolicy::none;
        return true;
    }
    if (value == "caution_or_higher") {
        confirmation = ConfirmationPolicy::caution_or_higher;
        return true;
    }
    if (value == "every_action") {
        confirmation = ConfirmationPolicy::every_action;
        return true;
    }
    return false;
}

[[nodiscard]] int confirmation_strength(
    ConfirmationPolicy confirmation) noexcept {
    switch (confirmation) {
    case ConfirmationPolicy::none: return 0;
    case ConfirmationPolicy::caution_or_higher: return 1;
    case ConfirmationPolicy::every_action: return 2;
    }
    return -1;
}

[[nodiscard]] char ascii_lower(char value) noexcept {
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value + ('a' - 'A'));
    }
    return value;
}

[[nodiscard]] bool contains_ascii_ci(
    std::string_view text,
    std::string_view needle) noexcept {
    if (needle.empty() || needle.size() > text.size()) {
        return false;
    }
    for (std::size_t start = 0; start <= text.size() - needle.size(); ++start) {
        std::size_t offset = 0;
        while (offset < needle.size() &&
               ascii_lower(text[start + offset]) ==
                   ascii_lower(needle[offset])) {
            ++offset;
        }
        if (offset == needle.size()) {
            return true;
        }
    }
    return false;
}

template <std::size_t N>
[[nodiscard]] bool contains_any(
    std::string_view text,
    const std::array<std::string_view, N>& terms) noexcept {
    for (const std::string_view term : terms) {
        if (contains_ascii_ci(text, term)) {
            return true;
        }
    }
    return false;
}

[[nodiscard]] bool is_tightening(
    const Policy& current,
    const Policy& candidate) noexcept {
    if (!candidate.valid() ||
        confirmation_strength(candidate.confirmation) <
            confirmation_strength(current.confirmation) ||
        candidate.max_ai_actions_per_minute >
            current.max_ai_actions_per_minute) {
        return false;
    }

    for (const Action existing : current.forbidden) {
        if (std::find(candidate.forbidden.begin(),
                      candidate.forbidden.end(),
                      existing) == candidate.forbidden.end()) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] bool contains_action(
    const Policy& policy,
    Action action) noexcept {
    return std::find(policy.forbidden.begin(),
                     policy.forbidden.end(),
                     action) != policy.forbidden.end();
}

void add_hard_forbidden(Policy& policy) {
    constexpr std::array<Action, 3> hard_actions{
        Action::physical_tx, Action::laser, Action::blackout
    };
    for (const Action action : hard_actions) {
        if (!contains_action(policy, action)) {
            policy.forbidden.push_back(action);
        }
    }
}

} // namespace

bool Policy::valid() const noexcept {
    if (confirmation_strength(confirmation) < 0) {
        return false;
    }
    for (std::size_t i = 0; i < forbidden.size(); ++i) {
        if (!valid_action(forbidden[i])) {
            return false;
        }
        for (std::size_t j = i + 1; j < forbidden.size(); ++j) {
            if (forbidden[i] == forbidden[j]) {
                return false;
            }
        }
    }
    return true;
}

Risk classify(const Intent& intent) {
    if (!valid_action(intent.action) || hard_forbidden(intent.action)) {
        return Risk::dangerous;
    }

    constexpr std::array<std::string_view, 14> dangerous_terms{
        "physical tx", "physical transmit", "transmit", "art-net",
        "artnet", "sacn", "dmx output", "physical output",
        "hardware output", "laser", "blackout", "disable safety",
        "bypass safety", "override safety"
    };
    if (contains_any(intent.description, dangerous_terms)) {
        return Risk::dangerous;
    }

    constexpr std::array<std::string_view, 14> caution_terms{
        "delete", "erase", "clear", "reset", "overwrite", "modify",
        "change", "write", "apply", "save", "remove", "disable",
        "enable", "edit"
    };
    if (intent.action == Action::apply ||
        contains_any(intent.description, caution_terms)) {
        return Risk::caution;
    }

    return Risk::safe;
}

std::string encode_policy(const Policy& policy) {
    if (!policy.valid()) {
        return {};
    }

    std::vector<Action> ordered = policy.forbidden;
    std::sort(ordered.begin(), ordered.end(),
              [](Action left, Action right) {
                  return static_cast<int>(left) < static_cast<int>(right);
              });

    std::string encoded = "LCS-POLICY/1\nconfirmation=";
    encoded += confirmation_name(policy.confirmation);
    encoded += "\nmax_ai_actions_per_minute=";
    encoded += std::to_string(policy.max_ai_actions_per_minute);
    encoded += "\nforbidden=";
    for (std::size_t i = 0; i < ordered.size(); ++i) {
        if (i != 0) {
            encoded += ',';
        }
        encoded += action_name(ordered[i]);
    }
    encoded += '\n';
    return encoded;
}

bool decode_policy(std::string_view encoded, Policy& policy) {
    if (encoded.empty()) {
        return false;
    }

    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start < encoded.size()) {
        const std::size_t newline = encoded.find('\n', start);
        if (newline == std::string_view::npos) {
            lines.push_back(encoded.substr(start));
            break;
        }
        lines.push_back(encoded.substr(start, newline - start));
        start = newline + 1;
    }
    if (lines.size() != 4 || lines[0] != "LCS-POLICY/1") {
        return false;
    }

    constexpr std::string_view confirmation_prefix = "confirmation=";
    constexpr std::string_view rate_prefix = "max_ai_actions_per_minute=";
    constexpr std::string_view forbidden_prefix = "forbidden=";
    if (!lines[1].starts_with(confirmation_prefix) ||
        !lines[2].starts_with(rate_prefix) ||
        !lines[3].starts_with(forbidden_prefix)) {
        return false;
    }

    Policy parsed;
    if (!parse_confirmation(lines[1].substr(confirmation_prefix.size()),
                            parsed.confirmation)) {
        return false;
    }

    const std::string_view rate_text = lines[2].substr(rate_prefix.size());
    if (rate_text.empty()) {
        return false;
    }
    std::uint32_t rate = 0;
    const char* rate_begin = rate_text.data();
    const char* rate_end = rate_begin + rate_text.size();
    const auto parsed_rate = std::from_chars(rate_begin, rate_end, rate);
    if (parsed_rate.ec != std::errc{} || parsed_rate.ptr != rate_end) {
        return false;
    }
    parsed.max_ai_actions_per_minute = rate;

    parsed.forbidden.clear();
    const std::string_view forbidden_text =
        lines[3].substr(forbidden_prefix.size());
    if (!forbidden_text.empty()) {
        std::size_t item_start = 0;
        while (item_start <= forbidden_text.size()) {
            const std::size_t comma = forbidden_text.find(',', item_start);
            const std::size_t item_end =
                comma == std::string_view::npos ? forbidden_text.size() : comma;
            Action action = Action::read;
            if (!parse_action(forbidden_text.substr(item_start,
                                                     item_end - item_start),
                              action)) {
                return false;
            }
            parsed.forbidden.push_back(action);
            if (comma == std::string_view::npos) {
                break;
            }
            item_start = comma + 1;
        }
    }

    if (!parsed.valid()) {
        return false;
    }
    policy = std::move(parsed);
    return true;
}

Guard::Guard(Policy initial) : policy_(std::move(initial)) {
    if (!policy_.valid()) {
        policy_ = Policy{};
    }
    add_hard_forbidden(policy_);
}

const Policy& Guard::policy() const noexcept {
    return policy_;
}

const std::vector<AuditEntry>& Guard::audit() const noexcept {
    return audit_;
}

bool Guard::tighten_policy(const Policy& candidate) {
    if (!is_tightening(policy_, candidate)) {
        return false;
    }
    policy_ = candidate;
    add_hard_forbidden(policy_);
    return true;
}

bool Guard::tighten_encoded_policy(std::string_view encoded) {
    Policy candidate;
    return decode_policy(encoded, candidate) && tighten_policy(candidate);
}

bool Guard::is_forbidden(Action action) const noexcept {
    return !valid_action(action) || hard_forbidden(action) ||
           contains_action(policy_, action);
}

bool Guard::needs_confirmation(Risk risk) const noexcept {
    switch (policy_.confirmation) {
    case ConfirmationPolicy::none:
        return false;
    case ConfirmationPolicy::caution_or_higher:
        return risk != Risk::safe;
    case ConfirmationPolicy::every_action:
        return true;
    }
    return true;
}

Decision Guard::authorize(const Request& request, std::uint64_t now_ms) {
    const Risk risk = classify(request.intent);

    const auto finish = [&](Outcome outcome, bool authorized) {
        const std::uint64_t sequence = next_sequence_++;
        audit_.push_back(AuditEntry{
            sequence,
            now_ms,
            request.intent.action,
            risk,
            outcome,
            request.ai_action,
            request.confirmed,
            std::string(request.intent.description)
        });
        return Decision{risk, outcome, authorized, sequence};
    };

    if (has_timestamp_ && now_ms < last_timestamp_ms_) {
        return finish(Outcome::denied_invalid_time, false);
    }
    has_timestamp_ = true;
    last_timestamp_ms_ = now_ms;

    while (!action_times_.empty() &&
           now_ms >= action_times_.front() &&
           now_ms - action_times_.front() >= kRateWindowMs) {
        action_times_.pop_front();
    }

    // Dangerous classified intents are denied even if the caller labels them
    // as a different action or supplies confirmation.
    if (is_forbidden(request.intent.action) || risk == Risk::dangerous) {
        return finish(Outcome::denied_forbidden, false);
    }

    if (request.ai_action &&
        action_times_.size() >=
            static_cast<std::size_t>(policy_.max_ai_actions_per_minute)) {
        return finish(Outcome::denied_rate_limited, false);
    }

    if (needs_confirmation(risk) && !request.confirmed) {
        return finish(Outcome::confirmation_required, false);
    }

    if (request.ai_action) {
        action_times_.push_back(now_ms);
    }
    return finish(Outcome::allowed, true);
}

} // namespace lumen::convsafety

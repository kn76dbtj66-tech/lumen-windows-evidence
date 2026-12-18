#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::convsafety {

enum class Risk {
    safe,
    caution,
    dangerous
};

enum class Action {
    read,
    suggest,
    preview,
    apply,
    physical_tx,
    laser,
    blackout
};

enum class ConfirmationPolicy {
    none,
    caution_or_higher,
    every_action
};

enum class Outcome {
    allowed,
    confirmation_required,
    denied_forbidden,
    denied_rate_limited,
    denied_invalid_time
};

struct Intent {
    Action action = Action::read;
    std::string_view description{};
};

struct Request {
    Intent intent{};
    bool ai_action = true;
    bool confirmed = false;
};

struct Policy {
    ConfirmationPolicy confirmation = ConfirmationPolicy::caution_or_higher;
    std::uint32_t max_ai_actions_per_minute = 10;
    std::vector<Action> forbidden{
        Action::physical_tx,
        Action::laser,
        Action::blackout
    };

    [[nodiscard]] bool valid() const noexcept;
};

struct Decision {
    Risk risk = Risk::safe;
    Outcome outcome = Outcome::denied_forbidden;
    bool authorized = false;
    std::uint64_t audit_sequence = 0;
};

struct AuditEntry {
    std::uint64_t sequence = 0;
    std::uint64_t timestamp_ms = 0;
    Action action = Action::read;
    Risk risk = Risk::safe;
    Outcome outcome = Outcome::denied_forbidden;
    bool ai_action = false;
    bool confirmation_provided = false;
    std::string description;
};

[[nodiscard]] Risk classify(const Intent& intent);
[[nodiscard]] std::string encode_policy(const Policy& policy);
[[nodiscard]] bool decode_policy(std::string_view encoded, Policy& policy);

class Guard {
public:
    explicit Guard(Policy initial = {});

    [[nodiscard]] const Policy& policy() const noexcept;
    [[nodiscard]] const std::vector<AuditEntry>& audit() const noexcept;

    // Only policies that preserve or increase restrictions are accepted.
    [[nodiscard]] bool tighten_policy(const Policy& candidate);
    [[nodiscard]] bool tighten_encoded_policy(std::string_view encoded);

    // Timestamps must be monotonic milliseconds supplied by the caller.
    [[nodiscard]] Decision authorize(const Request& request,
                                     std::uint64_t now_ms);

private:
    [[nodiscard]] bool is_forbidden(Action action) const noexcept;
    [[nodiscard]] bool needs_confirmation(Risk risk) const noexcept;

    Policy policy_;
    std::deque<std::uint64_t> action_times_;
    std::vector<AuditEntry> audit_;
    std::uint64_t next_sequence_ = 1;
    std::uint64_t last_timestamp_ms_ = 0;
    bool has_timestamp_ = false;
};

} // namespace lumen::convsafety

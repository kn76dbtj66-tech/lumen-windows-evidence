#pragma once

// S41.01 conversational core model (rule-based only).
// Utterances arrive as supplied strings/tags: no LM, no ASR, no audio,
// no network, no DMX/TX. This is the dialogue state machine + intent
// slots + context memory + clarification + Director handoff model that a
// future local conversational layer would sit on. Demo/virtual only.

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::convcore {

enum class DialogueState : std::uint8_t {
    Idle = 0,
    Listening,
    Thinking,
    Confirming,
    Applying,
};

enum class Mode : std::uint8_t { Conversational = 0, Director };

enum class IntentKind : std::uint8_t {
    Unknown = 0,
    SetIntensity,
    SetColor,
    MovePosition,
    RecallCue,
    Blackout,
    SetEffect,
    QueryStatus,
    HandoffDirector,
};

enum class SlotKind : std::uint8_t {
    Target = 0,
    Attribute,
    Value,
    Color,
    Cue,
    Duration,
    Situation,
    Selection,
};

enum class SlotSource : std::uint8_t { Explicit = 0, Context, Clarification };

enum class ClarificationReason : std::uint8_t {
    None = 0,
    MissingSlot,
    AmbiguousTarget,
    LowConfidence,
    UnknownIntent,
};

enum class TurnRole : std::uint8_t { User = 0, Assistant, System };

struct Slot {
    SlotKind kind{SlotKind::Target};
    std::string value;
    double numeric{};
    bool has_numeric{};
    double confidence{1.0};
    SlotSource source{SlotSource::Explicit};

    [[nodiscard]] bool filled() const { return !value.empty() || has_numeric; }
    friend bool operator==(const Slot&, const Slot&) = default;
};

struct Intent {
    IntentKind kind{IntentKind::Unknown};
    std::vector<Slot> slots;
    double confidence{};  // 0..1, supplied by parser/caller, never invented high
    std::string utterance;

    [[nodiscard]] const Slot* find(SlotKind kind) const;
    [[nodiscard]] Slot* find(SlotKind kind);
    void set_slot(Slot slot);  // replaces any existing slot of the same kind
    [[nodiscard]] std::vector<SlotKind> missing_required() const;
    [[nodiscard]] bool complete() const { return missing_required().empty(); }
    friend bool operator==(const Intent&, const Intent&) = default;
};

struct ContextMemory {
    std::string last_situation;
    std::string last_selection;
    std::string last_target;
    IntentKind last_intent{IntentKind::Unknown};
    std::uint64_t applied_count{};
    std::uint64_t turn_count{};

    [[nodiscard]] bool has_selection() const { return !last_selection.empty(); }
    friend bool operator==(const ContextMemory&, const ContextMemory&) = default;
};

struct Clarification {
    ClarificationReason reason{ClarificationReason::None};
    SlotKind missing_slot{SlotKind::Target};
    std::string question_tag;  // e.g. "missing_value", "which_target"
    std::vector<std::string> options;
    int attempts{};

    [[nodiscard]] bool active() const { return reason != ClarificationReason::None; }
    friend bool operator==(const Clarification&, const Clarification&) = default;
};

struct Turn {
    TurnRole role{TurnRole::User};
    std::string text;
    DialogueState state_after{DialogueState::Idle};
    IntentKind intent{IntentKind::Unknown};
    friend bool operator==(const Turn&, const Turn&) = default;
};

struct Handoff {
    bool pending{};
    Mode from{Mode::Conversational};
    Mode to{Mode::Director};
    std::string reason_tag;
    Intent carried;  // intent/context handed to Director mode
    bool acknowledged{};
    friend bool operator==(const Handoff&, const Handoff&) = default;
};

// Required slots per intent kind (empty for Blackout/QueryStatus/Handoff).
[[nodiscard]] std::vector<SlotKind> required_slots(IntentKind kind);
[[nodiscard]] std::string_view state_name(DialogueState state);
[[nodiscard]] std::string_view mode_name(Mode mode);
[[nodiscard]] std::string_view intent_name(IntentKind kind);
[[nodiscard]] std::string_view slot_name(SlotKind kind);
[[nodiscard]] std::optional<IntentKind> intent_from_name(std::string_view name);
[[nodiscard]] bool is_valid_transition(DialogueState from, DialogueState to);

// Deterministic rule-based parse of a supplied utterance string.
// Tags win: "intent:set_intensity target:wash1 value:80 situation:chorus
// conf:0.9". Without tags, a small EN/IT keyword table + number/colour
// words apply. Ambiguous targets keep "a|b" for the clarification flow.
[[nodiscard]] Intent parse_rule_based(std::string_view utterance);

class DialogueCore {
public:
    static constexpr double kDefaultThreshold = 0.6;
    static constexpr int kMaxClarificationAttempts = 3;
    static constexpr std::size_t kMaxHistory = 64;
    static constexpr double kDefaultListeningTimeoutS = 30.0;

    DialogueCore() = default;

    [[nodiscard]] DialogueState state() const { return state_; }
    [[nodiscard]] Mode mode() const { return mode_; }
    [[nodiscard]] const ContextMemory& context() const { return context_; }
    [[nodiscard]] const Intent& pending_intent() const { return pending_; }
    [[nodiscard]] const Clarification& clarification() const { return clarification_; }
    [[nodiscard]] const Handoff& handoff() const { return handoff_; }
    [[nodiscard]] const std::vector<Turn>& history() const { return history_; }
    [[nodiscard]] double confidence_threshold() const { return threshold_; }
    [[nodiscard]] double listening_timeout_s() const { return listening_timeout_s_; }
    [[nodiscard]] const std::string& last_error() const { return last_error_; }

    bool set_confidence_threshold(double threshold);   // (0, 1]
    bool set_listening_timeout_s(double seconds);      // (0, 600]

    bool start_listening();   // Idle + Conversational -> Listening
    bool cancel();            // Listening/Thinking/Confirming -> Idle
    // Listening -> Thinking. Stores pending intent, fills a missing
    // target from context memory (source=Context) when available.
    bool submit_intent(Intent intent);
    // Convenience: parse_rule_based + submit_intent + evaluate.
    bool submit_utterance(std::string_view utterance);
    // Thinking -> Confirming (complete, confident) or -> Listening with
    // an active clarification (missing/ambiguous/low-confidence/unknown).
    bool evaluate();
    // Listening + active clarification -> Thinking (then evaluate()).
    // Invalid/empty answers count as attempts; exhausting them aborts
    // to Idle and clears the pending intent.
    bool answer_clarification(std::string value,
                              std::optional<double> numeric = std::nullopt);
    bool confirm();           // Confirming -> Applying
    bool reject();            // Confirming -> Idle, pending cleared
    // Applying -> Idle. On success updates context memory (last
    // situation/selection/target/intent); a HandoffDirector intent also
    // switches mode and raises the handoff record.
    bool apply_done(bool success = true);
    // Listening idle-timeout bookkeeping; expiry returns to Idle.
    bool tick(double elapsed_s);

    // Direct handoff to Director mode (not while Applying): carries the
    // pending intent (or last applied intent) plus context slots.
    bool request_handoff(std::string reason_tag);
    bool acknowledge_handoff();
    bool return_to_conversational();  // Director -> Conversational, Idle

    void reset();  // fresh session; threshold/timeout settings kept

    [[nodiscard]] std::string encode() const;
    static bool decode(std::string_view text, DialogueCore& out);

private:
    void push_turn(TurnRole role, std::string text, IntentKind intent);
    void fill_from_context(Intent& intent) const;
    bool raise_clarification(Clarification clarification);
    void abort_to_idle(std::string error);

    DialogueState state_{DialogueState::Idle};
    Mode mode_{Mode::Conversational};
    ContextMemory context_;
    Intent pending_;
    Clarification clarification_;
    Handoff handoff_;
    std::vector<Turn> history_;
    double threshold_{kDefaultThreshold};
    double listening_timeout_s_{kDefaultListeningTimeoutS};
    double listening_elapsed_s_{};
    std::string last_error_;
};

}  // namespace lumen::convcore

#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::voiceconv {

// Transcript text and risk flags are supplied by the caller. This model does
// not perform speech recognition, speech synthesis, or language inference.
enum class State : std::uint8_t {
    Idle,
    Listening,
    Queued,
    Processing,
    AwaitingConfirmation,
    Completed,
    Cancelled,
    TimedOut
};

enum class Outcome : std::uint8_t {
    Completed,
    Rejected,
    Interrupted,
    TimedOut,
    Cancelled
};

enum class TickResult : std::uint8_t {
    None,
    ListeningTimedOut,
    ConfirmationReprompted,
    ConfirmationTimedOut
};

struct Config {
    std::uint64_t confirmation_timeout_ms{5000};
    std::uint64_t listening_timeout_ms{30000};
    std::uint32_t max_reprompts{1};
};

struct Utterance {
    std::uint64_t id{};
    std::string transcript;
    bool risky{};
    bool confirmed{};
};

struct HistoryItem {
    Utterance utterance;
    Outcome outcome{};
};

class Session {
public:
    explicit Session(Config config = {});

    State state() const noexcept;
    const Config& config() const noexcept;
    const std::deque<Utterance>& queued() const noexcept;
    const Utterance* current() const noexcept;
    const std::vector<HistoryItem>& history() const noexcept;
    std::uint32_t reprompt_count() const noexcept;

    // A new PTT press interrupts any active turn and starts listening.
    bool press_to_talk(std::uint64_t now_ms);
    bool release_to_talk(std::string transcript, bool risky, std::uint64_t now_ms);

    // Starts the next queued transcript. Risky turns await explicit confirmation.
    bool begin_next(std::uint64_t now_ms);
    bool confirm(bool accepted, std::uint64_t now_ms);
    bool complete_current();
    bool cancel();

    // A reprompt result is a signal for the caller; this model produces no speech.
    TickResult tick(std::uint64_t now_ms);

    std::string encode() const;
    static std::optional<Session> decode(std::string_view encoded);

private:
    void archive_current(Outcome outcome);
    void settle_after_turn();
    bool valid_invariants() const;

    Config config_;
    State state_{State::Idle};
    std::deque<Utterance> queue_;
    std::optional<Utterance> current_;
    std::vector<HistoryItem> history_;
    std::uint64_t next_id_{1};
    std::uint64_t deadline_ms_{};
    std::uint32_t reprompt_count_{};
};

} // namespace lumen::voiceconv

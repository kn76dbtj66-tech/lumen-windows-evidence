#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::convui {

enum class Role {
    System,
    User,
    Assistant
};

enum class SessionState {
    Ready,
    Streaming,
    Error,
    Degraded
};

enum class DiffState {
    Proposed,
    Accepted,
    Rejected
};

struct Message {
    Role role = Role::User;
    std::string text;
    std::uint64_t time_ms = 0;
};

struct SuggestionChip {
    std::string label;
    std::string prompt;
};

struct DiffCard {
    std::string id;
    std::string title;
    std::string summary;
    std::string before;
    std::string after;
    DiffState state = DiffState::Proposed;
};

struct AccessibilityNode {
    std::string id;
    std::string label;
    bool focusable = false;
};

class Session {
public:
    explicit Session(std::size_t history_cap = 100);

    bool add_message(Role role, std::string text);

    bool begin_streaming();
    bool queue_stream_token(std::string token, std::uint64_t delay_ms = 0);
    void advance_clock(std::uint64_t delta_ms);
    bool finish_streaming();
    bool cancel_streaming();

    void set_error(std::string message);
    void set_degraded(std::string message);
    bool recover();

    std::vector<SuggestionChip> generate_suggestions() const;

    bool add_diff(DiffCard card);
    bool resolve_diff(std::string_view id, bool accept);

    std::vector<AccessibilityNode> accessibility_nodes() const;
    std::vector<std::string> focus_order() const;
    bool set_focus(std::string_view id);
    bool move_focus(int direction);

    std::string serialize() const;
    bool deserialize(std::string_view data);

    const std::vector<Message>& messages() const;
    const std::vector<DiffCard>& diffs() const;
    const std::string& stream_buffer() const;
    const std::string& error_message() const;
    const std::string& focused_id() const;
    SessionState state() const;
    std::uint64_t virtual_time_ms() const;
    std::size_t history_cap() const;
    std::size_t pending_token_count() const;

private:
    struct PendingToken {
        std::string text;
        std::uint64_t ready_at_ms = 0;
    };

    void flush_due_tokens();
    void trim_history();

    std::size_t history_cap_;
    std::uint64_t virtual_time_ms_ = 0;
    SessionState state_ = SessionState::Ready;
    std::string error_message_;
    std::string stream_buffer_;
    std::deque<PendingToken> pending_tokens_;
    std::vector<Message> messages_;
    std::vector<DiffCard> diffs_;
    std::string focused_id_;
};

}  // namespace lumen::convui

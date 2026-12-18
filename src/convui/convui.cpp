#include "lumen/convui/convui.hpp"

#include <algorithm>
#include <cctype>
#include <limits>
#include <utility>

namespace lumen::convui {
namespace {

std::string_view role_name(Role role) {
    switch (role) {
        case Role::System:
            return "system";
        case Role::User:
            return "user";
        case Role::Assistant:
            return "assistant";
    }
    return "unknown";
}

bool parse_role(std::string_view value, Role& role) {
    if (value == "system") {
        role = Role::System;
    } else if (value == "user") {
        role = Role::User;
    } else if (value == "assistant") {
        role = Role::Assistant;
    } else {
        return false;
    }
    return true;
}

std::string_view session_state_name(SessionState state) {
    switch (state) {
        case SessionState::Ready:
            return "ready";
        case SessionState::Streaming:
            return "streaming";
        case SessionState::Error:
            return "error";
        case SessionState::Degraded:
            return "degraded";
    }
    return "ready";
}

bool parse_session_state(std::string_view value, SessionState& state) {
    if (value == "ready") {
        state = SessionState::Ready;
    } else if (value == "streaming") {
        state = SessionState::Streaming;
    } else if (value == "error") {
        state = SessionState::Error;
    } else if (value == "degraded") {
        state = SessionState::Degraded;
    } else {
        return false;
    }
    return true;
}

std::string_view diff_state_name(DiffState state) {
    switch (state) {
        case DiffState::Proposed:
            return "proposed";
        case DiffState::Accepted:
            return "accepted";
        case DiffState::Rejected:
            return "rejected";
    }
    return "proposed";
}

bool parse_diff_state(std::string_view value, DiffState& state) {
    if (value == "proposed") {
        state = DiffState::Proposed;
    } else if (value == "accepted") {
        state = DiffState::Accepted;
    } else if (value == "rejected") {
        state = DiffState::Rejected;
    } else {
        return false;
    }
    return true;
}

std::uint64_t saturating_add(std::uint64_t left, std::uint64_t right) {
    const auto maximum = std::numeric_limits<std::uint64_t>::max();
    if (right > maximum - left) {
        return maximum;
    }
    return left + right;
}

std::string lower_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const char raw : value) {
        const auto byte = static_cast<unsigned char>(raw);
        result.push_back(static_cast<char>(std::tolower(byte)));
    }
    return result;
}

void append_json_string(std::string& output, std::string_view value) {
    constexpr char hex[] = "0123456789abcdef";
    output.push_back('"');
    for (const char raw : value) {
        const auto byte = static_cast<unsigned char>(raw);
        switch (byte) {
            case '"':
                output.append("\\\"");
                break;
            case '\\':
                output.append("\\\\");
                break;
            case '\b':
                output.append("\\b");
                break;
            case '\f':
                output.append("\\f");
                break;
            case '\n':
                output.append("\\n");
                break;
            case '\r':
                output.append("\\r");
                break;
            case '\t':
                output.append("\\t");
                break;
            default:
                if (byte < 0x20U) {
                    output.append("\\u00");
                    output.push_back(hex[byte >> 4U]);
                    output.push_back(hex[byte & 0x0fU]);
                } else {
                    output.push_back(raw);
                }
                break;
        }
    }
    output.push_back('"');
}

void append_number(std::string& output, std::uint64_t value) {
    output.append(std::to_string(value));
}

class JsonReader {
public:
    explicit JsonReader(std::string_view input) : input_(input) {}

    bool consume(char expected) {
        skip_space();
        if (position_ >= input_.size() || input_[position_] != expected) {
            return false;
        }
        ++position_;
        return true;
    }

    bool parse_string(std::string& output) {
        skip_space();
        if (position_ >= input_.size() || input_[position_] != '"') {
            return false;
        }
        ++position_;
        output.clear();

        while (position_ < input_.size()) {
            const char value = input_[position_++];
            if (value == '"') {
                return true;
            }
            if (static_cast<unsigned char>(value) < 0x20U) {
                return false;
            }
            if (value != '\\') {
                output.push_back(value);
                continue;
            }
            if (position_ >= input_.size()) {
                return false;
            }

            const char escaped = input_[position_++];
            switch (escaped) {
                case '"':
                    output.push_back('"');
                    break;
                case '\\':
                    output.push_back('\\');
                    break;
                case '/':
                    output.push_back('/');
                    break;
                case 'b':
                    output.push_back('\b');
                    break;
                case 'f':
                    output.push_back('\f');
                    break;
                case 'n':
                    output.push_back('\n');
                    break;
                case 'r':
                    output.push_back('\r');
                    break;
                case 't':
                    output.push_back('\t');
                    break;
                case 'u': {
                    std::uint32_t codepoint = 0;
                    if (!read_hex4(codepoint)) {
                        return false;
                    }
                    if (codepoint >= 0xd800U && codepoint <= 0xdbffU) {
                        if (position_ + 2U > input_.size() ||
                            input_[position_] != '\\' ||
                            input_[position_ + 1U] != 'u') {
                            return false;
                        }
                        position_ += 2U;
                        std::uint32_t low = 0;
                        if (!read_hex4(low) || low < 0xdc00U || low > 0xdfffU) {
                            return false;
                        }
                        codepoint = 0x10000U +
                                    ((codepoint - 0xd800U) << 10U) +
                                    (low - 0xdc00U);
                    } else if (codepoint >= 0xdc00U && codepoint <= 0xdfffU) {
                        return false;
                    }
                    append_utf8(output, codepoint);
                    break;
                }
                default:
                    return false;
            }
        }
        return false;
    }

    bool parse_uint(std::uint64_t& output) {
        skip_space();
        if (position_ >= input_.size() || input_[position_] < '0' ||
            input_[position_] > '9') {
            return false;
        }

        const std::size_t start = position_;
        output = 0;
        const auto maximum = std::numeric_limits<std::uint64_t>::max();
        while (position_ < input_.size() && input_[position_] >= '0' &&
               input_[position_] <= '9') {
            const auto digit = static_cast<std::uint64_t>(input_[position_] - '0');
            if (output > (maximum - digit) / 10U) {
                return false;
            }
            output = output * 10U + digit;
            ++position_;
        }
        return position_ - start == 1U || input_[start] != '0';
    }

    bool at_end() {
        skip_space();
        return position_ == input_.size();
    }

private:
    void skip_space() {
        while (position_ < input_.size()) {
            const char value = input_[position_];
            if (value != ' ' && value != '\t' && value != '\n' && value != '\r') {
                break;
            }
            ++position_;
        }
    }

    bool read_hex4(std::uint32_t& output) {
        if (position_ + 4U > input_.size()) {
            return false;
        }
        output = 0;
        for (unsigned int index = 0; index < 4U; ++index) {
            const char value = input_[position_++];
            std::uint32_t digit = 0;
            if (value >= '0' && value <= '9') {
                digit = static_cast<std::uint32_t>(value - '0');
            } else if (value >= 'a' && value <= 'f') {
                digit = static_cast<std::uint32_t>(value - 'a') + 10U;
            } else if (value >= 'A' && value <= 'F') {
                digit = static_cast<std::uint32_t>(value - 'A') + 10U;
            } else {
                return false;
            }
            output = (output << 4U) | digit;
        }
        return true;
    }

    static void append_utf8(std::string& output, std::uint32_t codepoint) {
        if (codepoint <= 0x7fU) {
            output.push_back(static_cast<char>(codepoint));
        } else if (codepoint <= 0x7ffU) {
            output.push_back(static_cast<char>(0xc0U | (codepoint >> 6U)));
            output.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
        } else if (codepoint <= 0xffffU) {
            output.push_back(static_cast<char>(0xe0U | (codepoint >> 12U)));
            output.push_back(
                static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3fU)));
            output.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
        } else {
            output.push_back(static_cast<char>(0xf0U | (codepoint >> 18U)));
            output.push_back(
                static_cast<char>(0x80U | ((codepoint >> 12U) & 0x3fU)));
            output.push_back(
                static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3fU)));
            output.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
        }
    }

    std::string_view input_;
    std::size_t position_ = 0;
};

bool expect_key(JsonReader& reader, std::string_view expected) {
    std::string actual;
    return reader.parse_string(actual) && actual == expected && reader.consume(':');
}


}  // namespace

Session::Session(std::size_t history_cap)
    : history_cap_(history_cap == 0U ? 1U : history_cap) {}

bool Session::add_message(Role role, std::string text) {
    if (role_name(role) == "unknown") {
        return false;
    }
    messages_.push_back(Message{role, std::move(text), virtual_time_ms_});
    trim_history();
    return true;
}

bool Session::begin_streaming() {
    if (state_ == SessionState::Streaming || state_ == SessionState::Error) {
        return false;
    }
    pending_tokens_.clear();
    stream_buffer_.clear();
    error_message_.clear();
    state_ = SessionState::Streaming;
    return true;
}

bool Session::queue_stream_token(std::string token, std::uint64_t delay_ms) {
    if (state_ != SessionState::Streaming) {
        return false;
    }
    pending_tokens_.push_back(
        PendingToken{std::move(token), saturating_add(virtual_time_ms_, delay_ms)});
    flush_due_tokens();
    return true;
}

void Session::advance_clock(std::uint64_t delta_ms) {
    virtual_time_ms_ = saturating_add(virtual_time_ms_, delta_ms);
    flush_due_tokens();
}

bool Session::finish_streaming() {
    if (state_ != SessionState::Streaming) {
        return false;
    }
    while (!pending_tokens_.empty()) {
        if (pending_tokens_.front().ready_at_ms > virtual_time_ms_) {
            virtual_time_ms_ = pending_tokens_.front().ready_at_ms;
        }
        stream_buffer_.append(pending_tokens_.front().text);
        pending_tokens_.pop_front();
    }
    add_message(Role::Assistant, stream_buffer_);
    stream_buffer_.clear();
    error_message_.clear();
    state_ = SessionState::Ready;
    return true;
}

bool Session::cancel_streaming() {
    if (state_ != SessionState::Streaming) {
        return false;
    }
    pending_tokens_.clear();
    stream_buffer_.clear();
    error_message_.clear();
    state_ = SessionState::Ready;
    return true;
}

void Session::set_error(std::string message) {
    pending_tokens_.clear();
    error_message_ = std::move(message);
    state_ = SessionState::Error;
}

void Session::set_degraded(std::string message) {
    pending_tokens_.clear();
    error_message_ = std::move(message);
    state_ = SessionState::Degraded;
}

bool Session::recover() {
    if (state_ == SessionState::Streaming) {
        return false;
    }
    pending_tokens_.clear();
    stream_buffer_.clear();
    error_message_.clear();
    state_ = SessionState::Ready;
    return true;
}

std::vector<SuggestionChip> Session::generate_suggestions() const {
    std::string context;
    for (auto it = messages_.rbegin(); it != messages_.rend(); ++it) {
        if (it->role == Role::User) {
            context = lower_ascii(it->text);
            break;
        }
    }

    if (context.find("fixture") != std::string::npos) {
        return {
            {"Review fixture status", "Summarize fixture status"},
            {"Find fixture conflicts", "Check fixture assignments for conflicts"},
            {"Explain fixture changes", "Explain the recent fixture changes"}
        };
    }
    if (context.find("cue") != std::string::npos) {
        return {
            {"Review cue timing", "Summarize cue timing"},
            {"Find cue conflicts", "Check cue timing for conflicts"},
            {"Explain cue changes", "Explain the recent cue changes"}
        };
    }
    if (context.find("color") != std::string::npos ||
        context.find("colour") != std::string::npos) {
        return {
            {"Preview color changes", "Preview the proposed color changes"},
            {"Compare color values", "Compare current and proposed color values"},
            {"Explain the color change", "Explain the proposed color change"}
        };
    }
    if (context.find("error") != std::string::npos ||
        context.find("failed") != std::string::npos) {
        return {
            {"Show diagnostics", "Summarize available diagnostics"},
            {"Explain the error", "Explain the latest error"},
            {"Suggest recovery", "Suggest a safe recovery step"}
        };
    }
    return {
        {"Summarize this session", "Summarize the current session"},
        {"Suggest next step", "Suggest a next step from the conversation"},
        {"Explain recent change", "Explain the most recent proposed change"}
    };
}

bool Session::add_diff(DiffCard card) {
    if (card.id.empty() || card.state != DiffState::Proposed) {
        return false;
    }
    const auto duplicate = std::find_if(
        diffs_.begin(), diffs_.end(),
        [&card](const DiffCard& existing) { return existing.id == card.id; });
    if (duplicate != diffs_.end()) {
        return false;
    }
    diffs_.push_back(std::move(card));
    return true;
}

bool Session::resolve_diff(std::string_view id, bool accept) {
    const auto found = std::find_if(
        diffs_.begin(), diffs_.end(),
        [id](const DiffCard& card) { return card.id == id; });
    if (found == diffs_.end() || found->state != DiffState::Proposed) {
        return false;
    }
    found->state = accept ? DiffState::Accepted : DiffState::Rejected;
    return true;
}

std::vector<AccessibilityNode> Session::accessibility_nodes() const {
    std::vector<AccessibilityNode> nodes;
    if (state_ == SessionState::Error || state_ == SessionState::Degraded) {
        const std::string prefix =
            state_ == SessionState::Error ? "Error: " : "Degraded: ";
        nodes.push_back(AccessibilityNode{
            "session-status",
            prefix + (error_message_.empty() ? "No details available"
                                             : error_message_),
            false
        });
    }

    for (std::size_t index = 0; index < messages_.size(); ++index) {
        const Message& message = messages_[index];
        std::string label(role_name(message.role));
        label.append(": ");
        label.append(message.text);
        nodes.push_back(AccessibilityNode{
            "message-" + std::to_string(index), std::move(label), false
        });
    }

    if (state_ == SessionState::Streaming) {
        nodes.push_back(AccessibilityNode{
            "streaming", "Assistant is responding: " + stream_buffer_, false
        });
    }

    const auto suggestions = generate_suggestions();
    for (std::size_t index = 0; index < suggestions.size(); ++index) {
        nodes.push_back(AccessibilityNode{
            "suggestion-" + std::to_string(index),
            "Suggested prompt: " + suggestions[index].label,
            true
        });
    }

    for (const DiffCard& card : diffs_) {
        const std::string card_id = "diff-" + card.id;
        const std::string status(diff_state_name(card.state));
        nodes.push_back(AccessibilityNode{
            card_id, "Change: " + card.title + ". Status: " + status, false
        });
        if (card.state == DiffState::Proposed) {
            nodes.push_back(AccessibilityNode{
                card_id + "-accept", "Accept change: " + card.title, true
            });
            nodes.push_back(AccessibilityNode{
                card_id + "-reject", "Reject change: " + card.title, true
            });
        }
    }
    return nodes;
}

std::vector<std::string> Session::focus_order() const {
    std::vector<std::string> order;
    for (const AccessibilityNode& node : accessibility_nodes()) {
        if (node.focusable) {
            order.push_back(node.id);
        }
    }
    return order;
}

bool Session::set_focus(std::string_view id) {
    for (const AccessibilityNode& node : accessibility_nodes()) {
        if (node.focusable && node.id == id) {
            focused_id_ = node.id;
            return true;
        }
    }
    return false;
}

bool Session::move_focus(int direction) {
    if (direction == 0) {
        return false;
    }
    const auto order = focus_order();
    if (order.empty()) {
        focused_id_.clear();
        return false;
    }
    const auto current = std::find(order.begin(), order.end(), focused_id_);
    if (current == order.end()) {
        focused_id_ = direction > 0 ? order.front() : order.back();
        return true;
    }

    const auto index = static_cast<std::size_t>(current - order.begin());
    const std::size_t next =
        direction > 0 ? (index + 1U) % order.size()
                      : (index == 0U ? order.size() - 1U : index - 1U);
    focused_id_ = order[next];
    return true;
}

std::string Session::serialize() const {
    std::string output;
    output.append("{\"version\":1,\"history_cap\":");
    append_number(output, static_cast<std::uint64_t>(history_cap_));
    output.append(",\"clock_ms\":");
    append_number(output, virtual_time_ms_);
    output.append(",\"state\":");
    append_json_string(output, session_state_name(state_));
    output.append(",\"error\":");
    append_json_string(output, error_message_);
    output.append(",\"stream_buffer\":");
    append_json_string(output, stream_buffer_);

    output.append(",\"pending\":[");
    for (std::size_t index = 0; index < pending_tokens_.size(); ++index) {
        if (index != 0U) {
            output.push_back(',');
        }
        output.append("{\"token\":");
        append_json_string(output, pending_tokens_[index].text);
        output.append(",\"ready_at\":");
        append_number(output, pending_tokens_[index].ready_at_ms);
        output.push_back('}');
    }
    output.append("],\"messages\":[");
    for (std::size_t index = 0; index < messages_.size(); ++index) {
        if (index != 0U) {
            output.push_back(',');
        }
        const Message& message = messages_[index];
        output.append("{\"role\":");
        append_json_string(output, role_name(message.role));
        output.append(",\"text\":");
        append_json_string(output, message.text);
        output.append(",\"time_ms\":");
        append_number(output, message.time_ms);
        output.push_back('}');
    }

    output.append("],\"diffs\":[");
    for (std::size_t index = 0; index < diffs_.size(); ++index) {
        if (index != 0U) {
            output.push_back(',');
        }
        const DiffCard& card = diffs_[index];
        output.append("{\"id\":");
        append_json_string(output, card.id);
        output.append(",\"title\":");
        append_json_string(output, card.title);
        output.append(",\"summary\":");
        append_json_string(output, card.summary);
        output.append(",\"before\":");
        append_json_string(output, card.before);
        output.append(",\"after\":");
        append_json_string(output, card.after);
        output.append(",\"state\":");
        append_json_string(output, diff_state_name(card.state));
        output.push_back('}');
    }
    output.append("],\"focus\":");
    append_json_string(output, focused_id_);
    output.push_back('}');
    return output;
}

bool Session::deserialize(std::string_view data) {
    JsonReader reader(data);
    if (!reader.consume('{')) {
        return false;
    }

    std::uint64_t version = 0;
    std::uint64_t history_cap_value = 0;
    std::uint64_t clock_value = 0;
    std::string state_value;
    std::string error_value;
    std::string stream_value;

    if (!expect_key(reader, "version") || !reader.parse_uint(version) ||
        !reader.consume(',') || !expect_key(reader, "history_cap") ||
        !reader.parse_uint(history_cap_value) || !reader.consume(',') ||
        !expect_key(reader, "clock_ms") || !reader.parse_uint(clock_value) ||
        !reader.consume(',') || !expect_key(reader, "state") ||
        !reader.parse_string(state_value) || !reader.consume(',') ||
        !expect_key(reader, "error") || !reader.parse_string(error_value) ||
        !reader.consume(',') || !expect_key(reader, "stream_buffer") ||
        !reader.parse_string(stream_value)) {
        return false;
    }

    if (version != 1U || history_cap_value == 0U ||
        history_cap_value >
            static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
        return false;
    }

    SessionState parsed_state = SessionState::Ready;
    if (!parse_session_state(state_value, parsed_state) ||
        !reader.consume(',') || !expect_key(reader, "pending") ||
        !reader.consume('[')) {
        return false;
    }

    Session candidate(static_cast<std::size_t>(history_cap_value));
    candidate.virtual_time_ms_ = clock_value;
    candidate.state_ = parsed_state;
    candidate.error_message_ = std::move(error_value);
    candidate.stream_buffer_ = std::move(stream_value);

    if (!reader.consume(']')) {
        while (true) {
            PendingToken token;
            if (!reader.consume('{') || !expect_key(reader, "token") ||
                !reader.parse_string(token.text) || !reader.consume(',') ||
                !expect_key(reader, "ready_at") ||
                !reader.parse_uint(token.ready_at_ms) || !reader.consume('}')) {
                return false;
            }
            candidate.pending_tokens_.push_back(std::move(token));
            if (reader.consume(']')) {
                break;
            }
            if (!reader.consume(',')) {
                return false;
            }
        }
    }

    if (!reader.consume(',') || !expect_key(reader, "messages") ||
        !reader.consume('[')) {
        return false;
    }
    if (!reader.consume(']')) {
        while (true) {
            Message message;
            std::string role_value;
            if (!reader.consume('{') || !expect_key(reader, "role") ||
                !reader.parse_string(role_value) ||
                !parse_role(role_value, message.role) || !reader.consume(',') ||
                !expect_key(reader, "text") || !reader.parse_string(message.text) ||
                !reader.consume(',') || !expect_key(reader, "time_ms") ||
                !reader.parse_uint(message.time_ms) || !reader.consume('}')) {
                return false;
            }
            candidate.messages_.push_back(std::move(message));
            if (reader.consume(']')) {
                break;
            }
            if (!reader.consume(',')) {
                return false;
            }
        }
    }

    if (!reader.consume(',') || !expect_key(reader, "diffs") ||
        !reader.consume('[')) {
        return false;
    }
    if (!reader.consume(']')) {
        while (true) {
            DiffCard card;
            std::string diff_state_value;
            if (!reader.consume('{') || !expect_key(reader, "id") ||
                !reader.parse_string(card.id) || !reader.consume(',') ||
                !expect_key(reader, "title") ||
                !reader.parse_string(card.title) || !reader.consume(',') ||
                !expect_key(reader, "summary") ||
                !reader.parse_string(card.summary) || !reader.consume(',') ||
                !expect_key(reader, "before") ||
                !reader.parse_string(card.before) || !reader.consume(',') ||
                !expect_key(reader, "after") ||
                !reader.parse_string(card.after) || !reader.consume(',') ||
                !expect_key(reader, "state") ||
                !reader.parse_string(diff_state_value) ||
                !parse_diff_state(diff_state_value, card.state) ||
                !reader.consume('}')) {
                return false;
            }
            candidate.diffs_.push_back(std::move(card));
            if (reader.consume(']')) {
                break;
            }
            if (!reader.consume(',')) {
                return false;
            }
        }
    }

    std::string focus_value;
    if (!reader.consume(',') || !expect_key(reader, "focus") ||
        !reader.parse_string(focus_value) || !reader.consume('}') ||
        !reader.at_end()) {
        return false;
    }

    if (candidate.state_ != SessionState::Streaming &&
        !candidate.pending_tokens_.empty()) {
        return false;
    }
    candidate.trim_history();
    candidate.focused_id_.clear();
    if (!focus_value.empty()) {
        candidate.set_focus(focus_value);
    }
    *this = std::move(candidate);
    return true;
}

const std::vector<Message>& Session::messages() const {
    return messages_;
}

const std::vector<DiffCard>& Session::diffs() const {
    return diffs_;
}

const std::string& Session::stream_buffer() const {
    return stream_buffer_;
}

const std::string& Session::error_message() const {
    return error_message_;
}

const std::string& Session::focused_id() const {
    return focused_id_;
}

SessionState Session::state() const {
    return state_;
}

std::uint64_t Session::virtual_time_ms() const {
    return virtual_time_ms_;
}

std::size_t Session::history_cap() const {
    return history_cap_;
}

std::size_t Session::pending_token_count() const {
    return pending_tokens_.size();
}

void Session::flush_due_tokens() {
    while (!pending_tokens_.empty() &&
           pending_tokens_.front().ready_at_ms <= virtual_time_ms_) {
        stream_buffer_.append(pending_tokens_.front().text);
        pending_tokens_.pop_front();
    }
}

void Session::trim_history() {
    while (messages_.size() > history_cap_) {
        messages_.erase(messages_.begin());
    }
}

}  // namespace lumen::convui

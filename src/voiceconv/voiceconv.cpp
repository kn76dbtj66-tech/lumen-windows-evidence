#include "lumen/voiceconv/voiceconv.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace lumen::voiceconv {
namespace {

std::uint64_t add_timeout(std::uint64_t now_ms, std::uint64_t timeout_ms) {
    const auto max_value = std::numeric_limits<std::uint64_t>::max();
    return timeout_ms > max_value - now_ms ? max_value : now_ms + timeout_ms;
}

std::string hex_encode(std::string_view text) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(text.size() * 2);
    for (const char ch : text) {
        const auto byte = static_cast<unsigned char>(ch);
        result.push_back(digits[byte >> 4]);
        result.push_back(digits[byte & 0x0f]);
    }
    return result;
}

int hex_digit(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

bool hex_decode(std::string_view encoded, std::string& result) {
    if (encoded.empty() || encoded.size() % 2 != 0) {
        return false;
    }

    result.clear();
    result.reserve(encoded.size() / 2);
    for (std::size_t i = 0; i < encoded.size(); i += 2) {
        const int high = hex_digit(encoded[i]);
        const int low = hex_digit(encoded[i + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        result.push_back(static_cast<char>((high << 4) | low));
    }
    return !result.empty();
}

std::vector<std::string_view> split_fields(std::string_view line) {
    std::vector<std::string_view> result;
    std::size_t pos = 0;
    while (pos < line.size()) {
        while (pos < line.size() && (line[pos] == ' ' || line[pos] == '\t')) {
            ++pos;
        }
        if (pos == line.size()) {
            break;
        }
        const std::size_t start = pos;
        while (pos < line.size() && line[pos] != ' ' && line[pos] != '\t') {
            ++pos;
        }
        result.emplace_back(line.data() + start, pos - start);
    }
    return result;
}

template <typename T>
bool parse_unsigned(std::string_view token, T& value) {
    static_assert(std::numeric_limits<T>::is_integer);
    static_assert(!std::numeric_limits<T>::is_signed);
    if (token.empty()) {
        return false;
    }
    T parsed{};
    const auto result = std::from_chars(token.data(), token.data() + token.size(), parsed);
    if (result.ec != std::errc{} || result.ptr != token.data() + token.size()) {
        return false;
    }
    value = parsed;
    return true;
}

bool parse_utterance(const std::vector<std::string_view>& fields, Utterance& utterance) {
    if (fields.size() != 5 || fields[0] != "U") {
        return false;
    }

    std::uint64_t id = 0;
    std::uint64_t risky = 0;
    std::uint64_t confirmed = 0;
    std::string transcript;
    if (!parse_unsigned(fields[1], id) || id == 0 ||
        !parse_unsigned(fields[2], risky) || risky > 1 ||
        !parse_unsigned(fields[3], confirmed) || confirmed > 1 ||
        !hex_decode(fields[4], transcript)) {
        return false;
    }

    utterance = Utterance{id, std::move(transcript), risky != 0, confirmed != 0};
    return true;
}

} // namespace

Session::Session(Config config) : config_(config) {
    if (config_.confirmation_timeout_ms == 0 || config_.listening_timeout_ms == 0) {
        throw std::invalid_argument("voice conversation timeouts must be nonzero");
    }
}

State Session::state() const noexcept {
    return state_;
}

const Config& Session::config() const noexcept {
    return config_;
}

const std::deque<Utterance>& Session::queued() const noexcept {
    return queue_;
}

const Utterance* Session::current() const noexcept {
    return current_ ? &*current_ : nullptr;
}

const std::vector<HistoryItem>& Session::history() const noexcept {
    return history_;
}

std::uint32_t Session::reprompt_count() const noexcept {
    return reprompt_count_;
}

bool Session::press_to_talk(std::uint64_t now_ms) {
    tick(now_ms);
    if (state_ == State::Listening) {
        return false;
    }

    if (state_ == State::Processing || state_ == State::AwaitingConfirmation) {
        archive_current(Outcome::Interrupted);
    }

    state_ = State::Listening;
    deadline_ms_ = add_timeout(now_ms, config_.listening_timeout_ms);
    reprompt_count_ = 0;
    return true;
}

bool Session::release_to_talk(std::string transcript, bool risky, std::uint64_t now_ms) {
    if (state_ != State::Listening) {
        return false;
    }
    if (now_ms >= deadline_ms_) {
        tick(now_ms);
        return false;
    }
    if (transcript.empty() || next_id_ == std::numeric_limits<std::uint64_t>::max()) {
        return false;
    }

    queue_.push_back(Utterance{next_id_++, std::move(transcript), risky, false});
    state_ = State::Queued;
    deadline_ms_ = 0;
    reprompt_count_ = 0;
    return true;
}

bool Session::begin_next(std::uint64_t now_ms) {
    if (state_ != State::Queued || queue_.empty() || current_) {
        return false;
    }

    current_.emplace(std::move(queue_.front()));
    queue_.pop_front();
    reprompt_count_ = 0;

    if (current_->risky) {
        state_ = State::AwaitingConfirmation;
        deadline_ms_ = add_timeout(now_ms, config_.confirmation_timeout_ms);
    } else {
        state_ = State::Processing;
        deadline_ms_ = 0;
    }
    return true;
}

bool Session::confirm(bool accepted, std::uint64_t now_ms) {
    if (state_ != State::AwaitingConfirmation) {
        return false;
    }

    tick(now_ms);
    if (state_ != State::AwaitingConfirmation || !current_) {
        return false;
    }

    deadline_ms_ = 0;
    reprompt_count_ = 0;
    if (accepted) {
        current_->confirmed = true;
        state_ = State::Processing;
    } else {
        archive_current(Outcome::Rejected);
        settle_after_turn();
    }
    return true;
}

bool Session::complete_current() {
    if (state_ != State::Processing || !current_) {
        return false;
    }
    archive_current(Outcome::Completed);
    settle_after_turn();
    return true;
}

bool Session::cancel() {
    if (state_ == State::Idle || state_ == State::Completed ||
        state_ == State::Cancelled || state_ == State::TimedOut) {
        return false;
    }

    archive_current(Outcome::Cancelled);
    while (!queue_.empty()) {
        history_.push_back(HistoryItem{std::move(queue_.front()), Outcome::Cancelled});
        queue_.pop_front();
    }
    state_ = State::Cancelled;
    deadline_ms_ = 0;
    reprompt_count_ = 0;
    return true;
}

TickResult Session::tick(std::uint64_t now_ms) {
    if (state_ == State::Listening && now_ms >= deadline_ms_) {
        state_ = queue_.empty() ? State::TimedOut : State::Queued;
        deadline_ms_ = 0;
        reprompt_count_ = 0;
        return TickResult::ListeningTimedOut;
    }

    if (state_ == State::AwaitingConfirmation && now_ms >= deadline_ms_) {
        if (reprompt_count_ < config_.max_reprompts) {
            ++reprompt_count_;
            deadline_ms_ = add_timeout(now_ms, config_.confirmation_timeout_ms);
            return TickResult::ConfirmationReprompted;
        }

        archive_current(Outcome::TimedOut);
        // Coordinator fix: terminal confirmation timeout reports TimedOut.
        state_ = queue_.empty() ? State::TimedOut : State::Queued;
        deadline_ms_ = 0;
        reprompt_count_ = 0;
        return TickResult::ConfirmationTimedOut;
    }

    return TickResult::None;
}

void Session::archive_current(Outcome outcome) {
    if (current_) {
        history_.push_back(HistoryItem{std::move(*current_), outcome});
        current_.reset();
    }
}

void Session::settle_after_turn() {
    state_ = queue_.empty() ? State::Completed : State::Queued;
    deadline_ms_ = 0;
    reprompt_count_ = 0;
}

std::string Session::encode() const {
    std::ostringstream out;
    out << "LVC1\n";
    out << "S " << static_cast<unsigned int>(state_) << '\n';
    out << "C " << config_.confirmation_timeout_ms << ' '
        << config_.listening_timeout_ms << ' ' << config_.max_reprompts << '\n';
    out << "N " << next_id_ << '\n';
    out << "R " << reprompt_count_ << '\n';
    out << "D " << deadline_ms_ << '\n';
    out << "Q " << queue_.size() << '\n';
    for (const auto& utterance : queue_) {
        out << "U " << utterance.id << ' ' << (utterance.risky ? 1 : 0) << ' '
            << (utterance.confirmed ? 1 : 0) << ' ' << hex_encode(utterance.transcript) << '\n';
    }
    out << "A " << (current_ ? 1 : 0) << '\n';
    if (current_) {
        out << "U " << current_->id << ' ' << (current_->risky ? 1 : 0) << ' '
            << (current_->confirmed ? 1 : 0) << ' ' << hex_encode(current_->transcript) << '\n';
    }
    out << "H " << history_.size() << '\n';
    for (const auto& item : history_) {
        out << "H " << static_cast<unsigned int>(item.outcome) << ' '
            << item.utterance.id << ' ' << (item.utterance.risky ? 1 : 0) << ' '
            << (item.utterance.confirmed ? 1 : 0) << ' '
            << hex_encode(item.utterance.transcript) << '\n';
    }
    return out.str();
}

bool Session::valid_invariants() const {
    if (config_.confirmation_timeout_ms == 0 || config_.listening_timeout_ms == 0 ||
        next_id_ == 0) {
        return false;
    }

    switch (state_) {
    case State::Idle:
        if (current_ || !queue_.empty() || deadline_ms_ != 0 || reprompt_count_ != 0) {
            return false;
        }
        break;
    case State::Listening:
        if (current_ || deadline_ms_ == 0 || reprompt_count_ != 0) {
            return false;
        }
        break;
    case State::Queued:
        if (current_ || queue_.empty() || deadline_ms_ != 0 || reprompt_count_ != 0) {
            return false;
        }
        break;
    case State::Processing:
        if (!current_ || deadline_ms_ != 0 || reprompt_count_ != 0 ||
            (current_->risky && !current_->confirmed)) {
            return false;
        }
        break;
    case State::AwaitingConfirmation:
        if (!current_ || !current_->risky || current_->confirmed ||
            deadline_ms_ == 0 || reprompt_count_ > config_.max_reprompts) {
            return false;
        }
        break;
    case State::Completed:
    case State::Cancelled:
    case State::TimedOut:
        if (current_ || !queue_.empty() || deadline_ms_ != 0 || reprompt_count_ != 0) {
            return false;
        }
        break;
    }

    std::set<std::uint64_t> ids;
    std::uint64_t max_id = 0;
    const auto register_utterance = [&ids, &max_id](const Utterance& utterance) {
        if (utterance.id == 0 || utterance.transcript.empty() ||
            (utterance.confirmed && !utterance.risky) ||
            !ids.insert(utterance.id).second) {
            return false;
        }
        max_id = std::max(max_id, utterance.id);
        return true;
    };

    for (const auto& utterance : queue_) {
        if (utterance.confirmed || !register_utterance(utterance)) {
            return false;
        }
    }
    if (current_ && !register_utterance(*current_)) {
        return false;
    }
    for (const auto& item : history_) {
        if (!register_utterance(item.utterance)) {
            return false;
        }
    }
    return next_id_ > max_id;
}

std::optional<Session> Session::decode(std::string_view encoded) {
    std::istringstream input{std::string(encoded)};
    std::string line;
    const auto read_line = [&input, &line]() {
        return static_cast<bool>(std::getline(input, line)) &&
               line.find('\r') == std::string::npos;
    };

    if (!read_line() || line != "LVC1") {
        return std::nullopt;
    }

    std::uint64_t state_value = 0;
    auto fields = read_line() ? split_fields(line) : std::vector<std::string_view>{};
    if (fields.size() != 2 || fields[0] != "S" ||
        !parse_unsigned(fields[1], state_value) ||
        state_value > static_cast<std::uint64_t>(State::TimedOut)) {
        return std::nullopt;
    }
    const State state = static_cast<State>(state_value);

    std::uint64_t confirmation_timeout = 0;
    std::uint64_t listening_timeout = 0;
    std::uint64_t max_reprompts = 0;
    fields = read_line() ? split_fields(line) : std::vector<std::string_view>{};
    if (fields.size() != 4 || fields[0] != "C" ||
        !parse_unsigned(fields[1], confirmation_timeout) ||
        !parse_unsigned(fields[2], listening_timeout) ||
        !parse_unsigned(fields[3], max_reprompts) ||
        confirmation_timeout == 0 || listening_timeout == 0 ||
        max_reprompts > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }

    Config config{confirmation_timeout, listening_timeout,
                  static_cast<std::uint32_t>(max_reprompts)};
    Session session(config);
    session.state_ = state;

    fields = read_line() ? split_fields(line) : std::vector<std::string_view>{};
    if (fields.size() != 2 || fields[0] != "N" ||
        !parse_unsigned(fields[1], session.next_id_)) {
        return std::nullopt;
    }

    std::uint64_t reprompt_count = 0;
    fields = read_line() ? split_fields(line) : std::vector<std::string_view>{};
    if (fields.size() != 2 || fields[0] != "R" ||
        !parse_unsigned(fields[1], reprompt_count) ||
        reprompt_count > std::numeric_limits<std::uint32_t>::max()) {
        return std::nullopt;
    }
    session.reprompt_count_ = static_cast<std::uint32_t>(reprompt_count);

    fields = read_line() ? split_fields(line) : std::vector<std::string_view>{};
    if (fields.size() != 2 || fields[0] != "D" ||
        !parse_unsigned(fields[1], session.deadline_ms_)) {
        return std::nullopt;
    }

    std::uint64_t queue_count = 0;
    fields = read_line() ? split_fields(line) : std::vector<std::string_view>{};
    if (fields.size() != 2 || fields[0] != "Q" ||
        !parse_unsigned(fields[1], queue_count) || queue_count > encoded.size()) {
        return std::nullopt;
    }
    for (std::uint64_t i = 0; i < queue_count; ++i) {
        Utterance utterance;
        if (!read_line() || !parse_utterance(split_fields(line), utterance)) {
            return std::nullopt;
        }
        session.queue_.push_back(std::move(utterance));
    }

    std::uint64_t has_current = 0;
    fields = read_line() ? split_fields(line) : std::vector<std::string_view>{};
    if (fields.size() != 2 || fields[0] != "A" ||
        !parse_unsigned(fields[1], has_current) || has_current > 1) {
        return std::nullopt;
    }
    if (has_current != 0) {
        Utterance utterance;
        if (!read_line() || !parse_utterance(split_fields(line), utterance)) {
            return std::nullopt;
        }
        session.current_ = std::move(utterance);
    }

    std::uint64_t history_count = 0;
    fields = read_line() ? split_fields(line) : std::vector<std::string_view>{};
    if (fields.size() != 2 || fields[0] != "H" ||
        !parse_unsigned(fields[1], history_count) || history_count > encoded.size()) {
        return std::nullopt;
    }
    for (std::uint64_t i = 0; i < history_count; ++i) {
        if (!read_line()) {
            return std::nullopt;
        }
        fields = split_fields(line);
        std::uint64_t outcome_value = 0;
        std::uint64_t id = 0;
        std::uint64_t risky = 0;
        std::uint64_t confirmed = 0;
        std::string transcript;
        if (fields.size() != 6 || fields[0] != "H" ||
            !parse_unsigned(fields[1], outcome_value) ||
            outcome_value > static_cast<std::uint64_t>(Outcome::Cancelled) ||
            !parse_unsigned(fields[2], id) || id == 0 ||
            !parse_unsigned(fields[3], risky) || risky > 1 ||
            !parse_unsigned(fields[4], confirmed) || confirmed > 1 ||
            !hex_decode(fields[5], transcript)) {
            return std::nullopt;
        }

        Utterance utterance{id, std::move(transcript), risky != 0, confirmed != 0};
        session.history_.push_back(
            HistoryItem{std::move(utterance), static_cast<Outcome>(outcome_value)});
    }

    if (std::getline(input, line) || !session.valid_invariants()) {
        return std::nullopt;
    }
    return session;
}

} // namespace lumen::voiceconv

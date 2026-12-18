#include "lumen/macrorec/macrorec.hpp"

#include <algorithm>
#include <charconv>
#include <limits>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

namespace lumen::macrorec {
namespace {

constexpr std::string_view kMagic = "LUMEN-MACROREC-1";

void clear_error(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

bool fail(std::string* error, const char* message) {
    if (error != nullptr) {
        *error = message;
    }
    return false;
}

bool is_ascii_alnum(char value) {
    return (value >= 'a' && value <= 'z') ||
           (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9');
}

char ascii_lower(char value) {
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value - 'A' + 'a');
    }
    return value;
}

bool forbidden_token(std::string_view token) {
    return token == "tx" || token.ends_with("tx") ||
           token == "rdm" || token.starts_with("rdm") ||
           token.starts_with("laser") || token.starts_with("transmit");
}

bool forbidden_text(std::string_view text) {
    std::string token;
    std::string previous;
    std::string compact;

    const auto finish_token = [&]() {
        if (token.empty()) {
            return false;
        }
        if (forbidden_token(token) ||
            (previous == "blackout" && token == "bypass") ||
            (previous == "bypass" && token == "blackout")) {
            return true;
        }
        previous = token;
        token.clear();
        return false;
    };

    for (const char raw : text) {
        if (is_ascii_alnum(raw)) {
            const char lowered = ascii_lower(raw);
            token.push_back(lowered);
            compact.push_back(lowered);
        } else if (finish_token()) {
            return true;
        }
    }

    if (finish_token()) {
        return true;
    }

    return compact.find("blackoutbypass") != std::string::npos ||
           compact.find("bypassblackout") != std::string::npos;
}

bool has_command_atom(std::string_view command) {
    for (const char value : command) {
        if (is_ascii_alnum(value)) {
            return true;
        }
    }
    return false;
}

template <typename Unsigned>
bool parse_decimal(std::string_view text, Unsigned& output) {
    static_assert(std::numeric_limits<Unsigned>::is_integer);
    static_assert(!std::numeric_limits<Unsigned>::is_signed);

    if (text.empty()) {
        return false;
    }

    Unsigned parsed{};
    const char* const begin = text.data();
    const char* const end = begin + text.size();
    const auto result = std::from_chars(begin, end, parsed);
    if (result.ec != std::errc{} || result.ptr != end) {
        return false;
    }

    output = parsed;
    return true;
}

bool read_line(std::string_view input,
               std::size_t& cursor,
               std::string_view& line) {
    if (cursor > input.size()) {
        return false;
    }

    const std::size_t newline = input.find('\n', cursor);
    if (newline == std::string_view::npos) {
        return false;
    }

    line = input.substr(cursor, newline - cursor);
    cursor = newline + 1U;
    return true;
}

bool read_blob(std::string_view input,
               std::size_t& cursor,
               std::string& output) {
    std::string_view length_line;
    std::size_t length{};
    if (!read_line(input, cursor, length_line) ||
        !parse_decimal(length_line, length) ||
        length > input.size() - cursor) {
        return false;
    }

    output.assign(input.substr(cursor, length));
    cursor += length;
    if (cursor >= input.size() || input[cursor] != '\n') {
        return false;
    }
    ++cursor;
    return true;
}

void append_decimal(std::string& output, std::uint64_t value) {
    output += std::to_string(value);
    output.push_back('\n');
}

void append_blob(std::string& output, std::string_view value) {
    append_decimal(output, value.size());
    output.append(value);
    output.push_back('\n');
}

}  // namespace

bool SafetyFilter::accepts(const CommandIntent& intent) {
    return validate(intent, nullptr);
}

bool SafetyFilter::validate(const CommandIntent& intent, std::string* error) {
    clear_error(error);

    if (!has_command_atom(intent.command)) {
        return fail(error, "command must contain an alphanumeric name");
    }
    if (forbidden_text(intent.command) || forbidden_text(intent.payload)) {
        return fail(error, "intent rejected by demo safety filter");
    }

    return true;
}

bool Macro::record(std::uint64_t timestamp_ms,
                   std::string command,
                   std::string payload,
                   std::string* error) {
    CommandIntent intent{timestamp_ms, std::move(command), std::move(payload)};
    return insert(steps_.size(), std::move(intent), error);
}

bool Macro::insert(std::size_t index,
                   CommandIntent intent,
                   std::string* error) {
    clear_error(error);
    if (index > steps_.size()) {
        return fail(error, "insert index out of range");
    }
    if (!SafetyFilter::validate(intent, error)) {
        return false;
    }

    steps_.insert(steps_.begin() + static_cast<std::ptrdiff_t>(index),
                  std::move(intent));
    return true;
}

bool Macro::erase(std::size_t index, std::string* error) {
    clear_error(error);
    if (index >= steps_.size()) {
        return fail(error, "erase index out of range");
    }

    steps_.erase(steps_.begin() + static_cast<std::ptrdiff_t>(index));
    return true;
}

bool Macro::reorder(std::size_t from,
                    std::size_t to,
                    std::string* error) {
    clear_error(error);
    if (from >= steps_.size() || to >= steps_.size()) {
        return fail(error, "reorder index out of range");
    }
    if (from == to) {
        return true;
    }

    auto begin = steps_.begin();
    if (from < to) {
        std::rotate(begin + static_cast<std::ptrdiff_t>(from),
                    begin + static_cast<std::ptrdiff_t>(from + 1U),
                    begin + static_cast<std::ptrdiff_t>(to + 1U));
    } else {
        std::rotate(begin + static_cast<std::ptrdiff_t>(to),
                    begin + static_cast<std::ptrdiff_t>(from),
                    begin + static_cast<std::ptrdiff_t>(from + 1U));
    }
    return true;
}

bool Macro::retime(std::size_t index,
                   std::uint64_t timestamp_ms,
                   std::string* error) {
    clear_error(error);
    if (index >= steps_.size()) {
        return fail(error, "retime index out of range");
    }

    steps_[index].timestamp_ms = timestamp_ms;
    return true;
}

const std::vector<CommandIntent>& Macro::steps() const noexcept {
    return steps_;
}

std::size_t Macro::size() const noexcept {
    return steps_.size();
}

bool Macro::empty() const noexcept {
    return steps_.empty();
}

std::vector<PlaybackEvent> Macro::playback_plan(
    std::size_t loop_count) const {
    if (loop_count == 0U) {
        throw std::invalid_argument("loop_count must be positive");
    }

    std::vector<PlaybackEvent> plan;
    if (steps_.empty()) {
        return plan;
    }
    if (loop_count > plan.max_size() / steps_.size()) {
        throw std::length_error("playback plan is too large");
    }

    std::vector<std::uint64_t> offsets;
    offsets.reserve(steps_.size());
    offsets.push_back(0U);

    for (std::size_t index = 1U; index < steps_.size(); ++index) {
        const std::uint64_t previous = steps_[index - 1U].timestamp_ms;
        const std::uint64_t current = steps_[index].timestamp_ms;
        const std::uint64_t delay = current > previous ? current - previous : 0U;
        const std::uint64_t offset = offsets.back();
        if (offset > std::numeric_limits<std::uint64_t>::max() - delay) {
            throw std::overflow_error("playback timestamp overflow");
        }
        offsets.push_back(offset + delay);
    }

    const std::uint64_t span = offsets.back();
    if (span == std::numeric_limits<std::uint64_t>::max()) {
        throw std::overflow_error("playback loop duration overflow");
    }
    const std::uint64_t loop_duration = span + 1U;

    plan.reserve(loop_count * steps_.size());
    for (std::size_t loop = 0U; loop < loop_count; ++loop) {
        const std::uint64_t loop_number = static_cast<std::uint64_t>(loop);
        if (static_cast<std::size_t>(loop_number) != loop ||
            loop_number >
                std::numeric_limits<std::uint64_t>::max() / loop_duration) {
            throw std::overflow_error("playback loop offset overflow");
        }
        const std::uint64_t base = loop_number * loop_duration;

        for (std::size_t index = 0U; index < steps_.size(); ++index) {
            if (base > std::numeric_limits<std::uint64_t>::max() -
                           offsets[index]) {
                throw std::overflow_error("playback event timestamp overflow");
            }
            plan.push_back(
                PlaybackEvent{loop, index, base + offsets[index], steps_[index]});
        }
    }

    return plan;
}

std::string Macro::encode() const {
    std::string encoded;
    encoded.append(kMagic);
    encoded.push_back('\n');
    append_decimal(encoded, steps_.size());

    for (const CommandIntent& intent : steps_) {
        append_decimal(encoded, intent.timestamp_ms);
        append_blob(encoded, intent.command);
        append_blob(encoded, intent.payload);
    }

    return encoded;
}

bool Macro::decode(std::string_view encoded,
                   Macro& output,
                   std::string* error) {
    clear_error(error);
    const auto reject = [error](const char* message) {
        return fail(error, message);
    };

    std::size_t cursor = 0U;
    std::string_view line;
    if (!read_line(encoded, cursor, line) || line != kMagic) {
        return reject("invalid macro header");
    }

    std::size_t count{};
    if (!read_line(encoded, cursor, line) || !parse_decimal(line, count)) {
        return reject("invalid macro step count");
    }

    constexpr std::size_t minimum_encoded_step_size = 8U;
    if (count > (encoded.size() - cursor) / minimum_encoded_step_size) {
        return reject("macro step count exceeds encoded data");
    }

    Macro decoded;
    decoded.steps_.reserve(count);

    for (std::size_t index = 0U; index < count; ++index) {
        std::uint64_t timestamp_ms{};
        std::string command;
        std::string payload;

        if (!read_line(encoded, cursor, line) ||
            !parse_decimal(line, timestamp_ms)) {
            return reject("invalid step timestamp");
        }
        if (!read_blob(encoded, cursor, command)) {
            return reject("invalid command field");
        }
        if (!read_blob(encoded, cursor, payload)) {
            return reject("invalid payload field");
        }

        CommandIntent intent{
            timestamp_ms, std::move(command), std::move(payload)};
        if (!SafetyFilter::validate(intent, error)) {
            return false;
        }
        decoded.steps_.push_back(std::move(intent));
    }

    if (cursor != encoded.size()) {
        return reject("trailing data after macro steps");
    }

    output = std::move(decoded);
    return true;
}

}  // namespace lumen::macrorec

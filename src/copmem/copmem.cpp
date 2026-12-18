#include "lumen/copmem/copmem.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <locale>
#include <set>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>

namespace lumen::copmem {
namespace {

constexpr double kDefaultHalfLifeSeconds = 2592000.0;

bool valid_confidence(double confidence) {
    return std::isfinite(confidence) && confidence >= 0.0 && confidence <= 1.0;
}

bool ascii_space(unsigned char value) {
    return value == ' ' || value == '\t' || value == '\n' ||
           value == '\r' || value == '\f' || value == '\v';
}

bool ascii_alnum(unsigned char value) {
    return (value >= 'a' && value <= 'z') ||
           (value >= 'A' && value <= 'Z') ||
           (value >= '0' && value <= '9');
}

char ascii_lower(unsigned char value) {
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value + ('a' - 'A'));
    }
    return static_cast<char>(value);
}

bool privacy_safe(
    std::string_view key,
    std::string_view value,
    std::string_view source) {
    std::string compact;
    compact.reserve(key.size() + value.size() + source.size());

    const auto append_compact = [&compact](std::string_view input) {
        for (const char raw : input) {
            const auto ch = static_cast<unsigned char>(raw);
            if (ascii_alnum(ch)) {
                compact.push_back(ascii_lower(ch));
            }
        }
    };

    append_compact(key);
    compact.push_back(' ');
    append_compact(value);
    compact.push_back(' ');
    append_compact(source);

    constexpr std::array<std::string_view, 11> markers{
        "password", "passwd", "pwd", "secret", "token", "apikey",
        "accesstoken", "refreshtoken", "clientsecret", "privatekey",
        "bearer"
    };

    for (const auto marker : markers) {
        if (compact.find(marker) != std::string::npos) {
            return false;
        }
    }
    return true;
}

char kind_code(Kind kind) {
    switch (kind) {
    case Kind::fact:
        return 'F';
    case Kind::preference:
        return 'P';
    case Kind::decision:
        return 'D';
    }
    return '\0';
}

std::optional<Kind> parse_kind(std::string_view code) {
    if (code == "F") {
        return Kind::fact;
    }
    if (code == "P") {
        return Kind::preference;
    }
    if (code == "D") {
        return Kind::decision;
    }
    return std::nullopt;
}

template <typename Integer>
bool parse_integer(std::string_view text, Integer& result) {
    if (text.empty()) {
        return false;
    }
    const auto parsed = std::from_chars(
        text.data(), text.data() + text.size(), result);
    return parsed.ec == std::errc{} &&
           parsed.ptr == text.data() + text.size();
}

bool parse_real(std::string_view text, double& result) {
    if (text.empty()) {
        return false;
    }
    std::istringstream input{std::string(text)};
    input.imbue(std::locale::classic());
    input >> result;
    if (!input || !std::isfinite(result)) {
        return false;
    }
    input >> std::ws;
    return input.eof();
}

std::string hex_encode(std::string_view input) {
    constexpr char digits[] = "0123456789abcdef";
    std::string output;
    output.reserve(input.size() * 2);
    for (const char raw : input) {
        const auto value = static_cast<unsigned char>(raw);
        output.push_back(digits[value >> 4]);
        output.push_back(digits[value & 0x0f]);
    }
    return output;
}

int hex_value(char value) {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    return -1;
}

bool hex_decode(std::string_view input, std::string& output) {
    if (input.size() % 2 != 0) {
        return false;
    }
    output.clear();
    output.reserve(input.size() / 2);
    for (std::size_t index = 0; index < input.size(); index += 2) {
        const int high = hex_value(input[index]);
        const int low = hex_value(input[index + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        output.push_back(static_cast<char>((high << 4) | low));
    }
    return true;
}

bool read_line(std::string_view input, std::size_t& position,
               std::string_view& line) {
    if (position >= input.size()) {
        return false;
    }
    const std::size_t newline = input.find('\n', position);
    if (newline == std::string_view::npos) {
        line = input.substr(position);
        position = input.size();
    } else {
        line = input.substr(position, newline - position);
        position = newline + 1;
    }
    return true;
}

bool split_record(
    std::string_view line,
    std::array<std::string_view, 10>& fields) {
    std::size_t start = 0;
    for (std::size_t index = 0; index < fields.size(); ++index) {
        const std::size_t tab = line.find('\t', start);
        if (index + 1 < fields.size() && tab == std::string_view::npos) {
            return false;
        }
        if (index + 1 == fields.size() && tab != std::string_view::npos) {
            return false;
        }
        const std::size_t end =
            tab == std::string_view::npos ? line.size() : tab;
        fields[index] = line.substr(start, end - start);
        start = end + 1;
    }
    return true;
}

std::set<std::string> terms(std::string_view text) {
    std::set<std::string> output;
    std::string current;
    for (const char raw : text) {
        const auto ch = static_cast<unsigned char>(raw);
        if (ascii_alnum(ch)) {
            current.push_back(ascii_lower(ch));
        } else if (!current.empty()) {
            output.insert(std::move(current));
            current.clear();
        }
    }
    if (!current.empty()) {
        output.insert(std::move(current));
    }
    return output;
}

std::string canonical_key(std::string_view key) {
    std::string output;
    output.reserve(key.size());
    bool pending_space = false;

    for (const char raw : key) {
        const auto ch = static_cast<unsigned char>(raw);
        if (ascii_space(ch)) {
            pending_space = !output.empty();
            continue;
        }
        if (pending_space) {
            output.push_back(' ');
            pending_space = false;
        }
        output.push_back(ascii_lower(ch));
    }
    return output;
}

bool expired(const Memory& memory, std::int64_t now) {
    return memory.expires_at.has_value() && now >= *memory.expires_at;
}

} // namespace

Store::Store(double half_life_seconds)
    : half_life_seconds_(
          std::isfinite(half_life_seconds) && half_life_seconds > 0.0
              ? half_life_seconds
              : kDefaultHalfLifeSeconds) {}

std::optional<std::uint64_t> Store::remember(
    Kind kind,
    std::string_view key,
    std::string_view value,
    std::string_view source,
    std::int64_t timestamp,
    double confidence,
    std::optional<std::int64_t> expires_at) {
    if (kind_code(kind) == '\0' || canonical_key(key).empty() ||
        value.empty() || source.empty() || !valid_confidence(confidence) ||
        (expires_at.has_value() && *expires_at <= timestamp) ||
        !privacy_safe(key, value, source) || next_id_ == 0) {
        return std::nullopt;
    }

    Memory memory;
    memory.id = next_id_;
    memory.kind = kind;
    memory.key = std::string(key);
    memory.value = std::string(value);
    memory.source = std::string(source);
    memory.timestamp = timestamp;
    memory.confidence = confidence;
    memory.expires_at = expires_at;
    memories_.push_back(std::move(memory));

    if (next_id_ == UINT64_MAX) {
        next_id_ = 0;
    } else {
        ++next_id_;
    }
    return memories_.back().id;
}

bool Store::correct(
    std::uint64_t id,
    std::string_view value,
    std::string_view source,
    std::int64_t timestamp,
    double confidence) {
    if (value.empty() || source.empty() || !valid_confidence(confidence)) {
        return false;
    }

    const auto found = std::find_if(
        memories_.begin(), memories_.end(),
        [id](const Memory& memory) { return memory.id == id; });
    if (found == memories_.end() || timestamp < found->timestamp ||
        !privacy_safe(found->key, value, source)) {
        return false;
    }

    found->value = std::string(value);
    found->source = std::string(source);
    found->timestamp = timestamp;
    found->confidence = confidence;
    found->corrected = true;
    return true;
}

std::vector<RecallResult> Store::recall(
    std::string_view query,
    std::string_view context,
    std::int64_t now,
    std::size_t limit) const {
    std::vector<RecallResult> output;
    if (limit == 0) {
        return output;
    }

    const std::set<std::string> query_terms = terms(query);
    const std::set<std::string> context_terms = terms(context);
    if (query_terms.empty() && context_terms.empty()) {
        return output;
    }

    const double denominator =
        2.0 * static_cast<double>(query_terms.size()) +
        static_cast<double>(context_terms.size());

    for (const Memory& memory : memories_) {
        if (expired(memory, now)) {
            continue;
        }

        const std::string key = canonical_key(memory.key);
        bool superseded = false;
        for (const Memory& other : memories_) {
            if (!other.corrected || other.kind != memory.kind ||
                canonical_key(other.key) != key) {
                continue;
            }
            if (other.timestamp > memory.timestamp ||
                (other.timestamp == memory.timestamp && other.id > memory.id)) {
                superseded = true;
                break;
            }
        }
        if (superseded) {
            continue;
        }

        std::set<std::string> memory_terms = terms(memory.key);
        const std::set<std::string> value_terms = terms(memory.value);
        memory_terms.insert(value_terms.begin(), value_terms.end());

        std::size_t matched = 0;
        for (const std::string& term : query_terms) {
            if (memory_terms.contains(term)) {
                matched += 2;
            }
        }
        for (const std::string& term : context_terms) {
            if (memory_terms.contains(term)) {
                ++matched;
            }
        }
        if (matched == 0) {
            continue;
        }

        const double age =
            now > memory.timestamp
                ? static_cast<double>(now) -
                      static_cast<double>(memory.timestamp)
                : 0.0;
        const double decay =
            half_life_seconds_ / (half_life_seconds_ + age);
        const double relevance =
            static_cast<double>(matched) / denominator;

        output.push_back(
            RecallResult{memory, memory.confidence * decay * relevance});
    }

    std::sort(
        output.begin(), output.end(),
        [](const RecallResult& left, const RecallResult& right) {
            if (left.score != right.score) {
                return left.score > right.score;
            }
            if (left.memory.timestamp != right.memory.timestamp) {
                return left.memory.timestamp > right.memory.timestamp;
            }
            return left.memory.id < right.memory.id;
        });

    if (output.size() > limit) {
        output.resize(limit);
    }
    return output;
}

std::size_t Store::expire(std::int64_t now) {
    const std::size_t before = memories_.size();
    memories_.erase(
        std::remove_if(
            memories_.begin(), memories_.end(),
            [now](const Memory& memory) { return expired(memory, now); }),
        memories_.end());
    return before - memories_.size();
}

std::string Store::encode() const {
    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << "LUMEN_COPMEM_1\nH\t"
           << std::setprecision(17) << half_life_seconds_ << '\n';

    for (const Memory& memory : memories_) {
        output << "M\t" << memory.id << '\t' << kind_code(memory.kind)
               << '\t' << memory.timestamp << '\t'
               << std::setprecision(17) << memory.confidence << '\t';
        if (memory.expires_at.has_value()) {
            output << *memory.expires_at;
        } else {
            output << '-';
        }
        output << '\t' << (memory.corrected ? '1' : '0') << '\t'
               << hex_encode(memory.key) << '\t'
               << hex_encode(memory.value) << '\t'
               << hex_encode(memory.source) << '\n';
    }
    return output.str();
}

std::optional<Store> Store::decode(std::string_view data) {
    std::size_t position = 0;
    std::string_view line;
    if (!read_line(data, position, line) || line != "LUMEN_COPMEM_1") {
        return std::nullopt;
    }
    if (!read_line(data, position, line) || line.substr(0, 2) != "H\t") {
        return std::nullopt;
    }

    double half_life = 0.0;
    if (!parse_real(line.substr(2), half_life) ||
        !std::isfinite(half_life) || half_life <= 0.0) {
        return std::nullopt;
    }

    Store store(half_life);
    std::set<std::uint64_t> seen_ids;
    while (read_line(data, position, line)) {
        std::array<std::string_view, 10> fields{};
        if (!split_record(line, fields) || fields[0] != "M") {
            return std::nullopt;
        }

        Memory memory;
        if (!parse_integer(fields[1], memory.id) || memory.id == 0 ||
            !parse_integer(fields[3], memory.timestamp) ||
            !parse_real(fields[4], memory.confidence) ||
            !valid_confidence(memory.confidence)) {
            return std::nullopt;
        }

        const auto parsed_kind = parse_kind(fields[2]);
        if (!parsed_kind.has_value()) {
            return std::nullopt;
        }
        memory.kind = *parsed_kind;

        if (fields[5] != "-") {
            std::int64_t expiry = 0;
            if (!parse_integer(fields[5], expiry) ||
                expiry <= memory.timestamp) {
                return std::nullopt;
            }
            memory.expires_at = expiry;
        }

        if (fields[6] == "1") {
            memory.corrected = true;
        } else if (fields[6] != "0") {
            return std::nullopt;
        }

        if (!hex_decode(fields[7], memory.key) ||
            !hex_decode(fields[8], memory.value) ||
            !hex_decode(fields[9], memory.source) ||
            canonical_key(memory.key).empty() || memory.value.empty() ||
            memory.source.empty() ||
            !privacy_safe(memory.key, memory.value, memory.source) ||
            !seen_ids.insert(memory.id).second) {
            return std::nullopt;
        }

        if (memory.id >= store.next_id_) {
            store.next_id_ =
                memory.id == UINT64_MAX ? 0 : memory.id + 1;
        }
        store.memories_.push_back(std::move(memory));
    }

    return std::optional<Store>{std::move(store)};
}

std::size_t Store::size() const noexcept {
    return memories_.size();
}

const std::vector<Memory>& Store::memories() const noexcept {
    return memories_;
}

double Store::half_life_seconds() const noexcept {
    return half_life_seconds_;
}

} // namespace lumen::copmem

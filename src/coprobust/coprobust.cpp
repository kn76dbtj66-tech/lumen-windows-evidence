#include "lumen/coprobust/coprobust.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace lumen::coprobust {
namespace {

constexpr std::size_t kMaxSuggestions = 256U;
constexpr std::size_t kMaxIdBytes = 128U;
constexpr std::size_t kMaxTextBytes = 4096U;
constexpr std::size_t kMaxEncodedBytes = 3U * 1024U * 1024U;
constexpr std::size_t kMaxMutationInputBytes = 64U * 1024U;
constexpr std::size_t kMaxMutationCases = 512U;

static_assert(sizeof(double) == sizeof(std::uint64_t));

bool next_line(
    std::string_view input,
    std::size_t& offset,
    std::string_view& line) noexcept {
    if (offset >= input.size()) {
        return false;
    }
    const std::size_t end = input.find('\n', offset);
    if (end == std::string_view::npos) {
        return false;
    }
    line = input.substr(offset, end - offset);
    offset = end + 1U;
    return true;
}

bool split_three(
    std::string_view line,
    std::array<std::string_view, 3U>& tokens) noexcept {
    std::size_t start = 0U;
    for (std::size_t i = 0U; i < tokens.size(); ++i) {
        const std::size_t separator = line.find(' ', start);
        if (i + 1U < tokens.size()) {
            if (separator == std::string_view::npos || separator == start) {
                return false;
            }
            tokens[i] = line.substr(start, separator - start);
            start = separator + 1U;
        } else {
            if (separator != std::string_view::npos || start >= line.size()) {
                return false;
            }
            tokens[i] = line.substr(start);
        }
    }
    return true;
}

template <typename Integer>
bool parse_decimal(std::string_view token, Integer& value) noexcept {
    if (token.empty()) {
        return false;
    }
    const char* const begin = token.data();
    const char* const end = begin + token.size();
    const auto parsed = std::from_chars(begin, end, value, 10);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

bool parse_hex_u64(std::string_view token, std::uint64_t& value) noexcept {
    if (token.size() != 16U) {
        return false;
    }
    const char* const begin = token.data();
    const char* const end = begin + token.size();
    const auto parsed = std::from_chars(begin, end, value, 16);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

int hex_nibble(char value) noexcept {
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

std::optional<std::string> decode_hex(
    std::string_view encoded,
    std::size_t max_bytes) {
    if ((encoded.size() % 2U) != 0U || encoded.size() / 2U > max_bytes) {
        return std::nullopt;
    }

    std::string result;
    result.reserve(encoded.size() / 2U);
    for (std::size_t i = 0U; i < encoded.size(); i += 2U) {
        const int high = hex_nibble(encoded[i]);
        const int low = hex_nibble(encoded[i + 1U]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        const int byte = (high << 4) | low;
        result.push_back(static_cast<char>(byte));
    }
    return result;
}

std::string encode_hex(std::string_view value) {
    constexpr char kDigits[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() * 2U);
    for (const char raw : value) {
        const auto byte = static_cast<unsigned char>(raw);
        result.push_back(kDigits[byte >> 4U]);
        result.push_back(kDigits[byte & 0x0fU]);
    }
    return result;
}

std::string encode_hex_u64(std::uint64_t value) {
    constexpr char kDigits[] = "0123456789abcdef";
    std::string result;
    result.reserve(16U);
    for (int shift = 60; shift >= 0; shift -= 4) {
        const auto digit = static_cast<unsigned int>(
            (value >> static_cast<unsigned int>(shift)) & 0x0fULL);
        result.push_back(kDigits[digit]);
    }
    return result;
}

std::uint64_t next_random(std::uint64_t& state) noexcept {
    if (state == 0U) {
        state = kDefaultMutationSeed;
    }
    state ^= state << 13U;
    state ^= state >> 7U;
    state ^= state << 17U;
    return state;
}

}  // namespace

ScoreResult score_suggestion(const ScoreInputs& inputs) noexcept {
    if (!std::isfinite(inputs.confidence) ||
        !std::isfinite(inputs.relevance) ||
        !std::isfinite(inputs.novelty) ||
        !std::isfinite(inputs.safety)) {
        return {0.0, false};
    }

    const double confidence = std::clamp(inputs.confidence, 0.0, 1.0);
    const double relevance = std::clamp(inputs.relevance, 0.0, 1.0);
    const double novelty = std::clamp(inputs.novelty, 0.0, 1.0);
    const double safety = std::clamp(inputs.safety, 0.0, 1.0);
    const double value =
        confidence * 0.4 + relevance * 0.3 + novelty * 0.2 + safety * 0.1;
    if (!std::isfinite(value)) {
        return {0.0, false};
    }
    return {std::clamp(value, 0.0, 1.0), true};
}

bool check_invariants(const Profile& profile) noexcept {
    if (profile.version != kProfileVersion ||
        !std::isfinite(profile.score_floor) ||
        profile.score_floor < 0.0 || profile.score_floor > 1.0 ||
        profile.suggestions.size() > kMaxSuggestions) {
        return false;
    }

    for (std::size_t i = 0U; i < profile.suggestions.size(); ++i) {
        const Suggestion& suggestion = profile.suggestions[i];
        if (suggestion.id.empty() || suggestion.id.size() > kMaxIdBytes ||
            suggestion.text.empty() || suggestion.text.size() > kMaxTextBytes ||
            !std::isfinite(suggestion.score) || suggestion.score < 0.0 ||
            suggestion.score > 1.0) {
            return false;
        }
        for (std::size_t j = 0U; j < i; ++j) {
            if (profile.suggestions[j].id == suggestion.id) {
                return false;
            }
        }
    }
    return true;
}

std::string encode_profile(const Profile& profile) {
    if (!check_invariants(profile)) {
        throw std::invalid_argument("profile invariant check failed");
    }

    std::string result{"LCP1\n"};
    result += std::to_string(profile.version);
    result.push_back(' ');
    result += encode_hex_u64(std::bit_cast<std::uint64_t>(profile.score_floor));
    result.push_back(' ');
    result += std::to_string(profile.suggestions.size());
    result.push_back('\n');

    for (const Suggestion& suggestion : profile.suggestions) {
        result += encode_hex(suggestion.id);
        result.push_back(' ');
        result += encode_hex(suggestion.text);
        result.push_back(' ');
        result += encode_hex_u64(std::bit_cast<std::uint64_t>(suggestion.score));
        result.push_back('\n');
    }

    if (result.size() > kMaxEncodedBytes) {
        throw std::length_error("encoded profile exceeds size limit");
    }
    return result;
}

std::optional<Profile> decode_profile(std::string_view encoded) {
    if (encoded.empty() || encoded.size() > kMaxEncodedBytes) {
        return std::nullopt;
    }

    std::size_t offset = 0U;
    std::string_view line;
    if (!next_line(encoded, offset, line) || line != "LCP1") {
        return std::nullopt;
    }
    if (!next_line(encoded, offset, line)) {
        return std::nullopt;
    }

    std::array<std::string_view, 3U> header{};
    if (!split_three(line, header)) {
        return std::nullopt;
    }

    Profile profile;
    std::uint64_t floor_bits = 0U;
    std::size_t count = 0U;
    if (!parse_decimal(header[0], profile.version) ||
        !parse_hex_u64(header[1], floor_bits) ||
        !parse_decimal(header[2], count) ||
        count > kMaxSuggestions) {
        return std::nullopt;
    }
    profile.score_floor = std::bit_cast<double>(floor_bits);
    profile.suggestions.reserve(count);

    for (std::size_t i = 0U; i < count; ++i) {
        if (!next_line(encoded, offset, line)) {
            return std::nullopt;
        }
        std::array<std::string_view, 3U> fields{};
        if (!split_three(line, fields)) {
            return std::nullopt;
        }

        auto id = decode_hex(fields[0], kMaxIdBytes);
        auto text = decode_hex(fields[1], kMaxTextBytes);
        std::uint64_t score_bits = 0U;
        if (!id || !text || !parse_hex_u64(fields[2], score_bits)) {
            return std::nullopt;
        }

        profile.suggestions.push_back(
            {std::move(*id), std::move(*text),
             std::bit_cast<double>(score_bits)});
    }

    if (offset != encoded.size() || !check_invariants(profile)) {
        return std::nullopt;
    }
    return profile;
}

ProfileRecovery recover_profile(
    std::string_view encoded,
    const Profile& fallback) {
    if (auto decoded = decode_profile(encoded)) {
        return {std::move(*decoded), false, false};
    }
    if (check_invariants(fallback)) {
        return {fallback, true, true};
    }
    return {Profile{}, true, false};
}

MutationReport mutation_sweep(
    std::string_view encoded,
    std::uint64_t seed,
    std::size_t iterations) {
    MutationReport report;
    const std::size_t bounded_iterations =
        std::min(iterations, kMaxMutationCases);
    const std::string base(encoded.substr(0U, kMaxMutationInputBytes));
    std::uint64_t state = seed;

    for (std::size_t i = 0U; i < bounded_iterations; ++i) {
        std::string mutated = base;
        const unsigned int operation =
            static_cast<unsigned int>(next_random(state) % 4U);

        if (operation == 0U) {
            if (!mutated.empty()) {
                const std::size_t position = static_cast<std::size_t>(
                    next_random(state) %
                    static_cast<std::uint64_t>(mutated.size()));
                const auto mask = static_cast<unsigned char>(
                    1U << static_cast<unsigned int>(next_random(state) % 8U));
                mutated[position] = static_cast<char>(
                    static_cast<unsigned char>(mutated[position]) ^ mask);
            }
        } else if (operation == 1U) {
            if (!mutated.empty()) {
                const std::size_t position = static_cast<std::size_t>(
                    next_random(state) %
                    static_cast<std::uint64_t>(mutated.size()));
                mutated.erase(position, 1U);
            } else {
                mutated.push_back('x');
            }
        } else if (operation == 2U) {
            const std::size_t length = static_cast<std::size_t>(
                next_random(state) %
                (static_cast<std::uint64_t>(mutated.size()) + 1U));
            mutated.resize(length);
        } else {
            const std::size_t position = static_cast<std::size_t>(
                next_random(state) %
                (static_cast<std::uint64_t>(mutated.size()) + 1U));
            const char inserted = static_cast<char>(
                0x20U + static_cast<unsigned int>(next_random(state) % 95U));
            mutated.insert(position, 1U, inserted);
        }

        ++report.cases;
        const auto decoded = decode_profile(mutated);
        if (!decoded) {
            ++report.rejected;
        } else {
            ++report.decoded;
            if (!check_invariants(*decoded)) {
                ++report.invariant_failures;
            }
        }
    }
    return report;
}

}  // namespace lumen::coprobust

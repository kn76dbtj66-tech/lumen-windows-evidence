#include "lumen/blinddiff/blinddiff.hpp"

#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace lumen::blinddiff {
namespace {

static_assert(sizeof(double) == sizeof(std::uint64_t));
static_assert(std::numeric_limits<double>::is_iec559);

bool valid_state(const ProgrammerState& state) {
    for (const auto& [key, value] : state) {
        if (key.fixture.empty() || key.attribute.empty() || !std::isfinite(value)) {
            return false;
        }
    }
    return true;
}

bool valid_entry(const DiffEntry& entry) {
    if (entry.key.fixture.empty() || entry.key.attribute.empty()) {
        return false;
    }

    if ((entry.live_value && !std::isfinite(*entry.live_value)) ||
        (entry.blind_value && !std::isfinite(*entry.blind_value))) {
        return false;
    }

    switch (entry.kind) {
    case ChangeKind::Added:
        return !entry.live_value && entry.blind_value.has_value();
    case ChangeKind::Removed:
        return entry.live_value.has_value() && !entry.blind_value;
    case ChangeKind::Changed:
        return entry.live_value.has_value() && entry.blind_value.has_value() &&
               *entry.live_value != *entry.blind_value;
    }

    return false;
}

char kind_code(ChangeKind kind) {
    switch (kind) {
    case ChangeKind::Added:
        return 'A';
    case ChangeKind::Removed:
        return 'R';
    case ChangeKind::Changed:
        return 'C';
    }
    return '?';
}

bool parse_kind(char code, ChangeKind& kind) {
    switch (code) {
    case 'A':
        kind = ChangeKind::Added;
        return true;
    case 'R':
        kind = ChangeKind::Removed;
        return true;
    case 'C':
        kind = ChangeKind::Changed;
        return true;
    default:
        return false;
    }
}

bool is_safe_byte(unsigned char byte) {
    return (byte >= 'A' && byte <= 'Z') ||
           (byte >= 'a' && byte <= 'z') ||
           (byte >= '0' && byte <= '9') ||
           byte == '_' || byte == '-' || byte == '.' || byte == '~';
}

std::string escape(std::string_view input) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string output;
    for (const unsigned char byte : input) {
        if (is_safe_byte(byte)) {
            output.push_back(static_cast<char>(byte));
        } else {
            output.push_back('%');
            output.push_back(digits[byte >> 4U]);
            output.push_back(digits[byte & 0x0FU]);
        }
    }
    return output;
}

int hex_value(char character) {
    if (character >= '0' && character <= '9') {
        return character - '0';
    }
    if (character >= 'A' && character <= 'F') {
        return character - 'A' + 10;
    }
    if (character >= 'a' && character <= 'f') {
        return character - 'a' + 10;
    }
    return -1;
}

bool unescape(std::string_view input, std::string& output) {
    output.clear();
    for (std::size_t index = 0; index < input.size(); ++index) {
        if (input[index] != '%') {
            output.push_back(input[index]);
            continue;
        }
        if (index + 2 >= input.size()) {
            return false;
        }
        const int high = hex_value(input[index + 1]);
        const int low = hex_value(input[index + 2]);
        if (high < 0 || low < 0) {
            return false;
        }
        output.push_back(static_cast<char>((high << 4) | low));
        index += 2;
    }
    return escape(output) == input;
}

std::string encode_value(const std::optional<double>& value) {
    if (!value) {
        return "-";
    }

    constexpr char digits[] = "0123456789abcdef";
    std::uint64_t bits = std::bit_cast<std::uint64_t>(*value);
    std::array<char, 16> buffer{};
    for (std::size_t index = buffer.size(); index > 0; --index) {
        buffer[index - 1] = digits[bits & 0x0FU];
        bits >>= 4U;
    }
    return std::string(buffer.begin(), buffer.end());
}

bool decode_value(std::string_view token, std::optional<double>& value) {
    if (token == "-") {
        value.reset();
        return true;
    }
    if (token.size() != 16) {
        return false;
    }

    std::uint64_t bits = 0;
    for (const char character : token) {
        if (character >= 'A' && character <= 'F') {
            return false;
        }
        const int nibble = hex_value(character);
        if (nibble < 0) {
            return false;
        }
        bits = (bits << 4U) | static_cast<std::uint64_t>(nibble);
    }

    const double decoded = std::bit_cast<double>(bits);
    if (!std::isfinite(decoded)) {
        return false;
    }
    value = decoded;
    return true;
}

DecodeResult failure(std::string message) {
    return {Diff{}, std::move(message)};
}

} // namespace

Diff compute_diff(const ProgrammerState& live, const ProgrammerState& blind) {
    if (!valid_state(live) || !valid_state(blind)) {
        throw std::invalid_argument(
            "states require non-empty fixture and attribute names and finite values");
    }

    Diff result;
    auto live_it = live.begin();
    auto blind_it = blind.begin();

    while (live_it != live.end() || blind_it != blind.end()) {
        if (blind_it == blind.end() ||
            (live_it != live.end() && live_it->first < blind_it->first)) {
            result.entries.push_back(
                {live_it->first, ChangeKind::Removed, live_it->second, std::nullopt});
            ++live_it;
        } else if (live_it == live.end() || blind_it->first < live_it->first) {
            result.entries.push_back(
                {blind_it->first, ChangeKind::Added, std::nullopt, blind_it->second});
            ++blind_it;
        } else {
            if (live_it->second != blind_it->second) {
                result.entries.push_back(
                    {live_it->first, ChangeKind::Changed, live_it->second, blind_it->second});
            }
            ++live_it;
            ++blind_it;
        }
    }

    return result;
}

std::string encode_diff(const Diff& diff) {
    std::string encoded = "LBD1\n";
    std::optional<AttributeKey> previous;

    for (const DiffEntry& entry : diff.entries) {
        if (!valid_entry(entry)) {
            throw std::invalid_argument("diff contains a malformed entry");
        }
        if (previous && !(*previous < entry.key)) {
            throw std::invalid_argument("diff entries must be uniquely sorted");
        }

        encoded.push_back(kind_code(entry.kind));
        encoded.push_back('|');
        encoded += escape(entry.key.fixture);
        encoded.push_back('|');
        encoded += escape(entry.key.attribute);
        encoded.push_back('|');
        encoded += encode_value(entry.live_value);
        encoded.push_back('|');
        encoded += encode_value(entry.blind_value);
        encoded.push_back('\n');
        previous = entry.key;
    }

    return encoded;
}

DecodeResult decode_diff(std::string_view encoded) {
    constexpr std::string_view header = "LBD1\n";
    if (!encoded.starts_with(header)) {
        return failure("invalid or missing LBD1 header");
    }

    Diff result;
    std::size_t cursor = header.size();
    while (cursor < encoded.size()) {
        const std::size_t newline = encoded.find('\n', cursor);
        if (newline == std::string_view::npos) {
            return failure("record is missing its line terminator");
        }
        if (newline == cursor) {
            return failure("empty record");
        }

        const std::string_view line = encoded.substr(cursor, newline - cursor);
        std::array<std::string_view, 5> fields{};
        std::size_t field_start = 0;
        for (std::size_t index = 0; index < fields.size(); ++index) {
            const std::size_t separator = line.find('|', field_start);
            if (index + 1 < fields.size()) {
                if (separator == std::string_view::npos) {
                    return failure("record has too few fields");
                }
                fields[index] = line.substr(field_start, separator - field_start);
                field_start = separator + 1;
            } else {
                if (separator != std::string_view::npos) {
                    return failure("record has too many fields");
                }
                fields[index] = line.substr(field_start);
            }
        }

        if (fields[0].size() != 1) {
            return failure("invalid change kind");
        }
        ChangeKind kind{};
        if (!parse_kind(fields[0][0], kind)) {
            return failure("unknown change kind");
        }

        AttributeKey key;
        if (!unescape(fields[1], key.fixture) ||
            !unescape(fields[2], key.attribute)) {
            return failure("invalid or non-canonical escaped key");
        }

        DiffEntry entry;
        entry.key = std::move(key);
        entry.kind = kind;
        if (!decode_value(fields[3], entry.live_value) ||
            !decode_value(fields[4], entry.blind_value)) {
            return failure("invalid encoded value");
        }
        if (!valid_entry(entry)) {
            return failure("record values do not match its change kind");
        }
        if (!result.entries.empty() &&
            !(result.entries.back().key < entry.key)) {
            return failure("records must be uniquely sorted");
        }

        result.entries.push_back(std::move(entry));
        cursor = newline + 1;
    }

    return {std::move(result), {}};
}

MergePlan make_merge_plan(const Diff& diff, const MergePolicy& policy) {
    MergePlan plan;
    plan.entries.reserve(diff.entries.size());

    for (const DiffEntry& difference : diff.entries) {
        std::optional<Side> resolution;
        switch (policy.strategy) {
        case MergeStrategy::KeepLive:
            resolution = Side::Live;
            break;
        case MergeStrategy::KeepBlind:
            resolution = Side::Blind;
            break;
        case MergeStrategy::PerAttribute: {
            const auto choice = policy.per_attribute.find(difference.key);
            if (choice != policy.per_attribute.end()) {
                resolution = choice->second;
            }
            break;
        }
        }

        plan.entries.push_back(
            {difference, resolution, !resolution.has_value()});
    }

    return plan;
}

VirtualApplyResult apply_to_virtual(
    const ProgrammerState& base,
    const MergePlan& plan) {
    VirtualApplyResult result{base, {}};

    for (const PlannedEntry& entry : plan.entries) {
        if (!entry.resolution) {
            result.unresolved_conflicts.push_back(entry.difference.key);
            continue;
        }

        const std::optional<double>& selected =
            *entry.resolution == Side::Live
                ? entry.difference.live_value
                : entry.difference.blind_value;

        if (selected) {
            result.state[entry.difference.key] = *selected;
        } else {
            result.state.erase(entry.difference.key);
        }
    }

    return result;
}

} // namespace lumen::blinddiff

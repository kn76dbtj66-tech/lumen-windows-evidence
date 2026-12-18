#include "lumen/appendlog/appendlog.hpp"

#include <array>
#include <charconv>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace lumen::appendlog {
namespace {

constexpr std::string_view kHeader = "LUMEN-APPENDLOG/1\n";
constexpr Checksum kFnvOffset = 14695981039346656037ULL;
constexpr Checksum kFnvPrime = 1099511628211ULL;
constexpr char kHexDigits[] = "0123456789abcdef";

void hash_byte(Checksum& hash, unsigned char byte) noexcept {
    hash ^= static_cast<Checksum>(byte);
    hash *= kFnvPrime;
}

void hash_u64(Checksum& hash, std::uint64_t value) noexcept {
    for (int shift = 56; shift >= 0; shift -= 8) {
        const auto byte = static_cast<unsigned char>((value >> shift) & 0xffU);
        hash_byte(hash, byte);
    }
}

void hash_string(Checksum& hash, std::string_view value) noexcept {
    hash_u64(hash, static_cast<std::uint64_t>(value.size()));
    for (const char character : value) {
        hash_byte(hash, static_cast<unsigned char>(character));
    }
}

Checksum checksum_entry(Checksum previous,
                        std::uint64_t seq,
                        std::uint64_t timestamp,
                        std::string_view kind,
                        std::string_view payload) noexcept {
    Checksum hash = kFnvOffset;
    hash_u64(hash, previous);
    hash_u64(hash, seq);
    hash_u64(hash, timestamp);
    hash_string(hash, kind);
    hash_string(hash, payload);
    return hash;
}

std::string encode_hex(std::string_view input) {
    std::string output;
    output.reserve(input.size() * 2U);
    for (const char character : input) {
        const auto byte = static_cast<unsigned char>(character);
        output.push_back(kHexDigits[byte >> 4U]);
        output.push_back(kHexDigits[byte & 0x0fU]);
    }
    return output;
}

int hex_value(char character) noexcept {
    if (character >= '0' && character <= '9') {
        return character - '0';
    }
    if (character >= 'a' && character <= 'f') {
        return character - 'a' + 10;
    }
    if (character >= 'A' && character <= 'F') {
        return character - 'A' + 10;
    }
    return -1;
}

bool decode_hex(std::string_view input, std::string& output) {
    if ((input.size() % 2U) != 0U) {
        return false;
    }

    output.clear();
    output.reserve(input.size() / 2U);
    for (std::size_t index = 0; index < input.size(); index += 2U) {
        const int high = hex_value(input[index]);
        const int low = hex_value(input[index + 1U]);
        if (high < 0 || low < 0) {
            return false;
        }
        const auto byte = static_cast<unsigned char>((high << 4) | low);
        output.push_back(static_cast<char>(byte));
    }
    return true;
}

std::string encode_checksum(Checksum checksum) {
    std::string output(16U, '0');
    for (std::size_t index = 0; index < output.size(); ++index) {
        const auto shift = static_cast<unsigned int>((15U - index) * 4U);
        output[index] = kHexDigits[(checksum >> shift) & 0x0fU];
    }
    return output;
}

bool decode_checksum(std::string_view input, Checksum& output) noexcept {
    if (input.size() != 16U) {
        return false;
    }

    Checksum value = 0;
    for (const char character : input) {
        const int digit = hex_value(character);
        if (digit < 0) {
            return false;
        }
        value = (value << 4U) | static_cast<Checksum>(digit);
    }
    output = value;
    return true;
}

bool parse_decimal(std::string_view input, std::uint64_t& output) noexcept {
    if (input.empty() ||
        (input.size() > 1U && input.front() == '0')) {
        return false;
    }

    for (const char character : input) {
        if (character < '0' || character > '9') {
            return false;
        }
    }

    const char* const begin = input.data();
    const char* const end = begin + input.size();
    const auto result = std::from_chars(begin, end, output, 10);
    return result.ec == std::errc{} && result.ptr == end;
}

bool parse_record(std::string_view line,
                  Entry& entry,
                  std::string& error) {
    std::array<std::string_view, 5> fields{};
    std::size_t start = 0;

    for (std::size_t field = 0; field < 4U; ++field) {
        const std::size_t delimiter = line.find('|', start);
        if (delimiter == std::string_view::npos) {
            error = "record has too few fields";
            return false;
        }
        fields[field] = line.substr(start, delimiter - start);
        start = delimiter + 1U;
    }

    fields[4] = line.substr(start);
    if (fields[4].find('|') != std::string_view::npos) {
        error = "record has too many fields";
        return false;
    }

    if (!parse_decimal(fields[0], entry.seq)) {
        error = "invalid sequence number";
        return false;
    }
    if (!parse_decimal(fields[1], entry.timestamp)) {
        error = "invalid timestamp";
        return false;
    }
    if (!decode_hex(fields[2], entry.kind) || entry.kind.empty()) {
        error = "invalid or empty kind";
        return false;
    }
    if (!decode_hex(fields[3], entry.payload)) {
        error = "invalid payload encoding";
        return false;
    }
    if (!decode_checksum(fields[4], entry.checksum)) {
        error = "invalid checksum encoding";
        return false;
    }
    return true;
}

Summary summarize_prefix(const std::vector<Entry>& entries,
                         std::size_t end) {
    Summary summary;
    for (std::size_t index = 0; index < end; ++index) {
        const Entry& entry = entries[index];
        ++summary.entry_count;
        summary.last_seq = entry.seq;
        summary.last_timestamp = entry.timestamp;
        summary.head_checksum = entry.checksum;
        summary.last_kind = entry.kind;
        summary.last_payload = entry.payload;
        ++summary.kind_counts[entry.kind];
    }
    return summary;
}

}  // namespace

const Entry& Journal::append(std::uint64_t timestamp,
                             std::string kind,
                             std::string payload) {
    if (kind.empty()) {
        throw std::invalid_argument("appendlog kind must not be empty");
    }

    std::uint64_t seq = 1;
    Checksum previous = 0;
    if (!entries_.empty()) {
        const Entry& last = entries_.back();
        if (last.seq == std::numeric_limits<std::uint64_t>::max()) {
            throw std::overflow_error("appendlog sequence number overflow");
        }
        seq = last.seq + 1U;
        previous = last.checksum;
    }

    Entry entry;
    entry.seq = seq;
    entry.timestamp = timestamp;
    entry.kind = std::move(kind);
    entry.payload = std::move(payload);
    entry.checksum = checksum_entry(
        previous, entry.seq, entry.timestamp, entry.kind, entry.payload);
    entries_.push_back(std::move(entry));
    return entries_.back();
}

Summary Journal::replay() const {
    return summarize_prefix(entries_, entries_.size());
}

CompactionPlan Journal::plan_compaction(std::size_t retain_recent) const {
    CompactionPlan plan;
    const std::size_t remove_count =
        entries_.size() > retain_recent ? entries_.size() - retain_recent : 0U;

    plan.needed = remove_count > 0U;
    plan.entries_to_compact = remove_count;
    plan.checkpoint = summarize_prefix(entries_, remove_count);
    plan.compact_through_seq = plan.checkpoint.last_seq;
    plan.chain_anchor = plan.checkpoint.head_checksum;

    if (remove_count < entries_.size()) {
        plan.retain_from_seq = entries_[remove_count].seq;
        plan.retained_entries.reserve(entries_.size() - remove_count);
        for (std::size_t index = remove_count; index < entries_.size(); ++index) {
            plan.retained_entries.push_back(entries_[index]);
        }
    }

    return plan;
}

const std::vector<Entry>& Journal::entries() const noexcept {
    return entries_;
}

std::string encode(const Journal& journal) {
    std::string output(kHeader);
    for (const Entry& entry : journal.entries()) {
        output += std::to_string(entry.seq);
        output.push_back('|');
        output += std::to_string(entry.timestamp);
        output.push_back('|');
        output += encode_hex(entry.kind);
        output.push_back('|');
        output += encode_hex(entry.payload);
        output.push_back('|');
        output += encode_checksum(entry.checksum);
        output.push_back('\n');
    }
    return output;
}

DecodeResult decode(std::string_view bytes) {
    DecodeResult result;
    if (bytes.size() < kHeader.size() ||
        bytes.substr(0, kHeader.size()) != kHeader) {
        result.recovered = true;
        result.error = "missing or incomplete journal header";
        return result;
    }

    std::size_t valid_prefix = kHeader.size();
    std::size_t position = kHeader.size();

    while (position < bytes.size()) {
        const std::size_t line_start = position;
        const std::size_t newline = bytes.find('\n', position);
        if (newline == std::string_view::npos) {
            result.recovered = true;
            result.error = "unterminated final record";
            result.valid_bytes = valid_prefix;
            return result;
        }

        Entry parsed;
        std::string parse_error;
        if (!parse_record(bytes.substr(position, newline - position),
                          parsed,
                          parse_error)) {
            result.recovered = true;
            result.error = std::move(parse_error);
            result.valid_bytes = line_start;
            return result;
        }

        const auto& entries = result.journal.entries();
        std::uint64_t expected_seq = 1;
        Checksum previous = 0;
        if (!entries.empty()) {
            const Entry& last = entries.back();
            if (last.seq == std::numeric_limits<std::uint64_t>::max()) {
                result.recovered = true;
                result.error = "sequence number overflow";
                result.valid_bytes = line_start;
                return result;
            }
            expected_seq = last.seq + 1U;
            previous = last.checksum;
        }

        if (parsed.seq != expected_seq) {
            result.recovered = true;
            result.error = "non-contiguous sequence number";
            result.valid_bytes = line_start;
            return result;
        }

        const Checksum expected_checksum = checksum_entry(
            previous, parsed.seq, parsed.timestamp, parsed.kind, parsed.payload);
        if (parsed.checksum != expected_checksum) {
            result.recovered = true;
            result.error = "checksum chain mismatch";
            result.valid_bytes = line_start;
            return result;
        }

        result.journal.append(
            parsed.timestamp, std::move(parsed.kind), std::move(parsed.payload));
        position = newline + 1U;
        valid_prefix = position;
    }

    result.valid_bytes = valid_prefix;
    return result;
}

}  // namespace lumen::appendlog

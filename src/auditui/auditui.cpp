#include "lumen/auditui/auditui.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iomanip>
#include <limits>
#include <sstream>
#include <string>
#include <string_view>
#include <utility>

namespace lumen::auditui {
namespace {

constexpr std::array<std::uint32_t, 64> kRoundConstants = {
    0x428a2f98U, 0x71374491U, 0xb5c0fbcfU, 0xe9b5dba5U,
    0x3956c25bU, 0x59f111f1U, 0x923f82a4U, 0xab1c5ed5U,
    0xd807aa98U, 0x12835b01U, 0x243185beU, 0x550c7dc3U,
    0x72be5d74U, 0x80deb1feU, 0x9bdc06a7U, 0xc19bf174U,
    0xe49b69c1U, 0xefbe4786U, 0x0fc19dc6U, 0x240ca1ccU,
    0x2de92c6fU, 0x4a7484aaU, 0x5cb0a9dcU, 0x76f988daU,
    0x983e5152U, 0xa831c66dU, 0xb00327c8U, 0xbf597fc7U,
    0xc6e00bf3U, 0xd5a79147U, 0x06ca6351U, 0x14292967U,
    0x27b70a85U, 0x2e1b2138U, 0x4d2c6dfcU, 0x53380d13U,
    0x650a7354U, 0x766a0abbU, 0x81c2c92eU, 0x92722c85U,
    0xa2bfe8a1U, 0xa81a664bU, 0xc24b8b70U, 0xc76c51a3U,
    0xd192e819U, 0xd6990624U, 0xf40e3585U, 0x106aa070U,
    0x19a4c116U, 0x1e376c08U, 0x2748774cU, 0x34b0bcb5U,
    0x391c0cb3U, 0x4ed8aa4aU, 0x5b9cca4fU, 0x682e6ff3U,
    0x748f82eeU, 0x78a5636fU, 0x84c87814U, 0x8cc70208U,
    0x90befffaU, 0xa4506cebU, 0xbef9a3f7U, 0xc67178f2U
};

std::uint32_t rotate_right(std::uint32_t value, unsigned int amount) {
    return (value >> amount) | (value << (32U - amount));
}

class Sha256 {
public:
    void update(std::string_view data) {
        for (const char character : data) {
            update_byte(static_cast<std::uint8_t>(
                static_cast<unsigned char>(character)));
        }
    }

    void update_byte(std::uint8_t byte) {
        block_[used_++] = byte;
        bit_count_ += 8U;
        if (used_ == block_.size()) {
            transform();
            used_ = 0;
        }
    }

    std::string finish() {
        const std::uint64_t original_bit_count = bit_count_;
        block_[used_++] = 0x80U;

        if (used_ > 56U) {
            while (used_ < block_.size()) {
                block_[used_++] = 0U;
            }
            transform();
            used_ = 0;
        }

        while (used_ < 56U) {
            block_[used_++] = 0U;
        }

        for (unsigned int i = 0; i < 8U; ++i) {
            const unsigned int shift = (7U - i) * 8U;
            block_[56U + i] =
                static_cast<std::uint8_t>(original_bit_count >> shift);
        }
        transform();
        used_ = 0;

        std::ostringstream output;
        output << std::hex << std::nouppercase << std::setfill('0');
        for (const std::uint32_t word : state_) {
            output << std::setw(8) << word;
        }
        return output.str();
    }

private:
    void transform() {
        std::array<std::uint32_t, 64> words{};
        for (std::size_t i = 0; i < 16U; ++i) {
            const std::size_t base = i * 4U;
            words[i] =
                (static_cast<std::uint32_t>(block_[base]) << 24U) |
                (static_cast<std::uint32_t>(block_[base + 1U]) << 16U) |
                (static_cast<std::uint32_t>(block_[base + 2U]) << 8U) |
                static_cast<std::uint32_t>(block_[base + 3U]);
        }

        for (std::size_t i = 16U; i < words.size(); ++i) {
            const std::uint32_t x = words[i - 15U];
            const std::uint32_t y = words[i - 2U];
            const std::uint32_t sigma0 =
                rotate_right(x, 7U) ^ rotate_right(x, 18U) ^ (x >> 3U);
            const std::uint32_t sigma1 =
                rotate_right(y, 17U) ^ rotate_right(y, 19U) ^ (y >> 10U);
            words[i] = words[i - 16U] + sigma0 +
                       words[i - 7U] + sigma1;
        }

        std::uint32_t a = state_[0];
        std::uint32_t b = state_[1];
        std::uint32_t c = state_[2];
        std::uint32_t d = state_[3];
        std::uint32_t e = state_[4];
        std::uint32_t f = state_[5];
        std::uint32_t g = state_[6];
        std::uint32_t h = state_[7];

        for (std::size_t i = 0; i < words.size(); ++i) {
            const std::uint32_t sum1 =
                rotate_right(e, 6U) ^ rotate_right(e, 11U) ^
                rotate_right(e, 25U);
            const std::uint32_t choose = (e & f) ^ (~e & g);
            const std::uint32_t temp1 =
                h + sum1 + choose + kRoundConstants[i] + words[i];
            const std::uint32_t sum0 =
                rotate_right(a, 2U) ^ rotate_right(a, 13U) ^
                rotate_right(a, 22U);
            const std::uint32_t majority =
                (a & b) ^ (a & c) ^ (b & c);
            const std::uint32_t temp2 = sum0 + majority;

            h = g;
            g = f;
            f = e;
            e = d + temp1;
            d = c;
            c = b;
            b = a;
            a = temp1 + temp2;
        }

        state_[0] += a;
        state_[1] += b;
        state_[2] += c;
        state_[3] += d;
        state_[4] += e;
        state_[5] += f;
        state_[6] += g;
        state_[7] += h;
    }

    std::array<std::uint32_t, 8> state_ = {
        0x6a09e667U, 0xbb67ae85U, 0x3c6ef372U, 0xa54ff53aU,
        0x510e527fU, 0x9b05688cU, 0x1f83d9abU, 0x5be0cd19U
    };
    std::array<std::uint8_t, 64> block_{};
    std::size_t used_ = 0;
    std::uint64_t bit_count_ = 0;
};

void append_field(Sha256& sha, std::string_view field) {
    const std::uint64_t length = static_cast<std::uint64_t>(field.size());
    for (unsigned int i = 0; i < 8U; ++i) {
        const unsigned int shift = (7U - i) * 8U;
        sha.update_byte(static_cast<std::uint8_t>(length >> shift));
    }
    sha.update(field);
}

std::string calculate_hash(const AuditEntry& entry) {
    Sha256 sha;
    append_field(sha, "LUMEN-AUDIT-ENTRY-v1");
    append_field(sha, entry.previous_hash);
    const std::string time = std::to_string(entry.time_ms);
    append_field(sha, time);
    append_field(sha, entry.user);
    append_field(sha, entry.action);
    append_field(sha, entry.target);
    append_field(sha, entry.result);
    return sha.finish();
}

unsigned char ascii_fold(unsigned char character) {
    if (character >= static_cast<unsigned char>('A') &&
        character <= static_cast<unsigned char>('Z')) {
        return static_cast<unsigned char>(
            character + static_cast<unsigned char>('a' - 'A'));
    }
    return character;
}

bool contains_ascii_case_insensitive(std::string_view text,
                                     std::string_view pattern) {
    if (pattern.empty()) {
        return true;
    }
    if (pattern.size() > text.size()) {
        return false;
    }

    const std::size_t last_start = text.size() - pattern.size();
    for (std::size_t start = 0; start <= last_start; ++start) {
        bool equal = true;
        for (std::size_t i = 0; i < pattern.size(); ++i) {
            const auto text_byte =
                static_cast<unsigned char>(text[start + i]);
            const auto pattern_byte =
                static_cast<unsigned char>(pattern[i]);
            if (ascii_fold(text_byte) != ascii_fold(pattern_byte)) {
                equal = false;
                break;
            }
        }
        if (equal) {
            return true;
        }
    }
    return false;
}

bool matches(const AuditEntry& entry, const Filter& filter) {
    if (filter.user && entry.user != *filter.user) {
        return false;
    }
    if (filter.action && entry.action != *filter.action) {
        return false;
    }
    if (filter.from_time_ms && entry.time_ms < *filter.from_time_ms) {
        return false;
    }
    if (filter.to_time_ms && entry.time_ms > *filter.to_time_ms) {
        return false;
    }
    if (filter.search.empty()) {
        return true;
    }

    const std::string time = std::to_string(entry.time_ms);
    return contains_ascii_case_insensitive(entry.user, filter.search) ||
           contains_ascii_case_insensitive(entry.action, filter.search) ||
           contains_ascii_case_insensitive(entry.target, filter.search) ||
           contains_ascii_case_insensitive(entry.result, filter.search) ||
           contains_ascii_case_insensitive(time, filter.search);
}

std::string csv_quote(std::string_view field) {
    std::string quoted;
    quoted.reserve(field.size() + 2U);
    quoted.push_back('"');
    for (const char character : field) {
        if (character == '"') {
            quoted.append("\"\"");
        } else {
            quoted.push_back(character);
        }
    }
    quoted.push_back('"');
    return quoted;
}

void append_csv_row(std::string& output, const AuditEntry& entry) {
    const std::string time = std::to_string(entry.time_ms);
    output += csv_quote(time);
    output.push_back(',');
    output += csv_quote(entry.user);
    output.push_back(',');
    output += csv_quote(entry.action);
    output.push_back(',');
    output += csv_quote(entry.target);
    output.push_back(',');
    output += csv_quote(entry.result);
    output.push_back(',');
    output += csv_quote(entry.previous_hash);
    output.push_back(',');
    output += csv_quote(entry.hash);
    output.push_back('\n');
}

} // namespace

const AuditEntry& AuditTrail::append(AuditEntry entry) {
    entry.previous_hash =
        entries_.empty() ? std::string(kGenesisHash) : entries_.back().hash;
    entry.hash = calculate_hash(entry);
    entries_.push_back(std::move(entry));
    return entries_.back();
}

const std::vector<AuditEntry>& AuditTrail::entries() const noexcept {
    return entries_;
}

std::size_t AuditTrail::size() const noexcept {
    return entries_.size();
}

Page AuditTrail::query(const Filter& filter, PageRequest request) const {
    Page page;
    page.offset = request.offset;
    page.limit = request.limit;

    for (const AuditEntry& entry : entries_) {
        if (!matches(entry, filter)) {
            continue;
        }

        if (page.total_matches >= request.offset &&
            page.entries.size() < request.limit) {
            page.entries.push_back(entry);
        }
        ++page.total_matches;
    }

    const std::size_t skipped =
        std::min(request.offset, page.total_matches);
    page.has_more =
        page.entries.size() < page.total_matches - skipped;
    return page;
}

std::string AuditTrail::export_csv(const Filter& filter,
                                   bool include_header) const {
    std::string output;
    if (include_header) {
        output = "time_ms,user,action,target,result,previous_hash,hash\n";
    }

    for (const AuditEntry& entry : entries_) {
        if (matches(entry, filter)) {
            append_csv_row(output, entry);
        }
    }
    return output;
}

VerifyResult AuditTrail::verify() const {
    return verify_entries(entries_);
}

VerifyResult AuditTrail::verify_entries(
    const std::vector<AuditEntry>& entries,
    std::string_view initial_hash) {
    std::string expected_hash(initial_hash);

    for (std::size_t i = 0; i < entries.size(); ++i) {
        const AuditEntry& entry = entries[i];
        if (entry.previous_hash != expected_hash) {
            return {false, i, VerificationError::PreviousHashMismatch,
                    expected_hash, entry.previous_hash};
        }

        const std::string calculated_hash = calculate_hash(entry);
        if (entry.hash != calculated_hash) {
            return {false, i, VerificationError::EntryHashMismatch,
                    calculated_hash, entry.hash};
        }
        expected_hash = entry.hash;
    }

    return {};
}

RetentionPlan AuditTrail::plan_retention(RetentionPolicy policy,
                                         std::int64_t now_ms) const {
    RetentionPlan plan;
    plan.retained_count = entries_.size();

    if (policy.max_age_ms < 0) {
        plan.valid = false;
        plan.reason = "max_age_ms must be non-negative";
        return plan;
    }

    const std::int64_t lowest_time =
        std::numeric_limits<std::int64_t>::min();
    if (now_ms < lowest_time + policy.max_age_ms) {
        plan.cutoff_ms = lowest_time;
    } else {
        plan.cutoff_ms = now_ms - policy.max_age_ms;
    }

    const std::size_t removable_limit =
        entries_.size() > policy.minimum_entries
            ? entries_.size() - policy.minimum_entries
            : 0U;

    while (plan.prefix_count < removable_limit &&
           entries_[plan.prefix_count].time_ms < plan.cutoff_ms) {
        ++plan.prefix_count;
    }

    plan.retained_count = entries_.size() - plan.prefix_count;
    plan.requires_checkpoint = plan.prefix_count > 0U;
    if (plan.requires_checkpoint) {
        plan.checkpoint_hash = entries_[plan.prefix_count - 1U].hash;
    }

    plan.entry_indices.reserve(plan.prefix_count);
    for (std::size_t i = 0; i < plan.prefix_count; ++i) {
        plan.entry_indices.push_back(i);
    }
    return plan;
}

} // namespace lumen::auditui

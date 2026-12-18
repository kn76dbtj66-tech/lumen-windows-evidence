#include "lumen/appendlog/appendlog.hpp"

#include <iostream>
#include <stdexcept>
#include <string>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(condition)                                                     \
    do {                                                                     \
        ++checks;                                                            \
        if (!(condition)) {                                                  \
            ++failures;                                                      \
            std::cerr << "CHECK FAIL " << __FILE__ << ":" << __LINE__       \
                      << " " #condition << '\n';                             \
        }                                                                    \
    } while (false)

}  // namespace

int main() {
    using lumen::appendlog::Journal;
    using lumen::appendlog::decode;
    using lumen::appendlog::encode;

    Journal journal;
    const auto& first = journal.append(100U, "cue", "A");
    CHECK(first.seq == 1U);
    CHECK(first.timestamp == 100U);
    CHECK(first.kind == "cue");
    const auto first_checksum = first.checksum;

    const std::string binary_payload{"x\0y", 3U};
    const auto& second = journal.append(125U, "level", binary_payload);
    CHECK(second.seq == 2U);
    CHECK(second.payload == binary_payload);
    CHECK(second.checksum != first_checksum);

    const std::string encoded = encode(journal);
    const auto round_trip = decode(encoded);
    CHECK(!round_trip.recovered);
    CHECK(round_trip.error.empty());
    CHECK(round_trip.valid_bytes == encoded.size());
    CHECK(round_trip.journal.entries().size() == 2U);
    CHECK(encode(round_trip.journal) == encoded);

    const auto summary = round_trip.journal.replay();
    CHECK(summary.entry_count == 2U);
    CHECK(summary.last_seq == 2U);
    CHECK(summary.last_timestamp == 125U);
    CHECK(summary.last_kind == "level");
    CHECK(summary.last_payload == binary_payload);
    CHECK(summary.kind_counts.at("cue") == 1U);
    CHECK(summary.kind_counts.at("level") == 1U);
    CHECK(summary.head_checksum == second.checksum);

    const std::string bad_suffix = encoded + "not-a-record\n";
    const auto recovered_suffix = decode(bad_suffix);
    CHECK(recovered_suffix.recovered);
    CHECK(recovered_suffix.journal.entries().size() == 2U);
    CHECK(recovered_suffix.valid_bytes == encoded.size());

    const std::string torn_tail = encoded + "3|125|";
    const auto recovered_tail = decode(torn_tail);
    CHECK(recovered_tail.recovered);
    CHECK(recovered_tail.error == "unterminated final record");
    CHECK(recovered_tail.journal.entries().size() == 2U);
    CHECK(recovered_tail.valid_bytes == encoded.size());

    std::string corrupted_checksum = encoded;
    corrupted_checksum[corrupted_checksum.size() - 2U] =
        corrupted_checksum[corrupted_checksum.size() - 2U] == '0' ? '1' : '0';
    const auto recovered_checksum = decode(corrupted_checksum);
    CHECK(recovered_checksum.recovered);
    CHECK(recovered_checksum.journal.entries().size() == 1U);
    CHECK(recovered_checksum.valid_bytes < encoded.size());

    const auto plan = journal.plan_compaction(1U);
    CHECK(plan.needed);
    CHECK(plan.entries_to_compact == 1U);
    CHECK(plan.compact_through_seq == 1U);
    CHECK(plan.retain_from_seq == 2U);
    CHECK(plan.checkpoint.entry_count == 1U);
    CHECK(plan.chain_anchor == first_checksum);
    CHECK(plan.retained_entries.size() == 1U);
    CHECK(plan.retained_entries.front().seq == 2U);

    const auto no_compaction = journal.plan_compaction(3U);
    CHECK(!no_compaction.needed);
    CHECK(no_compaction.entries_to_compact == 0U);
    CHECK(no_compaction.retained_entries.size() == 2U);

    bool empty_kind_rejected = false;
    try {
        Journal invalid;
        invalid.append(1U, "", "");
    } catch (const std::invalid_argument&) {
        empty_kind_rejected = true;
    }
    CHECK(empty_kind_rejected);

    Journal empty_journal;
    const std::string empty_encoded = encode(empty_journal);
    const auto empty_decoded = decode(empty_encoded);
    CHECK(!empty_decoded.recovered);
    CHECK(empty_decoded.journal.entries().empty());
    CHECK(empty_decoded.valid_bytes == empty_encoded.size());

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << failures << "/" << checks << '\n';
    return 1;
}

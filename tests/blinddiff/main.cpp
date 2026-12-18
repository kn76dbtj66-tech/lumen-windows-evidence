#include "lumen/blinddiff/blinddiff.hpp"

#include <iostream>
#include <string>

using namespace lumen::blinddiff;

int main() {
    int checks = 0;
    int failures = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++checks;                                                               \
        if (!(condition)) {                                                     \
            ++failures;                                                         \
            std::cerr << "FAIL line " << __LINE__ << ": " #condition "\n";      \
        }                                                                       \
    } while (false)

    const AttributeKey dimmer{"fixture-1", "dimmer"};
    const AttributeKey pan{"fixture-1", "pan"};
    const AttributeKey red{"fixture-2", "red"};
    const AttributeKey special{"fixture-3", "tilt|%"};

    ProgrammerState live;
    live.emplace(dimmer, 10.0);
    live.emplace(pan, 4.0);
    live.emplace(red, 100.0);

    ProgrammerState blind;
    blind.emplace(dimmer, 20.0);
    blind.emplace(pan, 4.0);
    blind.emplace(special, 30.0);

    const Diff diff = compute_diff(live, blind);
    CHECK(diff.entries.size() == 3);
    CHECK(diff.entries[0].key == dimmer);
    CHECK(diff.entries[0].kind == ChangeKind::Changed);
    CHECK(diff.entries[0].live_value.has_value());
    CHECK(diff.entries[0].blind_value.has_value());
    CHECK(diff.entries[1].key == red);
    CHECK(diff.entries[1].kind == ChangeKind::Removed);
    CHECK(diff.entries[2].key == special);
    CHECK(diff.entries[2].kind == ChangeKind::Added);

    const std::string encoded = encode_diff(diff);
    CHECK(encoded.starts_with("LBD1\n"));
    CHECK(encoded.find("tilt%7C%25") != std::string::npos);

    const DecodeResult decoded = decode_diff(encoded);
    CHECK(static_cast<bool>(decoded));
    CHECK(decoded.diff == diff);
    CHECK(encode_diff(decoded.diff) == encoded);

    std::string malformed = encoded;
    malformed[5] = 'Z';
    CHECK(!decode_diff(malformed));

    MergePolicy keep_live;
    keep_live.strategy = MergeStrategy::KeepLive;
    const VirtualApplyResult live_result =
        apply_to_virtual(live, make_merge_plan(diff, keep_live));
    CHECK(live_result.state == live);
    CHECK(live.at(dimmer) == 10.0);

    MergePolicy keep_blind;
    keep_blind.strategy = MergeStrategy::KeepBlind;
    const VirtualApplyResult blind_result =
        apply_to_virtual(live, make_merge_plan(diff, keep_blind));
    CHECK(blind_result.state == blind);

    MergePolicy per_attribute;
    per_attribute.strategy = MergeStrategy::PerAttribute;
    per_attribute.per_attribute.emplace(dimmer, Side::Blind);
    per_attribute.per_attribute.emplace(red, Side::Live);

    const MergePlan per_plan = make_merge_plan(diff, per_attribute);
    CHECK(!per_plan.entries[0].conflict);
    CHECK(!per_plan.entries[1].conflict);
    CHECK(per_plan.entries[2].conflict);
    CHECK(!per_plan.entries[2].resolution.has_value());

    const VirtualApplyResult partial =
        apply_to_virtual(live, per_plan);
    CHECK(partial.state.at(dimmer) == 20.0);
    CHECK(partial.state.at(red) == 100.0);
    CHECK(partial.state.find(special) == partial.state.end());
    CHECK(partial.unresolved_conflicts.size() == 1);
    CHECK(partial.unresolved_conflicts[0] == special);
    CHECK(live.at(dimmer) == 10.0);

    std::cout << "CHECK PASS " << (checks - failures) << "/" << checks << '\n';
    return failures == 0 ? 0 : 1;
}

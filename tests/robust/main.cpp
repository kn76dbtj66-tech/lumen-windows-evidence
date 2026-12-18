#include "lumen/robust/robust.hpp"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

std::size_t checks = 0;
std::size_t failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";   \
        }                                                                     \
    } while (false)

void test_generation() {
    const lumen::robust::Bytes base{0x10U, 0x20U, 0x30U, 0x40U};
    const auto first = lumen::robust::generate_cases(base, 12345U, 24U, 32U);
    const auto second = lumen::robust::generate_cases(base, 12345U, 24U, 32U);

    CHECK(first == second);
    CHECK(first.size() == 24U);
    CHECK(first.front().seed == 12345U);
    CHECK(first.front().index == 0U);

    bool bounded = true;
    for (const auto& fuzz_case : first) {
        bounded = bounded && fuzz_case.bytes.size() <= 32U;
    }
    CHECK(bounded);

    const auto empty = lumen::robust::generate_cases(base, 1U, 3U, 0U);
    CHECK(empty.size() == 3U);
    CHECK(empty[0].mutation == lumen::robust::MutationKind::Noop);
    CHECK(empty[0].bytes.empty());
}

void test_classification() {
    using lumen::robust::ClassificationKind;
    using lumen::robust::RunObservation;
    using lumen::robust::RunState;

    CHECK(lumen::robust::classify(
              {RunState::Returned, 3U}, 10U).kind == ClassificationKind::Pass);
    CHECK(lumen::robust::classify(
              {RunState::Crashed, 1U}, 10U).kind == ClassificationKind::Crash);
    CHECK(lumen::robust::classify(
              {RunState::TimedOut, 10U}, 10U).kind == ClassificationKind::Hang);
    CHECK(lumen::robust::classify(
              {RunState::StillRunning, 9U}, 10U).kind ==
          ClassificationKind::Inconclusive);
    CHECK(lumen::robust::classify(
              {RunState::StillRunning, 10U}, 10U).kind ==
          ClassificationKind::Hang);
    CHECK(lumen::robust::classify(
              {RunState::NotStarted, 0U}, 10U).kind ==
          ClassificationKind::NotRun);
}

void test_minimization() {
    using namespace lumen::robust;

    const std::vector<CorpusEntry> corpus{
        {{1U, 0U, MutationKind::Noop, Bytes{1U, 2U, 3U, 4U}},
          Coverage{1U}, ClassificationKind::Pass},
        {{1U, 1U, MutationKind::ByteSet, Bytes{1U}},
          Coverage{1U, 2U}, ClassificationKind::Pass},
        {{1U, 2U, MutationKind::Erase, Bytes{1U, 2U}},
          Coverage{3U}, ClassificationKind::Crash},
        {{1U, 3U, MutationKind::Insert, Bytes{1U}},
          Coverage{2U, 3U}, ClassificationKind::Hang},
        {{1U, 4U, MutationKind::Swap, Bytes{1U, 2U, 3U}},
          Coverage{1U, 2U, 3U}, ClassificationKind::Pass}
    };

    const auto minimized = minimize_corpus(corpus);
    CHECK(!minimized.empty());
    CHECK(minimized.size() < corpus.size());

    std::vector<std::uint64_t> retained_ids;
    bool has_pass = false;
    bool has_crash = false;
    bool has_hang = false;
    for (const auto& entry : minimized) {
        retained_ids.insert(
            retained_ids.end(),
            entry.coverage.begin(),
            entry.coverage.end());
        has_pass = has_pass ||
            entry.classification == ClassificationKind::Pass;
        has_crash = has_crash ||
            entry.classification == ClassificationKind::Crash;
        has_hang = has_hang ||
            entry.classification == ClassificationKind::Hang;
    }
    CHECK(has_pass && has_crash && has_hang);
    for (const auto expected : {1U, 2U, 3U}) {
        bool found = false;
        for (const auto actual : retained_ids) {
            found = found || actual == expected;
        }
        CHECK(found);
    }
    CHECK(minimize_corpus({}).empty());
}

void test_registry() {
    using namespace lumen::robust;

    RegressionRegistry registry;
    RegressionCase second;
    second.id = "case-b";
    second.expected = ClassificationKind::Hang;

    RegressionCase first;
    first.id = "case-a";
    first.expected = ClassificationKind::Crash;

    CHECK(registry.add(second));
    CHECK(registry.add(first));
    CHECK(!registry.add(first));
    CHECK(registry.find("case-a") != nullptr);
    CHECK(registry.find("missing") == nullptr);

    const auto snapshot = registry.snapshot();
    CHECK(snapshot.size() == 2U);
    CHECK(snapshot[0].id == "case-a");
    CHECK(snapshot[1].id == "case-b");
    CHECK(registry.erase("case-a"));
    CHECK(!registry.erase("case-a"));
}

void test_codec() {
    using namespace lumen::robust;

    const std::vector<CorpusEntry> corpus{
        {{77U, 2U, MutationKind::BitFlip, Bytes{0U, 1U, 255U}},
          Coverage{5U, 9U}, ClassificationKind::Crash},
        {{77U, 3U, MutationKind::Insert, Bytes{}},
          Coverage{}, ClassificationKind::Pass}
    };

    const auto encoded = encode_corpus(corpus);
    const auto decoded = decode_corpus(encoded);
    CHECK(static_cast<bool>(decoded));
    CHECK(decoded.corpus == corpus);

    auto truncated = encoded;
    truncated.pop_back();
    CHECK(!decode_corpus(truncated));

    auto trailing = encoded;
    trailing.push_back(0U);
    CHECK(!decode_corpus(trailing));

    DecodeLimits limits;
    limits.max_entries = 1U;
    CHECK(!decode_corpus(encoded, limits));
}

} // namespace

int main() {
    test_generation();
    test_classification();
    test_minimization();
    test_registry();
    test_codec();

    if (failures == 0U) {
        std::cout << "CHECK PASS " << checks << "/" << checks << "\n";
        return 0;
    }

    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << "\n";
    return 1;
}

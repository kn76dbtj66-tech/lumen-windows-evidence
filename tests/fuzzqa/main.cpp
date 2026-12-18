#include "lumen/fuzzqa/fuzzqa.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

using namespace lumen::fuzzqa;

namespace {

std::size_t check_count = 0;
std::size_t failure_count = 0;

void check(bool condition, const char* expression) {
    ++check_count;
    if (!condition) {
        ++failure_count;
        std::cerr << "FAIL " << expression << '\n';
    }
}

#define CHECK(expression) check((expression), #expression)

} // namespace

int main() {
    FunctionRegistry functions;
    SeedCorpus corpus;

    CHECK(corpus.add("empty", {}));
    CHECK(corpus.add("mixed", Bytes{4U, 0U, 2U}));
    CHECK(!corpus.add("mixed", Bytes{1U}));
    CHECK(!corpus.add("", Bytes{1U}));

    const std::vector<Property> properties{
        make_roundtrip("reverse roundtrip",
                       FunctionId::reverse,
                       FunctionId::reverse),
        make_idempotence("sort idempotence", FunctionId::sort_bytes),
        make_invariant("sorted output",
                       FunctionId::sort_bytes,
                       InvariantId::sorted)
    };

    RunConfig config;
    config.seed = 0x123456789abcdef0ULL;
    config.iterations = 16U;
    config.max_input_size = 16U;

    const RunReport report = run(properties, functions, corpus, config);
    CHECK(report.success());
    CHECK(report.executed == 54U);
    CHECK(report.passed == report.executed);
    CHECK(run(properties, functions, corpus, config).encode() == report.encode());

    RunReport decoded;
    std::string decode_error;
    CHECK(RunReport::decode(report.encode(), decoded, &decode_error));
    CHECK(decoded == report);
    CHECK(decode_error.empty());
    CHECK(!RunReport::decode("LFR1\n0\n", decoded, &decode_error));

    FunctionRegistry custom;
    const FunctionId trigger = FunctionId::custom_begin;
    const InvariantId contains_seven = InvariantId::custom_begin;

    CHECK(custom.add_transform(trigger, [](const Bytes& input) {
        Bytes output = input;
        if (std::find(output.begin(), output.end(), std::uint8_t{7U}) !=
            output.end()) {
            output.push_back(0U);
        }
        return output;
    }));
    CHECK(!custom.add_transform(trigger, [](const Bytes& input) {
        return input;
    }));
    CHECK(custom.add_invariant(contains_seven, [](const Bytes& input) {
        return std::find(input.begin(), input.end(), std::uint8_t{7U}) !=
               input.end();
    }));
    CHECK(custom.find_invariant(contains_seven) != nullptr);

    SeedCorpus failing_corpus;
    CHECK(failing_corpus.add("trigger", Bytes{1U, 7U, 2U}));

    RunConfig failing_config;
    failing_config.seed = 99U;
    failing_config.iterations = 0U;
    const RunReport failing_report =
        run({make_idempotence("custom idempotence", trigger)},
            custom,
            failing_corpus,
            failing_config);

    CHECK(!failing_report.success());
    CHECK(failing_report.executed == 1U);
    CHECK(failing_report.failures.size() == 1U);
    CHECK(failing_report.failures[0].input == Bytes({1U, 7U, 2U}));
    CHECK(failing_report.failures[0].minimized_input == Bytes{7U});
    CHECK(failing_report.failures[0].from_corpus);
    CHECK(failing_report.failures[0].message == "idempotence mismatch");

    if (failure_count == 0U) {
        std::cout << "CHECK PASS " << check_count << '/' << check_count << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (check_count - failure_count) << '/'
              << check_count << '\n';
    return 1;
}

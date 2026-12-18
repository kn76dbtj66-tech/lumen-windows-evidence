#include "lumen/oscmap/oscmap.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <string_view>

using namespace lumen::oscmap;

namespace {

int checks = 0;
int passed = 0;

#define CHECK(expression)                                      \
    do {                                                        \
        ++checks;                                               \
        if (expression) {                                       \
            ++passed;                                           \
        } else {                                                \
            std::cerr << "FAIL line " << __LINE__ << ": "       \
                      << #expression << '\n';                    \
        }                                                       \
    } while (false)

Mapping make_fader(std::string id, std::string pattern) {
    Mapping mapping;
    mapping.id = std::move(id);
    mapping.address_pattern = std::move(pattern);
    mapping.action = {ActionKind::fader, "executor-a", 2};
    mapping.argument_index = 0;
    mapping.scale = {0.0, 1.0, 0.0, 100.0, Curve::linear, 2.0, true};
    return mapping;
}

void test_patterns() {
    CHECK(address_matches("/fixture/*/level", "/fixture/1/level"));
    CHECK(!address_matches("/fixture/*", "/fixture/1/level"));
    CHECK(address_matches("/fixture/?[1-3]", "/fixture/a2"));
    CHECK(address_matches("/scene/{go,stop}", "/scene/go"));
    CHECK(address_matches("/scene/{go,stop}", "/scene/stop"));
    CHECK(!address_matches("/scene/{go,stop}", "/scene/pause"));
    CHECK(!address_matches("/bad/[", "/bad/x"));
}

void test_scaling_and_dispatch() {
    MappingTable table;
    CHECK(table.add(make_fader("fader", "/fixture/1/level")).ok);

    const auto result = table.process(
        {"/fixture/1/level", {OscAtom{0.25F}}});
    CHECK(result.valid_message);
    CHECK(result.actions.size() == 1);
    CHECK(std::abs(result.actions[0].value - 25.0) < 1e-9);
    CHECK(result.actions[0].action.target == "executor-a");

    ValueScale smooth{0.0, 1.0, 0.0, 1.0, Curve::smoothstep, 2.0, true};
    const auto mid = scale_value(smooth, 0.5);
    CHECK(mid.has_value());
    CHECK(std::abs(*mid - 0.5) < 1e-9);

    const auto rejected = table.process(
        {"/fixture/1/level", {OscAtom{std::string("not numeric")}}});
    CHECK(rejected.actions.empty());
    CHECK(rejected.rejected.size() == 1);
}

void test_conflicts_and_learn() {
    MappingTable table;
    CHECK(table.add(make_fader("wild", "/fixture/*/level")).ok);
    CHECK(table.add(make_fader("specific", "/fixture/1/level")).ok);

    const auto conflict = table.process(
        {"/fixture/1/level", {OscAtom{0.5F}}});
    CHECK(conflict.actions.empty());
    CHECK(conflict.conflicts.size() == 2);

    Mapping learned;
    learned.id = "learned";
    learned.action = {ActionKind::blackout, "master", 0};
    learned.argument_index.reset();
    CHECK(table.begin_learn(learned).ok);
    CHECK(table.learning());
    CHECK(table.learn_next({"/button/a*", {}}).ok);
    CHECK(!table.learning());

    const auto learned_result = table.process({"/button/a*", {}});
    CHECK(learned_result.actions.size() == 1);
    CHECK(learned_result.actions[0].action.kind == ActionKind::blackout);
    CHECK(std::abs(learned_result.actions[0].value - 1.0) < 1e-9);
}

void test_codec_and_validation() {
    MappingTable original;
    CHECK(original.add(make_fader("z", "/x/{one,two}")).ok);

    Mapping event;
    event.id = "a";
    event.address_pattern = "/go";
    event.action = {ActionKind::go, "executor-b", 0};
    event.argument_index.reset();
    CHECK(original.add(event).ok);

    const std::string encoded = original.encode();
    MappingTable decoded;
    CHECK(MappingTable::decode(encoded, decoded).ok);
    CHECK(decoded.encode() == encoded);
    CHECK(decoded.mappings().size() == 2);
    CHECK(decoded.mappings()[0].id == "a");

    MappingTable unchanged;
    CHECK(unchanged.add(make_fader("keep", "/keep")).ok);
    const auto bad = MappingTable::decode("invalid", unchanged);
    CHECK(!bad.ok);
    CHECK(unchanged.mappings().size() == 1);
    CHECK(unchanged.mappings()[0].id == "keep");

    CHECK(!original.add(make_fader("z", "/duplicate-id")).ok);
    CHECK(original.remove("z").ok);
    CHECK(!original.remove("missing").ok);
}

} // namespace

int main() {
    test_patterns();
    test_scaling_and_dispatch();
    test_conflicts_and_learn();
    test_codec_and_validation();
    std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
    return passed == checks ? 0 : 1;
}

#include "lumen/aihgate/aihgate.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace lumen::aihgate;

namespace {

int checks = 0;
bool failed = false;

#define CHECK(expression)                                      \
    do {                                                       \
        ++checks;                                              \
        if (!(expression)) {                                   \
            std::cerr << "FAIL line " << __LINE__ << ": "      \
                      << #expression << '\n';                 \
            failed = true;                                     \
        }                                                      \
    } while (false)

Feature complete_feature() {
    Feature feature = make_template("complete", "Complete");
    const Hook hooks[] = {
        Hook::read, Hook::suggest, Hook::preview,
        Hook::apply, Hook::teach, Hook::explain};
    for (const Hook hook : hooks) {
        HookRecord& record = feature.ai_hooks.at(hook);
        record.state = HookState::implemented;
        record.evidence = "local deterministic test evidence";
    }
    feature.ai_hooks.apply.validated = true;
    feature.ai_hooks.apply.undoable = true;
    return feature;
}

std::vector<std::string> ids(const std::vector<Feature>& features) {
    std::vector<std::string> result;
    for (const Feature& feature : features) result.push_back(feature.id);
    return result;
}

}  // namespace

int main() {
    const Feature planned = make_template("planned", "Planned");
    const FeatureGate planned_gate = evaluate(planned);
    CHECK(planned_gate.state == GateState::planned);
    CHECK(!planned_gate.physical_output_allowed);

    Feature complete = complete_feature();
    const FeatureGate complete_gate = evaluate(complete);
    CHECK(complete_gate.state == GateState::implemented);
    CHECK(!complete_gate.physical_output_allowed);
    CHECK(complete_gate.deficiencies.empty());

    Feature invalid_apply = complete;
    invalid_apply.ai_hooks.apply.validated = false;
    const FeatureGate invalid_apply_gate = evaluate(invalid_apply);
    CHECK(invalid_apply_gate.state == GateState::partial);
    CHECK(!invalid_apply_gate.physical_output_allowed);

    Feature missing_evidence = complete;
    missing_evidence.ai_hooks.teach.evidence.clear();
    CHECK(evaluate(missing_evidence).state == GateState::partial);

    Feature blocked = complete;
    blocked.ai_hooks.explain.state = HookState::blocked;
    CHECK(evaluate(blocked).state == GateState::blocked);

    Feature encoded_feature;
    encoded_feature.id = "i|d";
    encoded_feature.name = "A";
    encoded_feature.description = "line\n%";
    encoded_feature.tags = {"z", "a"};
    Registry codec;
    CHECK(codec.add(encoded_feature));

    const std::string blank_hook = "missing;0;0;";
    std::string expected = "LUMEN-AIHGATE/1\n"
                           "i%7Cd|A|line%0A%25|a,z";
    for (int i = 0; i < 6; ++i) {
        expected += "|" + blank_hook;
    }
    expected += "\n";
    const std::string encoded = codec.export_text();
    CHECK(encoded == expected);

    const auto decoded = decode(encoded);
    CHECK(decoded.has_value());
    if (decoded) {
        const Feature* round_trip = decoded->find("i|d");
        CHECK(round_trip != nullptr);
        if (round_trip) {
            CHECK(round_trip->description == "line\n%");
            CHECK((round_trip->tags == std::vector<std::string>{"a", "z"}));
        }
        CHECK(decoded->export_text() == encoded);
    }

    std::string malformed = encoded;
    malformed.replace(malformed.find("i%7Cd"), 5, "%GG");
    CHECK(!decode(malformed).has_value());

    Feature percent_feature;
    percent_feature.id = "%20";
    percent_feature.name = "Percent";
    Registry percent_registry;
    CHECK(percent_registry.add(percent_feature));
    const std::string percent_text = percent_registry.export_text();
    CHECK(percent_text.find("%2520") != std::string::npos);
    const auto percent_decoded = decode(percent_text);
    CHECK(percent_decoded.has_value());
    if (percent_decoded) {
        CHECK(percent_decoded->find("%20") != nullptr);
        CHECK(percent_decoded->export_text() == percent_text);
    }

    Feature alpha = make_template("alpha", "Amber");
    alpha.description = "first cue";
    alpha.tags = {"sharedtag"};

    Feature beta = alpha;
    beta.id = "beta";
    beta.name = "Blue";
    beta.description = "blue cue";
    beta.tags = {"violet"};

    Feature gamma = alpha;
    gamma.id = "gamma";
    gamma.name = "Amber";
    gamma.description = "third cue";

    Registry catalog;
    CHECK(catalog.add(alpha));
    CHECK(catalog.add(beta));
    CHECK(catalog.add(gamma));

    SearchOptions tag_search;
    tag_search.query = "SHAREDTAG";
    tag_search.sort = SortBy::name;
    CHECK((ids(catalog.search(tag_search)) ==
           std::vector<std::string>{"alpha", "gamma"}));

    tag_search.descending = true;
    CHECK((ids(catalog.search(tag_search)) ==
           std::vector<std::string>{"alpha", "gamma"}));

    SearchOptions state_search;
    state_search.state = GateState::planned;
    state_search.sort = SortBy::state;
    CHECK((ids(catalog.search(state_search)) ==
           std::vector<std::string>{"alpha", "beta", "gamma"}));

    SearchOptions filtered;
    filtered.tag = "violet";
    CHECK((ids(catalog.search(filtered)) == std::vector<std::string>{"beta"}));

    Feature base = make_template("shared", "Old");
    base.description = "old description";
    base.tags = {"base"};
    base.ai_hooks.suggest =
        HookRecord{HookState::planned, "left evidence", false, false};

    Feature left_only = base;
    left_only.id = "left-only";
    left_only.name = "Left only";
    left_only.description = "left description";
    left_only.tags = {"left"};

    Registry left;
    CHECK(left.add(base));
    CHECK(left.add(left_only));

    Feature incoming = base;
    incoming.name = "New";
    incoming.description = "new description";
    incoming.tags = {"right"};
    incoming.ai_hooks.read =
        HookRecord{HookState::implemented, "imported evidence", false, false};
    incoming.ai_hooks.suggest = HookRecord{};

    Feature right_only = base;
    right_only.id = "right-only";
    right_only.name = "Right only";
    right_only.description = "right description";
    right_only.tags = {"right-only-tag"};

    Registry right;
    CHECK(right.add(incoming));
    CHECK(right.add(right_only));

    CHECK(left.merge(right) == 2U);
    CHECK(left.size() == 3U);
    const Feature* merged = left.find("shared");
    CHECK(merged != nullptr);
    if (merged) {
        CHECK(merged->name == "New");
        CHECK(merged->description == "new description");
        CHECK((merged->tags == std::vector<std::string>{"base", "right"}));
        CHECK(merged->ai_hooks.read.state == HookState::implemented);
        CHECK(merged->ai_hooks.suggest.state == HookState::planned);
        CHECK(merged->ai_hooks.suggest.evidence == "left evidence");
    }
    CHECK(left.find("right-only") != nullptr);

    const std::string snapshot = left.export_text();
    Registry restored;
    CHECK(restored.import_text(snapshot));
    CHECK(restored.export_text() == snapshot);
    CHECK(restored.import_text(catalog.export_text(), true));
    CHECK(restored.size() == 6U);

    CHECK((preset_names() ==
           std::vector<std::string>{"blank", "local-demo", "read-only-demo"}));
    const auto demo_preset = make_preset("local-demo", "demo-feature");
    CHECK(demo_preset.has_value());
    if (demo_preset) {
        CHECK(evaluate(*demo_preset).state == GateState::planned);
        CHECK((demo_preset->tags == std::vector<std::string>{"demo", "local"}));
    }
    CHECK(!make_preset("unknown", "unknown-feature").has_value());

    if (failed) {
        std::cout << "CHECK FAIL " << (checks - 1) << "/" << checks << '\n';
        return 1;
    }
    std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
    return 0;
}

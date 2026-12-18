#include "lumen/depthgate/depthgate.hpp"

#include <cmath>
#include <iostream>
#include <string>
#include <vector>

using namespace lumen::depthgate;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression) do { \
    ++checks; \
    if (!(expression)) { \
        ++failures; \
        std::cerr << "FAIL line " << __LINE__ << ": " << #expression << '\n'; \
    } \
} while (false)

Feature wire_fixture() {
    Feature feature;
    feature.id = "lamp";
    feature.name = "A|B%";
    feature.tags = {"z", "a", "a"};
    feature.status = FeatureStatus::partial;
    feature.microfunctionalities.push_back(
        {"undo", "Undo;redo", GateState::pass, "docs/check,1"});
    feature.ai_hooks = {
        GateState::pass, GateState::missing, GateState::partial,
        GateState::pass, GateState::missing, GateState::pass,
    };
    feature.perf = {16.5, "frame|bench", GateState::pass, 12.25};
    feature.evidence_links = {"docs/evidence|1", "docs/second"};
    return feature;
}

}  // namespace

int main() {
    const Feature fixture = wire_fixture();
    const std::string expected =
        "DG1|id=lamp|name=A%7CB%25|status=partial|tags=a,z"
        "|micro=undo,Undo%3Bredo,pass,docs/check%2C1"
        "|ai=read:pass,suggest:missing,preview:partial,apply:pass,teach:missing,explain:pass"
        "|perf=16.5,frame%7Cbench,pass,12.25"
        "|evidence=docs/evidence%7C1,docs/second";
    CHECK(encode(fixture) == expected);

    const auto decoded = decode(expected);
    CHECK(decoded.has_value());
    CHECK(decoded->id == "lamp");
    CHECK(decoded->name == "A|B%");
    CHECK(decoded->tags.size() == 2);
    CHECK(decoded->tags[0] == "a");
    CHECK(decoded->tags[1] == "z");
    CHECK(decoded->microfunctionalities[0].evidence == "docs/check,1");
    CHECK(std::abs(decoded->perf.measured - 12.25) < 1e-9);
    CHECK(encode(*decoded) == expected);
    CHECK(!decode("DG1|id=lamp%Q0"));

    Feature copied = fixture;
    copied.name = "copy";
    CHECK(fixture.name == "A|B%");
    CHECK(copied.tags.size() == 3);

    auto professional = make_template("professional", "ready");
    CHECK(professional.has_value());
    CHECK(professional->microfunctionalities.size() == 28);
    CHECK(professional->microfunctionalities[0].state == GateState::missing);

    Feature ready = *professional;
    for (auto& item : ready.microfunctionalities) {
        item.state = GateState::pass;
        item.evidence = "tests/" + item.id;
    }
    ready.ai_hooks = {
        GateState::pass, GateState::pass, GateState::pass,
        GateState::pass, GateState::pass, GateState::pass,
    };
    ready.perf = {60.0, "depthgate-bench", GateState::pass, 35.0};
    ready.evidence_links = {"tests/depthgate"};
    const auto complete = evaluate(ready);
    CHECK(complete.depth_complete);
    CHECK(complete.failures.empty());
    CHECK(complete.status == FeatureStatus::implemented);

    Feature over_budget = ready;
    over_budget.perf.measured = 61.0;
    const auto over_budget_result = evaluate(over_budget);
    CHECK(!over_budget_result.depth_complete);
    CHECK(!over_budget_result.failures.empty());

    Feature verified;
    verified.id = "verified-without-links";
    verified.status = FeatureStatus::verified;
    const auto verified_result = evaluate(verified);
    CHECK(!verified_result.depth_complete);
    CHECK(verified_result.status == FeatureStatus::verified);

    Registry registry;
    CHECK(registry.upsert(fixture));

    Feature alpha;
    alpha.id = "alpha";
    alpha.name = "Same";
    alpha.tags = {"quiet"};
    CHECK(registry.upsert(alpha));

    Feature beta;
    beta.id = "beta";
    beta.name = "Same";
    CHECK(registry.upsert(beta));

    CHECK(search(registry, "Z").size() == 1);
    CHECK(search(registry, "A|B%").size() == 1);
    CHECK(filter(registry, FeatureStatus::partial).size() == 1);
    CHECK(filter(registry, std::nullopt, "quiet").size() == 1);

    std::vector<Feature> ties{beta, alpha};
    sort_features(ties, SortField::name, false);
    CHECK(ties[0].id == "alpha");
    CHECK(ties[1].id == "beta");

    const std::string bundle = encode_registry(registry);
    const auto restored = decode_registry(bundle);
    CHECK(restored.has_value());
    CHECK(restored->size() == 3);
    CHECK(encode_registry(*restored) == bundle);

    Registry destination;
    Feature stale = fixture;
    stale.name = "stale";
    stale.tags = {"stale"};
    CHECK(destination.upsert(stale));
    Feature keep;
    keep.id = "kept";
    CHECK(destination.upsert(keep));
    CHECK(import_into(destination, bundle));
    CHECK(destination.size() == 4);
    CHECK(destination.find("lamp")->name == fixture.name);
    CHECK((destination.find("lamp")->tags == std::vector<std::string>{"a", "z"}));
    CHECK(destination.find("kept") != nullptr);
    CHECK(!import_into(destination, "invalid"));

    CHECK(make_preset("demo", "demo-feature").has_value());
    CHECK(!make_template("unknown", "x").has_value());
    CHECK(registry.erase(std::string_view("beta")));
    CHECK(registry.find("beta") == nullptr);

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return 1;
}

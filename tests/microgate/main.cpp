#include "lumen/microgate/microgate.hpp"

#include <iostream>
#include <string>
#include <vector>

using namespace lumen::microgate;

#define CHECK(expression) do { \
    ++checks; \
    if (!(expression)) { \
        std::cerr << "CHECK FAIL: " << #expression << " at line " << __LINE__ << '\n'; \
        return 1; \
    } \
} while (false)

int main() {
    int checks = 0;

    CHECK(checklist_keys().size() == 28);
    Feature fresh = make_feature("f", "Feature");
    CHECK(fresh.checklist.size() == 28);
    CHECK(!evaluate(fresh).is_complete());

    for (auto& item : fresh.checklist) {
        item.state = ItemState::done;
        item.evidence = "spec:reviewed";
    }
    CHECK(evaluate(fresh).is_complete());
    CHECK(evaluate(fresh).completed == 28);
    fresh.checklist.front().evidence = "  \t ";
    CHECK(!evaluate(fresh).is_complete());
    fresh.checklist.front().evidence = "spec:reviewed";

    Feature small;
    small.id = "f";
    small.title = "title";
    small.summary = "line\nx";
    small.tags = {"a", "z"};
    const std::string expected =
        "{\"id\":\"f\",\"title\":\"title\",\"summary\":\"line\\nx\","
        "\"tags\":[\"a\",\"z\"],\"checklist\":[]}";
    CHECK(encode(small) == expected);
    const auto small_decoded = decode(expected);
    CHECK(small_decoded.has_value());
    CHECK(*small_decoded == small);
    CHECK(!decode("{").has_value());

    const std::string canonical = encode(fresh);
    const auto roundtrip = decode(canonical);
    CHECK(roundtrip.has_value());
    CHECK(*roundtrip == fresh);

    Registry presets;
    Feature prototype = make_feature("template", "Photon template");
    prototype.summary = "demo";
    prototype.tags = {"demo", "local"};
    CHECK(presets.add_preset({"starter", "Starter", prototype}));
    const auto instance = presets.instantiate("starter", "new-feature");
    CHECK(instance.has_value());
    CHECK(instance->id == "new-feature");
    CHECK(instance->title == prototype.title);
    CHECK(instance->tags == prototype.tags);
    CHECK(!presets.instantiate("missing", "x").has_value());
    CHECK(!presets.instantiate("starter", "").has_value());

    Feature b = make_feature("b", "Same");
    b.tags = {"lighting"};
    b.checklist.front().state = ItemState::done;
    b.checklist.front().evidence = "test:b";
    Feature d = b;
    d.id = "d";
    Feature c = make_feature("c", "Other");
    c.tags = {"lighting"};
    c.checklist.front().state = ItemState::done;
    c.checklist.front().evidence = "test:c";

    std::vector<Feature> fixtures;
    fixtures.push_back(b);
    fixtures.push_back(d);
    fixtures.push_back(c);
    Registry registry;
    CHECK(registry.import_features(fixtures));
    CHECK(registry.all().size() == 3);

    SearchOptions query;
    query.text = "LIGHTING";
    query.item_state = ItemState::done;
    query.gate_complete = false;
    query.sort = SortField::title;
    query.descending = true;
    const auto found = registry.search(query);
    CHECK(found.size() == 3);
    CHECK(found[0].id == "b");
    CHECK(found[1].id == "d");
    CHECK(found[2].id == "c");

    query.gate_complete = true;
    CHECK(registry.search(query).empty());
    query.gate_complete.reset();
    query.tag = "lighting";
    CHECK(registry.search(query).size() == 3);

    Registry incoming;
    Feature changed = b;
    changed.title = "Updated";
    std::vector<Feature> merge_fixtures;
    merge_fixtures.push_back(changed);
    merge_fixtures.push_back(make_feature("e", "Extra"));
    CHECK(incoming.import_features(merge_fixtures));
    registry.merge(incoming);
    CHECK(registry.find("b") != nullptr);
    CHECK(registry.find("b")->title == "Updated");
    CHECK(registry.find("e") != nullptr);

    const auto exported = registry.export_features();
    Registry restored;
    CHECK(restored.import_features(exported, ImportMode::replace));
    CHECK(restored.all().size() == registry.all().size());
    CHECK(restored.erase("e"));
    CHECK(restored.find("e") == nullptr);

    std::vector<Feature> invalid;
    invalid.push_back(make_feature("", "Invalid"));
    const auto before = restored.all().size();
    CHECK(!restored.import_features(invalid, ImportMode::replace));
    CHECK(restored.all().size() == before);

    std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
    return 0;
}

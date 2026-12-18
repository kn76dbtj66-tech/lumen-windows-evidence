#include "lumen/dirlite/dirlite.hpp"

#include <cmath>
#include <iostream>
#include <string>

using namespace lumen::dirlite;

int main() {
    int total = 0;
    int passed = 0;
#define CHECK(expression) do { \
        ++total; \
        if (expression) { ++passed; } \
        else { std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n"; } \
    } while (false)

    const std::vector<LiteProfile> presets = preset_profiles();
    CHECK(presets.size() == 3);
    CHECK(validate_profile(presets[0]).ok);
    CHECK(presets[0].quantization == Quantization::int4);
    CHECK(!make_preset("missing-preset").has_value());

    LiteProfile escaped = presets[1];
    escaped.id = "custom-balanced";
    escaped.name = "Balance\tline\nslash\\";
    escaped.tags = {"z-tag", "a-tag"};
    const std::string encoded = encode_profile(escaped);
    const auto decoded = decode_profile(encoded);
    CHECK(decoded.has_value());
    CHECK(decoded->name == escaped.name);
    CHECK(decoded->tags[0] == "a-tag");
    CHECK(decoded->tags[1] == "z-tag");
    CHECK(encode_profile(*decoded) == encoded);

    ProfileRegistry registry;
    CHECK(registry.add(presets[0]));
    CHECK(registry.add(presets[1]));
    CHECK(registry.add(presets[2]));
    CHECK(!registry.add(presets[0]));
    CHECK(registry.search().size() == 3);

    ProfileSearch filtered;
    filtered.quantization = Quantization::int8;
    filtered.tag = "DEMO";
    filtered.sort = SortField::latency_ms;
    const auto found = registry.search(filtered);
    CHECK(found.size() == 2);
    CHECK(found[0].estimated_latency_ms <= found[1].estimated_latency_ms);

    ProfileSearch by_text;
    by_text.text = "quality";
    CHECK(registry.search(by_text).size() == 1);

    ProfileRegistry imported;
    CHECK(imported.add(escaped));
    std::string document = registry.export_text();
    CHECK(imported.import_text(document));
    CHECK(imported.size() == 4);
    CHECK(imported.get(escaped.id).has_value());
    CHECK(imported.get(presets[1].id)->name == presets[1].name);

    const std::size_t size_before_bad_import = imported.size();
    CHECK(!imported.import_text("bad-header"));
    CHECK(imported.size() == size_before_bad_import);
    CHECK(registry.erase(presets[2].id));
    CHECK(!registry.erase(presets[2].id));

    LiteProfile too_slow = presets[0];
    too_slow.estimated_latency_ms = 101.0;
    CHECK(!validate_profile(too_slow).ok);

    IntentOutputModel model;
    IntentRequest request;
    request.universe = 5;
    request.channel = 600;
    request.value = 1.5;
    request.duration_ms = 90000;
    request.confidence = 0.9;
    request.explanation = "synthetic demo";
    const IntentResult inferred = model.infer(presets[0], request);
    CHECK(inferred.accepted);
    CHECK(inferred.intent.universe == 1);
    CHECK(inferred.intent.channel == 512);
    CHECK(std::abs(inferred.intent.value - 1.0) < 1e-9);
    CHECK(inferred.intent.duration_ms == 60000);
    CHECK(!inferred.intent.physical_output);
    CHECK(!inferred.adjustments.empty());

    SyntheticIntent unsafe = inferred.intent;
    unsafe.physical_output = true;
    const IntentResult tightened = tighten_intent(unsafe);
    CHECK(tightened.accepted);
    CHECK(!tightened.intent.physical_output);
    CHECK(tightened.adjustments[0] == "physical_output_disabled");

    request.confidence = 0.1;
    CHECK(!model.infer(presets[0], request).accepted);

#undef CHECK
    if (passed != total) return 1;
    std::cout << "CHECK PASS " << passed << "/" << total << '\n';
    return 0;
}

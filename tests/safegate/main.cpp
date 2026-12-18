#include "lumen/safegate/safegate.hpp"

#include <iostream>
#include <string>
#include <utility>
#include <vector>

using lumen::safegate::Mode;
using lumen::safegate::SafetyGate;
using lumen::safegate::SafetyRecord;
using lumen::safegate::SearchOptions;
using lumen::safegate::SortField;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++checks;                                                               \
        if (!(condition)) {                                                    \
            ++failures;                                                        \
            std::cerr << "CHECK failed at line " << __LINE__ << ": "            \
                      << #condition << '\n';                                    \
        }                                                                       \
    } while (false)

SafetyRecord ready_record(std::string id) {
    SafetyRecord record;
    record.id = std::move(id);
    record.adapter = "virtual";
    record.output_enabled = true;
    record.grand_master = 0.5;
    record.blackout = false;
    record.watchdog = true;
    record.fail_safe_on_disconnect = true;
    record.laser_interlock = true;
    record.evidence = {
        {"output_enable", "explicit operator action"},
        {"grand_master", "range checked"},
        {"blackout", "clear state checked"},
        {"watchdog", "watchdog checked"},
        {"fail_safe_on_disconnect", "disconnect checked"},
        {"laser_interlock", "interlock checked"}
    };
    return record;
}

bool has_failure(const lumen::safegate::Evaluation& evaluation,
                 const std::string& failure) {
    for (const std::string& item : evaluation.failures) {
        if (item == failure) {
            return true;
        }
    }
    return false;
}

} // namespace

int main() {
    SafetyGate gate;
    SafetyRecord demo_record = ready_record("demo");
    CHECK(gate.register_adapter(demo_record));
    CHECK(gate.find("demo") != nullptr);
    CHECK(!gate.find("demo")->output_enabled);
    CHECK(!gate.enable_output("demo"));
    CHECK(!gate.evaluate("demo").allowed);
    CHECK(has_failure(gate.evaluate("demo"), "demo_mode"));
    CHECK(!gate.register_adapter(demo_record));

    gate.set_mode(Mode::physical);
    CHECK(!gate.evaluate("demo").allowed);
    CHECK(gate.enable_output("demo"));
    CHECK(gate.evaluate("demo").allowed);
    gate.set_mode(Mode::demo);
    CHECK(!gate.find("demo")->output_enabled);
    CHECK(!gate.evaluate("demo").allowed);
    CHECK(!gate.enable_output("demo"));

    SafetyRecord incomplete = ready_record("incomplete");
    incomplete.evidence.clear();
    CHECK(gate.register_adapter(incomplete));
    gate.set_mode(Mode::physical);
    CHECK(gate.enable_output("incomplete"));
    const auto incomplete_result = gate.evaluate("incomplete");
    CHECK(!incomplete_result.allowed);
    CHECK(has_failure(incomplete_result, "missing_evidence:output_enable"));
    CHECK(has_failure(incomplete_result, "missing_evidence:laser_interlock"));
    CHECK(gate.set_evidence("incomplete", "output_enable", "operator action"));
    CHECK(!gate.find("incomplete")->output_enabled);
    CHECK(!gate.evaluate("incomplete").allowed);
    CHECK(!gate.set_evidence("incomplete", "unknown", "value"));

    SafetyRecord encoded_record = ready_record("unit|5");
    encoded_record.adapter = "net/device";
    encoded_record.tags = {"z", "a,one", "a", "a"};
    encoded_record.evidence = {
        {"watchdog", "tested:ok"},
        {"output_enable", "user %"}
    };
    const std::string encoded = SafetyGate::encode(encoded_record);
    const std::string expected =
        "SG1\tid=unit%7C5\tadapter=net%2Fdevice\toutput_enabled=1"
        "\tgrand_master=0.5\tblackout=0\twatchdog=1"
        "\tfail_safe_on_disconnect=1\tlaser_interlock=1"
        "\ttags=a,a%2Cone,z"
        "\tevidence=output_enable:user%20%25,watchdog:tested%3Aok";
    CHECK(encoded == expected);

    std::string decode_error;
    const auto decoded = SafetyGate::decode(encoded, &decode_error);
    CHECK(decoded.has_value());
    CHECK(decode_error.empty());
    CHECK(decoded->id == "unit|5");
    CHECK(decoded->tags.size() == 3);
    CHECK((decoded->tags == std::vector<std::string>{"a", "a,one", "z"}));
    CHECK(decoded->evidence.at("watchdog") == "tested:ok");
    CHECK(SafetyGate::encode(*decoded) == encoded);

    SafetyRecord percent_record = ready_record("literal%7Cid");
    const auto percent_decoded = SafetyGate::decode(SafetyGate::encode(percent_record));
    CHECK(percent_decoded.has_value());
    CHECK(percent_decoded->id == "literal%7Cid");
    CHECK(SafetyGate::encode(*percent_decoded).find("literal%257Cid") !=
          std::string::npos);
    CHECK(!SafetyGate::decode("bad", &decode_error).has_value());
    CHECK(!decode_error.empty());

    std::vector<SafetyRecord> fixtures;
    SafetyRecord first = ready_record("shared");
    first.adapter = "serial";
    first.grand_master = 0.1;
    first.tags = {"amber"};
    first.evidence = {{"watchdog", "old"}};
    fixtures.push_back(first);
    fixtures.push_back(fixtures.front());
    CHECK(fixtures[0].adapter == fixtures[1].adapter);
    CHECK(fixtures[0].evidence == fixtures[1].evidence);
    fixtures.back().grand_master = 0.8;
    fixtures.back().tags = {"blue", "amber"};
    fixtures.back().evidence["watchdog"] = "new";
    fixtures.push_back(ready_record("other"));

    SafetyGate merged(Mode::physical);
    for (const SafetyRecord& fixture : fixtures) {
        CHECK(merged.merge_adapter(fixture));
    }
    CHECK(merged.list().size() == 2);
    CHECK(merged.find("shared")->grand_master == 0.8);
    CHECK((merged.find("shared")->tags ==
           std::vector<std::string>{"amber", "blue"}));
    CHECK(merged.find("shared")->evidence.at("watchdog") == "new");
    CHECK(!merged.find("shared")->output_enabled);

    SafetyGate searchable(Mode::physical);
    SafetyRecord alpha = ready_record("a");
    alpha.adapter = "ArtNet";
    alpha.tags = {"amber"};
    SafetyRecord beta = ready_record("b");
    beta.adapter = "ArtNet";
    beta.tags = {"blue"};
    beta.grand_master = 0.8;
    SafetyRecord gamma = ready_record("c");
    gamma.adapter = "serial";
    gamma.tags = {"blue"};
    gamma.grand_master = 0.8;
    CHECK(searchable.register_adapter(alpha));
    CHECK(searchable.register_adapter(beta));
    CHECK(searchable.register_adapter(gamma));
    CHECK(searchable.enable_output("b"));
    CHECK(searchable.enable_output("c"));

    SearchOptions search;
    search.text = "BLUE";
    search.sort_by = SortField::grand_master;
    search.descending = true;
    const auto blue_results = searchable.search(search);
    CHECK(blue_results.size() == 2);
    CHECK(blue_results[0].id == "b");
    CHECK(blue_results[1].id == "c");

    search.adapter_filter = "serial";
    const auto serial_results = searchable.search(search);
    CHECK(serial_results.size() == 1);
    CHECK(serial_results[0].id == "c");

    search.adapter_filter.reset();
    search.text.clear();
    search.output_enabled = false;
    search.sort_by = SortField::id;
    search.descending = true;
    const auto disabled_results = searchable.search(search);
    CHECK(disabled_results.size() == 1);
    CHECK(disabled_results[0].id == "a");

    SafetyGate source(Mode::physical);
    CHECK(source.register_adapter(ready_record("b")));
    CHECK(source.register_adapter(ready_record("a")));
    CHECK(source.enable_output("b"));
    const std::string exported = source.export_all();
    CHECK(exported.find("id=a") < exported.find("id=b"));

    SafetyGate imported(Mode::physical);
    std::vector<std::string> import_errors;
    CHECK(imported.import_all(exported, &import_errors));
    CHECK(import_errors.empty());
    CHECK(imported.list().size() == 2);
    CHECK(!imported.find("b")->output_enabled);
    CHECK(!imported.evaluate("b").allowed);
    CHECK(!imported.import_all("invalid", &import_errors));
    CHECK(import_errors.size() == 1);

    CHECK(imported.apply_preset("a", "ready"));
    CHECK(imported.find("a")->grand_master == 0.5);
    CHECK(!imported.find("a")->blackout);
    CHECK(imported.find("a")->evidence.empty());
    CHECK(!imported.find("a")->output_enabled);
    CHECK(imported.apply_template("a", "locked"));
    CHECK(imported.find("a")->blackout);
    CHECK((SafetyGate::preset_names() == std::vector<std::string>{"locked", "ready"}));

    std::cout << (failures == 0 ? "CHECK PASS " : "CHECK FAIL ")
              << (checks - failures) << '/' << checks << '\n';
    return failures == 0 ? 0 : 1;
}

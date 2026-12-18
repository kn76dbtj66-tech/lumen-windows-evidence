#include "lumen/cueguard/cueguard.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

using namespace lumen::cueguard;

namespace {

void check(bool condition, const char* expression, int line, int& passed, int& total) {
    ++total;
    if (condition) {
        ++passed;
    } else {
        std::cerr << "CHECK FAIL line " << line << ": " << expression << '\n';
    }
}

CueList named_list(std::string id, std::string name, std::vector<std::string> tags) {
    CueList list;
    list.id = std::move(id);
    list.name = std::move(name);
    list.tags = std::move(tags);
    return list;
}

} // namespace

#define CHECK(expression) check((expression), #expression, __LINE__, passed, total)

int main() {
    int passed = 0;
    int total = 0;

    CHECK(!physical_output_enabled);

    CueList encoded_list;
    encoded_list.id = "list\t1";
    encoded_list.name = "Amber\nCue";
    encoded_list.tags = {"zeta", "alpha"};

    Cue cue;
    cue.id = "cue-1";
    cue.name = "Main";
    cue.fade_in_s = 0.25;
    cue.fade_out_s = 0.5;
    cue.follow_s = 0.75;
    cue.strobe_hz = 0.0;
    cue.intensity_peak = 1.0;
    cue.tags = {"z", "a"};
    encoded_list.cues.push_back(cue);

    const std::string expected_encoding =
        "LUMEN-CUEGUARD\t1\n"
        "L\tlist\\t1\tAmber\\nCue\t2\talpha\tzeta\n"
        "C\tcue-1\tMain\t0.25\t0.5\t0.75\t\t0\t1\t0\t2\ta\tz";
    const std::string actual_encoding = encode(encoded_list);
    CHECK(actual_encoding == expected_encoding);

    std::string decode_error;
    const auto decoded = decode(actual_encoding, &decode_error);
    CHECK(decoded.has_value());
    if (decoded) {
        const std::vector<std::string> expected_list_tags{"alpha", "zeta"};
        const std::vector<std::string> expected_cue_tags{"a", "z"};
        CHECK(decoded->id == encoded_list.id);
        CHECK(decoded->name == encoded_list.name);
        CHECK(decoded->tags == expected_list_tags);
        CHECK(decoded->cues.size() == 1);
        if (!decoded->cues.empty()) {
            CHECK(decoded->cues[0].tags == expected_cue_tags);
            CHECK(decoded->cues[0].follow_s == cue.follow_s);
            CHECK(decoded->cues[0].hang_s == cue.hang_s);
        }
    }

    CueList unsafe;
    unsafe.id = "unsafe";
    unsafe.name = "Rapid Sequence";
    Cue high_first;
    high_first.id = "high-1";
    high_first.intensity_peak = 0.9;
    high_first.strobe_hz = 4.0;
    high_first.follow_s = 0.1;
    Cue low;
    low.id = "low";
    low.intensity_peak = 0.1;
    low.follow_s = 0.1;
    Cue high_last;
    high_last.id = "high-2";
    high_last.intensity_peak = 0.9;
    unsafe.cues = {high_first, low, high_last};

    const Evaluation blocked = evaluate(unsafe);
    CHECK(blocked.blocked);
    CHECK(std::any_of(blocked.findings.begin(), blocked.findings.end(),
        [](const Finding& finding) { return finding.rule == "strobe.rate"; }));
    CHECK(std::any_of(blocked.findings.begin(), blocked.findings.end(),
        [](const Finding& finding) { return finding.rule == "flash.sequence"; }));

    SafetyProfile warning_profile;
    warning_profile.strobe_mode = GuardMode::warn;
    warning_profile.rapid_sequence_mode = GuardMode::warn;
    const Evaluation warned = evaluate(unsafe, warning_profile);
    CHECK(!warned.blocked);
    CHECK(warned.has_warnings());

    CueList blackout_list;
    blackout_list.id = "blackout";
    Cue blackout;
    blackout.id = "cue-blackout";
    blackout.blackout = true;
    blackout.intensity_peak = 0.0;
    blackout_list.cues.push_back(blackout);
    const Evaluation blackout_result = evaluate(blackout_list);
    CHECK(!blackout_result.blocked);
    CHECK(std::any_of(blackout_result.findings.begin(), blackout_result.findings.end(),
        [](const Finding& finding) { return finding.rule == "blackout"; }));

    CueList amber = named_list("fixture-z", "Amber Lamp", {"amber-mark", "keep"});
    CueList blue = named_list("fixture-b", "Blue Lamp", {"keep"});
    CueList twin_c = named_list("fixture-c", "Twin Lamp", {"keep"});
    CueList twin_a = named_list("fixture-a", "Twin Lamp", {"keep"});

    CueList copied = amber;
    CHECK(copied == amber);
    copied.tags.push_back("changed");
    CHECK(amber.tags.size() == 2);
    CHECK(copied.tags.size() == 3);

    Registry source;
    CHECK(source.insert(amber));
    CHECK(source.insert(blue));
    CHECK(source.insert(twin_c));
    CHECK(source.insert(twin_a));

    const auto default_search = source.search();
    CHECK(default_search.size() == 4);
    CHECK(default_search.front().name == "Amber Lamp");

    SearchOptions descending;
    descending.sort_by = SortField::name;
    descending.descending = true;
    const auto descending_search = source.search(descending);
    CHECK(descending_search.size() == 4);
    CHECK(descending_search.front().id == "fixture-a");

    descending.query = "amber-mark";
    descending.tag = "keep";
    const auto filtered_descending = source.search(descending);
    CHECK(filtered_descending.size() == 1);
    CHECK(filtered_descending.front().id == "fixture-z");

    Registry merged;
    CueList old_amber = named_list("fixture-z", "Old Name", {});
    CHECK(merged.insert(old_amber));
    merged.merge(source);
    const std::vector<std::string> expected_ids{
        "fixture-a", "fixture-b", "fixture-c", "fixture-z"};
    CHECK(merged.ids() == expected_ids);
    CHECK(merged.find("fixture-z") != nullptr);
    CHECK(merged.find("fixture-z")->name == "Amber Lamp");

    const std::string exported = merged.export_text();
    Registry imported;
    CHECK(imported.import_text(exported, &decode_error));
    CHECK(imported.ids() == expected_ids);
    const auto before_bad_import = imported.ids();
    CHECK(!imported.import_text("not a cue list", &decode_error));
    CHECK(imported.ids() == before_bad_import);

    Registry preset_registry;
    const auto presets = built_in_presets();
    CHECK(presets.size() == 2);
    CHECK(preset_registry.add_preset("safe_fade", "my-safe", "My Safe Demo"));
    CHECK(preset_registry.find("my-safe") != nullptr);
    CHECK(preset_registry.find("my-safe")->name == "My Safe Demo");
    CHECK(built_in_templates().size() == 1);

    CueTemplate cue_template;
    cue_template.required_tags = {"required"};
    cue_template.min_cues = 2;
    cue_template.max_strobe_hz = 3.0;
    CueList template_candidate;
    template_candidate.id = "candidate";
    Cue template_cue;
    template_cue.id = "candidate-cue";
    template_candidate.cues.push_back(template_cue);
    const TemplateEvaluation template_result =
        evaluate_template(template_candidate, cue_template);
    CHECK(!template_result.matches);
    CHECK(template_result.failed_count() == 2);
    CHECK(template_result.missing_count() == 0);
    CHECK(std::all_of(template_result.checks.begin(), template_result.checks.end(),
        [](const TemplateCheck& item) { return item.present; }));

    if (passed != total) {
        return 1;
    }
    std::cout << "CHECK PASS " << passed << '/' << total << '\n';
    return 0;
}

#include "lumen/talkplan/talkplan.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <string_view>
#include <vector>

using namespace lumen::talkplan;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(condition)                                                      \
    do {                                                                      \
        ++checks;                                                             \
        if (!(condition)) {                                                   \
            ++failures;                                                       \
            std::cerr << "CHECK FAIL " #condition "\n";                       \
        }                                                                     \
    } while (false)

ConversationSession make_session(std::string id, std::string name,
                                 std::string venue, std::string tag,
                                 Intent intent) {
    ConversationSession session;
    session.id = std::move(id);
    session.name = std::move(name);
    session.intent = intent;
    session.situation.venue = std::move(venue);
    session.situation.event_type = "Concert";
    Fixture fixture;
    fixture.id = session.id + "-fixture";
    fixture.kind = "wash";
    fixture.tags.push_back(std::move(tag));
    session.situation.fixtures.push_back(std::move(fixture));
    return session;
}

bool has_value(const std::vector<std::string>& values, std::string_view value) {
    return std::find(values.begin(), values.end(), value) != values.end();
}

}  // namespace

int main() {
    CHECK(extract_intent("Please use Director mode for this") ==
          Intent::director_request);
    CHECK(extract_intent("How do I save this look?") == Intent::how_to);
    CHECK(extract_intent("Where is the fixture finder?") == Intent::find_feature);
    CHECK(extract_intent("The output has an error") == Intent::diagnose_problem);
    CHECK(extract_intent("Hello there") == Intent::unknown);

    ConversationSession incomplete;
    const HandoffEvaluation missing = evaluate_director_handoff(incomplete);
    const std::vector<std::string> expected_missing{
        "venue", "event_type", "fixtures"};
    CHECK(!missing.ready);
    CHECK((missing.missing == expected_missing));
    incomplete.situation.venue = "Hall";
    incomplete.situation.event_type = "Concert";
    incomplete.situation.fixtures.push_back(Fixture{"f1", "wash", {}});
    CHECK(evaluate_director_handoff(incomplete).ready);

    ConversationSession base = make_session("merge", "Base", "Hall", "old",
                                            Intent::how_to);
    const Fixture original_fixture = base.situation.fixtures.front();
    Fixture changed_copy = original_fixture;
    changed_copy.tags = {"new"};
    Fixture additional;
    additional.id = "merge-extra";
    additional.kind = "spot";
    additional.tags = {"accent"};

    ConversationSession incoming;
    incoming.id = "merge";
    incoming.situation.fixtures.push_back(changed_copy);
    incoming.situation.fixtures.push_back(additional);
    CHECK((original_fixture.tags == std::vector<std::string>{"old"}));
    merge_session(base, incoming);
    const std::vector<std::string> merged_tags{"new", "old"};
    CHECK(base.situation.fixtures.size() == 2);
    CHECK((base.situation.fixtures[1].tags == merged_tags));
    CHECK(base.situation.fixtures[1].kind == "wash");
    CHECK(base.name == "Base");

    Planner planner;
    CHECK(planner.upsert_session(make_session("a", "Alpha", "Hall", "beam",
                                              Intent::how_to)));
    CHECK(planner.upsert_session(make_session("b", "Zeta", "Hall", "beam",
                                              Intent::how_to)));
    CHECK(planner.upsert_session(make_session("c", "Omega", "Gallery", "beam",
                                              Intent::diagnose_problem)));
    SearchOptions search;
    search.text = "beam";
    search.intent = Intent::how_to;
    search.venue = "hall";
    search.sort = SortField::name;
    search.descending = true;
    const std::vector<ConversationSession> results = planner.search(search);
    CHECK(results.size() == 2);
    CHECK(results[0].id == "b");
    CHECK(results[1].id == "a");

    Planner tied;
    CHECK(tied.upsert_session(make_session("tie-b", "Same", "Hall", "one",
                                           Intent::how_to)));
    CHECK(tied.upsert_session(make_session("tie-a", "Same", "Hall", "two",
                                           Intent::how_to)));
    SearchOptions descending;
    descending.sort = SortField::name;
    descending.descending = true;
    const std::vector<ConversationSession> ties = tied.search(descending);
    CHECK(ties.size() == 2);
    CHECK(ties[0].id == "tie-a");
    CHECK(ties[1].id == "tie-b");

    ConversationSession serial;
    serial.id = "s1";
    serial.name = "A|B";
    serial.user_explanation = "help";
    serial.intent = Intent::how_to;
    serial.situation.venue = "Hall";
    serial.situation.event_type = "Gig";
    serial.situation.mood = "Calm";
    Fixture fixture;
    fixture.id = "f";
    fixture.kind = "spot";
    fixture.tags = {"zeta", "alpha"};
    serial.situation.fixtures.push_back(fixture);
    serial.technician_questions.push_back("Q?");
    const std::string encoded = encode_session(serial);
    const std::string expected =
        "v1|s1|A%7CB|help|how_to|Hall|Gig|Calm|f,spot,alpha,zeta|Q%3F|0|0|0|none";
    CHECK(encoded == expected);

    ConversationSession decoded;
    std::string error;
    CHECK(decode_session(encoded, decoded, &error));
    CHECK(decoded.id == "s1");
    CHECK((decoded.situation.fixtures.front().tags ==
           std::vector<std::string>{"alpha", "zeta"}));
    CHECK(encode_session(decoded) == encoded);
    CHECK(!decode_session("v2", decoded, &error));
    CHECK(!error.empty());

    SessionTemplate session_template;
    session_template.id = "hall-template";
    session_template.name = "Hall setup";
    session_template.criteria.venue = "Ballroom";
    CHECK(planner.upsert_session(make_session("candidate", "Candidate", "Hall",
                                              "stage", Intent::how_to)));
    CHECK(planner.upsert_template(session_template));
    const TemplateEvaluation template_result =
        planner.evaluate_template("candidate", "hall-template");
    CHECK(!template_result.passed);
    CHECK(has_value(template_result.failed, "venue"));
    CHECK(!has_value(template_result.missing, "venue"));

    BudgetPreset preset;
    preset.id = "compact";
    preset.name = "Compact local model";
    preset.budget.quantized_size_mb = 1200;
    preset.budget.context_tokens = 4096;
    preset.budget.latency_budget_ms = 250;
    preset.budget.degrade_level = DegradeLevel::medium;
    CHECK(planner.upsert_preset(preset));
    CHECK(planner.apply_preset("candidate", "compact"));
    const auto budgeted = planner.find_session("candidate");
    CHECK(budgeted.has_value());
    CHECK(budgeted->budget.quantized_size_mb == 1200);
    CHECK(budgeted->budget.degrade_level == DegradeLevel::medium);

    Planner imported;
    CHECK(imported.import_data(encode_session(serial), false, &error));
    const auto round_trip = imported.find_session("s1");
    CHECK(round_trip.has_value());
    CHECK(encode_session(*round_trip) == encoded);
    const std::string valid_then_invalid =
        encode_session(make_session("new", "New", "Hall", "tag", Intent::how_to)) +
        "\nnot-a-record";
    CHECK(!imported.import_data(valid_then_invalid, false, &error));
    CHECK(imported.all_sessions().size() == 1);
    CHECK(!error.empty());

    const std::string_view erase_id{"s1"};
    CHECK(imported.erase_session(erase_id));
    CHECK(!imported.find_session("s1").has_value());

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << "\n";
        return 0;
    }
    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << "\n";
    return 1;
}

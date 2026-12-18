#include "lumen/talkplan/talkplan_c.h"
#include "lumen/talkplan/talkplan.hpp"
extern "C" int lumen_talkplan_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    using namespace lumen::talkplan;
    Planner planner;
    ConversationSession s; s.id = "verdi"; s.name = "Teatro Verdi";
    s.user_explanation = "Please use Director mode for this concert";
    s.intent = extract_intent(s.user_explanation);
    s.situation.venue = "Teatro"; s.situation.event_type = "Concert"; s.situation.mood = "elegant";
    s.situation.fixtures = {Fixture{"wash-1", "wash", {"front"}}, Fixture{"beam-1", "beam", {"back"}}};
    s.budget = {900, 8192, 250, DegradeLevel::low};
    planner.upsert_session(s);
    ConversationSession help; help.id = "help"; help.name = "Aiuto tecnico";
    help.user_explanation = "How do I save this look?";
    help.intent = extract_intent(help.user_explanation);
    planner.upsert_session(help);
    const auto handoff = evaluate_director_handoff(s);
    SearchOptions q; q.intent = Intent::director_request;
    Planner dec; std::string err;
    const bool codec = dec.import_data(planner.export_data(), true, &err) && dec.all_sessions().size() == 2;
    out[0] = static_cast<double>(planner.all_sessions().size());
    out[1] = handoff.ready ? 1.0 : 0.0;
    out[2] = static_cast<double>(planner.search(q).size());
    out[3] = static_cast<double>(s.situation.fixtures.size());
    out[4] = static_cast<double>(s.budget.quantized_size_mb);
    out[5] = static_cast<double>(s.budget.latency_budget_ms);
    out[6] = codec ? 1.0 : 0.0;
    return 7;
}

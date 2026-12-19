// Coordinator C ABI for Luna Max S41.02 situation understanding model.
#include "lumen/situation/situation.hpp"
using namespace lumen::situation;
extern "C" {
int lumen_situation_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Situation s = understand({"theatre", "phase:doors", "audience:families",
                              "constraint:no strobe", "mood:celebratory"});
    Completeness c = completeness(s);
    auto qs = clarifying_questions(Situation{});
    auto back = decode(encode(s));
    bool codec = back && back->venue_type == s.venue_type && back->mood == s.mood;
    out[0] = s.venue_type == "theater" ? 1 : 0;
    out[1] = static_cast<double>(c.filled_slots);
    out[2] = c.score;
    out[3] = static_cast<double>(s.constraints.size());
    out[4] = static_cast<double>(qs.size());
    out[5] = codec ? 1 : 0;
    out[6] = s.mood == "celebratory" ? 1 : 0;
    return 7;
}
}

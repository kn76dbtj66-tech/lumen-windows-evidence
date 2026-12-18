// Coordinator C ABI for Luna Max S41.08 conversational safety model.
#include "lumen/convsafety/convsafety.hpp"
using namespace lumen::convsafety;
extern "C" {
int lumen_convsafety_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Guard g;
    Decision d1 = g.authorize(Request{{Action::apply, "apply look"}, true, true}, 1000);
    Decision d2 = g.authorize(Request{{Action::physical_tx, "tx"}, true, true}, 2000);
    Decision d3 = g.authorize(Request{{Action::laser, "laser"}, true, true}, 3000);
    Policy loose; loose.confirmation = ConfirmationPolicy::none; loose.forbidden.clear();
    bool tighten_rejected = !g.tighten_policy(loose);
    Policy back;
    bool codec = decode_policy(encode_policy(g.policy()), back) && back.valid();
    out[0] = d1.authorized ? 1 : 0;
    out[1] = d2.outcome == Outcome::denied_forbidden ? 1 : 0;
    out[2] = d3.outcome == Outcome::denied_forbidden ? 1 : 0;
    out[3] = tighten_rejected ? 1 : 0;
    out[4] = codec ? 1 : 0;
    out[5] = static_cast<double>(g.audit().size());
    out[6] = classify(Intent{Action::blackout, "bo"}) == Risk::dangerous ? 1 : 0;
    return 7;
}
}

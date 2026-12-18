// Coordinator C ABI for Luna Max S41.07 voice conversation session.
#include "lumen/voiceconv/voiceconv.hpp"
using namespace lumen::voiceconv;
extern "C" {
int lumen_voiceconv_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Session s(Config{5000, 30000, 1});
    bool ptt = s.press_to_talk(0) &&
               s.release_to_talk("blackout palco", true, 1000);
    bool begun = s.begin_next(1100) &&
                 s.state() == State::AwaitingConfirmation;
    bool confirmed = s.confirm(true, 2000) &&
                     s.state() == State::Processing;
    bool done = s.complete_current() &&
                s.history().back().outcome == Outcome::Completed;
    Session t(Config{10, 100, 0});
    t.press_to_talk(0);
    t.release_to_talk("risky", true, 1);
    t.begin_next(2);
    bool timeout = t.tick(22) == TickResult::ConfirmationTimedOut &&
                   t.state() == State::TimedOut;
    auto back = Session::decode(s.encode());
    out[0] = ptt ? 1 : 0;
    out[1] = begun ? 1 : 0;
    out[2] = confirmed ? 1 : 0;
    out[3] = done ? 1 : 0;
    out[4] = timeout ? 1 : 0;
    out[5] = back && back->history().size() == 1 ? 1 : 0;
    out[6] = static_cast<double>(s.history().size());
    return 7;
}
}

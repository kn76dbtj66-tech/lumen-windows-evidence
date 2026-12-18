// Coordinator C ABI for Luna Max S41.12 conversational UI state core.
#include "lumen/convui/convui.hpp"
using namespace lumen::convui;
extern "C" {
int lumen_convui_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Session s;
    s.add_message(Role::User, "siamo in teatro, scena lenta");
    s.begin_streaming();
    s.queue_stream_token("Ok, ", 100);
    s.queue_stream_token("profilo theatre.", 200);
    s.advance_clock(150);
    double mid = static_cast<double>(s.pending_token_count());
    s.advance_clock(200);
    s.finish_streaming();
    DiffCard card; card.id = "profile-1"; card.title = "Profilo theatre";
    card.before = "concert"; card.after = "theatre";
    s.add_diff(card);
    auto chips = s.generate_suggestions();
    auto nodes = s.accessibility_nodes();
    std::string ser = s.serialize();
    Session s2; bool rt = s2.deserialize(ser);
    s.resolve_diff("profile-1", true);
    out[0] = static_cast<double>(s.messages().size());
    out[1] = mid;
    out[2] = static_cast<double>(chips.size());
    out[3] = static_cast<double>(nodes.size());
    out[4] = rt ? 1 : 0;
    out[5] = s.diffs()[0].state == DiffState::Accepted ? 1 : 0;
    out[6] = static_cast<double>(ser.size());
    return 7;
}
}

// M11.03 scheduler/playlist C ABI demo. Virtual clock only, no output.
#include "lumen/schedpl/schedpl.hpp"
using namespace lumen::schedpl;
extern "C" {
int lumen_schedpl_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    SchedPl p;
    bool ok = p.add_item({1, "Intro", 60}) && p.add_item({2, "Main", 30}) &&
              p.add_item({3, "Finale", 90}) && p.set_fade(10);
    auto pos = p.position_at(75);
    bool next = pos && pos->item_id == 2 && p.next_item(2).value_or(0) == 3;
    p.add_entry({10, 1, weekday_bit(Weekday::Mon), 20 * 60, 3600, 0, true});
    p.add_entry({11, 2, weekday_bit(Weekday::Mon), 20 * 60 + 30, 3600, 5, true});
    VirtualClock clock{Weekday::Mon, 19 * 3600.0};
    auto nxt = p.next_scheduled(clock);
    auto fade = p.fade_at(55);
    double fade_to = fade ? fade->sample(5).to : -1;
    p.set_shuffle(true, 42);
    bool shuffle_det = p.play_order(0) == p.play_order(0);
    auto wrapped = p.position_at(180);
    SchedPl restored;
    bool codec = SchedPl::decode(p.encode(), restored) &&
                 restored.items() == p.items();
    out[0] = ok && next ? 1 : 0;
    out[1] = static_cast<double>(p.conflicts().size());
    out[2] = nxt ? nxt->delta_sec / 60.0 : -1;
    out[3] = fade_to;
    out[4] = shuffle_det ? 1 : 0;
    out[5] = wrapped && wrapped->cycle == 1 ? 1 : 0;
    out[6] = codec ? 1 : 0;
    return 7;
}
}

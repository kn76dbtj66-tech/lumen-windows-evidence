#include "lumen/ccfeat/ccfeat_c.h"
#include "lumen/ccfeat/ccfeat.hpp"
extern "C" int lumen_ccfeat_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    using namespace lumen::ccfeat;
    Registry reg;
    auto mk = [](const char* id, const char* cat, int n, double bright, double hue) {
        Video v; v.id = id; v.category = cat; v.license = "CC BY 4.0"; v.tags = {"cc", "verified"};
        for (int i = 0; i < n; ++i) {
            Sample s; s.brightness = bright; s.hue_degrees = hue; s.saturation = 0.6; s.motion = 0.3;
            s.cut = (i % 30 == 29); s.flash = (i % 60 == 59);
            v.samples.push_back(s);
        }
        v.tempo_bpm = 124.0;
        return v;
    };
    reg.add(mk("cc-concert-1", "concerti", 3600, 0.45, 210.0));
    reg.add(mk("cc-dj-1", "dj-club", 7200, 0.35, 300.0));
    reg.add(mk("cc-teatro-1", "teatro", 1800, 0.55, 40.0));
    const auto agg = aggregate_categories(reg.search());
    double hours = 0.0;
    for (const auto& [cat, a] : agg) hours += a.hours;
    const auto ev = evaluate(*reg.find("cc-concert-1"));
    double train = 0.0;
    for (const auto& v : reg.search()) if (assign_split(v.id) == Split::train) train += 1.0;
    const auto enc = encode(*reg.find("cc-dj-1"));
    const auto dec = decode(enc);
    out[0] = static_cast<double>(reg.size());
    out[1] = hours;
    out[2] = ev.mean_brightness;
    out[3] = ev.cut_rate_per_minute;
    out[4] = train;
    out[5] = static_cast<double>(agg.size());
    out[6] = (dec && dec->id == "cc-dj-1") ? 1.0 : 0.0;
    return 7;
}

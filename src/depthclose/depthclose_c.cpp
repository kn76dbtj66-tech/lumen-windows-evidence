#include "lumen/depthclose/depthclose_c.h"
#include "lumen/depthclose/depthclose.hpp"
extern "C" int lumen_depthclose_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    using namespace lumen::depthclose;
    Tracker t;
    t.add_section({"S08", "Cue", {}, {}});
    t.add_section({"S28", "Director", {}, {}});
    auto mk = [](const char* id, bool complete) {
        Row r; r.id = id; r.title = id; r.tags = {"depth", "closure"};
        r.micro = {{MicroKind::Interaction, "tap", "Tap", complete},
                   {MicroKind::Data, "save", "Save", complete},
                   {MicroKind::Robustness, "recover", "Recover", complete}};
        if (complete) {
            r.ai = {true, true, true, true, true, true};
            r.perf = {true, true, true, 10.0, 4.0};
            r.evidence = {true, true, true};
        }
        return r;
    };
    t.add_row("S08", mk("S08.01", true));
    t.add_row("S08", mk("S08.02", false));
    t.add_row("S28", mk("S28.01", false));
    SearchOptions q; q.readiness = ReadinessFilter::VerifiedReady;
    const auto ready = t.search(q);
    Tracker dec; std::string err;
    const bool codec = Tracker::decode(t.encode(), dec, &err) && dec.encode() == t.encode();
    out[0] = 3.0;
    out[1] = static_cast<double>(ready.size());
    out[2] = t.overall_closure();
    out[3] = t.section_closure("S08");
    out[4] = static_cast<double>(t.missing_items().size());
    out[5] = verified_ready(mk("x", true)) ? 1.0 : 0.0;
    out[6] = codec ? 1.0 : 0.0;
    return 7;
}

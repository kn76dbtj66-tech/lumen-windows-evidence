#include "lumen/diagdata/diagdata_c.h"
#include "lumen/diagdata/diagdata.hpp"
int lumen_diagdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::diagdata;
    SnapshotRegistry registry; std::string error;
    Snapshot snap; snap.id="boot"; snap.captured_at_ms=1000;
    snap.metrics={{"frame_time",310,"us"},{"allocations",0,"count"},{"fixtures",296,"count"}};
    snap.tags={"demo","perf"};
    registry.upsert(snap, &error);
    Snapshot snap2=snap; snap2.id="show"; snap2.captured_at_ms=2000;
    registry.upsert(snap2, &error);
    Profile profile; profile.name="demo"; profile.snapshots={snap,snap2};
    Preset preset; preset.name="perf"; preset.filter.tag="perf";
    upsert_preset(profile, preset, &error);
    auto encoded = encode_profile(profile, &error);
    Profile decoded;
    bool codec = !encoded.empty() && decode_profile(encoded, decoded, &error) &&
                 decoded.snapshots.size() == profile.snapshots.size();
    out[0]=static_cast<double>(registry.size());
    out[1]=static_cast<double>(profile.presets.size());
    out[2]=static_cast<double>(snap.metrics.size());
    out[3]=static_cast<double>(snap.metrics[0].value);
    out[4]=static_cast<double>(snap.metrics[1].value);
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

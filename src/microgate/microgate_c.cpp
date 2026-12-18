#include "lumen/microgate/microgate_c.h"
#include "lumen/microgate/microgate.hpp"
int lumen_microgate_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::microgate;
    Registry registry;
    registry.upsert(make_feature("S02.01", "Shell UI"));
    registry.upsert(make_feature("S36.01", "Windows packaging"));
    int complete = 0;
    for (const auto& feature : registry.all())
        if (evaluate(feature).is_complete()) ++complete;
    auto hits = registry.search(SearchOptions{});
    auto encoded = encode(registry.all().front());
    auto decoded = decode(encoded);
    bool codec = decoded.has_value() && encode(*decoded) == encoded;
    out[0]=static_cast<double>(registry.all().size());
    out[1]=static_cast<double>(checklist_keys().size());
    out[2]=static_cast<double>(complete);
    out[3]=static_cast<double>(hits.size());
    out[4]=static_cast<double>(encoded.size());
    out[5]=complete==0?1.0:0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}

#include "lumen/qtgate/qtgate_c.h"
#include "lumen/qtgate/qtgate.hpp"
int lumen_qtgate_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::qtgate;
    Registry registry = make_windows_template();
    auto readiness = evaluate(registry);
    auto hits = search(registry, SearchOptions{});
    auto encoded = encode(registry);
    auto decoded = decode(encoded);
    bool codec = decoded.ok() && encode(*decoded.value) == encoded;
    out[0]=static_cast<double>(registry.kits.size());
    out[1]=static_cast<double>(registry.presets.size());
    out[2]=readiness.ready?1.0:0.0;
    out[3]=static_cast<double>(hits.size());
    out[4]=static_cast<double>(encoded.size());
    out[5]=readiness.windows_execution_performed?1.0:0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}

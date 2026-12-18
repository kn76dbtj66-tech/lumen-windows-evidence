// Coordinator C ABI for Luna Max S33.03 log viewer/support bundle.
#include "lumen/logview/logview.hpp"
using namespace lumen::logview;
extern "C" {
int lumen_logview_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Store store(8);
    store.set_clock(1000);
    for (int i = 0; i < 12; ++i) {
        store.log(i % 4 == 0 ? Level::Warning : Level::Info,
                  i % 2 ? "director" : "patch",
                  "event " + std::to_string(i),
                  i == 3 ? StringMap{{"api_key", "sk-secret"}}
                         : StringMap{});
        store.advance_clock(100);
    }
    Filter warn; warn.at_least = Level::Warning;
    auto warns = store.snapshot(warn);
    auto bundle = make_support_bundle(store, {{"lumen", "2.04"}},
                                      {{"profile", "theatre"}});
    std::string json = export_json(bundle);
    bool redacted = json.find("sk-secret") == std::string::npos;
    out[0] = static_cast<double>(store.size());
    out[1] = static_cast<double>(store.dropped_count());
    out[2] = static_cast<double>(warns.size());
    out[3] = redacted ? 1 : 0;
    out[4] = bundle.manifest.logs_checksum.size() > 0 ? 1 : 0;
    out[5] = static_cast<double>(json.size());
    out[6] = export_text(bundle).size() > 0 ? 1 : 0;
    return 7;
}
}

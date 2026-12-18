#include "lumen/macrobust/macrobust_c.h"
#include "lumen/macrobust/macrobust.hpp"
int lumen_macrobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::macrobust;
    Profile profile;
    profile.macros = {{"macro-a", "Blackout", true, {"gm 0"}}, {"macro-b", "House", true, {"house 100"}}};
    profile.triggers = {{"trig-a", "macro-a", TriggerKind::manual, "", 0, true},
                        {"trig-b", "macro-b", TriggerKind::event, "preshow", 0, true}};
    profile.schedules = {{"sched-b", "trig-b", 0x7f, 1080, 1140, true}};
    auto issues = validate(profile);
    auto encoded = encode(profile);
    auto decoded = encoded.ok ? decode(encoded.text) : DecodeResult{};
    auto corrupt = encoded.text;
    if (!corrupt.empty()) corrupt.back() = corrupt.back() == '0' ? '1' : '0';
    auto bad = decode(corrupt);
    out[0] = static_cast<double>(profile.macros.size());
    out[1] = static_cast<double>(profile.triggers.size());
    out[2] = static_cast<double>(profile.schedules.size());
    out[3] = static_cast<double>(issues.size());
    out[4] = !bad.ok ? 1.0 : 0.0;
    out[5] = static_cast<double>(static_cast<int>(recovery_policy(ErrorCode::duplicate_id)));
    out[6] = decoded.ok ? 1.0 : 0.0;
    return 7;
}

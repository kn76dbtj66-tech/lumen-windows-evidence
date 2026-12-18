#include "lumen/adaptmap/adaptmap_c.h"
#include "lumen/adaptmap/adaptmap.hpp"
extern "C" int lumen_adaptmap_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    using namespace lumen::adaptmap;
    Registry reg;
    Adapter demo; demo.id = "virtual"; demo.kind = Kind::virtual_demo;
    demo.ports = {"v1", "v2"}; demo.universes_supported = {1, 2}; demo.connected = true;
    Adapter pro; pro.id = "enttec-pro"; pro.kind = Kind::enttec_pro;
    pro.ports = {"usb0"}; pro.universes_supported = {1}; pro.connected = true;
    reg.add_adapter(demo);
    reg.add_adapter(pro);
    reg.add_mapping({1, "virtual", "v1", 100, MergeMode::htp});
    reg.add_mapping({2, "enttec-pro", "usb0", 100, MergeMode::ltp});
    SafetyContext ctx; ctx.grand_master = 1.0; ctx.blackout = false; ctx.watchdog_ok = true;
    const double demo_allowed = reg.evaluate("virtual", ctx).allowed ? 1.0 : 0.0;
    const double pro_blocked = reg.evaluate("enttec-pro", ctx).allowed ? 0.0 : 1.0;
    reg.set_output_enabled("enttec-pro", true);
    const double pro_allowed = reg.evaluate("enttec-pro", ctx).allowed ? 1.0 : 0.0;
    SafetyContext blackout = ctx; blackout.blackout = true;
    const double blackout_blocks = reg.evaluate("enttec-pro", blackout).allowed ? 0.0 : 1.0;
    reg.set_connected("enttec-pro", false);
    const double failsafe = reg.fail_safe_blackout() ? 1.0 : 0.0;
    std::string err;
    const auto dec = decode(reg.encode(), &err);
    const bool codec = dec && dec->encode() == reg.encode();
    out[0] = static_cast<double>(reg.adapters().size());
    out[1] = static_cast<double>(reg.mappings().size());
    out[2] = demo_allowed;
    out[3] = pro_blocked;
    out[4] = pro_allowed;
    out[5] = blackout_blocks + failsafe;
    out[6] = codec ? 1.0 : 0.0;
    return 7;
}

// Coordinator C ABI for Luna Max S05.05 fixture library packs.
#include "lumen/libpack/libpack.hpp"
using namespace lumen::libpack;
extern "C" {
int lumen_libpack_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Pack a{{"wash-pack", "1.0.0", "LUMEN", "MIT", 2},
           {make_entry("wash.a", "ch12"), make_entry("wash.b", "ch16")}};
    Pack a2{{"wash-pack", "1.1.0", "LUMEN", "MIT", 2},
            {make_entry("wash.a", "ch12v2"), make_entry("wash.b", "ch16")}};
    Pack clash{{"other", "1.0.0", "X", "MIT", 1},
               {make_entry("wash.a", "different")}};
    auto install = plan_install({}, a);
    auto conflict = plan_install(install.state_after, clash);
    auto update = plan_update(install.state_after, a2);
    auto rollback = plan_rollback(update);
    auto remove = plan_remove(update.state_after, "wash-pack");
    out[0] = install.ready() ? 1 : 0;
    out[1] = conflict.status == PlanStatus::Conflict ? 1 : 0;
    out[2] = update.ready() ? 1 : 0;
    out[3] = rollback.ready() ? 1 : 0;
    out[4] = remove.ready() ? 1 : 0;
    out[5] = compare_versions("1.1.0", "1.0.9") == VersionOrder::Greater ? 1 : 0;
    out[6] = verify_entry(a.fixtures[0]) ? 1 : 0;
    return 7;
}
}

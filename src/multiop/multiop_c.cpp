// Coordinator C ABI for Luna Max S27.02 multi-operator protocol model.
#include "lumen/multiop/multiop.hpp"
using namespace lumen::multiop;
extern "C" {
int lumen_multiop_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Session s("show-a");
    bool joined = s.join("alice", Role::Admin, 10) && s.join("bob", Role::Operator, 10) &&
                  s.join("viewer", Role::Viewer, 10);
    bool viewer_blocked = !s.has_permission("viewer", Permission::Write) &&
                          !s.acquire_lock("viewer", LockKind::Programmer);
    bool lock = s.acquire_lock("alice", LockKind::Programmer) &&
                !s.acquire_lock("bob", LockKind::Programmer);
    VersionVector av{{"alice", 1}};
    bool applied = s.apply_value("alice", "cue/1", "Alice", av) == ApplyResult::Applied;
    auto bv = s.next_version("bob", "cue/1");
    bool conflict = bv && s.apply_value("bob", "cue/1", "Bob", *bv) == ApplyResult::Applied &&
                    s.value("cue/1") == "Bob";
    std::string wire = s.encode();
    auto dec = Session::decode(wire);
    bool codec = dec && dec->encode() == wire;
    s.heartbeat("alice", 17); s.heartbeat("viewer", 17);
    auto expired = s.expire_stale(18, 5);
    out[0] = joined ? 1 : 0;
    out[1] = viewer_blocked ? 1 : 0;
    out[2] = lock ? 1 : 0;
    out[3] = applied && conflict ? 1 : 0;
    out[4] = codec ? 1 : 0;
    out[5] = static_cast<double>(expired.size());
    out[6] = s.is_present("alice", 18, 5) ? 1 : 0;
    return 7;
}
}

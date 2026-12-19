#include "lumen/multiop/multiop.hpp"

#include <iostream>
#include <string>
#include <utility>
#include <vector>

using lumen::multiop::ApplyResult;
using lumen::multiop::LockKind;
using lumen::multiop::Permission;
using lumen::multiop::Role;
using lumen::multiop::Session;
using lumen::multiop::VersionVector;

namespace {

int checks = 0;
int failures = 0;

#define CHECK(...)                                                            \
    do {                                                                      \
        ++checks;                                                             \
        if (!(__VA_ARGS__)) {                                                 \
            ++failures;                                                       \
            std::cerr << "FAIL " << __LINE__ << ": " << #__VA_ARGS__ << '\n'; \
        }                                                                     \
    } while (false)

} // namespace

int main() {
    Session session("show-a");

    CHECK(session.id() == "show-a");
    CHECK(session.join("alice", Role::Admin, 10));
    CHECK(session.join("bob", Role::Operator, 10));
    CHECK(session.join("viewer", Role::Viewer, 10));
    CHECK(!session.join("alice", Role::Operator, 10));
    CHECK(session.member_role("alice") == Role::Admin);
    CHECK(session.member_permissions("bob").has_value());
    CHECK(session.has_permission("viewer", Permission::Read));
    CHECK(!session.has_permission("viewer", Permission::Write));
    CHECK(!session.acquire_lock("viewer", LockKind::Programmer));

    CHECK(session.heartbeat("bob", 12));
    CHECK(!session.heartbeat("bob", 11));
    CHECK(session.is_present("bob", 16, 5));
    CHECK(!session.is_present("bob", 18, 5));
    CHECK(!session.is_present("missing", 12, 5));

    CHECK(session.acquire_lock("alice", LockKind::Programmer));
    CHECK(session.lock_owner(LockKind::Programmer) == "alice");
    CHECK(!session.acquire_lock("bob", LockKind::Programmer));
    CHECK(!session.release_lock("bob", LockKind::Programmer));
    CHECK(session.acquire_lock("bob", LockKind::Executor, "exec-1"));
    CHECK(session.lock_owner(LockKind::Executor, "exec-1") == "bob");
    CHECK(session.acquire_lock("bob", LockKind::Executor, "exec-1"));
    CHECK(session.release_lock("alice", LockKind::Executor, "exec-1"));
    CHECK(!session.lock_owner(LockKind::Executor, "exec-1"));
    CHECK(session.acquire_lock("bob", LockKind::Executor, "exec-1"));

    VersionVector alice_v1{{"alice", 1}};
    VersionVector bob_v1{{"bob", 1}};
    CHECK(session.apply_value("alice", "cue/1", "Alice",
                              alice_v1) == ApplyResult::Applied);
    CHECK(session.apply_value("bob", "cue/1", "Bob",
                              bob_v1) == ApplyResult::Applied);
    CHECK(session.value("cue/1") == "Bob");
    CHECK(session.apply_value("alice", "cue/1", "Alice",
                              alice_v1) == ApplyResult::Ignored);

    const auto bob_v2 = session.next_version("bob", "cue/1");
    CHECK(bob_v2.has_value());
    CHECK(bob_v2->at("bob") == 2);
    CHECK(session.apply_value("bob", "cue/1", "Bob v2",
                              *bob_v2) == ApplyResult::Applied);
    CHECK(session.value("cue/1") == "Bob v2");

    CHECK(session.apply_value("alice", "tie", "a",
                              alice_v1) == ApplyResult::Applied);
    CHECK(session.apply_value("alice", "tie", "z",
                              alice_v1) == ApplyResult::Applied);
    CHECK(session.value("tie") == "z");

    VersionVector empty_version;
    CHECK(session.apply_value("alice", "bad", "value",
                              empty_version) == ApplyResult::Rejected);
    CHECK(session.apply_value("viewer", "bad", "value",
                              alice_v1) == ApplyResult::Rejected);
    CHECK(!session.next_version("viewer", "bad"));

    CHECK(session.heartbeat("alice", 17));
    CHECK(session.heartbeat("viewer", 17)); // coordinator fix: viewer also stale
    const std::string wire = session.encode();
    const auto decoded = Session::decode(wire);
    CHECK(decoded.has_value());
    CHECK(decoded->encode() == wire);
    CHECK(decoded->value("cue/1") == "Bob v2");
    CHECK(decoded->lock_owner(LockKind::Programmer) == "alice");

    std::string malformed = wire;
    malformed[0] = 'X';
    CHECK(!Session::decode(malformed));
    CHECK(!Session::decode(wire + "unexpected\n"));

    const std::vector<std::string> expired = session.expire_stale(18, 5);
    CHECK(expired.size() == 1);
    CHECK(expired.front() == "bob");
    CHECK(!session.member_role("bob"));
    CHECK(!session.lock_owner(LockKind::Executor, "exec-1"));
    CHECK(session.is_present("alice", 18, 5));
    CHECK(session.leave("alice"));
    CHECK(!session.lock_owner(LockKind::Programmer));
    CHECK(!session.leave("alice"));

    if (failures != 0) {
        std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks
                  << '\n';
        return 1;
    }
    std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
    return 0;
}

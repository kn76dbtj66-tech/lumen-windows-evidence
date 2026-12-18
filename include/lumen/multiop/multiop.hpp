#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::multiop {

enum class Role : std::uint8_t {
    Viewer = 0,
    Operator = 1,
    Admin = 2
};

enum class Permission : std::uint32_t {
    None = 0,
    Read = 1U << 0U,
    Write = 1U << 1U,
    Lock = 1U << 2U,
    Manage = 1U << 3U
};

using PermissionMask = std::uint32_t;
using VersionVector = std::map<std::string, std::uint64_t, std::less<>>;

constexpr PermissionMask permission_bit(Permission permission) noexcept {
    return static_cast<PermissionMask>(permission);
}

enum class LockKind : std::uint8_t {
    Programmer = 0,
    Executor = 1
};

enum class ApplyResult {
    Applied,
    Ignored,
    Rejected
};

class Session {
public:
    explicit Session(std::string session_id);

    static constexpr PermissionMask permissions_for(Role role) noexcept {
        switch (role) {
        case Role::Viewer:
            return permission_bit(Permission::Read);
        case Role::Operator:
            return permission_bit(Permission::Read) |
                   permission_bit(Permission::Write) |
                   permission_bit(Permission::Lock);
        case Role::Admin:
            return permission_bit(Permission::Read) |
                   permission_bit(Permission::Write) |
                   permission_bit(Permission::Lock) |
                   permission_bit(Permission::Manage);
        }
        return 0;
    }

    const std::string& id() const noexcept;

    bool join(std::string operator_id, Role role,
              std::uint64_t initial_heartbeat = 0,
              std::string* error = nullptr);
    bool join_with_permissions(std::string operator_id, Role role,
                               PermissionMask permissions,
                               std::uint64_t initial_heartbeat = 0,
                               std::string* error = nullptr);
    bool leave(std::string_view operator_id);

    bool heartbeat(std::string_view operator_id, std::uint64_t tick,
                   std::string* error = nullptr);
    bool is_present(std::string_view operator_id, std::uint64_t now,
                    std::uint64_t timeout) const;
    std::vector<std::string> expire_stale(std::uint64_t now,
                                          std::uint64_t timeout);

    bool has_permission(std::string_view operator_id,
                        Permission permission) const;
    std::optional<Role> member_role(std::string_view operator_id) const;
    std::optional<PermissionMask>
    member_permissions(std::string_view operator_id) const;

    bool acquire_lock(std::string_view operator_id, LockKind kind,
                      std::string resource = {},
                      std::string* error = nullptr);
    bool release_lock(std::string_view operator_id, LockKind kind,
                      std::string resource = {},
                      std::string* error = nullptr);
    std::optional<std::string> lock_owner(LockKind kind,
                                          std::string resource = {}) const;

    std::optional<VersionVector>
    next_version(std::string_view operator_id, std::string_view key) const;
    ApplyResult apply_value(std::string_view operator_id, std::string key,
                            std::string value, VersionVector version,
                            std::string* error = nullptr);
    std::optional<std::string> value(std::string_view key) const;
    std::optional<VersionVector>
    value_version(std::string_view key) const;

    std::string encode() const;
    static std::optional<Session> decode(std::string_view bytes,
                                         std::string* error = nullptr);

private:
    struct Member {
        Role role;
        PermissionMask permissions;
        std::uint64_t join_sequence;
        std::uint64_t last_heartbeat;
    };

    struct Lock {
        std::string owner;
        std::uint64_t generation;
    };

    struct VersionedValue {
        std::string value;
        VersionVector version;
        std::string writer;
    };

    static bool valid_lock_resource(LockKind kind,
                                    std::string_view resource) noexcept;

    std::string id_;
    std::uint64_t next_join_sequence_ = 1;
    std::uint64_t next_lock_generation_ = 1;
    std::map<std::string, Member, std::less<>> members_;
    std::map<std::pair<LockKind, std::string>, Lock> locks_;
    std::map<std::string, VersionedValue, std::less<>> values_;
};

} // namespace lumen::multiop

#pragma once
// LUMEN users & sessions: roles (operator / programmer / admin), permission
// checks, session lock + idle expiry, and multi-user edit merge conflicts.
// Local/demo only; PINs are stored as a salted hash (not a security product).
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::show {

enum class Role { Operator, Programmer, Admin };

enum class Permission : std::uint32_t {
    View = 1u << 0,
    Playback = 1u << 1,        // GO, faders, blackout
    EditCues = 1u << 2,
    EditPatch = 1u << 3,
    EditAutomation = 1u << 4,
    ManageUsers = 1u << 5,
    ManageNetwork = 1u << 6,   // virtual protocol config (demo: no transmit)
    OverrideLock = 1u << 7,
};
[[nodiscard]] std::uint32_t permissionsFor(Role r);
[[nodiscard]] bool roleHas(Role r, Permission p);
[[nodiscard]] const char* roleName(Role r);

struct User {
    std::string id;
    std::string name;
    Role role = Role::Operator;
    bool enabled = true;
    std::string pinHash;       // empty = no PIN required
    void setPin(const std::string& pin);
    [[nodiscard]] bool verifyPin(const std::string& pin) const;
};

struct Session {
    std::string id;
    std::string userId;
    double createdSec = 0;
    double lastActivitySec = 0;
    bool locked = false;
    std::string lockReason;
};

class SessionManager {
public:
    // First user may be added freely (bootstrap); afterwards the acting
    // session must hold ManageUsers. Pass actingSessionId="" for bootstrap.
    bool addUser(User user, const std::string& actingSessionId = "");
    bool setUserEnabled(const std::string& userId, bool on,
                        const std::string& actingSessionId);
    bool setUserRole(const std::string& userId, Role role,
                     const std::string& actingSessionId);
    [[nodiscard]] const User* findUser(const std::string& userId) const;
    [[nodiscard]] std::size_t userCount() const { return users_.size(); }

    std::optional<std::string> login(const std::string& userId,
                                     const std::string& pin, double nowSec);
    bool logout(const std::string& sessionId);
    [[nodiscard]] const Session* findSession(const std::string& sessionId) const;
    [[nodiscard]] std::size_t activeSessionCount() const { return sessions_.size(); }
    bool touch(const std::string& sessionId, double nowSec);
    // Lock own session, or another's with OverrideLock. Unlock: owner with
    // correct PIN, or a session holding OverrideLock.
    bool lock(const std::string& sessionId, const std::string& bySessionId,
              std::string reason = "");
    bool unlock(const std::string& sessionId, const std::string& bySessionId,
                const std::string& pin = "");
    // Remove sessions idle longer than timeoutSec; returns count removed.
    int expireIdle(double nowSec, double timeoutSec);
    // Central gate: session exists, not locked, user enabled, has permission.
    [[nodiscard]] bool authorize(const std::string& sessionId, Permission p) const;
private:
    std::map<std::string, User> users_;
    std::map<std::string, Session> sessions_;
    std::uint64_t nextSession_ = 1;
};

// ---- multi-user merge -------------------------------------------------------
struct Edit {
    std::string entityId;      // e.g. "cue:3"
    std::string field;         // e.g. "fadeIn"
    std::string value;
    std::string userId;
    std::uint64_t baseVersion = 0;  // version the editor saw
    double timestampSec = 0;
};
enum class EditResult { Applied, AlreadySame, Conflict, Rejected };
struct Conflict {
    Edit incoming;
    std::string currentValue;
    std::string currentUserId;
    std::uint64_t currentVersion = 0;
};
enum class ConflictResolution { KeepCurrent, TakeIncoming, MergedValue };

class SharedDocument {
public:
    // If sessions given, editor must hold EditCues (else Rejected).
    EditResult applyEdit(const Edit& edit, const SessionManager* sessions = nullptr,
                         const std::string& sessionId = "");
    [[nodiscard]] std::optional<std::string> value(const std::string& entity,
                                                   const std::string& field) const;
    [[nodiscard]] std::uint64_t version(const std::string& entity,
                                        const std::string& field) const;
    [[nodiscard]] const std::vector<Conflict>& conflicts() const { return conflicts_; }
    bool resolveConflict(std::size_t index, ConflictResolution how,
                         const std::string& mergedValue = "");
    [[nodiscard]] std::size_t fieldCount() const { return fields_.size(); }
private:
    struct FieldState { std::string value; std::string userId; std::uint64_t version = 0; };
    std::map<std::string, FieldState> fields_;  // "entity\0field"
    std::vector<Conflict> conflicts_;
    static std::string key(const std::string& e, const std::string& f) { return e + '\0' + f; }
};

}  // namespace lumen::show

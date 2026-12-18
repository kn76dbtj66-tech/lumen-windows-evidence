// LUMEN users & sessions implementation. See users.hpp.
#include "lumen/show/users.hpp"
#include <cstdio>
#include <iterator>

namespace lumen::show {

std::uint32_t permissionsFor(Role r) {
    using P = Permission;
    std::uint32_t base = std::uint32_t(P::View) | std::uint32_t(P::Playback);
    if (r == Role::Operator) return base;
    std::uint32_t prog = base | std::uint32_t(P::EditCues) | std::uint32_t(P::EditPatch) |
                         std::uint32_t(P::EditAutomation);
    if (r == Role::Programmer) return prog;
    return prog | std::uint32_t(P::ManageUsers) | std::uint32_t(P::ManageNetwork) |
           std::uint32_t(P::OverrideLock);
}
bool roleHas(Role r, Permission p) { return permissionsFor(r) & std::uint32_t(p); }
const char* roleName(Role r) {
    switch (r) {
        case Role::Operator: return "operator";
        case Role::Programmer: return "programmer";
        case Role::Admin: return "admin";
    }
    return "?";
}

namespace {
// FNV-1a over salt+pin, hex. Demo-grade only (documented in header).
std::string hashPin(const std::string& userId, const std::string& pin) {
    std::uint64_t h = 1469598103934665603ull;
    for (char c : userId + ":" + pin) { h ^= (unsigned char)c; h *= 1099511628211ull; }
    char buf[20];
    std::snprintf(buf, sizeof buf, "%016llx", (unsigned long long)h);
    return buf;
}
}  // namespace

void User::setPin(const std::string& pin) { pinHash = pin.empty() ? "" : hashPin(id, pin); }
bool User::verifyPin(const std::string& pin) const {
    return pinHash.empty() || pinHash == hashPin(id, pin);
}

bool SessionManager::addUser(User user, const std::string& actingSessionId) {
    if (user.id.empty() || users_.count(user.id)) return false;
    if (!users_.empty() && !authorize(actingSessionId, Permission::ManageUsers))
        return false;
    users_.emplace(user.id, std::move(user));
    return true;
}
bool SessionManager::setUserEnabled(const std::string& userId, bool on,
                                    const std::string& acting) {
    if (!authorize(acting, Permission::ManageUsers)) return false;
    auto it = users_.find(userId);
    if (it == users_.end()) return false;
    it->second.enabled = on;
    if (!on)  // disabling kicks the user's sessions
        for (auto s = sessions_.begin(); s != sessions_.end();)
            s = (s->second.userId == userId) ? sessions_.erase(s) : std::next(s);
    return true;
}
bool SessionManager::setUserRole(const std::string& userId, Role role,
                                 const std::string& acting) {
    if (!authorize(acting, Permission::ManageUsers)) return false;
    auto it = users_.find(userId);
    if (it == users_.end()) return false;
    it->second.role = role;
    return true;
}
const User* SessionManager::findUser(const std::string& userId) const {
    auto it = users_.find(userId);
    return it == users_.end() ? nullptr : &it->second;
}

std::optional<std::string> SessionManager::login(const std::string& userId,
                                                 const std::string& pin, double nowSec) {
    auto it = users_.find(userId);
    if (it == users_.end() || !it->second.enabled || !it->second.verifyPin(pin))
        return std::nullopt;
    Session s;
    s.id = "sess-" + std::to_string(nextSession_++);
    s.userId = userId;
    s.createdSec = s.lastActivitySec = nowSec;
    sessions_.emplace(s.id, s);
    return s.id;
}
bool SessionManager::logout(const std::string& sessionId) {
    return sessions_.erase(sessionId) > 0;
}
const Session* SessionManager::findSession(const std::string& sessionId) const {
    auto it = sessions_.find(sessionId);
    return it == sessions_.end() ? nullptr : &it->second;
}
bool SessionManager::touch(const std::string& sessionId, double nowSec) {
    auto it = sessions_.find(sessionId);
    if (it == sessions_.end() || it->second.locked) return false;
    it->second.lastActivitySec = nowSec;
    return true;
}
bool SessionManager::lock(const std::string& sessionId, const std::string& by,
                          std::string reason) {
    auto it = sessions_.find(sessionId);
    if (it == sessions_.end()) return false;
    if (by != sessionId && !authorize(by, Permission::OverrideLock)) return false;
    it->second.locked = true;
    it->second.lockReason = std::move(reason);
    return true;
}
bool SessionManager::unlock(const std::string& sessionId, const std::string& by,
                            const std::string& pin) {
    auto it = sessions_.find(sessionId);
    if (it == sessions_.end() || !it->second.locked) return false;
    bool ok = false;
    if (by == sessionId) {
        const User* u = findUser(it->second.userId);
        ok = u && u->verifyPin(pin);
    } else {
        ok = authorize(by, Permission::OverrideLock);
    }
    if (!ok) return false;
    it->second.locked = false;
    it->second.lockReason.clear();
    return true;
}
int SessionManager::expireIdle(double nowSec, double timeoutSec) {
    int removed = 0;
    for (auto it = sessions_.begin(); it != sessions_.end();) {
        if (nowSec - it->second.lastActivitySec > timeoutSec) {
            it = sessions_.erase(it);
            ++removed;
        } else ++it;
    }
    return removed;
}
bool SessionManager::authorize(const std::string& sessionId, Permission p) const {
    const Session* s = findSession(sessionId);
    if (!s || s->locked) return false;
    const User* u = findUser(s->userId);
    return u && u->enabled && roleHas(u->role, p);
}

// ---- shared document ----------------------------------------------------------
EditResult SharedDocument::applyEdit(const Edit& edit, const SessionManager* sessions,
                                     const std::string& sessionId) {
    if (edit.entityId.empty() || edit.field.empty()) return EditResult::Rejected;
    if (sessions && !sessions->authorize(sessionId, Permission::EditCues))
        return EditResult::Rejected;
    const std::string k = key(edit.entityId, edit.field);
    auto it = fields_.find(k);
    if (it == fields_.end()) {
        if (edit.baseVersion != 0) {  // editor based on a version we don't have
            conflicts_.push_back(Conflict{edit, "", "", 0});
            return EditResult::Conflict;
        }
        fields_[k] = FieldState{edit.value, edit.userId, 1};
        return EditResult::Applied;
    }
    if (it->second.value == edit.value) return EditResult::AlreadySame;
    if (edit.baseVersion != it->second.version) {
        conflicts_.push_back(Conflict{edit, it->second.value, it->second.userId,
                                      it->second.version});
        return EditResult::Conflict;
    }
    it->second.value = edit.value;
    it->second.userId = edit.userId;
    ++it->second.version;
    return EditResult::Applied;
}
std::optional<std::string> SharedDocument::value(const std::string& e,
                                                 const std::string& f) const {
    auto it = fields_.find(key(e, f));
    return it == fields_.end() ? std::nullopt : std::optional<std::string>(it->second.value);
}
std::uint64_t SharedDocument::version(const std::string& e, const std::string& f) const {
    auto it = fields_.find(key(e, f));
    return it == fields_.end() ? 0 : it->second.version;
}
bool SharedDocument::resolveConflict(std::size_t index, ConflictResolution how,
                                     const std::string& mergedValue) {
    if (index >= conflicts_.size()) return false;
    Conflict c = conflicts_[index];
    conflicts_.erase(conflicts_.begin() + std::ptrdiff_t(index));
    if (how == ConflictResolution::KeepCurrent) return true;
    const std::string k = key(c.incoming.entityId, c.incoming.field);
    auto& st = fields_[k];
    st.value = how == ConflictResolution::TakeIncoming ? c.incoming.value : mergedValue;
    st.userId = c.incoming.userId;
    ++st.version;
    return true;
}

}  // namespace lumen::show

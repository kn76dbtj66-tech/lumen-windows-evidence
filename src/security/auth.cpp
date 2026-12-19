#include "lumen/security/auth.hpp"
#include <algorithm>
#include <cctype>
#include <sstream>

namespace lumen::security {
namespace {
std::string lower(std::string s) {
    for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool validUsername(const std::string& u) {
    if (u.size() < 2 || u.size() > 64) return false;
    for (char c : u)
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '.' || c == '_' || c == '-'))
            return false;
    return true;
}
} // namespace

bool roleCan(AuthRole role, Permission p) {
    using R = AuthRole; using P = Permission;
    switch (role) {
    case R::Admin: return true;
    case R::Programmer:
        return p != P::ManageUsers && p != P::NetworkConfig;
    case R::Operator:
        return p == P::ViewShow || p == P::RunCues || p == P::Blackout ||
               p == P::ExportShow || p == P::DirectorAuto;
    case R::Viewer:
        return p == P::ViewShow;
    }
    return false;
}
const char* roleName(AuthRole r) {
    switch (r) {
    case AuthRole::Viewer: return "viewer";
    case AuthRole::Operator: return "operator";
    case AuthRole::Programmer: return "programmer";
    case AuthRole::Admin: return "admin";
    }
    return "operator";
}
bool roleFromName(const std::string& s, AuthRole& out) {
    const std::string l = lower(s);
    if (l == "viewer") out = AuthRole::Viewer;
    else if (l == "operator") out = AuthRole::Operator;
    else if (l == "programmer") out = AuthRole::Programmer;
    else if (l == "admin") out = AuthRole::Admin;
    else return false;
    return true;
}

std::string PasswordPolicy::check(const std::string& username,
                                  const std::string& password) const {
    if (password.size() < minLength)
        return "password too short (min " + std::to_string(minLength) + ")";
    if (password.size() > 256) return "password too long";
    bool lo = false, up = false, dig = false, sym = false;
    for (char c : password) {
        lo |= std::islower(static_cast<unsigned char>(c)) != 0;
        up |= std::isupper(static_cast<unsigned char>(c)) != 0;
        dig |= std::isdigit(static_cast<unsigned char>(c)) != 0;
        sym |= !std::isalnum(static_cast<unsigned char>(c));
    }
    if (requireMixedCase && !(lo && up)) return "password needs upper and lower case";
    if (requireDigit && !dig) return "password needs a digit";
    if (requireSymbol && !sym) return "password needs a symbol";
    if (!username.empty() && lower(password).find(lower(username)) != std::string::npos)
        return "password must not contain the username";
    static const char* kCommon[] = {"password","12345678","qwerty123","letmein123",
        "lumen1234","lighting1","grandma123","dmx123456","admin1234","changeme1"};
    const std::string l = lower(password);
    for (const char* c : kCommon)
        if (l.find(c) != std::string::npos) return "password is too common";
    bool allSame = true;
    for (char c : password) allSame &= c == password[0];
    if (allSame) return "password is a single repeated character";
    return "";
}

PasswordRecord hashPassword(const std::string& password, std::uint32_t iterations) {
    PasswordRecord r;
    r.iterations = iterations;
    r.salt = secureRandom(16);
    r.hash = pbkdf2Sha256(password, r.salt, iterations, 32);
    return r;
}
bool verifyPassword(const std::string& password, const PasswordRecord& rec) {
    if (rec.iterations == 0 || rec.salt.empty() || rec.hash.empty()) return false;
    const Bytes derived = pbkdf2Sha256(password, rec.salt, rec.iterations, rec.hash.size());
    return constantTimeEqual(derived, rec.hash);
}
std::string PasswordRecord::serialize() const {
    return "pbkdf2-sha256$" + std::to_string(iterations) + "$" +
           base64Encode(salt) + "$" + base64Encode(hash);
}
bool PasswordRecord::parse(const std::string& s, PasswordRecord& out) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (true) {
        const auto d = s.find('$', start);
        parts.push_back(s.substr(start, d == std::string::npos ? d : d - start));
        if (d == std::string::npos) break;
        start = d + 1;
    }
    if (parts.size() != 4 || parts[0] != "pbkdf2-sha256") return false;
    try { out.iterations = static_cast<std::uint32_t>(std::stoul(parts[1])); }
    catch (...) { return false; }
    // Refuse absurd work factors from a tampered store (DoS / downgrade).
    if (out.iterations < 1000 || out.iterations > 5000000) return false;
    return base64Decode(parts[2], out.salt) && base64Decode(parts[3], out.hash) &&
           out.salt.size() >= 8 && out.hash.size() >= 16;
}

std::string UserStore::addUser(const std::string& username, const std::string& password,
                               AuthRole role, std::int64_t nowMs) {
    if (!validUsername(username)) return "invalid username";
    if (users_.count(lower(username))) return "username already exists";
    if (const std::string why = policy.check(username, password); !why.empty()) return why;
    User u;
    u.username = username;
    u.role = role;
    u.password = hashPassword(password, targetIterations);
    u.createdMs = nowMs;
    users_[lower(username)] = std::move(u);
    return "";
}
bool UserStore::removeUser(const std::string& username) {
    revokeAllSessions(username);
    return users_.erase(lower(username)) > 0;
}
std::string UserStore::changePassword(const std::string& username, const std::string& oldPw,
                                      const std::string& newPw, std::int64_t nowMs) {
    auto it = users_.find(lower(username));
    if (it == users_.end() || !verifyPassword(oldPw, it->second.password))
        return "current password incorrect";
    if (const std::string why = policy.check(username, newPw); !why.empty()) return why;
    if (constantTimeEqual(oldPw, newPw)) return "new password equals current password";
    it->second.password = hashPassword(newPw, targetIterations);
    it->second.failedAttempts = 0;
    it->second.lockedUntilMs = 0;
    (void)nowMs;
    revokeAllSessions(username); // force re-login everywhere
    return "";
}
bool UserStore::setRole(const std::string& username, AuthRole role) {
    auto it = users_.find(lower(username));
    if (it == users_.end()) return false;
    it->second.role = role;
    return true;
}
bool UserStore::setDisabled(const std::string& username, bool disabled) {
    auto it = users_.find(lower(username));
    if (it == users_.end()) return false;
    it->second.disabled = disabled;
    if (disabled) revokeAllSessions(username);
    return true;
}
const User* UserStore::find(const std::string& username) const {
    auto it = users_.find(lower(username));
    return it == users_.end() ? nullptr : &it->second;
}
std::vector<std::string> UserStore::usernames() const {
    std::vector<std::string> out;
    for (const auto& [k, u] : users_) out.push_back(u.username);
    return out;
}

LoginStatus UserStore::login(const std::string& username, const std::string& password,
                             std::int64_t nowMs, std::string& tokenOut) {
    tokenOut.clear();
    auto it = users_.find(lower(username));
    if (it == users_.end()) {
        // Dummy verify so unknown-user timing ≈ wrong-password timing.
        static const PasswordRecord dummy = [] {
            PasswordRecord r; r.iterations = 600000;
            r.salt = Bytes(16, 0x5a); r.hash = Bytes(32, 0);
            return r;
        }();
        PasswordRecord d = dummy;
        d.iterations = targetIterations;
        (void)verifyPassword(password, d);
        return LoginStatus::BadCredentials;
    }
    User& u = it->second;
    if (u.disabled) return LoginStatus::Disabled;
    if (nowMs < u.lockedUntilMs) return LoginStatus::Locked;
    if (!verifyPassword(password, u.password)) {
        if (++u.failedAttempts >= maxFailures) {
            const int over = u.failedAttempts - maxFailures;
            std::int64_t lock = baseLockMs << std::min(over, 10);
            u.lockedUntilMs = nowMs + std::min(lock, maxLockMs);
        }
        return LoginStatus::BadCredentials;
    }
    u.failedAttempts = 0;
    u.lockedUntilMs = 0;
    u.lastLoginMs = nowMs;
    if (u.password.needsRehash(targetIterations))
        u.password = hashPassword(password, targetIterations);
    tokenOut = secureRandomHex(32);
    Session s;
    s.tokenHash = hexEncode(sha256(tokenOut));
    s.username = u.username;
    s.issuedMs = s.lastSeenMs = nowMs;
    s.expiresMs = nowMs + sessionTtlMs;
    sessions_.push_back(std::move(s));
    return LoginStatus::Ok;
}

std::optional<std::string> UserStore::validateSession(const std::string& token,
                                                      std::int64_t nowMs) {
    const std::string h = hexEncode(sha256(token));
    for (auto it = sessions_.begin(); it != sessions_.end(); ++it) {
        if (!constantTimeEqual(it->tokenHash, h)) continue;
        if (nowMs > it->expiresMs || nowMs - it->lastSeenMs > sessionIdleMs) {
            sessions_.erase(it);
            return std::nullopt;
        }
        const User* u = find(it->username);
        if (!u || u->disabled) { sessions_.erase(it); return std::nullopt; }
        it->lastSeenMs = nowMs;
        return it->username;
    }
    return std::nullopt;
}
bool UserStore::can(const std::string& token, Permission p, std::int64_t nowMs) {
    const auto who = validateSession(token, nowMs);
    if (!who) return false;
    const User* u = find(*who);
    return u && roleCan(u->role, p);
}
void UserStore::logout(const std::string& token) {
    const std::string h = hexEncode(sha256(token));
    sessions_.erase(std::remove_if(sessions_.begin(), sessions_.end(),
        [&](const Session& s) { return constantTimeEqual(s.tokenHash, h); }),
        sessions_.end());
}
void UserStore::revokeAllSessions(const std::string& username) {
    const std::string l = lower(username);
    sessions_.erase(std::remove_if(sessions_.begin(), sessions_.end(),
        [&](const Session& s) { return lower(s.username) == l; }), sessions_.end());
}
std::size_t UserStore::activeSessions(std::int64_t nowMs) {
    sessions_.erase(std::remove_if(sessions_.begin(), sessions_.end(),
        [&](const Session& s) { return nowMs > s.expiresMs; }), sessions_.end());
    return sessions_.size();
}

std::string UserStore::serialize() const {
    std::string o = "lumen-users 1\n";
    for (const auto& [k, u] : users_) {
        std::ostringstream line;
        line << "user\t" << u.username << '\t' << roleName(u.role) << '\t'
             << (u.disabled ? 1 : 0) << '\t' << u.createdMs << '\t' << u.lastLoginMs
             << '\t' << u.password.serialize() << "\n";
        o += line.str();
    }
    return o;
}
bool UserStore::deserialize(const std::string& text) {
    std::istringstream in(text);
    std::string line;
    if (!std::getline(in, line) || line != "lumen-users 1") return false;
    std::map<std::string, User> tmp;
    while (std::getline(in, line)) {
        if (line.empty()) continue;
        std::vector<std::string> p;
        std::size_t start = 0;
        while (true) {
            const auto t = line.find('\t', start);
            p.push_back(line.substr(start, t == std::string::npos ? t : t - start));
            if (t == std::string::npos) break;
            start = t + 1;
        }
        if (p.size() != 7 || p[0] != "user" || !validUsername(p[1])) return false;
        User u;
        u.username = p[1];
        if (!roleFromName(p[2], u.role)) return false;
        u.disabled = p[3] == "1";
        try { u.createdMs = std::stoll(p[4]); u.lastLoginMs = std::stoll(p[5]); }
        catch (...) { return false; }
        if (!PasswordRecord::parse(p[6], u.password)) return false;
        if (tmp.count(lower(u.username))) return false; // duplicate = tampered
        tmp[lower(u.username)] = std::move(u);
    }
    users_ = std::move(tmp);
    sessions_.clear();
    return true;
}

} // namespace lumen::security

// LUMEN security — local user authentication hardening.
// PBKDF2-HMAC-SHA256 (OWASP 2023: 600k iterations), per-user 16-byte salt,
// constant-time verify, dummy verify for unknown users (timing), exponential
// lockout, password policy, hashed-at-rest session tokens with idle+absolute
// expiry, role permission matrix. No plaintext password is ever stored.
#pragma once
#include "lumen/security/crypto.hpp"
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::security {

enum class AuthRole { Viewer, Operator, Programmer, Admin };
enum class Permission {
    ViewShow, RunCues, Blackout, EditPatch, EditCues, EditFixtures,
    ManageUsers, ManagePlugins, NetworkConfig, ExportShow, DirectorAuto
};
bool roleCan(AuthRole role, Permission p);
const char* roleName(AuthRole r);
bool roleFromName(const std::string& s, AuthRole& out);

struct PasswordPolicy {
    std::size_t minLength = 10;
    bool requireMixedCase = true, requireDigit = true, requireSymbol = false;
    // Returns empty string if acceptable, else human-readable reason.
    std::string check(const std::string& username, const std::string& password) const;
};

struct PasswordRecord {
    std::uint32_t iterations = 600000;
    Bytes salt;   // 16 bytes
    Bytes hash;   // 32 bytes
    std::string serialize() const;  // pbkdf2-sha256$<iter>$<salt b64>$<hash b64>
    static bool parse(const std::string& s, PasswordRecord& out);
    bool needsRehash(std::uint32_t targetIterations) const { return iterations < targetIterations; }
};
PasswordRecord hashPassword(const std::string& password, std::uint32_t iterations = 600000);
bool verifyPassword(const std::string& password, const PasswordRecord& rec);

struct User {
    std::string username;
    AuthRole role = AuthRole::Operator;
    PasswordRecord password;
    bool disabled = false;
    int failedAttempts = 0;
    std::int64_t lockedUntilMs = 0;
    std::int64_t createdMs = 0, lastLoginMs = 0;
};

enum class LoginStatus { Ok, BadCredentials, Locked, Disabled };
struct Session {
    std::string tokenHash;  // sha256 hex of the bearer token (token never stored)
    std::string username;
    std::int64_t issuedMs = 0, lastSeenMs = 0, expiresMs = 0;
};

class UserStore {
public:
    std::uint32_t targetIterations = 600000;
    int maxFailures = 5;
    std::int64_t baseLockMs = 30000, maxLockMs = 900000;
    std::int64_t sessionTtlMs = 12LL * 3600 * 1000, sessionIdleMs = 3600LL * 1000;
    PasswordPolicy policy;

    // Returns "" on success else reason. First user should be Admin (caller).
    std::string addUser(const std::string& username, const std::string& password,
                        AuthRole role, std::int64_t nowMs);
    bool removeUser(const std::string& username);
    std::string changePassword(const std::string& username, const std::string& oldPw,
                               const std::string& newPw, std::int64_t nowMs);
    bool setRole(const std::string& username, AuthRole role);
    bool setDisabled(const std::string& username, bool disabled);
    const User* find(const std::string& username) const;
    std::size_t size() const { return users_.size(); }
    std::vector<std::string> usernames() const;

    // On Ok, tokenOut receives the bearer token (show once); rehashes the
    // record in place if below target iterations.
    LoginStatus login(const std::string& username, const std::string& password,
                      std::int64_t nowMs, std::string& tokenOut);
    // Validates + touches idle timer. Returns username if session live.
    std::optional<std::string> validateSession(const std::string& token, std::int64_t nowMs);
    bool can(const std::string& token, Permission p, std::int64_t nowMs);
    void logout(const std::string& token);
    void revokeAllSessions(const std::string& username);
    std::size_t activeSessions(std::int64_t nowMs);

    std::string serialize() const;             // users only, no sessions
    bool deserialize(const std::string& text);
private:
    std::map<std::string, User> users_;        // key: lowercased username
    std::vector<Session> sessions_;
};

} // namespace lumen::security

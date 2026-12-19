// mcp3 auth: hashed tokens, scopes, globs, modes, rate limiting, lockout.
#include "lumen/mcp3/mcp3.hpp"
#include "lumen/security/crypto.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::mcp3 {

std::string hashToken(const std::string& token) {
    return security::hexEncode(security::sha256(token));
}

std::string Authenticator::addPrincipal(Principal p) {
    if (p.id.empty()) return "principal id required";
    if (p.id == "anonymous") return "principal id 'anonymous' is reserved";
    if (p.tokenHashHex.size() != 64) return "token hash must be sha256 hex (64 chars)";
    for (char c : p.tokenHashHex)
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f')))
            return "token hash must be lowercase hex";
    if (principals_.count(p.id)) return "duplicate principal: " + p.id;
    principals_.emplace(p.id, std::move(p));
    return "";
}
bool Authenticator::removePrincipal(const std::string& id) {
    return principals_.erase(id) > 0;
}
const Principal* Authenticator::find(const std::string& id) const {
    auto it = principals_.find(id);
    return it == principals_.end() ? nullptr : &it->second;
}
std::vector<std::string> Authenticator::ids() const {
    std::vector<std::string> out;
    for (const auto& [id, _] : principals_) out.push_back(id);
    return out;
}

Authenticator::Identity Authenticator::authenticate(const std::string& token,
                                                    const std::string& sourceKey,
                                                    Clock nowMs) {
    Identity id;
    if (token.empty()) {
        id.principal = &anonymous_;
        id.anonymous = true;
        return id;
    }
    auto& fail = failures_[sourceKey];
    if (fail.lockedUntilMs > nowMs) {
        id.error = {ErrorCode::Locked, "too many failed auth attempts; source locked",
                    "troppi tentativi falliti; sorgente bloccata", "",
                    fail.lockedUntilMs - nowMs};
        return id;
    }
    std::string hash = hashToken(token);
    const Principal* match = nullptr;
    // Scan every principal with constant-time compare: no early exit that
    // would reveal which (or whether a) principal matched by timing.
    for (const auto& [_, p] : principals_)
        if (security::constantTimeEqual(hash, p.tokenHashHex)) match = &p;
    bool expired = match && match->expiresAtMs != 0 && match->expiresAtMs <= nowMs;
    if (!match || match->disabled || expired) {
        if (nowMs - fail.windowStartMs > 60'000) { fail.count = 0; fail.windowStartMs = nowMs; }
        if (++fail.count >= maxAuthFailures) {
            fail.lockedUntilMs = nowMs + lockoutMs;
            fail.count = 0;
        }
        id.error = {ErrorCode::AuthFailed,
                    expired ? "token expired" : "invalid token",
                    expired ? "token scaduto" : "token non valido", "", 0};
        return id;
    }
    fail.count = 0;
    id.principal = match;
    id.anonymous = false;
    return id;
}

AuthDecision Authenticator::authorize(const Principal* principal,
                                      const ToolDef& tool) const {
    AuthDecision d;
    const Principal& p = principal ? *principal : anonymous_;
    d.principalId = p.id;
    if (tool.name == "lumen.auth_whoami") { d.allowed = true; d.code = ErrorCode::Ok; return d; }
    // Deny globs win over everything, including admin.
    for (const auto& g : p.denyTools)
        if (globMatch(g, tool.name)) {
            d.reason = "tool denied for principal " + p.id;
            return d;
        }
    if (!p.allowTools.empty()) {
        bool any = false;
        for (const auto& g : p.allowTools) any = any || globMatch(g, tool.name);
        if (!any) { d.reason = "tool not in allow list for " + p.id; return d; }
    }
    if (p.disabled) { d.reason = "principal disabled"; return d; }
    if (requireAuth && p.id == "anonymous") {
        d.reason = "authentication required";
        return d;
    }
    // Mode is defence-in-depth: even a fully-scoped principal cannot write
    // in readonly mode, nor roll back outside full mode.
    if (static_cast<int>(mode) < static_cast<int>(tool.minMode)) {
        d.code = mode == Mode::ReadOnly ? ErrorCode::ReadOnly : ErrorCode::PermissionDenied;
        d.reason = std::string("tool requires mode ") + modeName(tool.minMode) +
                   ", server is " + modeName(mode);
        return d;
    }
    if (!hasScope(p.scopes, tool.requiredScope)) {
        d.reason = std::string("missing scope: ") + scopeName(tool.requiredScope);
        return d;
    }
    d.allowed = true;
    d.code = ErrorCode::Ok;
    return d;
}

ToolError Authenticator::checkRate(const std::string& principalId, bool write,
                                   Clock nowMs) {
    int perMin = write ? rateWritePerMin : rateReadPerMin;
    if (perMin <= 0) return {};  // limiting disabled
    double burst = std::max(1.0, perMin / 2.0);
    Bucket& b = buckets_[principalId + (write ? "|w" : "|r")];
    if (b.tokens < 0) { b.tokens = burst; b.lastMs = nowMs; }
    double refill = (nowMs - b.lastMs) * (perMin / 60000.0);
    if (refill > 0) { b.tokens = std::min(burst, b.tokens + refill); b.lastMs = nowMs; }
    if (b.tokens >= 1.0) { b.tokens -= 1.0; return {}; }
    double needMs = (1.0 - b.tokens) / (perMin / 60000.0);
    return {ErrorCode::RateLimited, "rate limit exceeded", "limite di frequenza superato",
            "", static_cast<Clock>(std::ceil(needMs))};
}

Json Authenticator::whoami(const Principal* principal) const {
    const Principal& p = principal ? *principal : anonymous_;
    Json j = Json::Object{};
    j.set("principal", p.id);
    j.set("anonymous", p.id == "anonymous");
    j.set("scopes", scopeList(p.scopes));
    j.set("mode", modeName(mode));
    j.set("requireAuth", requireAuth);
    if (p.expiresAtMs) j.set("expiresAtMs", static_cast<long long>(p.expiresAtMs));
    return j;
}

Json Authenticator::serialize() const {
    Json arr = Json::Array{};
    for (const auto& [_, p] : principals_) {
        Json j = Json::Object{};
        j.set("id", p.id);
        j.set("tokenHash", p.tokenHashHex);  // hash only, never the token
        j.set("scopes", scopeList(p.scopes));
        Json allow = Json::Array{}, deny = Json::Array{};
        for (auto& g : p.allowTools) allow.push(g);
        for (auto& g : p.denyTools) deny.push(g);
        j.set("allowTools", allow);
        j.set("denyTools", deny);
        j.set("expiresAtMs", static_cast<long long>(p.expiresAtMs));
        j.set("disabled", p.disabled);
        arr.push(j);
    }
    Json root = Json::Object{};
    root.set("principals", arr);
    root.set("mode", modeName(mode));
    root.set("requireAuth", requireAuth);
    return root;
}

std::string Authenticator::deserialize(const Json& j) {
    const Json* arr = j.find("principals");
    if (!arr || !arr->isArray()) return "missing principals array";
    std::map<std::string, Principal> next;
    for (const auto& pj : arr->asArray()) {
        Principal p;
        p.id = pj.find("id") ? pj.find("id")->asString() : "";
        p.tokenHashHex = pj.find("tokenHash") ? pj.find("tokenHash")->asString() : "";
        bool ok = true;
        p.scopes = parseScopes(pj.find("scopes") ? pj.find("scopes")->asString() : "", &ok);
        if (!ok) return "bad scopes for principal " + p.id;
        if (const Json* a = pj.find("allowTools"))
            for (const auto& g : a->asArray()) p.allowTools.push_back(g.asString());
        if (const Json* a = pj.find("denyTools"))
            for (const auto& g : a->asArray()) p.denyTools.push_back(g.asString());
        p.expiresAtMs = pj.find("expiresAtMs")
                            ? static_cast<Clock>(pj.find("expiresAtMs")->asNumber()) : 0;
        p.disabled = pj.find("disabled") && pj.find("disabled")->asBool();
        // Reuse addPrincipal validation on a scratch authenticator.
        Authenticator scratch;
        scratch.principals_ = next;
        if (std::string e = scratch.addPrincipal(p); !e.empty()) return e;
        next.emplace(p.id, std::move(p));
    }
    principals_ = std::move(next);  // atomic: only after full validation
    if (const Json* m = j.find("mode"))
        if (auto mm = modeFromName(m->asString())) mode = *mm;
    if (const Json* r = j.find("requireAuth")) requireAuth = r->asBool();
    return "";
}

} // namespace lumen::mcp3

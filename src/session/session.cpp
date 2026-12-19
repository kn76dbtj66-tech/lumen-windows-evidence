// S27.03 session presence/locking/conflict model (demo, in-memory).
#include "lumen/session/session.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <utility>

namespace lumen::session {
namespace {

std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b;
                } else o += c;
        }
    }
    return o;
}
std::string q(const std::string& s) { return "\"" + esc(s) + "\""; }
std::string num(double v) {
    char b[40]; std::snprintf(b, sizeof b, "%.3f", v); return b;
}
bool validColor(const std::string& c) {
    if (c.size() != 7 || c[0] != '#') return false;
    for (int i = 1; i < 7; i++)
        if (!std::isxdigit(static_cast<unsigned char>(c[i]))) return false;
    return true;
}
bool parseNum(const std::string& s, double& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end && *end == '\0' && std::isfinite(out);
}
std::string fmtNum(double v) {
    char b[40];
    if (std::fabs(v - std::round(v)) < 1e-9)
        std::snprintf(b, sizeof b, "%lld", static_cast<long long>(std::round(v)));
    else std::snprintf(b, sizeof b, "%.2f", v);
    return b;
}

// Minimal JSON value + parser for persistence validation (no deps).
struct J {
    enum T { Null, Bool, Num, Str, Arr, Obj } t = Null;
    bool b = false; double n = 0; std::string s;
    std::vector<J> a; std::map<std::string, J> o;
    const J* get(const char* k) const {
        if (t != Obj) return nullptr;
        auto it = o.find(k); return it == o.end() ? nullptr : &it->second;
    }
};
struct Parser {
    const char* p; const char* end; bool ok = true;
    void ws() { while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) p++; }
    J value() {
        ws(); J j;
        if (p >= end) { ok = false; return j; }
        if (*p == '{') { j.t = J::Obj; p++; ws();
            if (p < end && *p == '}') { p++; return j; }
            while (ok) { J k = value(); if (k.t != J::Str) { ok = false; break; }
                ws(); if (p >= end || *p != ':') { ok = false; break; } p++;
                J v = value(); if (!j.o.emplace(k.s, std::move(v)).second) ok = false;
                ws(); if (p < end && *p == ',') { p++; continue; }
                if (p < end && *p == '}') { p++; break; } ok = false; }
            return j; }
        if (*p == '[') { j.t = J::Arr; p++; ws();
            if (p < end && *p == ']') { p++; return j; }
            while (ok) { j.a.push_back(value()); ws();
                if (p < end && *p == ',') { p++; continue; }
                if (p < end && *p == ']') { p++; break; } ok = false; }
            return j; }
        if (*p == '"') { j.t = J::Str; p++;
            while (p < end && *p != '"') {
                if (*p == '\\') { p++; if (p >= end) { ok = false; break; }
                    switch (*p) { case 'n': j.s += '\n'; break;
                        case 't': j.s += '\t'; break; case 'r': j.s += '\r'; break;
                        case 'u': { if (end - p < 5) { ok = false; break; }
                            unsigned cp = 0;
                            for (int i = 1; i <= 4; i++) { char c = p[i]; cp <<= 4;
                                cp += std::isdigit((unsigned char)c) ? c - '0'
                                    : (std::tolower((unsigned char)c) - 'a' + 10); }
                            p += 4;
                            if (cp < 0x80) j.s += char(cp);
                            else if (cp < 0x800) { j.s += char(0xC0 | (cp >> 6));
                                j.s += char(0x80 | (cp & 63)); }
                            else { j.s += char(0xE0 | (cp >> 12));
                                j.s += char(0x80 | ((cp >> 6) & 63));
                                j.s += char(0x80 | (cp & 63)); } break; }
                        default: j.s += *p; } p++; }
                else j.s += *p++; }
            if (p >= end) ok = false; else p++;
            return j; }
        if (end - p >= 4 && std::string(p, p + 4) == "true") {
            j.t = J::Bool; j.b = true; p += 4; return j; }
        if (end - p >= 5 && std::string(p, p + 5) == "false") {
            j.t = J::Bool; p += 5; return j; }
        if (end - p >= 4 && std::string(p, p + 4) == "null") { p += 4; return j; }
        char* e = nullptr; j.n = std::strtod(p, &e);
        if (e == p || !std::isfinite(j.n)) { ok = false; return j; }
        j.t = J::Num; p = e; return j;
    }
};
bool getStr(const J& j, const char* k, std::string& out) {
    const J* v = j.get(k); if (!v || v->t != J::Str) return false;
    out = v->s; return true;
}
bool getNum(const J& j, const char* k, double& out) {
    const J* v = j.get(k); if (!v || v->t != J::Num) return false;
    out = v->n; return true;
}
bool getBool(const J& j, const char* k, bool& out) {
    const J* v = j.get(k); if (!v || v->t != J::Bool) return false;
    out = v->b; return true;
}
}  // namespace

const char* roleName(Role r) {
    return r == Role::Admin ? "admin" : r == Role::Operator ? "operator" : "viewer";
}
const char* kindName(LockKind k) {
    return k == LockKind::Page ? "page" : k == LockKind::Cue ? "cue" : "fixture";
}
const char* policyName(Policy p) {
    return p == Policy::LastWriter ? "last-writer" : p == Policy::Merge ? "merge" : "reject";
}
std::string mergeValues(const std::string& a, const std::string& b) {
    double x, y;
    if (parseNum(a, x) && parseNum(b, y)) return fmtNum((x + y) / 2.0);
    if (a == b) return a;
    return a + "|" + b;
}

const Operator* Session::find(const std::string& id) const {
    for (auto& o : ops_) if (o.id == id) return &o;
    return nullptr;
}
const Lock* Session::lockFor(const std::string& r) const {
    for (auto& l : locks_) if (l.resource == r) return &l;
    return nullptr;
}
const FieldValue* Session::value(const std::string& t, const std::string& f) const {
    auto it = values_.find(t); if (it == values_.end()) return nullptr;
    auto jt = it->second.find(f);
    return jt == it->second.end() ? nullptr : &jt->second;
}
long Session::pendingConflicts() const {
    long n = 0; for (auto& c : conflicts_) if (!c.resolved) n++;
    return n;
}
std::size_t Session::undoDepth(const std::string& op) const {
    auto it = undo_.find(op); return it == undo_.end() ? 0 : it->second.size();
}
void Session::addLog(const std::string& a, const std::string& k,
                     const std::string& t, const std::string& d) {
    log_.push_back({nextSeq_++, nowMs_, a, k, t, d});
    if (log_.size() > 200) log_.erase(log_.begin(), log_.begin() + 50);
}

bool Session::join(const std::string& id, const std::string& name, Role role,
                   const std::string& color, bool simulated,
                   const std::string& workspace, const std::string& selection) {
    if (id.empty() || name.empty()) return fail("id/name vuoti");
    if (!validColor(color)) return fail("colore non valido (serve #rrggbb)");
    if (find(id)) return fail("operatore gia presente: " + id);
    Operator o; o.id = id; o.name = name; o.role = role; o.color = color;
    o.simulated = simulated; o.online = true; o.workspace = workspace;
    o.selection = selection; o.joinedMs = nowMs_; o.lastHeartbeatMs = nowMs_;
    ops_.push_back(o);
    addLog(id, "join", workspace, name + " (" + roleName(role) + ")" +
           (simulated ? " SIM" : ""));
    error_.clear(); return true;
}
bool Session::leave(const std::string& id) {
    auto it = std::find_if(ops_.begin(), ops_.end(),
                           [&](const Operator& o) { return o.id == id; });
    if (it == ops_.end()) return fail("operatore sconosciuto: " + id);
    locks_.erase(std::remove_if(locks_.begin(), locks_.end(),
                 [&](const Lock& l) { return l.owner == id; }), locks_.end());
    addLog(id, "leave", it->workspace, it->name);
    ops_.erase(it); error_.clear(); return true;
}
bool Session::heartbeat(const std::string& id) {
    for (auto& o : ops_) if (o.id == id) {
        o.online = true; o.lastHeartbeatMs = nowMs_; error_.clear(); return true;
    }
    return fail("operatore sconosciuto: " + id);
}
bool Session::setPresence(const std::string& id, const std::string& ws,
                          const std::string& sel) {
    for (auto& o : ops_) if (o.id == id) {
        o.workspace = ws; o.selection = sel; o.online = true;
        o.lastHeartbeatMs = nowMs_; error_.clear(); return true;
    }
    return fail("operatore sconosciuto: " + id);
}
void Session::expireLocks() {
    std::vector<Lock> keep;
    for (auto& l : locks_) {
        if (nowMs_ >= l.expiresMs)
            addLog(l.owner, "lock-timeout", l.resource, "lock scaduto");
        else keep.push_back(l);
    }
    locks_ = keep;
}
void Session::tick(double dtMs) {
    if (dtMs < 0) dtMs = 0;
    nowMs_ += dtMs;
    for (auto& o : ops_) {
        if (o.online && nowMs_ - o.lastHeartbeatMs > cfg_.heartbeatTimeoutMs) {
            o.online = false;
            locks_.erase(std::remove_if(locks_.begin(), locks_.end(),
                         [&](const Lock& l) { return l.owner == o.id; }),
                         locks_.end());
            addLog(o.id, "presence-expired", o.workspace,
                   "heartbeat scaduto, lock rilasciati");
        }
    }
    expireLocks();
}

bool Session::acquire(const std::string& op, const std::string& resource,
                      LockKind kind) {
    return acquireMany(op, {{resource, kind}});
}
bool Session::acquireMany(
        const std::string& op,
        std::vector<std::pair<std::string, LockKind>> want) {
    const Operator* o = find(op);
    if (!o) return fail("operatore sconosciuto: " + op);
    if (!o->online) return fail("operatore offline: " + op);
    if (o->role == Role::Viewer) return fail("viewer: lock negato");
    if (want.empty()) return fail("nessuna risorsa");
    // Canonical global order (kind rank, then resource): every acquirer
    // takes locks in the same order, so no wait-cycle can form.
    std::sort(want.begin(), want.end(), [](auto& a, auto& b) {
        return a.second != b.second ? a.second < b.second : a.first < b.first;
    });
    want.erase(std::unique(want.begin(), want.end(),
               [](auto& a, auto& b) { return a.first == b.first; }), want.end());
    expireLocks();
    for (auto& w : want) {  // all-or-nothing check first (atomicity)
        if (w.first.empty()) return fail("risorsa vuota");
        const Lock* l = lockFor(w.first);
        if (l && l->owner != op)
            return fail("lock conteso: " + w.first + " di " + l->owner);
    }
    for (auto& w : want) {
        bool renewed = false;
        for (auto& l : locks_) if (l.resource == w.first) {
            l.expiresMs = nowMs_ + cfg_.lockTtlMs; renewed = true;
        }
        if (!renewed)
            locks_.push_back({w.first, w.second, op, nowMs_,
                              nowMs_ + cfg_.lockTtlMs});
        addLog(op, renewed ? "lock-renew" : "lock", w.first, kindName(w.second));
    }
    error_.clear(); return true;
}
bool Session::release(const std::string& op, const std::string& resource) {
    const Lock* l = lockFor(resource);
    if (!l) return fail("nessun lock su " + resource);
    const Operator* o = find(op);
    if (l->owner != op && !(o && o->role == Role::Admin))
        return fail("lock di " + l->owner + ": rilascio negato");
    locks_.erase(std::remove_if(locks_.begin(), locks_.end(),
                 [&](const Lock& x) { return x.resource == resource; }),
                 locks_.end());
    addLog(op, "unlock", resource, "");
    error_.clear(); return true;
}
bool Session::steal(const std::string& op, const std::string& resource) {
    const Operator* o = find(op);
    if (!o) return fail("operatore sconosciuto: " + op);
    if (o->role == Role::Viewer) return fail("viewer: steal negato");
    const Lock* l = lockFor(resource);
    if (!l) return fail("nessun lock su " + resource);
    if (l->owner == op) return acquire(op, resource, l->kind);
    bool expired = nowMs_ >= l->expiresMs;
    if (o->role != Role::Admin && !expired)
        return fail("steal negato: lock attivo di " + l->owner +
                    " (operator puo rubare solo dopo timeout)");
    std::string prev = l->owner; LockKind k = l->kind;
    locks_.erase(std::remove_if(locks_.begin(), locks_.end(),
                 [&](const Lock& x) { return x.resource == resource; }),
                 locks_.end());
    locks_.push_back({resource, k, op, nowMs_, nowMs_ + cfg_.lockTtlMs});
    addLog(op, "lock-steal", resource, "da " + prev +
           (expired ? " (timeout)" : " (admin)"));
    error_.clear(); return true;
}

void Session::applyEdit(const std::string& op, const std::string& target,
                        const std::string& field, const std::string& value,
                        bool recordUndo) {
    auto& slot = values_[target][field];
    if (recordUndo)
        undo_[op].push_back({target, field, slot.value, value,
                             slot.version > 0});
    slot.value = value; slot.author = op; slot.version++;
    slot.updatedMs = nowMs_;
    addLog(op, "edit", target, field + "=" + value +
           " v" + std::to_string(slot.version));
}
bool Session::edit(const std::string& op, const std::string& target,
                   const std::string& field, const std::string& newValue,
                   long baseVersion) {
    const Operator* o = find(op);
    if (!o) return fail("operatore sconosciuto: " + op);
    if (!o->online) return fail("operatore offline: " + op);
    if (o->role == Role::Viewer) return fail("viewer: modifica negata");
    if (target.empty() || field.empty()) return fail("target/campo vuoti");
    const FieldValue* cur = value(target, field);
    bool conflict = cur && cur->version > 0 && baseVersion < cur->version &&
                    cur->author != op && cur->value != newValue;
    if (!conflict) { applyEdit(op, target, field, newValue, true);
        error_.clear(); return true; }
    Conflict c; c.id = nextConflictId_++; c.target = target; c.field = field;
    c.existingValue = cur->value; c.existingAuthor = cur->author;
    c.incomingValue = newValue; c.incomingAuthor = op;
    c.baseVersion = baseVersion; c.currentVersion = cur->version;
    c.createdMs = nowMs_;
    if (cfg_.policy == Policy::LastWriter) {
        c.resolved = true; c.resolution = "last-writer";
        conflicts_.push_back(c);
        applyEdit(op, target, field, newValue, true);
        addLog(op, "conflict-last-writer", target, field);
    } else if (cfg_.policy == Policy::Merge) {
        std::string merged = mergeValues(cur->value, newValue);
        c.resolved = true; c.resolution = "merge";
        conflicts_.push_back(c);
        applyEdit(op, target, field, merged, true);
        addLog(op, "conflict-merge", target, field + "=" + merged);
    } else {
        conflicts_.push_back(c);
        addLog(op, "conflict-queued", target,
               field + ": " + c.existingValue + " (" + c.existingAuthor +
               ") vs " + newValue + " (" + op + ")");
    }
    error_.clear(); return true;
}
bool Session::resolveConflict(long id, Resolution how, const std::string& byOp) {
    const Operator* o = find(byOp);
    if (!o) return fail("operatore sconosciuto: " + byOp);
    if (o->role == Role::Viewer) return fail("viewer: risoluzione negata");
    for (auto& c : conflicts_) if (c.id == id) {
        if (c.resolved) return fail("conflitto gia risolto");
        c.resolved = true;
        if (how == Resolution::KeepExisting) {
            c.resolution = "keep";
            addLog(byOp, "conflict-keep", c.target, c.field);
        } else if (how == Resolution::AcceptIncoming) {
            c.resolution = "accept";
            applyEdit(c.incomingAuthor, c.target, c.field,
                      c.incomingValue, true);
            addLog(byOp, "conflict-accept", c.target, c.field);
        } else {
            c.resolution = "merge";
            std::string merged = mergeValues(c.existingValue, c.incomingValue);
            applyEdit(byOp, c.target, c.field, merged, true);
            addLog(byOp, "conflict-merge", c.target, c.field + "=" + merged);
        }
        error_.clear(); return true;
    }
    return fail("conflitto sconosciuto");
}
bool Session::undo(const std::string& op) {
    auto it = undo_.find(op);
    if (it == undo_.end() || it->second.empty())
        return fail("niente da annullare per " + op);
    UndoEntry u = it->second.back();
    const FieldValue* cur = value(u.target, u.field);
    if (!cur || cur->value != u.newValue)
        return fail("undo bloccato: " + u.target + "." + u.field +
                    " cambiato da un altro operatore");
    it->second.pop_back();
    if (u.prevExists) {
        auto& slot = values_[u.target][u.field];
        slot.value = u.prevValue; slot.author = op; slot.version++;
        slot.updatedMs = nowMs_;
    } else values_[u.target].erase(u.field);
    addLog(op, "undo", u.target, u.field);
    error_.clear(); return true;
}

Session Session::demo() {
    Session s;
    s.join("tu", "Tu", Role::Admin, "#6366f1", false, "Console", "cue:Q5");
    s.join("sara-sim", "Sara SIM", Role::Operator, "#22d3ee", true,
           "Programmer", "fixture:F12");
    s.join("luca-sim", "Luca SIM", Role::Viewer, "#ffb02e", true,
           "Overview", "page:1");
    s.acquire("tu", "cue:Q5", LockKind::Cue);
    s.acquire("sara-sim", "fixture:F12", LockKind::Fixture);
    s.edit("tu", "cue:Q5", "fade", "3", 0);        // v1
    s.edit("sara-sim", "cue:Q5", "fade", "5", 0);  // stale base -> queued
    s.tick(1000);
    s.heartbeat("tu"); s.heartbeat("sara-sim"); s.heartbeat("luca-sim");
    return s;
}

std::string Session::stateJson() const {
    std::string o = "{\"virtualOnly\":true,\"simulated\":true,"
        "\"network\":false,\"nowMs\":" + num(nowMs_) +
        ",\"policy\":" + q(policyName(cfg_.policy)) +
        ",\"heartbeatTimeoutMs\":" + num(cfg_.heartbeatTimeoutMs) +
        ",\"lockTtlMs\":" + num(cfg_.lockTtlMs) +
        ",\"pendingConflicts\":" + std::to_string(pendingConflicts()) +
        ",\"operators\":[";
    bool first = true;
    for (auto& op : ops_) {
        if (!first) o += ",";
        first = false;
        o += "{\"id\":" + q(op.id) + ",\"name\":" + q(op.name) +
             ",\"role\":" + q(roleName(op.role)) + ",\"color\":" + q(op.color) +
             ",\"simulated\":" + (op.simulated ? "true" : "false") +
             ",\"online\":" + (op.online ? "true" : "false") +
             ",\"workspace\":" + q(op.workspace) +
             ",\"selection\":" + q(op.selection) +
             ",\"heartbeatAgeMs\":" + num(nowMs_ - op.lastHeartbeatMs) +
             ",\"undoDepth\":" + std::to_string(undoDepth(op.id)) + "}";
    }
    o += "],\"locks\":[";
    first = true;
    for (auto& l : locks_) {
        if (!first) o += ",";
        first = false;
        o += "{\"resource\":" + q(l.resource) + ",\"kind\":" + q(kindName(l.kind)) +
             ",\"owner\":" + q(l.owner) +
             ",\"expiresInMs\":" + num(std::max(0.0, l.expiresMs - nowMs_)) + "}";
    }
    o += "],\"conflicts\":[";
    first = true;
    for (auto& c : conflicts_) {
        if (!first) o += ",";
        first = false;
        o += "{\"id\":" + std::to_string(c.id) + ",\"target\":" + q(c.target) +
             ",\"field\":" + q(c.field) +
             ",\"existingValue\":" + q(c.existingValue) +
             ",\"existingAuthor\":" + q(c.existingAuthor) +
             ",\"incomingValue\":" + q(c.incomingValue) +
             ",\"incomingAuthor\":" + q(c.incomingAuthor) +
             ",\"resolved\":" + (c.resolved ? "true" : "false") +
             ",\"resolution\":" + q(c.resolution) + "}";
    }
    o += "],\"values\":[";
    first = true;
    for (auto& tv : values_) for (auto& fv : tv.second) {
        if (!first) o += ",";
        first = false;
        o += "{\"target\":" + q(tv.first) + ",\"field\":" + q(fv.first) +
             ",\"value\":" + q(fv.second.value) +
             ",\"author\":" + q(fv.second.author) +
             ",\"version\":" + std::to_string(fv.second.version) + "}";
    }
    o += "],\"log\":[";
    std::size_t from = log_.size() > 12 ? log_.size() - 12 : 0;
    first = true;
    for (std::size_t i = from; i < log_.size(); i++) {
        if (!first) o += ",";
        first = false;
        auto& e = log_[i];
        o += "{\"seq\":" + std::to_string(e.seq) + ",\"tMs\":" + num(e.tMs) +
             ",\"author\":" + q(e.author) + ",\"kind\":" + q(e.kind) +
             ",\"target\":" + q(e.target) + ",\"detail\":" + q(e.detail) + "}";
    }
    o += "]}";
    return o;
}

std::string Session::save() const {
    std::string o = "{\"format\":\"lumen-session\",\"version\":1,"
        "\"nowMs\":" + num(nowMs_) +
        ",\"policy\":" + q(policyName(cfg_.policy)) +
        ",\"heartbeatTimeoutMs\":" + num(cfg_.heartbeatTimeoutMs) +
        ",\"lockTtlMs\":" + num(cfg_.lockTtlMs) + ",\"operators\":[";
    bool first = true;
    for (auto& op : ops_) {
        if (!first) o += ",";
        first = false;
        o += "{\"id\":" + q(op.id) + ",\"name\":" + q(op.name) +
             ",\"role\":" + q(roleName(op.role)) + ",\"color\":" + q(op.color) +
             ",\"simulated\":" + (op.simulated ? "true" : "false") +
             ",\"online\":" + (op.online ? "true" : "false") +
             ",\"workspace\":" + q(op.workspace) +
             ",\"selection\":" + q(op.selection) +
             ",\"lastHeartbeatMs\":" + num(op.lastHeartbeatMs) + "}";
    }
    o += "],\"locks\":[";
    first = true;
    for (auto& l : locks_) {
        if (!first) o += ",";
        first = false;
        o += "{\"resource\":" + q(l.resource) + ",\"kind\":" + q(kindName(l.kind)) +
             ",\"owner\":" + q(l.owner) +
             ",\"acquiredMs\":" + num(l.acquiredMs) +
             ",\"expiresMs\":" + num(l.expiresMs) + "}";
    }
    o += "],\"values\":[";
    first = true;
    for (auto& tv : values_) for (auto& fv : tv.second) {
        if (!first) o += ",";
        first = false;
        o += "{\"target\":" + q(tv.first) + ",\"field\":" + q(fv.first) +
             ",\"value\":" + q(fv.second.value) +
             ",\"author\":" + q(fv.second.author) +
             ",\"version\":" + std::to_string(fv.second.version) +
             ",\"updatedMs\":" + num(fv.second.updatedMs) + "}";
    }
    o += "],\"conflicts\":[";
    first = true;
    for (auto& c : conflicts_) {
        if (!first) o += ",";
        first = false;
        o += "{\"id\":" + std::to_string(c.id) + ",\"target\":" + q(c.target) +
             ",\"field\":" + q(c.field) +
             ",\"existingValue\":" + q(c.existingValue) +
             ",\"existingAuthor\":" + q(c.existingAuthor) +
             ",\"incomingValue\":" + q(c.incomingValue) +
             ",\"incomingAuthor\":" + q(c.incomingAuthor) +
             ",\"resolved\":" + (c.resolved ? "true" : "false") +
             ",\"resolution\":" + q(c.resolution) + "}";
    }
    o += "]}";
    return o;
}

bool Session::load(const std::string& json) {
    Parser ps{json.data(), json.data() + json.size(), true};
    J root = ps.value(); ps.ws();
    if (!ps.ok || ps.p != ps.end || root.t != J::Obj)
        return fail("JSON non valido");
    std::string fmt, policy;
    double ver = 0;
    if (!getStr(root, "format", fmt) || fmt != "lumen-session" ||
        !getNum(root, "version", ver) || ver != 1 ||
        !getStr(root, "policy", policy))
        return fail("formato/versione sessione non validi");
    Session tmp;  // build fully, swap only on success (atomic)
    if (policy == "reject") tmp.cfg_.policy = Policy::Reject;
    else if (policy == "merge") tmp.cfg_.policy = Policy::Merge;
    else if (policy == "last-writer") tmp.cfg_.policy = Policy::LastWriter;
    else return fail("policy sconosciuta: " + policy);
    if (!getNum(root, "nowMs", tmp.nowMs_) || tmp.nowMs_ < 0 ||
        !getNum(root, "heartbeatTimeoutMs", tmp.cfg_.heartbeatTimeoutMs) ||
        tmp.cfg_.heartbeatTimeoutMs <= 0 ||
        !getNum(root, "lockTtlMs", tmp.cfg_.lockTtlMs) ||
        tmp.cfg_.lockTtlMs <= 0)
        return fail("tempi sessione non validi");
    const J* ops = root.get("operators");
    const J* locks = root.get("locks");
    const J* vals = root.get("values");
    const J* confs = root.get("conflicts");
    if (!ops || ops->t != J::Arr || !locks || locks->t != J::Arr ||
        !vals || vals->t != J::Arr || !confs || confs->t != J::Arr)
        return fail("sezioni sessione mancanti");
    for (auto& jo : ops->a) {
        Operator op; std::string role;
        if (!getStr(jo, "id", op.id) || op.id.empty() ||
            !getStr(jo, "name", op.name) || op.name.empty() ||
            !getStr(jo, "role", role) || !getStr(jo, "color", op.color) ||
            !validColor(op.color) || !getBool(jo, "simulated", op.simulated) ||
            !getBool(jo, "online", op.online) ||
            !getStr(jo, "workspace", op.workspace) ||
            !getStr(jo, "selection", op.selection) ||
            !getNum(jo, "lastHeartbeatMs", op.lastHeartbeatMs))
            return fail("operatore non valido");
        if (role == "admin") op.role = Role::Admin;
        else if (role == "operator") op.role = Role::Operator;
        else if (role == "viewer") op.role = Role::Viewer;
        else return fail("ruolo sconosciuto: " + role);
        if (tmp.find(op.id)) return fail("operatore duplicato: " + op.id);
        tmp.ops_.push_back(op);
    }
    for (auto& jl : locks->a) {
        Lock l; std::string kind;
        if (!getStr(jl, "resource", l.resource) || l.resource.empty() ||
            !getStr(jl, "kind", kind) || !getStr(jl, "owner", l.owner) ||
            !getNum(jl, "acquiredMs", l.acquiredMs) ||
            !getNum(jl, "expiresMs", l.expiresMs) ||
            l.expiresMs < l.acquiredMs)
            return fail("lock non valido");
        if (kind == "page") l.kind = LockKind::Page;
        else if (kind == "cue") l.kind = LockKind::Cue;
        else if (kind == "fixture") l.kind = LockKind::Fixture;
        else return fail("kind lock sconosciuto: " + kind);
        if (!tmp.find(l.owner)) return fail("lock owner sconosciuto: " + l.owner);
        if (tmp.lockFor(l.resource)) return fail("lock duplicato: " + l.resource);
        tmp.locks_.push_back(l);
    }
    for (auto& jv : vals->a) {
        std::string target, field; FieldValue fv; double version = 0;
        if (!getStr(jv, "target", target) || target.empty() ||
            !getStr(jv, "field", field) || field.empty() ||
            !getStr(jv, "value", fv.value) ||
            !getStr(jv, "author", fv.author) ||
            !getNum(jv, "version", version) || version < 1 ||
            version != std::floor(version) ||
            !getNum(jv, "updatedMs", fv.updatedMs))
            return fail("valore non valido");
        if (!tmp.find(fv.author)) return fail("autore sconosciuto: " + fv.author);
        if (tmp.value(target, field)) return fail("valore duplicato");
        fv.version = static_cast<long>(version);
        tmp.values_[target][field] = fv;
    }
    for (auto& jc : confs->a) {
        Conflict c; double id = 0;
        if (!getNum(jc, "id", id) || id < 1 || id != std::floor(id) ||
            !getStr(jc, "target", c.target) || !getStr(jc, "field", c.field) ||
            !getStr(jc, "existingValue", c.existingValue) ||
            !getStr(jc, "existingAuthor", c.existingAuthor) ||
            !getStr(jc, "incomingValue", c.incomingValue) ||
            !getStr(jc, "incomingAuthor", c.incomingAuthor) ||
            !getBool(jc, "resolved", c.resolved) ||
            !getStr(jc, "resolution", c.resolution))
            return fail("conflitto non valido");
        c.id = static_cast<long>(id);
        for (auto& e : tmp.conflicts_)
            if (e.id == c.id) return fail("conflitto duplicato");
        tmp.nextConflictId_ = std::max(tmp.nextConflictId_, c.id + 1);
        tmp.conflicts_.push_back(c);
    }
    tmp.addLog("system", "load", "", "sessione caricata (validata)");
    *this = std::move(tmp);
    error_.clear(); return true;
}

}  // namespace lumen::session

using namespace lumen::session;
namespace {
Session* S(void* h) { return static_cast<Session*>(h); }
const char* cs(const std::string& s) { return s.c_str(); }
}  // namespace
extern "C" {
void* lumen_session_create_demo() { return new Session(Session::demo()); }
void lumen_session_destroy(void* h) { delete S(h); }
const char* lumen_session_state_json(void* h) {
    if (!h) return "{}";
    // Cache in a thread_local so the pointer outlives the call.
    thread_local std::string cache;
    cache = S(h)->stateJson(); return cs(cache);
}
const char* lumen_session_last_error(void* h) {
    return h ? cs(S(h)->lastError()) : "";
}
const char* lumen_session_save(void* h) {
    if (!h) return "";
    thread_local std::string cache;
    cache = S(h)->save(); return cs(cache);
}
int lumen_session_load(void* h, const char* j) {
    return h && j && S(h)->load(j) ? 1 : 0;
}
int lumen_session_tick(void* h, double dt) {
    if (!h) return 0;
    S(h)->tick(dt); return 1;
}
int lumen_session_join(void* h, const char* id, const char* name, int role,
                       const char* color, int sim, const char* ws,
                       const char* sel) {
    if (!h || !id || !name || !color) return 0;
    Role r = role == 0 ? Role::Admin : role == 2 ? Role::Viewer : Role::Operator;
    return S(h)->join(id, name, r, color, sim != 0, ws ? ws : "",
                      sel ? sel : "") ? 1 : 0;
}
int lumen_session_leave(void* h, const char* id) {
    return h && id && S(h)->leave(id) ? 1 : 0;
}
int lumen_session_heartbeat(void* h, const char* id) {
    return h && id && S(h)->heartbeat(id) ? 1 : 0;
}
int lumen_session_set_presence(void* h, const char* id, const char* ws,
                               const char* sel) {
    return h && id && S(h)->setPresence(id, ws ? ws : "", sel ? sel : "") ? 1 : 0;
}
int lumen_session_acquire(void* h, const char* op, const char* res, int kind) {
    if (!h || !op || !res) return 0;
    LockKind k = kind == 0 ? LockKind::Page : kind == 1 ? LockKind::Cue
                                                         : LockKind::Fixture;
    return S(h)->acquire(op, res, k) ? 1 : 0;
}
int lumen_session_release(void* h, const char* op, const char* res) {
    return h && op && res && S(h)->release(op, res) ? 1 : 0;
}
int lumen_session_steal(void* h, const char* op, const char* res) {
    return h && op && res && S(h)->steal(op, res) ? 1 : 0;
}
int lumen_session_set_policy(void* h, int p) {
    if (!h) return 0;
    S(h)->setPolicy(p == 0 ? Policy::LastWriter
                           : p == 1 ? Policy::Merge : Policy::Reject);
    return 1;
}
int lumen_session_edit(void* h, const char* op, const char* t, const char* f,
                       const char* v, long base) {
    return h && op && t && f && v && S(h)->edit(op, t, f, v, base) ? 1 : 0;
}
int lumen_session_resolve(void* h, long id, int how, const char* by) {
    if (!h || !by) return 0;
    Resolution r = how == 0 ? Resolution::KeepExisting
                   : how == 1 ? Resolution::AcceptIncoming
                              : Resolution::MergeValues;
    return S(h)->resolveConflict(id, r, by) ? 1 : 0;
}
int lumen_session_undo(void* h, const char* op) {
    return h && op && S(h)->undo(op) ? 1 : 0;
}
}

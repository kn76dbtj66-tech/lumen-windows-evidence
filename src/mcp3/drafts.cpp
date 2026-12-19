// mcp3 drafts: atomic draft transactions, preview diff, confirm/reject,
// Teach, rollback snapshots, hash-chained audit, JSON persistence.
#include "lumen/mcp3/mcp3.hpp"
#include "lumen/security/crypto.hpp"

#include <algorithm>
#include <set>

namespace lumen::mcp3 {
namespace {
ToolError err(ErrorCode c, std::string en, std::string it, std::string f = "") {
    return {c, std::move(en), std::move(it), std::move(f), 0};
}
bool validKey(const std::string& k) {
    if (k.empty() || k.size() > 128) return false;
    for (char c : k)
        if (static_cast<unsigned char>(c) < 0x20 || c == '/' || c == '\\') return false;
    return true;
}
std::vector<DiffEntry> diffModels(const ShowModel& a, const ShowModel& b) {
    std::vector<DiffEntry> out;
    std::set<std::string> cols;
    for (auto& [c, _] : a) cols.insert(c);
    for (auto& [c, _] : b) cols.insert(c);
    for (const auto& c : cols) {
        std::set<std::string> keys;
        auto ia = a.find(c), ib = b.find(c);
        if (ia != a.end()) for (auto& [k, _] : ia->second) keys.insert(k);
        if (ib != b.end()) for (auto& [k, _] : ib->second) keys.insert(k);
        for (const auto& k : keys) {
            const Json* va = nullptr; const Json* vb = nullptr;
            if (ia != a.end()) { auto it = ia->second.find(k); if (it != ia->second.end()) va = &it->second; }
            if (ib != b.end()) { auto it = ib->second.find(k); if (it != ib->second.end()) vb = &it->second; }
            if (va && vb && *va == *vb) continue;
            DiffEntry e; e.collection = c; e.key = k;
            e.kind = !va ? "added" : !vb ? "removed" : "changed";
            e.before = va ? *va : Json{};
            e.after = vb ? *vb : Json{};
            if (va && vb) {
                std::set<std::string> fields;
                for (auto& [f, _] : va->asObject()) fields.insert(f);
                for (auto& [f, _] : vb->asObject()) fields.insert(f);
                for (const auto& f : fields) {
                    const Json* fa = va->find(f); const Json* fb = vb->find(f);
                    if ((!fa || !fb) || !(*fa == *fb)) e.changedFields.push_back(f);
                }
            }
            out.push_back(std::move(e));
        }
    }
    return out;
}
Json opJson(const DraftOp& op) {
    Json j = Json::Object{};
    j.set("op", op.op); j.set("collection", op.collection); j.set("key", op.key);
    j.set("fields", op.fields);
    return j;
}
bool opFromJson(const Json& j, DraftOp& op) {
    if (!j.isObject()) return false;
    op.op = j.find("op") ? j.find("op")->asString() : "";
    op.collection = j.find("collection") ? j.find("collection")->asString() : "";
    op.key = j.find("key") ? j.find("key")->asString() : "";
    op.fields = j.find("fields") ? *j.find("fields") : Json::Object{};
    return true;
}
Json showJson(const ShowModel& show) {
    Json root = Json::Object{};
    for (const auto& [c, entities] : show) {
        Json col = Json::Object{};
        for (const auto& [k, v] : entities) col.set(k, v);
        root.set(c, col);
    }
    return root;
}
bool showFromJson(const Json& j, ShowModel& out) {
    if (!j.isObject()) return false;
    ShowModel next;
    for (const auto& [c, col] : j.asObject()) {
        if (!col.isObject() || isForbiddenCollection(c)) return false;
        for (const auto& [k, v] : col.asObject()) {
            if (!v.isObject() || !validKey(k)) return false;
            next[c][k] = v;
        }
    }
    out = std::move(next);
    return true;
}
std::string auditCanonical(const AuditEntry& e) {
    return std::to_string(e.seq) + "|" + std::to_string(e.atMs) + "|" + e.actor +
           "|" + e.action + "|" + e.detail + "|" + e.prevHash;
}
} // namespace

const char* draftStatusName(DraftStatus s) {
    switch (s) {
        case DraftStatus::Pending: return "pending";
        case DraftStatus::Confirmed: return "confirmed";
        case DraftStatus::Rejected: return "rejected";
        case DraftStatus::Expired: return "expired";
    }
    return "pending";
}

void DraftStore::seedShow(ShowModel show) {
    show_ = std::move(show);
    snapshots_[revision_] = show_;
}
std::size_t DraftStore::entityCount() const {
    std::size_t n = 0;
    for (const auto& [_, e] : show_) n += e.size();
    return n;
}
Json DraftStore::showSummary() const {
    Json cols = Json::Object{};
    for (const auto& [c, e] : show_) cols.set(c, static_cast<long long>(e.size()));
    Json j = Json::Object{};
    j.set("revision", static_cast<long long>(revision_));
    j.set("collections", cols);
    j.set("entities", static_cast<long long>(entityCount()));
    j.set("demoOnly", true);
    return j;
}
Json DraftStore::exportShow() const {
    Json j = Json::Object{};
    j.set("revision", static_cast<long long>(revision_));
    j.set("show", showJson(show_));
    return j;
}
void DraftStore::snapshot() {
    snapshots_[revision_] = show_;
    while (snapshots_.size() > maxSnapshots && !snapshots_.empty())
        snapshots_.erase(snapshots_.begin());  // drop oldest, keep current
}

ToolError DraftStore::validateOps(const ShowModel& model,
                                  const std::vector<DraftOp>& ops,
                                  ShowModel* appliedOut) const {
    if (ops.empty())
        return err(ErrorCode::Validation, "draft needs at least one op",
                   "il draft richiede almeno una op", "ops");
    if (ops.size() > maxOpsPerDraft)
        return err(ErrorCode::Validation, "too many ops in one draft",
                   "troppe ops in un draft", "ops");
    ShowModel work = model;  // clone: a bad op rejects everything
    std::set<std::pair<std::string, std::string>> touched;
    for (const auto& op : ops) {
        if (op.op != "add" && op.op != "update" && op.op != "remove")
            return err(ErrorCode::Validation, "op must be add|update|remove",
                       "op deve essere add|update|remove", "op");
        if (op.collection.empty() || !validKey(op.collection))
            return err(ErrorCode::Validation, "bad collection name",
                       "nome collezione non valido", "collection");
        if (isForbiddenCollection(op.collection))
            return err(ErrorCode::Forbidden,
                       "output/transmit collections are forbidden in demo mode",
                       "collezioni output/transmit vietate in demo mode", "collection");
        if (!validKey(op.key))
            return err(ErrorCode::Validation, "bad entity key", "chiave non valida", "key");
        if (!touched.insert({op.collection, op.key}).second)
            return err(ErrorCode::Conflict,
                       "same entity touched twice in one draft: " + op.collection + "/" + op.key,
                       "entita' toccata due volte nello stesso draft", "key");
        auto& col = work[op.collection];
        auto it = col.find(op.key);
        if (op.op == "add") {
            if (it != col.end())
                return err(ErrorCode::Conflict, "entity already exists: " + op.key,
                           "entita' gia' esistente: " + op.key, "key");
            if (!op.fields.isObject())
                return err(ErrorCode::Validation, "add needs a fields object",
                           "add richiede un oggetto fields", "fields");
            col[op.key] = op.fields;
        } else if (op.op == "update") {
            if (it == col.end())
                return err(ErrorCode::NotFound, "entity not found: " + op.key,
                           "entita' non trovata: " + op.key, "key");
            if (!op.fields.isObject() || op.fields.asObject().empty())
                return err(ErrorCode::Validation, "update needs non-empty fields",
                           "update richiede fields non vuoti", "fields");
            for (const auto& [f, v] : op.fields.asObject()) it->second.set(f, v);
        } else {  // remove
            if (it == col.end())
                return err(ErrorCode::NotFound, "entity not found: " + op.key,
                           "entita' non trovata: " + op.key, "key");
            col.erase(it);
        }
        // Cross-entity invariant: group/executor members must reference
        // existing fixtures/groups when a "members" array is present.
        if (op.op != "remove" && (op.collection == "groups" || op.collection == "executors")) {
            if (const Json* members = col[op.key].find("members"); members && members->isArray()) {
                for (const auto& m : members->asArray()) {
                    std::string ref = m.asString();
                    bool okRef = (work.count("fixtures") && work["fixtures"].count(ref)) ||
                                 (work.count("groups") && work["groups"].count(ref)) ||
                                 (work.count("cues") && work["cues"].count(ref));
                    if (!okRef)
                        return err(ErrorCode::Validation,
                                   "member references unknown entity: " + ref,
                                   "membro riferisce entita' sconosciuta: " + ref, "members");
                }
            }
        }
    }
    if (appliedOut) *appliedOut = std::move(work);
    return {};
}

DraftStore::CreateResult DraftStore::createDraft(
        const std::string& author, std::string description,
        std::vector<DraftOp> ops, std::int64_t baseRevision,
        std::string rationale, double confidence, std::string idempotencyKey,
        Clock nowMs) {
    CreateResult res;
    expireDrafts(nowMs);
    if (!idempotencyKey.empty()) {
        for (const auto& [_, d] : drafts_) {
            if (d.idempotencyKey == idempotencyKey && d.author == author) {
                // Same key + same payload replays; different payload conflicts.
                bool same = d.description == description && d.ops.size() == ops.size();
                if (same)
                    for (std::size_t i = 0; i < ops.size(); ++i)
                        same = same && d.ops[i].op == ops[i].op &&
                               d.ops[i].collection == ops[i].collection &&
                               d.ops[i].key == ops[i].key && d.ops[i].fields == ops[i].fields;
                if (!same) {
                    res.error = err(ErrorCode::Conflict,
                                    "idempotency key reused with a different payload",
                                    "chiave di idempotenza riusata con payload diverso",
                                    "idempotencyKey");
                    return res;
                }
                res.draftId = d.id; res.replayed = true;
                return res;
            }
        }
    }
    if (description.empty()) {
        res.error = err(ErrorCode::Validation, "description required",
                        "descrizione richiesta", "description");
        return res;
    }
    if (confidence < -1 || confidence > 1) {
        res.error = err(ErrorCode::Validation, "confidence must be 0..1",
                        "confidenza deve essere 0..1", "confidence");
        return res;
    }
    if (baseRevision != revision_) {
        res.error = err(ErrorCode::RevisionConflict,
                        "baseRevision " + std::to_string(baseRevision) +
                            " != current revision " + std::to_string(revision_),
                        "baseRevision non aggiornata", "baseRevision");
        audit(author, "draft.create.conflict", description, nowMs);
        return res;
    }
    if (ToolError e = validateOps(show_, ops); !e.ok()) {
        res.error = e;
        audit(author, "draft.create.invalid", e.message, nowMs);
        return res;
    }
    Draft d;
    d.id = "draft-" + std::to_string(nextDraft_++);
    d.description = std::move(description);
    d.rationale = std::move(rationale);
    d.author = author;
    d.ops = std::move(ops);
    d.baseRevision = baseRevision;
    d.confidence = confidence;
    d.createdMs = nowMs;
    d.expiresMs = draftTtlMs > 0 ? nowMs + draftTtlMs : 0;
    d.idempotencyKey = std::move(idempotencyKey);
    res.draftId = d.id;
    audit(author, "draft.create", d.id + " " + d.description, nowMs);
    drafts_.emplace(d.id, std::move(d));
    return res;
}

const Draft* DraftStore::findDraft(const std::string& id) const {
    auto it = drafts_.find(id);
    return it == drafts_.end() ? nullptr : &it->second;
}
Draft* DraftStore::findDraftMut(const std::string& id) {
    auto it = drafts_.find(id);
    return it == drafts_.end() ? nullptr : &it->second;
}
std::vector<const Draft*> DraftStore::listDrafts(std::optional<DraftStatus> status,
                                                 const std::string& author,
                                                 const std::string& query) const {
    std::vector<const Draft*> out;
    std::string q = fold(query);
    for (const auto& [_, d] : drafts_) {
        if (status && d.status != *status) continue;
        if (!author.empty() && d.author != author) continue;
        if (!q.empty() && fold(d.id + " " + d.description + " " + d.rationale)
                              .find(q) == std::string::npos) continue;
        out.push_back(&d);
    }
    return out;
}
std::size_t DraftStore::expireDrafts(Clock nowMs) {
    std::size_t n = 0;
    for (auto& [_, d] : drafts_)
        if (d.status == DraftStatus::Pending && d.expiresMs != 0 && d.expiresMs <= nowMs) {
            d.status = DraftStatus::Expired;
            ++n;
            audit("system", "draft.expire", d.id, nowMs);
        }
    return n;
}
ToolError DraftStore::preview(const std::string& draftId,
                              std::vector<DiffEntry>& out, Clock nowMs) {
    expireDrafts(nowMs);
    const Draft* d = findDraft(draftId);
    if (!d) return err(ErrorCode::NotFound, "draft not found: " + draftId,
                       "draft non trovato: " + draftId, "draftId");
    if (d->status != DraftStatus::Pending)
        return err(ErrorCode::Conflict,
                   std::string("draft is ") + draftStatusName(d->status),
                   "draft non in attesa", "draftId");
    ShowModel applied;
    if (ToolError e = validateOps(show_, d->ops, &applied); !e.ok()) return e;
    out = diffModels(show_, applied);
    return {};
}
ToolError DraftStore::decide(const std::string& draftId, bool confirm,
                             const std::string& actor, Clock nowMs) {
    expireDrafts(nowMs);
    Draft* d = findDraftMut(draftId);
    if (!d) return err(ErrorCode::NotFound, "draft not found: " + draftId,
                       "draft non trovato: " + draftId, "draftId");
    if (d->status == DraftStatus::Expired)
        return err(ErrorCode::Expired, "draft expired", "draft scaduto", "draftId");
    if (d->status != DraftStatus::Pending)
        return err(ErrorCode::Conflict,
                   std::string("draft already ") + draftStatusName(d->status),
                   "draft gia' deciso", "draftId");
    if (confirm && separationOfDuties && actor == d->author)
        return err(ErrorCode::PermissionDenied,
                   "separation of duties: author cannot confirm own draft",
                   "separazione dei ruoli: l'autore non puo' confermare", "draftId");
    if (!confirm) {
        d->status = DraftStatus::Rejected;
        d->decidedMs = nowMs; d->decidedBy = actor;
        if (d->teach.empty()) d->teach = "reject";
        audit(actor, "draft.reject", d->id, nowMs);
        return {};
    }
    if (d->baseRevision != revision_) {
        audit(actor, "draft.confirm.conflict", d->id, nowMs);
        return err(ErrorCode::RevisionConflict,
                   "draft is stale (base " + std::to_string(d->baseRevision) +
                       ", current " + std::to_string(revision_) + ")",
                   "draft non aggiornato", "baseRevision");
    }
    ShowModel applied;
    if (ToolError e = validateOps(show_, d->ops, &applied); !e.ok()) return e;
    show_ = std::move(applied);          // atomic: validated clone swaps in
    ++revision_;
    snapshot();
    d->status = DraftStatus::Confirmed;
    d->decidedMs = nowMs; d->decidedBy = actor;
    if (d->teach.empty()) d->teach = "accept";
    audit(actor, "draft.confirm",
          d->id + " -> revision " + std::to_string(revision_), nowMs);
    return {};
}
ToolError DraftStore::teach(const std::string& draftId, const std::string& verdict,
                            const std::string& note, const std::string& actor,
                            Clock nowMs) {
    if (verdict != "accept" && verdict != "reject" && verdict != "edit")
        return err(ErrorCode::Validation, "verdict must be accept|reject|edit",
                   "verdict deve essere accept|reject|edit", "verdict");
    Draft* d = findDraftMut(draftId);
    if (!d) return err(ErrorCode::NotFound, "draft not found: " + draftId,
                       "draft non trovato: " + draftId, "draftId");
    d->teach = verdict;
    d->teachNote = note;
    audit(actor, "draft.teach", draftId + " " + verdict, nowMs);
    return {};
}
ToolError DraftStore::rollback(std::int64_t toRevision, const std::string& actor,
                               Clock nowMs) {
    auto it = snapshots_.find(toRevision);
    if (it == snapshots_.end())
        return err(ErrorCode::NotFound,
                   "no retained snapshot for revision " + std::to_string(toRevision),
                   "nessuno snapshot per la revisione richiesta", "toRevision");
    show_ = it->second;
    ++revision_;                 // history is never rewritten
    snapshot();
    audit(actor, "rollback",
          "to " + std::to_string(toRevision) + " as revision " +
              std::to_string(revision_), nowMs);
    return {};
}
std::vector<std::int64_t> DraftStore::snapshotRevisions() const {
    std::vector<std::int64_t> out;
    for (const auto& [r, _] : snapshots_) out.push_back(r);
    return out;
}
ToolError DraftStore::revisionDiff(std::int64_t fromRev, std::int64_t toRev,
                                   std::vector<DiffEntry>& out) const {
    auto a = snapshots_.find(fromRev), b = snapshots_.find(toRev);
    if (a == snapshots_.end() || b == snapshots_.end())
        return err(ErrorCode::NotFound, "snapshot revision not retained",
                   "revisione snapshot non disponibile", "revision");
    out = diffModels(a->second, b->second);
    return {};
}

void DraftStore::audit(const std::string& actor, const std::string& action,
                       const std::string& detail, Clock nowMs) {
    AuditEntry e;
    e.seq = static_cast<std::int64_t>(audit_.size()) + 1;
    e.atMs = nowMs; e.actor = actor; e.action = action; e.detail = detail;
    e.prevHash = audit_.empty() ? std::string(64, '0') : audit_.back().hash;
    e.hash = security::hexEncode(security::sha256(auditCanonical(e)));
    audit_.push_back(std::move(e));
}
bool DraftStore::verifyAudit(std::string* why) const {
    std::string prev(64, '0');
    for (std::size_t i = 0; i < audit_.size(); ++i) {
        const auto& e = audit_[i];
        if (e.seq != static_cast<std::int64_t>(i) + 1 || e.prevHash != prev ||
            e.hash != security::hexEncode(security::sha256(auditCanonical(e)))) {
            if (why) *why = "audit chain broken at seq " + std::to_string(e.seq);
            return false;
        }
        prev = e.hash;
    }
    return true;
}
Json DraftStore::auditJson(std::size_t limit) const {
    Json arr = Json::Array{};
    std::size_t start = audit_.size() > limit ? audit_.size() - limit : 0;
    for (std::size_t i = start; i < audit_.size(); ++i) {
        const auto& e = audit_[i];
        Json j = Json::Object{};
        j.set("seq", static_cast<long long>(e.seq));
        j.set("atMs", static_cast<long long>(e.atMs));
        j.set("actor", e.actor); j.set("action", e.action); j.set("detail", e.detail);
        j.set("hash", e.hash);
        arr.push(j);
    }
    return arr;
}
Json DraftStore::draftJson(const Draft& d) const {
    Json j = Json::Object{};
    j.set("id", d.id); j.set("description", d.description);
    j.set("rationale", d.rationale); j.set("author", d.author);
    j.set("status", draftStatusName(d.status));
    j.set("baseRevision", static_cast<long long>(d.baseRevision));
    if (d.confidence >= 0) j.set("confidence", d.confidence);
    Json ops = Json::Array{};
    for (const auto& op : d.ops) ops.push(opJson(op));
    j.set("ops", ops);
    j.set("createdMs", static_cast<long long>(d.createdMs));
    j.set("expiresMs", static_cast<long long>(d.expiresMs));
    if (!d.decidedBy.empty()) j.set("decidedBy", d.decidedBy);
    if (!d.teach.empty()) { j.set("teach", d.teach); j.set("teachNote", d.teachNote); }
    return j;
}
Json DraftStore::diffJson(const std::vector<DiffEntry>& diff) {
    Json arr = Json::Array{};
    for (const auto& e : diff) {
        Json j = Json::Object{};
        j.set("collection", e.collection); j.set("key", e.key); j.set("kind", e.kind);
        Json cf = Json::Array{};
        for (auto& f : e.changedFields) cf.push(f);
        j.set("changedFields", cf);
        j.set("before", e.before); j.set("after", e.after);
        arr.push(j);
    }
    return arr;
}

Json DraftStore::serialize() const {
    Json root = Json::Object{};
    root.set("revision", static_cast<long long>(revision_));
    root.set("nextDraft", static_cast<long long>(nextDraft_));
    root.set("show", showJson(show_));
    Json snaps = Json::Object{};
    for (const auto& [r, s] : snapshots_) snaps.set(std::to_string(r), showJson(s));
    root.set("snapshots", snaps);
    Json drafts = Json::Array{};
    for (const auto& [_, d] : drafts_) {
        Json j = draftJson(d);
        j.set("idempotencyKey", d.idempotencyKey);
        j.set("decidedMs", static_cast<long long>(d.decidedMs));
        drafts.push(j);
    }
    root.set("drafts", drafts);
    Json audit = Json::Array{};
    for (const auto& e : audit_) {
        Json j = Json::Object{};
        j.set("seq", static_cast<long long>(e.seq));
        j.set("atMs", static_cast<long long>(e.atMs));
        j.set("actor", e.actor); j.set("action", e.action); j.set("detail", e.detail);
        j.set("prevHash", e.prevHash); j.set("hash", e.hash);
        audit.push(j);
    }
    root.set("audit", audit);
    return root;
}
std::string DraftStore::deserialize(const Json& j) {
    DraftStore next;
    next.draftTtlMs = draftTtlMs; next.maxOpsPerDraft = maxOpsPerDraft;
    next.maxSnapshots = maxSnapshots; next.separationOfDuties = separationOfDuties;
    if (!j.find("show") || !showFromJson(*j.find("show"), next.show_))
        return "bad show model";
    next.revision_ = j.find("revision")
                         ? static_cast<std::int64_t>(j.find("revision")->asNumber()) : 0;
    next.nextDraft_ = j.find("nextDraft")
                          ? static_cast<std::int64_t>(j.find("nextDraft")->asNumber()) : 1;
    if (const Json* snaps = j.find("snapshots"))
        for (const auto& [r, s] : snaps->asObject()) {
            ShowModel m;
            if (!showFromJson(s, m)) return "bad snapshot " + r;
            next.snapshots_[std::stoll(r)] = std::move(m);
        }
    if (const Json* drafts = j.find("drafts"))
        for (const auto& dj : drafts->asArray()) {
            Draft d;
            d.id = dj.find("id") ? dj.find("id")->asString() : "";
            if (d.id.empty()) return "draft without id";
            d.description = dj.find("description") ? dj.find("description")->asString() : "";
            d.rationale = dj.find("rationale") ? dj.find("rationale")->asString() : "";
            d.author = dj.find("author") ? dj.find("author")->asString() : "";
            std::string st = dj.find("status") ? dj.find("status")->asString() : "pending";
            d.status = st == "confirmed" ? DraftStatus::Confirmed
                       : st == "rejected" ? DraftStatus::Rejected
                       : st == "expired" ? DraftStatus::Expired : DraftStatus::Pending;
            d.baseRevision = dj.find("baseRevision")
                                 ? static_cast<std::int64_t>(dj.find("baseRevision")->asNumber()) : 0;
            d.confidence = dj.find("confidence") ? dj.find("confidence")->asNumber() : -1;
            if (const Json* ops = dj.find("ops"))
                for (const auto& oj : ops->asArray()) {
                    DraftOp op;
                    if (!opFromJson(oj, op)) return "bad op in draft " + d.id;
                    d.ops.push_back(std::move(op));
                }
            d.createdMs = dj.find("createdMs") ? static_cast<Clock>(dj.find("createdMs")->asNumber()) : 0;
            d.expiresMs = dj.find("expiresMs") ? static_cast<Clock>(dj.find("expiresMs")->asNumber()) : 0;
            d.decidedMs = dj.find("decidedMs") ? static_cast<Clock>(dj.find("decidedMs")->asNumber()) : 0;
            d.decidedBy = dj.find("decidedBy") ? dj.find("decidedBy")->asString() : "";
            d.idempotencyKey = dj.find("idempotencyKey") ? dj.find("idempotencyKey")->asString() : "";
            d.teach = dj.find("teach") ? dj.find("teach")->asString() : "";
            d.teachNote = dj.find("teachNote") ? dj.find("teachNote")->asString() : "";
            next.drafts_.emplace(d.id, std::move(d));
        }
    if (const Json* audit = j.find("audit"))
        for (const auto& aj : audit->asArray()) {
            AuditEntry e;
            e.seq = aj.find("seq") ? static_cast<std::int64_t>(aj.find("seq")->asNumber()) : 0;
            e.atMs = aj.find("atMs") ? static_cast<Clock>(aj.find("atMs")->asNumber()) : 0;
            e.actor = aj.find("actor") ? aj.find("actor")->asString() : "";
            e.action = aj.find("action") ? aj.find("action")->asString() : "";
            e.detail = aj.find("detail") ? aj.find("detail")->asString() : "";
            e.prevHash = aj.find("prevHash") ? aj.find("prevHash")->asString() : "";
            e.hash = aj.find("hash") ? aj.find("hash")->asString() : "";
            next.audit_.push_back(std::move(e));
        }
    std::string why;
    if (!next.verifyAudit(&why)) return "audit verification failed: " + why;
    *this = std::move(next);  // atomic swap after full validation
    return "";
}

} // namespace lumen::mcp3

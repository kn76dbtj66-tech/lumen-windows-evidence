// mcp3 dispatch: authenticate -> authorize -> rate-limit -> validate ->
// execute -> audit. Write tools only create/decide drafts; no direct mutation.
#include "lumen/mcp3/mcp3.hpp"

#include <algorithm>

namespace lumen::mcp3 {
namespace {
ToolError err(ErrorCode c, std::string en, std::string it, std::string f = "") {
    return {c, std::move(en), std::move(it), std::move(f), 0};
}
std::string str(const Json& a, const char* k, const std::string& dflt = "") {
    const Json* v = a.find(k);
    return v ? v->asString(dflt) : dflt;
}
bool boolean(const Json& a, const char* k, bool dflt = false) {
    const Json* v = a.find(k);
    return v ? v->asBool(dflt) : dflt;
}
std::int64_t integer(const Json& a, const char* k, std::int64_t dflt = 0) {
    const Json* v = a.find(k);
    return v ? static_cast<std::int64_t>(v->asNumber(static_cast<double>(dflt))) : dflt;
}
bool opsFromArgs(const Json& a, std::vector<DraftOp>& ops, ToolError& e) {
    const Json* arr = a.find("ops");
    if (!arr || !arr->isArray()) {
        e = err(ErrorCode::Validation, "ops must be an array", "ops deve essere un array", "ops");
        return false;
    }
    for (const auto& oj : arr->asArray()) {
        if (!oj.isObject()) {
            e = err(ErrorCode::Validation, "each op must be an object",
                    "ogni op deve essere un oggetto", "ops");
            return false;
        }
        DraftOp op;
        op.op = str(oj, "op"); op.collection = str(oj, "collection");
        op.key = str(oj, "key");
        op.fields = oj.find("fields") ? *oj.find("fields") : Json::Object{};
        ops.push_back(std::move(op));
    }
    return true;
}
CallResult fail(const std::string& tool, ToolError e) {
    CallResult r; r.tool = tool; r.error = std::move(e); return r;
}
CallResult ok(const std::string& tool, Json content) {
    CallResult r; r.tool = tool; r.content = std::move(content); return r;
}
} // namespace

Json CallResult::toJson(Lang lang) const {
    Json j = Json::Object{};
    j.set("isError", !error.ok());
    Json sc = Json::Object{};
    if (error.ok()) sc = content;
    else sc.set("error", error.toJson(lang));
    j.set("structuredContent", sc);
    Json text = Json::Array{};
    Json t = Json::Object{};
    t.set("type", "text");
    t.set("text", sc.dump());
    text.push(t);
    j.set("content", text);
    return j;
}

Json Dispatcher::diagnostics() const {
    Json j = Json::Object{};
    j.set("mode", modeName(auth.mode));
    j.set("revision", static_cast<long long>(store.revision()));
    j.set("entities", static_cast<long long>(store.entityCount()));
    j.set("drafts", static_cast<long long>(store.listDrafts().size()));
    j.set("pendingDrafts",
          static_cast<long long>(store.listDrafts(DraftStatus::Pending).size()));
    j.set("tools", static_cast<long long>(registry.size()));
    j.set("principals", static_cast<long long>(auth.size()));
    j.set("demoOnly", true);
    j.set("physicalOutput", false);
    return j;
}

Json Dispatcher::listTools(const std::string& token, const std::string& sourceKey,
                           std::size_t pageSize, const std::string& cursor,
                           Clock nowMs) {
    auto id = auth.authenticate(token, sourceKey, nowMs);
    Json j = Json::Object{};
    if (!id.error.ok()) { j.set("error", id.error.toJson(lang)); return j; }
    auto page = registry.list(
        [&](const ToolDef& d) { return auth.visible(id.principal, d); },
        pageSize, cursor);
    Json arr = Json::Array{};
    for (const ToolDef* d : page.items) arr.push(registry.describe(*d, lang));
    j.set("tools", arr);
    j.set("total", static_cast<long long>(page.total));
    if (!page.nextCursor.empty()) j.set("nextCursor", page.nextCursor);
    return j;
}

CallResult Dispatcher::call(const std::string& toolName, const Json& args,
                            const std::string& token, const std::string& sourceKey,
                            Clock nowMs) {
    auto id = auth.authenticate(token, sourceKey, nowMs);
    if (!id.error.ok()) {
        store.audit(sourceKey, "auth.fail", toolName, nowMs);
        return fail(toolName, id.error);
    }
    const Principal& principal = *id.principal;
    const ToolDef* def = registry.find(toolName);
    if (!def) {
        store.audit(principal.id, "tool.unknown", toolName, nowMs);
        return fail(toolName, err(ErrorCode::UnknownTool, "unknown tool: " + toolName,
                                  "tool sconosciuto: " + toolName));
    }
    AuthDecision decision = auth.authorize(&principal, *def);
    if (!decision.allowed) {
        store.audit(principal.id, "tool.denied", toolName + " " + decision.reason, nowMs);
        return fail(toolName, {decision.code, decision.reason, decision.reason, "", 0});
    }
    if (ToolError e = auth.checkRate(principal.id, def->isWrite(), nowMs); !e.ok()) {
        store.audit(principal.id, "tool.rate_limited", toolName, nowMs);
        return fail(toolName, e);
    }
    Json normalized;
    if (ToolError e = registry.validateArgs(*def, args, normalized, lang); !e.ok()) {
        store.audit(principal.id, "tool.invalid_args", toolName + " " + e.message, nowMs);
        return fail(toolName, e);
    }
    CallResult r = execute(*def, normalized, principal, nowMs);
    store.audit(principal.id, r.ok() ? "tool.call" : "tool.error",
                toolName + (r.ok() ? std::string{} : std::string(" ") + errorCodeName(r.error.code)), nowMs);
    return r;
}

std::string Dispatcher::explain(const std::string& subject) const {
    if (const Draft* d = store.findDraft(subject)) {
        std::string s = "Draft " + d->id + " by " + d->author + " (" +
                        draftStatusName(d->status) + ", base revision " +
                        std::to_string(d->baseRevision) + "): " + d->description;
        if (!d->rationale.empty()) s += " Rationale: " + d->rationale;
        s += " Ops: " + std::to_string(d->ops.size()) +
             ". Nothing is applied until a human confirms it.";
        return s;
    }
    auto feats = builtinFeatures();
    if (std::find(feats.begin(), feats.end(), subject) != feats.end())
        return "Feature '" + subject +
               "': read it with lumen." + subject +
               ".read, ask lumen." + subject +
               ".suggest for a previewed proposal; suggestions can only "
               "create pending drafts, never apply directly (demo mode).";
    if (const ToolDef* t = registry.find(subject))
        return t->name + ": " + t->descriptionEn + " (scope " +
               scopeName(t->requiredScope) + ", min mode " + modeName(t->minMode) + ")";
    return "Unknown subject: " + subject;
}

CallResult Dispatcher::suggest(const std::string& feature, const std::string& goal,
                               bool createDraft, const Principal& author,
                               Clock nowMs) {
    auto feats = builtinFeatures();
    if (std::find(feats.begin(), feats.end(), feature) == feats.end())
        return fail("lumen.ai_suggest",
                    err(ErrorCode::Validation, "unknown feature: " + feature,
                        "feature sconosciuta: " + feature, "feature"));
    if (goal.empty())
        return fail("lumen.ai_suggest",
                    err(ErrorCode::Validation, "goal required", "obiettivo richiesto", "goal"));
    // Deterministic offline heuristic (no model, no network): propose adding
    // a named placeholder entity in the feature collection, clearly labelled
    // as a suggestion a human must review/edit before confirming.
    std::string collection = feature == "led_wall" ? "led_wall"
                             : feature == "audio_director" ? "audio"
                             : feature == "safety" || feature == "docs" ? "notes"
                             : feature;
    std::string g = fold(goal);
    double confidence = 0.45;
    std::vector<std::string> warnings = {
        "deterministic offline suggestion; review before confirming",
        "demo mode: nothing is applied without human confirm"};
    if (g.find("blackout") != std::string::npos || g.find("buio") != std::string::npos) {
        confidence = 0.3;
        warnings.push_back("goal mentions blackout: extra human review advised");
    }
    if (goal.size() > 40) confidence += 0.1;
    std::string key = "suggested-" + feature + "-" +
                      std::to_string(store.revision() + 1);
    Json fields = Json::Object{};
    fields.set("name", goal.substr(0, 80));
    fields.set("suggestedBy", "mcp3-offline");
    fields.set("feature", feature);
    DraftOp op{"add", collection, key, fields};
    Json content = Json::Object{};
    content.set("feature", feature);
    content.set("suggestion", "Add '" + key + "' to " + collection + " for goal: " + goal);
    content.set("confidence", confidence);
    Json w = Json::Array{};
    for (auto& s : warnings) w.push(s);
    content.set("warnings", w);
    std::vector<DiffEntry> diff;
    ShowModel applied;
    if (ToolError e = store.validateOps(store.show(), {op}, &applied); e.ok()) {
        // Preview via a throwaway diff of current vs applied.
        content.set("previewValid", true);
    } else {
        content.set("previewValid", false);
        content.set("previewError", e.message);
        createDraft = false;
    }
    if (createDraft) {
        auto res = store.createDraft(author.id, "Suggest " + feature + ": " + goal,
                                     {op}, store.revision(),
                                     "offline deterministic suggestion", confidence,
                                     "", nowMs);
        if (!res.error.ok()) return fail("lumen.ai_suggest", res.error);
        content.set("draftId", res.draftId);
        content.set("draftStatus", "pending");
    }
    return ok("lumen.ai_suggest", content);
}

CallResult Dispatcher::execute(const ToolDef& def, const Json& a,
                               const Principal& principal, Clock nowMs) {
    const std::string& n = def.name;
    auto wrap = [&](Json content) { return ok(n, std::move(content)); };
    if (n == "lumen.auth_whoami") return wrap(auth.whoami(&principal));
    if (n == "lumen.diagnostics") return wrap(diagnostics());
    if (n == "lumen.show_summary") return wrap(store.showSummary());
    if (n == "lumen.export_show") return wrap(store.exportShow());
    if (n == "lumen.list_entities") {
        std::string col = str(a, "collection"), q = fold(str(a, "query"));
        std::string cursor = str(a, "cursor");
        std::size_t limit = static_cast<std::size_t>(std::max<std::int64_t>(
            1, integer(a, "limit", 50)));
        if (isForbiddenCollection(col))
            return fail(n, err(ErrorCode::Forbidden, "forbidden collection",
                               "collezione vietata", "collection"));
        Json items = Json::Array{};
        std::size_t total = 0;
        std::string next;
        auto it = store.show().find(col);
        if (it != store.show().end())
            for (const auto& [k, v] : it->second) {
                if (!q.empty() && fold(k + " " + v.dump()).find(q) == std::string::npos)
                    continue;
                ++total;
                if (!cursor.empty() && k <= cursor) continue;
                if (items.asArray().size() < limit) {
                    Json item = Json::Object{};
                    item.set("key", k); item.set("fields", v);
                    items.push(item);
                    next = k;
                }
            }
        Json j = Json::Object{};
        j.set("items", items);
        j.set("total", static_cast<long long>(total));
        if (total > items.asArray().size()) j.set("nextCursor", next);
        return wrap(j);
    }
    if (n == "lumen.get_entity") {
        std::string col = str(a, "collection"), key = str(a, "key");
        auto ci = store.show().find(col);
        if (ci == store.show().end() || !ci->second.count(key))
            return fail(n, err(ErrorCode::NotFound, "entity not found",
                               "entita' non trovata", "key"));
        Json j = Json::Object{};
        j.set("collection", col); j.set("key", key);
        j.set("fields", ci->second.at(key));
        return wrap(j);
    }
    if (n == "lumen.import_preview" || n == "lumen.draft_modification") {
        std::vector<DraftOp> ops; ToolError e;
        if (!opsFromArgs(a, ops, e)) return fail(n, e);
        if (n == "lumen.import_preview") {
            ShowModel applied;
            ToolError ve = store.validateOps(store.show(), ops, &applied);
            Json j = Json::Object{};
            j.set("valid", ve.ok());
            if (!ve.ok()) j.set("error", ve.toJson(lang));
            return wrap(j);
        }
        double confidence = a.find("confidence") ? a.find("confidence")->asNumber() : -1;
        auto res = store.createDraft(principal.id, str(a, "description"), ops,
                                     integer(a, "baseRevision"), str(a, "rationale"),
                                     confidence, str(a, "idempotencyKey"), nowMs);
        if (!res.error.ok()) return fail(n, res.error);
        Json j = Json::Object{};
        j.set("draftId", res.draftId);
        j.set("status", "pending");
        j.set("baseRevision", static_cast<long long>(store.revision()));
        j.set("replayed", res.replayed);
        return wrap(j);
    }
    if (n == "lumen.list_drafts") {
        store.expireDrafts(nowMs);
        std::optional<DraftStatus> st;
        std::string s = str(a, "status");
        if (s == "pending") st = DraftStatus::Pending;
        else if (s == "confirmed") st = DraftStatus::Confirmed;
        else if (s == "rejected") st = DraftStatus::Rejected;
        else if (s == "expired") st = DraftStatus::Expired;
        else if (!s.empty())
            return fail(n, err(ErrorCode::Validation, "bad status filter",
                               "filtro stato non valido", "status"));
        Json arr = Json::Array{};
        for (const Draft* d : store.listDrafts(st, str(a, "author"), str(a, "query")))
            arr.push(store.draftJson(*d));
        Json j = Json::Object{}; j.set("drafts", arr);
        return wrap(j);
    }
    if (n == "lumen.get_draft") {
        const Draft* d = store.findDraft(str(a, "draftId"));
        if (!d) return fail(n, err(ErrorCode::NotFound, "draft not found",
                                   "draft non trovato", "draftId"));
        Json j = Json::Object{}; j.set("draft", store.draftJson(*d));
        return wrap(j);
    }
    if (n == "lumen.draft_preview") {
        std::vector<DiffEntry> diff;
        if (ToolError e = store.preview(str(a, "draftId"), diff, nowMs); !e.ok())
            return fail(n, e);
        Json j = Json::Object{}; j.set("diff", DraftStore::diffJson(diff));
        return wrap(j);
    }
    if (n == "lumen.confirm_draft") {
        std::string id = str(a, "draftId");
        if (ToolError e = store.decide(id, boolean(a, "confirm"), principal.id, nowMs);
            !e.ok()) return fail(n, e);
        Json j = Json::Object{};
        j.set("draftId", id);
        j.set("status", draftStatusName(store.findDraft(id)->status));
        j.set("revision", static_cast<long long>(store.revision()));
        return wrap(j);
    }
    if (n == "lumen.teach_feedback") {
        std::string id = str(a, "draftId");
        if (ToolError e = store.teach(id, str(a, "verdict"), str(a, "note"),
                                      principal.id, nowMs); !e.ok())
            return fail(n, e);
        Json j = Json::Object{}; j.set("draftId", id); j.set("teach", str(a, "verdict"));
        return wrap(j);
    }
    if (n == "lumen.list_revisions") {
        Json arr = Json::Array{};
        for (auto r : store.snapshotRevisions()) arr.push(static_cast<long long>(r));
        Json j = Json::Object{};
        j.set("revision", static_cast<long long>(store.revision()));
        j.set("snapshots", arr);
        return wrap(j);
    }
    if (n == "lumen.revision_diff") {
        std::vector<DiffEntry> diff;
        if (ToolError e = store.revisionDiff(integer(a, "fromRevision"),
                                             integer(a, "toRevision"), diff); !e.ok())
            return fail(n, e);
        Json j = Json::Object{}; j.set("diff", DraftStore::diffJson(diff));
        return wrap(j);
    }
    if (n == "lumen.rollback") {
        if (!boolean(a, "confirm"))
            return fail(n, err(ErrorCode::Validation, "rollback requires confirm=true",
                               "rollback richiede confirm=true", "confirm"));
        std::int64_t to = integer(a, "toRevision");
        if (ToolError e = store.rollback(to, principal.id, nowMs); !e.ok())
            return fail(n, e);
        Json j = Json::Object{};
        j.set("revision", static_cast<long long>(store.revision()));
        j.set("rolledBackTo", static_cast<long long>(to));
        return wrap(j);
    }
    if (n == "lumen.audit_log") {
        Json j = Json::Object{};
        j.set("entries", store.auditJson(static_cast<std::size_t>(
                             std::max<std::int64_t>(1, integer(a, "limit", 100)))));
        return wrap(j);
    }
    if (n == "lumen.audit_verify") {
        std::string why;
        Json j = Json::Object{};
        j.set("valid", store.verifyAudit(&why));
        j.set("entries", static_cast<long long>(store.auditLog().size()));
        if (!why.empty()) j.set("why", why);
        return wrap(j);
    }
    if (n == "lumen.docs_search") {
        Json arr = Json::Array{};
        for (const ToolDef* d : registry.search(str(a, "query")))
            arr.push(registry.describe(*d, lang));
        Json j = Json::Object{}; j.set("tools", arr);
        return wrap(j);
    }
    if (n == "lumen.ai_explain") {
        Json j = Json::Object{};
        j.set("subject", str(a, "subject"));
        j.set("explanation", explain(str(a, "subject")));
        return wrap(j);
    }
    if (n == "lumen.ai_suggest")
        return suggest(str(a, "feature"), str(a, "goal"),
                       boolean(a, "createDraft"), principal, nowMs);
    // Per-feature read/suggest: lumen.<feature>.read|suggest
    if (def.feature != "core") {
        if (n == "lumen." + def.feature + ".read") {
            Json j = Json::Object{};
            j.set("feature", def.feature);
            std::string col = def.feature == "audio_director" ? "audio" : def.feature;
            auto it = store.show().find(col);
            j.set("entities", static_cast<long long>(
                                  it == store.show().end() ? 0 : it->second.size()));
            j.set("revision", static_cast<long long>(store.revision()));
            return wrap(j);
        }
        if (n == "lumen." + def.feature + ".suggest")
            return suggest(def.feature, str(a, "goal"),
                           boolean(a, "createDraft"), principal, nowMs);
    }
    return fail(n, err(ErrorCode::UnknownTool, "tool has no handler: " + n,
                       "tool senza handler: " + n));
}

} // namespace lumen::mcp3

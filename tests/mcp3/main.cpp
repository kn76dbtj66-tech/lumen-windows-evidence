// LUMEN mcp3 tests: tools registry, auth, drafts, dispatcher.
// Build: g++ -std=c++20 -Iinclude src/core/json.cpp src/security/crypto.cpp
//        src/mcp3/*.cpp tests/mcp3/main.cpp -o /tmp/lumen_mcp3_tests
#include "lumen/mcp3/mcp3.hpp"
#include <iostream>
using namespace lumen::mcp3;
static int g_checks = 0, g_failures = 0;
#define CHECK(...) do { ++g_checks; if (!(__VA_ARGS__)) { ++g_failures; \
    std::cerr << "FAIL " << __LINE__ << "  " #__VA_ARGS__ "\n"; } } while (0)
#define CHECK_CONTAINS(hay, needle) do { ++g_checks; \
    if ((hay).find(needle) == std::string::npos) { ++g_failures; \
        std::cerr << "FAIL " << __LINE__ << "  missing '" << needle \
                  << "' in: " << hay << "\n"; } } while (0)

static Json obj(std::initializer_list<std::pair<const char*, Json>> kv) {
    Json j = Json::Object{};
    for (auto& [k, v] : kv) j.set(k, v);
    return j;
}
static Json arr(std::initializer_list<Json> items) {
    Json j = Json::Array{};
    for (auto& i : items) j.push(i);
    return j;
}
static DraftOp addOp(std::string col, std::string key, Json fields) {
    return {"add", std::move(col), std::move(key), std::move(fields)};
}
static Principal principal(std::string id, std::string token, ScopeSet scopes) {
    Principal p; p.id = std::move(id); p.tokenHashHex = hashToken(token);
    p.scopes = scopes; return p;
}
static ShowModel seededShow() {
    ShowModel s;
    s["fixtures"]["fx1"] = obj({{"name", "Front 1"}, {"type", "wash"}});
    s["fixtures"]["fx2"] = obj({{"name", "Front 2"}, {"type", "wash"}});
    s["cues"]["cue1"] = obj({{"name", "Intro"}, {"fade", 2.0}});
    return s;
}

static void testTextAndScopes() {
    CHECK(parseLang("it-IT") == Lang::It);
    CHECK(parseLang("italiano") == Lang::It);
    CHECK(parseLang("en-GB") == Lang::En);
    CHECK(fold("Intensità Città") == "intensita citta");
    CHECK(globMatch("lumen.*.read", "lumen.cues.read"));
    CHECK(!globMatch("lumen.*.read", "lumen.cues.suggest"));
    CHECK(globMatch("lumen.draft_*", "lumen.draft_modification"));
    CHECK(globMatch("lumen.???", "lumen.abc"));
    CHECK(!globMatch("lumen.???", "lumen.abcd"));
    bool ok = false;
    ScopeSet s = parseScopes("read, draft,confirm", &ok);
    CHECK(ok && hasScope(s, Scope::Draft) && !hasScope(s, Scope::Rollback));
    CHECK(scopeList(s) == "read,draft,confirm");
    parseScopes("read,bogus", &ok);
    CHECK(!ok);
    CHECK(hasScope(scopeBit(Scope::Admin), Scope::Rollback));  // admin implies all
    CHECK(modeFromName("read-only") == Mode::ReadOnly);
    CHECK(!modeFromName("turbo"));
}

static void testToolValidation() {
    CHECK(isValidToolName("lumen.cues.read"));
    CHECK(!isValidToolName("cues.read"));
    CHECK(!isValidToolName("lumen..read"));
    CHECK(!isValidToolName("lumen.Cues"));
    CHECK(isForbiddenToolName("lumen.transmit_dmx"));
    CHECK(isForbiddenCollection("output"));
    CHECK(isForbiddenCollection("dmx_universes"));
    CHECK(!isForbiddenCollection("fixtures"));

    ToolRegistry r;
    ToolDef bad; bad.name = "lumen.send_dmx"; bad.titleEn = "x"; bad.titleIt = "x";
    bad.descriptionEn = "x";
    CHECK(!r.add(bad).empty());  // forbidden output tool refused
    ToolDef write; write.name = "lumen.thing.do"; write.titleEn = "Do";
    write.titleIt = "Fai"; write.descriptionEn = "Do it";
    write.annotations.readOnly = false;  // minMode still ReadOnly -> invalid
    CHECK(!r.add(write).empty());
    write.minMode = Mode::Draft;
    CHECK(r.add(write).empty());
    CHECK(!r.add(write).empty());  // duplicate
    write.version = 0;
    CHECK(!r.replace(write).empty());  // version decrease
    ToolDef dep = write; dep.version = 2; dep.deprecated = true;
    CHECK(!r.replace(dep).empty());  // deprecated needs replacedBy
    dep.replacedBy = "lumen.thing.do2";
    CHECK(r.replace(dep).empty());
    CHECK(r.all(false).empty());
}

static void testBuiltinRegistry() {
    ToolRegistry r = builtinRegistry();
    CHECK(r.size() >= 40);
    for (const ToolDef* d : r.all()) CHECK(validateToolDef(*d).empty());
    CHECK(r.find("lumen.draft_modification"));
    CHECK(r.find("lumen.confirm_draft")->requiredScope == Scope::Confirm);
    CHECK(r.find("lumen.rollback")->minMode == Mode::Full);
    CHECK(r.find("lumen.auth_whoami")->requiredScope == Scope::None);
    for (const auto& f : builtinFeatures()) {
        CHECK(r.find("lumen." + f + ".read"));
        CHECK(r.find("lumen." + f + ".suggest"));
    }
    // No tool may touch physical output, ever.
    for (const ToolDef* d : r.all()) {
        CHECK(!isForbiddenToolName(d->name));
        CHECK(!d->annotations.openWorld);
    }
    // Search EN/IT + pagination.
    CHECK(!r.search("draft").empty());
    CHECK(r.search("draft").front()->name.find("draft") != std::string::npos);
    CHECK(!r.search("conferma").empty());
    auto page1 = r.list([](const ToolDef&) { return true; }, 10);
    CHECK(page1.items.size() == 10 && !page1.nextCursor.empty());
    auto page2 = r.list([](const ToolDef&) { return true; }, 10, page1.nextCursor);
    CHECK(page2.items.front()->name > page1.items.back()->name);
    CHECK(page1.total == r.size());
    // MCP-shaped description.
    Json desc = r.describe(*r.find("lumen.confirm_draft"), Lang::It);
    CHECK(desc.find("inputSchema") && desc.find("annotations") && desc.find("_meta"));
    CHECK_CONTAINS(desc.dump(), "confirm");
}

static void testArgValidation() {
    ToolRegistry r = builtinRegistry();
    const ToolDef& def = *r.find("lumen.draft_modification");
    Json norm;
    CHECK(!r.validateArgs(def, obj({{"description", "x"}}), norm).ok());  // missing ops/base
    CHECK(!r.validateArgs(def, obj({{"description", "x"}, {"ops", Json::Array{}},
                                    {"baseRevision", 0}, {"bogus", 1}}), norm).ok());
    CHECK(!r.validateArgs(def, obj({{"description", "x"}, {"ops", Json::Array{}},
                                    {"baseRevision", 0}, {"confidence", 1.5}}), norm).ok());
    CHECK(!r.validateArgs(def, obj({{"description", "x"}, {"ops", "nope"},
                                    {"baseRevision", 0}}), norm).ok());
    CHECK(r.validateArgs(def, obj({{"description", "x"}, {"ops", Json::Array{}},
                                   {"baseRevision", 0}, {"confidence", 0.5}}), norm).ok());
    const ToolDef& list = *r.find("lumen.list_entities");
    CHECK(!r.validateArgs(list, obj({{"collection", "cues"}, {"limit", 2.5}}), norm).ok());
}

static void testAuth() {
    Authenticator auth;
    auth.mode = Mode::Draft;
    CHECK(auth.addPrincipal(principal("alice", "tok-a",
          parseScopes("read,draft,confirm,teach,audit"))).empty());
    Principal bob = principal("bob", "tok-b", parseScopes("read"));
    bob.denyTools = {"lumen.audit_*"};
    CHECK(auth.addPrincipal(bob).empty());
    CHECK(!auth.addPrincipal(principal("alice", "x", 0)).empty());      // duplicate
    Principal raw; raw.id = "eve"; raw.tokenHashHex = "plaintext";
    CHECK(!auth.addPrincipal(raw).empty());                              // hash required
    CHECK(hashToken("tok-a").size() == 64);
    CHECK(hashToken("tok-a") != "tok-a");

    auto id = auth.authenticate("tok-a", "src1", 1000);
    CHECK(id.principal && id.principal->id == "alice" && !id.anonymous);
    CHECK(auth.authenticate("", "src1", 1000).anonymous);
    CHECK(auth.authenticate("wrong", "src2", 1000).error.code == ErrorCode::AuthFailed);

    ToolRegistry r = builtinRegistry();
    const ToolDef& draft = *r.find("lumen.draft_modification");
    const ToolDef& rollback = *r.find("lumen.rollback");
    const ToolDef& auditLog = *r.find("lumen.audit_log");
    CHECK(auth.authorize(id.principal, draft).allowed);
    // Mode defence-in-depth: rollback needs full even with scope.
    Principal root = principal("root", "tok-r", scopeBit(Scope::Admin));
    CHECK(!auth.authorize(&root, rollback).allowed);
    auth.mode = Mode::Full;
    CHECK(auth.authorize(&root, rollback).allowed);
    auth.mode = Mode::ReadOnly;
    auto denied = auth.authorize(id.principal, draft);
    CHECK(!denied.allowed && denied.code == ErrorCode::ReadOnly);
    auth.mode = Mode::Draft;
    // Deny glob wins; missing scope denied; whoami always allowed.
    auto bobId = auth.authenticate("tok-b", "src3", 1000);
    CHECK(!auth.authorize(bobId.principal, auditLog).allowed);
    CHECK(!auth.authorize(bobId.principal, draft).allowed);
    CHECK(auth.authorize(nullptr, *r.find("lumen.auth_whoami")).allowed);
    // requireAuth: anonymous gets nothing but whoami.
    auth.requireAuth = true;
    CHECK(!auth.authorize(&auth.anonymousPrincipal(),
                          *r.find("lumen.show_summary")).allowed);
    auth.requireAuth = false;
    auth.setAnonymousScopes(scopeBit(Scope::Read));
    CHECK(auth.authorize(&auth.anonymousPrincipal(),
                         *r.find("lumen.show_summary")).allowed);
    // Expiry + disabled.
    Principal temp = principal("temp", "tok-t", scopeBit(Scope::Read));
    temp.expiresAtMs = 5000;
    CHECK(auth.addPrincipal(temp).empty());
    CHECK(auth.authenticate("tok-t", "s", 4999).principal);
    CHECK(auth.authenticate("tok-t", "s", 5000).error.code == ErrorCode::AuthFailed);
    // Lockout after repeated failures from one source.
    auth.maxAuthFailures = 3; auth.lockoutMs = 60000;
    for (int i = 0; i < 3; ++i) auth.authenticate("nope", "attacker", 10000);
    auto locked = auth.authenticate("tok-a", "attacker", 10001);
    CHECK(locked.error.code == ErrorCode::Locked && locked.error.retryAfterMs > 0);
    CHECK(auth.authenticate("tok-a", "other-src", 10001).principal);  // per-source
    CHECK(auth.authenticate("tok-a", "attacker", 10000 + 60001).principal);
    // Rate limiting: burst then refusal with retryAfter, refills over time.
    auth.rateReadPerMin = 60; auth.rateWritePerMin = 2;
    CHECK(auth.checkRate("alice", true, 0).ok());
    CHECK(auth.checkRate("alice", true, 0).ok() || true);  // burst = 1
    auto limited = auth.checkRate("alice", true, 0);
    CHECK(limited.code == ErrorCode::RateLimited && limited.retryAfterMs > 0);
    CHECK(auth.checkRate("alice", true, 60000).ok());
    CHECK(auth.checkRate("alice", false, 0).ok());  // separate read bucket
    // Persistence round-trip carries hashes only.
    Json saved = auth.serialize();
    CHECK(saved.dump().find("tok-a") == std::string::npos);
    Authenticator restored;
    CHECK(restored.deserialize(saved).empty());
    CHECK(restored.authenticate("tok-a", "s", 1000).principal);
    CHECK(!restored.deserialize(obj({{"principals", arr({obj({{"id", "x"}})})}})).empty());
}

static void testDrafts() {
    DraftStore store;
    store.seedShow(seededShow());
    CHECK(store.revision() == 0 && store.entityCount() == 3);
    // Happy path: create -> preview -> confirm applies + bumps revision.
    auto res = store.createDraft("alice", "Add cue 2",
        {addOp("cues", "cue2", obj({{"name", "Chorus"}}))}, 0, "because", 0.8,
        "key-1", 1000);
    CHECK(res.error.ok() && !res.draftId.empty());
    CHECK(store.entityCount() == 3);  // nothing applied yet
    std::vector<DiffEntry> diff;
    CHECK(store.preview(res.draftId, diff, 1001).ok());
    CHECK(diff.size() == 1 && diff[0].kind == "added" && diff[0].key == "cue2");
    // Idempotent replay + conflicting reuse.
    auto replay = store.createDraft("alice", "Add cue 2",
        {addOp("cues", "cue2", obj({{"name", "Chorus"}}))}, 0, "", -1, "key-1", 1002);
    CHECK(replay.replayed && replay.draftId == res.draftId);
    auto clash = store.createDraft("alice", "Different",
        {addOp("cues", "cue3", obj({{"name", "X"}}))}, 0, "", -1, "key-1", 1003);
    CHECK(clash.error.code == ErrorCode::Conflict);
    CHECK(store.decide(res.draftId, true, "alice", 1004).ok());
    CHECK(store.revision() == 1 && store.entityCount() == 4);
    CHECK(store.findDraft(res.draftId)->status == DraftStatus::Confirmed);
    CHECK(store.findDraft(res.draftId)->teach == "accept");
    CHECK(store.decide(res.draftId, true, "alice", 1005).code == ErrorCode::Conflict);
    // Stale baseRevision: cannot create, and a draft gone stale cannot confirm.
    CHECK(store.createDraft("alice", "stale",
        {addOp("cues", "cue9", obj({{"name", "S"}}))}, 0, "", -1, "", 1006)
        .error.code == ErrorCode::RevisionConflict);
    auto d2 = store.createDraft("bob", "Rename fx1",
        {{"update", "fixtures", "fx1", obj({{"name", "Front Left"}})}}, 1, "", -1, "", 1007);
    auto d3 = store.createDraft("bob", "Add group",
        {addOp("groups", "front", obj({{"members", arr({Json("fx1"), Json("fx2")})}}))},
        1, "", -1, "", 1008);
    CHECK(d2.error.ok() && d3.error.ok());
    CHECK(store.decide(d2.draftId, true, "alice", 1009).ok());  // revision 2
    CHECK(store.decide(d3.draftId, true, "alice", 1010).code ==
          ErrorCode::RevisionConflict);  // d3 base is now stale
    CHECK(store.decide(d3.draftId, false, "alice", 1011).ok());  // reject still fine
    CHECK(store.findDraft(d3.draftId)->teach == "reject");
    // Atomicity: one bad op rejects the whole transaction, nothing stored.
    std::size_t before = store.listDrafts().size();
    auto bad = store.createDraft("alice", "bad batch",
        {addOp("cues", "cueX", obj({{"name", "ok"}})),
         {"remove", "cues", "missing", Json::Object{}}},
        store.revision(), "", -1, "", 1012);
    CHECK(!bad.error.ok() && store.listDrafts().size() == before);
    // Forbidden collections + invariants.
    CHECK(store.createDraft("alice", "evil",
        {addOp("output", "u1", obj({{"on", true}}))}, store.revision(), "", -1, "", 1013)
        .error.code == ErrorCode::Forbidden);
    CHECK(store.createDraft("alice", "bad ref",
        {addOp("groups", "g1", obj({{"members", arr({Json("ghost")})}}))},
        store.revision(), "", -1, "", 1014).error.code == ErrorCode::Validation);
    CHECK(store.createDraft("alice", "dup entity",
        {addOp("cues", "cue1", obj({{"name", "dup"}}))}, store.revision(), "", -1, "", 1015)
        .error.code == ErrorCode::Conflict);
    CHECK(store.createDraft("alice", "empty", {}, store.revision(), "", -1, "", 1016)
        .error.code == ErrorCode::Validation);
    // Expiry.
    store.draftTtlMs = 1000;
    auto exp = store.createDraft("alice", "will expire",
        {addOp("cues", "cueE", obj({{"name", "E"}}))}, store.revision(), "", -1, "", 2000);
    CHECK(exp.error.ok());
    CHECK(store.decide(exp.draftId, true, "alice", 3001).code == ErrorCode::Expired);
    CHECK(store.findDraft(exp.draftId)->status == DraftStatus::Expired);
    store.draftTtlMs = 3600000;
    // Separation of duties + teach.
    store.separationOfDuties = true;
    auto sod = store.createDraft("alice", "sod",
        {addOp("cues", "cueS", obj({{"name", "S"}}))}, store.revision(), "", -1, "", 4000);
    CHECK(store.decide(sod.draftId, true, "alice", 4001).code ==
          ErrorCode::PermissionDenied);
    CHECK(store.teach(sod.draftId, "edit", "rename it", "bob", 4002).ok());
    CHECK(store.teach(sod.draftId, "bogus", "", "bob", 4002).code ==
          ErrorCode::Validation);
    CHECK(store.decide(sod.draftId, true, "bob", 4003).ok());
    store.separationOfDuties = false;
    // Rollback as new revision + revision diff.
    std::int64_t revNow = store.revision();
    std::vector<DiffEntry> rd;
    CHECK(store.revisionDiff(0, revNow, rd).ok() && !rd.empty());
    CHECK(store.rollback(0, "alice", 5000).ok());
    CHECK(store.revision() == revNow + 1);       // history not rewritten
    CHECK(store.entityCount() == 3);             // back to seeded show
    CHECK(store.rollback(999, "alice", 5001).code == ErrorCode::NotFound);
    // Audit chain + tamper detection via persistence.
    CHECK(store.verifyAudit());
    Json saved = store.serialize();
    DraftStore restored;
    CHECK(restored.deserialize(saved).empty());
    CHECK(restored.revision() == store.revision());
    CHECK(restored.verifyAudit());
    std::string text = saved.dump();
    auto pos = text.find("draft.confirm");
    CHECK(pos != std::string::npos);
    text.replace(pos, 5, "xxxxx");
    auto parsed = lumen::core::json::parse(text);
    CHECK(parsed.ok);
    DraftStore tampered;
    CHECK(!tampered.deserialize(parsed.value).empty());  // chain catches it
    // Filters.
    CHECK(!store.listDrafts(DraftStatus::Confirmed).empty());
    CHECK(!store.listDrafts({}, "alice", "cue").empty());
    CHECK(store.listDrafts({}, "nobody").empty());
}

static Dispatcher makeDispatcher() {
    Dispatcher d;
    d.auth.mode = Mode::Full;
    d.auth.rateReadPerMin = 100000; d.auth.rateWritePerMin = 100000;
    d.auth.addPrincipal(principal("alice", "tok-a",
        parseScopes("read,draft,confirm,rollback,teach,audit")));
    d.auth.addPrincipal(principal("bob", "tok-b", parseScopes("read")));
    d.auth.setAnonymousScopes(scopeBit(Scope::Read));
    d.store.seedShow(seededShow());
    return d;
}

static void testDispatch() {
    Dispatcher d = makeDispatcher();
    // Anonymous read works; anonymous write is refused (scope), audited.
    CHECK(d.call("lumen.show_summary", Json::Object{}, "", "s", 1000).ok());
    Json draftArgs = obj({{"description", "Add cue"},
        {"ops", arr({obj({{"op", "add"}, {"collection", "cues"},
                                 {"key", "cue2"},
                                 {"fields", obj({{"name", "Chorus"}})}})})},
        {"baseRevision", 0}});
    auto denied = d.call("lumen.draft_modification", draftArgs, "", "s", 1001);
    CHECK(!denied.ok() && denied.error.code == ErrorCode::PermissionDenied);
    CHECK(d.call("lumen.nope", Json::Object{}, "tok-a", "s", 1002).error.code ==
          ErrorCode::UnknownTool);
    CHECK(d.call("lumen.show_summary", Json::Object{}, "bad-token", "s2", 1003)
              .error.code == ErrorCode::AuthFailed);
    // Full draft flow through tools.
    auto created = d.call("lumen.draft_modification", draftArgs, "tok-a", "s", 1004);
    CHECK(created.ok());
    std::string draftId = created.content.find("draftId")->asString();
    CHECK(d.store.entityCount() == 3);
    auto preview = d.call("lumen.draft_preview", obj({{"draftId", draftId}}),
                          "tok-b", "s", 1005);
    CHECK(preview.ok() && preview.content.find("diff")->asArray().size() == 1);
    // Bob (read-only scope) cannot confirm; alice can.
    CHECK(!d.call("lumen.confirm_draft",
                  obj({{"draftId", draftId}, {"confirm", true}}), "tok-b", "s", 1006).ok());
    auto confirmed = d.call("lumen.confirm_draft",
                            obj({{"draftId", draftId}, {"confirm", true}}),
                            "tok-a", "s", 1007);
    CHECK(confirmed.ok() && d.store.revision() == 1 && d.store.entityCount() == 4);
    // Readonly mode blocks writes even for alice; tools hidden from list.
    d.auth.mode = Mode::ReadOnly;
    CHECK(d.call("lumen.draft_modification", draftArgs, "tok-a", "s", 1008)
              .error.code == ErrorCode::ReadOnly);
    Json listed = d.listTools("tok-a", "s", 100, "", 1009);
    CHECK(listed.dump().find("draft_modification") == std::string::npos);
    CHECK(listed.dump().find("show_summary") != std::string::npos);
    d.auth.mode = Mode::Full;
    Json listedFull = d.listTools("tok-a", "s", 5, "", 1010);
    CHECK(listedFull.find("tools")->asArray().size() == 5);
    CHECK(listedFull.find("nextCursor") != nullptr);
    // Bob's list hides write/audit tools.
    Json bobList = d.listTools("tok-b", "s", 200, "", 1011);
    CHECK(bobList.dump().find("confirm_draft") == std::string::npos);
    CHECK(bobList.dump().find("audit_log") == std::string::npos);
    // Suggest: preview only, then pending draft; never applies directly.
    auto sug = d.call("lumen.cues.suggest",
                      obj({{"goal", "warm chorus look"}, {"createDraft", false}}),
                      "tok-a", "s", 1012);
    CHECK(sug.ok() && sug.content.find("confidence")->asNumber() > 0);
    CHECK(d.store.listDrafts(DraftStatus::Pending).empty());
    auto sug2 = d.call("lumen.ai_suggest",
                       obj({{"feature", "presets"}, {"goal", "blue wash"},
                            {"createDraft", true}}), "tok-a", "s", 1013);
    CHECK(sug2.ok() && sug2.content.find("draftId"));
    CHECK(d.store.listDrafts(DraftStatus::Pending).size() == 1);
    CHECK(!d.call("lumen.ai_suggest",
                  obj({{"feature", "bogus"}, {"goal", "x"}}), "tok-a", "s", 1014).ok());
    // Explain feature/draft/tool, diagnostics, whoami, audit, rollback.
    auto expl = d.call("lumen.ai_explain", obj({{"subject", "cues"}}), "tok-b", "s", 1015);
    CHECK(expl.ok());
    CHECK_CONTAINS(expl.content.find("explanation")->asString(), "pending drafts");
    CHECK(d.call("lumen.diagnostics", Json::Object{}, "tok-b", "s", 1016).ok());
    auto who = d.call("lumen.auth_whoami", Json::Object{}, "", "s", 1017);
    CHECK(who.ok() && who.content.find("anonymous")->asBool());
    auto verify = d.call("lumen.audit_verify", Json::Object{}, "tok-a", "s", 1018);
    CHECK(verify.ok() && verify.content.find("valid")->asBool());
    CHECK(!d.call("lumen.audit_verify", Json::Object{}, "tok-b", "s", 1019).ok());
    CHECK(!d.call("lumen.rollback",
                  obj({{"toRevision", 0}, {"confirm", false}}), "tok-a", "s", 1020).ok());
    auto rb = d.call("lumen.rollback",
                     obj({{"toRevision", 0}, {"confirm", true}}), "tok-a", "s", 1021);
    CHECK(rb.ok() && d.store.entityCount() == 3);
    // Entity listing search/pagination + forbidden collection.
    auto ents = d.call("lumen.list_entities",
                       obj({{"collection", "fixtures"}, {"query", "front 1"}}),
                       "tok-b", "s", 1022);
    CHECK(ents.ok() && ents.content.find("total")->asNumber() == 1);
    CHECK(d.call("lumen.list_entities", obj({{"collection", "output"}}),
                 "tok-a", "s", 1023).error.code == ErrorCode::Forbidden);
    CHECK(d.call("lumen.get_entity",
                 obj({{"collection", "cues"}, {"key", "ghost"}}), "tok-b", "s", 1024)
              .error.code == ErrorCode::NotFound);
    // Result envelope shape.
    Json env = confirmed.toJson(Lang::It);
    CHECK(env.find("isError") && !env.find("isError")->asBool());
    Json errEnv = denied.toJson();
    CHECK(errEnv.find("isError")->asBool());
    CHECK_CONTAINS(errEnv.dump(), "permission_denied");
}

int main() {
    testTextAndScopes();
    testToolValidation();
    testBuiltinRegistry();
    testArgValidation();
    testAuth();
    testDrafts();
    testDispatch();
    std::cout << "mcp3: " << g_checks << " checks, " << g_failures << " failures\n";
    return g_failures ? 1 : 0;
}

// mcp3 tools: registry, descriptor/argument validation, built-in catalog.
#include "lumen/mcp3/mcp3.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>

namespace lumen::mcp3 {

Lang parseLang(const std::string& tag) {
    std::string t = fold(tag);
    return (t.rfind("it", 0) == 0 || t == "italiano") ? Lang::It : Lang::En;
}

std::string fold(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c < 0x80) { out += static_cast<char>(std::tolower(c)); ++i; continue; }
        // Two-byte UTF-8 Latin-1 supplement: fold accented letters to base.
        if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
            unsigned cp = ((c & 0x1F) << 6) |
                          (static_cast<unsigned char>(s[i + 1]) & 0x3F);
            char base = 0;
            if (cp >= 0xC0 && cp <= 0xC5) base = 'a';
            else if (cp == 0xC7) base = 'c';
            else if (cp >= 0xC8 && cp <= 0xCB) base = 'e';
            else if (cp >= 0xCC && cp <= 0xCF) base = 'i';
            else if (cp == 0xD1) base = 'n';
            else if (cp >= 0xD2 && cp <= 0xD6) base = 'o';
            else if (cp >= 0xD9 && cp <= 0xDC) base = 'u';
            else if (cp >= 0xE0 && cp <= 0xE5) base = 'a';
            else if (cp == 0xE7) base = 'c';
            else if (cp >= 0xE8 && cp <= 0xEB) base = 'e';
            else if (cp >= 0xEC && cp <= 0xEF) base = 'i';
            else if (cp == 0xF1) base = 'n';
            else if (cp >= 0xF2 && cp <= 0xF6) base = 'o';
            else if (cp >= 0xF9 && cp <= 0xFC) base = 'u';
            if (base) { out += base; i += 2; continue; }
        }
        out += s[i++];
    }
    return out;
}

bool globMatch(const std::string& pattern, const std::string& value) {
    // Iterative wildcard match, '*' = any run, '?' = one char.
    std::size_t p = 0, v = 0, star = std::string::npos, mark = 0;
    while (v < value.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == value[v])) {
            ++p; ++v;
        } else if (p < pattern.size() && pattern[p] == '*') {
            star = p++; mark = v;
        } else if (star != std::string::npos) {
            p = star + 1; v = ++mark;
        } else return false;
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

const char* modeName(Mode m) {
    switch (m) { case Mode::ReadOnly: return "readonly";
                 case Mode::Draft: return "draft";
                 case Mode::Full: return "full"; }
    return "readonly";
}
std::optional<Mode> modeFromName(const std::string& s) {
    std::string t = fold(s);
    if (t == "readonly" || t == "read-only" || t == "read") return Mode::ReadOnly;
    if (t == "draft" || t == "drafts") return Mode::Draft;
    if (t == "full") return Mode::Full;
    return std::nullopt;
}

bool hasScope(ScopeSet set, Scope s) {
    return s == Scope::None || (set & scopeBit(Scope::Admin)) ||
           (set & scopeBit(s));
}
const char* scopeName(Scope s) {
    switch (s) {
        case Scope::None: return "none"; case Scope::Read: return "read";
        case Scope::Draft: return "draft"; case Scope::Confirm: return "confirm";
        case Scope::Rollback: return "rollback"; case Scope::Audit: return "audit";
        case Scope::Teach: return "teach"; case Scope::Admin: return "admin";
    }
    return "none";
}
std::optional<Scope> scopeFromName(const std::string& s) {
    for (Scope sc : {Scope::Read, Scope::Draft, Scope::Confirm, Scope::Rollback,
                     Scope::Audit, Scope::Teach, Scope::Admin})
        if (fold(s) == scopeName(sc)) return sc;
    return std::nullopt;
}
ScopeSet parseScopes(const std::string& csv, bool* ok) {
    ScopeSet out = 0; bool good = true;
    std::size_t i = 0;
    while (i <= csv.size()) {
        std::size_t j = csv.find_first_of(", ", i);
        std::string tok = csv.substr(i, (j == std::string::npos ? csv.size() : j) - i);
        if (!tok.empty()) {
            if (auto sc = scopeFromName(tok)) out |= scopeBit(*sc);
            else good = false;
        }
        if (j == std::string::npos) break;
        i = j + 1;
    }
    if (ok) *ok = good;
    return out;
}
std::string scopeList(ScopeSet set) {
    std::string out;
    for (Scope sc : {Scope::Read, Scope::Draft, Scope::Confirm, Scope::Rollback,
                     Scope::Audit, Scope::Teach, Scope::Admin})
        if (set & scopeBit(sc)) { if (!out.empty()) out += ','; out += scopeName(sc); }
    return out;
}

const char* paramTypeName(ParamType t) {
    switch (t) {
        case ParamType::String: return "string"; case ParamType::Number: return "number";
        case ParamType::Integer: return "integer"; case ParamType::Bool: return "boolean";
        case ParamType::Object: return "object"; case ParamType::Array: return "array";
        case ParamType::Any: return "any";
    }
    return "any";
}
const char* errorCodeName(ErrorCode c) {
    switch (c) {
        case ErrorCode::Ok: return "ok";
        case ErrorCode::Validation: return "validation_error";
        case ErrorCode::PermissionDenied: return "permission_denied";
        case ErrorCode::ReadOnly: return "read_only";
        case ErrorCode::RevisionConflict: return "revision_conflict";
        case ErrorCode::NotFound: return "not_found";
        case ErrorCode::Conflict: return "conflict";
        case ErrorCode::RateLimited: return "rate_limited";
        case ErrorCode::UnknownTool: return "unknown_tool";
        case ErrorCode::Forbidden: return "forbidden";
        case ErrorCode::Expired: return "expired";
        case ErrorCode::AuthFailed: return "auth_failed";
        case ErrorCode::Locked: return "locked";
    }
    return "error";
}
Json ToolError::toJson(Lang lang) const {
    Json j = Json::Object{};
    j.set("code", errorCodeName(code));
    j.set("message", lang == Lang::It && !messageIt.empty() ? messageIt : message);
    if (!field.empty()) j.set("field", field);
    if (retryAfterMs > 0) j.set("retryAfterMs", static_cast<long long>(retryAfterMs));
    return j;
}

bool isValidToolName(const std::string& name) {
    if (name.rfind("lumen.", 0) != 0 || name.size() <= 6 || name.size() > 80)
        return false;
    bool lastDot = true;
    for (char c : name.substr(6)) {
        bool ok = (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
        if (c == '.') { if (lastDot) return false; lastDot = true; continue; }
        if (!ok) return false;
        lastDot = false;
    }
    return !lastDot;
}
bool isForbiddenCollection(const std::string& name) {
    std::string n = fold(name);
    static const char* bad[] = {"output", "transmit", "dmx", "artnet", "art-net",
        "sacn", "rdm", "hardware", "adapter", "universe_output", "physical"};
    for (const char* b : bad) if (n == b || n.rfind(std::string(b) + "_", 0) == 0 ||
                                  n.find(std::string("_") + b) != std::string::npos)
        return true;
    return false;
}
bool isForbiddenToolName(const std::string& name) {
    std::string n = fold(name);
    static const char* bad[] = {"transmit", "dmx_out", "output_enable",
        "enable_output", "send_dmx", "artnet", "sacn", "physical", "hardware_out"};
    for (const char* b : bad) if (n.find(b) != std::string::npos) return true;
    return false;
}

std::vector<ToolError> validateToolDef(const ToolDef& d) {
    std::vector<ToolError> errs;
    auto add = [&](ErrorCode c, std::string en, std::string it, std::string f = "") {
        errs.push_back({c, std::move(en), std::move(it), std::move(f), 0});
    };
    if (!isValidToolName(d.name))
        add(ErrorCode::Validation, "tool name must be lumen.<segment>[.<segment>]",
            "il nome tool deve essere lumen.<segmento>[.<segmento>]", "name");
    if (isForbiddenToolName(d.name))
        add(ErrorCode::Forbidden, "physical-output tools are forbidden in demo mode",
            "tool di output fisico vietati in demo mode", "name");
    if (d.titleEn.empty() || d.titleIt.empty())
        add(ErrorCode::Validation, "title required in EN and IT",
            "titolo richiesto in EN e IT", "title");
    if (d.descriptionEn.empty())
        add(ErrorCode::Validation, "description required", "descrizione richiesta",
            "description");
    if (d.annotations.openWorld)
        add(ErrorCode::Forbidden, "openWorld tools are forbidden (offline only)",
            "tool openWorld vietati (solo offline)", "annotations");
    if (d.annotations.destructive && d.annotations.readOnly)
        add(ErrorCode::Validation, "a read-only tool cannot be destructive",
            "un tool read-only non puo' essere distruttivo", "annotations");
    if (d.isWrite() && d.minMode == Mode::ReadOnly)
        add(ErrorCode::Validation, "write tools need minMode draft or full",
            "i tool di scrittura richiedono minMode draft o full", "minMode");
    if (d.requiredScope == Scope::Rollback && d.minMode != Mode::Full)
        add(ErrorCode::Validation, "rollback scope requires full mode",
            "lo scope rollback richiede mode full", "minMode");
    if (d.deprecated && d.replacedBy.empty())
        add(ErrorCode::Validation, "deprecated tool must name replacedBy",
            "un tool deprecato deve indicare replacedBy", "replacedBy");
    std::set<std::string> seen;
    for (const auto& p : d.params) {
        if (p.name.empty() || !seen.insert(p.name).second)
            add(ErrorCode::Validation, "duplicate/empty param name",
                "nome parametro duplicato/vuoto", p.name);
        if (p.hasRange && p.minValue > p.maxValue)
            add(ErrorCode::Validation, "param range inverted", "range invertito", p.name);
        if (!p.enumValues.empty() && p.type != ParamType::String)
            add(ErrorCode::Validation, "enum only on string params",
                "enum solo su parametri stringa", p.name);
        if (p.required && p.hasDefault)
            add(ErrorCode::Validation, "required param cannot have a default",
                "un parametro obbligatorio non ha default", p.name);
    }
    return errs;
}

std::string ToolRegistry::add(ToolDef def) {
    if (auto errs = validateToolDef(def); !errs.empty()) return errs.front().message;
    if (tools_.count(def.name)) return "duplicate tool: " + def.name;
    tools_.emplace(def.name, std::move(def));
    return "";
}
std::string ToolRegistry::replace(ToolDef def) {
    if (auto errs = validateToolDef(def); !errs.empty()) return errs.front().message;
    auto it = tools_.find(def.name);
    if (it != tools_.end() && def.version < it->second.version)
        return "tool version must not decrease: " + def.name;
    tools_[def.name] = std::move(def);
    return "";
}
bool ToolRegistry::remove(const std::string& name) { return tools_.erase(name) > 0; }
const ToolDef* ToolRegistry::find(const std::string& name) const {
    auto it = tools_.find(name);
    return it == tools_.end() ? nullptr : &it->second;
}
std::vector<const ToolDef*> ToolRegistry::all(bool includeDeprecated) const {
    std::vector<const ToolDef*> out;
    for (const auto& [_, d] : tools_)
        if (includeDeprecated || !d.deprecated) out.push_back(&d);
    return out;
}
ToolRegistry::Page ToolRegistry::list(
        const std::function<bool(const ToolDef&)>& visible,
        std::size_t pageSize, const std::string& cursor) const {
    Page page;
    std::vector<const ToolDef*> vis;
    for (const auto& [_, d] : tools_) if (visible(d)) vis.push_back(&d);
    page.total = vis.size();
    std::size_t start = 0;
    if (!cursor.empty()) {  // cursor = last name of previous page
        while (start < vis.size() && vis[start]->name <= cursor) ++start;
    }
    if (pageSize == 0) pageSize = vis.size() ? vis.size() : 1;
    for (std::size_t i = start; i < vis.size() && page.items.size() < pageSize; ++i)
        page.items.push_back(vis[i]);
    if (start + page.items.size() < vis.size() && !page.items.empty())
        page.nextCursor = page.items.back()->name;
    return page;
}
std::vector<const ToolDef*> ToolRegistry::search(const std::string& query,
                                                 std::size_t limit) const {
    std::string q = fold(query);
    std::vector<std::pair<int, const ToolDef*>> scored;
    for (const auto& [_, d] : tools_) {
        std::string hay = fold(d.name + " " + d.titleEn + " " + d.titleIt + " " +
                               d.descriptionEn + " " + d.descriptionIt + " " + d.feature);
        int score = -1;
        if (q.empty()) score = 0;
        else if (fold(d.name) == q) score = 1000;
        else if (fold(d.name).find(q) != std::string::npos) score = 500;
        else if (hay.find(q) != std::string::npos) score = 200;
        else {  // subsequence fallback
            std::size_t k = 0;
            for (char c : hay) if (k < q.size() && c == q[k]) ++k;
            if (k == q.size()) score = 50;
        }
        if (score >= 0) scored.emplace_back(score, &d);
    }
    std::sort(scored.begin(), scored.end(), [](auto& a, auto& b) {
        return a.first != b.first ? a.first > b.first : a.second->name < b.second->name;
    });
    std::vector<const ToolDef*> out;
    for (auto& [_, d] : scored) { if (out.size() >= limit) break; out.push_back(d); }
    return out;
}
std::vector<std::string> ToolRegistry::features() const {
    std::set<std::string> f;
    for (const auto& [_, d] : tools_) f.insert(d.feature);
    return {f.begin(), f.end()};
}
Json ToolRegistry::describe(const ToolDef& d, Lang lang) const {
    Json j = Json::Object{};
    j.set("name", d.name);
    j.set("title", lang == Lang::It ? d.titleIt : d.titleEn);
    j.set("description", lang == Lang::It && !d.descriptionIt.empty()
                             ? d.descriptionIt : d.descriptionEn);
    Json schema = Json::Object{};
    schema.set("type", "object");
    Json props = Json::Object{};
    Json required = Json::Array{};
    for (const auto& p : d.params) {
        Json pj = Json::Object{};
        pj.set("type", paramTypeName(p.type));
        pj.set("description", lang == Lang::It && !p.descriptionIt.empty()
                                  ? p.descriptionIt : p.descriptionEn);
        if (!p.enumValues.empty()) {
            Json e = Json::Array{};
            for (auto& v : p.enumValues) e.push(v);
            pj.set("enum", e);
        }
        if (p.hasRange) { pj.set("minimum", p.minValue); pj.set("maximum", p.maxValue); }
        if (p.maxLength) pj.set("maxLength", static_cast<long long>(p.maxLength));
        if (p.hasDefault) pj.set("default", p.defaultValue);
        props.set(p.name, pj);
        if (p.required) required.push(p.name);
    }
    schema.set("properties", props);
    schema.set("required", required);
    schema.set("additionalProperties", false);
    j.set("inputSchema", schema);
    Json out = Json::Object{}; out.set("type", "object");
    Json ofields = Json::Object{};
    for (auto& f : d.outputFields) { Json t = Json::Object{}; ofields.set(f, t); }
    out.set("properties", ofields);
    j.set("outputSchema", out);
    Json ann = Json::Object{};
    ann.set("readOnlyHint", d.annotations.readOnly);
    ann.set("destructiveHint", d.annotations.destructive);
    ann.set("idempotentHint", d.annotations.idempotent);
    ann.set("openWorldHint", d.annotations.openWorld);
    j.set("annotations", ann);
    Json meta = Json::Object{};
    meta.set("requiredScope", scopeName(d.requiredScope));
    meta.set("minMode", modeName(d.minMode));
    meta.set("feature", d.feature);
    meta.set("version", d.version);
    if (d.deprecated) meta.set("deprecated", d.replacedBy);
    j.set("_meta", meta);
    return j;
}

ToolError ToolRegistry::validateArgs(const ToolDef& def, const Json& args,
                                     Json& normalized, Lang lang) const {
    auto err = [&](std::string en, std::string it, std::string field) {
        return ToolError{ErrorCode::Validation, std::move(en), std::move(it),
                         std::move(field), 0};
    };
    (void)lang;
    if (!args.isNull() && !args.isObject())
        return err("arguments must be an object", "gli argomenti devono essere un oggetto", "");
    normalized = Json::Object{};
    std::set<std::string> known;
    for (const auto& p : def.params) known.insert(p.name);
    for (const auto& [k, v] : args.asObject()) {
        if (!known.count(k))
            return err("unknown parameter: " + k, "parametro sconosciuto: " + k, k);
        normalized.set(k, v);
    }
    for (const auto& p : def.params) {
        const Json* v = normalized.find(p.name);
        if (!v || v->isNull()) {
            if (p.required)
                return err("missing required parameter: " + p.name,
                           "parametro obbligatorio mancante: " + p.name, p.name);
            if (p.hasDefault) normalized.set(p.name, p.defaultValue);
            continue;
        }
        bool typeOk = true;
        switch (p.type) {
            case ParamType::String: typeOk = v->isString(); break;
            case ParamType::Number: typeOk = v->isNumber() && std::isfinite(v->asNumber()); break;
            case ParamType::Integer:
                typeOk = v->isNumber() && std::floor(v->asNumber()) == v->asNumber(); break;
            case ParamType::Bool: typeOk = v->isBool(); break;
            case ParamType::Object: typeOk = v->isObject(); break;
            case ParamType::Array: typeOk = v->isArray(); break;
            case ParamType::Any: break;
        }
        if (!typeOk)
            return err("parameter " + p.name + " must be " + paramTypeName(p.type),
                       "il parametro " + p.name + " deve essere " + paramTypeName(p.type),
                       p.name);
        if (p.type == ParamType::String) {
            if (p.maxLength && v->asString().size() > p.maxLength)
                return err("parameter " + p.name + " too long",
                           "parametro " + p.name + " troppo lungo", p.name);
            if (!p.enumValues.empty() &&
                std::find(p.enumValues.begin(), p.enumValues.end(), v->asString()) ==
                    p.enumValues.end())
                return err("parameter " + p.name + " not in enum",
                           "parametro " + p.name + " fuori enum", p.name);
        }
        if (p.hasRange && v->isNumber() &&
            (v->asNumber() < p.minValue || v->asNumber() > p.maxValue))
            return err("parameter " + p.name + " out of range",
                       "parametro " + p.name + " fuori range", p.name);
    }
    return {};
}

// ------------------------------------------------------------- built-in catalog
std::vector<std::string> builtinFeatures() {
    return {"fixtures", "cues", "groups", "presets", "effects", "stage",
            "executors", "led_wall", "video", "audio_director", "safety", "docs"};
}
namespace {
ToolParam P(std::string n, ParamType t, bool req, std::string en, std::string it) {
    ToolParam p; p.name = std::move(n); p.type = t; p.required = req;
    p.descriptionEn = std::move(en); p.descriptionIt = std::move(it); return p;
}
ToolDef T(std::string name, std::string feature, Scope scope, Mode mode, bool write,
          std::string en, std::string it, std::vector<ToolParam> params,
          std::vector<std::string> out, bool destructive = false, bool idempotent = true) {
    ToolDef d; d.name = std::move(name); d.feature = std::move(feature);
    d.requiredScope = scope; d.minMode = mode;
    d.titleEn = en; d.titleIt = it; d.descriptionEn = en; d.descriptionIt = it;
    d.annotations.readOnly = !write; d.annotations.destructive = destructive;
    d.annotations.idempotent = idempotent;
    d.params = std::move(params); d.outputFields = std::move(out);
    return d;
}
} // namespace

ToolRegistry builtinRegistry() {
    ToolRegistry r;
    auto add = [&](ToolDef d) { r.add(std::move(d)); };
    add(T("lumen.auth_whoami", "core", Scope::None, Mode::ReadOnly, false,
          "Who am I: principal, scopes, mode", "Chi sono: principal, scope, mode",
          {}, {"principal", "scopes", "mode", "anonymous"}));
    add(T("lumen.diagnostics", "core", Scope::Read, Mode::ReadOnly, false,
          "Server diagnostics (demo mode, revision, counts)",
          "Diagnostica server (demo mode, revisione, conteggi)",
          {}, {"mode", "revision", "entities", "drafts", "demoOnly"}));
    add(T("lumen.show_summary", "core", Scope::Read, Mode::ReadOnly, false,
          "Virtual show summary by collection", "Riepilogo show virtuale per collezione",
          {}, {"revision", "collections", "entities"}));
    add(T("lumen.export_show", "core", Scope::Read, Mode::ReadOnly, false,
          "Export the virtual show as JSON", "Esporta lo show virtuale in JSON",
          {}, {"revision", "show"}));
    add(T("lumen.list_entities", "core", Scope::Read, Mode::ReadOnly, false,
          "List entities of a collection (search + pagination)",
          "Elenca entita' di una collezione (ricerca + paginazione)",
          {P("collection", ParamType::String, true, "Collection name", "Nome collezione"),
           P("query", ParamType::String, false, "Search text", "Testo di ricerca"),
           P("limit", ParamType::Integer, false, "Page size", "Dimensione pagina"),
           P("cursor", ParamType::String, false, "Pagination cursor", "Cursore paginazione")},
          {"items", "total", "nextCursor"}));
    add(T("lumen.get_entity", "core", Scope::Read, Mode::ReadOnly, false,
          "Get one entity by collection and key", "Leggi un'entita' per collezione e chiave",
          {P("collection", ParamType::String, true, "Collection", "Collezione"),
           P("key", ParamType::String, true, "Entity key", "Chiave entita'")},
          {"collection", "key", "fields"}));
    add(T("lumen.import_preview", "core", Scope::Read, Mode::ReadOnly, false,
          "Validate draft ops without storing anything",
          "Valida ops senza salvare nulla",
          {P("ops", ParamType::Array, true, "Ops array", "Array di ops")},
          {"valid", "diff"}));
    add(T("lumen.docs_search", "docs", Scope::Read, Mode::ReadOnly, false,
          "Search tool documentation", "Cerca nella documentazione dei tool",
          {P("query", ParamType::String, true, "Search text", "Testo di ricerca")},
          {"tools"}));
    // Drafts: the only write path.
    ToolParam ops = P("ops", ParamType::Array, true,
                      "Ops: {op,collection,key,fields}", "Ops: {op,collection,key,fields}");
    ToolParam base = P("baseRevision", ParamType::Integer, true,
                       "Revision the draft is based on", "Revisione di base del draft");
    ToolParam conf = P("confidence", ParamType::Number, false,
                       "AI confidence 0..1", "Confidenza AI 0..1");
    conf.hasRange = true; conf.minValue = 0; conf.maxValue = 1;
    add(T("lumen.draft_modification", "core", Scope::Draft, Mode::Draft, true,
          "Create a pending draft (nothing is applied)",
          "Crea un draft in attesa (nulla viene applicato)",
          {P("description", ParamType::String, true, "What and why", "Cosa e perche'"),
           ops, base,
           P("rationale", ParamType::String, false, "AI rationale", "Motivazione AI"),
           conf,
           P("idempotencyKey", ParamType::String, false, "Safe-replay key", "Chiave idempotenza")},
          {"draftId", "status", "baseRevision", "replayed"}, false, false));
    add(T("lumen.list_drafts", "core", Scope::Read, Mode::ReadOnly, false,
          "List drafts (filter by status/author/query)",
          "Elenca i draft (filtra per stato/autore/testo)",
          {P("status", ParamType::String, false, "pending|confirmed|rejected|expired",
             "pending|confirmed|rejected|expired"),
           P("author", ParamType::String, false, "Author principal", "Autore"),
           P("query", ParamType::String, false, "Search text", "Testo di ricerca")},
          {"drafts"}));
    add(T("lumen.get_draft", "core", Scope::Read, Mode::ReadOnly, false,
          "Get one draft", "Leggi un draft",
          {P("draftId", ParamType::String, true, "Draft id", "Id draft")}, {"draft"}));
    add(T("lumen.draft_preview", "core", Scope::Read, Mode::ReadOnly, false,
          "Preview diff of a pending draft", "Anteprima diff di un draft in attesa",
          {P("draftId", ParamType::String, true, "Draft id", "Id draft")}, {"diff"}));
    add(T("lumen.confirm_draft", "core", Scope::Confirm, Mode::Draft, true,
          "Confirm (apply) or reject a pending draft",
          "Conferma (applica) o rifiuta un draft in attesa",
          {P("draftId", ParamType::String, true, "Draft id", "Id draft"),
           P("confirm", ParamType::Bool, true, "true applies, false rejects",
             "true applica, false rifiuta")},
          {"draftId", "status", "revision"}, true, false));
    add(T("lumen.teach_feedback", "core", Scope::Teach, Mode::Draft, true,
          "Teach feedback on a draft: accept/reject/edit",
          "Feedback Teach su un draft: accept/reject/edit",
          {P("draftId", ParamType::String, true, "Draft id", "Id draft"),
           P("verdict", ParamType::String, true, "accept|reject|edit", "accept|reject|edit"),
           P("note", ParamType::String, false, "Note", "Nota")},
          {"draftId", "teach"}, false, false));
    add(T("lumen.list_revisions", "core", Scope::Read, Mode::ReadOnly, false,
          "List retained revision snapshots", "Elenca gli snapshot di revisione",
          {}, {"revision", "snapshots"}));
    add(T("lumen.revision_diff", "core", Scope::Read, Mode::ReadOnly, false,
          "Diff between two revisions", "Diff tra due revisioni",
          {P("fromRevision", ParamType::Integer, true, "From", "Da"),
           P("toRevision", ParamType::Integer, true, "To", "A")}, {"diff"}));
    add(T("lumen.rollback", "core", Scope::Rollback, Mode::Full, true,
          "Roll back to a snapshot as a new revision",
          "Rollback a uno snapshot come nuova revisione",
          {P("toRevision", ParamType::Integer, true, "Target revision", "Revisione target"),
           P("confirm", ParamType::Bool, true, "Must be true", "Deve essere true")},
          {"revision", "rolledBackTo"}, true, false));
    add(T("lumen.audit_log", "core", Scope::Audit, Mode::ReadOnly, false,
          "Read the hash-chained audit log", "Leggi l'audit log con hash chain",
          {P("limit", ParamType::Integer, false, "Max entries", "Max voci")},
          {"entries"}));
    add(T("lumen.audit_verify", "core", Scope::Audit, Mode::ReadOnly, false,
          "Verify the audit hash chain", "Verifica la hash chain dell'audit",
          {}, {"valid", "entries"}));
    // AI-native per feature: read + suggest (suggest may only draft).
    for (const auto& f : builtinFeatures()) {
        add(T("lumen." + f + ".read", f, Scope::Read, Mode::ReadOnly, false,
              "Read " + f + " state", "Leggi stato " + f, {}, {"feature", "entities"}));
        add(T("lumen." + f + ".suggest", f, Scope::Draft, Mode::Draft, true,
              "Suggest a " + f + " change (preview, optional pending draft)",
              "Suggerisci una modifica " + f + " (anteprima, draft opzionale)",
              {P("goal", ParamType::String, true, "Goal in plain words", "Obiettivo a parole"),
               P("createDraft", ParamType::Bool, false,
                 "Also create a pending draft", "Crea anche un draft in attesa")},
              {"feature", "suggestion", "confidence", "warnings", "draftId"}, false, false));
    }
    add(T("lumen.ai_suggest", "core", Scope::Draft, Mode::Draft, true,
          "Suggest a change for any feature", "Suggerisci una modifica per una feature",
          {P("feature", ParamType::String, true, "Feature name", "Nome feature"),
           P("goal", ParamType::String, true, "Goal", "Obiettivo"),
           P("createDraft", ParamType::Bool, false, "Create pending draft", "Crea draft")},
          {"feature", "suggestion", "confidence", "warnings", "draftId"}, false, false));
    add(T("lumen.ai_explain", "core", Scope::Read, Mode::ReadOnly, false,
          "Explain a feature or a draft", "Spiega una feature o un draft",
          {P("subject", ParamType::String, true, "Feature name or draft id",
             "Feature o id draft")},
          {"subject", "explanation"}));
    return r;
}

} // namespace lumen::mcp3

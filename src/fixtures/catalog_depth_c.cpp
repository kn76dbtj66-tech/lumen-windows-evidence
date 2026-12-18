// Stateful C API over CatalogWorkspace (S05.01). See header.
#include "lumen/fixtures/catalog_depth_c.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

#include "lumen/fixtures/catalog_depth.hpp"
#include "lumen/fixtures/json.hpp"
#include "lumen/fixtures/ofl.hpp"

using namespace lumen::fixtures;
namespace fs = std::filesystem;

struct LumenCatalog {
    CatalogWorkspace ws{std::vector<FixtureDefinition>{}};
    std::string lastError;
    CatalogPage page;
    bool havePage = false;
    // Finder candidates resolved to values at run time: storing
    // FinderResult would dangle fixture pointers into library_
    // after any mutation reallocates it.
    struct FinderCand {
        std::string id, modeName, classification, explanationsText;
        double score = 0, confidence = 0;
    };
    std::string finderOverall, finderSummary;
    std::vector<FinderCand> finderCandidates;
    bool haveFinder = false;
    CatalogIntent intent;
    bool haveIntent = false;
    BatchResult batch;
    bool haveBatch = false;
    CatalogImportResult importResult;
    bool haveImport = false;
    std::string reportText;
    std::string exportText;
    int undoDepth = 0; // set by bridge via state only; core codec is truth
};

namespace {
std::string str(const char* s) { return s ? s : ""; }
bool ok(LumenCatalog* h, bool value, const std::string& err) {
    if (!h) return false;
    h->lastError = value ? "" : (err.empty() ? "catalog intent refused" : err);
    return value;
}
std::vector<std::string> splitCsv(const std::string& s) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (start <= s.size()) {
        const std::size_t at = s.find(',', start);
        std::string part = s.substr(
            start, at == std::string::npos ? std::string::npos : at - start);
        const std::size_t b = part.find_first_not_of(" \t");
        const std::size_t e = part.find_last_not_of(" \t");
        part = b == std::string::npos ? "" : part.substr(b, e - b + 1);
        if (!part.empty()) out.push_back(part);
        if (at == std::string::npos) break;
        start = at + 1;
    }
    return out;
}
json::Value entryJson(const CatalogEntry& e) {
    json::Value v(json::Value::Object{});
    v.set("id", e.id);
    v.set("manufacturer", e.manufacturer);
    v.set("model", e.model);
    json::Value cats(json::Value::Array{});
    for (const auto& c : e.categories) cats.push(c);
    v.set("categories", cats);
    std::string catsText;
    for (std::size_t i = 0; i < e.categories.size(); ++i) {
        if (i) catsText += "/";
        catsText += e.categories[i];
    }
    v.set("categoriesText", catsText);
    v.set("modeCount", e.modeCount);
    v.set("minFootprint", e.minFootprint);
    v.set("maxFootprint", e.maxFootprint);
    v.set("lumens", e.lumens ? json::Value(*e.lumens) : json::Value(nullptr));
    v.set("powerW", e.powerW ? json::Value(*e.powerW) : json::Value(nullptr));
    v.set("weightKg", e.weightKg ? json::Value(*e.weightKg) : json::Value(nullptr));
    json::Value attrs(json::Value::Array{});
    for (const auto& a : e.attributes) attrs.push(a);
    v.set("attributes", attrs);
    v.set("favorite", e.favorite);
    v.set("locked", e.locked);
    v.set("userFixture", e.userFixture);
    json::Value tags(json::Value::Array{});
    std::string tagsText;
    for (std::size_t i = 0; i < e.tags.size(); ++i) {
        tags.push(e.tags[i]);
        if (i) tagsText += ",";
        tagsText += e.tags[i];
    }
    v.set("tags", tags);
    v.set("tagsText", tagsText);
    v.set("note", e.note);
    v.set("usage", e.usage);
    v.set("teachAccepted", e.teachAccepted);
    v.set("teachRejected", e.teachRejected);
    v.set("teachEdited", e.teachEdited);
    v.set("score", e.score);
    return v;
}
int writeBuf(const std::string& text, char* buf, int bufSize) {
    if (!buf || bufSize <= 0) return 0;
    if (static_cast<int>(text.size()) + 1 > bufSize) return 0;
    std::memcpy(buf, text.c_str(), text.size() + 1);
    return 1;
}
std::string readFile(const fs::path& path) {
    std::ifstream in(path);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}
} // namespace

extern "C" {

LumenCatalog* lumen_catalog_create(const char* catalog_dir) {
    auto* h = new LumenCatalog();
    const std::string dir = str(catalog_dir);
    if (dir.empty()) {
        h->lastError = "catalog directory not given";
        return h;
    }
    const auto indexParsed = json::parse(readFile(fs::path(dir) / "index.json"));
    if (!indexParsed.ok()) {
        h->lastError = "catalog index.json unreadable in " + dir;
        return h;
    }
    const json::Value* entries = indexParsed.value->find("fixtures");
    if (!entries || !entries->isArray()) {
        h->lastError = "catalog index has no fixtures array";
        return h;
    }
    std::vector<FixtureDefinition> library;
    int errors = 0;
    for (const auto& entry : entries->asArray()) {
        const json::Value* path = entry.find("path");
        if (!path) { ++errors; continue; }
        auto parsed = parseOflJson(readFile(fs::path(dir) / path->asString()));
        if (!parsed.ok()) { ++errors; continue; }
        library.push_back(std::move(*parsed.fixture));
    }
    h->ws = CatalogWorkspace(std::move(library));
    if (errors > 0)
        h->lastError = "catalog load: " + std::to_string(errors) +
                       " fixture files failed to parse";
    // Default view: first registry page, so the panel is never blank.
    CatalogQuery q;
    q.sort = CatalogSort::RegistryOrder;
    q.browser.pageSize = 24;
    h->page = h->ws.search(q);
    h->havePage = true;
    h->reportText = h->ws.report(0);
    h->exportText = h->ws.exportOverlay();
    return h;
}
void lumen_catalog_destroy(LumenCatalog* h) { delete h; }
const char* lumen_catalog_last_error(LumenCatalog* h) {
    return h ? h->lastError.c_str() : "null catalog handle";
}

int lumen_catalog_search(LumenCatalog* h, const char* text,
                         const char* category, const char* manufacturer,
                         const char* attribute, int max_channels,
                         double min_lumens, int sort, int favorites_only,
                         int locked_only, const char* tag, int page) {
    if (!h) return 0;
    CatalogQuery q;
    q.browser.text = str(text);
    if (!str(category).empty()) q.browser.categories = {str(category)};
    if (!str(manufacturer).empty()) q.browser.manufacturers = {str(manufacturer)};
    if (!str(attribute).empty()) q.browser.attributes = {str(attribute)};
    if (max_channels > 0) q.browser.maxChannels = max_channels;
    if (min_lumens > 0) q.browser.minLumens = min_lumens;
    q.browser.page = page;
    q.browser.pageSize = 24;
    q.sort = static_cast<CatalogSort>(std::clamp(sort, 0, 8));
    q.favoritesOnly = favorites_only != 0;
    q.lockedOnly = locked_only != 0;
    q.tag = str(tag);
    h->page = h->ws.search(q);
    h->havePage = true;
    h->lastError = "";
    return 1;
}
int lumen_catalog_finder(LumenCatalog* h, int channel_count,
                         const char* functions_csv, const char* category,
                         int pixel_count) {
    if (!h) return 0;
    UnknownFixture u;
    if (channel_count > 0) u.channelCount = channel_count;
    u.channelFunctions = splitCsv(str(functions_csv));
    if (!str(category).empty()) u.category = str(category);
    if (pixel_count > 0) u.pixelCount = pixel_count;
    const FinderResult result = h->ws.find(u, 10);
    h->finderOverall = toString(result.overall);
    h->finderSummary = result.summary;
    h->finderCandidates.clear();
    for (const auto& c : result.candidates) {
        LumenCatalog::FinderCand cand;
        cand.id = c.fixture ? c.fixture->displayName() : "";
        cand.modeName = c.modeName;
        cand.classification = toString(c.classification);
        cand.score = c.score;
        cand.confidence = c.confidence;
        for (const auto& x : c.explanations) cand.explanationsText += x + "; ";
        h->finderCandidates.push_back(std::move(cand));
    }
    h->haveFinder = true;
    h->lastError = "";
    return 1;
}

int lumen_catalog_set_favorite(LumenCatalog* h, const char* id, int value) {
    if (!h) return 0;
    std::string err;
    return ok(h, h->ws.setFavorite(str(id), value != 0, &err), err) ? 1 : 0;
}
int lumen_catalog_set_locked(LumenCatalog* h, const char* id, int value) {
    if (!h) return 0;
    std::string err;
    return ok(h, h->ws.setLocked(str(id), value != 0, &err), err) ? 1 : 0;
}
int lumen_catalog_add_tag(LumenCatalog* h, const char* id, const char* tag) {
    if (!h) return 0;
    std::string err;
    return ok(h, h->ws.addTag(str(id), str(tag), &err), err) ? 1 : 0;
}
int lumen_catalog_remove_tag(LumenCatalog* h, const char* id, const char* tag) {
    if (!h) return 0;
    std::string err;
    return ok(h, h->ws.removeTag(str(id), str(tag), &err), err) ? 1 : 0;
}
int lumen_catalog_set_note(LumenCatalog* h, const char* id, const char* note) {
    if (!h) return 0;
    std::string err;
    return ok(h, h->ws.setNote(str(id), str(note), &err), err) ? 1 : 0;
}
int lumen_catalog_move(LumenCatalog* h, const char* id, int new_index) {
    if (!h) return 0;
    std::string err;
    return ok(h, h->ws.move(str(id), new_index, &err), err) ? 1 : 0;
}
int lumen_catalog_duplicate(LumenCatalog* h, const char* id,
                            const char* new_model) {
    if (!h) return 0;
    std::string err;
    return ok(h, h->ws.duplicate(str(id), str(new_model), &err), err) ? 1 : 0;
}
int lumen_catalog_remove(LumenCatalog* h, const char* id) {
    if (!h) return 0;
    std::string err;
    return ok(h, h->ws.remove(str(id), &err), err) ? 1 : 0;
}
int lumen_catalog_rename_user(LumenCatalog* h, const char* id,
                              const char* new_model) {
    if (!h) return 0;
    std::string err;
    return ok(h, h->ws.renameUser(str(id), str(new_model), &err), err) ? 1 : 0;
}
int lumen_catalog_batch(LumenCatalog* h, const char* op, const char* ids_csv,
                        const char* value) {
    if (!h) return 0;
    std::string err;
    h->batch = h->ws.batch(str(op), splitCsv(str(ids_csv)), str(value), &err);
    h->haveBatch = true;
    return ok(h, h->batch.valid, err) ? 1 : 0;
}
int lumen_catalog_report(LumenCatalog* h, int format) {
    if (!h) return 0;
    h->reportText = h->ws.report(std::clamp(format, 0, 2));
    h->lastError = "";
    return 1;
}
int lumen_catalog_export_fixture(LumenCatalog* h, const char* id) {
    if (!h) return 0;
    std::string err;
    const std::string text = h->ws.exportFixtureJson(str(id), &err);
    if (text.empty()) return ok(h, false, err) ? 1 : 0;
    h->exportText = text;
    h->lastError = "";
    return 1;
}
int lumen_catalog_import_data(LumenCatalog* h, const char* text, int policy) {
    if (!h) return 0;
    const std::string payload = str(text);
    const auto pol = static_cast<ImportPolicy>(std::clamp(policy, 0, 3));
    const std::size_t first = payload.find_first_not_of(" \t\r\n");
    if (first != std::string::npos && payload[first] == '{')
        h->importResult = h->ws.importFixtureJson(payload, pol);
    else
        h->importResult = h->ws.importOverlay(payload, pol);
    h->haveImport = true;
    const std::string err = h->importResult.errors.empty()
                                ? ""
                                : h->importResult.errors.front();
    return ok(h, h->importResult.valid, err) ? 1 : 0;
}
int lumen_catalog_save_search(LumenCatalog* h, const char* name,
                              const char* text, const char* category,
                              const char* manufacturer,
                              const char* attribute, int max_channels,
                              double min_lumens, int sort) {
    if (!h) return 0;
    SavedSearch s;
    s.name = str(name); s.text = str(text); s.category = str(category);
    s.manufacturer = str(manufacturer); s.attribute = str(attribute);
    s.maxChannels = max_channels; s.minLumens = min_lumens; s.sort = sort;
    std::string err;
    return ok(h, h->ws.saveSearch(s, &err), err) ? 1 : 0;
}
int lumen_catalog_remove_search(LumenCatalog* h, const char* name) {
    if (!h) return 0;
    std::string err;
    return ok(h, h->ws.removeSearch(str(name), &err), err) ? 1 : 0;
}
int lumen_catalog_apply_search(LumenCatalog* h, const char* name) {
    if (!h) return 0;
    const auto q = h->ws.queryForSearch(str(name));
    if (!q) return ok(h, false, "saved search not found: " + str(name)) ? 1 : 0;
    CatalogQuery query = *q;
    query.browser.pageSize = 24;
    h->page = h->ws.search(query);
    h->havePage = true;
    h->lastError = "";
    return 1;
}
int lumen_catalog_preview_need(LumenCatalog* h, const char* text,
                               const char* category, const char* attribute,
                               int max_channels, double min_lumens,
                               double max_power_w) {
    if (!h) return 0;
    CatalogNeed need;
    need.text = str(text);
    need.category = str(category);
    need.attribute = str(attribute);
    need.maxChannels = max_channels;
    need.minLumens = min_lumens;
    need.maxPowerW = max_power_w;
    h->intent = h->ws.propose(need);
    h->haveIntent = true;
    h->lastError = h->intent.valid ? "" : h->intent.explanation;
    return h->intent.valid ? 1 : 0;
}
int lumen_catalog_preview_intent(LumenCatalog* h, const char* id) {
    if (!h) return 0;
    h->intent = h->ws.previewIntent(str(id));
    h->haveIntent = true;
    h->lastError = h->intent.valid ? "" : h->intent.explanation;
    return h->intent.valid ? 1 : 0;
}
int lumen_catalog_apply_intent(LumenCatalog* h, const char* id, int day) {
    if (!h) return 0;
    std::string err;
    const bool done = h->ws.applyIntent(str(id), day, &err);
    if (done) {
        h->intent = h->ws.previewIntent(str(id));
        h->haveIntent = true;
    }
    return ok(h, done, err) ? 1 : 0;
}
int lumen_catalog_teach(LumenCatalog* h, const char* id, int mode) {
    if (!h) return 0;
    std::string err;
    return ok(h, h->ws.teach(str(id), mode, &err), err) ? 1 : 0;
}

int lumen_catalog_state_json(LumenCatalog* h, char* buf, int buf_size) {
    if (!h) return 0;
    const CatalogStats s = h->ws.stats();
    json::Value v(json::Value::Object{});
    v.set("fixtureCount", s.fixtures);
    v.set("modeCount", s.modes);
    v.set("manufacturerCount", s.manufacturers);
    v.set("categoryCount", s.categories);
    v.set("favoriteCount", s.favorites);
    v.set("lockedCount", s.locked);
    v.set("userCount", s.userFixtures);
    v.set("tagCount", s.tags);
    v.set("savedSearchCount", s.savedSearches);
    v.set("usageTotal", s.usageTotal);
    v.set("teachAccepted", s.teachAccepted);
    v.set("teachRejected", s.teachRejected);
    v.set("teachEdited", s.teachEdited);
    v.set("issueCount", static_cast<int>(s.issues.size()));
    json::Value issues(json::Value::Array{});
    for (std::size_t i = 0; i < s.issues.size() && i < 8; ++i)
        issues.push(s.issues[i]);
    v.set("issues", issues);
    // Refresh shown entries so overlay changes are visible at once.
    json::Value entries(json::Value::Array{});
    int shown = 0;
    if (h->havePage) {
        for (const auto& e : h->page.entries)
            if (auto fresh = h->ws.entry(e.id)) {
                CatalogEntry withScore = *fresh;
                withScore.score = e.score;
                entries.push(entryJson(withScore));
                ++shown;
            }
    }
    v.set("entries", entries);
    v.set("shownEntries", shown);
    v.set("totalMatches", h->havePage ? h->page.total : 0);
    v.set("page", h->havePage ? h->page.page : 0);
    v.set("pageCount", h->havePage ? h->page.pageCount : 0);
    json::Value order(json::Value::Array{});
    for (const auto& id : h->ws.registryOrder()) order.push(id);
    v.set("registryOrder", order);
    json::Value searches(json::Value::Array{});
    for (const auto& s2 : h->ws.savedSearches()) {
        json::Value sv(json::Value::Object{});
        sv.set("name", s2.name);
        sv.set("text", s2.text);
        sv.set("category", s2.category);
        sv.set("factory", s2.factory);
        searches.push(sv);
    }
    v.set("savedSearches", searches);
    json::Value finder(json::Value::Object{});
    finder.set("valid", h->haveFinder);
    if (h->haveFinder) {
        finder.set("overall", h->finderOverall);
        finder.set("summary", h->finderSummary);
        json::Value cands(json::Value::Array{});
        for (const auto& c : h->finderCandidates) {
            json::Value cv(json::Value::Object{});
            cv.set("id", c.id);
            cv.set("modeName", c.modeName);
            cv.set("classification", c.classification);
            cv.set("score", c.score);
            cv.set("confidence", c.confidence);
            cv.set("explanationsText", c.explanationsText);
            cands.push(cv);
        }
        finder.set("candidates", cands);
    }
    v.set("finder", finder);
    json::Value intent(json::Value::Object{});
    intent.set("valid", h->haveIntent && h->intent.valid);
    if (h->haveIntent) {
        intent.set("fixtureId", h->intent.fixtureId);
        intent.set("confidence", h->intent.confidence);
        intent.set("explanation", h->intent.explanation);
        intent.set("explain", h->intent.explain);
        intent.set("physicalOutputBlocked", h->intent.physicalOutputBlocked);
    }
    v.set("intent", intent);
    json::Value batch(json::Value::Object{});
    batch.set("valid", h->haveBatch && h->batch.valid);
    if (h->haveBatch) {
        batch.set("op", h->batch.op);
        batch.set("changed", h->batch.changed);
        batch.set("missing", h->batch.missing);
        batch.set("skippedLocked", h->batch.skippedLocked);
        batch.set("invalid", h->batch.invalid);
    }
    v.set("batch", batch);
    json::Value imp(json::Value::Object{});
    imp.set("valid", h->haveImport && h->importResult.valid);
    if (h->haveImport) {
        imp.set("added", h->importResult.added);
        imp.set("replaced", h->importResult.replaced);
        imp.set("renamed", h->importResult.renamed);
        imp.set("skipped", h->importResult.skipped);
    }
    v.set("importResult", imp);
    const std::string encoded = h->ws.encode();
    v.set("stateBytes", static_cast<int>(encoded.size()));
    CatalogWorkspace probe = h->ws;
    std::string err;
    v.set("codecOk", probe.decode(encoded, &err));
    v.set("reportText", h->reportText);
    v.set("stateExport", h->exportText.empty() ? encoded : h->exportText);
    v.set("overlayExport", encoded);
    return writeBuf(json::stringify(v, -1), buf, buf_size);
}
int lumen_catalog_encode(LumenCatalog* h, char* buf, int buf_size) {
    if (!h) return 0;
    return writeBuf(h->ws.encode(), buf, buf_size);
}
int lumen_catalog_decode(LumenCatalog* h, const char* text) {
    if (!h) return 0;
    std::string err;
    const bool done = h->ws.decode(str(text), &err);
    if (done) {
        CatalogQuery q;
        q.sort = CatalogSort::RegistryOrder;
        q.browser.pageSize = 24;
        h->page = h->ws.search(q);
        h->havePage = true;
        h->exportText = h->ws.exportOverlay();
    }
    return ok(h, done, err) ? 1 : 0;
}

} // extern "C"

#include "lumen/teachdata/teachdata_c.h"
#include "lumen/teachdata/teachdata.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace lumen::teachdata;

extern "C" int lumen_teachdata_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    Registry reg;
    reg.loadTemplates(); // 6 synthetic factory teach templates
    Example teach;
    teach.id = "teach-chorus-01";
    teach.name = "Chorus | Teach 100%";
    teach.session = "Session A";
    teach.description = "Synthetic teach example, demo data only";
    teach.situation = Situation::Chorus;
    teach.styleTags = {"pop", "chorus"};
    teach.palette = {"#22d3ee", "#f472b6"};
    teach.energy = 0.85;
    teach.intensity = 0.9;
    teach.movement = 0.65;
    teach.confidence = 0.9;
    teach.tempoBpm = 122;
    teach.rating = 5;
    teach.feedback = Feedback::Accepted;
    teach.feedbackNote = "Approved in demo teach session";
    teach.source = Source::UserTeach;
    reg.add(teach);
    reg.instantiateTemplate("tpl-drop-edm", "teach-drop-01", "Drop Teach", 10);
    reg.recordUse("teach-chorus-01", 11);
    reg.recordUse("teach-chorus-01", 12);

    Filter f;
    f.query = "chorus"; // tpl-chorus-pop + teach-chorus-01
    const auto matches = reg.search(f);
    const BatchResult batch =
        reg.batchSetFavorite({"tpl-verse-pop", "teach-chorus-01", "missing-id"}, true);
    const std::string encoded = reg.encode();
    Registry restored;
    const bool codecOk = restored.decode(encoded) && restored.size() == reg.size() &&
                         restored.ids() == reg.ids() &&
                         restored.report(ReportFormat::Csv) ==
                             reg.report(ReportFormat::Csv) &&
                         restored.find("teach-chorus-01") != nullptr &&
                         restored.find("teach-chorus-01")->name == "Chorus | Teach 100%";

    out[0] = static_cast<double>(reg.size());
    out[1] = static_cast<double>(matches.size());
    out[2] = static_cast<double>(batch.changed);
    out[3] = static_cast<double>(batch.missing);
    out[4] = static_cast<double>(reg.stats().templates);
    out[5] = static_cast<double>(encoded.size());
    out[6] = codecOk ? 1.0 : 0.0;
    return 7;
}

namespace {

std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}
std::string str(const char* s) { return s ? s : ""; }

// "a,b": empty segments are kept so the core refuses them
// instead of the C layer silently dropping user input; an
// entirely empty field means an empty list.
std::vector<std::string> parse_list(const char* text) {
    std::vector<std::string> items;
    const std::string all = str(text);
    if (trim(all).empty()) return items;
    std::string cur;
    for (std::size_t i = 0; i <= all.size(); ++i) {
        if (i == all.size() || all[i] == ',') {
            items.push_back(trim(cur));
            cur.clear();
        } else {
            cur.push_back(all[i]);
        }
    }
    return items;
}
std::string join_list(const std::vector<std::string>& items) {
    std::string out;
    for (const std::string& item : items) {
        if (!out.empty()) out += ",";
        out += item;
    }
    return out;
}

std::string json_escape(const std::string& s) {
    std::string out;
    for (unsigned char ch : s) {
        switch (ch) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (ch < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "\\u%04x", ch);
                out += buf;
            } else {
                out.push_back(static_cast<char>(ch));
            }
        }
    }
    return out;
}
std::string jq(const std::string& s) { return "\"" + json_escape(s) + "\""; }
std::string num(double v) {
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%.3f", v);
    return buf;
}
int copy_out(const std::string& text, char* out, int cap) {
    if (out == nullptr || cap <= 0 ||
        static_cast<int>(text.size()) + 1 > cap)
        return 0;
    std::copy(text.begin(), text.end(), out);
    out[text.size()] = '\0';
    return 1;
}

// Imported/decoded data cannot forge builtin provenance:
// every builtin must be an exact synthetic factory
// template. With allow_renamed (core rename merge policy)
// a builtin whose id is the factory id plus the core
// "-N" suffix and whose every other field is identical
// to the factory template is also accepted; altered
// content claiming builtin status is always refused.
bool builtin_guard(const Registry& reg, std::string& error,
                   bool allow_renamed = false) {
    const std::vector<Example> factory = builtinTemplates();
    for (const Example& e : reg.examples()) {
        if (!e.builtin) continue;
        const bool exact = std::any_of(
            factory.begin(), factory.end(), [&](const Example& t) {
                if (t == e) return true;
                if (!allow_renamed) return false;
                Example renamed = t;
                renamed.id = e.id;
                if (!(renamed == e)) return false;
                if (e.id.rfind(t.id + "-", 0) != 0) return false;
                const std::string suffix = e.id.substr(t.id.size() + 1);
                return !suffix.empty() &&
                       suffix.find_first_not_of("0123456789") ==
                           std::string::npos;
            });
        if (!exact) {
            error = "builtin provenance refused for " + e.id +
                    " (not an exact synthetic factory template)";
            return false;
        }
    }
    return true;
}

} // namespace

struct lumen_teachdata {
    Registry reg;
    Filter filter;
    std::string last_error;
    // AI intent preview (core propose*), recomputed after
    // every committed mutation so it never describes a
    // stale state as current.
    bool preview_set = false;
    bool preview_by_situation = false;
    std::string preview_id;
    Situation preview_situation = Situation::Chorus;
    int preview_min_rating = 0;
    Intent preview;
    // Last batch / import outcome (core result records).
    bool batch_set = false;
    std::string batch_op;
    BatchResult batch;
    bool import_set = false;
    ImportResult import_result;
    // Core report over the current filter.
    ReportFormat report_format = ReportFormat::Text;
    std::string report_text;
    // C-layer undo/redo Registry snapshots (cap 64).
    std::vector<Registry> undo_stack;
    std::vector<Registry> redo_stack;

    lumen_teachdata() {
        // Seed demo, labelled. Examples are data only: no
        // Director inference is run, no output is driven.
        reg.loadTemplates(); // 6 synthetic factory templates
        Example chorus;
        chorus.id = "teach-chorus-01";
        chorus.name = "Chorus Teach (demo)";
        chorus.session = "Session A (demo)";
        chorus.description = "Synthetic teach example, seed demo";
        chorus.situation = Situation::Chorus;
        chorus.styleTags = {"pop", "chorus"};
        chorus.palette = {"#22d3ee", "#f472b6"};
        chorus.energy = 0.85;
        chorus.intensity = 0.9;
        chorus.movement = 0.65;
        chorus.confidence = 0.9;
        chorus.tempoBpm = 122;
        chorus.rating = 5;
        chorus.feedback = Feedback::Accepted;
        chorus.feedbackNote = "Approved in demo teach session";
        chorus.source = Source::UserTeach;
        chorus.favorite = true;
        chorus.updatedDay = 12;
        reg.add(chorus);
        reg.instantiateTemplate("tpl-drop-edm", "teach-drop-01",
                                "Drop Teach (demo)", 10);
        Example locked;
        locked.id = "locked-verse-01";
        locked.name = "Locked Verse (demo)";
        locked.session = "Session B (demo)";
        locked.description = "Locked rejected example, seed demo";
        locked.situation = Situation::Verse;
        locked.styleTags = {"pop", "verse"};
        locked.palette = {"#6366f1"};
        locked.energy = 0.3;
        locked.intensity = 0.4;
        locked.movement = 0.2;
        locked.confidence = 0.6;
        locked.tempoBpm = 100;
        locked.rating = 2;
        locked.feedback = Feedback::Rejected;
        locked.feedbackNote = "Too dark (demo)";
        locked.source = Source::UserTeach;
        locked.locked = true;
        locked.updatedDay = 9;
        reg.add(locked);
        reg.recordUse("teach-chorus-01", 11);
        reg.recordUse("teach-chorus-01", 12);
        refresh_preview_situation(Situation::Chorus, 0);
        refresh_report();
    }

    int fail(const std::string& message) {
        last_error = message;
        return 0;
    }
    int ok() {
        last_error.clear();
        return 1;
    }
    void refresh_preview() {
        if (!preview_set) return;
        preview = preview_by_situation
                      ? reg.proposeForSituation(preview_situation,
                                                preview_min_rating)
                      : reg.proposeApply(preview_id);
    }
    void refresh_preview_situation(Situation situation, int min_rating) {
        preview_set = true;
        preview_by_situation = true;
        preview_situation = situation;
        preview_min_rating = min_rating;
        refresh_preview();
    }
    void refresh_report() { report_text = reg.report(report_format, filter); }

    // Commit a candidate Registry atomically: one undo
    // step, preview/report recomputed on the new state.
    int commit(Registry candidate) {
        if (candidate.encode() == reg.encode() &&
            candidate.teachStats().accepted == reg.teachStats().accepted &&
            candidate.teachStats().rejected == reg.teachStats().rejected &&
            candidate.teachStats().edited == reg.teachStats().edited)
            return ok(); // no-op: no history entry
        undo_stack.push_back(reg);
        if (undo_stack.size() > 64) undo_stack.erase(undo_stack.begin());
        redo_stack.clear();
        reg = std::move(candidate);
        refresh_preview();
        refresh_report();
        return ok();
    }
};

lumen_teachdata* lumen_teachdata_create(void) { return new lumen_teachdata(); }
void lumen_teachdata_destroy(lumen_teachdata* handle) { delete handle; }

int lumen_teachdata_search(lumen_teachdata* h, const char* text,
                           const char* tag, const char* session,
                           const char* situation, const char* feedback,
                           int favorites_only, int templates_only,
                           int builtin_only, int min_rating,
                           double min_energy, double max_energy,
                           int sort_idx, int descending) {
    if (h == nullptr) return 0;
    if (sort_idx < 0 || sort_idx > 6) return h->fail("sort_idx out of range");
    if (min_rating < 0 || min_rating > 5)
        return h->fail("min rating out of range 0..5");
    if (!std::isfinite(min_energy) || !std::isfinite(max_energy) ||
        min_energy < 0.0 || max_energy > 1.0 || min_energy > max_energy)
        return h->fail("energy range out of bounds");
    Filter f;
    f.query = str(text);
    f.tag = trim(str(tag));
    f.session = trim(str(session));
    const std::string sit = trim(str(situation));
    if (!sit.empty()) {
        const auto parsed = parseSituation(sit);
        if (!parsed) return h->fail("unknown situation: " + sit);
        f.situation = *parsed;
    }
    const std::string fb = trim(str(feedback));
    if (!fb.empty()) {
        const auto parsed = parseFeedback(fb);
        if (!parsed) return h->fail("unknown feedback: " + fb);
        f.feedback = *parsed;
    }
    f.favoritesOnly = favorites_only != 0;
    f.templatesOnly = templates_only != 0;
    f.builtinOnly = builtin_only != 0;
    f.minRating = min_rating;
    f.minEnergy = min_energy;
    f.maxEnergy = max_energy;
    f.sort = static_cast<SortKey>(sort_idx);
    f.ascending = descending == 0;
    h->filter = std::move(f);
    h->refresh_report();
    return h->ok();
}

int lumen_teachdata_set_example(lumen_teachdata* h, const char* id,
                                const char* name, const char* session,
                                const char* description,
                                const char* situation, const char* tags,
                                const char* palette, double energy,
                                double intensity, double movement,
                                double confidence, int tempo_bpm,
                                int rating, const char* feedback,
                                const char* feedback_note,
                                const char* source, int favorite,
                                int is_template) {
    if (h == nullptr) return 0;
    Example e;
    e.id = trim(str(id));
    e.name = str(name);
    e.session = str(session);
    e.description = str(description);
    const auto sit = parseSituation(trim(str(situation)));
    if (!sit) return h->fail("unknown situation: " + trim(str(situation)));
    e.situation = *sit;
    e.styleTags = parse_list(tags);
    e.palette = parse_list(palette);
    e.energy = energy;
    e.intensity = intensity;
    e.movement = movement;
    e.confidence = confidence;
    e.tempoBpm = tempo_bpm;
    e.rating = rating;
    const auto fb = parseFeedback(trim(str(feedback)));
    if (!fb) return h->fail("unknown feedback: " + trim(str(feedback)));
    e.feedback = *fb;
    e.feedbackNote = str(feedback_note);
    const auto src = parseSource(trim(str(source)));
    if (!src)
        return h->fail("unknown source: " + trim(str(source)) +
                       " (external dataset provenance is blocked)");
    e.source = *src;
    e.favorite = favorite != 0;
    e.isTemplate = is_template != 0;
    const Example* existing = h->reg.find(e.id);
    if (existing != nullptr) {
        if (existing->locked)
            return h->fail("example is locked: " + e.id);
        // Identity/history fields are not editor input.
        e.locked = existing->locked;
        e.builtin = existing->builtin;
        e.updatedDay = existing->updatedDay;
        e.usageCount = existing->usageCount;
    }
    const std::vector<Issue> issues = validateExample(e);
    if (!issues.empty()) {
        std::string message = "core validation refused the example";
        for (const Issue& issue : issues)
            message += "; " + issueCodeName(issue.code) + " (" +
                       issue.field + "): " + issue.message;
        return h->fail(message);
    }
    Registry candidate = h->reg;
    bool done = false;
    if (existing == nullptr) {
        done = candidate.add(e);
    } else {
        // Field setters on the candidate: any core refusal
        // discards the whole edit (atomic from outside).
        done = candidate.rename(e.id, e.name) &&
               candidate.setSession(e.id, e.session) &&
               candidate.setDescription(e.id, e.description) &&
               candidate.setSituation(e.id, e.situation) &&
               candidate.setStyleTags(e.id, e.styleTags) &&
               candidate.setPalette(e.id, e.palette) &&
               candidate.setEnergy(e.id, e.energy) &&
               candidate.setIntensity(e.id, e.intensity) &&
               candidate.setMovement(e.id, e.movement) &&
               candidate.setConfidence(e.id, e.confidence) &&
               candidate.setTempo(e.id, e.tempoBpm) &&
               candidate.setRating(e.id, e.rating) &&
               candidate.setFeedback(e.id, e.feedback, e.feedbackNote) &&
               candidate.setFavorite(e.id, e.favorite) &&
               candidate.setTemplate(e.id, e.isTemplate);
        // Source has no core setter; a changed source on an
        // existing example is refused rather than faked.
        if (done && existing->source != e.source)
            return h->fail("source of an existing example cannot change: " +
                           e.id);
    }
    if (!done) return h->fail("core refused the example edit");
    return h->commit(std::move(candidate));
}

int lumen_teachdata_remove_example(lumen_teachdata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string eid = trim(str(id));
    const Example* e = h->reg.find(eid);
    if (e == nullptr) return h->fail("example not found: " + eid);
    if (e->locked) return h->fail("example is locked: " + eid);
    Registry candidate = h->reg;
    if (!candidate.remove(eid))
        return h->fail("core refused the example removal");
    return h->commit(std::move(candidate));
}

int lumen_teachdata_move_example(lumen_teachdata* h, const char* id,
                                 int new_index) {
    if (h == nullptr) return 0;
    const std::string eid = trim(str(id));
    const Example* e = h->reg.find(eid);
    if (e == nullptr) return h->fail("example not found: " + eid);
    if (e->locked) return h->fail("example is locked: " + eid);
    if (new_index < 0 ||
        static_cast<std::size_t>(new_index) >= h->reg.size())
        return h->fail("move index out of range: " +
                       std::to_string(new_index));
    Registry candidate = h->reg;
    if (!candidate.move(eid, static_cast<std::size_t>(new_index)))
        return h->fail("core refused the example move");
    return h->commit(std::move(candidate));
}

int lumen_teachdata_duplicate_example(lumen_teachdata* h, const char* id,
                                      const char* new_id) {
    if (h == nullptr) return 0;
    const std::string eid = trim(str(id));
    const std::string nid = trim(str(new_id));
    if (h->reg.find(eid) == nullptr)
        return h->fail("example not found: " + eid);
    if (h->reg.find(nid) != nullptr)
        return h->fail("example id already exists: " + nid);
    Registry candidate = h->reg;
    if (!candidate.duplicate(eid, nid))
        return h->fail("core refused the duplicate (bad new id)");
    return h->commit(std::move(candidate));
}

int lumen_teachdata_set_locked(lumen_teachdata* h, const char* id, int value) {
    if (h == nullptr) return 0;
    const std::string eid = trim(str(id));
    if (h->reg.find(eid) == nullptr)
        return h->fail("example not found: " + eid);
    Registry candidate = h->reg;
    if (!candidate.setLocked(eid, value != 0))
        return h->fail("core refused the lock change");
    return h->commit(std::move(candidate));
}

int lumen_teachdata_set_favorite(lumen_teachdata* h, const char* id,
                                 int value) {
    if (h == nullptr) return 0;
    const std::string eid = trim(str(id));
    const Example* e = h->reg.find(eid);
    if (e == nullptr) return h->fail("example not found: " + eid);
    if (e->locked) return h->fail("example is locked: " + eid);
    Registry candidate = h->reg;
    if (!candidate.setFavorite(eid, value != 0))
        return h->fail("core refused the favorite change");
    return h->commit(std::move(candidate));
}

int lumen_teachdata_load_templates(lumen_teachdata* h) {
    if (h == nullptr) return 0;
    Registry candidate = h->reg;
    if (candidate.loadTemplates() == 0)
        return h->fail("synthetic factory templates already present");
    return h->commit(std::move(candidate));
}

int lumen_teachdata_instantiate_template(lumen_teachdata* h,
                                         const char* template_id,
                                         const char* new_id,
                                         const char* name, int day) {
    if (h == nullptr) return 0;
    const std::string tid = trim(str(template_id));
    const std::string nid = trim(str(new_id));
    const Example* t = h->reg.find(tid);
    if (t == nullptr) return h->fail("template not found: " + tid);
    if (!t->isTemplate) return h->fail("not a template: " + tid);
    if (h->reg.find(nid) != nullptr)
        return h->fail("example id already exists: " + nid);
    Registry candidate = h->reg;
    if (!candidate.instantiateTemplate(tid, nid, str(name), day))
        return h->fail(
            "core refused the template instantiation (name/day)");
    return h->commit(std::move(candidate));
}

int lumen_teachdata_record_use(lumen_teachdata* h, const char* id, int day) {
    if (h == nullptr) return 0;
    const std::string eid = trim(str(id));
    const Example* e = h->reg.find(eid);
    if (e == nullptr) return h->fail("example not found: " + eid);
    if (e->locked) return h->fail("example is locked: " + eid);
    Registry candidate = h->reg;
    if (!candidate.recordUse(eid, day))
        return h->fail("core refused record use (day out of range)");
    return h->commit(std::move(candidate));
}

int lumen_teachdata_teach(lumen_teachdata* h, const char* id, int mode) {
    if (h == nullptr) return 0;
    if (mode < 0 || mode > 2) return h->fail("teach mode out of range");
    const std::string eid = trim(str(id));
    const Example* e = h->reg.find(eid);
    if (e == nullptr) return h->fail("example not found: " + eid);
    if (e->locked) return h->fail("example is locked: " + eid);
    Registry candidate = h->reg;
    if (!candidate.teach(eid, mode == 0, mode == 2))
        return h->fail("core refused the Teach feedback");
    return h->commit(std::move(candidate));
}

int lumen_teachdata_preview_example(lumen_teachdata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string eid = trim(str(id));
    if (h->reg.find(eid) == nullptr)
        return h->fail("example not found: " + eid);
    h->preview_set = true;
    h->preview_by_situation = false;
    h->preview_id = eid;
    h->refresh_preview();
    return h->ok();
}

int lumen_teachdata_apply_intent(lumen_teachdata* h, const char* id,
                                 int day) {
    if (h == nullptr) return 0;
    const std::string eid = trim(str(id));
    Registry candidate = h->reg;
    const Intent intent = candidate.applyIntent(eid, day);
    if (!intent.valid) return h->fail(intent.explanation);
    h->preview_set = true;
    h->preview_by_situation = false;
    h->preview_id = eid;
    return h->commit(std::move(candidate));
}

int lumen_teachdata_preview_situation(lumen_teachdata* h,
                                      const char* situation, int min_rating) {
    if (h == nullptr) return 0;
    const auto sit = parseSituation(trim(str(situation)));
    if (!sit) return h->fail("unknown situation: " + trim(str(situation)));
    if (min_rating < 0 || min_rating > 5)
        return h->fail("min rating out of range 0..5");
    h->refresh_preview_situation(*sit, min_rating);
    return h->ok();
}

int lumen_teachdata_batch(lumen_teachdata* h, const char* op, const char* ids,
                          const char* value_text, int value_int) {
    if (h == nullptr) return 0;
    const std::string operation = trim(str(op));
    const std::vector<std::string> id_list = parse_list(ids);
    if (id_list.empty()) return h->fail("batch needs at least one id");
    Registry candidate = h->reg;
    BatchResult result;
    if (operation == "favorite")
        result = candidate.batchSetFavorite(id_list, true);
    else if (operation == "unfavorite")
        result = candidate.batchSetFavorite(id_list, false);
    else if (operation == "add-tag")
        result = candidate.batchAddStyleTag(id_list, trim(str(value_text)));
    else if (operation == "remove-tag")
        result = candidate.batchRemoveStyleTag(id_list, trim(str(value_text)));
    else if (operation == "move-session")
        result = candidate.batchMoveSession(id_list, str(value_text));
    else if (operation == "rating")
        result = candidate.batchSetRating(id_list, value_int);
    else if (operation == "prefix-name")
        result = candidate.batchPrefixName(id_list, str(value_text));
    else if (operation == "delete")
        result = candidate.batchDelete(id_list);
    else
        return h->fail("unknown batch op: " + operation);
    h->batch_set = true;
    h->batch_op = operation;
    h->batch = result;
    return h->commit(std::move(candidate));
}

int lumen_teachdata_report(lumen_teachdata* h, int format_idx) {
    if (h == nullptr) return 0;
    if (format_idx < 0 || format_idx > 2)
        return h->fail("report format out of range");
    h->report_format = static_cast<ReportFormat>(format_idx);
    h->refresh_report();
    return h->ok();
}

int lumen_teachdata_import_data(lumen_teachdata* h, const char* encoded,
                                int policy_idx) {
    if (h == nullptr || encoded == nullptr) return 0;
    if (policy_idx < 0 || policy_idx > 2)
        return h->fail("import policy out of range");
    Registry candidate = h->reg;
    const ImportResult result = candidate.importText(
        encoded, static_cast<MergePolicy>(policy_idx));
    if (result.invalid != 0)
        return h->fail(
            "import refused by core (all-or-nothing parse/checksum)");
    std::string error;
    if (!builtin_guard(candidate, error, policy_idx == 2))
        return h->fail(error);
    h->import_set = true;
    h->import_result = result;
    return h->commit(std::move(candidate));
}

int lumen_teachdata_undo(lumen_teachdata* h) {
    if (h == nullptr) return 0;
    if (h->undo_stack.empty()) return h->fail("nothing to undo");
    h->redo_stack.push_back(h->reg);
    h->reg = std::move(h->undo_stack.back());
    h->undo_stack.pop_back();
    h->refresh_preview();
    h->refresh_report();
    return h->ok();
}

int lumen_teachdata_redo(lumen_teachdata* h) {
    if (h == nullptr) return 0;
    if (h->redo_stack.empty()) return h->fail("nothing to redo");
    h->undo_stack.push_back(h->reg);
    h->reg = std::move(h->redo_stack.back());
    h->redo_stack.pop_back();
    h->refresh_preview();
    h->refresh_report();
    return h->ok();
}

int lumen_teachdata_state_json(const lumen_teachdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    const std::string state = h->reg.encode();
    Registry restored;
    const bool codec_ok = restored.decode(state) &&
                          restored.encode() == state;
    const Stats stats = h->reg.stats();
    const TeachStats teach = h->reg.teachStats();
    const std::vector<std::string> shown = h->reg.search(h->filter);

    std::string j = "{";
    j += "\"exampleCount\":" + std::to_string(h->reg.size());
    j += ",\"shownExamples\":" + std::to_string(shown.size());
    j += ",\"templateCount\":" + std::to_string(stats.templates);
    j += ",\"favoriteCount\":" + std::to_string(stats.favorites);
    j += ",\"ratedCount\":" + std::to_string(stats.rated);
    j += ",\"acceptedCount\":" + std::to_string(stats.accepted);
    j += ",\"rejectedCount\":" + std::to_string(stats.rejected);
    j += ",\"editedCount\":" + std::to_string(stats.edited);
    j += ",\"sessionCount\":" + std::to_string(stats.sessions);
    j += ",\"situationsCovered\":" +
         std::to_string(stats.situationsCovered);
    j += ",\"averageRating\":" + num(stats.averageRating);
    j += ",\"averageEnergy\":" + num(stats.averageEnergy);
    j += ",\"mostUsedId\":" + jq(stats.mostUsedId);
    j += ",\"bestRatedId\":" + jq(stats.bestRatedId);
    j += ",\"teachAccepted\":" + std::to_string(teach.accepted);
    j += ",\"teachRejected\":" + std::to_string(teach.rejected);
    j += ",\"teachEdited\":" + std::to_string(teach.edited);
    j += ",\"canUndo\":" +
         std::string(h->undo_stack.empty() ? "false" : "true");
    j += ",\"canRedo\":" +
         std::string(h->redo_stack.empty() ? "false" : "true");
    // Diagnostics (runtime only, no log file): core validation issue
    // count over the whole registry + C-layer history depths.
    std::size_t issue_count = 0;
    for (const auto& row : h->reg.validateAll())
        issue_count += row.second.size();
    j += ",\"issueCount\":" + std::to_string(issue_count);
    j += ",\"undoDepth\":" + std::to_string(h->undo_stack.size());
    j += ",\"redoDepth\":" + std::to_string(h->redo_stack.size());
    j += ",\"stateBytes\":" + std::to_string(state.size());
    j += ",\"codecOk\":" + std::string(codec_ok ? "true" : "false");
    j += ",\"inferenceRun\":false";
    j += ",\"outputRun\":false";
    j += ",\"txOff\":true";
    j += ",\"stateExport\":" + jq(state);
    // Registry order (drag reorder target indices, filter-proof).
    j += ",\"registryOrder\":[";
    bool first_id = true;
    for (const Example& e : h->reg.examples()) {
        if (!first_id) j += ",";
        first_id = false;
        j += jq(e.id);
    }
    j += "]";
    std::map<std::string, std::size_t> registry_index;
    for (std::size_t i = 0; i < h->reg.examples().size(); ++i)
        registry_index[h->reg.examples()[i].id] = i;
    j += ",\"examples\":[";
    bool first = true;
    for (const std::string& id : shown) {
        const Example* e = h->reg.find(id);
        if (e == nullptr) continue;
        if (!first) j += ",";
        first = false;
        j += "{\"id\":" + jq(e->id) + ",\"name\":" + jq(e->name) +
             ",\"session\":" + jq(e->session) +
             ",\"description\":" + jq(e->description) +
             ",\"situation\":" + jq(situationName(e->situation)) +
             ",\"tagsText\":" + jq(join_list(e->styleTags)) +
             ",\"paletteText\":" + jq(join_list(e->palette)) +
             ",\"palette\":[";
        bool first_color = true;
        for (const std::string& color : e->palette) {
            if (!first_color) j += ",";
            first_color = false;
            j += jq(color);
        }
        j += "],\"energy\":" + num(e->energy) +
             ",\"intensity\":" + num(e->intensity) +
             ",\"movement\":" + num(e->movement) +
             ",\"confidence\":" + num(e->confidence) +
             ",\"tempoBpm\":" + std::to_string(e->tempoBpm) +
             ",\"rating\":" + std::to_string(e->rating) +
             ",\"feedback\":" + jq(feedbackName(e->feedback)) +
             ",\"feedbackNote\":" + jq(e->feedbackNote) +
             ",\"source\":" + jq(sourceName(e->source)) +
             ",\"favorite\":" + std::string(e->favorite ? "true" : "false") +
             ",\"locked\":" + std::string(e->locked ? "true" : "false") +
             ",\"isTemplate\":" +
             std::string(e->isTemplate ? "true" : "false") +
             ",\"builtin\":" + std::string(e->builtin ? "true" : "false") +
             ",\"updatedDay\":" + std::to_string(e->updatedDay) +
             ",\"usageCount\":" + std::to_string(e->usageCount) +
             ",\"registryIndex\":" +
             std::to_string(registry_index[e->id]) +
             ",\"announce\":" + jq(h->reg.announce(e->id)) + "}";
    }
    j += "]";
    auto counts = [&](const char* key,
                      const std::vector<std::pair<std::string, int>>& rows) {
        j += ",\"" + std::string(key) + "\":[";
        bool first_row = true;
        for (const auto& row : rows) {
            if (!first_row) j += ",";
            first_row = false;
            j += "{\"name\":" + jq(row.first) +
                 ",\"count\":" + std::to_string(row.second) + "}";
        }
        j += "]";
    };
    counts("sessions", h->reg.sessions());
    counts("styleTags", h->reg.styleTags());
    counts("situations", h->reg.situations());
    j += ",\"preview\":{";
    j += "\"valid\":" +
         std::string(h->preview_set && h->preview.valid ? "true" : "false");
    j += ",\"exampleId\":" +
         jq(h->preview_set ? h->preview.exampleId : std::string());
    j += ",\"confidence\":" +
         num(h->preview_set ? h->preview.confidence : 0.0);
    j += ",\"explanation\":" +
         jq(h->preview_set ? h->preview.explanation : std::string());
    j += ",\"explain\":" +
         jq(h->preview_set && !h->preview.exampleId.empty()
                ? h->reg.explainIntent(h->preview.exampleId)
                : std::string());
    j += ",\"requiresOutputEnable\":true";
    j += ",\"physicalOutputBlocked\":true";
    j += "},\"batch\":{";
    j += "\"valid\":" + std::string(h->batch_set ? "true" : "false");
    j += ",\"op\":" + jq(h->batch_set ? h->batch_op : std::string());
    j += ",\"changed\":" +
         std::to_string(h->batch_set ? h->batch.changed : 0);
    j += ",\"missing\":" +
         std::to_string(h->batch_set ? h->batch.missing : 0);
    j += ",\"skippedLocked\":" +
         std::to_string(h->batch_set ? h->batch.skippedLocked : 0);
    j += "},\"importResult\":{";
    j += "\"valid\":" + std::string(h->import_set ? "true" : "false");
    j += ",\"added\":" +
         std::to_string(h->import_set ? h->import_result.added : 0);
    j += ",\"replaced\":" +
         std::to_string(h->import_set ? h->import_result.replaced : 0);
    j += ",\"renamed\":" +
         std::to_string(h->import_set ? h->import_result.renamed : 0);
    j += ",\"skipped\":" +
         std::to_string(h->import_set ? h->import_result.skipped : 0);
    j += "},\"reportFormat\":" +
         std::to_string(static_cast<int>(h->report_format));
    j += ",\"reportText\":" + jq(h->report_text);
    j += "}";
    return copy_out(j, out, cap);
}

int lumen_teachdata_encode(const lumen_teachdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    return copy_out(h->reg.encode(), out, cap);
}

int lumen_teachdata_decode(lumen_teachdata* h, const char* data) {
    if (h == nullptr || data == nullptr) return 0;
    Registry candidate;
    if (!candidate.decode(data))
        return h->fail(
            "decode refused by core (all-or-nothing parse/checksum)");
    std::string error;
    if (!builtin_guard(candidate, error)) return h->fail(error);
    // Core decode clears Teach counters/history; the
    // C-layer undo snapshot still restores them.
    return h->commit(std::move(candidate));
}

const char* lumen_teachdata_last_error(const lumen_teachdata* h) {
    return h == nullptr ? "null handle" : h->last_error.c_str();
}

#include "lumen/userdata/userdata_c.h"
#include "lumen/userdata/userdata.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <map>
#include <vector>

using namespace lumen::userdata;

int lumen_userdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    Store store; std::string error;
    Profile profile; profile.id="antonio"; profile.display_name="Antonio";
    profile.locale="it"; profile.theme="photon-dark"; profile.tags={"operator"};
    profile.preferences={{"density","compact"},{"language","it"}};
    store.put_profile(profile, &error);
    ProfileTemplate tpl; tpl.id="operator-it"; tpl.name="Operatore IT"; tpl.locale="it";
    store.put_template(tpl, &error);
    store.put_session({"s1","antonio","2026-12-18T09:00:00","2026-12-18T09:05:00"}, &error);
    ProfileFilter filter; filter.locale="it";
    auto hits = store.search(filter);
    auto encoded = store.export_data();
    Store restored;
    bool codec = restored.import_data(encoded, &error) && restored.export_data() == encoded;
    out[0]=static_cast<double>(store.profile_count());
    out[1]=store.find_template("operator-it")?1.0:0.0;
    out[2]=static_cast<double>(store.session_count());
    out[3]=static_cast<double>(hits.size());
    out[4]=static_cast<double>(profile.preferences.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

namespace {

std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}
std::string str(const char* s) { return s ? s : ""; }

// "tag1,tag2": empty segments are kept as empty tags so the
// core refuses them instead of the C layer silently
// dropping user input; an entirely empty field means no tags.
std::vector<std::string> parse_tags(const char* text) {
    std::vector<std::string> tags;
    const std::string all = str(text);
    if (trim(all).empty()) return tags;
    std::string cur;
    for (std::size_t i = 0; i <= all.size(); ++i) {
        if (i == all.size() || all[i] == ',') {
            tags.push_back(trim(cur));
            cur.clear();
        } else {
            cur.push_back(all[i]);
        }
    }
    return tags;
}
std::string tags_text(const std::vector<std::string>& tags) {
    std::string out;
    for (const std::string& tag : tags) {
        if (!out.empty()) out += ",";
        out += tag;
    }
    return out;
}

// "key=value;key2=value2". A row without '=' or a duplicate
// key sets invalid (C-layer parse refusal, never silently
// overwritten); empty/credential-like keys stay core refusals.
StringMap parse_preferences(const char* text, bool& invalid) {
    StringMap preferences;
    invalid = false;
    const std::string all = str(text);
    if (trim(all).empty()) return preferences;
    std::string cur;
    std::vector<std::string> rows;
    for (std::size_t i = 0; i <= all.size(); ++i) {
        if (i == all.size() || all[i] == ';') {
            rows.push_back(trim(cur));
            cur.clear();
        } else {
            cur.push_back(all[i]);
        }
    }
    for (const std::string& row : rows) {
        const auto eq = row.find('=');
        if (eq == std::string::npos) {
            invalid = true;
            continue;
        }
        if (!preferences.emplace(trim(row.substr(0, eq)),
                                 trim(row.substr(eq + 1)))
                 .second)
            invalid = true; // duplicate key
    }
    return preferences;
}
std::string preferences_text(const StringMap& preferences) {
    std::string out;
    for (const auto& [key, value] : preferences) {
        if (!out.empty()) out += ";";
        out += key + "=" + value;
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

int copy_out(const std::string& text, char* out, int cap) {
    if (out == nullptr || cap <= 0
        || static_cast<int>(text.size()) + 1 > cap)
        return 0;
    std::copy(text.begin(), text.end(), out);
    out[text.size()] = '\0';
    return 1;
}

} // namespace

struct lumen_userdata {
    Store store;
    ProfileFilter filter;
    ProfileSort sort = ProfileSort::id;
    bool descending = false;
    std::string last_error;
    // Computed profile codec preview (core encode/decode).
    bool preview_valid = false;
    std::string preview_profile;
    std::string preview_encoded;
    bool preview_decoded_ok = false;
    // Depth state: last batch/import/report, AI proposal+teach,
    // saved searches (filter snapshots, not credentials).
    BatchResult batch; bool batch_valid = false;
    ImportResult import_result; bool import_valid = false;
    std::string report_text;
    ProfileProposal proposal; std::string preview_text;
    TeachFeedback teach;
    std::map<std::string, ProfileFilter> saved_searches;
    std::map<std::string, int> saved_sort;

    lumen_userdata() {
        // Seed demo, labelled. Profiles/templates/sessions are
        // data records only: no login is performed and no
        // credential exists to store (core refuses such keys).
        std::string error;
        store.put_profile(
            {"op-uno", "Operatore Uno (demo)", "it", "photon-dark",
             {"operator", "show"},
             {{"accent", "cyan"}, {"density", "compact"}}},
            &error);
        store.put_profile(
            {"op-due", "Operatore Due (demo)", "en", "dark",
             {"guest"}, {{"accent", "indigo"}}},
            &error);
        store.put_template(
            {"t-operatore-it", "Operatore IT (demo)", "it",
             "photon-dark", {"operator", "show"},
             {{"accent", "cyan"}, {"density", "compact"}}},
            &error);
        store.put_template(
            {"t-ospite-en", "Guest EN (demo)", "en", "dark",
             {"guest"}, {{"accent", "indigo"}}},
            &error);
        store.put_session({"s-demo-1", "op-uno",
                           "2026-12-18T09:00:00Z",
                           "2026-12-18T09:05:00Z"},
                          &error);
        store.put_session({"s-demo-2", "op-due",
                           "2026-12-18T10:00:00Z",
                           "2026-12-18T10:30:00Z"},
                          &error);
        store.set_favorite("op-uno", true, &error);
        store.set_note("op-uno", "seed demo", &error);
        preview("op-uno");
    }

    int fail(const std::string& message) {
        last_error = message;
        return 0;
    }
    int ok() {
        last_error.clear();
        return 1;
    }
    int finish(bool done, const std::string& error,
               const char* fallback) {
        if (!done) return fail(error.empty() ? fallback : error);
        preview_valid = false; // described the old state
        return ok();
    }
    int preview(const std::string& profile_id) {
        const auto profile = store.find_profile(profile_id);
        if (!profile) return fail("profile not found");
        std::string encoded = Store::encode_profile(*profile);
        if (encoded.empty())
            return fail("core refused the profile codec preview");
        std::string error;
        const auto decoded = Store::decode_profile(encoded, &error);
        preview_decoded_ok = decoded && *decoded == *profile;
        preview_profile = profile_id;
        preview_encoded = std::move(encoded);
        preview_valid = true;
        return ok();
    }
};

lumen_userdata* lumen_userdata_create(void) {
    return new lumen_userdata();
}
void lumen_userdata_destroy(lumen_userdata* handle) { delete handle; }

int lumen_userdata_set_profile(lumen_userdata* h, const char* id,
                               const char* display_name,
                               const char* locale, const char* theme,
                               const char* tags,
                               const char* preferences) {
    if (h == nullptr) return 0;
    bool invalid = false;
    Profile profile;
    profile.id = trim(str(id));
    profile.display_name = str(display_name);
    profile.locale = trim(str(locale));
    profile.theme = trim(str(theme));
    profile.tags = parse_tags(tags);
    profile.preferences = parse_preferences(preferences, invalid);
    if (invalid)
        return h->fail("invalid or duplicate preference in profile");
    if (const auto existing = h->store.find_profile(profile.id)) {
        profile.locked = existing->locked;
        profile.favorite = existing->favorite;
        profile.note = existing->note;
    }
    std::string error;
    return h->finish(h->store.put_profile(std::move(profile), &error),
                     error, "core refused the profile");
}
int lumen_userdata_remove_profile(lumen_userdata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string pid = trim(str(id));
    if (!h->store.find_profile(pid)) return h->fail("profile not found");
    std::string referents;
    for (const Session& session : h->store.sessions()) {
        if (session.profile_id == pid) {
            if (!referents.empty()) referents += ", ";
            referents += session.id;
        }
    }
    if (!referents.empty())
        return h->fail("profile referenced by session(s): " + referents);
    std::string error;
    return h->finish(h->store.erase_profile(pid, &error), error,
                     "core refused the profile removal");
}
int lumen_userdata_set_template(lumen_userdata* h, const char* id,
                                const char* name, const char* locale,
                                const char* theme, const char* tags,
                                const char* preferences) {
    if (h == nullptr) return 0;
    bool invalid = false;
    ProfileTemplate value;
    value.id = trim(str(id));
    value.name = str(name);
    value.locale = trim(str(locale));
    value.theme = trim(str(theme));
    value.tags = parse_tags(tags);
    value.preferences = parse_preferences(preferences, invalid);
    if (invalid)
        return h->fail("invalid or duplicate preference in template");
    std::string error;
    return h->finish(h->store.put_template(std::move(value), &error),
                     error, "core refused the template");
}
int lumen_userdata_remove_template(lumen_userdata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string tid = trim(str(id));
    if (!h->store.find_template(tid))
        return h->fail("template not found");
    std::string error;
    return h->finish(h->store.erase_template(tid, &error), error,
                     "core refused the template removal");
}
int lumen_userdata_apply_template(lumen_userdata* h,
                                  const char* profile_id,
                                  const char* template_id) {
    if (h == nullptr) return 0;
    std::string error;
    // Core apply keeps id/display_name, takes locale/theme/
    // tags/preferences from the template.
    return h->finish(
        h->store.apply_template(trim(str(profile_id)),
                                trim(str(template_id)), &error),
        error, "core refused the template apply");
}
int lumen_userdata_set_session(lumen_userdata* h, const char* id,
                               const char* profile_id,
                               const char* started_at,
                               const char* last_seen_at) {
    if (h == nullptr) return 0;
    Session session;
    session.id = trim(str(id));
    session.profile_id = trim(str(profile_id));
    session.started_at = trim(str(started_at));
    session.last_seen_at = trim(str(last_seen_at));
    std::string error;
    return h->finish(h->store.put_session(std::move(session), &error),
                     error, "core refused the session");
}
int lumen_userdata_remove_session(lumen_userdata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string sid = trim(str(id));
    if (!h->store.find_session(sid)) return h->fail("session not found");
    return h->finish(h->store.erase_session(sid), "",
                     "core refused the session removal");
}
int lumen_userdata_preview_profile_codec(lumen_userdata* h,
                                         const char* profile_id) {
    if (h == nullptr) return 0;
    return h->preview(trim(str(profile_id)));
}
int lumen_userdata_import_data(lumen_userdata* h,
                               const char* encoded) {
    if (h == nullptr || encoded == nullptr) return 0;
    std::string error;
    // Core import is atomic: failed imports leave state intact.
    return h->finish(h->store.import_data(encoded, &error), error,
                     "invalid userdata data");
}
int lumen_userdata_search(lumen_userdata* h, const char* text,
                          const char* locale, const char* tag,
                          int sort_idx, int descending) {
    if (h == nullptr) return 0;
    if (sort_idx < 0 || sort_idx > 2)
        return h->fail("sort_idx out of range");
    ProfileFilter filter;
    filter.text = str(text);
    filter.locale = trim(str(locale));
    filter.tag = trim(str(tag));
    h->filter = std::move(filter);
    h->sort = static_cast<ProfileSort>(sort_idx);
    h->descending = descending != 0;
    return h->ok();
}

int lumen_userdata_state_json(const lumen_userdata* h, char* out,
                              int cap) {
    if (h == nullptr) return 0;
    const std::string state = h->store.export_data();
    Store restored;
    std::string error;
    const bool codec_ok = restored.import_data(state, &error)
        && restored.export_data() == state;
    const auto shown =
        h->store.search(h->filter, h->sort, !h->descending);

    std::string j = "{";
    j += "\"profileCount\":"
        + std::to_string(h->store.profile_count());
    j += ",\"templateCount\":"
        + std::to_string(h->store.template_count());
    j += ",\"sessionCount\":"
        + std::to_string(h->store.session_count());
    j += ",\"shownProfiles\":" + std::to_string(shown.size());
    j += ",\"stateBytes\":" + std::to_string(state.size());
    j += ",\"codecOk\":" + std::string(codec_ok ? "true" : "false");
    j += ",\"credentialsStored\":false";
    j += ",\"txOff\":true";
    j += ",\"stateExport\":" + jq(state);
    j += ",\"profiles\":[";
    bool first = true;
    for (const Profile& p : shown) {
        if (!first) j += ",";
        first = false;
        std::size_t sessions = 0;
        for (const Session& s : h->store.sessions())
            if (s.profile_id == p.id) ++sessions;
        j += "{\"id\":" + jq(p.id)
            + ",\"displayName\":" + jq(p.display_name)
            + ",\"locale\":" + jq(p.locale)
            + ",\"theme\":" + jq(p.theme)
            + ",\"tagsText\":" + jq(tags_text(p.tags))
            + ",\"preferencesText\":"
            + jq(preferences_text(p.preferences))
            + ",\"locked\":" + std::string(p.locked ? "true" : "false")
            + ",\"favorite\":" + std::string(p.favorite ? "true" : "false")
            + ",\"note\":" + jq(p.note)
            + ",\"tags\":[" + [&]{ std::string t; bool f=true;
                for (const auto& tag : p.tags) { if(!f) t+=","; f=false; t+=jq(tag);} return t; }()
            + "]"
            + ",\"sessionCount\":" + std::to_string(sessions) + "}";
    }
    j += "],\"templates\":[";
    first = true;
    for (const ProfileTemplate& t : h->store.templates()) {
        if (!first) j += ",";
        first = false;
        j += "{\"id\":" + jq(t.id) + ",\"name\":" + jq(t.name)
            + ",\"locale\":" + jq(t.locale)
            + ",\"theme\":" + jq(t.theme)
            + ",\"tagsText\":" + jq(tags_text(t.tags))
            + ",\"preferencesText\":"
            + jq(preferences_text(t.preferences)) + "}";
    }
    j += "],\"sessions\":[";
    first = true;
    for (const Session& s : h->store.sessions()) {
        if (!first) j += ",";
        first = false;
        const auto profile = h->store.find_profile(s.profile_id);
        j += "{\"id\":" + jq(s.id)
            + ",\"profileId\":" + jq(s.profile_id)
            + ",\"profileName\":"
            + jq(profile ? profile->display_name : std::string())
            + ",\"startedAt\":" + jq(s.started_at)
            + ",\"lastSeenAt\":" + jq(s.last_seen_at) + "}";
    }
    j += "],\"preview\":{";
    j += "\"valid\":"
        + std::string(h->preview_valid ? "true" : "false");
    j += ",\"profileId\":" + jq(h->preview_profile);
    j += ",\"encodedBytes\":"
        + std::to_string(h->preview_valid
                             ? h->preview_encoded.size() : 0);
    j += ",\"header\":"
        + jq(h->preview_valid ? std::string("LUMEN-PROFILE-2")
                              : std::string());
    j += ",\"decodedOk\":"
        + std::string(h->preview_valid && h->preview_decoded_ok
                          ? "true" : "false");
    const UserStats st = h->store.stats();
    j += "},\"lockedCount\":" + std::to_string(st.locked)
       + ",\"favoriteCount\":" + std::to_string(st.favorites)
       + ",\"issueCount\":" + std::to_string(st.issue_count)
       + ",\"exportBytes\":" + std::to_string(state.size())
       + ",\"encodedBytes\":" + std::to_string(state.size())
       + ",\"registryOrder\":[";
    { bool f = true;
      for (const std::string& id : h->store.registry_order()) {
          if (!f) j += ",";
          f = false; j += jq(id); } }
    j += "],\"diagnostics\":[";
    { bool f = true;
      for (const std::string& d : st.diagnostics) {
          if (!f) j += ",";
          f = false; j += jq(d); } }
    j += "],\"batch\":{\"valid\":"
       + std::string(h->batch_valid ? "true" : "false")
       + ",\"changed\":" + std::to_string(h->batch.changed)
       + ",\"locked\":" + std::to_string(h->batch.locked)
       + ",\"missing\":" + std::to_string(h->batch.missing)
       + ",\"skipped\":" + std::to_string(h->batch.skipped) + "}"
       + ",\"importResult\":{\"valid\":"
       + std::string(h->import_valid ? "true" : "false")
       + ",\"added\":" + std::to_string(h->import_result.added)
       + ",\"replaced\":" + std::to_string(h->import_result.replaced)
       + ",\"renamed\":" + std::to_string(h->import_result.renamed)
       + ",\"skipped\":" + std::to_string(h->import_result.skipped) + "}"
       + ",\"reportText\":" + jq(h->report_text)
       + ",\"previewText\":" + jq(h->preview_text)
       + ",\"teachAccepted\":" + std::to_string(h->teach.accepted)
       + ",\"teachRejected\":" + std::to_string(h->teach.rejected)
       + ",\"teachEdited\":" + std::to_string(h->teach.edited)
       + ",\"savedSearches\":[";
    { bool f = true;
      for (const auto& e : h->saved_searches) {
          if (!f) j += ",";
          f = false; j += jq(e.first); } }
    j += "],\"proposal\":{\"valid\":"
       + std::string(h->proposal.valid ? "true" : "false")
       + ",\"score\":" + std::to_string(h->proposal.score)
       + ",\"rationale\":" + jq(h->proposal.rationale)
       + ",\"explain\":" + jq(h->proposal.explain)
       + ",\"profile\":{\"id\":" + jq(h->proposal.profile.id)
       + ",\"displayName\":" + jq(h->proposal.profile.display_name)
       + ",\"locale\":" + jq(h->proposal.profile.locale)
       + ",\"theme\":" + jq(h->proposal.profile.theme)
       + ",\"tagsText\":" + jq(tags_text(h->proposal.profile.tags))
       + "}}}";
    return copy_out(j, out, cap);
}

int lumen_userdata_encode(const lumen_userdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    return copy_out(h->store.export_data(), out, cap);
}
int lumen_userdata_decode(lumen_userdata* h, const char* data) {
    if (h == nullptr || data == nullptr) return 0;
    std::string error;
    return h->finish(h->store.import_data(data, &error), error,
                     "invalid userdata state");
}
const char* lumen_userdata_last_error(const lumen_userdata* h) {
    return h == nullptr ? "null handle" : h->last_error.c_str();
}

// ---- Depth C API (append-only) ----
int lumen_userdata_set_locked(lumen_userdata* h, const char* id, int value) {
    if (h == nullptr) return 0;
    std::string error;
    return h->finish(h->store.set_locked(trim(str(id)), value != 0, &error),
                     error, "core refused lock change");
}
int lumen_userdata_set_favorite(lumen_userdata* h, const char* id, int value) {
    if (h == nullptr) return 0;
    std::string error;
    return h->finish(h->store.set_favorite(trim(str(id)), value != 0, &error),
                     error, "core refused favorite change");
}
int lumen_userdata_set_note(lumen_userdata* h, const char* id, const char* note) {
    if (h == nullptr) return 0;
    std::string error;
    return h->finish(h->store.set_note(trim(str(id)), str(note), &error),
                     error, "core refused note change");
}
int lumen_userdata_move_profile(lumen_userdata* h, const char* id, int new_index) {
    if (h == nullptr || new_index < 0) return h ? h->fail("index out of range") : 0;
    std::string error;
    return h->finish(h->store.move(trim(str(id)),
                     static_cast<std::size_t>(new_index), &error),
                     error, "core refused move");
}
int lumen_userdata_rename_profile(lumen_userdata* h, const char* id, const char* new_id) {
    if (h == nullptr) return 0;
    std::string error;
    return h->finish(h->store.rename_id(trim(str(id)), trim(str(new_id)), &error),
                     error, "core refused rename");
}
int lumen_userdata_duplicate_profile(lumen_userdata* h, const char* id, const char* new_id) {
    if (h == nullptr) return 0;
    std::string error;
    return h->finish(bool(h->store.duplicate(trim(str(id)), trim(str(new_id)), &error)),
                     error, "core refused duplicate");
}
int lumen_userdata_batch(lumen_userdata* h, const char* op, const char* ids,
                         const char* value_text, int value_int) {
    if (h == nullptr) return 0;
    std::vector<std::string> list;
    for (const std::string& part : parse_tags(ids))
        if (!part.empty()) list.push_back(part);
    std::string error;
    h->batch = h->store.batch(list, trim(str(op)), str(value_text), value_int, &error);
    h->batch_valid = h->batch.valid;
    if (!h->batch.valid) return h->fail(error.empty() ? "batch refused" : error);
    h->preview_valid = false;
    return h->ok();
}
int lumen_userdata_report(lumen_userdata* h, int format_idx) {
    if (h == nullptr) return 0;
    std::string error;
    const auto text = h->store.report(format_idx, &error);
    if (!text) return h->fail(error.empty() ? "report refused" : error);
    h->report_text = *text;
    return h->ok();
}
int lumen_userdata_import_policy(lumen_userdata* h, const char* encoded, int policy_idx) {
    if (h == nullptr || encoded == nullptr) return 0;
    if (policy_idx < 0 || policy_idx > 3) return h->fail("policy out of range");
    std::string error;
    const bool done = h->store.import_policy(
        encoded, static_cast<ImportPolicy>(policy_idx),
        &h->import_result, &error);
    h->import_valid = done;
    return h->finish(done, error, "invalid userdata data");
}
int lumen_userdata_search_filters(lumen_userdata* h, const char* text,
                                  const char* locale, const char* tag,
                                  int sort_idx, int descending,
                                  int favorites_only, int locked_only,
                                  int has_sessions_only) {
    if (h == nullptr) return 0;
    if (sort_idx < 0 || sort_idx > 5) return h->fail("sort_idx out of range");
    ProfileFilter filter;
    filter.text = str(text); filter.locale = trim(str(locale));
    filter.tag = trim(str(tag));
    filter.favorites_only = favorites_only != 0;
    filter.locked_only = locked_only != 0;
    filter.has_sessions_only = has_sessions_only != 0;
    h->filter = std::move(filter);
    h->sort = static_cast<ProfileSort>(sort_idx);
    h->descending = descending != 0;
    return h->ok();
}
int lumen_userdata_add_template_from_profile(lumen_userdata* h,
                                             const char* template_id,
                                             const char* name,
                                             const char* profile_id) {
    if (h == nullptr) return 0;
    std::string error;
    return h->finish(h->store.add_template_from_profile(
                         trim(str(template_id)), str(name),
                         trim(str(profile_id)), &error),
                     error, "core refused template creation");
}
int lumen_userdata_rename_template(lumen_userdata* h, const char* template_id,
                                   const char* new_name) {
    if (h == nullptr) return 0;
    std::string error;
    return h->finish(h->store.rename_template(trim(str(template_id)),
                                              str(new_name), &error),
                     error, "core refused template rename");
}
int lumen_userdata_instantiate_template(lumen_userdata* h,
                                        const char* template_id,
                                        const char* profile_id,
                                        const char* display_name) {
    if (h == nullptr) return 0;
    std::string error;
    return h->finish(h->store.instantiate_template(
                         trim(str(template_id)), trim(str(profile_id)),
                         str(display_name), nullptr, &error),
                     error, "core refused template instantiate");
}
int lumen_userdata_save_search(lumen_userdata* h, const char* name) {
    if (h == nullptr) return 0;
    const std::string key = trim(str(name));
    if (key.empty()) return h->fail("saved search name is required");
    h->saved_searches[key] = h->filter;
    h->saved_sort[key] = static_cast<int>(h->sort);
    return h->ok();
}
int lumen_userdata_apply_saved_search(lumen_userdata* h, const char* name) {
    if (h == nullptr) return 0;
    const auto it = h->saved_searches.find(trim(str(name)));
    if (it == h->saved_searches.end()) return h->fail("saved search not found");
    h->filter = it->second;
    h->sort = static_cast<ProfileSort>(h->saved_sort[it->first]);
    return h->ok();
}
int lumen_userdata_delete_saved_search(lumen_userdata* h, const char* name) {
    if (h == nullptr) return 0;
    const std::string key = trim(str(name));
    if (!h->saved_searches.erase(key)) return h->fail("saved search not found");
    h->saved_sort.erase(key);
    return h->ok();
}
int lumen_userdata_propose(lumen_userdata* h, const char* purpose,
                           const char* tags, int favorite, const char* locale) {
    if (h == nullptr) return 0;
    ProfileRequest request;
    request.purpose = str(purpose);
    request.tags = parse_tags(tags);
    request.favorite = favorite != 0;
    request.locale = trim(str(locale));
    h->proposal = propose_profile(h->store, request, h->teach);
    h->preview_text.clear();
    if (!h->proposal.valid)
        return h->fail(h->proposal.rationale.empty()
                           ? "no proposal available" : h->proposal.rationale);
    return h->ok();
}
int lumen_userdata_preview_proposal(lumen_userdata* h, const char* profile_id) {
    if (h == nullptr) return 0;
    if (!h->proposal.valid) return h->fail("no AI proposal to preview");
    Profile candidate = h->proposal.profile;
    const std::string wanted = trim(str(profile_id));
    if (!wanted.empty()) candidate.id = wanted;
    h->preview_text = preview_profile(h->store, candidate);
    return h->ok();
}
int lumen_userdata_apply_proposal(lumen_userdata* h, const char* profile_id) {
    if (h == nullptr) return 0;
    if (!h->proposal.valid) return h->fail("no AI proposal to apply");
    Profile candidate = h->proposal.profile;
    const std::string wanted = trim(str(profile_id));
    if (!wanted.empty()) candidate.id = wanted;
    if (h->store.find_profile(candidate.id))
        return h->fail("profile already exists: " + candidate.id);
    std::string error;
    // Validated intent only: no login, no credential, no session.
    const bool done = h->store.put_profile(candidate, &error);
    if (done) { h->proposal.valid = false; h->preview_text.clear(); }
    return h->finish(done, error, "core refused the AI proposal");
}
int lumen_userdata_teach(lumen_userdata* h, int mode) {
    if (h == nullptr) return 0;
    if (mode < 0 || mode > 2) return h->fail("teach mode out of range");
    if (mode == 0) ++h->teach.accepted;
    else if (mode == 2) ++h->teach.edited;
    else {
        ++h->teach.rejected;
        if (h->proposal.valid) {
            h->teach.rejected_signatures.push_back(
                profile_signature(h->proposal.profile));
            h->proposal.valid = false;
        }
    }
    return h->ok();
}
int lumen_userdata_export_data(const lumen_userdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    return copy_out(h->store.export_data(), out, cap);
}

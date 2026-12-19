#include "lumen/tcdata/tcdata_c.h"
#include "lumen/tcdata/tcdata.hpp"

#include <algorithm>
#include <map>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using namespace lumen::tcdata;

int lumen_tcdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    CueRegistry registry(profile_preset(ProfilePreset::Ntsc2997Drop));
    std::string error;
    registry.add(cue_template(CueTemplatePreset::Opening, "open"), &error);
    registry.add(cue_template(CueTemplatePreset::Finale, "finale"), &error);
    CueFilter filter; filter.enabled = true;
    auto enabled = registry.query(filter);
    auto encoded = registry.export_text();
    CueRegistry restored;
    bool codec = restored.import_text(encoded, &error) && restored.export_text() == encoded;
    out[0]=static_cast<double>(registry.size());
    out[1]=static_cast<double>(enabled.size());
    out[2]=static_cast<double>(registry.profile().fps_num);
    out[3]=static_cast<double>(registry.profile().fps_den);
    out[4]=registry.profile().drop_frame?1.0:0.0;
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

std::vector<std::string> split_csv(const char* text) {
    std::vector<std::string> parts;
    std::string cur;
    const std::string all = str(text);
    for (std::size_t i = 0; i <= all.size(); ++i) {
        if (i == all.size() || all[i] == ',') {
            std::string part = trim(cur);
            if (!part.empty()) parts.push_back(part);
            cur.clear();
        } else {
            cur.push_back(all[i]);
        }
    }
    return parts;
}
std::string join(const std::vector<std::string>& parts,
                 const std::string& sep) {
    std::string out;
    for (const auto& p : parts) {
        if (!out.empty()) out += sep;
        out += p;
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

struct lumen_tcdata {
    CueRegistry registry;
    CueFilter filter;
    SortField sort_by = SortField::Timecode;
    bool descending = false;
    std::string last_error;
    struct SavedSearch { CueFilter filter; SortField sort;
                         bool descending; };
    std::map<std::string, SavedSearch> saved_searches;
    CueProposal proposal;
    std::string preview_text;
    TeachFeedback teach;
    BatchResult batch;
    ImportResult import_result;
    std::string report_text;

    lumen_tcdata()
        : registry(profile_preset(ProfilePreset::Ntsc2997Drop)) {
        // Seed demo, labelled: registry data only, no TC source read.
        std::string error;
        registry.add({"open", "Opening (demo)", {0, 0, 0, 0}, true,
                      {"opening", "demo"}}, &error);
        registry.add({"house", "House half (demo)", {0, 0, 30, 15}, false,
                      {"house", "demo"}}, &error);
        registry.add({"intermission", "Intermission (demo)", {0, 30, 0, 0},
                      true, {"intermission", "demo"}}, &error);
        registry.add({"finale", "Finale (demo)", {1, 0, 0, 0}, true,
                      {"finale", "demo"}}, &error);
        registry.set_favorite("open", true, &error);
        registry.set_favorite("finale", true, &error);
        registry.set_note("house", "demo note", &error);
    }

    int fail(const std::string& message) {
        last_error = message;
        return 0;
    }
    int ok() {
        last_error.clear();
        return 1;
    }
};

lumen_tcdata* lumen_tcdata_create(void) { return new lumen_tcdata(); }
void lumen_tcdata_destroy(lumen_tcdata* handle) { delete handle; }

int lumen_tcdata_set_profile_preset(lumen_tcdata* h, const char* name) {
    if (h == nullptr) return 0;
    EncodeProfile profile;
    if (!profile_preset(trim(str(name)), profile))
        return h->fail("unknown profile preset");
    std::string error;
    if (!h->registry.set_profile(profile, &error))
        return h->fail(error.empty() ? "core refused the profile" : error);
    return h->ok();
}
int lumen_tcdata_set_profile(lumen_tcdata* h, int fps_num, int fps_den,
                             int drop_frame) {
    if (h == nullptr) return 0;
    if (fps_num < 0 || fps_den < 0)
        return h->fail("frame rate must be positive");
    EncodeProfile profile{static_cast<std::uint32_t>(fps_num),
                          static_cast<std::uint32_t>(fps_den),
                          drop_frame != 0};
    std::string error;
    if (!h->registry.set_profile(profile, &error))
        return h->fail(error.empty() ? "core refused the profile" : error);
    return h->ok();
}
int lumen_tcdata_set_cue(lumen_tcdata* h, const char* id, const char* label,
                         const char* timecode_text, int enabled,
                         const char* tags_csv) {
    if (h == nullptr) return 0;
    Cue cue;
    cue.id = trim(str(id));
    cue.label = str(label);
    cue.enabled = enabled != 0;
    cue.tags = split_csv(tags_csv);
    if (const Cue* existing = h->registry.find(cue.id)) {
        cue.locked = existing->locked;
        cue.favorite = existing->favorite;
        cue.note = existing->note;
    }
    std::string error;
    if (!decode_timecode(trim(str(timecode_text)), h->registry.profile(),
                         cue.timecode, &error))
        return h->fail(error.empty() ? "invalid timecode" : error);
    if (!h->registry.upsert(std::move(cue), &error))
        return h->fail(error.empty() ? "core refused the cue" : error);
    return h->ok();
}
int lumen_tcdata_remove_cue(lumen_tcdata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string cid = trim(str(id));
    const Cue* existing = h->registry.find(cid);
    if (!h->registry.erase(cid))
        return h->fail(existing && existing->locked
                           ? "cue is locked (unlock first)"
                           : "cue not found");
    return h->ok();
}
int lumen_tcdata_apply_template(lumen_tcdata* h, const char* template_name,
                                const char* id) {
    if (h == nullptr) return 0;
    const std::string name = trim(str(template_name));
    if (h->registry.find_template(name) != nullptr) {
        std::string error;
        if (!h->registry.apply_user_template(name, trim(str(id)), &error))
            return h->fail(error.empty() ? "core refused the template" : error);
        return h->ok();
    }
    constexpr CueTemplatePreset presets[] = {CueTemplatePreset::Opening,
                                            CueTemplatePreset::Intermission,
                                            CueTemplatePreset::Finale};
    for (const auto preset : presets) {
        if (name == cue_template_name(preset)) {
            std::string error;
            if (!h->registry.add(cue_template(preset, trim(str(id))), &error))
                return h->fail(error.empty() ? "core refused the template"
                                             : error);
            return h->ok();
        }
    }
    return h->fail("unknown cue template");
}
int lumen_tcdata_import_text(lumen_tcdata* h, const char* encoded) {
    if (h == nullptr || encoded == nullptr) return 0;
    std::string error;
    if (!h->registry.import_text(encoded, &error))
        return h->fail(error.empty() ? "invalid tcdata codec" : error);
    return h->ok();
}
int lumen_tcdata_search(lumen_tcdata* h, const char* text, int enabled_idx,
                        const char* from_text, const char* through_text,
                        const char* tags_csv, int sort_idx, int descending) {
    if (h == nullptr) return 0;
    if (enabled_idx < -1 || enabled_idx > 1)
        return h->fail("enabled_idx out of range");
    if (sort_idx < 0 || sort_idx > 4)
        return h->fail("sort_idx out of range");
    CueFilter filter;
    filter.text = str(text);
    if (enabled_idx >= 0) filter.enabled = enabled_idx == 1;
    filter.tags_any = split_csv(tags_csv);
    std::string error;
    const std::string from = trim(str(from_text));
    if (!from.empty()) {
        Timecode tc;
        if (!decode_timecode(from, h->registry.profile(), tc, &error))
            return h->fail(error.empty() ? "invalid from timecode" : error);
        filter.from = tc;
    }
    const std::string through = trim(str(through_text));
    if (!through.empty()) {
        Timecode tc;
        if (!decode_timecode(through, h->registry.profile(), tc, &error))
            return h->fail(error.empty() ? "invalid through timecode" : error);
        filter.through = tc;
    }
    h->filter = std::move(filter);
    h->sort_by = static_cast<SortField>(sort_idx);
    h->descending = descending != 0;
    return h->ok();
}

int lumen_tcdata_state_json(const lumen_tcdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    const std::string state = h->registry.export_text();
    CueRegistry restored;
    std::string error;
    const bool codec_ok = restored.import_text(state, &error)
        && restored.export_text() == state;
    CueFilter enabled_filter;
    enabled_filter.enabled = true;
    const auto shown = h->registry.query(
        h->filter, h->sort_by,
        h->descending ? SortDirection::Descending : SortDirection::Ascending);
    const EncodeProfile& profile = h->registry.profile();
    std::string preset_name = "custom";
    constexpr ProfilePreset presets[] = {
        ProfilePreset::Film24,       ProfilePreset::Pal25,
        ProfilePreset::Ntsc30,       ProfilePreset::Ntsc2997,
        ProfilePreset::Ntsc2997Drop, ProfilePreset::Film60};
    for (const auto preset : presets) {
        if (profile_preset(preset) == profile)
            preset_name = std::string(profile_preset_name(preset));
    }

    std::string j = "{";
    j += "\"cueCount\":" + std::to_string(h->registry.size());
    j += ",\"enabledCount\":"
       + std::to_string(h->registry.query(enabled_filter).size());
    j += ",\"shownCues\":" + std::to_string(shown.size());
    j += ",\"fpsNum\":" + std::to_string(profile.fps_num);
    j += ",\"fpsDen\":" + std::to_string(profile.fps_den);
    j += ",\"dropFrame\":" + std::string(profile.drop_frame ? "true" : "false");
    j += ",\"presetName\":" + jq(preset_name);
    j += ",\"profileEncoded\":" + jq(encode_profile(profile));
    j += ",\"stateBytes\":" + std::to_string(state.size());
    j += ",\"codecOk\":" + std::string(codec_ok ? "true" : "false");
    j += ",\"txOff\":true,\"noDevice\":true";
    const TcStats stats = h->registry.stats();
    j += ",\"templateCount\":" + std::to_string(stats.templates);
    j += ",\"lockedCount\":" + std::to_string(stats.locked);
    j += ",\"favoriteCount\":" + std::to_string(stats.favorites);
    j += ",\"issueCount\":" + std::to_string(stats.issue_count);
    j += ",\"teachAccepted\":" + std::to_string(h->teach.accepted);
    j += ",\"teachRejected\":" + std::to_string(h->teach.rejected);
    j += ",\"teachEdited\":" + std::to_string(h->teach.edited);
    j += ",\"diagnostics\":[";
    { bool f = true;
      for (const auto& d : stats.diagnostics) {
          if (!f) j += ",";
          f = false; j += jq(d); } }
    j += "],\"registryOrder\":[";
    { bool f = true;
      for (const auto& id : h->registry.registry_order()) {
          if (!f) j += ",";
          f = false; j += jq(id); } }
    j += "],\"batch\":{\"changed\":" + std::to_string(h->batch.changed)
       + ",\"locked\":" + std::to_string(h->batch.locked)
       + ",\"missing\":" + std::to_string(h->batch.missing)
       + ",\"skipped\":" + std::to_string(h->batch.skipped)
       + ",\"valid\":" + (h->batch.valid ? "true" : "false") + "}";
    j += ",\"importResult\":{\"added\":" + std::to_string(h->import_result.added)
       + ",\"replaced\":" + std::to_string(h->import_result.replaced)
       + ",\"renamed\":" + std::to_string(h->import_result.renamed)
       + ",\"skipped\":" + std::to_string(h->import_result.skipped)
       + ",\"valid\":" + (h->import_result.valid ? "true" : "false") + "}";
    j += ",\"reportText\":" + jq(h->report_text);
    j += ",\"savedSearches\":[";
    { bool f = true;
      for (const auto& [name, saved] : h->saved_searches) {
          static_cast<void>(saved);
          if (!f) j += ",";
          f = false; j += jq(name); } }
    j += "],\"proposal\":{";
    j += "\"valid\":" + std::string(h->proposal.valid ? "true" : "false");
    if (h->proposal.valid) {
        std::string ptc;
        encode_timecode(h->proposal.cue.timecode, profile, ptc);
        j += ",\"score\":" + std::to_string(h->proposal.score);
        j += ",\"rationale\":" + jq(h->proposal.rationale);
        j += ",\"explain\":" + jq(h->proposal.explain);
        j += ",\"preview\":" + jq(h->preview_text);
        j += ",\"cue\":{\"id\":" + jq(h->proposal.cue.id)
           + ",\"label\":" + jq(h->proposal.cue.label)
           + ",\"timecode\":" + jq(ptc)
           + ",\"enabled\":" + (h->proposal.cue.enabled ? "true" : "false")
           + ",\"favorite\":" + (h->proposal.cue.favorite ? "true" : "false")
           + ",\"tagsText\":" + jq(join(h->proposal.cue.tags, ","))
           + ",\"note\":" + jq(h->proposal.cue.note) + "}";
    }
    j += "}";
    j += ",\"stateExport\":" + jq(state);
    j += ",\"presets\":[";
    bool first = true;
    for (const auto preset : presets) {
        if (!first) j += ",";
        first = false;
        const EncodeProfile p = profile_preset(preset);
        j += "{\"name\":" + jq(std::string(profile_preset_name(preset)))
           + ",\"fpsNum\":" + std::to_string(p.fps_num)
           + ",\"fpsDen\":" + std::to_string(p.fps_den)
           + ",\"dropFrame\":" + (p.drop_frame ? "true" : "false") + "}";
    }
    j += "],\"templates\":[";
    constexpr CueTemplatePreset templates[] = {CueTemplatePreset::Opening,
                                               CueTemplatePreset::Intermission,
                                               CueTemplatePreset::Finale};
    first = true;
    for (const auto preset : templates) {
        if (!first) j += ",";
        first = false;
        const Cue cue = cue_template(preset, "template");
        std::string tc;
        encode_timecode(cue.timecode, profile, tc);
        j += "{\"name\":" + jq(std::string(cue_template_name(preset)))
           + ",\"id\":" + jq(std::string(cue_template_name(preset)))
           + ",\"kind\":\"preset\""
           + ",\"label\":" + jq(cue.label)
           + ",\"enabled\":true,\"locked\":false,\"favorite\":false"
           + ",\"note\":\"\""
           + ",\"tagsText\":" + jq(join(cue.tags, ","))
           + ",\"timecode\":" + jq(tc) + "}";
    }
    for (const auto& tpl : h->registry.templates()) {
        j += ",";
        std::string tc;
        encode_timecode(tpl.timecode, profile, tc);
        j += "{\"name\":" + jq(tpl.name) + ",\"id\":" + jq(tpl.id)
           + ",\"kind\":\"user\""
           + ",\"label\":" + jq(tpl.label)
           + ",\"enabled\":" + (tpl.enabled ? "true" : "false")
           + ",\"locked\":" + (tpl.locked ? "true" : "false")
           + ",\"favorite\":" + (tpl.favorite ? "true" : "false")
           + ",\"note\":" + jq(tpl.note)
           + ",\"tagsText\":" + jq(join(tpl.tags, ","))
           + ",\"timecode\":" + jq(tc) + "}";
    }
    j += "],\"cues\":[";
    first = true;
    for (const auto& cue : shown) {
        if (!first) j += ",";
        first = false;
        std::string tc;
        encode_timecode(cue.timecode, profile, tc);
        j += "{\"id\":" + jq(cue.id) + ",\"label\":" + jq(cue.label)
           + ",\"timecode\":" + jq(tc)
           + ",\"enabled\":" + (cue.enabled ? "true" : "false")
           + ",\"locked\":" + (cue.locked ? "true" : "false")
           + ",\"favorite\":" + (cue.favorite ? "true" : "false")
           + ",\"note\":" + jq(cue.note)
           + ",\"tagsText\":" + jq(join(cue.tags, ",")) + "}";
    }
    j += "]}";
    return copy_out(j, out, cap);
}

int lumen_tcdata_encode(const lumen_tcdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    return copy_out(h->registry.export_text(), out, cap);
}
int lumen_tcdata_decode(lumen_tcdata* h, const char* data) {
    if (h == nullptr || data == nullptr) return 0;
    std::string error;
    if (!h->registry.import_text(data, &error))
        return h->fail(error.empty() ? "invalid tcdata state" : error);
    return h->ok();
}
const char* lumen_tcdata_last_error(const lumen_tcdata* h) {
    return h == nullptr ? "null handle" : h->last_error.c_str();
}

// ---- depth (S23.91) -------------------------------------------------
int lumen_tcdata_request_output(lumen_tcdata* h, int enabled) {
    if (h == nullptr) return 0;
    if (enabled != 0)
        return h->fail("output blocked: no timecode device, "
                       "no cue fired, TX OFF (interlock)");
    return h->ok();
}
int lumen_tcdata_set_locked(lumen_tcdata* h, const char* id, int value) {
    if (h == nullptr) return 0;
    std::string error;
    if (!h->registry.set_locked(trim(str(id)), value != 0, &error))
        return h->fail(error);
    return h->ok();
}
int lumen_tcdata_set_favorite(lumen_tcdata* h, const char* id, int value) {
    if (h == nullptr) return 0;
    std::string error;
    if (!h->registry.set_favorite(trim(str(id)), value != 0, &error))
        return h->fail(error);
    return h->ok();
}
int lumen_tcdata_set_note(lumen_tcdata* h, const char* id, const char* note) {
    if (h == nullptr) return 0;
    std::string error;
    if (!h->registry.set_note(trim(str(id)), str(note), &error))
        return h->fail(error);
    return h->ok();
}
int lumen_tcdata_set_tags(lumen_tcdata* h, const char* id,
                          const char* tags_csv) {
    if (h == nullptr) return 0;
    std::string error;
    if (!h->registry.set_tags(trim(str(id)), split_csv(tags_csv), &error))
        return h->fail(error);
    return h->ok();
}
int lumen_tcdata_move_cue(lumen_tcdata* h, const char* id, int new_index) {
    if (h == nullptr) return 0;
    if (new_index < 0) return h->fail("index out of range");
    std::string error;
    if (!h->registry.move_cue(trim(str(id)),
                              static_cast<std::size_t>(new_index), &error))
        return h->fail(error);
    return h->ok();
}
int lumen_tcdata_rename_cue(lumen_tcdata* h, const char* id,
                            const char* new_id) {
    if (h == nullptr) return 0;
    std::string error;
    if (!h->registry.rename_cue(trim(str(id)), trim(str(new_id)), &error))
        return h->fail(error);
    return h->ok();
}
int lumen_tcdata_duplicate_cue(lumen_tcdata* h, const char* id,
                               const char* new_id) {
    if (h == nullptr) return 0;
    std::string error;
    if (!h->registry.duplicate_cue(trim(str(id)), trim(str(new_id)), &error))
        return h->fail(error);
    return h->ok();
}
int lumen_tcdata_set_template(lumen_tcdata* h, const char* id,
                              const char* name, const char* label,
                              const char* timecode_text, int enabled,
                              const char* tags_csv) {
    if (h == nullptr) return 0;
    CueTemplate tpl;
    tpl.id = trim(str(id)); tpl.name = str(name); tpl.label = str(label);
    tpl.enabled = enabled != 0; tpl.tags = split_csv(tags_csv);
    if (const CueTemplate* existing = h->registry.find_template(tpl.id)) {
        tpl.locked = existing->locked;
        tpl.favorite = existing->favorite;
        tpl.note = existing->note;
    }
    std::string error;
    if (!decode_timecode(trim(str(timecode_text)), h->registry.profile(),
                         tpl.timecode, &error))
        return h->fail(error.empty() ? "invalid timecode" : error);
    if (!h->registry.upsert_template(std::move(tpl), &error))
        return h->fail(error);
    return h->ok();
}
int lumen_tcdata_remove_template(lumen_tcdata* h, const char* id) {
    if (h == nullptr) return 0;
    std::string error;
    if (!h->registry.erase_template(trim(str(id)), &error))
        return h->fail(error);
    return h->ok();
}
int lumen_tcdata_rename_template(lumen_tcdata* h, const char* id,
                                 const char* new_name) {
    if (h == nullptr) return 0;
    std::string error;
    if (!h->registry.rename_template(trim(str(id)), str(new_name), &error))
        return h->fail(error);
    return h->ok();
}
int lumen_tcdata_add_template_from_cue(lumen_tcdata* h,
                                       const char* template_id,
                                       const char* name, const char* cue_id) {
    if (h == nullptr) return 0;
    std::string error;
    if (!h->registry.add_template_from_cue(trim(str(template_id)), str(name),
                                           trim(str(cue_id)), &error))
        return h->fail(error);
    return h->ok();
}
int lumen_tcdata_batch(lumen_tcdata* h, const char* op, const char* ids_csv,
                       const char* value_text, int value_int) {
    if (h == nullptr) return 0;
    std::string error;
    h->batch = h->registry.batch_cues(split_csv(ids_csv), trim(str(op)),
                                      str(value_text), value_int, &error);
    if (!h->batch.valid) return h->fail(error);
    return h->ok();
}
int lumen_tcdata_report(lumen_tcdata* h, int format) {
    if (h == nullptr) return 0;
    std::string error;
    auto report = h->registry.report(format, &error);
    if (!report) return h->fail(error);
    h->report_text = *report;
    return h->ok();
}
int lumen_tcdata_import_policy(lumen_tcdata* h, const char* data, int policy) {
    if (h == nullptr || data == nullptr) return 0;
    if (policy < 0 || policy > 3) return h->fail("import policy out of range");
    std::string error;
    if (!h->registry.import_policy(data, static_cast<ImportPolicy>(policy),
                                   &h->import_result, &error))
        return h->fail(error);
    return h->ok();
}
int lumen_tcdata_search_filters(lumen_tcdata* h, const char* text,
                                int enabled_idx, const char* from_text,
                                const char* through_text,
                                const char* tags_csv, int sort_idx,
                                int descending, int favorites_only,
                                int locked_only) {
    if (!lumen_tcdata_search(h, text, enabled_idx, from_text, through_text,
                             tags_csv, sort_idx, descending))
        return 0;
    h->filter.favorites_only = favorites_only != 0;
    h->filter.locked_only = locked_only != 0;
    return h->ok();
}
int lumen_tcdata_save_search(lumen_tcdata* h, const char* name) {
    if (h == nullptr) return 0;
    const std::string key = trim(str(name));
    if (key.empty()) return h->fail("saved search name must not be empty");
    h->saved_searches[key] = {h->filter, h->sort_by, h->descending};
    return h->ok();
}
int lumen_tcdata_apply_saved_search(lumen_tcdata* h, const char* name) {
    if (h == nullptr) return 0;
    const auto found = h->saved_searches.find(trim(str(name)));
    if (found == h->saved_searches.end())
        return h->fail("saved search not found");
    h->filter = found->second.filter;
    h->sort_by = found->second.sort;
    h->descending = found->second.descending;
    return h->ok();
}
int lumen_tcdata_delete_saved_search(lumen_tcdata* h, const char* name) {
    if (h == nullptr) return 0;
    if (!h->saved_searches.erase(trim(str(name))))
        return h->fail("saved search not found");
    return h->ok();
}
int lumen_tcdata_propose(lumen_tcdata* h, const char* purpose,
                         const char* tags_csv, int favorite) {
    if (h == nullptr) return 0;
    CueRequest request;
    request.purpose = str(purpose);
    request.tags = split_csv(tags_csv);
    request.favorite = favorite != 0;
    h->proposal = propose_cue(h->registry, request, h->teach);
    h->preview_text = preview_cue(h->registry, h->proposal.cue);
    if (!h->proposal.valid) return h->fail("proposal invalid at profile");
    return h->ok();
}
int lumen_tcdata_preview_proposal(lumen_tcdata* h, const char* cue_id) {
    if (h == nullptr) return 0;
    if (!h->proposal.valid) return h->fail("no proposal to preview");
    Cue candidate = h->proposal.cue;
    const std::string cid = trim(str(cue_id));
    if (!cid.empty()) candidate.id = cid;
    h->preview_text = preview_cue(h->registry, candidate);
    return h->ok();
}
int lumen_tcdata_apply_proposal(lumen_tcdata* h, const char* cue_id) {
    if (h == nullptr) return 0;
    if (!h->proposal.valid) return h->fail("no proposal to apply");
    Cue cue = h->proposal.cue;
    const std::string cid = trim(str(cue_id));
    if (!cid.empty()) cue.id = cid;
    cue.locked = false;
    std::string error;
    if (!h->registry.add(std::move(cue), &error))
        return h->fail(error.empty() ? "core refused the proposal" : error);
    return h->ok();
}
int lumen_tcdata_teach(lumen_tcdata* h, int mode) {
    if (h == nullptr) return 0;
    if (!h->proposal.valid) return h->fail("no proposal for teach feedback");
    if (mode == 0) ++h->teach.accepted;
    else if (mode == 1) {
        ++h->teach.rejected;
        h->teach.rejected_signatures.push_back(cue_signature(h->proposal.cue));
    } else if (mode == 2) ++h->teach.edited;
    else return h->fail("teach mode out of range");
    return h->ok();
}
int lumen_tcdata_export_data(const lumen_tcdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    return copy_out(h->registry.export_text(), out, cap);
}

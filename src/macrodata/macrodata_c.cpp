// C ABI over lumen::macrodata (S26.91) for the Macrodata QML bridge.
// Stateful handle; every intent is validated by the core Registry
// before it lands. Virtual data only: no macro/trigger is executed,
// TX OFF.
#include "lumen/macrodata/macrodata_c.h"
#include "lumen/macrodata/macrodata.hpp"

#include <algorithm>
#include <cstdio>
#include <map>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

using namespace lumen::macrodata;

struct lumen_macrodata {
    Registry registry;
    Query query;
    std::string profile_id = "show";
    std::string profile_name = "Demo Show";
    mutable std::string error;
    // Depth state (S26.91): AI teach/proposal, batch/import/report
    // results, saved searches. Virtual macros only, TX OFF.
    TeachFeedback teach;
    MacroProposal proposal;
    std::string preview_text;
    BatchResult batch_result;
    ImportResult import_result;
    std::string report_text;
    std::map<std::string, Query> saved_searches;
};

namespace {

std::string str_or_empty(const char* s) { return s ? s : ""; }

int fail(lumen_macrodata* h, std::string message) {
    if (h) h->error = std::move(message);
    return 0;
}

int copy_out(const std::string& text, char* out, int cap) {
    if (!out || cap <= 0) return 0;
    const std::size_t n =
        std::min<std::size_t>(text.size(), static_cast<std::size_t>(cap - 1));
    std::memcpy(out, text.data(), n);
    out[n] = '\0';
    return 1;
}

std::string json_escape(const std::string& s) {
    std::string r;
    for (char c : s) {
        switch (c) {
            case '"': r += "\\\""; break;
            case '\\': r += "\\\\"; break;
            case '\n': r += "\\n"; break;
            case '\r': r += "\\r"; break;
            case '\t': r += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", c);
                    r += buf;
                } else {
                    r += c;
                }
        }
    }
    return r;
}

std::string quoted(const std::string& s) {
    return "\"" + json_escape(s) + "\"";
}

Macro blackout_macro() {
    Macro macro;
    macro.id = "blackout";
    macro.name = "Blackout";
    macro.description = "Demo safety macro (data only)";
    macro.tags = {"safety"};
    macro.enabled = true;
    macro.triggers = {{"t1", "button", "go", true},
                      {"t2", "midi", "note36", true}};
    return macro;
}

Macro house_macro() {
    Macro macro;
    macro.id = "house-half";
    macro.name = "House Half";
    macro.description = "Demo house lights macro (data only)";
    macro.tags = {"house"};
    macro.enabled = false;
    macro.triggers = {{"t1", "key", "h", true}};
    return macro;
}

void seed(lumen_macrodata* h) {
    std::string error;
    { Macro seed_blackout = blackout_macro();
      seed_blackout.favorite = true;
      h->registry.add(seed_blackout, &error); }
    h->registry.add(house_macro(), &error);
    Macro flash;
    flash.id = "flash";
    flash.name = "Flash";
    flash.description = "Template flash macro";
    flash.tags = {"fx"};
    flash.enabled = true;
    flash.triggers = {{"t1", "button", "flash", true}};
    h->registry.add_template({"flash-template", "Flash", flash}, &error);
    Macro strobe;
    strobe.id = "strobe-hit";
    strobe.name = "Strobe Hit";
    strobe.description = "Template strobe macro (data only)";
    strobe.tags = {"fx", "strobe"};
    strobe.enabled = true;
    strobe.triggers = {{"t1", "beat", "bar", true}};
    h->registry.add_template({"strobe-template", "Strobe Hit", strobe},
                             &error);
    Profile live{"live", "Live", {blackout_macro()}};
    h->registry.add_preset({"live-preset", "Live", live}, &error);
}

std::vector<std::string> split_tags(const std::string& csv) {
    std::vector<std::string> tags;
    std::string cur;
    auto flush = [&]() {
        const auto b = cur.find_first_not_of(" \t");
        const auto e = cur.find_last_not_of(" \t");
        if (b != std::string::npos)
            tags.push_back(cur.substr(b, e - b + 1));
        cur.clear();
    };
    for (char c : csv) {
        if (c == ',') flush();
        else cur += c;
    }
    flush();
    return tags;
}

std::string esc_field(const std::string& v) {
    std::string out;
    for (char c : v) {
        switch (c) {
            case '%': out += "%25"; break;
            case ' ': out += "%20"; break;
            case '\n': out += "%0A"; break;
            case '\t': out += "%09"; break;
            case '\r': out += "%0D"; break;
            default: out += c;
        }
    }
    return out;
}
bool unesc_field(const std::string& v, std::string& out) {
    out.clear();
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (v[i] != '%') { out += v[i]; continue; }
        if (i + 2 >= v.size()) return false;
        auto hex = [](char c) {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            return -1;
        };
        int hi = hex(v[i + 1]), lo = hex(v[i + 2]);
        if (hi < 0 || lo < 0) return false;
        out += static_cast<char>((hi << 4) | lo);
        i += 2;
    }
    return true;
}
std::vector<std::string> split_space(const std::string& line) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (start <= line.size()) {
        std::size_t at = line.find(' ', start);
        if (at == std::string::npos) { parts.push_back(line.substr(start)); break; }
        parts.push_back(line.substr(start, at - start));
        start = at + 1;
    }
    return parts;
}
std::string macro_json(const Macro& m) {
    std::string s = "{\"id\":" + quoted(m.id) + ",\"name\":" + quoted(m.name) +
        ",\"description\":" + quoted(m.description) +
        ",\"enabled\":" + (m.enabled ? "true" : "false") +
        ",\"locked\":" + (m.locked ? "true" : "false") +
        ",\"favorite\":" + (m.favorite ? "true" : "false") +
        ",\"note\":" + quoted(m.note) + ",\"tags\":[";
    bool first = true;
    for (const auto& t : m.tags) {
        if (!first) s += ",";
        first = false;
        s += quoted(t);
    }
    s += "],\"triggers\":[";
    first = true;
    for (const auto& t : m.triggers) {
        if (!first) s += ",";
        first = false;
        s += "{\"id\":" + quoted(t.id) + ",\"type\":" + quoted(t.type) +
             ",\"value\":" + quoted(t.value) + ",\"enabled\":" +
             (t.enabled ? "true" : "false") + "}";
    }
    s += "]}";
    return s;
}
std::string snapshot_encode(const lumen_macrodata& h) {
    Profile profile = h.registry.export_profile(h.profile_id, h.profile_name);
    std::string codec;
    if (!encode_profile(profile, codec).ok) return {};
    std::string out = "LUMEN-MACRODATA-SNAPSHOT/2\n";
    out += "profile " + esc_field(codec) + "\n";
    for (const auto& t : h.registry.templates()) {
        Profile single{"template", t.name, {t.macro}};
        std::string one;
        if (!encode_profile(single, one).ok) return {};
        out += "template " + esc_field(t.id) + " " + esc_field(t.name) +
               " " + esc_field(one) + "\n";
    }
    out += "teach " + std::to_string(h.teach.accepted) + " " +
           std::to_string(h.teach.rejected) + " " +
           std::to_string(h.teach.edited) + " ";
    if (h.teach.rejected_signatures.empty()) out += "-\n";
    else {
        for (std::size_t i = 0; i < h.teach.rejected_signatures.size(); ++i) {
            if (i) out += ",";
            out += esc_field(h.teach.rejected_signatures[i]);
        }
        out += "\n";
    }
    for (const auto& [name, q] : h.saved_searches) {
        out += "saved-search " + esc_field(name) + " " + esc_field(q.text) +
               " " + esc_field(q.tag) + " " +
               std::to_string(q.enabled ? (*q.enabled ? 1 : 0) : -1) + " " +
               std::to_string(static_cast<int>(q.sort_by)) + " " +
               (q.ascending ? "1" : "0") + " " +
               (q.favorites_only ? "1" : "0") + " " +
               (q.locked_only ? "1" : "0") + "\n";
    }
    out += "end\n";
    return out;
}
bool snapshot_decode(lumen_macrodata& h, const std::string& data,
                     std::string* error) {
    const std::string header = "LUMEN-MACRODATA-SNAPSHOT/2\n";
    if (data.rfind(header, 0) != 0) {
        *error = "snapshot non valido (header LUMEN-MACRODATA-SNAPSHOT/2 atteso)";
        return false;
    }
    Registry fresh;
    for (const auto& preset : h.registry.presets())
        fresh.add_preset(preset, error);
    TeachFeedback teach;
    std::map<std::string, Query> saved;
    std::string profile_id = h.profile_id, profile_name = h.profile_name;
    bool saw_profile = false, saw_end = false;
    std::size_t pos = header.size();
    while (pos < data.size()) {
        std::size_t nl = data.find('\n', pos);
        std::string line = data.substr(pos, nl == std::string::npos
                                                ? std::string::npos
                                                : nl - pos);
        pos = nl == std::string::npos ? data.size() : nl + 1;
        if (line.empty()) continue;
        auto parts = split_space(line);
        if (parts[0] == "end") { saw_end = true; break; }
        if (parts[0] == "profile" && parts.size() == 2) {
            std::string codec;
            Profile profile;
            if (!unesc_field(parts[1], codec) ||
                !decode_profile(codec, profile).ok ||
                !fresh.import_profile(profile, true, error)) {
                if (error->empty()) *error = "profile snapshot non valido";
                return false;
            }
            profile_id = profile.id;
            profile_name = profile.name;
            saw_profile = true;
        } else if (parts[0] == "template" && parts.size() == 4) {
            std::string id, name, codec;
            Profile single;
            if (!unesc_field(parts[1], id) || !unesc_field(parts[2], name) ||
                !unesc_field(parts[3], codec) ||
                !decode_profile(codec, single).ok ||
                single.macros.size() != 1 ||
                !fresh.add_template({id, name, single.macros[0]}, error)) {
                if (error->empty()) *error = "template snapshot non valido";
                return false;
            }
        } else if (parts[0] == "teach" && parts.size() == 5) {
            try {
                teach.accepted = std::stoul(parts[1]);
                teach.rejected = std::stoul(parts[2]);
                teach.edited = std::stoul(parts[3]);
            } catch (...) { *error = "teach snapshot non valido"; return false; }
            if (parts[4] != "-") {
                std::size_t start = 0;
                while (start <= parts[4].size()) {
                    std::size_t at = parts[4].find(',', start);
                    std::string raw = parts[4].substr(
                        start, at == std::string::npos ? std::string::npos
                                                       : at - start);
                    std::string sig;
                    if (!unesc_field(raw, sig)) {
                        *error = "teach snapshot non valido";
                        return false;
                    }
                    teach.rejected_signatures.push_back(sig);
                    if (at == std::string::npos) break;
                    start = at + 1;
                }
            }
        } else if (parts[0] == "saved-search" && parts.size() == 9) {
            std::string name;
            Query q;
            int enabled = -1, sort_idx = 0;
            try {
                enabled = std::stoi(parts[4]);
                sort_idx = std::stoi(parts[5]);
            } catch (...) { *error = "saved-search snapshot non valido"; return false; }
            if (!unesc_field(parts[1], name) || name.empty() ||
                !unesc_field(parts[2], q.text) ||
                !unesc_field(parts[3], q.tag) || enabled < -1 ||
                enabled > 1 || sort_idx < 0 || sort_idx > 4) {
                *error = "saved-search snapshot non valido";
                return false;
            }
            if (enabled >= 0) q.enabled = enabled != 0;
            q.sort_by = static_cast<SortField>(sort_idx);
            q.ascending = parts[6] == "1";
            q.favorites_only = parts[7] == "1";
            q.locked_only = parts[8] == "1";
            saved[name] = q;
        } else {
            *error = "snapshot non valido: " + parts[0];
            return false;
        }
    }
    if (!saw_profile || !saw_end) {
        *error = "snapshot incompleto";
        return false;
    }
    h.registry = std::move(fresh);
    h.profile_id = profile_id;
    h.profile_name = profile_name;
    h.teach = std::move(teach);
    h.saved_searches = std::move(saved);
    h.proposal = MacroProposal{};
    h.preview_text.clear();
    return true;
}

}  // namespace

int lumen_macrodata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    Registry registry;
    std::string error;
    Macro macro = blackout_macro();
    registry.add(macro, &error);
    registry.add_template({"tpl1", "Starter",
                           {"tpl-macro", "Starter", "", {}, true, {}}},
                          &error);
    Profile profile{"show", "Demo Show", {macro}};
    registry.add_preset({"preset1", "Live", profile}, &error);
    std::string encoded;
    encode_profile(profile, encoded);
    Profile decoded;
    bool codec = decode_profile(encoded, decoded).ok && decoded == profile;
    Query q;
    q.enabled = true;
    out[0] = static_cast<double>(registry.size());
    out[1] = static_cast<double>(registry.templates().size());
    out[2] = static_cast<double>(registry.presets().size());
    out[3] = static_cast<double>(macro.triggers.size());
    out[4] = static_cast<double>(registry.query(q).size());
    out[5] = static_cast<double>(encoded.size());
    out[6] = codec ? 1.0 : 0.0;
    return 7;
}

lumen_macrodata* lumen_macrodata_create(void) {
    auto* h = new lumen_macrodata();
    seed(h);
    return h;
}

void lumen_macrodata_destroy(lumen_macrodata* handle) { delete handle; }

int lumen_macrodata_add_macro(lumen_macrodata* h, const char* id,
                              const char* name, const char* description,
                              const char* tags_csv, int enabled,
                              const char* trigger_type,
                              const char* trigger_value) {
    if (!h) return 0;
    Macro macro;
    macro.id = str_or_empty(id);
    macro.name = str_or_empty(name);
    macro.description = str_or_empty(description);
    macro.tags = split_tags(str_or_empty(tags_csv));
    macro.enabled = enabled != 0;
    if (!str_or_empty(trigger_type).empty())
        macro.triggers = {{"t1", str_or_empty(trigger_type),
                           str_or_empty(trigger_value), true}};
    std::string error;
    if (!h->registry.add(std::move(macro), &error)) return fail(h, error);
    h->error.clear();
    return 1;
}

int lumen_macrodata_erase_macro(lumen_macrodata* h, const char* id) {
    if (!h) return 0;
    std::string error;
    if (!h->registry.erase(str_or_empty(id), &error)) return fail(h, error);
    h->error.clear();
    return 1;
}

int lumen_macrodata_set_enabled(lumen_macrodata* h, const char* id,
                                int enabled) {
    if (!h) return 0;
    std::string error;
    if (!h->registry.set_enabled(str_or_empty(id), enabled != 0, &error))
        return fail(h, error);
    h->error.clear();
    return 1;
}

int lumen_macrodata_search(lumen_macrodata* h, const char* text,
                           const char* tag, int enabled_filter,
                           int sort_idx, int descending) {
    if (!h) return 0;
    if (enabled_filter < -1 || enabled_filter > 1)
        return fail(h, "enabled filter out of range");
    if (sort_idx < 0 || sort_idx > 4)
        return fail(h, "sort index out of range");
    h->query = Query{};
    h->query.text = str_or_empty(text);
    h->query.tag = str_or_empty(tag);
    if (enabled_filter >= 0) h->query.enabled = enabled_filter != 0;
    h->query.sort_by = static_cast<SortField>(sort_idx);
    h->query.ascending = descending == 0;
    h->error.clear();
    return 1;
}

int lumen_macrodata_instantiate_template(lumen_macrodata* h,
                                         const char* template_id,
                                         const char* new_macro_id) {
    if (!h) return 0;
    std::string error;
    if (!h->registry.instantiate_template(str_or_empty(template_id),
                                          str_or_empty(new_macro_id),
                                          nullptr, &error))
        return fail(h, error);
    h->error.clear();
    return 1;
}

int lumen_macrodata_apply_preset(lumen_macrodata* h, const char* preset_id,
                                 int replace) {
    if (!h) return 0;
    std::string error;
    if (!h->registry.apply_preset(str_or_empty(preset_id), replace != 0,
                                  &error))
        return fail(h, error);
    h->error.clear();
    return 1;
}

int lumen_macrodata_state_json(const lumen_macrodata* h, char* out,
                               int cap) {
    if (!h) return 0;
    const auto macros = h->registry.query(h->query);
    const auto all = h->registry.all();
    const auto templates = h->registry.templates();
    const auto presets = h->registry.presets();
    std::size_t enabled_count = 0;
    std::size_t trigger_count = 0;
    for (const Macro& m : all) {
        if (m.enabled) ++enabled_count;
        trigger_count += m.triggers.size();
    }
    const MacroStats stats = h->registry.stats();
    const std::string snapshot = snapshot_encode(*h);
    Profile profile = h->registry.export_profile(h->profile_id,
                                                 h->profile_name);
    std::string encoded;
    const bool enc_ok = encode_profile(profile, encoded).ok;
    Profile decoded;
    const bool codec = enc_ok && decode_profile(encoded, decoded).ok &&
                       decoded == profile;

    std::string s = "{\"txOff\":true";
    s += ",\"macroCount\":" + std::to_string(all.size());
    s += ",\"shownMacros\":" + std::to_string(macros.size());
    s += ",\"enabledCount\":" + std::to_string(enabled_count);
    s += ",\"triggerCount\":" + std::to_string(trigger_count);
    s += ",\"templateCount\":" + std::to_string(templates.size());
    s += ",\"presetCount\":" + std::to_string(presets.size());
    s += ",\"encodedBytes\":" +
         std::to_string(enc_ok ? encoded.size() : std::size_t{0});
    s += ",\"codecOk\":";
    s += codec ? "true" : "false";
    s += ",\"lockedCount\":" + std::to_string(stats.locked);
    s += ",\"favoriteCount\":" + std::to_string(stats.favorites);
    s += ",\"issueCount\":" + std::to_string(stats.issue_count);
    s += ",\"exportBytes\":" +
         std::to_string(enc_ok ? encoded.size() : std::size_t{0});
    s += ",\"snapshotBytes\":" + std::to_string(snapshot.size());
    s += ",\"diagnostics\":[";
    for (std::size_t i = 0; i < stats.diagnostics.size(); ++i) {
        if (i) s += ",";
        s += quoted(stats.diagnostics[i]);
    }
    s += "],\"registryOrder\":[";
    const auto order = h->registry.registry_order();
    for (std::size_t i = 0; i < order.size(); ++i) {
        if (i) s += ",";
        s += quoted(order[i]);
    }
    s += "]";
    s += ",\"profile\":{\"id\":" + quoted(h->profile_id) +
         ",\"name\":" + quoted(h->profile_name) + "}";
    s += ",\"macros\":[";
    bool first = true;
    for (const Macro& m : macros) {
        if (!first) s += ",";
        first = false;
        s += macro_json(m);
    }
    s += "],\"templates\":[";
    first = true;
    for (const MacroTemplate& t : templates) {
        if (!first) s += ",";
        first = false;
        s += "{\"id\":" + quoted(t.id) + ",\"name\":" + quoted(t.name) +
             ",\"macroName\":" + quoted(t.macro.name) +
             ",\"macroId\":" + quoted(t.macro.id) +
             ",\"triggerCount\":" +
             std::to_string(t.macro.triggers.size()) + "}";
    }
    s += "],\"presets\":[";
    first = true;
    for (const Preset& p : presets) {
        if (!first) s += ",";
        first = false;
        s += "{\"id\":" + quoted(p.id) + ",\"name\":" + quoted(p.name) +
             ",\"macroCount\":" +
             std::to_string(p.profile.macros.size()) + "}";
    }
    s += "],\"batch\":{\"valid\":";
    s += h->batch_result.valid ? "true" : "false";
    s += ",\"changed\":" + std::to_string(h->batch_result.changed) +
         ",\"locked\":" + std::to_string(h->batch_result.locked) +
         ",\"missing\":" + std::to_string(h->batch_result.missing) +
         ",\"skipped\":" + std::to_string(h->batch_result.skipped) + "}";
    s += ",\"importResult\":{\"valid\":";
    s += h->import_result.valid ? "true" : "false";
    s += ",\"added\":" + std::to_string(h->import_result.added) +
         ",\"replaced\":" + std::to_string(h->import_result.replaced) +
         ",\"renamed\":" + std::to_string(h->import_result.renamed) +
         ",\"skipped\":" + std::to_string(h->import_result.skipped) + "}";
    s += ",\"proposal\":{\"valid\":";
    s += h->proposal.valid ? "true" : "false";
    if (h->proposal.valid) {
        s += ",\"score\":" + std::to_string(h->proposal.score) +
             ",\"rationale\":" + quoted(h->proposal.rationale) +
             ",\"explain\":" + quoted(h->proposal.explain) +
             ",\"macro\":" + macro_json(h->proposal.macro);
    }
    s += "}";
    s += ",\"previewText\":" + quoted(h->preview_text);
    s += ",\"reportText\":" + quoted(h->report_text);
    s += ",\"teachAccepted\":" + std::to_string(h->teach.accepted) +
         ",\"teachRejected\":" + std::to_string(h->teach.rejected) +
         ",\"teachEdited\":" + std::to_string(h->teach.edited);
    s += ",\"savedSearches\":[";
    bool first_saved = true;
    for (const auto& [name, q] : h->saved_searches) {
        (void)q;
        if (!first_saved) s += ",";
        first_saved = false;
        s += quoted(name);
    }
    s += "]}";
    return copy_out(s, out, cap);
}

int lumen_macrodata_encode(const lumen_macrodata* h, char* out, int cap) {
    if (!h) return 0;
    std::string encoded = snapshot_encode(*h);
    if (encoded.empty()) {
        h->error = "snapshot encode failed";
        return 0;
    }
    return copy_out(encoded, out, cap);
}

int lumen_macrodata_export_data(const lumen_macrodata* h, char* out,
                                int cap) {
    if (!h) return 0;
    Profile profile = h->registry.export_profile(h->profile_id,
                                                 h->profile_name);
    std::string encoded;
    Result r = encode_profile(profile, encoded);
    if (!r.ok) {
        h->error = r.message;
        return 0;
    }
    return copy_out(encoded, out, cap);
}

int lumen_macrodata_decode(lumen_macrodata* h, const char* data) {
    if (!h || !data) return 0;
    std::string payload(data);
    if (payload.rfind("LUMEN-MACRODATA-SNAPSHOT/2\n", 0) == 0) {
        std::string error;
        if (!snapshot_decode(*h, payload, &error)) return fail(h, error);
        h->error.clear();
        return 1;
    }
    // Legacy profile codec /1 and /2: snapshot-restore semantics
    // (fresh registry, templates/presets/teach/saved preserved).
    Profile profile;
    Result r = decode_profile(payload, profile);
    if (!r.ok) return fail(h, r.message);
    Registry fresh;
    std::string error;
    for (const auto& preset : h->registry.presets())
        fresh.add_preset(preset, &error);
    for (const auto& t : h->registry.templates())
        fresh.add_template(t, &error);
    if (!fresh.import_profile(profile, true, &error)) return fail(h, error);
    h->registry = std::move(fresh);
    h->profile_id = profile.id;
    h->profile_name = profile.name;
    h->error.clear();
    return 1;
}

// --- Depth intents (S26.91) ----------------------------------------
namespace {
Macro macro_from_args(const char* id, const char* name,
                      const char* description, const char* tags_csv,
                      int enabled, const char* trigger_type,
                      const char* trigger_value) {
    Macro macro;
    macro.id = str_or_empty(id);
    macro.name = str_or_empty(name);
    macro.description = str_or_empty(description);
    macro.tags = split_tags(str_or_empty(tags_csv));
    macro.enabled = enabled != 0;
    if (!str_or_empty(trigger_type).empty())
        macro.triggers = {{"t1", str_or_empty(trigger_type),
                           str_or_empty(trigger_value), true}};
    return macro;
}
int finish(lumen_macrodata* h, bool ok, const std::string& error) {
    if (!ok) return fail(h, error);
    h->error.clear();
    return 1;
}
}  // namespace

int lumen_macrodata_replace_macro(lumen_macrodata* h, const char* id,
                                  const char* name,
                                  const char* description,
                                  const char* tags_csv, int enabled,
                                  const char* trigger_type,
                                  const char* trigger_value) {
    if (!h) return 0;
    // Preserve existing triggers when the editor sends no trigger.
    Macro macro = macro_from_args(id, name, description, tags_csv, enabled,
                                  trigger_type, trigger_value);
    if (macro.triggers.empty()) {
        if (const Macro* existing = h->registry.find(macro.id))
            macro.triggers = existing->triggers;
    }
    std::string error;
    return finish(h, h->registry.replace(std::move(macro), &error), error);
}
int lumen_macrodata_set_locked(lumen_macrodata* h, const char* id, int v) {
    if (!h) return 0;
    std::string e;
    return finish(h, h->registry.set_locked(str_or_empty(id), v != 0, &e), e);
}
int lumen_macrodata_set_favorite(lumen_macrodata* h, const char* id, int v) {
    if (!h) return 0;
    std::string e;
    return finish(h, h->registry.set_favorite(str_or_empty(id), v != 0, &e), e);
}
int lumen_macrodata_set_note(lumen_macrodata* h, const char* id,
                             const char* note) {
    if (!h) return 0;
    std::string e;
    return finish(h, h->registry.set_note(str_or_empty(id),
                                          str_or_empty(note), &e), e);
}
int lumen_macrodata_move_macro(lumen_macrodata* h, const char* id,
                               int new_index) {
    if (!h) return 0;
    if (new_index < 0) return fail(h, "move index out of range");
    std::string e;
    return finish(h, h->registry.move(str_or_empty(id),
                                      static_cast<std::size_t>(new_index),
                                      &e), e);
}
int lumen_macrodata_rename_macro(lumen_macrodata* h, const char* id,
                                 const char* new_id) {
    if (!h) return 0;
    std::string e;
    return finish(h, h->registry.rename_id(str_or_empty(id),
                                           str_or_empty(new_id), &e), e);
}
int lumen_macrodata_duplicate_macro(lumen_macrodata* h, const char* id,
                                    const char* new_id) {
    if (!h) return 0;
    std::string e;
    return finish(h, h->registry.duplicate(str_or_empty(id),
                                           str_or_empty(new_id), &e)
                         .has_value(), e);
}
int lumen_macrodata_add_template(lumen_macrodata* h,
                                 const char* template_id, const char* name,
                                 const char* macro_id) {
    if (!h) return 0;
    std::string e;
    return finish(h, h->registry.add_template_from_macro(
                         str_or_empty(template_id), str_or_empty(name),
                         str_or_empty(macro_id), &e), e);
}
int lumen_macrodata_remove_template(lumen_macrodata* h,
                                    const char* template_id) {
    if (!h) return 0;
    std::string e;
    return finish(h, h->registry.erase_template(str_or_empty(template_id),
                                                &e), e);
}
int lumen_macrodata_rename_template(lumen_macrodata* h,
                                    const char* template_id,
                                    const char* new_name) {
    if (!h) return 0;
    std::string e;
    return finish(h, h->registry.rename_template(str_or_empty(template_id),
                                                 str_or_empty(new_name),
                                                 &e), e);
}
int lumen_macrodata_batch(lumen_macrodata* h, const char* op,
                          const char* ids_csv, const char* value_text,
                          int value_int) {
    if (!h) return 0;
    std::string e;
    h->batch_result = h->registry.batch(split_tags(str_or_empty(ids_csv)),
                                        str_or_empty(op),
                                        str_or_empty(value_text), value_int,
                                        &e);
    return finish(h, h->batch_result.valid, e);
}
int lumen_macrodata_report(lumen_macrodata* h, int format_idx) {
    if (!h) return 0;
    std::string e;
    auto report = h->registry.report(format_idx, &e);
    if (!report) return finish(h, false, e);
    h->report_text = *report;
    return finish(h, true, e);
}
int lumen_macrodata_import_policy(lumen_macrodata* h, const char* data,
                                  int policy_idx) {
    if (!h || !data) return 0;
    if (policy_idx < 0 || policy_idx > 3)
        return fail(h, "import policy out of range");
    Profile profile;
    Result r = decode_profile(data, profile);
    if (!r.ok) return fail(h, r.message);
    std::string e;
    bool ok = h->registry.import_profile_policy(
        profile, static_cast<ImportPolicy>(policy_idx),
        &h->import_result, &e);
    return finish(h, ok, e);
}
int lumen_macrodata_search_filters(lumen_macrodata* h, const char* text,
                                   const char* tag, int enabled_filter,
                                   int sort_idx, int descending,
                                   int favorites_only, int locked_only) {
    if (!lumen_macrodata_search(h, text, tag, enabled_filter, sort_idx,
                                descending))
        return 0;
    h->query.favorites_only = favorites_only != 0;
    h->query.locked_only = locked_only != 0;
    h->error.clear();
    return 1;
}
int lumen_macrodata_save_search(lumen_macrodata* h, const char* name) {
    if (!h) return 0;
    std::string key = str_or_empty(name);
    if (key.empty()) return fail(h, "saved search name must not be empty");
    h->saved_searches[key] = h->query;
    h->error.clear();
    return 1;
}
int lumen_macrodata_apply_saved_search(lumen_macrodata* h,
                                       const char* name) {
    if (!h) return 0;
    auto found = h->saved_searches.find(str_or_empty(name));
    if (found == h->saved_searches.end())
        return fail(h, "saved search not found: " + str_or_empty(name));
    h->query = found->second;
    h->error.clear();
    return 1;
}
int lumen_macrodata_delete_saved_search(lumen_macrodata* h,
                                        const char* name) {
    if (!h) return 0;
    if (h->saved_searches.erase(str_or_empty(name)) == 0)
        return fail(h, "saved search not found: " + str_or_empty(name));
    h->error.clear();
    return 1;
}
int lumen_macrodata_propose(lumen_macrodata* h, const char* purpose,
                            const char* tags_csv, int trigger_count,
                            int enabled) {
    if (!h) return 0;
    MacroRequest request;
    request.purpose = str_or_empty(purpose);
    request.tags = split_tags(str_or_empty(tags_csv));
    request.trigger_count = trigger_count;
    request.enabled = enabled != 0;
    h->proposal = propose_macro(h->registry, request, h->teach);
    h->preview_text.clear();
    if (!h->proposal.valid) return fail(h, h->proposal.rationale);
    h->error.clear();
    return 1;
}
int lumen_macrodata_preview_proposal(lumen_macrodata* h,
                                     const char* macro_id) {
    if (!h) return 0;
    if (!h->proposal.valid) return fail(h, "no AI proposal to preview");
    Macro candidate = h->proposal.macro;
    if (!str_or_empty(macro_id).empty()) candidate.id = str_or_empty(macro_id);
    h->preview_text = preview_macro(h->registry, candidate) + " · " +
                      h->proposal.explain;
    h->error.clear();
    return 1;
}
int lumen_macrodata_apply_proposal(lumen_macrodata* h,
                                   const char* macro_id) {
    if (!h) return 0;
    if (!h->proposal.valid) return fail(h, "no AI proposal to apply");
    Macro candidate = h->proposal.macro;
    if (!str_or_empty(macro_id).empty()) candidate.id = str_or_empty(macro_id);
    candidate.locked = false;
    std::string e;
    // Validated undoable intent; macro never executed, TX OFF.
    return finish(h, h->registry.add(std::move(candidate), &e), e);
}
int lumen_macrodata_teach(lumen_macrodata* h, int mode) {
    if (!h) return 0;
    if (mode < 0 || mode > 2) return fail(h, "teach mode out of range");
    if (mode == 0) ++h->teach.accepted;
    else if (mode == 1) {
        ++h->teach.rejected;
        if (h->proposal.valid)
            h->teach.rejected_signatures.push_back(
                macro_signature(h->proposal.macro));
    } else ++h->teach.edited;
    h->error.clear();
    return 1;
}

const char* lumen_macrodata_last_error(const lumen_macrodata* h) {
    return h ? h->error.c_str() : "macrodata handle is null";
}

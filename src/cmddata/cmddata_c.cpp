#include "lumen/cmddata/cmddata_c.h"
#include "lumen/cmddata/cmddata.hpp"

#include <algorithm>
#include <cstdio>
#include <exception>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

using namespace lumen::cmddata;

int lumen_cmddata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    Registry registry;
    registry.add_command({"echo","write text"});
    registry.add_command({"set","set a value"});
    registry.add_macro({"inner","one step",{"set $1"}});
    registry.add_macro({"outer","nested steps",{"inner $1","echo done"}});
    auto expanded = registry.expand_script("outer \"two words\"");
    Profile profile; profile.name = "demo";
    profile.commands = {{"echo","say text"}};
    profile.macros = {{"run","example",{"echo $1"}}};
    profile.presets = {{"starter","basic",{"echo hello"}}};
    profile.templates = {{"greeting","personalized","echo ${who}"}};
    auto encoded = export_profile(profile);
    bool codec = export_profile(import_profile(encoded)) == encoded;
    out[0]=static_cast<double>(profile.commands.size());
    out[1]=static_cast<double>(profile.macros.size());
    out[2]=static_cast<double>(profile.presets.size());
    out[3]=static_cast<double>(profile.templates.size());
    out[4]=static_cast<double>(expanded.size());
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

std::vector<std::string> split_lines(const char* text) {
    std::vector<std::string> lines;
    std::string cur;
    for (const char* p = text ? text : ""; ; ++p) {
        if (*p == '\n' || *p == '\0') {
            std::string line = trim(cur);
            if (!line.empty()) lines.push_back(line);
            cur.clear();
            if (*p == '\0') break;
        } else {
            cur.push_back(*p);
        }
    }
    return lines;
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

const char* kind_name(EntryKind kind) {
    switch (kind) {
    case EntryKind::Command: return "command";
    case EntryKind::Macro: return "macro";
    case EntryKind::Preset: return "preset";
    case EntryKind::Template: return "template";
    }
    return "command";
}

} // namespace

struct lumen_cmddata {
    Profile profile;
    std::string search_text;
    int kind_idx = -1;
    int sort_idx = 2;
    std::vector<CommandLine> expansion;
    std::string expansion_source;
    std::string render_name;
    std::string render_text;
    std::string last_error;
    std::string search_tags;
    bool favorites_only = false;
    bool locked_only = false;
    BatchResult batch;
    std::string batch_op;
    ImportResult import_result;
    std::string report_text;
    MacroProposal proposal;
    std::string proposal_preview;
    TeachFeedback teach;
    struct SavedSearch {
        std::string text;
        int kind_idx = -1;
        int sort_idx = 2;
        std::string tags;
        bool favorites_only = false;
        bool locked_only = false;
    };
    std::map<std::string, SavedSearch, std::less<>> saved_searches;

    lumen_cmddata() {
        profile.name = "SeedDemoCmd";
        profile.commands = {
            {"echo", "Mostra un testo (demo, mai eseguito)",
             {"demo", "look"}, "", false, true},
            {"note", "Nota operatore (demo)", {"demo"}, "", false,
             false},
            {"set", "Imposta un attributo (modello)",
             {"demo", "look"}, "", false, true},
            {"wait", "Attesa in secondi (modello)", {"demo"}, "",
             false, false},
        };
        profile.macros = {
            {"inner", "Un passo", {"set $1"}},
            {"warmup", "Riscaldamento demo",
             {"inner dimmer", "echo warm", "wait 2"},
             {"demo", "warmup"}, "", false, true},
        };
        profile.presets = {
            {"starter", "Avvio demo", {"warmup", "note pronto"}},
            {"quiet", "Quieto demo", {"set dimmer", "echo quiet"}},
        };
        profile.templates = {
            {"greeting", "Saluto personalizzato", "echo ${who}"},
            {"setattr", "Imposta attributo", "set ${attr} ${value}"},
        };
        // Seed preview: a real core expansion, labelled demo, not executed.
        expansion = Registry(profile).expand_script("warmup");
        expansion_source = "warmup";
        render_name = "greeting";
        render_text = render_template(
            profile.templates.front(),
            std::map<std::string, std::string, std::less<>>{{"who", "Ada"}});
    }

    int fail(const std::string& message) {
        last_error = message;
        return 0;
    }
    int ok() {
        last_error.clear();
        return 1;
    }

    // Validate a candidate through the core codec + Registry rules,
    // then swap. Any core refusal leaves the live profile untouched.
    int commit(Profile candidate) {
        try {
            (void)export_catalog(candidate);
            (void)Registry(candidate);
        } catch (const std::exception& e) {
            return fail(e.what());
        }
        profile = std::move(candidate);
        return ok();
    }

    // Names of macros/presets whose script lines invoke `name`.
    std::vector<std::string> referrers(const std::string& name,
                                       const std::string& skip_macro) const {
        std::vector<std::string> refs;
        auto scan = [&](const std::string& owner,
                        const std::vector<std::string>& lines) {
            for (const auto& line : lines) {
                try {
                    for (const auto& parsed : parse_script(line))
                        if (parsed.command == name) {
                            refs.push_back(owner);
                            return;
                        }
                } catch (...) {
                    // Stored lines were validated on commit; ignore.
                }
            }
        };
        for (const auto& m : profile.macros)
            if (m.name != skip_macro) scan("macro " + m.name, m.lines);
        for (const auto& p : profile.presets)
            scan("preset " + p.name, p.lines);
        return refs;
    }

    int expand(const std::string& script, const std::string& source) {
        try {
            auto lines = Registry(profile).expand_script(script);
            expansion = std::move(lines);
            expansion_source = source;
        } catch (const std::exception& e) {
            return fail(e.what());
        }
        return ok();
    }
};

namespace {
std::string strip_snapshot_records(lumen_cmddata* h,
                                   const std::string& data,
                                   bool& have_records);
std::string snapshot_records(const lumen_cmddata* h);
bool null_handle(lumen_cmddata* h) { return h == nullptr; }

template <typename Item>
int set_item(lumen_cmddata* h, std::vector<Item> Profile::*field,
             Item item, int kind_idx) {
    Profile candidate = h->profile;
    auto& items = candidate.*field;
    const auto it = std::find_if(
        items.begin(), items.end(),
        [&](const Item& x) { return x.name == item.name; });
    if (it == items.end()) {
        items.push_back(std::move(item));
        candidate.order.push_back(entry_key(
            static_cast<EntryKind>(kind_idx), items.back().name));
    } else {
        if (it->locked)
            return h->fail(it->name + " is locked");
        item.tags = it->tags;
        item.note = it->note;
        item.locked = it->locked;
        item.favorite = it->favorite;
        *it = std::move(item);
    }
    return h->commit(std::move(candidate));
}

template <typename Item>
int remove_item(lumen_cmddata* h, std::vector<Item> Profile::*field,
                const std::string& name, const char* what) {
    Profile candidate = h->profile;
    auto& items = candidate.*field;
    const auto it = std::find_if(
        items.begin(), items.end(),
        [&](const Item& x) { return x.name == name; });
    if (it == items.end())
        return h->fail(std::string(what) + " not found: " + name);
    if (it->locked) return h->fail(name + " is locked");
    items.erase(it);
    candidate.order.erase(
        std::remove(candidate.order.begin(), candidate.order.end(),
                    std::string(what) + ":" + name),
        candidate.order.end());
    return h->commit(std::move(candidate));
}
} // namespace

lumen_cmddata* lumen_cmddata_create(void) { return new lumen_cmddata(); }
void lumen_cmddata_destroy(lumen_cmddata* handle) { delete handle; }

int lumen_cmddata_set_command(lumen_cmddata* h, const char* name,
                              const char* description) {
    if (null_handle(h)) return 0;
    return set_item<Command>(h, &Profile::commands,
                             {trim(str(name)), str(description)}, 0);
}
int lumen_cmddata_remove_command(lumen_cmddata* h, const char* name) {
    if (null_handle(h)) return 0;
    const std::string key = trim(str(name));
    const auto refs = h->referrers(key, "");
    if (!refs.empty())
        return h->fail("command " + key + " still referenced by "
                       + join(refs, ", "));
    return remove_item<Command>(h, &Profile::commands, key, "command");
}
int lumen_cmddata_set_macro(lumen_cmddata* h, const char* name,
                            const char* description,
                            const char* lines_text) {
    if (null_handle(h)) return 0;
    auto lines = split_lines(lines_text);
    if (lines.empty()) return h->fail("macro needs at least one line");
    return set_item<Macro>(h, &Profile::macros,
                           {trim(str(name)), str(description),
                            std::move(lines)},
                           1);
}
int lumen_cmddata_remove_macro(lumen_cmddata* h, const char* name) {
    if (null_handle(h)) return 0;
    const std::string key = trim(str(name));
    const auto refs = h->referrers(key, key);
    if (!refs.empty())
        return h->fail("macro " + key + " still referenced by "
                       + join(refs, ", "));
    return remove_item<Macro>(h, &Profile::macros, key, "macro");
}
int lumen_cmddata_set_preset(lumen_cmddata* h, const char* name,
                             const char* description,
                             const char* lines_text) {
    if (null_handle(h)) return 0;
    auto lines = split_lines(lines_text);
    if (lines.empty()) return h->fail("preset needs at least one line");
    return set_item<Preset>(h, &Profile::presets,
                            {trim(str(name)), str(description),
                             std::move(lines)},
                            2);
}
int lumen_cmddata_remove_preset(lumen_cmddata* h, const char* name) {
    if (null_handle(h)) return 0;
    return remove_item<Preset>(h, &Profile::presets, trim(str(name)),
                               "preset");
}
int lumen_cmddata_expand_preset(lumen_cmddata* h, const char* name) {
    if (null_handle(h)) return 0;
    const std::string key = trim(str(name));
    try {
        return h->expand(preset_script(h->profile, key),
                         "preset " + key);
    } catch (const std::exception& e) {
        return h->fail(e.what());
    }
}
int lumen_cmddata_set_template(lumen_cmddata* h, const char* name,
                               const char* description, const char* body) {
    if (null_handle(h)) return 0;
    if (trim(str(body)).empty())
        return h->fail("template body must be non-empty");
    return set_item<Template>(h, &Profile::templates,
                              {trim(str(name)), str(description),
                               str(body)},
                              3);
}
int lumen_cmddata_remove_template(lumen_cmddata* h, const char* name) {
    if (null_handle(h)) return 0;
    return remove_item<Template>(h, &Profile::templates, trim(str(name)),
                                 "template");
}
int lumen_cmddata_expand_script(lumen_cmddata* h, const char* script) {
    if (null_handle(h)) return 0;
    if (trim(str(script)).empty())
        return h->fail("script must be non-empty");
    return h->expand(str(script), trim(str(script)));
}
int lumen_cmddata_render_template(lumen_cmddata* h, const char* name,
                                  const char* values_csv) {
    if (null_handle(h)) return 0;
    const std::string key = trim(str(name));
    const auto it = std::find_if(
        h->profile.templates.begin(), h->profile.templates.end(),
        [&](const Template& t) { return t.name == key; });
    if (it == h->profile.templates.end())
        return h->fail("template not found: " + key);
    std::map<std::string, std::string, std::less<>> values;
    std::string cur;
    const std::string csv = str(values_csv);
    for (std::size_t i = 0; i <= csv.size(); ++i) {
        if (i == csv.size() || csv[i] == ',') {
            const std::string pair = trim(cur);
            cur.clear();
            if (pair.empty()) continue;
            const auto eq = pair.find('=');
            if (eq == std::string::npos || eq == 0)
                return h->fail("values must be key=value pairs: " + pair);
            values[trim(pair.substr(0, eq))] = trim(pair.substr(eq + 1));
        } else {
            cur.push_back(csv[i]);
        }
    }
    try {
        h->render_text = render_template(*it, values);
        h->render_name = key;
    } catch (const std::exception& e) {
        return h->fail(e.what());
    }
    return h->ok();
}
int lumen_cmddata_set_profile_name(lumen_cmddata* h, const char* name) {
    if (null_handle(h)) return 0;
    Profile candidate = h->profile;
    candidate.name = trim(str(name));
    return h->commit(std::move(candidate));
}
int lumen_cmddata_import_profile(lumen_cmddata* h, const char* encoded) {
    if (null_handle(h) || encoded == nullptr) return 0;
    try {
        bool records = false;
        Profile candidate = import_catalog(
            strip_snapshot_records(h, encoded, records));
        const int rc = h->commit(std::move(candidate));
        if (rc) {
            h->expansion.clear();
            h->expansion_source.clear();
            h->render_name.clear();
            h->render_text.clear();
        }
        return rc;
    } catch (const std::exception& e) {
        return h->fail(e.what());
    }
}
int lumen_cmddata_search(lumen_cmddata* h, const char* text, int kind_idx,
                         int sort_idx) {
    if (null_handle(h)) return 0;
    if (kind_idx < -1 || kind_idx > 3)
        return h->fail("kind_idx out of range");
    if (sort_idx < 0 || sort_idx > 4)
        return h->fail("sort_idx out of range");
    h->search_text = str(text);
    h->kind_idx = kind_idx;
    h->sort_idx = sort_idx;
    h->search_tags.clear();
    h->favorites_only = false;
    h->locked_only = false;
    return h->ok();
}

int lumen_cmddata_state_json(const lumen_cmddata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    std::string exported;
    bool codec_ok = false;
    try {
        exported = export_catalog(h->profile);
        codec_ok = export_catalog(import_catalog(exported)) == exported;
    } catch (...) {
        codec_ok = false;
    }
    SearchQuery query;
    query.text = h->search_text;
    query.kind = h->kind_idx < 0
                     ? std::nullopt
                     : std::optional<EntryKind>(
                           static_cast<EntryKind>(h->kind_idx));
    query.order = static_cast<SortOrder>(h->sort_idx);
    try {
        query.tags_any = normalize_tags([&] {
            std::vector<std::string> tags;
            std::string cur;
            for (const char ch : h->search_tags) {
                if (ch == ',') { tags.push_back(cur); cur.clear(); }
                else cur.push_back(ch);
            }
            if (!cur.empty()) tags.push_back(cur);
            return tags;
        }());
    } catch (...) {
    }
    query.favorites_only = h->favorites_only;
    query.locked_only = h->locked_only;
    const auto entries = search_entries_ex(h->profile, query);
    const auto st = stats(h->profile);
    auto detail = [&](const SearchEntry& e) -> std::string {
        if (e.kind == EntryKind::Macro)
            for (const auto& m : h->profile.macros)
                if (m.name == e.name) return join(m.lines, " ; ");
        if (e.kind == EntryKind::Preset)
            for (const auto& p : h->profile.presets)
                if (p.name == e.name) return join(p.lines, " ; ");
        if (e.kind == EntryKind::Template)
            for (const auto& t : h->profile.templates)
                if (t.name == e.name) return t.body;
        return {};
    };

    std::string j = "{";
    j += "\"profileName\":" + jq(h->profile.name);
    j += ",\"commandCount\":" + std::to_string(h->profile.commands.size());
    j += ",\"macroCount\":" + std::to_string(h->profile.macros.size());
    j += ",\"presetCount\":" + std::to_string(h->profile.presets.size());
    j += ",\"templateCount\":" + std::to_string(h->profile.templates.size());
    j += ",\"shownEntries\":" + std::to_string(entries.size());
    j += ",\"profileBytes\":" + std::to_string(exported.size());
    j += ",\"codecOk\":" + std::string(codec_ok ? "true" : "false");
    j += ",\"txOff\":true";
    j += ",\"profileExport\":" + jq(exported);
    j += ",\"expansionSource\":" + jq(h->expansion_source);
    j += ",\"renderName\":" + jq(h->render_name);
    j += ",\"renderText\":" + jq(h->render_text);
    j += ",\"entryCount\":" + std::to_string(
             h->profile.commands.size() + h->profile.macros.size() +
             h->profile.presets.size() + h->profile.templates.size());
    j += ",\"outputBlocked\":true";
    j += ",\"lockedCount\":" + std::to_string(st.locked);
    j += ",\"favoriteCount\":" + std::to_string(st.favorites);
    j += ",\"issueCount\":" + std::to_string(st.issue_count);
    j += ",\"diagnostics\":[";
    {
        bool first_diag = true;
        for (const auto& diag : st.diagnostics) {
            if (!first_diag) j += ",";
            first_diag = false;
            j += jq(diag);
        }
    }
    j += "]";
    j += ",\"batch\":{\"op\":" + jq(h->batch_op) +
         ",\"changed\":" + std::to_string(h->batch.changed) +
         ",\"locked\":" + std::to_string(h->batch.locked) +
         ",\"missing\":" + std::to_string(h->batch.missing) +
         ",\"skipped\":" + std::to_string(h->batch.skipped) +
         ",\"valid\":" + (h->batch.valid ? "true" : "false") + "}";
    j += ",\"importResult\":{\"added\":" +
         std::to_string(h->import_result.added) + ",\"replaced\":" +
         std::to_string(h->import_result.replaced) +
         ",\"renamed\":" + std::to_string(h->import_result.renamed) +
         ",\"skipped\":" + std::to_string(h->import_result.skipped) +
         ",\"valid\":" +
         (h->import_result.valid ? "true" : "false") + "}";
    j += ",\"reportText\":" + jq(h->report_text);
    j += ",\"proposal\":{\"valid\":" +
         std::string(h->proposal.valid ? "true" : "false") +
         ",\"name\":" + jq(h->proposal.macro.name) +
         ",\"description\":" + jq(h->proposal.macro.description) +
         ",\"linesText\":" + jq(join(h->proposal.macro.lines, " ; ")) +
         ",\"score\":" + std::to_string(h->proposal.score) +
         ",\"rationale\":" + jq(h->proposal.rationale) +
         ",\"explain\":" + jq(h->proposal.explain) +
         ",\"preview\":" + jq(h->proposal_preview) + "}";
    j += ",\"teach\":{\"accepted\":" +
         std::to_string(h->teach.accepted) + ",\"rejected\":" +
         std::to_string(h->teach.rejected) + ",\"edited\":" +
         std::to_string(h->teach.edited) + "}";
    j += ",\"savedSearches\":[";
    {
        bool first_saved = true;
        for (const auto& [name, search] : h->saved_searches) {
            if (!first_saved) j += ",";
            first_saved = false;
            j += "{\"name\":" + jq(name) + ",\"text\":" +
                 jq(search.text) + "}";
        }
    }
    j += "]";
    j += ",\"entries\":[";
    bool first = true;
    for (const auto& e : entries) {
        if (!first) j += ",";
        first = false;
        j += "{\"kind\":" + jq(kind_name(e.kind))
           + ",\"kindIdx\":" + std::to_string(static_cast<int>(e.kind))
           + ",\"key\":" + jq(entry_key(e.kind, e.name))
           + ",\"name\":" + jq(e.name)
           + ",\"description\":" + jq(e.description)
           + ",\"tagsText\":" + jq(join(e.tags, ","))
           + ",\"note\":" + jq(e.note)
           + ",\"locked\":" + (e.locked ? "true" : "false")
           + ",\"favorite\":" + (e.favorite ? "true" : "false")
           + ",\"detailText\":" + jq(detail(e)) + "}";
    }
    j += "],\"expansion\":[";
    first = true;
    for (const auto& line : h->expansion) {
        if (!first) j += ",";
        first = false;
        std::string text = line.command;
        for (const auto& arg : line.arguments) text += " " + arg;
        j += "{\"command\":" + jq(line.command)
           + ",\"argumentsText\":" + jq(join(line.arguments, " "))
           + ",\"text\":" + jq(text) + "}";
    }
    j += "]}";
    return copy_out(j, out, cap);
}

int lumen_cmddata_encode(const lumen_cmddata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    try {
        return copy_out(export_catalog(h->profile) +
                            snapshot_records(h),
                        out, cap);
    } catch (...) {
        return 0;
    }
}
int lumen_cmddata_decode(lumen_cmddata* h, const char* data) {
    if (null_handle(h) || data == nullptr) return 0;
    try {
        bool records = false;
        Profile candidate = import_catalog(
            strip_snapshot_records(h, data, records));
        const int rc = h->commit(std::move(candidate));
        if (rc) {
            // Search view is kept; derived previews are cleared.
            h->expansion.clear();
            h->expansion_source.clear();
            h->render_name.clear();
            h->render_text.clear();
        }
        return rc;
    } catch (const std::exception& e) {
        return h->fail(e.what());
    }
}
const char* lumen_cmddata_last_error(const lumen_cmddata* h) {
    return h == nullptr ? "null handle" : h->last_error.c_str();
}


// ---- Depth C API (S10.91) ------------------------------------------

namespace {
std::vector<std::string> split_csv(const char* text) {
    std::vector<std::string> out;
    std::string cur;
    for (const char* p = text ? text : ""; ; ++p) {
        if (*p == ',' || *p == '\0') {
            std::string item = trim(cur);
            if (!item.empty()) out.push_back(item);
            cur.clear();
            if (*p == '\0') break;
        } else {
            cur.push_back(*p);
        }
    }
    return out;
}
bool kind_from_idx(lumen_cmddata* h, int kind_idx, EntryKind& kind) {
    if (kind_idx < 0 || kind_idx > 3) {
        h->fail("kind_idx out of range");
        return false;
    }
    kind = static_cast<EntryKind>(kind_idx);
    return true;
}
template <typename Fn>
int depth_op(lumen_cmddata* h, Fn&& fn) {
    Profile candidate = h->profile;
    try {
        fn(candidate);
    } catch (const std::exception& e) {
        return h->fail(e.what());
    }
    return h->commit(std::move(candidate));
}
std::string esc_field(const std::string& value) {
    std::string out;
    for (const unsigned char ch : value) {
        if (ch == '%' || ch == '\t' || ch == '\n' || ch == '\r') {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", ch);
            out += buf;
        } else {
            out.push_back(static_cast<char>(ch));
        }
    }
    return out;
}
std::string unesc_field(const std::string& value) {
    std::string out;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%' && i + 2 < value.size()) {
            out.push_back(static_cast<char>(
                std::stoi(value.substr(i + 1, 2), nullptr, 16)));
            i += 2;
        } else {
            out.push_back(value[i]);
        }
    }
    return out;
}
std::vector<std::string> split_tab(const std::string& line) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    while (true) {
        const auto end = line.find('\t', start);
        fields.push_back(line.substr(
            start, end == std::string::npos ? std::string::npos
                                            : end - start));
        if (end == std::string::npos) break;
        start = end + 1;
    }
    return fields;
}
// Split trailing x-teach/x-search snapshot records off a catalog.
std::string strip_snapshot_records(lumen_cmddata* h,
                                   const std::string& data,
                                   bool& have_records) {
    have_records = false;
    std::string catalog;
    std::size_t start = 0;
    TeachFeedback teach;
    std::map<std::string, lumen_cmddata::SavedSearch, std::less<>>
        saved;
    bool have_teach = false;
    while (start <= data.size()) {
        const auto end = data.find('\n', start);
        const std::string line = data.substr(
            start, end == std::string::npos ? std::string::npos
                                            : end - start);
        if (line.rfind("x-teach\t", 0) == 0) {
            const auto f = split_tab(line);
            if (f.size() >= 5) {
                teach.accepted = std::stoul(f[1]);
                teach.rejected = std::stoul(f[2]);
                teach.edited = std::stoul(f[3]);
                for (std::size_t i = 5; i < f.size(); ++i)
                    teach.rejected_signatures.push_back(
                        unesc_field(f[i]));
                have_teach = true;
                have_records = true;
            }
        } else if (line.rfind("x-search\t", 0) == 0) {
            const auto f = split_tab(line);
            if (f.size() == 8) {
                lumen_cmddata::SavedSearch search;
                search.text = unesc_field(f[2]);
                search.kind_idx = std::stoi(f[3]);
                search.sort_idx = std::stoi(f[4]);
                search.tags = unesc_field(f[5]);
                search.favorites_only = f[6] == "1";
                search.locked_only = f[7] == "1";
                saved[unesc_field(f[1])] = search;
                have_records = true;
            }
        } else if (!line.empty() || end != std::string::npos) {
            catalog += line;
            if (end != std::string::npos) catalog += "\n";
        }
        if (end == std::string::npos) break;
        start = end + 1;
    }
    if (have_records) {
        if (have_teach) h->teach = teach;
        h->saved_searches = saved;
    }
    return catalog;
}
std::string snapshot_records(const lumen_cmddata* h) {
    std::string out = "x-teach\t" + std::to_string(h->teach.accepted) +
                      "\t" + std::to_string(h->teach.rejected) +
                      "\t" + std::to_string(h->teach.edited) + "\t" +
                      std::to_string(
                          h->teach.rejected_signatures.size());
    for (const auto& sig : h->teach.rejected_signatures)
        out += "\t" + esc_field(sig);
    out += "\n";
    for (const auto& [name, search] : h->saved_searches) {
        out += "x-search\t" + esc_field(name) + "\t" +
               esc_field(search.text) + "\t" +
               std::to_string(search.kind_idx) + "\t" +
               std::to_string(search.sort_idx) + "\t" +
               esc_field(search.tags) + "\t" +
               (search.favorites_only ? "1" : "0") + "\t" +
               (search.locked_only ? "1" : "0") + "\n";
    }
    return out;
}
} // namespace

int lumen_cmddata_request_output(lumen_cmddata* h, int enabled) {
    if (null_handle(h)) return 0;
    if (enabled)
        return h->fail(
            "output ON refused by interlock: preview only, TX OFF");
    return h->ok();
}
int lumen_cmddata_set_locked(lumen_cmddata* h, int kind_idx,
                             const char* name, int value) {
    if (null_handle(h)) return 0;
    EntryKind kind;
    if (!kind_from_idx(h, kind_idx, kind)) return 0;
    const std::string key = trim(str(name));
    return depth_op(h, [&](Profile& p) {
        set_locked(p, kind, key, value != 0);
    });
}
int lumen_cmddata_set_favorite(lumen_cmddata* h, int kind_idx,
                               const char* name, int value) {
    if (null_handle(h)) return 0;
    EntryKind kind;
    if (!kind_from_idx(h, kind_idx, kind)) return 0;
    const std::string key = trim(str(name));
    return depth_op(h, [&](Profile& p) {
        set_favorite(p, kind, key, value != 0);
    });
}
int lumen_cmddata_set_note(lumen_cmddata* h, int kind_idx,
                           const char* name, const char* note) {
    if (null_handle(h)) return 0;
    EntryKind kind;
    if (!kind_from_idx(h, kind_idx, kind)) return 0;
    const std::string key = trim(str(name));
    const std::string value = str(note);
    return depth_op(
        h, [&](Profile& p) { set_note(p, kind, key, value); });
}
int lumen_cmddata_set_tags(lumen_cmddata* h, int kind_idx,
                           const char* name, const char* tags_csv) {
    if (null_handle(h)) return 0;
    EntryKind kind;
    if (!kind_from_idx(h, kind_idx, kind)) return 0;
    const std::string key = trim(str(name));
    const auto tags = split_csv(tags_csv);
    return depth_op(
        h, [&](Profile& p) { set_tags(p, kind, key, tags); });
}
int lumen_cmddata_move_entry(lumen_cmddata* h, int kind_idx,
                             const char* name, int new_index) {
    if (null_handle(h)) return 0;
    EntryKind kind;
    if (!kind_from_idx(h, kind_idx, kind)) return 0;
    if (new_index < 0) return h->fail("move index out of range");
    const std::string key = trim(str(name));
    return depth_op(h, [&](Profile& p) {
        move_entry(p, kind, key,
                   static_cast<std::size_t>(new_index));
    });
}
int lumen_cmddata_rename_entry(lumen_cmddata* h, int kind_idx,
                               const char* name, const char* new_name) {
    if (null_handle(h)) return 0;
    EntryKind kind;
    if (!kind_from_idx(h, kind_idx, kind)) return 0;
    const std::string key = trim(str(name));
    const std::string renamed = trim(str(new_name));
    return depth_op(h, [&](Profile& p) {
        rename_entry(p, kind, key, renamed);
    });
}
int lumen_cmddata_duplicate_entry(lumen_cmddata* h, int kind_idx,
                                  const char* name,
                                  const char* new_name) {
    if (null_handle(h)) return 0;
    EntryKind kind;
    if (!kind_from_idx(h, kind_idx, kind)) return 0;
    const std::string key = trim(str(name));
    const std::string copy = trim(str(new_name));
    return depth_op(h, [&](Profile& p) {
        duplicate_entry(p, kind, key, copy);
    });
}
int lumen_cmddata_add_preset_from_macro(lumen_cmddata* h,
                                        const char* name,
                                        const char* macro_name) {
    if (null_handle(h)) return 0;
    const std::string preset = trim(str(name));
    const std::string macro = trim(str(macro_name));
    return depth_op(h, [&](Profile& p) {
        add_preset_from_macro(p, preset, macro);
    });
}
int lumen_cmddata_add_template_from_preset(lumen_cmddata* h,
                                           const char* name,
                                           const char* preset_name) {
    if (null_handle(h)) return 0;
    const std::string source = trim(str(name));
    const std::string preset = trim(str(preset_name));
    return depth_op(h, [&](Profile& p) {
        add_template_from_preset(p, source, preset);
    });
}
int lumen_cmddata_batch(lumen_cmddata* h, const char* op,
                        const char* ids_csv, const char* value_text,
                        int value_int) {
    if (null_handle(h)) return 0;
    Profile candidate = h->profile;
    try {
        h->batch = batch_entries(candidate, split_csv(ids_csv),
                                 str(op), str(value_text), value_int);
    } catch (const std::exception& e) {
        return h->fail(e.what());
    }
    h->batch_op = str(op);
    return h->commit(std::move(candidate));
}
int lumen_cmddata_report(lumen_cmddata* h, int format_idx) {
    if (null_handle(h)) return 0;
    try {
        h->report_text = report(h->profile, format_idx);
    } catch (const std::exception& e) {
        return h->fail(e.what());
    }
    return h->ok();
}
int lumen_cmddata_import_policy(lumen_cmddata* h, const char* data,
                                int policy_idx) {
    if (null_handle(h) || data == nullptr) return 0;
    if (policy_idx < 0 || policy_idx > 3)
        return h->fail("policy_idx out of range");
    Profile candidate = h->profile;
    try {
        bool records = false;
        const std::string catalog =
            strip_snapshot_records(h, data, records);
        h->import_result = import_policy(
            candidate, catalog,
            static_cast<ImportPolicy>(policy_idx));
    } catch (const std::exception& e) {
        return h->fail(e.what());
    }
    return h->commit(std::move(candidate));
}
int lumen_cmddata_search_filters(lumen_cmddata* h, const char* text,
                                 int kind_idx, int sort_idx,
                                 const char* tags_csv,
                                 int favorites_only, int locked_only) {
    if (null_handle(h)) return 0;
    if (kind_idx < -1 || kind_idx > 3)
        return h->fail("kind_idx out of range");
    if (sort_idx < 0 || sort_idx > 4)
        return h->fail("sort_idx out of range");
    try {
        (void)normalize_tags(split_csv(tags_csv));
    } catch (const std::exception& e) {
        return h->fail(e.what());
    }
    h->search_text = str(text);
    h->kind_idx = kind_idx;
    h->sort_idx = sort_idx;
    h->search_tags = str(tags_csv);
    h->favorites_only = favorites_only != 0;
    h->locked_only = locked_only != 0;
    return h->ok();
}
int lumen_cmddata_save_search(lumen_cmddata* h, const char* name) {
    if (null_handle(h)) return 0;
    const std::string key = trim(str(name));
    if (key.empty()) return h->fail("saved search name is empty");
    lumen_cmddata::SavedSearch search;
    search.text = h->search_text;
    search.kind_idx = h->kind_idx;
    search.sort_idx = h->sort_idx;
    search.tags = h->search_tags;
    search.favorites_only = h->favorites_only;
    search.locked_only = h->locked_only;
    h->saved_searches[key] = search;
    return h->ok();
}
int lumen_cmddata_apply_saved_search(lumen_cmddata* h,
                                     const char* name) {
    if (null_handle(h)) return 0;
    const auto it = h->saved_searches.find(trim(str(name)));
    if (it == h->saved_searches.end())
        return h->fail("saved search not found: " + trim(str(name)));
    h->search_text = it->second.text;
    h->kind_idx = it->second.kind_idx;
    h->sort_idx = it->second.sort_idx;
    h->search_tags = it->second.tags;
    h->favorites_only = it->second.favorites_only;
    h->locked_only = it->second.locked_only;
    return h->ok();
}
int lumen_cmddata_delete_saved_search(lumen_cmddata* h,
                                      const char* name) {
    if (null_handle(h)) return 0;
    if (h->saved_searches.erase(trim(str(name))) == 0)
        return h->fail("saved search not found: " + trim(str(name)));
    return h->ok();
}
int lumen_cmddata_propose(lumen_cmddata* h, const char* purpose,
                          const char* tags_csv, int favorite) {
    if (null_handle(h)) return 0;
    try {
        MacroRequest request;
        request.purpose = trim(str(purpose));
        request.tags = split_csv(tags_csv);
        request.favorite = favorite != 0;
        h->proposal = propose_macro(h->profile, request, h->teach);
        h->proposal_preview =
            h->proposal.valid
                ? preview_macro(h->profile, h->proposal.macro)
                : h->proposal.explain;
    } catch (const std::exception& e) {
        return h->fail(e.what());
    }
    if (!h->proposal.valid) return h->fail(h->proposal.explain);
    return h->ok();
}
int lumen_cmddata_preview_proposal(lumen_cmddata* h, const char* name) {
    if (null_handle(h)) return 0;
    if (!h->proposal.valid)
        return h->fail("no proposal to preview");
    const std::string key = trim(str(name));
    if (!key.empty() && key != h->proposal.macro.name)
        return h->fail("proposal name mismatch: " + key);
    h->proposal_preview = preview_macro(h->profile, h->proposal.macro);
    return h->ok();
}
int lumen_cmddata_apply_proposal(lumen_cmddata* h, const char* name) {
    if (null_handle(h)) return 0;
    if (!h->proposal.valid) return h->fail("no proposal to apply");
    const std::string key = trim(str(name));
    if (!key.empty() && key != h->proposal.macro.name)
        return h->fail("proposal name mismatch: " + key);
    const Macro macro = h->proposal.macro;
    const int rc = depth_op(h, [&](Profile& p) {
        if (std::find_if(p.macros.begin(), p.macros.end(),
                         [&](const Macro& m) {
                             return m.name == macro.name;
                         }) != p.macros.end())
            throw std::invalid_argument("macro already exists: " +
                                        macro.name);
        p.macros.push_back(macro);
        p.order.push_back(entry_key(EntryKind::Macro, macro.name));
    });
    if (rc) {
        h->proposal_preview =
            "applied as validated undoable intent; preview only, "
            "output blocked, TX OFF";
    }
    return rc;
}
int lumen_cmddata_teach(lumen_cmddata* h, int mode) {
    if (null_handle(h)) return 0;
    if (mode < 0 || mode > 2) return h->fail("teach mode out of range");
    if (!h->proposal.valid) return h->fail("no proposal for teach");
    if (mode == 0) ++h->teach.accepted;
    else if (mode == 2) ++h->teach.edited;
    else {
        ++h->teach.rejected;
        const auto signature = macro_signature(h->proposal.macro);
        if (std::find(h->teach.rejected_signatures.begin(),
                      h->teach.rejected_signatures.end(), signature) ==
            h->teach.rejected_signatures.end())
            h->teach.rejected_signatures.push_back(signature);
    }
    return h->ok();
}
int lumen_cmddata_export_data(const lumen_cmddata* h, char* out,
                              int cap) {
    if (h == nullptr) return 0;
    try {
        return copy_out(export_catalog(h->profile), out, cap);
    } catch (...) {
        return 0;
    }
}

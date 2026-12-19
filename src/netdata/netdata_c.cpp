#include "lumen/netdata/netdata_c.h"
#include "lumen/netdata/netdata.hpp"

#include <algorithm>
#include <cstdio>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

using namespace lumen::netdata;

int lumen_netdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    Registry registry;
    registry.install_builtin_templates();
    Node node; node.id="node1"; node.name="Stage Node"; node.protocol="artnet-listen";
    node.endpoint="192.168.1.50"; node.universe=1; node.tags={"stage"};
    registry.upsert_node(node);
    Filter filter; filter.text="stage";
    auto hits = registry.search(filter);
    auto encoded = registry.export_json();
    Registry restored;
    bool codec = encoded.ok() && restored.import_json(encoded.json).ok &&
                 restored.export_json().json == encoded.json;
    out[0]=static_cast<double>(registry.profile().nodes.size());
    out[1]=static_cast<double>(registry.profile().templates.size());
    out[2]=static_cast<double>(node.universe);
    out[3]=static_cast<double>(hits.size());
    out[4]=1.0; /* listen-only by construction */
    out[5]=static_cast<double>(encoded.json.size());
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

// "key=value;key2=value2" -> attribute map. A pair without '='
// keeps an empty key on purpose so the core validation refuses
// it instead of the C layer silently dropping user input.
std::map<std::string, std::string, std::less<>> parse_attrs(const char* text) {
    std::map<std::string, std::string, std::less<>> attrs;
    std::string cur;
    const std::string all = str(text);
    for (std::size_t i = 0; i <= all.size(); ++i) {
        if (i == all.size() || all[i] == ';') {
            const std::string pair = trim(cur);
            if (!pair.empty()) {
                const auto eq = pair.find('=');
                if (eq == std::string::npos) {
                    attrs[""] = pair;
                } else {
                    attrs[trim(pair.substr(0, eq))] =
                        trim(pair.substr(eq + 1));
                }
            }
            cur.clear();
        } else {
            cur.push_back(all[i]);
        }
    }
    return attrs;
}
std::string attrs_text(
        const std::map<std::string, std::string, std::less<>>& attrs) {
    std::string out;
    for (const auto& [key, value] : attrs) {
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

template <class Record>
std::string record_json(const Record& r) {
    return "{\"id\":" + jq(r.id) + ",\"name\":" + jq(r.name)
        + ",\"protocol\":" + jq(r.protocol)
        + ",\"endpoint\":" + jq(r.endpoint)
        + ",\"universe\":" + std::to_string(r.universe)
        + ",\"tagsText\":" + jq(join(r.tags, ","))
        + ",\"tags\":[" + [&] { std::string t; for (const auto& tag : r.tags) { if (!t.empty()) t += ","; t += jq(tag); } return t; }()
        + "],\"locked\":" + std::string(r.locked ? "true" : "false")
        + ",\"favorite\":" + std::string(r.favorite ? "true" : "false")
        + ",\"note\":" + jq(r.note)
        + ",\"attrsText\":" + jq(attrs_text(r.attributes)) + "}";
}

} // namespace

struct lumen_netdata {
    Registry registry;
    Filter filter;
    std::string last_error;
    BatchResult batch; bool batch_valid = false;
    ImportResult import_result; bool import_valid = false;
    std::string report_text;
    NodeProposal proposal;
    std::string proposal_preview;
    TeachFeedback teach;
    std::map<std::string, Filter, std::less<>> saved_searches;

    lumen_netdata() {
        // Seed demo, labelled: registry data only, no socket
        // opened, nothing discovered, listen-only, TX OFF.
        registry.install_builtin_templates();
        Profile profile = registry.profile();
        profile.name = "SeedDemoNet";
        registry.replace(profile);
        Node stage;
        stage.id = "node-stage"; stage.name = "Stage node (demo)";
        stage.protocol = "art-net"; stage.endpoint = "192.168.1.50";
        stage.universe = 1; stage.tags = {"stage", "demo"};
        stage.attributes = {{"note", "listen-only seed"}};
        stage.favorite = true; stage.note = "seed demo";
        registry.upsert_node(stage);
        Node foh;
        foh.id = "node-foh"; foh.name = "FOH node (demo)";
        foh.protocol = "sacn"; foh.endpoint = "192.168.1.60";
        foh.universe = 2; foh.tags = {"foh", "demo"};
        registry.upsert_node(foh);
        Node rdm;
        rdm.id = "node-rdm"; rdm.name = "RDM observer (demo)";
        rdm.protocol = "rdm"; rdm.endpoint = "";
        rdm.universe = 0; rdm.tags = {"rdm", "demo", "listen-only"};
        registry.upsert_node(rdm);
        filter.sort = SortField::Universe;
    }

    int fail(const std::string& message) {
        last_error = message;
        return 0;
    }
    int ok() {
        last_error.clear();
        return 1;
    }
    int from_status(const Status& status, const char* fallback) {
        if (!status)
            return fail(status.error.empty() ? fallback : status.error);
        return ok();
    }
};

lumen_netdata* lumen_netdata_create(void) { return new lumen_netdata(); }
void lumen_netdata_destroy(lumen_netdata* handle) { delete handle; }

int lumen_netdata_rename_profile(lumen_netdata* h, const char* name) {
    if (h == nullptr) return 0;
    Profile candidate = h->registry.profile();
    candidate.name = trim(str(name));
    // Core replace() validates the whole candidate (empty name
    // refused) before swapping: failed rename is atomic.
    return h->from_status(h->registry.replace(std::move(candidate)),
                          "core refused the profile name");
}
int lumen_netdata_set_node(lumen_netdata* h, const char* id,
                           const char* name, const char* protocol,
                           const char* endpoint, int universe,
                           const char* tags_csv, const char* attrs) {
    if (h == nullptr) return 0;
    if (universe < 0 || universe > 65535)
        return h->fail("universe out of range 0..65535");
    Node node;
    node.id = trim(str(id));
    node.name = str(name);
    node.protocol = trim(str(protocol));
    node.endpoint = trim(str(endpoint));
    node.universe = static_cast<std::uint16_t>(universe);
    node.tags = split_csv(tags_csv);
    node.attributes = parse_attrs(attrs);
    return h->from_status(h->registry.upsert_node(std::move(node)),
                          "core refused the node");
}
int lumen_netdata_remove_node(lumen_netdata* h, const char* id) {
    if (h == nullptr) return 0;
    if (!h->registry.erase_node(trim(str(id))))
        return h->fail("node not found");
    return h->ok();
}
int lumen_netdata_set_template(lumen_netdata* h, const char* id,
                               const char* name, const char* protocol,
                               const char* endpoint, int universe,
                               const char* tags_csv, const char* attrs) {
    if (h == nullptr) return 0;
    if (universe < 0 || universe > 65535)
        return h->fail("universe out of range 0..65535");
    NodeTemplate node_template;
    node_template.id = trim(str(id));
    node_template.name = str(name);
    node_template.protocol = trim(str(protocol));
    node_template.endpoint = trim(str(endpoint));
    node_template.universe = static_cast<std::uint16_t>(universe);
    node_template.tags = split_csv(tags_csv);
    node_template.attributes = parse_attrs(attrs);
    return h->from_status(
        h->registry.upsert_template(std::move(node_template)),
        "core refused the template");
}
int lumen_netdata_install_builtins(lumen_netdata* h) {
    if (h == nullptr) return 0;
    return h->from_status(h->registry.install_builtin_templates(),
                          "core refused the built-in templates");
}
int lumen_netdata_apply_template(lumen_netdata* h, const char* template_id,
                                 const char* node_id, const char* name,
                                 const char* endpoint) {
    if (h == nullptr) return 0;
    return h->from_status(
        h->registry.apply_template(trim(str(template_id)),
                                   trim(str(node_id)), str(name),
                                   trim(str(endpoint))),
        "core refused the template apply");
}
int lumen_netdata_import_json(lumen_netdata* h, const char* encoded) {
    if (h == nullptr || encoded == nullptr) return 0;
    return h->from_status(h->registry.import_json(encoded),
                          "invalid netdata profile JSON");
}
int lumen_netdata_search(lumen_netdata* h, const char* text,
                         const char* protocol, int universe,
                         const char* tags_csv, int sort_idx,
                         int descending) {
    if (h == nullptr) return 0;
    if (universe < -1 || universe > 65535)
        return h->fail("universe out of range -1..65535");
    if (sort_idx < 0 || sort_idx > 6)
        return h->fail("sort_idx out of range");
    Filter filter;
    filter.text = str(text);
    filter.protocol = trim(str(protocol));
    if (universe >= 0)
        filter.universe = static_cast<std::uint16_t>(universe);
    filter.required_tags = split_csv(tags_csv);
    filter.sort = static_cast<SortField>(sort_idx);
    filter.descending = descending != 0;
    h->filter = std::move(filter);
    return h->ok();
}

int lumen_netdata_state_json(const lumen_netdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    const auto encoded = h->registry.export_json();
    const std::string state = encoded.ok() ? encoded.json : "";
    Registry restored;
    const bool codec_ok = encoded.ok()
        && restored.import_json(state).ok
        && restored.export_json().json == state;
    const Profile& profile = h->registry.profile();
    const auto shown = h->registry.search(h->filter);
    std::set<std::uint16_t> universes;
    std::set<std::string> protocols;
    for (const auto& [id, node] : profile.nodes) {
        (void)id;
        universes.insert(node.universe);
        protocols.insert(node.protocol);
    }

    std::string j = "{";
    j += "\"profileName\":" + jq(profile.name);
    j += ",\"nodeCount\":" + std::to_string(profile.nodes.size());
    j += ",\"templateCount\":" + std::to_string(profile.templates.size());
    j += ",\"shownNodes\":" + std::to_string(shown.size());
    j += ",\"universeCount\":" + std::to_string(universes.size());
    j += ",\"protocolCount\":" + std::to_string(protocols.size());
    j += ",\"stateBytes\":" + std::to_string(state.size());
    j += ",\"codecOk\":" + std::string(codec_ok ? "true" : "false");
    j += ",\"listenOnly\":true";
    j += ",\"txOff\":true";
    const NetStats stats = h->registry.stats();
    j += ",\"lockedCount\":" + std::to_string(stats.locked);
    j += ",\"favoriteCount\":" + std::to_string(stats.favorites);
    j += ",\"issueCount\":" + std::to_string(stats.issue_count);
    j += ",\"diagnostics\":[";
    { bool f = true; for (const auto& d : stats.diagnostics) {
        { if (!f) j += ","; f = false; j += jq(d); } } }
    j += "]";
    j += ",\"registryOrder\":[";
    { bool f = true; for (const auto& id : h->registry.registry_order()) {
        { if (!f) j += ","; f = false; j += jq(id); } } }
    j += "]";
    j += ",\"reportText\":" + jq(h->report_text);
    j += ",\"teachAccepted\":" + std::to_string(h->teach.accepted);
    j += ",\"teachRejected\":" + std::to_string(h->teach.rejected);
    j += ",\"teachEdited\":" + std::to_string(h->teach.edited);
    j += ",\"savedSearches\":[";
    { bool f = true; for (const auto& entry : h->saved_searches) {
        { if (!f) j += ","; f = false; j += jq(entry.first); } } }
    j += "]";
    j += ",\"batch\":{\"valid\":" +
        std::string(h->batch_valid ? "true" : "false") +
        ",\"changed\":" + std::to_string(h->batch.changed) +
        ",\"locked\":" + std::to_string(h->batch.locked) +
        ",\"missing\":" + std::to_string(h->batch.missing) +
        ",\"skipped\":" + std::to_string(h->batch.skipped) + "}";
    j += ",\"importResult\":{\"valid\":" +
        std::string(h->import_valid ? "true" : "false") +
        ",\"added\":" + std::to_string(h->import_result.added) +
        ",\"replaced\":" + std::to_string(h->import_result.replaced) +
        ",\"renamed\":" + std::to_string(h->import_result.renamed) +
        ",\"skipped\":" + std::to_string(h->import_result.skipped) + "}";
    j += ",\"proposal\":{\"valid\":" +
        std::string(h->proposal.valid ? "true" : "false") +
        ",\"score\":" + std::to_string(h->proposal.score) +
        ",\"rationale\":" + jq(h->proposal.rationale) +
        ",\"explain\":" + jq(h->proposal.explain) +
        ",\"preview\":" + jq(h->proposal_preview) +
        ",\"node\":" + record_json(h->proposal.node) + "}";
    j += ",\"stateExport\":" + jq(state);
    j += ",\"templates\":[";
    bool first = true;
    for (const auto& [id, node_template] : profile.templates) {
        (void)id;
        if (!first) j += ",";
        first = false;
        j += record_json(node_template);
    }
    j += "],\"nodes\":[";
    first = true;
    for (const auto& node : shown) {
        if (!first) j += ",";
        first = false;
        j += record_json(node);
    }
    j += "]}";
    return copy_out(j, out, cap);
}

int lumen_netdata_encode(const lumen_netdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    const auto encoded = h->registry.export_json();
    if (!encoded.ok()) return 0;
    return copy_out(encoded.json, out, cap);
}
int lumen_netdata_decode(lumen_netdata* h, const char* data) {
    if (h == nullptr || data == nullptr) return 0;
    return h->from_status(h->registry.import_json(data),
                          "invalid netdata state");
}
const char* lumen_netdata_last_error(const lumen_netdata* h) {
    return h == nullptr ? "null handle" : h->last_error.c_str();
}

// ---- Depth C ABI (S24.91) -------------------------------------------
int lumen_netdata_request_output(lumen_netdata* h, int enabled) {
    if (h == nullptr) return 0;
    if (enabled != 0)
        return h->fail("output blocked: listen-only demo interlock, "
                       "no socket, TX OFF");
    return h->ok();
}
int lumen_netdata_set_locked(lumen_netdata* h, const char* id, int v) {
    if (h == nullptr) return 0;
    return h->from_status(h->registry.set_locked(trim(str(id)), v != 0),
                          "core refused lock change");
}
int lumen_netdata_set_favorite(lumen_netdata* h, const char* id, int v) {
    if (h == nullptr) return 0;
    return h->from_status(h->registry.set_favorite(trim(str(id)), v != 0),
                          "core refused favorite change");
}
int lumen_netdata_set_note(lumen_netdata* h, const char* id,
                           const char* note) {
    if (h == nullptr) return 0;
    return h->from_status(h->registry.set_note(trim(str(id)), str(note)),
                          "core refused note change");
}
int lumen_netdata_set_tags(lumen_netdata* h, const char* id,
                           const char* tags_csv) {
    if (h == nullptr) return 0;
    return h->from_status(
        h->registry.set_tags(trim(str(id)), split_csv(tags_csv)),
        "core refused tag change");
}
int lumen_netdata_move_node(lumen_netdata* h, const char* id,
                            int new_index) {
    if (h == nullptr) return 0;
    if (new_index < 0) return h->fail("move index out of range");
    return h->from_status(h->registry.move_node(
        trim(str(id)), static_cast<std::size_t>(new_index)),
        "core refused move");
}
int lumen_netdata_rename_node(lumen_netdata* h, const char* id,
                              const char* new_id) {
    if (h == nullptr) return 0;
    return h->from_status(
        h->registry.rename_node(trim(str(id)), trim(str(new_id))),
        "core refused rename");
}
int lumen_netdata_duplicate_node(lumen_netdata* h, const char* id,
                                 const char* new_id) {
    if (h == nullptr) return 0;
    return h->from_status(
        h->registry.duplicate_node(trim(str(id)), trim(str(new_id))),
        "core refused duplicate");
}
int lumen_netdata_remove_template(lumen_netdata* h, const char* id) {
    if (h == nullptr) return 0;
    if (!h->registry.erase_template(trim(str(id))))
        return h->fail("template not found or locked");
    return h->ok();
}
int lumen_netdata_rename_template(lumen_netdata* h, const char* id,
                                  const char* new_name) {
    if (h == nullptr) return 0;
    return h->from_status(h->registry.rename_template(
        trim(str(id)), trim(str(new_name))), "core refused rename");
}
int lumen_netdata_add_template_from_node(lumen_netdata* h,
        const char* template_id, const char* name, const char* node_id) {
    if (h == nullptr) return 0;
    return h->from_status(h->registry.add_template_from_node(
        trim(str(template_id)), trim(str(name)), trim(str(node_id))),
        "core refused template creation");
}
int lumen_netdata_batch(lumen_netdata* h, const char* op,
                        const char* ids_csv, const char* value_text,
                        int value_int) {
    if (h == nullptr) return 0;
    std::string error;
    BatchResult result = h->registry.batch_nodes(
        split_csv(ids_csv), trim(str(op)), str(value_text), value_int,
        &error);
    h->batch = result; h->batch_valid = result.valid;
    if (!result.valid)
        return h->fail(error.empty() ? "batch refused" : error);
    return h->ok();
}
int lumen_netdata_report(lumen_netdata* h, int format_idx) {
    if (h == nullptr) return 0;
    std::string error;
    const auto text = h->registry.report(format_idx, &error);
    if (!text) return h->fail(error.empty() ? "report refused" : error);
    h->report_text = *text;
    return h->ok();
}
int lumen_netdata_import_policy(lumen_netdata* h, const char* encoded,
                                int policy_idx) {
    if (h == nullptr || encoded == nullptr) return 0;
    if (policy_idx < 0 || policy_idx > 3)
        return h->fail("import policy out of range");
    ImportResult result;
    const Status status = h->registry.import_policy(
        encoded, static_cast<ImportPolicy>(policy_idx), &result);
    h->import_result = result; h->import_valid = status.ok;
    return h->from_status(status, "import policy refused");
}
int lumen_netdata_search_filters(lumen_netdata* h, const char* text,
        const char* protocol, int universe, const char* tags_csv,
        int sort_idx, int descending, int favorites_only,
        int locked_only) {
    if (h == nullptr) return 0;
    if (!lumen_netdata_search(h, text, protocol, universe, tags_csv,
                              sort_idx, descending))
        return 0;
    h->filter.favorites_only = favorites_only != 0;
    h->filter.locked_only = locked_only != 0;
    return h->ok();
}
int lumen_netdata_save_search(lumen_netdata* h, const char* name) {
    if (h == nullptr) return 0;
    const std::string key = trim(str(name));
    if (key.empty()) return h->fail("saved search name is required");
    h->saved_searches[key] = h->filter;
    return h->ok();
}
int lumen_netdata_apply_saved_search(lumen_netdata* h, const char* name) {
    if (h == nullptr) return 0;
    const auto it = h->saved_searches.find(trim(str(name)));
    if (it == h->saved_searches.end())
        return h->fail("saved search not found");
    h->filter = it->second;
    return h->ok();
}
int lumen_netdata_delete_saved_search(lumen_netdata* h, const char* name) {
    if (h == nullptr) return 0;
    if (!h->saved_searches.erase(trim(str(name))))
        return h->fail("saved search not found");
    return h->ok();
}
int lumen_netdata_propose(lumen_netdata* h, const char* purpose,
                          const char* tags_csv, int favorite,
                          int universe) {
    if (h == nullptr) return 0;
    if (universe < 0 || universe > 65535)
        return h->fail("universe out of range 0..65535");
    NodeRequest request;
    request.purpose = trim(str(purpose));
    request.tags = split_csv(tags_csv);
    request.favorite = favorite != 0;
    request.universe = static_cast<std::uint16_t>(universe);
    h->proposal = propose_node(h->registry.profile(), request, h->teach);
    h->proposal_preview =
        preview_node(h->registry.profile(), h->proposal.node);
    return h->proposal.valid ? h->ok() : h->fail("proposal invalid");
}
int lumen_netdata_preview_proposal(lumen_netdata* h, const char* node_id) {
    if (h == nullptr) return 0;
    if (!h->proposal.valid) return h->fail("no proposal to preview");
    Node node = h->proposal.node;
    const std::string wanted = trim(str(node_id));
    if (!wanted.empty()) node.id = wanted;
    h->proposal_preview = preview_node(h->registry.profile(), node);
    return h->ok();
}
int lumen_netdata_apply_proposal(lumen_netdata* h, const char* node_id) {
    if (h == nullptr) return 0;
    if (!h->proposal.valid) return h->fail("no proposal to apply");
    Node node = h->proposal.node;
    const std::string wanted = trim(str(node_id));
    if (!wanted.empty()) node.id = wanted;
    if (h->registry.find_node(node.id) != nullptr)
        return h->fail("proposal id already exists: rename first");
    // Validated insert of registry data only: endpoint empty,
    // no socket, no discovery, output blocked, TX OFF.
    return h->from_status(h->registry.upsert_node(std::move(node)),
                          "core refused proposal apply");
}
int lumen_netdata_teach(lumen_netdata* h, int mode) {
    if (h == nullptr) return 0;
    if (!h->proposal.valid) return h->fail("no proposal for teach");
    if (mode == 0) ++h->teach.accepted;
    else if (mode == 1) {
        ++h->teach.rejected;
        h->teach.rejected_signatures.push_back(
            node_signature(h->proposal.node));
    } else if (mode == 2) ++h->teach.edited;
    else return h->fail("teach mode out of range");
    return h->ok();
}
int lumen_netdata_export_data(const lumen_netdata* h, char* out, int cap) {
    return lumen_netdata_encode(h, out, cap);
}

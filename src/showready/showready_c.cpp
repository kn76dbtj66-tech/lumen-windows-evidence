// C ABI over lumen::showready for the Showready QML bridge (Nova
// UI-core). Stateful handle seeded with a labelled demo show; every
// intent is validated by the core Registry / isValidShow before it
// lands. Model only: evaluation never enables physical output,
// kPhysicalOutputEnabled stays false, TX OFF.
#include "lumen/showready/showready_c.h"
#include "lumen/showready/showready.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

using namespace lumen::showready;

struct lumen_showready {
    Registry registry;
    std::string show_id = "verdi-demo";
    ItemQuery item_query;
    FixtureQuery fixture_query;
    std::vector<std::string> preset_names;
    mutable std::string error;
};

namespace {

std::string str_or_empty(const char* s) { return s ? s : ""; }

int fail(lumen_showready* h, std::string message) {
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

std::string json_array(const std::vector<std::string>& values) {
    std::string r = "[";
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i) r += ",";
        r += quoted(values[i]);
    }
    return r + "]";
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

const Show* current(const lumen_showready* h) {
    return h ? h->registry.find(h->show_id) : nullptr;
}

// Replace the current show through the core validator; on rejection
// the registry keeps the previous show untouched.
int replace_show(lumen_showready* h, Show candidate,
                 const char* what) {
    if (!isValidShow(candidate) || !h->registry.upsertShow(candidate))
        return fail(h, std::string("core rejected ") + what);
    h->error.clear();
    return 1;
}

void seed(lumen_showready* h) {
    Show s;
    s.id = h->show_id;
    s.name = "Teatro Verdi (demo)";
    s.demoMode = true;
    s.items = standardChecklist();
    s.fixtures = {Fixture{"wash-1", "Wash 1", {"front"}, true},
                  Fixture{"beam-1", "Beam 1", {"back"}, false}};
    h->registry.upsertShow(s);
    // Labelled demo progress only; criticals stay pending, so the
    // core evaluation honestly reports not-ready with blockers.
    h->registry.setItemStatus(h->show_id, "patch_complete",
                              Status::Pass, "demo");
    h->registry.setItemStatus(h->show_id, "backup_saved",
                              Status::Warn, "demo: copia vecchia");
    h->registry.savePreset("pre-show", standardChecklist());
    h->preset_names = {"pre-show"};
}

}  // namespace

int lumen_showready_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    Registry reg;
    Show s; s.id = "verdi"; s.name = "Teatro Verdi"; s.demoMode = true;
    s.items = standardChecklist();
    s.fixtures = {Fixture{"wash-1", "Wash 1", {"front"}, true}, Fixture{"beam-1", "Beam 1", {"back"}, true}};
    reg.upsertShow(s);
    for (const auto& item : s.items) reg.setItemStatus("verdi", item.id, Status::Pass, "ok");
    const Show* show = reg.find("verdi");
    const auto ev = evaluate(*show);
    const auto enc = encode(*show);
    Show dec;
    const bool codec = decode(enc, dec) && encode(dec) == enc;
    out[0] = static_cast<double>(show->items.size());
    out[1] = ev.ready ? 1.0 : 0.0;
    out[2] = static_cast<double>(ev.pass);
    out[3] = static_cast<double>(ev.blockers.size());
    out[4] = static_cast<double>(show->fixtures.size());
    out[5] = kPhysicalOutputEnabled ? 1.0 : 0.0;
    out[6] = codec ? 1.0 : 0.0;
    return 7;
}

lumen_showready* lumen_showready_create(void) {
    auto* h = new lumen_showready();
    seed(h);
    return h;
}

void lumen_showready_destroy(lumen_showready* handle) { delete handle; }

int lumen_showready_set_item_status(lumen_showready* h,
                                    const char* item_id, int status,
                                    const char* detail) {
    if (!h || !current(h)) return fail(h, "showready handle/show missing");
    if (status < 0 || status > 3)
        return fail(h, "core rejected status code");
    if (!h->registry.setItemStatus(h->show_id, str_or_empty(item_id),
                                   static_cast<Status>(status),
                                   str_or_empty(detail)))
        return fail(h, "core rejected item status (unknown item?)");
    h->error.clear();
    return 1;
}

int lumen_showready_add_item(lumen_showready* h, const char* id,
                             const char* label, int critical) {
    if (!h || !current(h)) return fail(h, "showready handle/show missing");
    Show candidate = *current(h);
    candidate.items.push_back(ChecklistItem{str_or_empty(id),
                                            str_or_empty(label),
                                            critical != 0,
                                            Status::Pending, {}});
    return replace_show(h, std::move(candidate), "add item (dup/empty?)");
}

int lumen_showready_remove_item(lumen_showready* h, const char* item_id) {
    if (!h || !current(h)) return fail(h, "showready handle/show missing");
    Show candidate = *current(h);
    const std::string id = str_or_empty(item_id);
    const auto it = std::remove_if(
        candidate.items.begin(), candidate.items.end(),
        [&id](const ChecklistItem& i) { return i.id == id; });
    if (it == candidate.items.end())
        return fail(h, "core rejected remove item (unknown item)");
    candidate.items.erase(it, candidate.items.end());
    return replace_show(h, std::move(candidate), "remove item");
}

int lumen_showready_add_fixture(lumen_showready* h, const char* id,
                                const char* name, const char* tags_csv,
                                int tested) {
    if (!h || !current(h)) return fail(h, "showready handle/show missing");
    Fixture f{str_or_empty(id), str_or_empty(name),
              split_tags(str_or_empty(tags_csv)), tested != 0};
    // mergeFixtures is core-validated; a duplicate id merges tags and
    // ORs tested instead of duplicating the fixture.
    if (!h->registry.mergeFixtures(h->show_id, {f}))
        return fail(h, "core rejected add fixture (empty id/name?)");
    h->error.clear();
    return 1;
}

int lumen_showready_set_fixture_tested(lumen_showready* h,
                                       const char* fixture_id, int tested) {
    if (!h || !current(h)) return fail(h, "showready handle/show missing");
    Show candidate = *current(h);
    const std::string id = str_or_empty(fixture_id);
    bool found = false;
    for (Fixture& f : candidate.fixtures)
        if (f.id == id) { f.tested = tested != 0; found = true; }
    if (!found)
        return fail(h, "core rejected tested flag (unknown fixture)");
    return replace_show(h, std::move(candidate), "fixture tested flag");
}

int lumen_showready_remove_fixture(lumen_showready* h,
                                   const char* fixture_id) {
    if (!h || !current(h)) return fail(h, "showready handle/show missing");
    Show candidate = *current(h);
    const std::string id = str_or_empty(fixture_id);
    const auto it = std::remove_if(
        candidate.fixtures.begin(), candidate.fixtures.end(),
        [&id](const Fixture& f) { return f.id == id; });
    if (it == candidate.fixtures.end())
        return fail(h, "core rejected remove fixture (unknown fixture)");
    candidate.fixtures.erase(it, candidate.fixtures.end());
    return replace_show(h, std::move(candidate), "remove fixture");
}

int lumen_showready_search_items(lumen_showready* h, const char* text,
                                 int status_filter, int critical_filter,
                                 int sort_idx, int descending) {
    if (!h || !current(h)) return fail(h, "showready handle/show missing");
    if (status_filter < -1 || status_filter > 3 ||
        critical_filter < -1 || critical_filter > 1 ||
        sort_idx < 0 || sort_idx > 2)
        return fail(h, "core rejected item query");
    ItemQuery q;
    q.text = str_or_empty(text);
    if (status_filter >= 0) q.status = static_cast<Status>(status_filter);
    if (critical_filter >= 0) q.critical = critical_filter != 0;
    q.sortBy = static_cast<ItemSort>(sort_idx);
    q.descending = descending != 0;
    h->item_query = q;
    h->error.clear();
    return 1;
}

int lumen_showready_search_fixtures(lumen_showready* h, const char* text,
                                    int tested_filter, int sort_idx,
                                    int descending) {
    if (!h || !current(h)) return fail(h, "showready handle/show missing");
    if (tested_filter < -1 || tested_filter > 1 ||
        sort_idx < 0 || sort_idx > 1)
        return fail(h, "core rejected fixture query");
    FixtureQuery q;
    q.text = str_or_empty(text);
    if (tested_filter >= 0) q.tested = tested_filter != 0;
    q.sortBy = static_cast<FixtureSort>(sort_idx);
    q.descending = descending != 0;
    h->fixture_query = q;
    h->error.clear();
    return 1;
}

int lumen_showready_apply_template(lumen_showready* h, const char* name) {
    if (!h || !current(h)) return fail(h, "showready handle/show missing");
    if (!h->registry.applyTemplate(h->show_id, str_or_empty(name)))
        return fail(h, "core rejected template (unknown name?)");
    h->error.clear();
    return 1;
}

int lumen_showready_save_preset(lumen_showready* h, const char* name) {
    if (!h || !current(h)) return fail(h, "showready handle/show missing");
    const std::string n = str_or_empty(name);
    if (!h->registry.savePreset(n, current(h)->items))
        return fail(h, "core rejected save preset (empty name/items?)");
    if (std::find(h->preset_names.begin(), h->preset_names.end(), n) ==
        h->preset_names.end())
        h->preset_names.push_back(n);
    h->error.clear();
    return 1;
}

int lumen_showready_apply_preset(lumen_showready* h, const char* name) {
    if (!h || !current(h)) return fail(h, "showready handle/show missing");
    if (!h->registry.applyPreset(h->show_id, str_or_empty(name)))
        return fail(h, "core rejected preset (unknown name?)");
    h->error.clear();
    return 1;
}

int lumen_showready_state_json(const lumen_showready* h, char* out,
                               int cap) {
    const Show* show = current(h);
    if (!show) return 0;
    const Evaluation ev = evaluate(*show);
    const std::string enc = encode(*show);
    Show dec;
    const bool codec = !enc.empty() && decode(enc, dec) &&
                       encode(dec) == enc;
    const auto items = h->registry.searchItems(h->show_id, h->item_query);
    const auto fixtures =
        h->registry.searchFixtures(h->show_id, h->fixture_query);
    std::size_t tested = 0;
    for (const Fixture& f : show->fixtures) tested += f.tested ? 1 : 0;

    std::string r = "{";
    r += "\"showId\":" + quoted(show->id);
    r += ",\"showName\":" + quoted(show->name);
    r += ",\"demoMode\":true";
    r += ",\"physicalOutputEnabled\":false";
    r += ",\"ready\":" + std::string(ev.ready ? "true" : "false");
    r += ",\"itemCount\":" + std::to_string(show->items.size());
    r += ",\"shownItems\":" + std::to_string(items.size());
    r += ",\"fixtureCount\":" + std::to_string(show->fixtures.size());
    r += ",\"shownFixtures\":" + std::to_string(fixtures.size());
    r += ",\"testedCount\":" + std::to_string(tested);
    r += ",\"pass\":" + std::to_string(ev.pass);
    r += ",\"warn\":" + std::to_string(ev.warn);
    r += ",\"fail\":" + std::to_string(ev.fail);
    r += ",\"pending\":" + std::to_string(ev.pending);
    r += ",\"blockers\":" + json_array(ev.blockers);
    r += ",\"warnings\":" + json_array(ev.warnings);
    r += ",\"templates\":[\"standard\"]";
    r += ",\"presets\":" + json_array(h->preset_names);
    r += ",\"encodedBytes\":" + std::to_string(enc.size());
    r += ",\"codecOk\":" + std::string(codec ? "true" : "false");
    r += ",\"items\":[";
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (i) r += ",";
        const ChecklistItem& it = items[i];
        r += "{\"id\":" + quoted(it.id) + ",\"label\":" + quoted(it.label) +
             ",\"critical\":" + (it.critical ? "true" : "false") +
             ",\"status\":" + quoted(std::string(statusName(it.status))) +
             ",\"statusCode\":" +
             std::to_string(static_cast<int>(it.status)) +
             ",\"detail\":" + quoted(it.detail) + "}";
    }
    r += "],\"fixtures\":[";
    for (std::size_t i = 0; i < fixtures.size(); ++i) {
        if (i) r += ",";
        const Fixture& f = fixtures[i];
        r += "{\"id\":" + quoted(f.id) + ",\"name\":" + quoted(f.name) +
             ",\"tags\":" + json_array(f.tags) +
             ",\"tested\":" + (f.tested ? "true" : "false") + "}";
    }
    r += "]}";
    return copy_out(r, out, cap);
}

int lumen_showready_encode(const lumen_showready* h, char* out, int cap) {
    const Show* show = current(h);
    if (!show) return 0;
    const std::string enc = encode(*show);
    if (enc.empty()) return 0;
    return copy_out(enc, out, cap);
}

int lumen_showready_decode(lumen_showready* h, const char* data) {
    if (!h) return 0;
    Show decoded;
    if (!decode(str_or_empty(data), decoded))
        return fail(h, "core rejected decode snapshot");
    if (decoded.id != h->show_id)
        h->registry.eraseShow(h->show_id);
    h->show_id = decoded.id;
    if (!h->registry.upsertShow(decoded))
        return fail(h, "core rejected decoded show");
    h->error.clear();
    return 1;
}

const char* lumen_showready_last_error(const lumen_showready* h) {
    return h ? h->error.c_str() : "showready handle is null";
}

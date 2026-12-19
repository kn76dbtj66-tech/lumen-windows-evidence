#include "lumen/progdata/progdata_c.h"
#include "lumen/progdata/progdata.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

using namespace lumen::progdata;

namespace {

std::string str(const char* s) { return s ? std::string(s) : std::string(); }

std::string trim(std::string s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    const auto e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        const auto pos = s.find(sep, start);
        out.push_back(s.substr(start, pos == std::string::npos
                                          ? std::string::npos : pos - start));
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return out;
}

bool parse_fixtures(const std::string& csv, std::vector<FixtureId>& out,
                    std::string& error) {
    out.clear();
    if (trim(csv).empty()) return true;
    for (const auto& item : split(csv, ',')) {
        const std::string t = trim(item);
        FixtureId v{};
        const auto r = std::from_chars(t.data(), t.data() + t.size(), v);
        if (t.empty() || r.ec != std::errc{} || r.ptr != t.data() + t.size()) {
            error = "fixture list must be comma-separated fixture ids";
            return false;
        }
        out.push_back(v);
    }
    return true;
}

bool parse_values(const std::string& csv,
                  std::map<std::string, std::int32_t, std::less<>>& out,
                  std::string& error) {
    out.clear();
    if (trim(csv).empty()) return true;
    for (const auto& item : split(csv, ',')) {
        if (trim(item).empty()) continue;
        const auto eq = item.find('=');
        const std::string key = eq == std::string::npos
            ? std::string() : trim(item.substr(0, eq));
        const std::string num = eq == std::string::npos
            ? std::string() : trim(item.substr(eq + 1));
        std::int32_t v{};
        const auto r = std::from_chars(num.data(), num.data() + num.size(), v);
        if (eq == std::string::npos || key.empty() || r.ec != std::errc{} ||
            r.ptr != num.data() + num.size()) {
            error = "template values must be attribute=integer,...";
            return false;
        }
        if (!out.emplace(key, v).second) {
            error = "template value attributes must be unique";
            return false;
        }
    }
    return true;
}

std::string fixtures_csv(const std::vector<FixtureId>& fixtures) {
    std::string out;
    for (const auto f : fixtures) {
        if (!out.empty()) out += ",";
        out += std::to_string(f);
    }
    return out;
}

std::string values_csv(
        const std::map<std::string, std::int32_t, std::less<>>& values) {
    std::string out;
    for (const auto& [k, v] : values) {
        if (!out.empty()) out += ", ";
        out += k + "=" + std::to_string(v);
    }
    return out;
}

std::string json_esc(const std::string& s) {
    std::string out;
    for (const unsigned char ch : s) {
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
                } else out.push_back(static_cast<char>(ch));
        }
    }
    return out;
}
std::string jq(const std::string& s) { return "\"" + json_esc(s) + "\""; }

bool copy_out(const std::string& s, char* out, int cap) {
    if (!out || cap <= 0 ||
        s.size() + 1 > static_cast<std::size_t>(cap)) return false;
    std::memcpy(out, s.c_str(), s.size() + 1);
    return true;
}

template <typename Item>
std::string item_json(const Item& item) {
    std::string j = "{\"id\":" + jq(item.id) + ",\"name\":" + jq(item.name) +
        ",\"fixturesCsv\":" + jq(fixtures_csv(item.fixtures)) +
        ",\"fixtureCount\":" + std::to_string(item.fixtures.size()) +
        ",\"fixtures\":[";
    bool first = true;
    for (const auto f : item.fixtures) {
        if (!first) j += ",";
        first = false;
        j += std::to_string(f);
    }
    return j + "]}";
}

}  // namespace

struct lumen_progdata {
    Profile profile;
    std::string error;
    std::string group_query, selection_query;
    int group_fixture = -1, selection_fixture = -1;
    int group_min = -1, group_max = -1, selection_min = -1, selection_max = -1;
    int group_sort = 1, selection_sort = 1;
    bool group_desc = false, selection_desc = false;

    lumen_progdata() {
        /* Labelled demo seed (model only, TX OFF): groups/selections
           of a generic rig, two value templates, programmer values
           from a core template apply on the front wash group. */
        profile.name = "Demo Teatro (seed)";
        profile.registry.register_group(
            Group{"wash-front", "Wash frontali", {1, 2, 3, 4, 5, 6}});
        profile.registry.register_group(
            Group{"beam-back", "Beam fondo", {7, 8, 9, 10, 11, 12}});
        profile.registry.register_group(
            Group{"pc-front", "PC frontali", {13, 14, 15, 16}});
        profile.registry.register_selection(
            Selection{"odd-wash", "Wash dispari", {1, 3, 5}});
        profile.registry.register_selection(
            Selection{"even-wash", "Wash pari", {2, 4, 6}});
        register_template(profile, Preset{"warm", "Warm look",
            {{"dimmer", 80}, {"red", 200}, {"green", 120}, {"blue", 40}}});
        register_template(profile, Preset{"cool", "Cool look",
            {{"dimmer", 65}, {"red", 30}, {"green", 90}, {"blue", 220}}});
        apply_template(profile, "warm", {1, 2, 3, 4, 5, 6});
    }

    bool fail(std::string message) { error = std::move(message); return false; }
    bool ok() { error.clear(); return true; }
    bool from_status(const Status& s) {
        return s.ok ? ok() : fail(s.error);
    }
    /* Atomic swap: candidate must encode with the core codec. */
    bool swap(Profile candidate) {
        const auto enc = encode_profile(candidate);
        if (!enc.ok) return fail(enc.error);
        profile = std::move(candidate);
        return ok();
    }
};

int lumen_progdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    Profile profile; profile.name = "Studio Night";
    profile.registry.register_group(Group{"g1","Blue room",{5,2,5}});
    profile.registry.register_group(Group{"g2","Alpha",{2}});
    profile.registry.register_selection(Selection{"s1","Front",{8,3,8}});
    register_template(profile, Preset{"warm","Warm look",{{"dimmer",70},{"red",12}}});
    apply_template(profile, "warm", {9,2,9});
    auto hits = profile.registry.search_groups(SearchFilter{"BLUE"});
    auto encoded = export_profile(profile);
    bool codec = encoded.ok && import_profile(encoded.data).ok &&
                 encode_profile(import_profile(encoded.data).profile).data == encoded.data;
    out[0]=static_cast<double>(profile.registry.groups().size());
    out[1]=static_cast<double>(profile.registry.selections().size());
    out[2]=static_cast<double>(profile.templates.size());
    out[3]=static_cast<double>(profile.programmer.size());
    out[4]=static_cast<double>(hits.size());
    out[5]=encoded.ok?static_cast<double>(encoded.data.size()):0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}

lumen_progdata* lumen_progdata_create(void) { return new lumen_progdata(); }
void lumen_progdata_destroy(lumen_progdata* h) { delete h; }

int lumen_progdata_add_group(lumen_progdata* h, const char* id,
                             const char* name, const char* fixtures_csv) {
    if (!h) return 0;
    std::vector<FixtureId> fixtures; std::string err;
    if (!parse_fixtures(str(fixtures_csv), fixtures, err))
        return h->fail(err) ? 1 : 0;
    return h->from_status(h->profile.registry.register_group(
        Group{trim(str(id)), trim(str(name)), std::move(fixtures)})) ? 1 : 0;
}

int lumen_progdata_replace_group(lumen_progdata* h, const char* id,
                                 const char* name, const char* fixtures_csv) {
    if (!h) return 0;
    const std::string gid = trim(str(id));
    if (!h->profile.registry.find_group(gid))
        return h->fail("group does not exist") ? 1 : 0;
    std::vector<FixtureId> fixtures; std::string err;
    if (!parse_fixtures(str(fixtures_csv), fixtures, err))
        return h->fail(err) ? 1 : 0;
    Profile candidate = h->profile;
    candidate.registry.erase_group(gid);
    const auto s = candidate.registry.register_group(
        Group{gid, trim(str(name)), std::move(fixtures)});
    if (!s.ok) return h->fail(s.error) ? 1 : 0;
    return h->swap(std::move(candidate)) ? 1 : 0;
}

int lumen_progdata_remove_group(lumen_progdata* h, const char* id) {
    if (!h) return 0;
    if (!h->profile.registry.erase_group(trim(str(id))))
        return h->fail("group does not exist") ? 1 : 0;
    return h->ok() ? 1 : 0;
}

int lumen_progdata_add_selection(lumen_progdata* h, const char* id,
                                 const char* name, const char* fixtures_csv) {
    if (!h) return 0;
    std::vector<FixtureId> fixtures; std::string err;
    if (!parse_fixtures(str(fixtures_csv), fixtures, err))
        return h->fail(err) ? 1 : 0;
    return h->from_status(h->profile.registry.register_selection(
        Selection{trim(str(id)), trim(str(name)), std::move(fixtures)})) ? 1 : 0;
}

int lumen_progdata_replace_selection(lumen_progdata* h, const char* id,
                                     const char* name,
                                     const char* fixtures_csv) {
    if (!h) return 0;
    const std::string sid = trim(str(id));
    if (!h->profile.registry.find_selection(sid))
        return h->fail("selection does not exist") ? 1 : 0;
    std::vector<FixtureId> fixtures; std::string err;
    if (!parse_fixtures(str(fixtures_csv), fixtures, err))
        return h->fail(err) ? 1 : 0;
    Profile candidate = h->profile;
    candidate.registry.erase_selection(sid);
    const auto s = candidate.registry.register_selection(
        Selection{sid, trim(str(name)), std::move(fixtures)});
    if (!s.ok) return h->fail(s.error) ? 1 : 0;
    return h->swap(std::move(candidate)) ? 1 : 0;
}

int lumen_progdata_remove_selection(lumen_progdata* h, const char* id) {
    if (!h) return 0;
    if (!h->profile.registry.erase_selection(trim(str(id))))
        return h->fail("selection does not exist") ? 1 : 0;
    return h->ok() ? 1 : 0;
}

int lumen_progdata_add_template(lumen_progdata* h, const char* id,
                                const char* name, const char* values_csv) {
    if (!h) return 0;
    std::map<std::string, std::int32_t, std::less<>> values; std::string err;
    if (!parse_values(str(values_csv), values, err))
        return h->fail(err) ? 1 : 0;
    return h->from_status(register_template(h->profile,
        Preset{trim(str(id)), trim(str(name)), std::move(values)})) ? 1 : 0;
}

int lumen_progdata_replace_template(lumen_progdata* h, const char* id,
                                    const char* name, const char* values_csv) {
    if (!h) return 0;
    const std::string tid = trim(str(id));
    if (!find_template(h->profile, tid))
        return h->fail("template does not exist") ? 1 : 0;
    std::map<std::string, std::int32_t, std::less<>> values; std::string err;
    if (!parse_values(str(values_csv), values, err))
        return h->fail(err) ? 1 : 0;
    Profile candidate = h->profile;
    erase_template(candidate, tid);
    const auto s = register_template(candidate,
        Preset{tid, trim(str(name)), std::move(values)});
    if (!s.ok) return h->fail(s.error) ? 1 : 0;
    return h->swap(std::move(candidate)) ? 1 : 0;
}

int lumen_progdata_remove_template(lumen_progdata* h, const char* id) {
    if (!h) return 0;
    if (!erase_template(h->profile, trim(str(id))))
        return h->fail("template does not exist") ? 1 : 0;
    return h->ok() ? 1 : 0;
}

int lumen_progdata_apply_template(lumen_progdata* h, const char* template_id,
                                  const char* fixtures_csv) {
    if (!h) return 0;
    std::vector<FixtureId> fixtures; std::string err;
    if (!parse_fixtures(str(fixtures_csv), fixtures, err))
        return h->fail(err) ? 1 : 0;
    if (fixtures.empty())
        return h->fail("apply needs at least one fixture") ? 1 : 0;
    return h->from_status(apply_template(
        h->profile, trim(str(template_id)), fixtures)) ? 1 : 0;
}

int lumen_progdata_apply_template_group(lumen_progdata* h,
                                        const char* template_id,
                                        const char* group_id) {
    if (!h) return 0;
    const auto* group = h->profile.registry.find_group(trim(str(group_id)));
    if (!group) return h->fail("group does not exist") ? 1 : 0;
    if (group->fixtures.empty())
        return h->fail("group has no fixtures") ? 1 : 0;
    return h->from_status(apply_template(
        h->profile, trim(str(template_id)), group->fixtures)) ? 1 : 0;
}

int lumen_progdata_apply_template_selection(lumen_progdata* h,
                                            const char* template_id,
                                            const char* selection_id) {
    if (!h) return 0;
    const auto* sel =
        h->profile.registry.find_selection(trim(str(selection_id)));
    if (!sel) return h->fail("selection does not exist") ? 1 : 0;
    if (sel->fixtures.empty())
        return h->fail("selection has no fixtures") ? 1 : 0;
    return h->from_status(apply_template(
        h->profile, trim(str(template_id)), sel->fixtures)) ? 1 : 0;
}

int lumen_progdata_set_value(lumen_progdata* h, int fixture,
                             const char* attribute, int value) {
    if (!h) return 0;
    if (fixture < 0) return h->fail("fixture id must be >= 0") ? 1 : 0;
    return h->from_status(set_programmer_value(
        h->profile, static_cast<FixtureId>(fixture),
        trim(str(attribute)), static_cast<std::int32_t>(value))) ? 1 : 0;
}

int lumen_progdata_remove_value(lumen_progdata* h, int fixture,
                                const char* attribute) {
    if (!h) return 0;
    if (fixture < 0) return h->fail("fixture id must be >= 0") ? 1 : 0;
    Profile candidate = h->profile;
    const auto key = std::make_pair(static_cast<FixtureId>(fixture),
                                    trim(str(attribute)));
    if (candidate.programmer.erase(key) == 0)
        return h->fail("programmer value does not exist") ? 1 : 0;
    return h->swap(std::move(candidate)) ? 1 : 0;
}

int lumen_progdata_clear_programmer(lumen_progdata* h) {
    if (!h) return 0;
    clear_programmer(h->profile);
    return h->ok() ? 1 : 0;
}

int lumen_progdata_set_profile_name(lumen_progdata* h, const char* name) {
    if (!h) return 0;
    const std::string n = trim(str(name));
    if (n.empty()) return h->fail("profile name is empty") ? 1 : 0;
    Profile candidate = h->profile;
    candidate.name = n;
    return h->swap(std::move(candidate)) ? 1 : 0;
}

int lumen_progdata_import_profile(lumen_progdata* h, const char* encoded) {
    if (!h) return 0;
    auto decoded = decode_profile(str(encoded));
    if (!decoded.ok) return h->fail(decoded.error) ? 1 : 0;
    return h->swap(std::move(decoded.profile)) ? 1 : 0;
}

namespace {
SearchFilter make_filter(const std::string& text, int fixture,
                         int min_count, int max_count) {
    SearchFilter f;
    f.text = text;
    if (fixture >= 0) f.fixture = static_cast<FixtureId>(fixture);
    if (min_count >= 0) f.min_fixtures = static_cast<std::size_t>(min_count);
    if (max_count >= 0) f.max_fixtures = static_cast<std::size_t>(max_count);
    return f;
}
SortField sort_field(int idx) {
    return idx == 0 ? SortField::id
         : idx == 2 ? SortField::fixture_count : SortField::name;
}
}  // namespace

int lumen_progdata_search_groups(lumen_progdata* h, const char* text,
                                 int fixture, int min_count, int max_count,
                                 int sort_idx, int descending) {
    if (!h) return 0;
    h->group_query = trim(str(text));
    h->group_fixture = fixture; h->group_min = min_count;
    h->group_max = max_count;
    h->group_sort = std::clamp(sort_idx, 0, 2);
    h->group_desc = descending != 0;
    return h->ok() ? 1 : 0;
}

int lumen_progdata_search_selections(lumen_progdata* h, const char* text,
                                     int fixture, int min_count,
                                     int max_count, int sort_idx,
                                     int descending) {
    if (!h) return 0;
    h->selection_query = trim(str(text));
    h->selection_fixture = fixture; h->selection_min = min_count;
    h->selection_max = max_count;
    h->selection_sort = std::clamp(sort_idx, 0, 2);
    h->selection_desc = descending != 0;
    return h->ok() ? 1 : 0;
}

int lumen_progdata_state_json(const lumen_progdata* h, char* out, int cap) {
    if (!h) return 0;
    const auto groups = h->profile.registry.search_groups(
        make_filter(h->group_query, h->group_fixture, h->group_min,
                    h->group_max),
        sort_field(h->group_sort),
        h->group_desc ? SortDirection::descending : SortDirection::ascending);
    const auto selections = h->profile.registry.search_selections(
        make_filter(h->selection_query, h->selection_fixture,
                    h->selection_min, h->selection_max),
        sort_field(h->selection_sort),
        h->selection_desc ? SortDirection::descending
                          : SortDirection::ascending);
    const auto encoded = encode_profile(h->profile);
    const bool codec_ok = encoded.ok && decode_profile(encoded.data).ok &&
        encode_profile(decode_profile(encoded.data).profile).data ==
            encoded.data;
    std::string j = "{";
    j += "\"groupCount\":" +
         std::to_string(h->profile.registry.groups().size());
    j += ",\"shownGroups\":" + std::to_string(groups.size());
    j += ",\"selectionCount\":" +
         std::to_string(h->profile.registry.selections().size());
    j += ",\"shownSelections\":" + std::to_string(selections.size());
    j += ",\"templateCount\":" + std::to_string(h->profile.templates.size());
    j += ",\"valueCount\":" + std::to_string(h->profile.programmer.size());
    j += ",\"profileName\":" + jq(h->profile.name);
    j += ",\"profileBytes\":" +
         std::to_string(encoded.ok ? encoded.data.size() : 0);
    j += ",\"profileExport\":" + jq(encoded.ok ? encoded.data : std::string());
    j += ",\"codecOk\":" + std::string(codec_ok ? "true" : "false");
    j += ",\"groups\":[";
    bool first = true;
    for (const auto& g : groups) {
        if (!first) j += ",";
        first = false;
        j += item_json(g);
    }
    j += "],\"selections\":[";
    first = true;
    for (const auto& s : selections) {
        if (!first) j += ",";
        first = false;
        j += item_json(s);
    }
    j += "],\"templates\":[";
    first = true;
    for (const auto& [id, t] : h->profile.templates) {
        if (!first) j += ",";
        first = false;
        j += "{\"id\":" + jq(id) + ",\"name\":" + jq(t.name) +
             ",\"valuesText\":" + jq(values_csv(t.values)) + "}";
    }
    j += "],\"values\":[";
    first = true;
    for (const auto& [key, value] : h->profile.programmer) {
        if (!first) j += ",";
        first = false;
        j += "{\"fixture\":" + std::to_string(key.first) +
             ",\"attribute\":" + jq(key.second) +
             ",\"value\":" + std::to_string(value) + "}";
    }
    j += "]}";
    return copy_out(j, out, cap) ? 1 : 0;
}

int lumen_progdata_encode(const lumen_progdata* h, char* out, int cap) {
    if (!h) return 0;
    const auto encoded = encode_profile(h->profile);
    if (!encoded.ok) return 0;
    return copy_out(encoded.data, out, cap) ? 1 : 0;
}

int lumen_progdata_decode(lumen_progdata* h, const char* data) {
    return lumen_progdata_import_profile(h, data);
}

const char* lumen_progdata_last_error(const lumen_progdata* h) {
    return h ? h->error.c_str() : "null progdata handle";
}

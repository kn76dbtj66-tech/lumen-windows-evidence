#include "lumen/testdata/testdata_c.h"
#include "lumen/testdata/testdata.hpp"

#include <cstring>
#include <string>
#include <vector>

namespace {

using namespace lumen::testdata;

std::string str_or_empty(const char* value) {
    return value != nullptr ? std::string(value) : std::string();
}

std::string trim(const std::string& value) {
    const std::size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const std::size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::vector<std::string> split_on(const std::string& text, char sep,
                                  bool drop_empty) {
    std::vector<std::string> result;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t pos = text.find(sep, start);
        const std::string item = trim(text.substr(
            start, pos == std::string::npos ? std::string::npos : pos - start));
        if (!drop_empty || !item.empty()) result.push_back(item);
        if (pos == std::string::npos) break;
        start = pos + 1;
    }
    return result;
}

std::vector<std::string> split_csv(const char* csv) {
    return split_on(str_or_empty(csv), ',', true);
}

/* "id:name:category:tag1|tag2:1;..." -> cases (core validates ids). */
bool parse_cases(const char* spec, std::vector<TestCase>* cases,
                 std::string* error) {
    cases->clear();
    const std::string text = trim(str_or_empty(spec));
    if (text.empty()) return true;
    for (const std::string& item : split_on(text, ';', true)) {
        const std::vector<std::string> fields = split_on(item, ':', false);
        if (fields.size() != 5 ||
            (fields[4] != "0" && fields[4] != "1")) {
            *error = "caso non valido: " + item +
                     " (atteso id:nome:categoria:tag1|tag2:1)";
            return false;
        }
        TestCase test_case;
        test_case.id = fields[0];
        test_case.name = fields[1];
        test_case.category = fields[2];
        test_case.tags = split_on(fields[3], '|', true);
        test_case.enabled = fields[4] == "1";
        cases->push_back(test_case);
    }
    return true;
}

/* "key=value,key=value" -> profile values (core validates keys). */
bool parse_values(const char* csv, Profile* values, std::string* error) {
    values->clear();
    for (const std::string& item : split_csv(csv)) {
        const std::size_t eq = item.find('=');
        if (eq == std::string::npos || trim(item.substr(0, eq)).empty()) {
            *error = "valore non valido: " + item + " (atteso chiave=valore)";
            return false;
        }
        if (!set_value(*values, trim(item.substr(0, eq)),
                       trim(item.substr(eq + 1)))) {
            *error = "chiave profilo non valida: " + item;
            return false;
        }
    }
    return true;
}

std::string json_escape(const std::string& value) {
    std::string result;
    for (const char raw : value) {
        const auto c = static_cast<unsigned char>(raw);
        switch (c) {
        case '"': result += "\\\""; break;
        case '\\': result += "\\\\"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        default:
            if (c < 0x20u) {
                const char* digits = "0123456789abcdef";
                result += "\\u00";
                result.push_back(digits[c >> 4u]);
                result.push_back(digits[c & 0x0Fu]);
            } else {
                result.push_back(raw);
            }
        }
    }
    return result;
}

std::string tags_json(const std::vector<std::string>& tags) {
    std::string out = "[";
    for (std::size_t i = 0; i < tags.size(); ++i) {
        if (i != 0) out += ",";
        out += "\"" + json_escape(tags[i]) + "\"";
    }
    return out + "]";
}

std::string suite_json(const TestSuite& suite) {
    std::string out = "{\"id\":\"" + json_escape(suite.id) +
                      "\",\"name\":\"" + json_escape(suite.name) +
                      "\",\"description\":\"" +
                      json_escape(suite.description) + "\",\"cases\":[";
    std::size_t enabled = 0;
    for (std::size_t i = 0; i < suite.cases.size(); ++i) {
        const TestCase& c = suite.cases[i];
        if (c.enabled) ++enabled;
        if (i != 0) out += ",";
        out += "{\"id\":\"" + json_escape(c.id) + "\",\"name\":\"" +
               json_escape(c.name) + "\",\"category\":\"" +
               json_escape(c.category) + "\",\"tags\":" + tags_json(c.tags) +
               ",\"enabled\":" + (c.enabled ? "true" : "false") + "}";
    }
    out += "],\"caseCount\":" + std::to_string(suite.cases.size()) +
           ",\"enabledCount\":" + std::to_string(enabled) + "}";
    return out;
}

std::string values_json(const Profile& values) {
    std::string out = "[";
    bool first = true;
    for (const auto& [key, value] : values) {
        if (!first) out += ",";
        first = false;
        out += "{\"key\":\"" + json_escape(key) + "\",\"value\":\"" +
               json_escape(value) + "\"}";
    }
    return out + "]";
}

std::string template_json(const ProfileTemplate& entry) {
    return "{\"id\":\"" + json_escape(entry.id) + "\",\"name\":\"" +
           json_escape(entry.name) + "\",\"description\":\"" +
           json_escape(entry.description) + "\",\"kind\":\"" +
           (entry.kind == TemplateKind::preset ? "preset"
                                               : "profile_template") +
           "\",\"values\":" + values_json(entry.values) + "}";
}

int copy_out(const std::string& text, char* out, int cap) {
    if (out == nullptr || cap <= 0 ||
        text.size() + 1 > static_cast<std::size_t>(cap)) {
        return 0;
    }
    std::memcpy(out, text.c_str(), text.size() + 1);
    return 1;
}

/* Percent-escape for snapshot fields (keeps [A-Za-z0-9._-]). */
std::string esc(const std::string& value) {
    if (value.empty()) return "-"; /* sentinel, '-' itself is escaped */
    const char* digits = "0123456789ABCDEF";
    std::string result;
    for (const char raw : value) {
        const auto c = static_cast<unsigned char>(raw);
        const bool keep = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                          (c >= '0' && c <= '9') || c == '.' || c == '_';
        if (keep) {
            result.push_back(raw);
        } else {
            result.push_back('%');
            result.push_back(digits[c >> 4u]);
            result.push_back(digits[c & 0x0Fu]);
        }
    }
    return result;
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

bool unesc(const std::string& value, std::string* result) {
    if (value == "-") { result->clear(); return true; }
    result->clear();
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '%') {
            result->push_back(value[i]);
            continue;
        }
        if (i + 2 >= value.size()) return false;
        const int hi = hex_value(value[i + 1]);
        const int lo = hex_value(value[i + 2]);
        if (hi < 0 || lo < 0) return false;
        result->push_back(static_cast<char>((hi << 4) | lo));
        i += 2;
    }
    return true;
}

std::string join_esc(const std::vector<std::string>& values) {
    if (values.empty()) return "-";
    std::string result;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) result.push_back(',');
        result += esc(values[i]);
    }
    return result;
}

bool split_esc(const std::string& value, std::vector<std::string>* values) {
    values->clear();
    if (value.empty() || value == "-") return true;
    for (const std::string& item : split_on(value, ',', false)) {
        std::string decoded;
        if (!unesc(item, &decoded)) return false;
        values->push_back(decoded);
    }
    return true;
}

std::vector<std::string> split_spaces(const std::string& line) {
    std::vector<std::string> result;
    std::size_t start = 0;
    while (start < line.size()) {
        const std::size_t space = line.find(' ', start);
        result.push_back(line.substr(
            start, space == std::string::npos ? std::string::npos
                                              : space - start));
        if (space == std::string::npos) break;
        start = space + 1;
    }
    return result;
}

} // namespace

struct lumen_testdata {
    SuiteRegistry suites;
    TemplateRegistry templates;
    Profile profile;
    SuiteQuery suite_query;
    TemplateQuery template_query;
    std::string last_error;
};

namespace {

bool fail(lumen_testdata* handle, const std::string& message) {
    if (handle != nullptr) handle->last_error = message;
    return false;
}

bool ok(lumen_testdata* handle) {
    handle->last_error.clear();
    return true;
}

/* Atomic suite swap through core validation: on failure the old
   suite is restored untouched. */
bool replace_suite_core(lumen_testdata* handle, const TestSuite& suite,
                        std::string* error) {
    const TestSuite* existing = handle->suites.find(suite.id);
    if (existing == nullptr) {
        *error = "suite non trovata: " + suite.id;
        return false;
    }
    const TestSuite backup = *existing;
    handle->suites.erase(suite.id);
    if (!handle->suites.add(suite, error)) {
        std::string ignored;
        handle->suites.add(backup, &ignored);
        return false;
    }
    return true;
}

std::string encode_snapshot(const lumen_testdata& handle) {
    std::string out = "LUMEN-TESTDATA/1\n";
    for (const TestSuite& suite : handle.suites.search(SuiteQuery{})) {
        out += "suite " + esc(suite.id) + " " + esc(suite.name) + " " +
               esc(suite.description) + "\n";
        for (const TestCase& c : suite.cases) {
            out += "case " + esc(suite.id) + " " + esc(c.id) + " " +
                   esc(c.name) + " " + esc(c.category) + " " +
                   join_esc(c.tags) + " " + (c.enabled ? "1" : "0") + "\n";
        }
    }
    for (const ProfileTemplate& entry :
         handle.templates.search(TemplateQuery{})) {
        out += "template " + esc(entry.id) + " " + esc(entry.name) + " " +
               esc(entry.description) + " " +
               (entry.kind == TemplateKind::preset ? "0" : "1") + "\n";
        for (const auto& [key, value] : entry.values) {
            out += "tvalue " + esc(entry.id) + " " + esc(key) + " " +
                   esc(value) + "\n";
        }
    }
    for (const auto& [key, value] : handle.profile) {
        out += "pvalue " + esc(key) + " " + esc(value) + "\n";
    }
    return out;
}

} // namespace

int lumen_testdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    SuiteRegistry suites;
    TemplateRegistry templates;
    std::string error;
    TestSuite suite;
    suite.id = "core";
    suite.name = "Core";
    suite.description = "Demo suite";
    suite.cases = {{"dmx", "DMX merge", "core", {"dmx"}, true},
                   {"cue", "Cue tracking", "core", {"cue"}, true},
                   {"perf", "Perf budget", "perf", {"perf"}, false}};
    suites.add(suite, &error);
    ProfileTemplate tpl;
    tpl.id = "ci";
    tpl.name = "CI";
    tpl.description = "CI profile";
    tpl.kind = TemplateKind::preset;
    tpl.values = {{"config", "Release"}, {"jobs", "4"}};
    templates.add(tpl, &error);
    SuiteQuery query;
    query.text = "dmx";
    const auto hits = suites.search(query);
    Profile profile{{"config", "Release"}, {"jobs", "4"}};
    const auto encoded = export_profile(profile, &error);
    const auto decoded =
        encoded ? import_profile(*encoded, &error) : std::optional<Profile>{};
    const bool codec = decoded && *decoded == profile;
    out[0] = static_cast<double>(suites.size());
    out[1] = static_cast<double>(templates.size());
    out[2] = static_cast<double>(suite.cases.size());
    out[3] = 2.0;
    out[4] = static_cast<double>(hits.size());
    out[5] = encoded ? static_cast<double>(encoded->size()) : 0.0;
    out[6] = codec ? 1.0 : 0.0;
    return 7;
}

lumen_testdata* lumen_testdata_create(void) {
    auto* handle = new lumen_testdata();
    std::string error;
    /* Labelled demo seed (model only, no test/CI is ever run). */
    TestSuite core;
    core.id = "core";
    core.name = "Core DMX";
    core.description = "Suite demo core";
    core.cases = {{"dmx-merge", "DMX merge", "core", {"dmx", "merge"}, true},
                  {"cue-track", "Cue tracking", "playback", {"cue"}, true},
                  {"perf-budget", "Perf budget", "perf", {"perf"}, false}};
    handle->suites.add(core, &error);
    TestSuite ui;
    ui.id = "ui";
    ui.name = "UI Photon";
    ui.description = "Suite demo interfaccia";
    ui.cases = {{"qmllint", "QML lint", "ui", {"qml", "lint"}, true},
                {"offscreen", "Smoke offscreen", "ui", {"qml", "smoke"}, true}};
    handle->suites.add(ui, &error);
    ProfileTemplate ci;
    ci.id = "ci-release";
    ci.name = "CI Release";
    ci.description = "Template demo CI";
    ci.kind = TemplateKind::preset;
    ci.values = {{"config", "Release"}, {"jobs", "4"}};
    handle->templates.add(ci, &error);
    ProfileTemplate local;
    local.id = "locale-debug";
    local.name = "Locale Debug";
    local.description = "Template demo locale";
    local.kind = TemplateKind::profile_template;
    local.values = {{"config", "Debug"}, {"jobs", "2"}, {"asan", "on"}};
    handle->templates.add(local, &error);
    handle->profile = {{"config", "Release"}, {"jobs", "4"}};
    return handle;
}

void lumen_testdata_destroy(lumen_testdata* handle) { delete handle; }

int lumen_testdata_add_suite(lumen_testdata* handle, const char* id,
                             const char* name, const char* description,
                             const char* cases_spec) {
    if (handle == nullptr) return 0;
    TestSuite suite;
    suite.id = trim(str_or_empty(id));
    suite.name = trim(str_or_empty(name));
    suite.description = trim(str_or_empty(description));
    std::string error;
    if (!parse_cases(cases_spec, &suite.cases, &error)) {
        return fail(handle, error) ? 1 : 0;
    }
    if (!handle->suites.add(suite, &error)) {
        return fail(handle, error) ? 1 : 0;
    }
    return ok(handle) ? 1 : 0;
}

int lumen_testdata_replace_suite(lumen_testdata* handle, const char* id,
                                 const char* name, const char* description,
                                 const char* cases_spec) {
    if (handle == nullptr) return 0;
    TestSuite suite;
    suite.id = trim(str_or_empty(id));
    suite.name = trim(str_or_empty(name));
    suite.description = trim(str_or_empty(description));
    std::string error;
    if (!parse_cases(cases_spec, &suite.cases, &error) ||
        !replace_suite_core(handle, suite, &error)) {
        return fail(handle, error) ? 1 : 0;
    }
    return ok(handle) ? 1 : 0;
}

int lumen_testdata_remove_suite(lumen_testdata* handle, const char* id) {
    if (handle == nullptr) return 0;
    if (!handle->suites.erase(trim(str_or_empty(id)))) {
        return fail(handle, "suite non trovata: " + trim(str_or_empty(id)))
                   ? 1
                   : 0;
    }
    return ok(handle) ? 1 : 0;
}

int lumen_testdata_add_case(lumen_testdata* handle, const char* suite_id,
                            const char* case_id, const char* name,
                            const char* category, const char* tags_csv,
                            int enabled) {
    if (handle == nullptr) return 0;
    const TestSuite* existing =
        handle->suites.find(trim(str_or_empty(suite_id)));
    if (existing == nullptr) {
        return fail(handle,
                    "suite non trovata: " + trim(str_or_empty(suite_id)))
                   ? 1
                   : 0;
    }
    TestSuite suite = *existing;
    TestCase test_case;
    test_case.id = trim(str_or_empty(case_id));
    test_case.name = trim(str_or_empty(name));
    test_case.category = trim(str_or_empty(category));
    test_case.tags = split_csv(tags_csv);
    test_case.enabled = enabled != 0;
    suite.cases.push_back(test_case);
    std::string error;
    if (!replace_suite_core(handle, suite, &error)) {
        return fail(handle, error) ? 1 : 0;
    }
    return ok(handle) ? 1 : 0;
}

int lumen_testdata_set_case_enabled(lumen_testdata* handle,
                                    const char* suite_id,
                                    const char* case_id, int enabled) {
    if (handle == nullptr) return 0;
    const TestSuite* existing =
        handle->suites.find(trim(str_or_empty(suite_id)));
    if (existing == nullptr) {
        return fail(handle,
                    "suite non trovata: " + trim(str_or_empty(suite_id)))
                   ? 1
                   : 0;
    }
    TestSuite suite = *existing;
    bool found = false;
    for (TestCase& c : suite.cases) {
        if (c.id == trim(str_or_empty(case_id))) {
            c.enabled = enabled != 0;
            found = true;
        }
    }
    if (!found) {
        return fail(handle,
                    "caso non trovato: " + trim(str_or_empty(case_id)))
                   ? 1
                   : 0;
    }
    std::string error;
    if (!replace_suite_core(handle, suite, &error)) {
        return fail(handle, error) ? 1 : 0;
    }
    return ok(handle) ? 1 : 0;
}

int lumen_testdata_remove_case(lumen_testdata* handle, const char* suite_id,
                               const char* case_id) {
    if (handle == nullptr) return 0;
    const TestSuite* existing =
        handle->suites.find(trim(str_or_empty(suite_id)));
    if (existing == nullptr) {
        return fail(handle,
                    "suite non trovata: " + trim(str_or_empty(suite_id)))
                   ? 1
                   : 0;
    }
    TestSuite suite = *existing;
    const std::size_t before = suite.cases.size();
    std::vector<TestCase> kept;
    for (const TestCase& c : suite.cases) {
        if (c.id != trim(str_or_empty(case_id))) kept.push_back(c);
    }
    if (kept.size() == before) {
        return fail(handle,
                    "caso non trovato: " + trim(str_or_empty(case_id)))
                   ? 1
                   : 0;
    }
    suite.cases = kept;
    std::string error;
    if (!replace_suite_core(handle, suite, &error)) {
        return fail(handle, error) ? 1 : 0;
    }
    return ok(handle) ? 1 : 0;
}

int lumen_testdata_add_template(lumen_testdata* handle, const char* id,
                                const char* name, const char* description,
                                int kind, const char* values_csv) {
    if (handle == nullptr) return 0;
    if (kind != 0 && kind != 1) {
        return fail(handle, "tipo template non valido (0 preset, 1 profilo)")
                   ? 1
                   : 0;
    }
    ProfileTemplate entry;
    entry.id = trim(str_or_empty(id));
    entry.name = trim(str_or_empty(name));
    entry.description = trim(str_or_empty(description));
    entry.kind = kind == 0 ? TemplateKind::preset
                           : TemplateKind::profile_template;
    std::string error;
    if (!parse_values(values_csv, &entry.values, &error) ||
        !handle->templates.add(entry, &error)) {
        return fail(handle, error) ? 1 : 0;
    }
    return ok(handle) ? 1 : 0;
}

int lumen_testdata_remove_template(lumen_testdata* handle, const char* id) {
    if (handle == nullptr) return 0;
    if (!handle->templates.erase(trim(str_or_empty(id)))) {
        return fail(handle, "template non trovato: " + trim(str_or_empty(id)))
                   ? 1
                   : 0;
    }
    return ok(handle) ? 1 : 0;
}

int lumen_testdata_apply_template(lumen_testdata* handle, const char* id,
                                  int mode) {
    if (handle == nullptr) return 0;
    if (mode < 0 || mode > 2) {
        return fail(handle, "modo apply non valido (0 merge, 1 keep, 2 replace)")
                   ? 1
                   : 0;
    }
    Profile next = handle->profile;
    std::string error;
    const ApplyMode apply_mode = mode == 0   ? ApplyMode::merge
                                 : mode == 1 ? ApplyMode::keep_existing
                                             : ApplyMode::replace;
    if (!handle->templates.apply(trim(str_or_empty(id)), next, apply_mode,
                                 &error)) {
        return fail(handle, error) ? 1 : 0;
    }
    handle->profile = next;
    return ok(handle) ? 1 : 0;
}

int lumen_testdata_set_profile_value(lumen_testdata* handle, const char* key,
                                     const char* value) {
    if (handle == nullptr) return 0;
    if (!set_value(handle->profile, trim(str_or_empty(key)),
                   trim(str_or_empty(value)))) {
        return fail(handle, "chiave profilo vuota") ? 1 : 0;
    }
    return ok(handle) ? 1 : 0;
}

int lumen_testdata_erase_profile_value(lumen_testdata* handle,
                                       const char* key) {
    if (handle == nullptr) return 0;
    if (!erase_value(handle->profile, trim(str_or_empty(key)))) {
        return fail(handle, "chiave profilo non trovata: " +
                                trim(str_or_empty(key)))
                   ? 1
                   : 0;
    }
    return ok(handle) ? 1 : 0;
}

int lumen_testdata_import_profile(lumen_testdata* handle,
                                  const char* encoded) {
    if (handle == nullptr) return 0;
    std::string error;
    const auto decoded = import_profile(str_or_empty(encoded), &error);
    if (!decoded) return fail(handle, error) ? 1 : 0;
    handle->profile = *decoded;
    return ok(handle) ? 1 : 0;
}

int lumen_testdata_search_suites(lumen_testdata* handle, const char* text,
                                 const char* required_tags_csv,
                                 int enabled_only, int sort_idx,
                                 int descending) {
    if (handle == nullptr) return 0;
    if (sort_idx != 0 && sort_idx != 1) {
        return fail(handle, "sort suite non valido (0 id, 1 nome)") ? 1 : 0;
    }
    handle->suite_query.text = str_or_empty(text);
    handle->suite_query.required_tags = split_csv(required_tags_csv);
    handle->suite_query.enabled_only = enabled_only != 0;
    handle->suite_query.sort =
        sort_idx == 1 ? SortOrder::name : SortOrder::id;
    handle->suite_query.ascending = descending == 0;
    return ok(handle) ? 1 : 0;
}

int lumen_testdata_search_templates(lumen_testdata* handle, const char* text,
                                    int kind, int sort_idx, int descending) {
    if (handle == nullptr) return 0;
    if (kind < -1 || kind > 1 || (sort_idx != 0 && sort_idx != 1)) {
        return fail(handle, "ricerca template non valida") ? 1 : 0;
    }
    handle->template_query.text = str_or_empty(text);
    handle->template_query.kind =
        kind == -1 ? std::optional<TemplateKind>{}
                   : std::optional<TemplateKind>(
                         kind == 0 ? TemplateKind::preset
                                   : TemplateKind::profile_template);
    handle->template_query.sort =
        sort_idx == 1 ? SortOrder::name : SortOrder::id;
    handle->template_query.ascending = descending == 0;
    return ok(handle) ? 1 : 0;
}

int lumen_testdata_state_json(const lumen_testdata* handle, char* out,
                              int cap) {
    if (handle == nullptr) return 0;
    const auto shown_suites = handle->suites.search(handle->suite_query);
    const auto shown_templates =
        handle->templates.search(handle->template_query);
    std::size_t case_count = 0;
    std::size_t enabled_count = 0;
    for (const TestSuite& suite : handle->suites.search(SuiteQuery{})) {
        case_count += suite.cases.size();
        for (const TestCase& c : suite.cases) {
            if (c.enabled) ++enabled_count;
        }
    }
    std::string error;
    const auto exported = export_profile(handle->profile, &error);
    const auto round_trip =
        exported ? import_profile(*exported, &error)
                 : std::optional<Profile>{};
    const bool codec_ok = round_trip && *round_trip == handle->profile;
    std::string json = "{\"suiteCount\":" +
                       std::to_string(handle->suites.size()) +
                       ",\"shownSuites\":" +
                       std::to_string(shown_suites.size()) +
                       ",\"templateCount\":" +
                       std::to_string(handle->templates.size()) +
                       ",\"shownTemplates\":" +
                       std::to_string(shown_templates.size()) +
                       ",\"caseCount\":" + std::to_string(case_count) +
                       ",\"enabledCount\":" + std::to_string(enabled_count) +
                       ",\"profileBytes\":" +
                       std::to_string(exported ? exported->size() : 0) +
                       ",\"snapshotBytes\":" +
                       std::to_string(encode_snapshot(*handle).size()) +
                       ",\"codecOk\":" + (codec_ok ? "true" : "false") +
                       ",\"demoSeed\":true,\"physicalOutputEnabled\":false,"
                       "\"txOff\":true,\"suites\":[";
    for (std::size_t i = 0; i < shown_suites.size(); ++i) {
        if (i != 0) json += ",";
        json += suite_json(shown_suites[i]);
    }
    json += "],\"templates\":[";
    for (std::size_t i = 0; i < shown_templates.size(); ++i) {
        if (i != 0) json += ",";
        json += template_json(shown_templates[i]);
    }
    json += "],\"profile\":" + values_json(handle->profile) +
            ",\"profileExport\":\"" +
            json_escape(exported ? *exported : std::string()) + "\"}";
    return copy_out(json, out, cap);
}

int lumen_testdata_encode(const lumen_testdata* handle, char* out, int cap) {
    if (handle == nullptr) return 0;
    return copy_out(encode_snapshot(*handle), out, cap);
}

int lumen_testdata_decode(lumen_testdata* handle, const char* data) {
    if (handle == nullptr) return 0;
    const std::string text = str_or_empty(data);
    const std::string header = "LUMEN-TESTDATA/1\n";
    if (text.rfind(header, 0) != 0) {
        return fail(handle, "snapshot testdata non valido") ? 1 : 0;
    }
    /* Decode into a fresh handle through core validation, swap only
       on full success (atomic undo/redo). */
    lumen_testdata next;
    std::vector<TestSuite> suites;
    std::vector<ProfileTemplate> templates;
    std::size_t start = header.size();
    while (start < text.size()) {
        const std::size_t newline = text.find('\n', start);
        if (newline == std::string::npos) {
            return fail(handle, "snapshot testdata troncato") ? 1 : 0;
        }
        const std::vector<std::string> fields =
            split_spaces(text.substr(start, newline - start));
        start = newline + 1;
        if (fields.empty()) {
            return fail(handle, "snapshot testdata: riga vuota") ? 1 : 0;
        }
        std::vector<std::string> f(fields.size());
        for (std::size_t i = 1; i < fields.size(); ++i) {
            if (!unesc(fields[i], &f[i])) {
                return fail(handle, "snapshot testdata: escape non valido")
                           ? 1
                           : 0;
            }
        }
        if (fields[0] == "suite" && fields.size() == 4) {
            TestSuite suite;
            suite.id = f[1];
            suite.name = f[2];
            suite.description = f[3];
            suites.push_back(suite);
        } else if (fields[0] == "case" && fields.size() == 7 &&
                   !suites.empty() && suites.back().id == f[1] &&
                   (fields[6] == "0" || fields[6] == "1")) {
            TestCase c;
            c.id = f[2];
            c.name = f[3];
            c.category = f[4];
            if (!split_esc(fields[5], &c.tags)) {
                return fail(handle, "snapshot testdata: tag non validi")
                           ? 1
                           : 0;
            }
            c.enabled = fields[6] == "1";
            suites.back().cases.push_back(c);
        } else if (fields[0] == "template" && fields.size() == 5 &&
                   (fields[4] == "0" || fields[4] == "1")) {
            ProfileTemplate entry;
            entry.id = f[1];
            entry.name = f[2];
            entry.description = f[3];
            entry.kind = fields[4] == "0" ? TemplateKind::preset
                                          : TemplateKind::profile_template;
            templates.push_back(entry);
        } else if (fields[0] == "tvalue" && fields.size() == 4 &&
                   !templates.empty() && templates.back().id == f[1]) {
            if (!set_value(templates.back().values, f[2], f[3])) {
                return fail(handle, "snapshot testdata: chiave template vuota")
                           ? 1
                           : 0;
            }
        } else if (fields[0] == "pvalue" && fields.size() == 3) {
            if (!set_value(next.profile, f[1], f[2])) {
                return fail(handle, "snapshot testdata: chiave profilo vuota")
                           ? 1
                           : 0;
            }
        } else {
            return fail(handle, "snapshot testdata: riga non valida") ? 1 : 0;
        }
    }
    std::string error;
    for (const TestSuite& suite : suites) {
        if (!next.suites.add(suite, &error)) {
            return fail(handle, error) ? 1 : 0;
        }
    }
    for (const ProfileTemplate& entry : templates) {
        if (!next.templates.add(entry, &error)) {
            return fail(handle, error) ? 1 : 0;
        }
    }
    next.suite_query = handle->suite_query;
    next.template_query = handle->template_query;
    *handle = next;
    return ok(handle) ? 1 : 0;
}

const char* lumen_testdata_last_error(const lumen_testdata* handle) {
    return handle != nullptr ? handle->last_error.c_str() : "";
}

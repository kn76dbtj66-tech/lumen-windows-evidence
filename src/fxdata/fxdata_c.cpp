#include "lumen/fxdata/fxdata_c.h"
#include "lumen/fxdata/fxdata.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>
#include <vector>

using namespace lumen::fxdata;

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

bool parse_num(const std::string& text, double& value) {
    const std::string t = trim(text);
    if (t.empty()) return false;
    const auto r = std::from_chars(t.data(), t.data() + t.size(), value,
                                   std::chars_format::general);
    return r.ec == std::errc{} && r.ptr == t.data() + t.size() &&
           std::isfinite(value);
}

std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.10g", v);
    return buf;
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

/* Percent-escape for the snapshot codec (unreserved kept verbatim). */
bool unreserved(unsigned char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9') || ch == '-' || ch == '_' ||
           ch == '.' || ch == '~';
}
std::string esc(const std::string& s) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    for (const unsigned char ch : s) {
        if (unreserved(ch)) out.push_back(static_cast<char>(ch));
        else { out.push_back('%'); out.push_back(hex[ch >> 4]);
               out.push_back(hex[ch & 0x0F]); }
    }
    return out;
}
bool unesc(const std::string& s, std::string& out) {
    out.clear();
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%') {
            if (i + 2 >= s.size()) return false;
            auto hv = [](char c) {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                return -1;
            };
            const int hi = hv(s[i + 1]), lo = hv(s[i + 2]);
            if (hi < 0 || lo < 0) return false;
            out.push_back(static_cast<char>((hi << 4) | lo));
            i += 2;
        } else if (unreserved(static_cast<unsigned char>(s[i]))) {
            out.push_back(s[i]);
        } else return false;
    }
    return true;
}

bool parse_params(const std::string& spec, std::vector<ParameterSpec>& out,
                  std::string& error) {
    out.clear();
    if (trim(spec).empty()) return true;
    for (const auto& item : split(spec, ';')) {
        if (trim(item).empty()) continue;
        const auto f = split(item, ':');
        if (f.size() != 5) {
            error = "parameter spec must be key:min:max:default:integer";
            return false;
        }
        ParameterSpec p;
        p.key = trim(f[0]);
        if (!parse_num(f[1], p.minimum) || !parse_num(f[2], p.maximum) ||
            !parse_num(f[3], p.default_value)) {
            error = "parameter spec has a non-numeric range/default";
            return false;
        }
        const std::string flag = trim(f[4]);
        if (flag != "0" && flag != "1") {
            error = "parameter integer flag must be 0 or 1";
            return false;
        }
        p.integer = flag == "1";
        out.push_back(std::move(p));
    }
    return true;
}

bool parse_values(const std::string& csv, Values& out, std::string& error) {
    out.clear();
    if (trim(csv).empty()) return true;
    for (const auto& item : split(csv, ',')) {
        if (trim(item).empty()) continue;
        const auto eq = item.find('=');
        double v{};
        if (eq == std::string::npos ||
            !parse_num(item.substr(eq + 1), v)) {
            error = "template values must be key=value,key=value";
            return false;
        }
        const std::string key = trim(item.substr(0, eq));
        if (key.empty() || out.contains(key)) {
            error = "template value keys must be nonempty and unique";
            return false;
        }
        out.emplace(key, v);
    }
    return true;
}

std::string params_spec(const EffectDefinition& d) {
    std::string out;
    for (const auto& p : d.parameters) {
        if (!out.empty()) out += "; ";
        out += p.key + ":" + num(p.minimum) + ":" + num(p.maximum) + ":" +
               num(p.default_value) + ":" + (p.integer ? "1" : "0");
    }
    return out;
}

std::string values_csv(const Values& values) {
    std::string out;
    for (const auto& [k, v] : values) {
        if (!out.empty()) out += ", ";
        out += k + "=" + num(v);
    }
    return out;
}

bool copy_out(const std::string& s, char* out, int cap) {
    if (!out || cap <= 0 ||
        s.size() + 1 > static_cast<std::size_t>(cap)) return false;
    std::memcpy(out, s.c_str(), s.size() + 1);
    return true;
}

}  // namespace

struct lumen_fxdata {
    Registry registry = make_builtin_registry();
    TemplateLibrary templates = make_builtin_templates();
    Profile profile;
    std::string error;
    std::string def_query, def_category, tpl_query, tpl_effect;
    int def_sort = 0, tpl_sort = 0;
    bool def_desc = false, tpl_desc = false;

    lumen_fxdata() {
        profile.name = "Demo Teatro Verdi (seed)";
        std::string err;
        if (auto e = make_effect(registry, "phaser", "Lead phaser")) {
            if (const auto* t = templates.find("wide-sweep"))
                apply_template(*e, *t, registry, &err);
            profile.effects.push_back(*e);
        }
        if (auto e = make_effect(registry, "phaser", "Wash motion")) {
            if (const auto* t = templates.find("subtle-motion"))
                apply_template(*e, *t, registry, &err);
            profile.effects.push_back(*e);
        }
    }

    bool fail(std::string message) { error = std::move(message); return false; }
    bool ok() { error.clear(); return true; }

    /* Candidate registry must keep every template and profile effect
       valid; checked before any swap (atomic replace/remove). */
    bool validate_against(const Registry& reg, std::string& err) const {
        for (const auto& t : templates.all()) {
            auto probe = make_effect(reg, t.effect_id, "probe", &err);
            if (!probe) { err = "template " + t.id + ": " + err; return false; }
            if (!apply_template(*probe, t, reg, &err)) {
                err = "template " + t.id + ": " + err; return false;
            }
        }
        for (const auto& e : profile.effects) {
            if (!validate_effect(e, reg, &err)) {
                err = "effect " + e.name + ": " + err; return false;
            }
        }
        return true;
    }

    bool swap_registry(std::vector<EffectDefinition> defs) {
        Registry candidate;
        std::string err;
        for (auto& d : defs)
            if (!candidate.add(std::move(d), &err)) return fail(err);
        if (!validate_against(candidate, err)) return fail(err);
        registry = std::move(candidate);
        return ok();
    }

    std::string encode() const {
        std::string out = "LUMEN-FXDATA/1\n";
        for (const auto& d : registry.all())
            out += "D\t" + esc(d.id) + "\t" + esc(d.name) + "\t" +
                   esc(d.category) + "\t" + esc(params_spec(d)) + "\n";
        for (const auto& t : templates.all())
            out += "T\t" + esc(t.id) + "\t" + esc(t.name) + "\t" +
                   esc(t.effect_id) + "\t" + esc(values_csv(t.values)) + "\n";
        out += "P\t" + esc(profile.name) + "\n";
        for (const auto& e : profile.effects)
            out += "E\t" + esc(e.id) + "\t" + esc(e.name) + "\t" +
                   esc(values_csv(e.parameters)) + "\n";
        out += "Z\n";
        return out;
    }
};

int lumen_fxdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    auto registry = make_builtin_registry();
    auto templates = make_builtin_templates();
    auto effect = make_effect(registry, "phaser", "Lead phaser");
    std::string error;
    if (effect) { auto* wide = templates.find("wide-sweep");
        if (wide) apply_template(*effect, *wide, registry, &error); }
    Profile profile{"Night Show", effect ? std::vector<Effect>{*effect} : std::vector<Effect>{}};
    auto encoded = export_profile(profile, registry, &error);
    bool codec = encoded && import_profile(*encoded, registry, &error) &&
                 encode_profile(*import_profile(*encoded, registry, &error), registry, &error) == encoded;
    out[0]=static_cast<double>(registry.all().size());
    out[1]=static_cast<double>(templates.all().size());
    out[2]=effect?static_cast<double>(effect->parameters.size()):0.0;
    out[3]=effect?effect->parameters.at("depth"):0.0;
    out[4]=effect?effect->parameters.at("rate_hz"):0.0;
    out[5]=encoded?static_cast<double>(encoded->size()):0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}

lumen_fxdata* lumen_fxdata_create(void) { return new lumen_fxdata(); }
void lumen_fxdata_destroy(lumen_fxdata* h) { delete h; }

int lumen_fxdata_add_definition(lumen_fxdata* h, const char* id,
                                const char* name, const char* category,
                                const char* params_spec_text) {
    if (!h) return 0;
    EffectDefinition d{trim(str(id)), trim(str(name)), trim(str(category)), {}};
    std::string err;
    if (!parse_params(str(params_spec_text), d.parameters, err))
        return h->fail(err) ? 1 : 0;
    Registry candidate = h->registry;
    if (!candidate.add(std::move(d), &err)) return h->fail(err) ? 1 : 0;
    h->registry = std::move(candidate);
    return h->ok() ? 1 : 0;
}

int lumen_fxdata_replace_definition(lumen_fxdata* h, const char* id,
                                    const char* name, const char* category,
                                    const char* params_spec_text) {
    if (!h) return 0;
    const std::string did = trim(str(id));
    if (!h->registry.find(did))
        return h->fail("unknown effect id: " + did) ? 1 : 0;
    EffectDefinition d{did, trim(str(name)), trim(str(category)), {}};
    std::string err;
    if (!parse_params(str(params_spec_text), d.parameters, err))
        return h->fail(err) ? 1 : 0;
    auto defs = h->registry.all();
    for (auto& item : defs) if (item.id == did) item = d;
    return h->swap_registry(std::move(defs)) ? 1 : 0;
}

int lumen_fxdata_remove_definition(lumen_fxdata* h, const char* id) {
    if (!h) return 0;
    const std::string did = trim(str(id));
    if (!h->registry.find(did))
        return h->fail("unknown effect id: " + did) ? 1 : 0;
    for (const auto& t : h->templates.all())
        if (t.effect_id == did)
            return h->fail("definition in use by template " + t.id) ? 1 : 0;
    for (const auto& e : h->profile.effects)
        if (e.id == did)
            return h->fail("definition in use by effect " + e.name) ? 1 : 0;
    auto defs = h->registry.all();
    defs.erase(std::remove_if(defs.begin(), defs.end(),
               [&](const EffectDefinition& d) { return d.id == did; }),
               defs.end());
    return h->swap_registry(std::move(defs)) ? 1 : 0;
}

int lumen_fxdata_add_template(lumen_fxdata* h, const char* id,
                              const char* name, const char* effect_id,
                              const char* values) {
    if (!h) return 0;
    EffectTemplate t{trim(str(id)), trim(str(name)), trim(str(effect_id)), {}};
    std::string err;
    if (!parse_values(str(values), t.values, err))
        return h->fail(err) ? 1 : 0;
    auto probe = make_effect(h->registry, t.effect_id, "probe", &err);
    if (!probe) return h->fail(err) ? 1 : 0;
    if (!apply_template(*probe, t, h->registry, &err))
        return h->fail(err) ? 1 : 0;
    TemplateLibrary candidate = h->templates;
    if (!candidate.add(std::move(t), &err)) return h->fail(err) ? 1 : 0;
    h->templates = std::move(candidate);
    return h->ok() ? 1 : 0;
}

int lumen_fxdata_remove_template(lumen_fxdata* h, const char* id) {
    if (!h) return 0;
    const std::string tid = trim(str(id));
    if (!h->templates.find(tid))
        return h->fail("unknown template id: " + tid) ? 1 : 0;
    TemplateLibrary candidate;
    std::string err;
    for (auto& t : h->templates.all())
        if (t.id != tid && !candidate.add(std::move(t), &err))
            return h->fail(err) ? 1 : 0;
    h->templates = std::move(candidate);
    return h->ok() ? 1 : 0;
}

int lumen_fxdata_add_effect(lumen_fxdata* h, const char* effect_id,
                            const char* name) {
    if (!h) return 0;
    std::string err;
    auto e = make_effect(h->registry, trim(str(effect_id)),
                         trim(str(name)), &err);
    if (!e) return h->fail(err) ? 1 : 0;
    h->profile.effects.push_back(*e);
    return h->ok() ? 1 : 0;
}

static bool valid_index(lumen_fxdata* h, int index) {
    if (index < 0 ||
        static_cast<std::size_t>(index) >= h->profile.effects.size()) {
        h->fail("effect index out of range");
        return false;
    }
    return true;
}

int lumen_fxdata_remove_effect(lumen_fxdata* h, int index) {
    if (!h || !valid_index(h, index)) return 0;
    h->profile.effects.erase(h->profile.effects.begin() + index);
    return h->ok() ? 1 : 0;
}

int lumen_fxdata_rename_effect(lumen_fxdata* h, int index, const char* name) {
    if (!h || !valid_index(h, index)) return 0;
    const std::string n = trim(str(name));
    if (n.empty()) return h->fail("effect name is required") ? 1 : 0;
    h->profile.effects[static_cast<std::size_t>(index)].name = n;
    return h->ok() ? 1 : 0;
}

int lumen_fxdata_set_parameter(lumen_fxdata* h, int index, const char* key,
                               double value) {
    if (!h || !valid_index(h, index)) return 0;
    Effect candidate = h->profile.effects[static_cast<std::size_t>(index)];
    std::string err;
    if (!set_parameter(candidate, h->registry, trim(str(key)), value, &err))
        return h->fail(err) ? 1 : 0;
    h->profile.effects[static_cast<std::size_t>(index)] = std::move(candidate);
    return h->ok() ? 1 : 0;
}

int lumen_fxdata_apply_template(lumen_fxdata* h, int index,
                                const char* template_id) {
    if (!h || !valid_index(h, index)) return 0;
    const auto* t = h->templates.find(trim(str(template_id)));
    if (!t) return h->fail("unknown template id") ? 1 : 0;
    Effect candidate = h->profile.effects[static_cast<std::size_t>(index)];
    std::string err;
    if (!apply_template(candidate, *t, h->registry, &err))
        return h->fail(err) ? 1 : 0;
    h->profile.effects[static_cast<std::size_t>(index)] = std::move(candidate);
    return h->ok() ? 1 : 0;
}

int lumen_fxdata_set_profile_name(lumen_fxdata* h, const char* name) {
    if (!h) return 0;
    const std::string n = trim(str(name));
    if (n.empty()) return h->fail("profile name is required") ? 1 : 0;
    h->profile.name = n;
    return h->ok() ? 1 : 0;
}

int lumen_fxdata_import_profile(lumen_fxdata* h, const char* encoded) {
    if (!h) return 0;
    std::string err;
    auto decoded = import_profile(str(encoded), h->registry, &err);
    if (!decoded) return h->fail(err) ? 1 : 0;
    h->profile = std::move(*decoded);
    return h->ok() ? 1 : 0;
}

int lumen_fxdata_search_definitions(lumen_fxdata* h, const char* text,
                                    const char* category, int sort_idx,
                                    int descending) {
    if (!h) return 0;
    h->def_query = trim(str(text));
    h->def_category = trim(str(category));
    h->def_sort = std::clamp(sort_idx, 0, 2);
    h->def_desc = descending != 0;
    return h->ok() ? 1 : 0;
}

int lumen_fxdata_search_templates(lumen_fxdata* h, const char* text,
                                  const char* effect_id, int sort_idx,
                                  int descending) {
    if (!h) return 0;
    h->tpl_query = trim(str(text));
    h->tpl_effect = trim(str(effect_id));
    h->tpl_sort = std::clamp(sort_idx, 0, 2);
    h->tpl_desc = descending != 0;
    return h->ok() ? 1 : 0;
}

int lumen_fxdata_state_json(const lumen_fxdata* h, char* out, int cap) {
    if (!h) return 0;
    auto defs = sort_effects(
        h->registry.search(h->def_query, h->def_category),
        h->def_sort == 1 ? EffectSort::Name
                         : h->def_sort == 2 ? EffectSort::Category
                                            : EffectSort::Id,
        !h->def_desc);
    auto tpls = sort_templates(
        h->templates.search(h->tpl_query, h->tpl_effect),
        h->tpl_sort == 1 ? TemplateSort::Name
                         : h->tpl_sort == 2 ? TemplateSort::EffectId
                                            : TemplateSort::Id,
        !h->tpl_desc);
    std::string err;
    const auto exported = export_profile(h->profile, h->registry, &err);
    const bool codec_ok = exported &&
        import_profile(*exported, h->registry, &err).has_value();
    std::string j = "{";
    j += "\"definitionCount\":" + std::to_string(h->registry.all().size());
    j += ",\"shownDefinitions\":" + std::to_string(defs.size());
    j += ",\"templateCount\":" + std::to_string(h->templates.all().size());
    j += ",\"shownTemplates\":" + std::to_string(tpls.size());
    j += ",\"effectCount\":" + std::to_string(h->profile.effects.size());
    j += ",\"profileName\":" + jq(h->profile.name);
    j += ",\"profileBytes\":" +
         std::to_string(exported ? exported->size() : 0);
    j += ",\"profileExport\":" + jq(exported ? *exported : std::string());
    j += ",\"snapshotBytes\":" + std::to_string(h->encode().size());
    j += ",\"codecOk\":" + std::string(codec_ok ? "true" : "false");
    j += ",\"definitions\":[";
    bool first = true;
    for (const auto& d : defs) {
        if (!first) j += ",";
        first = false;
        j += "{\"id\":" + jq(d.id) + ",\"name\":" + jq(d.name) +
             ",\"category\":" + jq(d.category) +
             ",\"paramsSpec\":" + jq(params_spec(d)) + ",\"parameters\":[";
        bool fp = true;
        for (const auto& p : d.parameters) {
            if (!fp) j += ",";
            fp = false;
            j += "{\"key\":" + jq(p.key) + ",\"min\":" + num(p.minimum) +
                 ",\"max\":" + num(p.maximum) +
                 ",\"default\":" + num(p.default_value) +
                 ",\"integer\":" + (p.integer ? "true" : "false") + "}";
        }
        j += "]}";
    }
    j += "],\"templates\":[";
    first = true;
    for (const auto& t : tpls) {
        if (!first) j += ",";
        first = false;
        j += "{\"id\":" + jq(t.id) + ",\"name\":" + jq(t.name) +
             ",\"effectId\":" + jq(t.effect_id) +
             ",\"valuesText\":" + jq(values_csv(t.values)) + "}";
    }
    j += "],\"effects\":[";
    first = true;
    int index = 0;
    for (const auto& e : h->profile.effects) {
        if (!first) j += ",";
        first = false;
        j += "{\"index\":" + std::to_string(index++) +
             ",\"id\":" + jq(e.id) + ",\"name\":" + jq(e.name) +
             ",\"valuesText\":" + jq(values_csv(e.parameters)) +
             ",\"parameters\":[";
        bool fp = true;
        for (const auto& [k, v] : e.parameters) {
            if (!fp) j += ",";
            fp = false;
            j += "{\"key\":" + jq(k) + ",\"value\":" + num(v) + "}";
        }
        j += "]}";
    }
    j += "]}";
    return copy_out(j, out, cap) ? 1 : 0;
}

int lumen_fxdata_encode(const lumen_fxdata* h, char* out, int cap) {
    if (!h) return 0;
    return copy_out(h->encode(), out, cap) ? 1 : 0;
}

int lumen_fxdata_decode(lumen_fxdata* h, const char* data) {
    if (!h) return 0;
    const auto lines = split(str(data), '\n');
    if (lines.size() < 3 || trim(lines[0]) != "LUMEN-FXDATA/1")
        return h->fail("invalid fxdata snapshot header") ? 1 : 0;
    Registry reg;
    TemplateLibrary tpl;
    Profile profile;
    bool have_profile = false, done = false;
    for (std::size_t i = 1; i < lines.size() && !done; ++i) {
        const std::string line = trim(lines[i]);
        if (line.empty()) continue;
        if (line == "Z") { done = true; break; }
        const auto f = split(line, '\t');
        std::vector<std::string> v(f.size());
        for (std::size_t k = 1; k < f.size(); ++k)
            if (!unesc(f[k], v[k]))
                return h->fail("invalid snapshot escape") ? 1 : 0;
        std::string err;
        if (f[0] == "D" && f.size() == 5) {
            EffectDefinition d{v[1], v[2], v[3], {}};
            if (!parse_params(v[4], d.parameters, err) ||
                !reg.add(std::move(d), &err))
                return h->fail(err) ? 1 : 0;
        } else if (f[0] == "T" && f.size() == 5) {
            EffectTemplate t{v[1], v[2], v[3], {}};
            if (!parse_values(v[4], t.values, err) ||
                !tpl.add(std::move(t), &err))
                return h->fail(err) ? 1 : 0;
        } else if (f[0] == "P" && f.size() == 2) {
            profile.name = v[1];
            have_profile = true;
        } else if (f[0] == "E" && f.size() == 4 && have_profile) {
            auto e = make_effect(reg, v[1], v[2], &err);
            Values values;
            if (!e || !parse_values(v[3], values, err))
                return h->fail(err) ? 1 : 0;
            e->parameters = std::move(values);
            if (!validate_effect(*e, reg, &err))
                return h->fail(err) ? 1 : 0;
            profile.effects.push_back(*e);
        } else {
            return h->fail("invalid fxdata snapshot line") ? 1 : 0;
        }
    }
    if (!done || !have_profile)
        return h->fail("truncated fxdata snapshot") ? 1 : 0;
    /* Templates must be applicable against the decoded registry. */
    for (const auto& t : tpl.all()) {
        std::string err;
        auto probe = make_effect(reg, t.effect_id, "probe", &err);
        if (!probe || !apply_template(*probe, t, reg, &err))
            return h->fail("template " + t.id + ": " + err) ? 1 : 0;
    }
    h->registry = std::move(reg);
    h->templates = std::move(tpl);
    h->profile = std::move(profile);
    return h->ok() ? 1 : 0;
}

const char* lumen_fxdata_last_error(const lumen_fxdata* h) {
    return h ? h->error.c_str() : "null fxdata handle";
}

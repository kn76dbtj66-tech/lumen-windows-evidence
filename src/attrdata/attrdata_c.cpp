#include "lumen/attrdata/attrdata_c.h"
#include "lumen/attrdata/attrdata.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <set>
#include <string>
#include <vector>

using namespace lumen::attrdata;

int lumen_attrdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    Registry registry;
    registry.set(Attribute{"dimmer","Dimmer","%",0.75});
    registry.set(Attribute{"color","Color mix","",Color{12,34,56,0}});
    registry.set(Attribute{"beam","Beam position","deg",Beam{10.0,-5.0,2.0,1.0,0.5,0.0}});
    ColorRegistry colors; colors.add("Amber", Color{255,96,0,0}); colors.add("Blue", Color{0,32,255,0});
    PresetCatalog presets;
    presets.save(Preset{"stage","Stage look",{Attribute{"dimmer","Dimmer","%",0.5}}});
    TemplateCatalog templates;
    templates.save(AttributeTemplate{"quiet","Quiet template",{Attribute{"dimmer","Dimmer","%",0.1}}});
    SearchQuery query; query.text = "COLOR"; query.kind = Kind::Color;
    auto hits = registry.search(query);
    std::string encoded; bool enc = export_profile(registry, "Studio", encoded);
    Registry imported; bool codec = enc && import_profile(encoded, imported) && imported.all() == registry.all();
    out[0]=static_cast<double>(registry.size());
    out[1]=static_cast<double>(colors.search().size());
    out[2]=static_cast<double>(presets.all().size());
    out[3]=static_cast<double>(templates.all().size());
    out[4]=static_cast<double>(hits.size());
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

std::vector<std::string> split_csv(const char* text) {
    std::vector<std::string> parts;
    if (text == nullptr) return parts;
    std::string cur;
    for (const char* p = text; ; ++p) {
        if (*p == ',' || *p == '\0') {
            parts.push_back(trim(cur));
            cur.clear();
            if (*p == '\0') break;
        } else {
            cur.push_back(*p);
        }
    }
    return parts;
}

bool parse_double_strict(const std::string& text, double& out) {
    if (text.empty()) return false;
    char* end = nullptr;
    out = std::strtod(text.c_str(), &end);
    return end != text.c_str() && *end == '\0' && std::isfinite(out);
}

bool parse_value(const std::string& kind, const char* csv, Value& out,
                 std::string& error) {
    const auto parts = split_csv(csv);
    std::array<double, 6> nums{};
    auto doubles = [&](std::size_t n) {
        if (parts.size() != n) return false;
        for (std::size_t i = 0; i < n; ++i)
            if (!parse_double_strict(parts[i], nums[i])) return false;
        return true;
    };
    if (kind == "scalar") {
        if (!doubles(1)) { error = "scalar value must be one finite number"; return false; }
        out = nums[0];
    } else if (kind == "color") {
        if (parts.size() != 4) { error = "color value must be r,g,b,w"; return false; }
        std::array<unsigned int, 4> ch{};
        for (std::size_t i = 0; i < 4; ++i) {
            const auto r = std::from_chars(parts[i].data(),
                                           parts[i].data() + parts[i].size(),
                                           ch[i]);
            if (r.ec != std::errc{} || r.ptr != parts[i].data() + parts[i].size()
                || ch[i] > 255U) {
                error = "color channels must be integers 0-255";
                return false;
            }
        }
        out = Color{static_cast<std::uint8_t>(ch[0]),
                    static_cast<std::uint8_t>(ch[1]),
                    static_cast<std::uint8_t>(ch[2]),
                    static_cast<std::uint8_t>(ch[3])};
    } else if (kind == "beam") {
        if (!doubles(6)) { error = "beam value must be pan,tilt,zoom,focus,iris,shutter"; return false; }
        out = Beam{nums[0], nums[1], nums[2], nums[3], nums[4], nums[5]};
    } else if (kind == "depth") {
        if (!doubles(3)) { error = "depth value must be near,far,focus (mm)"; return false; }
        out = Depth{nums[0], nums[1], nums[2]};
    } else {
        error = "kind must be scalar, color, beam or depth";
        return false;
    }
    return true;
}

std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.17g", v);
    return buf;
}
std::string num_short(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%g", v);
    return buf;
}

std::string value_csv(const Value& value) {
    if (const auto* s = std::get_if<double>(&value)) return num(*s);
    if (const auto* c = std::get_if<Color>(&value))
        return std::to_string(c->r) + "," + std::to_string(c->g) + ","
             + std::to_string(c->b) + "," + std::to_string(c->w);
    if (const auto* b = std::get_if<Beam>(&value))
        return num(b->pan) + "," + num(b->tilt) + "," + num(b->zoom) + ","
             + num(b->focus) + "," + num(b->iris) + "," + num(b->shutter);
    const auto& d = std::get<Depth>(value);
    return num(d.near_mm) + "," + num(d.far_mm) + "," + num(d.focus_mm);
}

std::string value_text(const Attribute& a) {
    if (const auto* s = std::get_if<double>(&a.value))
        return num_short(*s) + (a.unit.empty() ? "" : " " + a.unit);
    if (const auto* c = std::get_if<Color>(&a.value))
        return "R" + std::to_string(c->r) + " G" + std::to_string(c->g)
             + " B" + std::to_string(c->b) + " W" + std::to_string(c->w);
    if (const auto* b = std::get_if<Beam>(&a.value))
        return "pan " + num_short(b->pan) + " tilt " + num_short(b->tilt)
             + " zoom " + num_short(b->zoom) + " focus " + num_short(b->focus)
             + " iris " + num_short(b->iris) + " shutter " + num_short(b->shutter);
    const auto& d = std::get<Depth>(a.value);
    return "near " + num_short(d.near_mm) + " focus " + num_short(d.focus_mm)
         + " far " + num_short(d.far_mm) + " mm";
}

std::string hex_color(const Color& c) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", c.r, c.g, c.b);
    return buf;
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

// Snapshot field escaping: %XX for anything outside [A-Za-z0-9._-].
std::string esc(const std::string& s) {
    std::string out;
    for (unsigned char ch : s) {
        const bool safe = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')
                       || (ch >= '0' && ch <= '9') || ch == '.' || ch == '_'
                       || ch == '-';
        if (safe) {
            out.push_back(static_cast<char>(ch));
        } else {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", ch);
            out += buf;
        }
    }
    return out;
}
bool unesc(const std::string& s, std::string& out) {
    out.clear();
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '%') { out.push_back(s[i]); continue; }
        if (i + 2 >= s.size()) return false;
        unsigned int v = 0;
        const auto r = std::from_chars(s.data() + i + 1, s.data() + i + 3, v, 16);
        if (r.ec != std::errc{} || r.ptr != s.data() + i + 3) return false;
        out.push_back(static_cast<char>(v));
        i += 2;
    }
    return true;
}
std::vector<std::string> split_tab(const std::string& line) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    while (true) {
        const auto end = line.find('\t', start);
        if (end == std::string::npos) { parts.push_back(line.substr(start)); break; }
        parts.push_back(line.substr(start, end - start));
        start = end + 1;
    }
    return parts;
}

int copy_out(const std::string& text, char* out, int cap) {
    if (out == nullptr || cap <= 0
        || static_cast<int>(text.size()) + 1 > cap)
        return 0;
    std::copy(text.begin(), text.end(), out);
    out[text.size()] = '\0';
    return 1;
}

} // namespace

struct lumen_attrdata {
    Registry registry;
    ColorRegistry colors;
    Catalog presets;
    Catalog templates;
    std::string profile_name = "Seed demo attributi";
    SearchQuery attr_query;
    std::string color_text;
    bool color_desc = false;
    std::string preset_text;
    bool preset_desc = false;
    std::string last_error;

    lumen_attrdata() {
        registry.set(Attribute{"dimmer", "Dimmer", "%", 75.0});
        registry.set(Attribute{"color", "Colore mix", "", Color{255, 96, 0, 0}});
        registry.set(Attribute{"beam", "Beam", "deg",
                               Beam{10.0, -5.0, 35.0, 50.0, 80.0, 0.0}});
        registry.set(Attribute{"depth", "Depth range", "mm",
                               Depth{2000.0, 12000.0, 6000.0}});
        registry.set(Attribute{"strobe", "Strobe", "Hz", 0.0});
        colors.add("Amber", Color{255, 96, 0, 0});
        colors.add("Blue", Color{0, 32, 255, 0});
        colors.add("Cyan", Color{0, 211, 238, 0});
        colors.add("Warm white", Color{255, 214, 170, 255});
        presets.save(Preset{"stage", "Stage look",
                            {Attribute{"dimmer", "Dimmer", "%", 50.0},
                             Attribute{"color", "Colore mix", "",
                                       Color{0, 32, 255, 0}}}});
        presets.save(Preset{"full", "Full open",
                            {Attribute{"dimmer", "Dimmer", "%", 100.0},
                             Attribute{"strobe", "Strobe", "Hz", 0.0}}});
        templates.save(AttributeTemplate{
            "quiet", "Quiet template",
            {Attribute{"dimmer", "Dimmer", "%", 10.0}}});
        attr_query.sort = SortKey::Label;
    }

    int fail(const std::string& message) {
        last_error = message;
        return 0;
    }
    int ok() {
        last_error.clear();
        return 1;
    }

    std::string snapshot() const {
        std::string out = "LUMEN-ATTRDATA-UI/1\nP\t" + esc(profile_name) + "\n";
        auto attr_line = [&out](char tag, const Attribute& a) {
            out.push_back(tag);
            out += "\t" + esc(a.id) + "\t" + esc(a.label) + "\t" + esc(a.unit)
                 + "\t" + std::string(kind_name(kind_of(a.value)))
                 + "\t" + value_csv(a.value) + "\n";
        };
        for (const auto& a : registry.all()) attr_line('A', a);
        for (const auto& c : colors.search())
            out += "C\t" + esc(c.name) + "\t"
                 + value_csv(Value{c.value}) + "\n";
        auto catalog = [&out, &attr_line](char tag, const Catalog& cat) {
            for (const auto& p : cat.all()) {
                out.push_back(tag);
                out += "\t" + esc(p.id) + "\t" + esc(p.name) + "\n";
                for (const auto& a : p.attributes) attr_line('a', a);
            }
        };
        catalog('S', presets);
        catalog('T', templates);
        return out;
    }

    bool restore(const std::string& text, std::string& error) {
        lumen_attrdata fresh;
        fresh.registry.replace({}, &error);
        fresh.colors = ColorRegistry{};
        fresh.presets = Catalog{};
        fresh.templates = Catalog{};
        bool header = false, profile = false;
        Catalog* current_cat = nullptr;
        Preset current;
        bool in_preset = false;
        auto flush = [&]() -> bool {
            if (!in_preset) return true;
            in_preset = false;
            return current_cat->save(current, &error);
        };
        std::size_t pos = 0;
        while (pos < text.size()) {
            const auto end = text.find('\n', pos);
            std::string line = end == std::string::npos
                ? text.substr(pos) : text.substr(pos, end - pos);
            pos = end == std::string::npos ? text.size() : end + 1;
            if (!line.empty() && line.back() == '\r') line.pop_back();
            if (line.empty()) { error = "blank line in snapshot"; return false; }
            if (!header) {
                if (line != "LUMEN-ATTRDATA-UI/1") {
                    error = "unsupported snapshot header";
                    return false;
                }
                header = true;
                continue;
            }
            const auto f = split_tab(line);
            auto parse_attr = [&](Attribute& a) -> bool {
                if (f.size() != 6) { error = "invalid attribute record"; return false; }
                Value value;
                if (!unesc(f[1], a.id) || !unesc(f[2], a.label)
                    || !unesc(f[3], a.unit)
                    || !parse_value(f[4], f[5].c_str(), value, error))
                    return false;
                a.value = value;
                return valid(a, &error);
            };
            if (f[0] == "P" && f.size() == 2 && !profile) {
                if (!unesc(f[1], fresh.profile_name)) {
                    error = "invalid profile name";
                    return false;
                }
                profile = true;
            } else if (f[0] == "A") {
                Attribute a;
                if (!parse_attr(a) || !fresh.registry.set(a, &error))
                    return false;
            } else if (f[0] == "C" && f.size() == 3) {
                std::string name;
                Value value;
                if (!unesc(f[1], name)
                    || !parse_value("color", f[2].c_str(), value, error)
                    || !fresh.colors.add(name, std::get<Color>(value), &error))
                    return false;
            } else if ((f[0] == "S" || f[0] == "T") && f.size() == 3) {
                if (!flush()) return false;
                current_cat = f[0] == "S" ? &fresh.presets : &fresh.templates;
                current = Preset{};
                if (!unesc(f[1], current.id) || !unesc(f[2], current.name)) {
                    error = "invalid preset record";
                    return false;
                }
                in_preset = true;
            } else if (f[0] == "a" && in_preset) {
                Attribute a;
                if (!parse_attr(a)) return false;
                current.attributes.push_back(a);
            } else {
                error = "invalid snapshot record";
                return false;
            }
        }
        if (!header || !profile || !flush()) {
            if (error.empty()) error = "incomplete snapshot";
            return false;
        }
        // Keep the live search view; swap only the model state.
        fresh.attr_query = attr_query;
        fresh.color_text = color_text;
        fresh.color_desc = color_desc;
        fresh.preset_text = preset_text;
        fresh.preset_desc = preset_desc;
        *this = std::move(fresh);
        return true;
    }
};

namespace {
bool null_handle(lumen_attrdata* h) { return h == nullptr; }
} // namespace

lumen_attrdata* lumen_attrdata_create(void) { return new lumen_attrdata(); }
void lumen_attrdata_destroy(lumen_attrdata* handle) { delete handle; }

int lumen_attrdata_set_attribute(lumen_attrdata* h, const char* id,
                                 const char* label, const char* unit,
                                 const char* kind, const char* value_csv) {
    if (null_handle(h)) return 0;
    Value value;
    std::string error;
    if (!parse_value(kind ? kind : "", value_csv, value, error))
        return h->fail(error);
    Attribute a{trim(id ? id : ""), label ? label : "", unit ? unit : "", value};
    if (!h->registry.set(a, &error)) return h->fail(error);
    return h->ok();
}

int lumen_attrdata_remove_attribute(lumen_attrdata* h, const char* id) {
    if (null_handle(h)) return 0;
    if (!h->registry.erase(trim(id ? id : "")))
        return h->fail("attribute not found");
    return h->ok();
}

int lumen_attrdata_clear_attributes(lumen_attrdata* h) {
    if (null_handle(h)) return 0;
    std::string error;
    if (!h->registry.replace({}, &error)) return h->fail(error);
    return h->ok();
}

int lumen_attrdata_add_color(lumen_attrdata* h, const char* name,
                             int r, int g, int b, int w) {
    if (null_handle(h)) return 0;
    for (int ch : {r, g, b, w})
        if (ch < 0 || ch > 255)
            return h->fail("color channels must be 0-255");
    std::string error;
    const Color c{static_cast<std::uint8_t>(r), static_cast<std::uint8_t>(g),
                  static_cast<std::uint8_t>(b), static_cast<std::uint8_t>(w)};
    if (!h->colors.add(trim(name ? name : ""), c, &error))
        return h->fail(error);
    return h->ok();
}

int lumen_attrdata_remove_color(lumen_attrdata* h, const char* name) {
    if (null_handle(h)) return 0;
    if (!h->colors.erase(trim(name ? name : "")))
        return h->fail("color not found");
    return h->ok();
}

int lumen_attrdata_apply_color(lumen_attrdata* h, const char* name,
                               const char* attribute_id) {
    if (null_handle(h)) return 0;
    const Color* color = h->colors.find(trim(name ? name : ""));
    if (color == nullptr) return h->fail("color not found");
    const std::string id = trim(attribute_id ? attribute_id : "");
    if (id.empty()) return h->fail("attribute id must be non-empty");
    Attribute a{id, trim(name ? name : ""), "", *color};
    if (const Attribute* existing = h->registry.find(id)) {
        a.label = existing->label;
        a.unit = existing->unit;
    }
    std::string error;
    if (!h->registry.set(a, &error)) return h->fail(error);
    return h->ok();
}

namespace {
int save_catalog(lumen_attrdata* h, Catalog& cat, const char* id,
                 const char* name, const char* attribute_ids_csv) {
    Preset preset{trim(id ? id : ""), trim(name ? name : ""), {}};
    std::set<std::string> seen;
    for (const auto& attr_id : split_csv(attribute_ids_csv)) {
        if (attr_id.empty()) continue;
        if (!seen.insert(attr_id).second)
            return h->fail("duplicate attribute id: " + attr_id);
        const Attribute* a = h->registry.find(attr_id);
        if (a == nullptr)
            return h->fail("attribute not in registry: " + attr_id);
        preset.attributes.push_back(*a);
    }
    if (preset.attributes.empty())
        return h->fail("preset/template needs at least one attribute");
    if (cat.find(preset.id) != nullptr)
        return h->fail("preset/template id already exists: " + preset.id);
    std::string error;
    if (!cat.save(preset, &error)) return h->fail(error);
    return h->ok();
}
int remove_catalog(lumen_attrdata* h, Catalog& cat, const char* id) {
    if (!cat.erase(trim(id ? id : "")))
        return h->fail("preset/template not found");
    return h->ok();
}
int apply_catalog(lumen_attrdata* h, const Catalog& cat, const char* id) {
    std::string error;
    if (!cat.apply(trim(id ? id : ""), h->registry, &error))
        return h->fail(error);
    return h->ok();
}
} // namespace

int lumen_attrdata_save_preset(lumen_attrdata* h, const char* id,
                               const char* name,
                               const char* attribute_ids_csv) {
    if (null_handle(h)) return 0;
    return save_catalog(h, h->presets, id, name, attribute_ids_csv);
}
int lumen_attrdata_remove_preset(lumen_attrdata* h, const char* id) {
    if (null_handle(h)) return 0;
    return remove_catalog(h, h->presets, id);
}
int lumen_attrdata_apply_preset(lumen_attrdata* h, const char* id) {
    if (null_handle(h)) return 0;
    return apply_catalog(h, h->presets, id);
}
int lumen_attrdata_save_template(lumen_attrdata* h, const char* id,
                                 const char* name,
                                 const char* attribute_ids_csv) {
    if (null_handle(h)) return 0;
    return save_catalog(h, h->templates, id, name, attribute_ids_csv);
}
int lumen_attrdata_remove_template(lumen_attrdata* h, const char* id) {
    if (null_handle(h)) return 0;
    return remove_catalog(h, h->templates, id);
}
int lumen_attrdata_apply_template(lumen_attrdata* h, const char* id) {
    if (null_handle(h)) return 0;
    return apply_catalog(h, h->templates, id);
}

int lumen_attrdata_set_profile_name(lumen_attrdata* h, const char* name) {
    if (null_handle(h)) return 0;
    const std::string value = trim(name ? name : "");
    if (value.empty()) return h->fail("profile name must be non-empty");
    h->profile_name = value;
    return h->ok();
}

int lumen_attrdata_import_profile(lumen_attrdata* h, const char* encoded) {
    if (null_handle(h) || encoded == nullptr) return 0;
    Profile profile;
    std::string error;
    if (!decode_profile(encoded, profile, &error)) return h->fail(error);
    Registry candidate;
    if (!import_profile(encoded, candidate, &error)) return h->fail(error);
    h->registry = std::move(candidate);
    h->profile_name = profile.name;
    return h->ok();
}

int lumen_attrdata_search_attributes(lumen_attrdata* h, const char* text,
                                     int kind_idx, int sort_idx,
                                     int descending) {
    if (null_handle(h)) return 0;
    if (kind_idx < -1 || kind_idx > 3) return h->fail("kind_idx out of range");
    if (sort_idx < 0 || sort_idx > 2) return h->fail("sort_idx out of range");
    h->attr_query.text = text ? text : "";
    h->attr_query.kind = kind_idx < 0
        ? std::nullopt
        : std::optional<Kind>(static_cast<Kind>(kind_idx));
    h->attr_query.sort = static_cast<SortKey>(sort_idx);
    h->attr_query.descending = descending != 0;
    return h->ok();
}

int lumen_attrdata_search_colors(lumen_attrdata* h, const char* text,
                                 int descending) {
    if (null_handle(h)) return 0;
    h->color_text = text ? text : "";
    h->color_desc = descending != 0;
    return h->ok();
}

int lumen_attrdata_search_presets(lumen_attrdata* h, const char* text,
                                  int descending) {
    if (null_handle(h)) return 0;
    h->preset_text = text ? text : "";
    h->preset_desc = descending != 0;
    return h->ok();
}

int lumen_attrdata_state_json(const lumen_attrdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    std::string exported;
    std::string error;
    const bool enc = export_profile(h->registry, h->profile_name, exported,
                                    &error);
    Registry roundtrip;
    const bool codec_ok = enc && import_profile(exported, roundtrip, &error)
                       && roundtrip.all() == h->registry.all();
    const auto attrs = h->registry.search(h->attr_query);
    const auto colors = h->colors.search(h->color_text, h->color_desc);
    const auto presets = h->presets.search(h->preset_text, h->preset_desc);
    const auto templates = h->templates.search(h->preset_text, h->preset_desc);

    std::string j = "{";
    j += "\"profileName\":" + jq(h->profile_name);
    j += ",\"attributeCount\":" + std::to_string(h->registry.size());
    j += ",\"shownAttributes\":" + std::to_string(attrs.size());
    j += ",\"colorCount\":" + std::to_string(h->colors.search().size());
    j += ",\"shownColors\":" + std::to_string(colors.size());
    j += ",\"presetCount\":" + std::to_string(h->presets.all().size());
    j += ",\"templateCount\":" + std::to_string(h->templates.all().size());
    j += ",\"profileBytes\":" + std::to_string(exported.size());
    j += ",\"codecOk\":" + std::string(codec_ok ? "true" : "false");
    j += ",\"txOff\":true";
    j += ",\"profileExport\":" + jq(exported);
    j += ",\"attributes\":[";
    bool first = true;
    for (const auto& a : attrs) {
        if (!first) j += ",";
        first = false;
        j += "{\"id\":" + jq(a.id) + ",\"label\":" + jq(a.label)
           + ",\"unit\":" + jq(a.unit)
           + ",\"kind\":" + jq(std::string(kind_name(kind_of(a.value))))
           + ",\"valueText\":" + jq(value_text(a))
           + ",\"valueCsv\":" + jq(value_csv(a.value));
        if (const auto* c = std::get_if<Color>(&a.value))
            j += ",\"hex\":" + jq(hex_color(*c));
        j += "}";
    }
    j += "],\"colors\":[";
    first = true;
    for (const auto& c : colors) {
        if (!first) j += ",";
        first = false;
        j += "{\"name\":" + jq(c.name)
           + ",\"r\":" + std::to_string(c.value.r)
           + ",\"g\":" + std::to_string(c.value.g)
           + ",\"b\":" + std::to_string(c.value.b)
           + ",\"w\":" + std::to_string(c.value.w)
           + ",\"hex\":" + jq(hex_color(c.value)) + "}";
    }
    auto catalog_json = [&j](const char* key,
                             const std::vector<Preset>& items) {
        j += ",\"";
        j += key;
        j += "\":[";
        bool first_item = true;
        for (const auto& p : items) {
            if (!first_item) j += ",";
            first_item = false;
            std::string ids, text;
            for (const auto& a : p.attributes) {
                if (!ids.empty()) { ids += ","; text += " · "; }
                ids += a.id;
                text += a.id + "=" + value_text(a);
            }
            j += "{\"id\":" + jq(p.id) + ",\"name\":" + jq(p.name)
               + ",\"count\":" + std::to_string(p.attributes.size())
               + ",\"idsCsv\":" + jq(ids)
               + ",\"attrsText\":" + jq(text) + "}";
        }
        j += "]";
    };
    j += "]";
    catalog_json("presets", presets);
    catalog_json("templates", templates);
    j += "}";
    return copy_out(j, out, cap);
}

int lumen_attrdata_encode(const lumen_attrdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    return copy_out(h->snapshot(), out, cap);
}

int lumen_attrdata_decode(lumen_attrdata* h, const char* data) {
    if (null_handle(h) || data == nullptr) return 0;
    std::string error;
    if (!h->restore(data, error)) return h->fail(error);
    return h->ok();
}

const char* lumen_attrdata_last_error(const lumen_attrdata* h) {
    return h == nullptr ? "null handle" : h->last_error.c_str();
}

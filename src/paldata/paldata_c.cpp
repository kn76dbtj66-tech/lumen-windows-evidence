#include "lumen/paldata/paldata_c.h"
#include "lumen/paldata/paldata.hpp"

#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

namespace {

using namespace lumen::paldata;

std::string str_or_empty(const char* value) {
    return value != nullptr ? std::string(value) : std::string();
}

std::string trim(const std::string& value) {
    const std::size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return std::string();
    const std::size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::vector<std::string> split_csv(const char* csv) {
    std::vector<std::string> result;
    const std::string text = str_or_empty(csv);
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t comma = text.find(',', start);
        const std::string item = trim(text.substr(
            start, comma == std::string::npos ? std::string::npos
                                              : comma - start));
        if (!item.empty()) result.push_back(item);
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return result;
}

int hex_digit_value(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

/* "#RRGGBB" or "#RRGGBBAA" -> 0xRRGGBBAA (alpha defaults to FF). */
bool parse_rgba(const std::string& text, std::uint32_t* rgba) {
    if (text.size() != 7 && text.size() != 9) return false;
    if (text.front() != '#') return false;
    std::uint32_t value = 0;
    for (std::size_t i = 1; i < text.size(); ++i) {
        const int digit = hex_digit_value(text[i]);
        if (digit < 0) return false;
        value = (value << 4u) | static_cast<std::uint32_t>(digit);
    }
    *rgba = text.size() == 7 ? (value << 8u) | 0xFFu : value;
    return true;
}

/* "pos:#RRGGBB,..." -> stops; ordering/bounds stay core-validated. */
bool parse_stops(const char* csv, std::vector<Stop>* stops,
                 std::string* error) {
    stops->clear();
    for (const std::string& item : split_csv(csv)) {
        const std::size_t colon = item.find(':');
        if (colon == std::string::npos) {
            *error = "stop senza posizione (atteso pos:#RRGGBB)";
            return false;
        }
        const std::string pos_text = trim(item.substr(0, colon));
        const std::string color_text = trim(item.substr(colon + 1));
        std::uint32_t pos = 0;
        bool pos_ok = !pos_text.empty();
        for (const char c : pos_text) {
            if (c < '0' || c > '9') pos_ok = false;
            pos = pos * 10u + static_cast<std::uint32_t>(c - '0');
            if (pos > 100000u) pos_ok = false;
        }
        std::uint32_t rgba = 0;
        if (!pos_ok || pos > 10000u || !parse_rgba(color_text, &rgba)) {
            *error = "stop non valido: " + item;
            return false;
        }
        stops->push_back(
            Stop{static_cast<std::uint16_t>(pos), rgba});
    }
    if (stops->empty()) {
        *error = "nessuno stop (atteso pos:#RRGGBB,...)";
        return false;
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

std::string hex_rgba(std::uint32_t rgba) {
    const char* digits = "0123456789ABCDEF";
    std::string result = "#";
    for (int shift = 28; shift >= 0; shift -= 4) {
        result.push_back(digits[(rgba >> shift) & 0x0Fu]);
    }
    return result;
}

std::string palette_json(const Palette& palette) {
    std::string out = "{\"id\":\"" + json_escape(palette.id) +
                      "\",\"name\":\"" + json_escape(palette.name) +
                      "\",\"tags\":[";
    for (std::size_t i = 0; i < palette.tags.size(); ++i) {
        if (i != 0) out += ",";
        out += "\"" + json_escape(palette.tags[i]) + "\"";
    }
    out += "],\"stops\":[";
    for (std::size_t i = 0; i < palette.stops.size(); ++i) {
        if (i != 0) out += ",";
        const Stop& stop = palette.stops[i];
        out += "{\"pos\":" + std::to_string(stop.position) +
               ",\"rgba\":\"" + hex_rgba(stop.rgba) + "\"}";
    }
    const auto code = encode_profile(palette.profile);
    out += "],\"stopCount\":" + std::to_string(palette.stops.size()) +
           ",\"interpolation\":" +
           std::to_string(
               static_cast<int>(palette.profile.interpolation)) +
           ",\"colorSpace\":" +
           std::to_string(static_cast<int>(palette.profile.color_space)) +
           ",\"cyclic\":" + (palette.profile.cyclic ? "true" : "false") +
           ",\"locked\":" + (palette.locked ? "true" : "false") +
           ",\"favorite\":" + (palette.favorite ? "true" : "false") +
           ",\"note\":\"" + json_escape(palette.note) + "\"" +
           ",\"profileCode\":\"" + (code ? *code : std::string()) +
           "\"}";
    return out;
}

int copy_out(const std::string& text, char* out, int cap) {
    if (out == nullptr || cap <= 0 ||
        text.size() + 1 > static_cast<std::size_t>(cap)) {
        return 0;
    }
    std::memcpy(out, text.c_str(), text.size() + 1);
    return 1;
}

} // namespace

struct lumen_paldata {
    Registry registry;
    TemplateRegistry templates;
    Filter filter{"", {}, SortBy::Name, false};
    std::string last_error;
    // Depth state (S11.91): AI teach/proposal, batch/import/report
    // results, saved searches. Model only, TX OFF.
    TeachFeedback teach;
    PaletteProposal proposal;
    BatchResult batch;
    ImportResult import_result;
    std::string report_text;
    std::string preview_text;
    std::map<std::string, Filter> saved_searches;
};

namespace {

bool build_palette(const char* id, const char* name, const char* tags_csv,
                   const char* stops_csv, int interpolation,
                   int color_space, int cyclic, Palette* palette,
                   std::string* error) {
    if (interpolation < 0 || interpolation > 1 || color_space < 0 ||
        color_space > 1) {
        *error = "codice profilo non valido";
        return false;
    }
    palette->id = trim(str_or_empty(id));
    palette->name = trim(str_or_empty(name));
    palette->tags = split_csv(tags_csv);
    palette->profile = Profile{
        static_cast<Interpolation>(interpolation),
        static_cast<ColorSpace>(color_space), cyclic != 0};
    return parse_stops(stops_csv, &palette->stops, error);
}

int fail(lumen_paldata* handle, const std::string& error) {
    if (handle != nullptr) handle->last_error = error;
    return 0;
}

} // namespace

std::string slugify(const std::string& name) {
    std::string slug;
    for (char raw : name) {
        const auto c = static_cast<unsigned char>(raw);
        if (c >= 'A' && c <= 'Z') slug += static_cast<char>(c - 'A' + 'a');
        else if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                 c == '-' || c == '_' || c == '.') slug += raw;
        else if (!slug.empty() && slug.back() != '-') slug += '-';
        if (slug.size() >= 48) break;
    }
    while (!slug.empty() && slug.back() == '-') slug.pop_back();
    return slug.empty() ? std::string("template") : slug;
}
std::string esc_field(const std::string& value) {
    if (value.empty()) return "-";
    std::string out;
    const char* digits = "0123456789ABCDEF";
    for (char raw : value) {
        const auto c = static_cast<unsigned char>(raw);
        const bool safe = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
        if (safe) out += raw;
        else { out += '%'; out += digits[c >> 4]; out += digits[c & 15]; }
    }
    return out;
}
bool unesc_field(const std::string& value, std::string* out) {
    if (value == "-") { out->clear(); return true; }
    out->clear();
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%') {
            if (i + 2 >= value.size()) return false;
            const int hi = hex_digit_value(value[i + 1]);
            const int lo = hex_digit_value(value[i + 2]);
            if (hi < 0 || lo < 0) return false;
            out->push_back(static_cast<char>((hi << 4) | lo));
            i += 2;
        } else out->push_back(value[i]);
    }
    return true;
}
std::string snapshot_encode(const lumen_paldata& handle) {
    const auto palettes = handle.registry.export_data();
    std::vector<Palette> prototypes;
    for (const Template& t : handle.templates.templates())
        prototypes.push_back(t.palette);
    const auto templates = export_palettes(prototypes);
    std::string out = "LUMEN-PALDATA-SNAPSHOT/2\n";
    const std::string pal = palettes ? *palettes : std::string();
    const std::string tpl = templates ? *templates : std::string();
    out += "palettes " + std::to_string(pal.size()) + "\n" + pal;
    out += "templates " + std::to_string(tpl.size()) + "\n" + tpl;
    out += "teach " + std::to_string(handle.teach.accepted) + " " +
           std::to_string(handle.teach.rejected) + " " +
           std::to_string(handle.teach.edited) + " ";
    if (handle.teach.rejected_signatures.empty()) out += "-\n";
    else {
        for (std::size_t i = 0; i < handle.teach.rejected_signatures.size(); ++i) {
            if (i) out += ",";
            out += esc_field(handle.teach.rejected_signatures[i]);
        }
        out += "\n";
    }
    for (const auto& [name, filter] : handle.saved_searches) {
        std::string tags;
        for (std::size_t i = 0; i < filter.tags.size(); ++i) {
            if (i) tags += ",";
            tags += esc_field(filter.tags[i]);
        }
        out += "saved-search " + esc_field(name) + " " +
               esc_field(filter.text) + " " +
               (tags.empty() ? std::string("-") : tags) + " " +
               std::to_string(static_cast<int>(filter.sort_by)) + " " +
               (filter.descending ? "1" : "0") + " " +
               (filter.favorites_only ? "1" : "0") + " " +
               (filter.locked_only ? "1" : "0") + "\n";
    }
    out += "end\n";
    return out;
}
bool snapshot_decode(lumen_paldata* handle, const std::string& data,
                     std::string* error) {
    lumen_paldata candidate;
    candidate.registry = Registry();
    if (data.rfind("LUMEN-PALDATA/", 0) == 0) {
        // Legacy registry codec snapshot (/1 or /2): aux state resets.
        Registry registry;
        if (!registry.import_data(data, error)) return false;
        candidate.registry = registry;
        *handle = candidate;
        return true;
    }
    const std::string header = "LUMEN-PALDATA-SNAPSHOT/2\n";
    if (data.rfind(header, 0) != 0) {
        *error = "snapshot non valido (header LUMEN-PALDATA-SNAPSHOT/2 atteso)";
        return false;
    }
    std::size_t pos = header.size();
    auto read_section = [&](const char* label, std::string* payload) {
        const std::string prefix = std::string(label) + " ";
        if (data.compare(pos, prefix.size(), prefix) != 0) return false;
        pos += prefix.size();
        const std::size_t eol = data.find('\n', pos);
        if (eol == std::string::npos) return false;
        std::size_t len = 0;
        try { len = std::stoul(data.substr(pos, eol - pos)); }
        catch (...) { return false; }
        pos = eol + 1;
        if (pos + len > data.size()) return false;
        *payload = data.substr(pos, len);
        pos += len;
        return true;
    };
    std::string pal, tpl;
    if (!read_section("palettes", &pal) || !read_section("templates", &tpl)) {
        *error = "snapshot troncato (sezioni palettes/templates)";
        return false;
    }
    if (!candidate.registry.import_data(pal, error)) return false;
    if (!tpl.empty()) {
        auto prototypes = import_palettes(tpl, error);
        if (!prototypes) return false;
        for (Palette& proto : *prototypes) {
            const std::string name = proto.name;
            if (!candidate.templates.add(Template{name, proto}, error))
                return false;
        }
    }
    // Remaining lines: teach / saved-search / end
    while (pos < data.size()) {
        const std::size_t eol = data.find('\n', pos);
        const std::string line = data.substr(
            pos, eol == std::string::npos ? std::string::npos : eol - pos);
        pos = eol == std::string::npos ? data.size() : eol + 1;
        if (line.empty() || line == "end") continue;
        std::vector<std::string> parts;
        std::size_t start = 0;
        while (true) {
            const std::size_t sp = line.find(' ', start);
            parts.push_back(line.substr(start, sp == std::string::npos
                                        ? std::string::npos : sp - start));
            if (sp == std::string::npos) break;
            start = sp + 1;
        }
        if (parts[0] == "teach" && parts.size() == 5) {
            try {
                candidate.teach.accepted = std::stoul(parts[1]);
                candidate.teach.rejected = std::stoul(parts[2]);
                candidate.teach.edited = std::stoul(parts[3]);
            } catch (...) { *error = "teach snapshot non valido"; return false; }
            if (parts[4] != "-") {
                for (const std::string& item : split_csv(parts[4].c_str())) {
                    std::string sig;
                    if (!unesc_field(item, &sig)) {
                        *error = "teach snapshot non valido"; return false;
                    }
                    candidate.teach.rejected_signatures.push_back(sig);
                }
            }
        } else if (parts[0] == "saved-search" && parts.size() == 8) {
            std::string name, text;
            Filter filter;
            if (!unesc_field(parts[1], &name) ||
                !unesc_field(parts[2], &text)) {
                *error = "saved-search snapshot non valido"; return false;
            }
            filter.text = text;
            if (parts[3] != "-")
                for (const std::string& item : split_csv(parts[3].c_str())) {
                    std::string tag;
                    if (!unesc_field(item, &tag)) {
                        *error = "saved-search snapshot non valido";
                        return false;
                    }
                    filter.tags.push_back(tag);
                }
            int sort_idx = 1;
            try { sort_idx = std::stoi(parts[4]); } catch (...) {
                *error = "saved-search snapshot non valido"; return false;
            }
            if (sort_idx < 0 || sort_idx > 4) {
                *error = "saved-search snapshot non valido"; return false;
            }
            filter.sort_by = static_cast<SortBy>(sort_idx);
            filter.descending = parts[5] == "1";
            filter.favorites_only = parts[6] == "1";
            filter.locked_only = parts[7] == "1";
            candidate.saved_searches[name] = filter;
        } else {
            *error = "riga snapshot sconosciuta: " + parts[0];
            return false;
        }
    }
    *handle = candidate;
    return true;
}

int lumen_paldata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    Palette amber{"amber","Amber Glow",{"evening","warm"},
        {{0,0x241020FFu},{5000,0xD95242FFu},{10000,0xFFE080FFu}},
        {Interpolation::Linear,ColorSpace::SRgb,false}};
    Registry registry; registry.insert(amber);
    auto ocean = instantiate_preset("ocean", "ocean-blue");
    if (ocean) registry.insert(*ocean);
    auto by_text = registry.search(Filter{"GLOW",{},SortBy::Name,false});
    auto by_tag = registry.search(Filter{"",{"WARM"},SortBy::Id,false});
    auto exported = registry.export_data();
    Registry restored; bool codec = exported && restored.import_data(*exported) &&
                                    restored.export_data() == exported;
    out[0]=static_cast<double>(registry.all().size());
    out[1]=static_cast<double>(built_in_presets().size());
    out[2]=static_cast<double>(amber.stops.size());
    out[3]=static_cast<double>(by_text.size());
    out[4]=static_cast<double>(by_tag.size());
    out[5]=exported?static_cast<double>(exported->size()):0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}

lumen_paldata* lumen_paldata_create(void) {
    auto* handle = new lumen_paldata();
    /* Labelled demo seed: one authored palette + two core presets. */
    Palette amber{"amber", "Amber Glow (demo)", {"evening", "warm"},
                  {{0, 0x241020FFu},
                   {5000, 0xD95242FFu},
                   {10000, 0xFFE080FFu}},
                  {Interpolation::Linear, ColorSpace::SRgb, false}};
    amber.favorite = true;
    amber.note = "seed demo";
    handle->registry.insert(amber);
    if (auto ocean = instantiate_preset("ocean", "ocean-blue")) {
        handle->registry.insert(*ocean);
    }
    if (auto signal = instantiate_preset("signal", "signal-step")) {
        handle->registry.insert(*signal);
        handle->registry.set_locked("signal-step", true);
    }
    Palette prototype = amber;
    prototype.id = "tramonto-base";
    prototype.name = "Tramonto base";
    prototype.locked = false;
    handle->templates.add(Template{"Tramonto base", prototype});
    return handle;
}

void lumen_paldata_destroy(lumen_paldata* handle) { delete handle; }

int lumen_paldata_add_palette(lumen_paldata* handle, const char* id,
                              const char* name, const char* tags_csv,
                              const char* stops_csv, int interpolation,
                              int color_space, int cyclic) {
    if (handle == nullptr) return 0;
    Palette palette;
    std::string error;
    if (!build_palette(id, name, tags_csv, stops_csv, interpolation,
                       color_space, cyclic, &palette, &error)) {
        return fail(handle, error);
    }
    if (!handle->registry.insert(palette, &error)) {
        return fail(handle, error);
    }
    handle->last_error.clear();
    return 1;
}

int lumen_paldata_replace_palette(lumen_paldata* handle, const char* id,
                                  const char* name, const char* tags_csv,
                                  const char* stops_csv, int interpolation,
                                  int color_space, int cyclic) {
    if (handle == nullptr) return 0;
    Palette palette;
    std::string error;
    if (!build_palette(id, name, tags_csv, stops_csv, interpolation,
                       color_space, cyclic, &palette, &error)) {
        return fail(handle, error);
    }
    if (!handle->registry.replace(palette, &error)) {
        return fail(handle, error);
    }
    handle->last_error.clear();
    return 1;
}

int lumen_paldata_remove_palette(lumen_paldata* handle, const char* id) {
    if (handle == nullptr) return 0;
    std::string error;
    if (!handle->registry.erase(trim(str_or_empty(id)), &error)) {
        return fail(handle, error);
    }
    handle->last_error.clear();
    return 1;
}

int lumen_paldata_instantiate_preset(lumen_paldata* handle,
                                     const char* preset_key,
                                     const char* new_id) {
    if (handle == nullptr) return 0;
    auto palette = instantiate_preset(trim(str_or_empty(preset_key)),
                                      trim(str_or_empty(new_id)));
    if (!palette) {
        return fail(handle, "preset o id non valido");
    }
    std::string error;
    if (!handle->registry.insert(*palette, &error)) {
        return fail(handle, error);
    }
    handle->last_error.clear();
    return 1;
}

int lumen_paldata_import_data(lumen_paldata* handle, const char* data) {
    if (handle == nullptr) return 0;
    std::string error;
    if (!handle->registry.import_data_policy(
            str_or_empty(data), ImportPolicy::Reject,
            &handle->import_result, &error)) {
        return fail(handle, error);
    }
    handle->last_error.clear();
    return 1;
}

int lumen_paldata_search(lumen_paldata* handle, const char* text,
                         const char* tags_csv, int sort_idx,
                         int descending) {
    if (handle == nullptr) return 0;
    if (sort_idx < 0 || sort_idx > 4) {
        return fail(handle, "codice sort non valido");
    }
    handle->filter = Filter{str_or_empty(text), split_csv(tags_csv),
                            static_cast<SortBy>(sort_idx),
                            descending != 0};
    handle->last_error.clear();
    return 1;
}

int lumen_paldata_state_json(const lumen_paldata* handle, char* out,
                             int cap) {
    if (handle == nullptr) return 0;
    const std::vector<Palette> all = handle->registry.all();
    const std::vector<Palette> shown =
        handle->registry.search(handle->filter);
    const auto encoded = handle->registry.export_data();
    const std::string snapshot = snapshot_encode(*handle);
    lumen_paldata restored;
    std::string decode_error;
    const bool codec_ok =
        snapshot_decode(&restored, snapshot, &decode_error) &&
        snapshot_encode(restored) == snapshot;
    const PaletteStats stats = handle->registry.stats();

    std::string json = "{\"demoSeed\":true,\"physicalOutputEnabled\":false";
    json += ",\"paletteCount\":" + std::to_string(all.size());
    json += ",\"shownPalettes\":" + std::to_string(shown.size());
    json += ",\"stopCount\":" + std::to_string(stats.stops);
    json += ",\"lockedCount\":" + std::to_string(stats.locked);
    json += ",\"favoriteCount\":" + std::to_string(stats.favorites);
    json += ",\"issueCount\":" + std::to_string(stats.issue_count);
    json += ",\"encodedBytes\":" + std::to_string(snapshot.size());
    json += ",\"exportBytes\":" +
            std::to_string(encoded ? encoded->size() : 0);
    json += ",\"codecOk\":";
    json += codec_ok ? "true" : "false";
    json += ",\"diagnostics\":[";
    for (std::size_t i = 0; i < stats.diagnostics.size(); ++i) {
        if (i != 0) json += ",";
        json += "\"" + json_escape(stats.diagnostics[i]) + "\"";
    }
    json += "],\"registryOrder\":[";
    const auto order = handle->registry.registry_order();
    for (std::size_t i = 0; i < order.size(); ++i) {
        if (i != 0) json += ",";
        json += "\"" + json_escape(order[i]) + "\"";
    }
    json += "],\"palettes\":[";
    for (std::size_t i = 0; i < shown.size(); ++i) {
        if (i != 0) json += ",";
        json += palette_json(shown[i]);
    }
    json += "],\"presets\":[";
    const std::vector<Preset> presets = built_in_presets();
    for (std::size_t i = 0; i < presets.size(); ++i) {
        if (i != 0) json += ",";
        json += "{\"key\":\"" + json_escape(presets[i].key) +
                "\",\"title\":\"" + json_escape(presets[i].title) +
                "\",\"palette\":" + palette_json(presets[i].palette) +
                "}";
    }
    json += "],\"templates\":[";
    const auto templates = handle->templates.templates();
    for (std::size_t i = 0; i < templates.size(); ++i) {
        if (i != 0) json += ",";
        json += "{\"name\":\"" + json_escape(templates[i].name) +
                "\",\"palette\":" + palette_json(templates[i].palette) +
                "}";
    }
    json += "],\"batch\":{\"valid\":";
    json += handle->batch.valid ? "true" : "false";
    json += ",\"changed\":" + std::to_string(handle->batch.changed) +
            ",\"locked\":" + std::to_string(handle->batch.locked) +
            ",\"missing\":" + std::to_string(handle->batch.missing) +
            ",\"skipped\":" + std::to_string(handle->batch.skipped) + "}";
    json += ",\"importResult\":{\"valid\":";
    json += handle->import_result.valid ? "true" : "false";
    json += ",\"added\":" + std::to_string(handle->import_result.added) +
            ",\"replaced\":" +
            std::to_string(handle->import_result.replaced) +
            ",\"renamed\":" +
            std::to_string(handle->import_result.renamed) +
            ",\"skipped\":" +
            std::to_string(handle->import_result.skipped) + "}";
    json += ",\"proposal\":{\"valid\":";
    json += handle->proposal.valid ? "true" : "false";
    if (handle->proposal.valid) {
        json += ",\"score\":" + std::to_string(handle->proposal.score) +
                ",\"rationale\":\"" +
                json_escape(handle->proposal.rationale) +
                "\",\"explain\":\"" +
                json_escape(handle->proposal.explain) +
                "\",\"palette\":" +
                palette_json(handle->proposal.palette);
    }
    json += "}";
    json += ",\"previewText\":\"" + json_escape(handle->preview_text) +
            "\"";
    json += ",\"reportText\":\"" + json_escape(handle->report_text) +
            "\"";
    json += ",\"teachAccepted\":" +
            std::to_string(handle->teach.accepted) +
            ",\"teachRejected\":" +
            std::to_string(handle->teach.rejected) +
            ",\"teachEdited\":" + std::to_string(handle->teach.edited);
    json += ",\"savedSearches\":[";
    bool first_saved = true;
    for (const auto& [name, filter] : handle->saved_searches) {
        (void)filter;
        if (!first_saved) json += ",";
        first_saved = false;
        json += "\"" + json_escape(name) + "\"";
    }
    json += "]}";
    return copy_out(json, out, cap);
}

int lumen_paldata_encode(const lumen_paldata* handle, char* out, int cap) {
    if (handle == nullptr) return 0;
    return copy_out(snapshot_encode(*handle), out, cap);
}

int lumen_paldata_decode(lumen_paldata* handle, const char* data) {
    if (handle == nullptr) return 0;
    std::string error;
    if (!snapshot_decode(handle, str_or_empty(data), &error)) {
        return fail(handle, error);
    }
    handle->last_error.clear();
    return 1;
}

const char* lumen_paldata_last_error(const lumen_paldata* handle) {
    return handle != nullptr ? handle->last_error.c_str() : "";
}

// --- Depth C ABI (S11.91, append-only) ------------------------------
int lumen_paldata_set_locked(lumen_paldata* handle, const char* id,
                             int value) {
    if (handle == nullptr) return 0;
    std::string error;
    if (!handle->registry.set_locked(trim(str_or_empty(id)), value != 0,
                                     &error))
        return fail(handle, error);
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_set_favorite(lumen_paldata* handle, const char* id,
                               int value) {
    if (handle == nullptr) return 0;
    std::string error;
    if (!handle->registry.set_favorite(trim(str_or_empty(id)), value != 0,
                                       &error))
        return fail(handle, error);
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_set_note(lumen_paldata* handle, const char* id,
                           const char* note) {
    if (handle == nullptr) return 0;
    std::string error;
    if (!handle->registry.set_note(trim(str_or_empty(id)),
                                   str_or_empty(note), &error))
        return fail(handle, error);
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_move_palette(lumen_paldata* handle, const char* id,
                               int new_index) {
    if (handle == nullptr || new_index < 0)
        return fail(handle, "indice move non valido");
    std::string error;
    if (!handle->registry.move(trim(str_or_empty(id)),
                               static_cast<std::size_t>(new_index), &error))
        return fail(handle, error);
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_rename_palette(lumen_paldata* handle, const char* id,
                                 const char* new_id) {
    if (handle == nullptr) return 0;
    std::string error;
    if (!handle->registry.rename_id(trim(str_or_empty(id)),
                                    trim(str_or_empty(new_id)), &error))
        return fail(handle, error);
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_duplicate_palette(lumen_paldata* handle, const char* id,
                                    const char* new_id) {
    if (handle == nullptr) return 0;
    std::string error;
    auto copy = handle->registry.duplicate(trim(str_or_empty(id)),
                                           trim(str_or_empty(new_id)),
                                           &error);
    if (!copy) return fail(handle, error);
    if (!handle->registry.insert(*copy, &error))
        return fail(handle, error);
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_add_template(lumen_paldata* handle, const char* name,
                               const char* palette_id) {
    if (handle == nullptr) return 0;
    const std::string tpl_name = trim(str_or_empty(name));
    auto source = handle->registry.get(trim(str_or_empty(palette_id)));
    if (!source)
        return fail(handle, "palette sorgente template non trovata");
    Palette prototype = *source;
    prototype.name = tpl_name;
    prototype.id = slugify(tpl_name);
    int suffix = 2;
    const std::string base = prototype.id;
    while (true) {
        bool clash = false;
        for (const Template& t : handle->templates.templates())
            if (t.palette.id == prototype.id) clash = true;
        if (!clash) break;
        prototype.id = base + "-" + std::to_string(suffix++);
    }
    std::string error;
    if (!handle->templates.add(Template{tpl_name, prototype}, &error))
        return fail(handle, error);
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_instantiate_template(lumen_paldata* handle,
                                       const char* name,
                                       const char* new_id) {
    if (handle == nullptr) return 0;
    std::string error;
    auto palette = handle->templates.instantiate(
        trim(str_or_empty(name)), trim(str_or_empty(new_id)), &error);
    if (!palette) return fail(handle, error);
    if (!handle->registry.insert(*palette, &error))
        return fail(handle, error);
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_remove_template(lumen_paldata* handle, const char* name) {
    if (handle == nullptr) return 0;
    std::string error;
    if (!handle->templates.erase(trim(str_or_empty(name)), &error))
        return fail(handle, error);
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_rename_template(lumen_paldata* handle, const char* name,
                                  const char* new_name) {
    if (handle == nullptr) return 0;
    std::string error;
    if (!handle->templates.rename(trim(str_or_empty(name)),
                                  trim(str_or_empty(new_name)), &error))
        return fail(handle, error);
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_batch(lumen_paldata* handle, const char* op,
                        const char* ids_csv, const char* value_text,
                        int value_int) {
    if (handle == nullptr) return 0;
    std::string error;
    handle->batch = handle->registry.batch(
        split_csv(ids_csv), trim(str_or_empty(op)),
        str_or_empty(value_text), value_int, &error);
    if (!handle->batch.valid) return fail(handle, error);
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_report(lumen_paldata* handle, int format_idx) {
    if (handle == nullptr) return 0;
    std::string error;
    auto report = handle->registry.report(format_idx, &error);
    if (!report) return fail(handle, error);
    handle->report_text = *report;
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_import_policy(lumen_paldata* handle, const char* data,
                                int policy_idx) {
    if (handle == nullptr || policy_idx < 0 || policy_idx > 3)
        return fail(handle, "policy import non valida (0..3)");
    std::string error;
    if (!handle->registry.import_data_policy(
            str_or_empty(data),
            static_cast<ImportPolicy>(policy_idx),
            &handle->import_result, &error))
        return fail(handle, error);
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_search_filters(lumen_paldata* handle, const char* text,
                                 const char* tags_csv, int sort_idx,
                                 int descending, int favorites_only,
                                 int locked_only) {
    if (handle == nullptr) return 0;
    if (sort_idx < 0 || sort_idx > 4)
        return fail(handle, "codice sort non valido");
    handle->filter = Filter{str_or_empty(text), split_csv(tags_csv),
                            static_cast<SortBy>(sort_idx),
                            descending != 0, favorites_only != 0,
                            locked_only != 0};
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_save_search(lumen_paldata* handle, const char* name) {
    if (handle == nullptr) return 0;
    const std::string key = trim(str_or_empty(name));
    if (key.empty() || key.size() > 64)
        return fail(handle, "nome ricerca salvata non valido");
    handle->saved_searches[key] = handle->filter;
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_apply_saved_search(lumen_paldata* handle,
                                     const char* name) {
    if (handle == nullptr) return 0;
    const auto found =
        handle->saved_searches.find(trim(str_or_empty(name)));
    if (found == handle->saved_searches.end())
        return fail(handle, "ricerca salvata non trovata");
    handle->filter = found->second;
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_delete_saved_search(lumen_paldata* handle,
                                      const char* name) {
    if (handle == nullptr) return 0;
    if (handle->saved_searches.erase(trim(str_or_empty(name))) == 0)
        return fail(handle, "ricerca salvata non trovata");
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_propose(lumen_paldata* handle, const char* mood,
                          const char* tags_csv, int stop_count,
                          int cyclic, int interpolation) {
    if (handle == nullptr) return 0;
    if (interpolation < 0 || interpolation > 1)
        return fail(handle, "codice interpolazione non valido");
    PaletteRequest request;
    request.mood = trim(str_or_empty(mood));
    request.tags = split_csv(tags_csv);
    request.stop_count = stop_count;
    request.cyclic = cyclic != 0;
    request.interpolation = static_cast<Interpolation>(interpolation);
    handle->proposal =
        propose_palette(handle->registry, request, handle->teach);
    handle->preview_text.clear();
    if (!handle->proposal.valid)
        return fail(handle, handle->proposal.rationale);
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_preview_proposal(lumen_paldata* handle,
                                   const char* palette_id) {
    if (handle == nullptr) return 0;
    if (!handle->proposal.valid)
        return fail(handle, "nessuna proposta AI da anteprimare");
    Palette candidate = handle->proposal.palette;
    const std::string id = trim(str_or_empty(palette_id));
    if (!id.empty()) candidate.id = id;
    handle->preview_text = preview_palette(handle->registry, candidate) +
                           " · " + handle->proposal.explain;
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_apply_proposal(lumen_paldata* handle,
                                 const char* palette_id) {
    // AI apply hook: validated undoable intent (bridge snapshot),
    // palette model only, physical output blocked, TX OFF.
    if (handle == nullptr) return 0;
    if (!handle->proposal.valid)
        return fail(handle, "nessuna proposta AI da applicare");
    Palette candidate = handle->proposal.palette;
    const std::string id = trim(str_or_empty(palette_id));
    if (!id.empty()) candidate.id = id;
    std::string error;
    if (!handle->registry.insert(candidate, &error))
        return fail(handle, error);
    handle->preview_text =
        "apply: palette " + candidate.id +
        " inserita nel modello (annullabile), nessuna fixture "
        "pilotata, uscita bloccata, TX OFF";
    handle->last_error.clear();
    return 1;
}
int lumen_paldata_teach(lumen_paldata* handle, int mode) {
    if (handle == nullptr) return 0;
    if (mode == 0) {
        ++handle->teach.accepted;
    } else if (mode == 1) {
        ++handle->teach.rejected;
        if (handle->proposal.valid)
            handle->teach.rejected_signatures.push_back(
                palette_signature(handle->proposal.palette));
    } else if (mode == 2) {
        ++handle->teach.edited;
    } else {
        return fail(handle, "teach mode non valido (0 accept, 1 reject, 2 edit)");
    }
    handle->last_error.clear();
    return 1;
}

int lumen_paldata_export_data(const lumen_paldata* handle, char* out,
                              int cap) {
    if (handle == nullptr) return 0;
    const auto exported = handle->registry.export_data();
    if (!exported) return 0;
    return copy_out(*exported, out, cap);
}

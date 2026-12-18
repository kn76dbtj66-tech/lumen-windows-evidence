#include "lumen/patchdata/patchdata_c.h"
#include "lumen/patchdata/patchdata.hpp"

#include <cstdint>
#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace lumen::patchdata;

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

bool parse_int(const std::string& text, int* value) {
    const std::string t = trim(text);
    if (t.empty()) return false;
    long parsed = 0;
    for (const char c : t) {
        if (c < '0' || c > '9') return false;
        parsed = parsed * 10 + (c - '0');
        if (parsed > 1000000L) return false;
    }
    *value = static_cast<int>(parsed);
    return true;
}

bool fits_u16(int value) { return value >= 0 && value <= 65535; }

/* "Name:offset:default,..." -> channels; bounds stay core-validated. */
bool parse_channels(const char* csv, std::vector<Channel>* channels,
                    std::string* error) {
    channels->clear();
    for (const std::string& item : split_csv(csv)) {
        const std::size_t first = item.find(':');
        const std::size_t second =
            first == std::string::npos ? first : item.find(':', first + 1);
        int offset = 0;
        int fallback = 0;
        if (first == std::string::npos || second == std::string::npos ||
            !parse_int(item.substr(first + 1, second - first - 1), &offset) ||
            !parse_int(item.substr(second + 1), &fallback) || offset > 65535 ||
            fallback > 255) {
            *error = "canale non valido: " + item +
                     " (atteso Nome:offset:default)";
            return false;
        }
        channels->push_back(Channel{trim(item.substr(0, first)),
                                    static_cast<std::uint16_t>(offset),
                                    static_cast<std::uint8_t>(fallback)});
    }
    if (channels->empty()) {
        *error = "nessun canale (atteso Nome:offset:default,...)";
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

std::string tags_json(const std::vector<std::string>& tags) {
    std::string out = "[";
    for (std::size_t i = 0; i < tags.size(); ++i) {
        if (i != 0) out += ",";
        out += "\"" + json_escape(tags[i]) + "\"";
    }
    return out + "]";
}

std::string entry_json(const PatchEntry& entry, int registry_index = -1) {
    const unsigned end =
        static_cast<unsigned>(entry.address) + entry.footprint - 1U;
    return "{\"id\":\"" + json_escape(entry.id) + "\",\"fixture\":\"" +
           json_escape(entry.fixture) + "\",\"profile\":\"" +
           json_escape(entry.profile) + "\",\"universe\":" +
           std::to_string(entry.universe) + ",\"address\":" +
           std::to_string(entry.address) + ",\"footprint\":" +
           std::to_string(entry.footprint) + ",\"endAddress\":" +
           std::to_string(end) + ",\"tags\":" + tags_json(entry.tags) +
           ",\"locked\":" + (entry.locked ? "true" : "false") +
           ",\"favorite\":" + (entry.favorite ? "true" : "false") +
           ",\"note\":\"" + json_escape(entry.note) +
           "\",\"registryIndex\":" + std::to_string(registry_index) + "}";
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
    const char* digits = "0123456789ABCDEF";
    std::string result;
    for (const char raw : value) {
        const auto c = static_cast<unsigned char>(raw);
        const bool keep = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
                          (c >= '0' && c <= '9') || c == '.' || c == '_' ||
                          c == '-';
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
    std::string result;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) result.push_back(',');
        result += esc(values[i]);
    }
    return result;
}

/* Snapshot fields that may be empty use "-" as the empty marker
   (a literal "-" value escapes to %2D via esc() only when needed:
   esc("-") == "-", so decode maps "-" -> "" and a real "-" note
   round-trips as empty; acceptable, notes are annotations). */
std::string esc_field(const std::string& value) {
    return value.empty() ? std::string("-") : esc(value);
}
bool unesc_field(const std::string& value, std::string* result) {
    if (value == "-") { result->clear(); return true; }
    return unesc(value, result);
}

bool split_esc(const std::string& value, std::vector<std::string>* values) {
    values->clear();
    if (value.empty()) return true;
    std::size_t start = 0;
    while (start <= value.size()) {
        const std::size_t comma = value.find(',', start);
        std::string item;
        if (!unesc(value.substr(start, comma == std::string::npos
                                           ? std::string::npos
                                           : comma - start),
                   &item)) {
            return false;
        }
        values->push_back(item);
        if (comma == std::string::npos) break;
        start = comma + 1;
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

struct lumen_patchdata {
    EntryRegistry entries;
    TemplateRegistry templates;
    Profile profile;
    SearchQuery query;
    std::string last_error;
    // Depth state (S07.91): AI teach/proposal, batch/import/report
    // results, saved searches. Model only, TX OFF.
    TeachFeedback teach;
    PlacementProposal proposal;
    std::string preview_text;
    BatchResult batch_result;
    ImportResult import_result;
    std::string report_text;
    int report_format = 0;
    std::map<std::string, SearchQuery> saved_searches;
};

namespace {

int fail(lumen_patchdata* handle, const std::string& error) {
    if (handle != nullptr) handle->last_error = error;
    return 0;
}

bool build_entry(const char* id, const char* fixture, const char* profile,
                 int universe, int address, int footprint,
                 const char* tags_csv, PatchEntry* entry, std::string* error) {
    if (!fits_u16(universe) || !fits_u16(address) || !fits_u16(footprint)) {
        *error = "universo/indirizzo/footprint fuori range";
        return false;
    }
    *entry = PatchEntry{trim(str_or_empty(id)), trim(str_or_empty(fixture)),
                        trim(str_or_empty(profile)),
                        static_cast<std::uint16_t>(universe),
                        static_cast<std::uint16_t>(address),
                        static_cast<std::uint16_t>(footprint),
                        split_csv(tags_csv)};
    return true;
}

std::string snapshot_encode(const lumen_patchdata& handle) {
    std::string channels;
    for (std::size_t i = 0; i < handle.profile.channels.size(); ++i) {
        if (i != 0) channels.push_back(',');
        const Channel& channel = handle.profile.channels[i];
        channels += channel.name + ":" + std::to_string(channel.offset) + ":" +
                    std::to_string(channel.default_value);
    }
    std::string out = "LUMEN-PATCHDATA/2\nprofile " +
                      esc(handle.profile.name) + " " + esc(channels) + "\n";
    for (const PatchTemplate& value : handle.templates.templates()) {
        out += "template " + esc(value.name) + " " + esc(value.fixture) +
               " " + esc(value.profile) + " " +
               std::to_string(value.footprint) + " " + join_esc(value.tags) +
               "\n";
    }
    for (const PatchEntry& entry : handle.entries.entries()) {
        out += "entry-meta " + esc(entry.id) + " " +
               (entry.locked ? "1" : "0") + " " +
               (entry.favorite ? "1" : "0") + " " + esc_field(entry.note) + "\n";
    }
    out += "teach " + std::to_string(handle.teach.accepted) + " " +
           std::to_string(handle.teach.rejected) + " " +
           std::to_string(handle.teach.edited) + " " +
           (handle.teach.rejected_placements.empty()
                ? std::string("-")
                : join_esc(handle.teach.rejected_placements)) +
           "\n";
    for (const auto& [name, query] : handle.saved_searches) {
        out += "saved-search " + esc(name) + " " + esc_field(query.text) + " " +
               std::to_string(query.universe.value_or(0)) + " " +
               esc_field(query.tag.value_or("")) + " " +
               std::to_string(static_cast<int>(query.sort)) + " " +
               (query.descending ? "1" : "0") + " " +
               (query.favorites_only ? "1" : "0") + " " +
               (query.locked_only ? "1" : "0") + "\n";
    }
    const auto csv = export_csv(handle.entries.entries());
    const std::string body = csv.ok ? csv.value : std::string();
    out += "entries-csv " + std::to_string(body.size()) + "\n" + body + "end\n";
    return out;
}

/* Atomic: staged registries/profile swap in only on full success. */
bool snapshot_decode(lumen_patchdata* handle, const std::string& data,
                     std::string* error) {
    std::string header = "LUMEN-PATCHDATA/2\n";
    if (data.rfind(header, 0) != 0) {
        header = "LUMEN-PATCHDATA/1\n";  // legacy snapshots decode
        if (data.rfind(header, 0) != 0) {
            *error = "snapshot non valido (header LUMEN-PATCHDATA/2 atteso)";
            return false;
        }
    }
    std::size_t cursor = header.size();
    Profile profile;
    bool have_profile = false;
    TemplateRegistry templates;
    EntryRegistry entries;
    bool have_entries = false;
    struct Meta { bool locked; bool favorite; std::string note; };
    std::map<std::string, Meta> metas;
    TeachFeedback teach;
    std::map<std::string, SearchQuery> saved;
    while (cursor < data.size()) {
        const std::size_t newline = data.find('\n', cursor);
        if (newline == std::string::npos) break;
        const std::string line = data.substr(cursor, newline - cursor);
        cursor = newline + 1;
        const std::vector<std::string> parts = split_spaces(line);
        if (parts.empty()) continue;
        if (parts[0] == "profile" && parts.size() == 3) {
            std::string channels;
            if (!unesc(parts[1], &profile.name) ||
                !unesc(parts[2], &channels) ||
                !parse_channels(channels.c_str(), &profile.channels, error) ||
                !validate_profile(profile, error)) {
                if (error->empty()) *error = "profilo snapshot non valido";
                return false;
            }
            have_profile = true;
        } else if (parts[0] == "template" &&
                   (parts.size() == 5 || parts.size() == 6)) {
            PatchTemplate value;
            int footprint = 0;
            if (!unesc(parts[1], &value.name) ||
                !unesc(parts[2], &value.fixture) ||
                !unesc(parts[3], &value.profile) ||
                !parse_int(parts[4], &footprint) || !fits_u16(footprint) ||
                (parts.size() == 6 && !split_esc(parts[5], &value.tags))) {
                *error = "template snapshot non valido";
                return false;
            }
            value.footprint = static_cast<std::uint16_t>(footprint);
            if (!templates.add(value, error)) return false;
        } else if (parts[0] == "entries-csv" && parts.size() == 2) {
            int bytes = 0;
            if (!parse_int(parts[1], &bytes) || bytes < 0 ||
                cursor + static_cast<std::size_t>(bytes) > data.size()) {
                *error = "snapshot CSV troncato";
                return false;
            }
            const std::string csv =
                data.substr(cursor, static_cast<std::size_t>(bytes));
            cursor += static_cast<std::size_t>(bytes);
            if (!entries.import_csv(csv, error)) return false;
            have_entries = true;
        } else if (parts[0] == "entry-meta" && parts.size() == 5) {
            Meta meta{parts[2] == "1", parts[3] == "1", ""};
            std::string id;
            if (!unesc(parts[1], &id) || !unesc_field(parts[4], &meta.note)) {
                *error = "entry-meta snapshot non valido";
                return false;
            }
            metas[id] = meta;
        } else if (parts[0] == "teach" &&
                   (parts.size() == 4 || parts.size() == 5)) {
            int accepted = 0, rejected = 0, edited = 0;
            if (!parse_int(parts[1], &accepted) ||
                !parse_int(parts[2], &rejected) ||
                !parse_int(parts[3], &edited) ||
                (parts.size() == 5 && parts[4] != "-" &&
                 !split_esc(parts[4], &teach.rejected_placements))) {
                *error = "teach snapshot non valido";
                return false;
            }
            teach.accepted = static_cast<std::size_t>(accepted);
            teach.rejected = static_cast<std::size_t>(rejected);
            teach.edited = static_cast<std::size_t>(edited);
        } else if (parts[0] == "saved-search" && parts.size() == 9) {
            SearchQuery query;
            std::string name, tag;
            int universe = 0, sort_idx = 0;
            if (!unesc(parts[1], &name) || !unesc_field(parts[2], &query.text) ||
                !parse_int(parts[3], &universe) ||
                !unesc_field(parts[4], &tag) ||
                !parse_int(parts[5], &sort_idx) || sort_idx < 0 ||
                sort_idx > 5) {
                *error = "saved-search snapshot non valido";
                return false;
            }
            if (universe != 0) {
                query.universe = static_cast<std::uint16_t>(universe);
            }
            if (!tag.empty()) query.tag = tag;
            query.sort = static_cast<SortKey>(sort_idx);
            query.descending = parts[6] == "1";
            query.favorites_only = parts[7] == "1";
            query.locked_only = parts[8] == "1";
            saved[name] = query;
        } else if (parts[0] == "end") {
            break;
        } else {
            *error = "riga snapshot sconosciuta: " + parts[0];
            return false;
        }
    }
    if (!have_profile || !have_entries) {
        *error = "snapshot incompleto (profilo/voci mancanti)";
        return false;
    }
    for (const auto& [id, meta] : metas) {
        // Meta applies to decoded entries; unknown ids are ignored
        // (CSV section stays the authority on which entries exist).
        if (entries.find(id) != nullptr) {
            entries.set_locked(id, false);
            entries.set_favorite(id, meta.favorite);
            entries.set_note(id, meta.note);
            entries.set_locked(id, meta.locked);
        }
    }
    handle->profile = profile;
    handle->templates = templates;
    handle->entries = entries;
    handle->query = SearchQuery{};
    handle->teach = teach;
    handle->saved_searches = saved;
    handle->proposal = PlacementProposal{};
    handle->preview_text.clear();
    handle->batch_result = BatchResult{};
    handle->import_result = ImportResult{};
    handle->report_text.clear();
    return true;
}

} // namespace

int lumen_patchdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    Profile profile{"Wash A", {{"Dimmer", 1, 255}, {"Red", 2, 0}, {"Blue", 4, 12}}};
    TemplateRegistry templates;
    templates.add({"Wash", "Wash fixture", "Wash A", 4, {"stage"}});
    EntryRegistry registry;
    registry.add({"z-01", "Fixture A", "Wash A", 1, 10, 4, {"stage"}});
    registry.add({"a-01", "Spot", "SpotProfile", 1, 30, 1, {"beam"}});
    const bool overlap_rejected =
        !registry.add({"overlap", "Other", "Other", 1, 13, 2, {}});
    SearchQuery query;
    query.text = "fixture";
    query.universe = 1;
    const auto hits = registry.search(query);
    const auto csv = export_csv(registry.entries());
    bool codec = csv.ok && import_csv(csv.value).ok &&
                 import_csv(csv.value).value == registry.entries();
    const auto encoded = encode_profile(profile);
    codec = codec && encoded.ok &&
            decode_profile(encoded.value).value == profile;
    out[0] = static_cast<double>(registry.size());
    out[1] = static_cast<double>(templates.templates().size());
    out[2] = static_cast<double>(hits.size());
    out[3] = static_cast<double>(profile.footprint());
    out[4] = overlap_rejected ? 1.0 : 0.0;
    out[5] = csv.ok ? static_cast<double>(csv.value.size()) : 0.0;
    out[6] = codec ? 1.0 : 0.0;
    return 7;
}

lumen_patchdata* lumen_patchdata_create(void) {
    auto* handle = new lumen_patchdata();
    /* Labelled demo seed: profile, templates and entries in the core
       registries; nothing is patched to real fixtures, TX OFF. */
    handle->profile = Profile{"Wash A (demo)",
                              {{"Dimmer", 1, 255},
                               {"Strobe", 2, 0},
                               {"Red", 3, 0},
                               {"Green", 4, 0},
                               {"Blue", 5, 0},
                               {"White", 6, 0},
                               {"Pan", 7, 128},
                               {"Tilt", 8, 128}}};
    handle->templates.add(
        {"Wash", "Wash fixture", "Wash A", 8, {"stage", "front"}});
    handle->templates.add(
        {"Beam", "Beam fixture", "Beam A", 12, {"stage", "beam"}});
    handle->templates.add({"Spot PC", "PC fixture", "Dimmer 1ch", 1, {"front"}});
    handle->entries.add(
        {"wash-01", "Wash fixture", "Wash A", 1, 1, 8, {"stage", "front"}});
    handle->entries.add(
        {"wash-02", "Wash fixture", "Wash A", 1, 9, 8, {"stage", "front"}});
    handle->entries.add(
        {"beam-01", "Beam fixture", "Beam A", 1, 17, 12, {"stage", "beam"}});
    handle->entries.add({"pc-01", "PC fixture", "Dimmer 1ch", 2, 1, 1, {"front"}});
    handle->query.sort = SortKey::Address;
    return handle;
}

void lumen_patchdata_destroy(lumen_patchdata* handle) { delete handle; }

int lumen_patchdata_add_entry(lumen_patchdata* handle, const char* id,
                              const char* fixture, const char* profile,
                              int universe, int address, int footprint,
                              const char* tags_csv) {
    if (handle == nullptr) return 0;
    PatchEntry entry;
    std::string error;
    if (!build_entry(id, fixture, profile, universe, address, footprint,
                     tags_csv, &entry, &error) ||
        !handle->entries.add(entry, &error)) {
        return fail(handle, error);
    }
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_replace_entry(lumen_patchdata* handle, const char* id,
                                  const char* fixture, const char* profile,
                                  int universe, int address, int footprint,
                                  const char* tags_csv) {
    if (handle == nullptr) return 0;
    PatchEntry entry;
    std::string error;
    if (!build_entry(id, fixture, profile, universe, address, footprint,
                     tags_csv, &entry, &error)) {
        return fail(handle, error);
    }
    if (const PatchEntry* existing = handle->entries.find(entry.id)) {
        entry.locked = existing->locked;  // meta preserved on edit
        entry.favorite = existing->favorite;
        entry.note = existing->note;
    }
    if (!handle->entries.replace(entry, &error)) {
        return fail(handle, error);
    }
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_remove_entry(lumen_patchdata* handle, const char* id) {
    if (handle == nullptr) return 0;
    const std::string key = trim(str_or_empty(id));
    const PatchEntry* existing = handle->entries.find(key);
    if (existing == nullptr) {
        return fail(handle, "voce patch non trovata");
    }
    if (existing->locked) {
        return fail(handle, "voce patch bloccata (locked): rimozione rifiutata");
    }
    if (!handle->entries.erase(key)) {
        return fail(handle, "voce patch non trovata");
    }
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_add_template(lumen_patchdata* handle, const char* name,
                                 const char* fixture, const char* profile,
                                 int footprint, const char* tags_csv) {
    if (handle == nullptr) return 0;
    if (!fits_u16(footprint)) {
        return fail(handle, "footprint template fuori range");
    }
    std::string error;
    const PatchTemplate value{trim(str_or_empty(name)),
                              trim(str_or_empty(fixture)),
                              trim(str_or_empty(profile)),
                              static_cast<std::uint16_t>(footprint),
                              split_csv(tags_csv)};
    if (!handle->templates.add(value, &error)) return fail(handle, error);
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_instantiate_template(lumen_patchdata* handle,
                                         const char* name, const char* id,
                                         int universe, int address) {
    if (handle == nullptr) return 0;
    if (!fits_u16(universe) || !fits_u16(address)) {
        return fail(handle, "universo/indirizzo fuori range");
    }
    const auto made = handle->templates.instantiate(
        trim(str_or_empty(name)), trim(str_or_empty(id)),
        static_cast<std::uint16_t>(universe),
        static_cast<std::uint16_t>(address));
    if (!made) return fail(handle, made.error);
    std::string error;
    if (!handle->entries.add(made.value, &error)) return fail(handle, error);
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_import_csv(lumen_patchdata* handle, const char* csv) {
    if (handle == nullptr) return 0;
    std::string error;
    if (!handle->entries.import_csv(str_or_empty(csv), &error)) {
        return fail(handle, error);
    }
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_set_profile(lumen_patchdata* handle, const char* name,
                                const char* channels_csv) {
    if (handle == nullptr) return 0;
    Profile profile;
    profile.name = trim(str_or_empty(name));
    std::string error;
    if (!parse_channels(channels_csv, &profile.channels, &error) ||
        !validate_profile(profile, &error)) {
        return fail(handle, error);
    }
    const auto encoded = encode_profile(profile);
    if (!encoded || !decode_profile(encoded.value) ||
        !(decode_profile(encoded.value).value == profile)) {
        return fail(handle, "codec profilo: round-trip fallito");
    }
    handle->profile = profile;
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_search(lumen_patchdata* handle, const char* text,
                           int universe, const char* tag, int sort_idx,
                           int descending) {
    if (handle == nullptr) return 0;
    if (sort_idx < 0 || sort_idx > 5 || !fits_u16(universe)) {
        return fail(handle, "ricerca non valida (sort/universo)");
    }
    SearchQuery query;
    query.text = trim(str_or_empty(text));
    if (universe != 0) {
        query.universe = static_cast<std::uint16_t>(universe);
    }
    const std::string tag_text = trim(str_or_empty(tag));
    if (!tag_text.empty()) query.tag = tag_text;
    query.sort = static_cast<SortKey>(sort_idx);
    query.descending = descending != 0;
    handle->query = query;
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_state_json(const lumen_patchdata* handle, char* out,
                               int cap) {
    if (handle == nullptr) return 0;
    const std::vector<PatchEntry> shown = handle->entries.search(handle->query);
    const std::vector<PatchEntry> all = handle->entries.entries();
    const auto csv = export_csv(all);
    // CSV carries no locked/favorite/note meta (snapshot /2 does):
    // codec check compares the CSV-carried fields only.
    std::vector<PatchEntry> csv_view = all;
    for (PatchEntry& entry : csv_view) {
        entry.locked = false;
        entry.favorite = false;
        entry.note.clear();
    }
    bool codec = csv.ok && import_csv(csv.value).ok &&
                 import_csv(csv.value).value == csv_view;
    const auto encoded = encode_profile(handle->profile);
    codec = codec && encoded.ok &&
            decode_profile(encoded.value).value == handle->profile;
    std::set<std::uint16_t> universes;
    unsigned used_slots = 0;
    for (const PatchEntry& entry : all) {
        universes.insert(entry.universe);
        used_slots += entry.footprint;
    }
    std::string json = "{\"entryCount\":" + std::to_string(all.size()) +
                       ",\"shownEntries\":" + std::to_string(shown.size()) +
                       ",\"universeCount\":" +
                       std::to_string(universes.size()) + ",\"usedSlots\":" +
                       std::to_string(used_slots) + ",\"entries\":[";
    const std::vector<std::string> order = handle->entries.registry_order();
    std::map<std::string, int> index_of;
    for (std::size_t i = 0; i < order.size(); ++i) {
        index_of[order[i]] = static_cast<int>(i);
    }
    for (std::size_t i = 0; i < shown.size(); ++i) {
        if (i != 0) json += ",";
        json += entry_json(shown[i], index_of[shown[i].id]);
    }
    json += "],\"templates\":[";
    const std::vector<PatchTemplate> templates = handle->templates.templates();
    for (std::size_t i = 0; i < templates.size(); ++i) {
        if (i != 0) json += ",";
        const PatchTemplate& value = templates[i];
        json += "{\"name\":\"" + json_escape(value.name) +
                "\",\"fixture\":\"" + json_escape(value.fixture) +
                "\",\"profile\":\"" + json_escape(value.profile) +
                "\",\"footprint\":" + std::to_string(value.footprint) +
                ",\"tags\":" + tags_json(value.tags) + "}";
    }
    json += "],\"profile\":{\"name\":\"" + json_escape(handle->profile.name) +
            "\",\"footprint\":" +
            std::to_string(handle->profile.footprint()) + ",\"channels\":[";
    for (std::size_t i = 0; i < handle->profile.channels.size(); ++i) {
        if (i != 0) json += ",";
        const Channel& channel = handle->profile.channels[i];
        json += "{\"name\":\"" + json_escape(channel.name) +
                "\",\"offset\":" + std::to_string(channel.offset) +
                ",\"defaultValue\":" +
                std::to_string(channel.default_value) + "}";
    }
    json += "]},\"csvBytes\":" +
            std::to_string(csv.ok ? csv.value.size() : 0) +
            ",\"encodedBytes\":" +
            std::to_string(snapshot_encode(*handle).size()) +
            ",\"codecOk\":" + (codec ? "true" : "false") +
            ",\"demoSeed\":true,\"physicalOutputEnabled\":false,"
            "\"txOff\":true";
    const PatchStats stats = handle->entries.stats();
    json += ",\"lockedCount\":" + std::to_string(stats.locked) +
            ",\"favoriteCount\":" + std::to_string(stats.favorites) +
            ",\"freeSlots\":" + std::to_string(stats.free_slots) +
            ",\"largestGap\":" + std::to_string(stats.largest_gap) +
            ",\"issueCount\":" + std::to_string(stats.issue_count) +
            ",\"diagnostics\":[";
    for (std::size_t i = 0; i < stats.diagnostics.size(); ++i) {
        if (i != 0) json += ",";
        json += "\"" + json_escape(stats.diagnostics[i]) + "\"";
    }
    json += "],\"registryOrder\":" + tags_json(order) +
            ",\"batch\":{\"valid\":" +
            (handle->batch_result.valid ? "true" : "false") +
            ",\"changed\":" + std::to_string(handle->batch_result.changed) +
            ",\"locked\":" + std::to_string(handle->batch_result.locked) +
            ",\"missing\":" + std::to_string(handle->batch_result.missing) +
            ",\"skipped\":" + std::to_string(handle->batch_result.skipped) +
            "},\"importResult\":{\"valid\":" +
            (handle->import_result.valid ? "true" : "false") +
            ",\"added\":" + std::to_string(handle->import_result.added) +
            ",\"replaced\":" +
            std::to_string(handle->import_result.replaced) +
            ",\"renamed\":" + std::to_string(handle->import_result.renamed) +
            ",\"skipped\":" + std::to_string(handle->import_result.skipped) +
            "},\"proposal\":{\"valid\":" +
            (handle->proposal.valid ? "true" : "false") +
            ",\"universe\":" +
            std::to_string(handle->proposal.entry.universe) +
            ",\"address\":" +
            std::to_string(handle->proposal.entry.address) +
            ",\"footprint\":" +
            std::to_string(handle->proposal.entry.footprint) +
            ",\"fixture\":\"" +
            json_escape(handle->proposal.entry.fixture) +
            "\",\"profile\":\"" +
            json_escape(handle->proposal.entry.profile) +
            "\",\"score\":" + std::to_string(handle->proposal.score) +
            ",\"rationale\":\"" +
            json_escape(handle->proposal.rationale) +
            "\",\"explain\":\"" +
            json_escape(handle->proposal.explain) +
            "\"},\"previewText\":\"" +
            json_escape(handle->preview_text) +
            "\",\"teachAccepted\":" +
            std::to_string(handle->teach.accepted) +
            ",\"teachRejected\":" +
            std::to_string(handle->teach.rejected) +
            ",\"teachEdited\":" + std::to_string(handle->teach.edited) +
            ",\"savedSearches\":[";
    bool first_saved = true;
    for (const auto& [name, query] : handle->saved_searches) {
        (void)query;
        if (!first_saved) json += ",";
        first_saved = false;
        json += "\"" + json_escape(name) + "\"";
    }
    json += "],\"reportFormat\":" + std::to_string(handle->report_format) +
            ",\"reportText\":\"" + json_escape(handle->report_text) +
            "\"}";
    return copy_out(json, out, cap);
}

int lumen_patchdata_encode(const lumen_patchdata* handle, char* out, int cap) {
    if (handle == nullptr) return 0;
    return copy_out(snapshot_encode(*handle), out, cap);
}

int lumen_patchdata_decode(lumen_patchdata* handle, const char* data) {
    if (handle == nullptr) return 0;
    std::string error;
    if (!snapshot_decode(handle, str_or_empty(data), &error)) {
        return fail(handle, error);
    }
    handle->last_error.clear();
    return 1;
}

const char* lumen_patchdata_last_error(const lumen_patchdata* handle) {
    return handle != nullptr ? handle->last_error.c_str() : "";
}

// --- Depth C API (S07.91, append-only) ---------------------------

namespace {
int depth_result(lumen_patchdata* handle, bool ok, const std::string& error) {
    if (!ok) return fail(handle, error);
    handle->last_error.clear();
    return 1;
}
} // namespace

int lumen_patchdata_set_locked(lumen_patchdata* handle, const char* id,
                               int value) {
    if (handle == nullptr) return 0;
    std::string error;
    return depth_result(handle,
                        handle->entries.set_locked(
                            trim(str_or_empty(id)), value != 0, &error),
                        error);
}

int lumen_patchdata_set_favorite(lumen_patchdata* handle, const char* id,
                                 int value) {
    if (handle == nullptr) return 0;
    std::string error;
    return depth_result(handle,
                        handle->entries.set_favorite(
                            trim(str_or_empty(id)), value != 0, &error),
                        error);
}

int lumen_patchdata_set_note(lumen_patchdata* handle, const char* id,
                             const char* note) {
    if (handle == nullptr) return 0;
    std::string error;
    return depth_result(handle,
                        handle->entries.set_note(trim(str_or_empty(id)),
                                                 str_or_empty(note), &error),
                        error);
}

int lumen_patchdata_move_entry(lumen_patchdata* handle, const char* id,
                               int new_index) {
    if (handle == nullptr) return 0;
    if (new_index < 0) return fail(handle, "indice registro non valido");
    std::string error;
    return depth_result(handle,
                        handle->entries.move(
                            trim(str_or_empty(id)),
                            static_cast<std::size_t>(new_index), &error),
                        error);
}

int lumen_patchdata_rename_entry(lumen_patchdata* handle, const char* id,
                                 const char* new_id) {
    if (handle == nullptr) return 0;
    std::string error;
    return depth_result(handle,
                        handle->entries.rename_id(
                            trim(str_or_empty(id)),
                            trim(str_or_empty(new_id)), &error),
                        error);
}

int lumen_patchdata_duplicate_entry(lumen_patchdata* handle, const char* id,
                                    const char* new_id) {
    if (handle == nullptr) return 0;
    const auto copy = handle->entries.duplicate(
        trim(str_or_empty(id)), trim(str_or_empty(new_id)));
    if (!copy) return fail(handle, copy.error);
    std::string error;
    return depth_result(handle, handle->entries.add(copy.value, &error),
                        error);
}

int lumen_patchdata_remove_template(lumen_patchdata* handle,
                                    const char* name) {
    if (handle == nullptr) return 0;
    if (!handle->templates.erase(trim(str_or_empty(name)))) {
        return fail(handle, "template non trovato");
    }
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_rename_template(lumen_patchdata* handle,
                                    const char* name,
                                    const char* new_name) {
    if (handle == nullptr) return 0;
    std::string error;
    return depth_result(handle,
                        handle->templates.rename(
                            trim(str_or_empty(name)),
                            trim(str_or_empty(new_name)), &error),
                        error);
}

int lumen_patchdata_batch(lumen_patchdata* handle, const char* op,
                          const char* ids_csv, const char* value_text,
                          int value_int) {
    if (handle == nullptr) return 0;
    std::string error;
    const BatchResult result = handle->entries.batch(
        split_csv(ids_csv), trim(str_or_empty(op)),
        str_or_empty(value_text), value_int, &error);
    handle->batch_result = result;
    return depth_result(handle, result.valid, error);
}

int lumen_patchdata_report(lumen_patchdata* handle, int format_idx) {
    if (handle == nullptr) return 0;
    const auto text = handle->entries.report(format_idx);
    if (!text) return fail(handle, text.error);
    handle->report_text = text.value;
    handle->report_format = format_idx;
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_import_csv_policy(lumen_patchdata* handle,
                                      const char* csv, int policy_idx) {
    if (handle == nullptr) return 0;
    if (policy_idx < 0 || policy_idx > 3) {
        return fail(handle, "politica import non valida (0..3)");
    }
    std::string error;
    ImportResult result;
    const bool ok = handle->entries.import_csv_policy(
        str_or_empty(csv), static_cast<ImportPolicy>(policy_idx), &result,
        &error);
    handle->import_result = result;
    return depth_result(handle, ok, error);
}

int lumen_patchdata_search_filters(lumen_patchdata* handle,
                                   const char* text, int universe,
                                   const char* tag, int sort_idx,
                                   int descending, int favorites_only,
                                   int locked_only) {
    if (handle == nullptr) return 0;
    if (!lumen_patchdata_search(handle, text, universe, tag, sort_idx,
                                descending)) {
        return 0;
    }
    handle->query.favorites_only = favorites_only != 0;
    handle->query.locked_only = locked_only != 0;
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_save_search(lumen_patchdata* handle, const char* name) {
    if (handle == nullptr) return 0;
    const std::string key = trim(str_or_empty(name));
    if (key.empty()) return fail(handle, "nome ricerca salvata vuoto");
    handle->saved_searches[key] = handle->query;
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_apply_saved_search(lumen_patchdata* handle,
                                       const char* name) {
    if (handle == nullptr) return 0;
    const auto found =
        handle->saved_searches.find(trim(str_or_empty(name)));
    if (found == handle->saved_searches.end()) {
        return fail(handle, "ricerca salvata non trovata");
    }
    handle->query = found->second;
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_delete_saved_search(lumen_patchdata* handle,
                                        const char* name) {
    if (handle == nullptr) return 0;
    if (handle->saved_searches.erase(trim(str_or_empty(name))) == 0U) {
        return fail(handle, "ricerca salvata non trovata");
    }
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_propose(lumen_patchdata* handle, const char* fixture,
                            const char* profile, int footprint,
                            int preferred_universe, const char* tags_csv) {
    if (handle == nullptr) return 0;
    if (!fits_u16(footprint) || !fits_u16(preferred_universe)) {
        return fail(handle, "footprint/universo proposta fuori range");
    }
    PlacementRequest request;
    request.fixture = trim(str_or_empty(fixture));
    request.profile = trim(str_or_empty(profile));
    request.footprint = static_cast<std::uint16_t>(footprint);
    request.preferred_universe =
        static_cast<std::uint16_t>(preferred_universe);
    request.tags = split_csv(tags_csv);
    handle->proposal =
        propose_placement(handle->entries, request, handle->teach);
    handle->preview_text.clear();
    if (!handle->proposal.valid) {
        return fail(handle, handle->proposal.rationale);
    }
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_preview_proposal(lumen_patchdata* handle,
                                     const char* entry_id) {
    if (handle == nullptr) return 0;
    if (!handle->proposal.valid) {
        return fail(handle, "nessuna proposta AI valida da anteprimare");
    }
    PatchEntry entry = handle->proposal.entry;
    entry.id = trim(str_or_empty(entry_id));
    handle->preview_text = preview_placement(handle->entries, entry);
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_apply_proposal(lumen_patchdata* handle,
                                   const char* entry_id) {
    if (handle == nullptr) return 0;
    if (!handle->proposal.valid) {
        return fail(handle, "nessuna proposta AI valida da applicare");
    }
    PatchEntry entry = handle->proposal.entry;
    entry.id = trim(str_or_empty(entry_id));
    handle->preview_text = preview_placement(handle->entries, entry);
    std::string error;
    // Validated intent only: overlap/duplicate guard in the core,
    // undoable via bridge snapshot, output blocked, TX OFF.
    if (!handle->entries.add(entry, &error)) {
        return fail(handle, error);
    }
    handle->last_error.clear();
    return 1;
}

int lumen_patchdata_teach(lumen_patchdata* handle, int mode) {
    if (handle == nullptr) return 0;
    // mode: 0 accept, 1 reject (placement excluded next propose),
    // 2 edited.
    if (mode == 0) {
        ++handle->teach.accepted;
    } else if (mode == 1) {
        ++handle->teach.rejected;
        if (handle->proposal.valid) {
            handle->teach.rejected_placements.push_back(placement_key(
                handle->proposal.entry.universe,
                handle->proposal.entry.address));
        }
    } else if (mode == 2) {
        ++handle->teach.edited;
    } else {
        return fail(handle, "teach mode non valido (0 accept, 1 reject, 2 edit)");
    }
    handle->last_error.clear();
    return 1;
}

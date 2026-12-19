#include "lumen/cuedata/cuedata_c.h"
#include "lumen/cuedata/cuedata.hpp"

#include <algorithm>
#include <charconv>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

int lumen_cuedata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::cuedata;
    Registry registry;
    CueList list; list.id = "main"; list.name = "Main Bus";
    list.cues = {{2,"Blue","second",500,500,50,TrackingMode::Tracking},
                 {1,"Blackout","house",0,0,0,TrackingMode::Block}};
    registry.add_list(list);
    registry.add_cue("main", Cue{3,"amber","warm",100,200,0,TrackingMode::CueOnly});
    CueFilter filter; filter.text = "amber";
    auto hits = registry.search(filter);
    auto exported = registry.export_list("main");
    Registry restored; bool codec = exported && restored.import_list(*exported) &&
        restored.get("main") && registry.get("main") &&
        *restored.get("main") == *registry.get("main");
    TimingProfile profile{"custom",120,340,50,TrackingMode::Block};
    codec = codec && decode_profile(encode_profile(profile)) == profile;
    out[0]=static_cast<double>(registry.list_ids().size());
    out[1]=static_cast<double>(registry.get("main")->cues.size());
    out[2]=static_cast<double>(timing_presets().size());
    out[3]=static_cast<double>(cue_templates().size());
    out[4]=static_cast<double>(hits.size());
    out[5]=exported?static_cast<double>(exported->size()):0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}

namespace {

using namespace lumen::cuedata;

std::string trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    const auto last = value.find_last_not_of(" \t\r\n");
    return std::string(value.substr(first, last - first + 1));
}

std::vector<std::string> split_trim(std::string_view value, char delim) {
    std::vector<std::string> parts;
    std::size_t start = 0;
    for (;;) {
        const std::size_t end = value.find(delim, start);
        if (end == std::string_view::npos) {
            parts.push_back(trim(value.substr(start)));
            return parts;
        }
        parts.push_back(trim(value.substr(start, end - start)));
        start = end + 1;
    }
}

bool parse_nonneg(const std::string& text, std::uint32_t& result) {
    if (text.empty()) return false;
    const auto parsed = std::from_chars(
        text.data(), text.data() + text.size(), result);
    return parsed.ec == std::errc{} &&
           parsed.ptr == text.data() + text.size();
}

std::optional<TrackingMode> tracking_from_idx(int idx) {
    switch (idx) {
    case 0: return TrackingMode::Tracking;
    case 1: return TrackingMode::CueOnly;
    case 2: return TrackingMode::Block;
    default: return std::nullopt;
    }
}

int tracking_idx(TrackingMode mode) {
    switch (mode) {
    case TrackingMode::Tracking: return 0;
    case TrackingMode::CueOnly: return 1;
    case TrackingMode::Block: return 2;
    }
    return -1;
}

std::string json_escape(std::string_view value) {
    std::string result;
    for (const char ch : value) {
        const auto byte = static_cast<unsigned char>(ch);
        switch (ch) {
        case '"': result += "\\\""; break;
        case '\\': result += "\\\\"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        case '\t': result += "\\t"; break;
        default:
            if (byte < 0x20U) {
                constexpr char hex[] = "0123456789abcdef";
                result += "\\u00";
                result.push_back(hex[(byte >> 4U) & 0x0FU]);
                result.push_back(hex[byte & 0x0FU]);
            } else {
                result.push_back(ch);
            }
        }
    }
    return result;
}

std::string quoted(std::string_view value) {
    return "\"" + json_escape(value) + "\"";
}

bool write_out(const std::string& text, char* out, int cap) {
    if (out == nullptr || cap <= 0 ||
        text.size() + 1 > static_cast<std::size_t>(cap)) {
        return false;
    }
    std::memcpy(out, text.data(), text.size() + 1);
    return true;
}

std::string cue_json(const Cue& cue) {
    const std::uint64_t duration =
        static_cast<std::uint64_t>(cue.fade_in_ms) + cue.fade_out_ms +
        cue.wait_ms;
    return "{\"number\":" + std::to_string(cue.number) +
           ",\"label\":" + quoted(cue.label) +
           ",\"notes\":" + quoted(cue.notes) +
           ",\"fadeInMs\":" + std::to_string(cue.fade_in_ms) +
           ",\"fadeOutMs\":" + std::to_string(cue.fade_out_ms) +
           ",\"waitMs\":" + std::to_string(cue.wait_ms) +
           ",\"durationMs\":" + std::to_string(duration) +
           ",\"tracking\":" + quoted(to_string(cue.tracking)) +
           ",\"trackingIdx\":" + std::to_string(tracking_idx(cue.tracking)) +
           "}";
}

std::string profile_json(const TimingProfile& profile) {
    return "{\"name\":" + quoted(profile.name) +
           ",\"fadeInMs\":" + std::to_string(profile.fade_in_ms) +
           ",\"fadeOutMs\":" + std::to_string(profile.fade_out_ms) +
           ",\"waitMs\":" + std::to_string(profile.wait_ms) +
           ",\"tracking\":" + quoted(to_string(profile.tracking)) +
           ",\"trackingIdx\":" +
           std::to_string(tracking_idx(profile.tracking)) + "}";
}

} // namespace

struct lumen_cuedata {
    Registry registry;
    TimingProfile profile{"Standard", 1000, 1000, 0, TrackingMode::Tracking};
    CueFilter filter;
    CueSort sort = CueSort::NumberAscending;
    std::string last_error;

    lumen_cuedata() {
        // Labelled demo seed (model only, TX OFF): replaced by real
        // show data once the show-file slice owns persistence.
        CueList main_list;
        main_list.id = "main";
        main_list.name = "Main Bus (demo)";
        main_list.cues = {
            {1, "Blackout", "house", 0, 0, 0, TrackingMode::Block},
            {2, "Blue", "second", 500, 500, 50, TrackingMode::Tracking},
            {3, "amber", "warm", 100, 200, 0, TrackingMode::CueOnly}};
        registry.add_list(std::move(main_list));
        CueList fx_list;
        fx_list.id = "fx";
        fx_list.name = "FX (demo)";
        fx_list.cues = {
            {1, "Strobe look", "virtuale", 0, 0, 0, TrackingMode::CueOnly},
            {2, "Chase look", "virtuale", 250, 250, 0,
             TrackingMode::Tracking}};
        registry.add_list(std::move(fx_list));
    }

    bool fail(const char* message) {
        last_error = message;
        return false;
    }
    bool ok() {
        last_error.clear();
        return true;
    }

    std::optional<std::vector<Cue>> parse_cues_spec(const char* spec) {
        std::vector<Cue> cues;
        if (spec == nullptr) {
            fail("spec cue assente");
            return std::nullopt;
        }
        const std::string text = trim(spec);
        if (text.empty()) return cues;
        for (const std::string& entry : split_trim(text, ';')) {
            if (entry.empty()) continue;
            const auto fields = split_trim(entry, ':');
            if (fields.size() != 7) {
                fail("spec cue: attesi numero:label:note:fadeIn:fadeOut:"
                     "wait:tracking");
                return std::nullopt;
            }
            Cue cue;
            std::uint32_t tracking = 0;
            if (!parse_nonneg(fields[0], cue.number) ||
                !parse_nonneg(fields[3], cue.fade_in_ms) ||
                !parse_nonneg(fields[4], cue.fade_out_ms) ||
                !parse_nonneg(fields[5], cue.wait_ms) ||
                !parse_nonneg(fields[6], tracking) || tracking > 2) {
                fail("spec cue: numeri/tracking non validi");
                return std::nullopt;
            }
            cue.label = fields[1];
            cue.notes = fields[2];
            cue.tracking = *tracking_from_idx(static_cast<int>(tracking));
            cues.push_back(std::move(cue));
        }
        return cues;
    }

    std::optional<Cue> make_cue(int number, const char* label,
                                const char* notes, int fade_in_ms,
                                int fade_out_ms, int wait_ms,
                                int tracking) {
        const auto mode = tracking_from_idx(tracking);
        if (number < 0 || fade_in_ms < 0 || fade_out_ms < 0 ||
            wait_ms < 0 || !mode || label == nullptr || notes == nullptr) {
            fail("cue non valida (numeri >= 0, tracking 0..2)");
            return std::nullopt;
        }
        Cue cue;
        cue.number = static_cast<std::uint32_t>(number);
        cue.label = label;
        cue.notes = notes;
        cue.fade_in_ms = static_cast<std::uint32_t>(fade_in_ms);
        cue.fade_out_ms = static_cast<std::uint32_t>(fade_out_ms);
        cue.wait_ms = static_cast<std::uint32_t>(wait_ms);
        cue.tracking = *mode;
        return cue;
    }

    std::string snapshot() const {
        std::string result = "LUMEN-CUEDATA-SNAPSHOT/1\n";
        const std::string encoded_profile = encode_profile(profile);
        result += "PROFILE " + std::to_string(encoded_profile.size()) +
                  "\n" + encoded_profile;
        for (const std::string& id : registry.list_ids()) {
            const auto exported = registry.export_list(id);
            if (!exported) continue;
            result += "LIST " + std::to_string(exported->size()) + "\n" +
                      *exported;
        }
        result += "END\n";
        return result;
    }

    bool restore(const char* data) {
        if (data == nullptr) return fail("snapshot assente");
        std::string_view rest(data);
        const std::string_view header = "LUMEN-CUEDATA-SNAPSHOT/1\n";
        if (!rest.starts_with(header)) {
            return fail("snapshot: header non valido");
        }
        rest.remove_prefix(header.size());
        Registry next_registry;
        std::optional<TimingProfile> next_profile;
        bool saw_end = false;
        while (!rest.empty()) {
            const std::size_t nl = rest.find('\n');
            if (nl == std::string_view::npos) break;
            const std::string_view line = rest.substr(0, nl);
            rest.remove_prefix(nl + 1);
            if (line == "END") {
                saw_end = rest.empty();
                break;
            }
            const bool is_profile = line.starts_with("PROFILE ");
            const bool is_list = line.starts_with("LIST ");
            if (!is_profile && !is_list) {
                return fail("snapshot: sezione sconosciuta");
            }
            std::uint32_t length = 0;
            if (!parse_nonneg(
                    std::string(line.substr(is_profile ? 8 : 5)), length) ||
                length > rest.size()) {
                return fail("snapshot: lunghezza non valida");
            }
            const std::string_view chunk = rest.substr(0, length);
            rest.remove_prefix(length);
            if (is_profile) {
                if (next_profile) return fail("snapshot: profilo doppio");
                next_profile = decode_profile(chunk);
                if (!next_profile) {
                    return fail("snapshot: profilo non valido");
                }
            } else if (!next_registry.import_list(chunk)) {
                return fail("snapshot: lista non valida o duplicata");
            }
        }
        if (!saw_end || !next_profile) {
            return fail("snapshot: incompleto");
        }
        registry = std::move(next_registry);
        profile = *next_profile;
        return ok();
    }

    bool codec_ok() const {
        Registry restored;
        for (const std::string& id : registry.list_ids()) {
            const auto exported = registry.export_list(id);
            if (!exported || !restored.import_list(*exported)) return false;
            const CueList* a = registry.get(id);
            const CueList* b = restored.get(id);
            if (a == nullptr || b == nullptr || !(*a == *b)) return false;
        }
        return decode_profile(encode_profile(profile)) == profile;
    }
};

extern "C" {

lumen_cuedata* lumen_cuedata_create(void) { return new lumen_cuedata(); }

void lumen_cuedata_destroy(lumen_cuedata* handle) { delete handle; }

int lumen_cuedata_add_list(lumen_cuedata* handle, const char* id,
                           const char* name, const char* cues_spec) {
    if (handle == nullptr || id == nullptr || name == nullptr) return 0;
    auto cues = handle->parse_cues_spec(cues_spec);
    if (!cues) return 0;
    CueList list;
    list.id = trim(id);
    list.name = trim(name);
    list.cues = std::move(*cues);
    if (!handle->registry.add_list(std::move(list))) {
        return handle->fail("lista rifiutata dal core (id vuoto/duplicato "
                            "o numeri cue duplicati)") ? 1 : 0;
    }
    return handle->ok() ? 1 : 0;
}

int lumen_cuedata_replace_list(lumen_cuedata* handle, const char* id,
                               const char* name, const char* cues_spec) {
    if (handle == nullptr || id == nullptr || name == nullptr) return 0;
    const std::string list_id = trim(id);
    const CueList* existing = handle->registry.get(list_id);
    if (existing == nullptr) {
        return handle->fail("lista sconosciuta") ? 1 : 0;
    }
    auto cues = handle->parse_cues_spec(cues_spec);
    if (!cues) return 0;
    CueList list;
    list.id = list_id;
    list.name = trim(name);
    list.cues = std::move(*cues);
    Registry probe;
    if (!probe.add_list(list)) {
        return handle->fail("sostituzione rifiutata dal core (nome vuoto "
                            "o numeri cue duplicati)") ? 1 : 0;
    }
    const CueList backup = *existing;
    handle->registry.remove_list(list_id);
    if (!handle->registry.add_list(std::move(list))) {
        handle->registry.add_list(backup);
        return handle->fail("sostituzione fallita, lista ripristinata")
                   ? 1 : 0;
    }
    return handle->ok() ? 1 : 0;
}

int lumen_cuedata_remove_list(lumen_cuedata* handle, const char* id) {
    if (handle == nullptr || id == nullptr) return 0;
    if (!handle->registry.remove_list(trim(id))) {
        return handle->fail("lista sconosciuta") ? 1 : 0;
    }
    return handle->ok() ? 1 : 0;
}

int lumen_cuedata_add_cue(lumen_cuedata* handle, const char* list_id,
                          int number, const char* label, const char* notes,
                          int fade_in_ms, int fade_out_ms, int wait_ms,
                          int tracking) {
    if (handle == nullptr || list_id == nullptr) return 0;
    auto cue = handle->make_cue(number, label, notes, fade_in_ms,
                                fade_out_ms, wait_ms, tracking);
    if (!cue) return 0;
    if (!handle->registry.add_cue(trim(list_id), std::move(*cue))) {
        return handle->fail("cue rifiutata dal core (lista sconosciuta o "
                            "numero duplicato)") ? 1 : 0;
    }
    return handle->ok() ? 1 : 0;
}

int lumen_cuedata_update_cue(lumen_cuedata* handle, const char* list_id,
                             int number, const char* label,
                             const char* notes, int fade_in_ms,
                             int fade_out_ms, int wait_ms, int tracking) {
    if (handle == nullptr || list_id == nullptr) return 0;
    auto cue = handle->make_cue(number, label, notes, fade_in_ms,
                                fade_out_ms, wait_ms, tracking);
    if (!cue) return 0;
    if (!handle->registry.update_cue(trim(list_id), std::move(*cue))) {
        return handle->fail("cue sconosciuta") ? 1 : 0;
    }
    return handle->ok() ? 1 : 0;
}

int lumen_cuedata_remove_cue(lumen_cuedata* handle, const char* list_id,
                             int number) {
    if (handle == nullptr || list_id == nullptr || number < 0) return 0;
    if (!handle->registry.remove_cue(
            trim(list_id), static_cast<std::uint32_t>(number))) {
        return handle->fail("cue sconosciuta") ? 1 : 0;
    }
    return handle->ok() ? 1 : 0;
}

int lumen_cuedata_apply_preset(lumen_cuedata* handle, const char* list_id,
                               int number, const char* preset_name) {
    if (handle == nullptr || list_id == nullptr ||
        preset_name == nullptr || number < 0) return 0;
    const CueList* list = handle->registry.get(trim(list_id));
    if (list == nullptr) return handle->fail("lista sconosciuta") ? 1 : 0;
    const auto found = std::find_if(
        list->cues.begin(), list->cues.end(),
        [number](const Cue& cue) {
            return cue.number == static_cast<std::uint32_t>(number);
        });
    if (found == list->cues.end()) {
        return handle->fail("cue sconosciuta") ? 1 : 0;
    }
    Cue cue = *found;
    if (!apply_timing_preset(cue, trim(preset_name))) {
        return handle->fail("preset timing sconosciuto") ? 1 : 0;
    }
    if (!handle->registry.update_cue(trim(list_id), std::move(cue))) {
        return handle->fail("preset non applicato") ? 1 : 0;
    }
    return handle->ok() ? 1 : 0;
}

int lumen_cuedata_instantiate_template(lumen_cuedata* handle,
                                       const char* list_id,
                                       const char* template_name,
                                       int number, const char* label) {
    if (handle == nullptr || list_id == nullptr ||
        template_name == nullptr || label == nullptr || number < 0) {
        return 0;
    }
    auto cue = instantiate_template(trim(template_name),
                                    static_cast<std::uint32_t>(number),
                                    trim(label));
    if (!cue) return handle->fail("template cue sconosciuto") ? 1 : 0;
    if (!handle->registry.add_cue(trim(list_id), std::move(*cue))) {
        return handle->fail("template rifiutato dal core (lista "
                            "sconosciuta o numero duplicato)") ? 1 : 0;
    }
    return handle->ok() ? 1 : 0;
}

int lumen_cuedata_set_profile(lumen_cuedata* handle, const char* name,
                              int fade_in_ms, int fade_out_ms, int wait_ms,
                              int tracking) {
    if (handle == nullptr || name == nullptr) return 0;
    const auto mode = tracking_from_idx(tracking);
    if (fade_in_ms < 0 || fade_out_ms < 0 || wait_ms < 0 || !mode) {
        return handle->fail("profilo timing non valido") ? 1 : 0;
    }
    TimingProfile profile;
    profile.name = trim(name);
    profile.fade_in_ms = static_cast<std::uint32_t>(fade_in_ms);
    profile.fade_out_ms = static_cast<std::uint32_t>(fade_out_ms);
    profile.wait_ms = static_cast<std::uint32_t>(wait_ms);
    profile.tracking = *mode;
    if (encode_profile(profile).empty()) {
        return handle->fail("profilo timing rifiutato dal core (nome "
                            "vuoto)") ? 1 : 0;
    }
    handle->profile = std::move(profile);
    return handle->ok() ? 1 : 0;
}

int lumen_cuedata_import_profile(lumen_cuedata* handle,
                                 const char* encoded) {
    if (handle == nullptr || encoded == nullptr) return 0;
    auto profile = decode_profile(encoded);
    if (!profile) {
        return handle->fail("import profilo rifiutato dal core "
                            "(LUMEN-TIMING|1)") ? 1 : 0;
    }
    handle->profile = std::move(*profile);
    return handle->ok() ? 1 : 0;
}

int lumen_cuedata_import_list(lumen_cuedata* handle, const char* encoded) {
    if (handle == nullptr || encoded == nullptr) return 0;
    if (!handle->registry.import_list(encoded)) {
        return handle->fail("import lista rifiutato dal core "
                            "(LUMEN-CUELIST|1 o id duplicato)") ? 1 : 0;
    }
    return handle->ok() ? 1 : 0;
}

int lumen_cuedata_export_list(const lumen_cuedata* handle, const char* id,
                              char* out, int cap) {
    if (handle == nullptr || id == nullptr) return 0;
    const auto exported = handle->registry.export_list(trim(id));
    if (!exported) return 0;
    return write_out(*exported, out, cap) ? 1 : 0;
}

int lumen_cuedata_search(lumen_cuedata* handle, const char* text,
                         const char* list_id, int min_number,
                         int max_number, int tracking, int sort_idx) {
    if (handle == nullptr || text == nullptr || list_id == nullptr) {
        return 0;
    }
    if (min_number < 0 || max_number < 0 ||
        (tracking != -1 && !tracking_from_idx(tracking)) ||
        sort_idx < 0 || sort_idx > 5) {
        return handle->fail("ricerca non valida") ? 1 : 0;
    }
    CueFilter filter;
    filter.text = trim(text);
    const std::string list = trim(list_id);
    if (!list.empty()) filter.list_id = list;
    if (min_number > 0) {
        filter.minimum_number = static_cast<std::uint32_t>(min_number);
    }
    if (max_number > 0) {
        filter.maximum_number = static_cast<std::uint32_t>(max_number);
    }
    if (tracking != -1) filter.tracking = tracking_from_idx(tracking);
    handle->filter = std::move(filter);
    handle->sort = static_cast<CueSort>(sort_idx);
    return handle->ok() ? 1 : 0;
}

int lumen_cuedata_state_json(const lumen_cuedata* handle, char* out,
                             int cap) {
    if (handle == nullptr) return 0;
    std::size_t cue_count = 0;
    std::size_t export_bytes = 0;
    std::string lists_json;
    for (const std::string& id : handle->registry.list_ids()) {
        const CueList* list = handle->registry.get(id);
        if (list == nullptr) continue;
        cue_count += list->cues.size();
        const auto exported = handle->registry.export_list(id);
        export_bytes += exported ? exported->size() : 0;
        if (!lists_json.empty()) lists_json += ",";
        lists_json += "{\"id\":" + quoted(list->id) +
                      ",\"name\":" + quoted(list->name) +
                      ",\"cueCount\":" +
                      std::to_string(list->cues.size()) + ",\"cues\":[";
        bool first = true;
        for (const Cue& cue : list->cues) {
            if (!first) lists_json += ",";
            first = false;
            lists_json += cue_json(cue);
        }
        lists_json += "]}";
    }
    const auto matches = handle->registry.search(handle->filter,
                                                 handle->sort);
    std::string matches_json;
    for (const CueMatch& match : matches) {
        if (!matches_json.empty()) matches_json += ",";
        matches_json += "{\"listId\":" + quoted(match.list_id) +
                        ",\"listName\":" + quoted(match.list_name) +
                        ",\"cue\":" + cue_json(match.cue) + "}";
    }
    std::string presets_json;
    for (const TimingProfile& preset : timing_presets()) {
        if (!presets_json.empty()) presets_json += ",";
        presets_json += profile_json(preset);
    }
    std::string templates_json;
    for (const CueTemplate& tpl : cue_templates()) {
        if (!templates_json.empty()) templates_json += ",";
        templates_json += "{\"name\":" + quoted(tpl.name) +
                          ",\"defaultLabel\":" +
                          quoted(tpl.default_label) +
                          ",\"notes\":" + quoted(tpl.notes) +
                          ",\"profile\":" + profile_json(tpl.profile) +
                          "}";
    }
    const std::string json =
        "{\"listCount\":" +
        std::to_string(handle->registry.list_ids().size()) +
        ",\"cueCount\":" + std::to_string(cue_count) +
        ",\"shownMatches\":" + std::to_string(matches.size()) +
        ",\"presetCount\":" + std::to_string(timing_presets().size()) +
        ",\"templateCount\":" + std::to_string(cue_templates().size()) +
        ",\"exportBytes\":" + std::to_string(export_bytes) +
        ",\"snapshotBytes\":" +
        std::to_string(handle->snapshot().size()) +
        ",\"codecOk\":" + (handle->codec_ok() ? "true" : "false") +
        ",\"demoSeed\":true,\"physicalOutputEnabled\":false,"
        "\"txOff\":true,\"lists\":[" + lists_json + "],\"matches\":[" +
        matches_json + "],\"presets\":[" + presets_json +
        "],\"templates\":[" + templates_json + "],\"profile\":" +
        profile_json(handle->profile) + "}";
    return write_out(json, out, cap) ? 1 : 0;
}

int lumen_cuedata_encode(const lumen_cuedata* handle, char* out, int cap) {
    if (handle == nullptr) return 0;
    return write_out(handle->snapshot(), out, cap) ? 1 : 0;
}

int lumen_cuedata_decode(lumen_cuedata* handle, const char* data) {
    if (handle == nullptr) return 0;
    return handle->restore(data) ? 1 : 0;
}

const char* lumen_cuedata_last_error(const lumen_cuedata* handle) {
    return handle == nullptr ? "handle assente"
                             : handle->last_error.c_str();
}

} // extern "C"

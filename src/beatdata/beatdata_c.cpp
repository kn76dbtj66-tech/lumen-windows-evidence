#include "lumen/beatdata/beatdata_c.h"
#include "lumen/beatdata/beatdata.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <map>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace lumen::beatdata;

int lumen_beatdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    Profile profile{"track1","Night Beat","Ada",180000,
        {{"grid-a",127.5,4,-10,0.8,{20,493}},{"grid-b",128.0,4,0,0.9,{0,469,938}}},
        {"house","late"},"demo"};
    Catalog catalog; std::string error;
    catalog.upsert_profile(profile, &error);
    catalog.add_preset({"four","Four count",120.0,4,0,0.75,{"steady"}}, &error);
    std::string encoded; encode_profile(profile, encoded, &error);
    Profile decoded; bool codec = decode_profile(encoded, decoded, &error) && decoded == profile;
    out[0]=static_cast<double>(catalog.profile_count());
    out[1]=static_cast<double>(catalog.presets().size());
    out[2]=static_cast<double>(profile.grids.size());
    out[3]=profile.grids.back().bpm;
    out[4]=static_cast<double>(profile.duration_ms)/1000.0;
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
std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.17g", v);
    return buf;
}

int copy_out(const std::string& text, char* out, int cap) {
    if (out == nullptr || cap <= 0
        || static_cast<int>(text.size()) + 1 > cap)
        return 0;
    std::copy(text.begin(), text.end(), out);
    out[text.size()] = '\0';
    return 1;
}

// Snapshot envelope escaping: same safe-byte ~HH scheme as the core
// profile codec, so preset fields/tags survive any byte content.
bool safe_byte(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
        || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-';
}
bool unescape_text(const std::string& in, std::string& out) {
    std::string decoded;
    for (std::size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '~') {
            if (i + 2 >= in.size()) return false;
            auto hv = [](char c) {
                if (c >= '0' && c <= '9') return c - '0';
                if (c >= 'A' && c <= 'F') return c - 'A' + 10;
                if (c >= 'a' && c <= 'f') return c - 'a' + 10;
                return -1;
            };
            const int hi = hv(in[i + 1]), lo = hv(in[i + 2]);
            if (hi < 0 || lo < 0) return false;
            decoded.push_back(static_cast<char>((hi << 4) | lo));
            i += 2;
        } else {
            if (!safe_byte(static_cast<unsigned char>(in[i]))) return false;
            decoded.push_back(in[i]);
        }
    }
    out = std::move(decoded);
    return true;
}
std::vector<std::string> split_fields(const std::string& line, char delim) {
    std::vector<std::string> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = line.find(delim, start);
        if (end == std::string::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, end - start));
        start = end + 1;
    }
    return fields;
}
template <typename T>
bool parse_num(const std::string& s, T& value) {
    if (s.empty()) return false;
    T parsed{};
    const auto r = std::from_chars(s.data(), s.data() + s.size(), parsed);
    if (r.ec != std::errc{} || r.ptr != s.data() + s.size()) return false;
    value = parsed;
    return true;
}
bool parse_double(const std::string& s, double& value) {
    if (s.empty()) return false;
    double parsed{};
    const auto r = std::from_chars(s.data(), s.data() + s.size(), parsed,
                                   std::chars_format::general);
    if (r.ec != std::errc{} || r.ptr != s.data() + s.size()) return false;
    value = parsed;
    return true;
}

std::string encode_state(const Catalog& catalog) {
    // Core catalog codec v2: meta+order+presets+safety row.
    return catalog.export_catalog();
}

// Atomic: builds a candidate Catalog through core validation only.
bool decode_state(const std::string& input, Catalog& output,
                  std::string& error) {
    if (input.rfind("LUMEN_BEATDATA/2", 0) == 0) {
        Catalog candidate;
        if (!candidate.import_catalog(input, &error)) return false;
        output = std::move(candidate);
        return true;
    }
    // Legacy STATE/1 snapshot decode (pre-depth undo snapshots).
    Catalog candidate;
    std::size_t pos = 0;
    bool header = false;
    while (pos < input.size()) {
        const std::size_t end = input.find('\n', pos);
        if (end == std::string::npos) {
            error = "truncated beatdata state";
            return false;
        }
        const std::string line = input.substr(pos, end - pos);
        pos = end + 1;
        if (!header) {
            if (line != "LUMEN_BEATDATA_STATE/1") {
                error = "unsupported beatdata state header";
                return false;
            }
            header = true;
            continue;
        }
        if (line.rfind("R|", 0) == 0) {
            const auto f = split_fields(line, '|');
            BeatGridPreset preset;
            std::uint32_t beats = 0;
            if (f.size() != 8 || !unescape_text(f[1], preset.id)
                || !unescape_text(f[2], preset.name)
                || !parse_double(f[3], preset.bpm)
                || !parse_num(f[4], beats)
                || !parse_num(f[5], preset.offset_ms)
                || !parse_double(f[6], preset.confidence)) {
                error = "invalid preset record in beatdata state";
                return false;
            }
            preset.beats_per_bar = beats;
            if (!f[7].empty()) {
                for (const auto& raw : split_fields(f[7], ',')) {
                    std::string tag;
                    if (!unescape_text(raw, tag)) {
                        error = "invalid preset tag in beatdata state";
                        return false;
                    }
                    preset.tags.push_back(std::move(tag));
                }
            }
            if (!candidate.add_preset(std::move(preset), &error))
                return false;
        } else if (line.rfind("P|", 0) == 0) {
            std::size_t len = 0;
            if (!parse_num(line.substr(2), len)
                || pos + len > input.size()) {
                error = "invalid profile block in beatdata state";
                return false;
            }
            const std::string block = input.substr(pos, len);
            pos += len;
            if (!candidate.import_profile(block, &error)) return false;
        } else {
            error = "unknown record in beatdata state";
            return false;
        }
    }
    if (!header) {
        error = "empty beatdata state";
        return false;
    }
    output = std::move(candidate);
    return true;
}

std::string grid_json(const BeatGrid& g) {
    std::string markers;
    bool first = true;
    for (const auto m : g.beat_markers_ms) {
        if (!first) markers += ",";
        first = false;
        markers += std::to_string(m);
    }
    return "{\"id\":" + jq(g.id) + ",\"bpm\":" + num(g.bpm)
         + ",\"beatsPerBar\":" + std::to_string(g.beats_per_bar)
         + ",\"offsetMs\":" + std::to_string(g.offset_ms)
         + ",\"confidence\":" + num(g.confidence)
         + ",\"markersText\":" + jq(markers)
         + ",\"markerCount\":" + std::to_string(g.beat_markers_ms.size())
         + "}";
}

} // namespace

struct lumen_beatdata {
    Catalog catalog;
    Filter filter;
    SortBy sort_by = SortBy::title;
    bool descending = false;
    std::string last_error;
    BatchResult batch;
    ImportResult import_result;
    std::string report_text;
    ProfileProposal proposal;
    std::string preview_text;
    TeachFeedback teach;
    struct SavedSearch { Filter filter; SortBy sort_by; bool descending; };
    std::map<std::string, SavedSearch> saved_searches;

    lumen_beatdata() {
        // Seed demo, labelled: registry data only, no audio analysed.
        std::string error;
        catalog.upsert_profile(
            {"track-night", "Night Beat (demo)", "Ada Demo", 180000,
             {{"grid-a", 127.5, 4, -10, 0.8, {20, 493, 966}},
              {"grid-b", 128.0, 4, 0, 0.9, {0, 469, 938}}},
             {"house", "late"}, "seed demo, nessuna analisi audio"},
            &error);
        catalog.upsert_profile(
            {"track-pulse", "Slow Pulse (demo)", "Bo Demo", 240000,
             {{"grid-main", 92.0, 4, 15, 0.85, {15, 667, 1319}}},
             {"downtempo", "late"}, "seed demo, nessuna analisi audio"},
            &error);
        catalog.add_preset({"four", "Four count (demo)", 120.0, 4, 0, 0.75,
                            {"steady"}}, &error);
        catalog.add_preset({"house128", "House 128 (demo)", 128.0, 4, 0, 0.9,
                            {"house", "steady"}}, &error);
    }

    int fail(const std::string& message) {
        last_error = message;
        return 0;
    }
    int ok() {
        last_error.clear();
        return 1;
    }
};

lumen_beatdata* lumen_beatdata_create(void) { return new lumen_beatdata(); }
void lumen_beatdata_destroy(lumen_beatdata* handle) { delete handle; }

int lumen_beatdata_set_profile(lumen_beatdata* h, const char* id,
                               const char* title, const char* artist,
                               long long duration_ms, const char* tags_csv,
                               const char* notes) {
    if (h == nullptr) return 0;
    if (duration_ms < 0) return h->fail("duration_ms must be >= 0");
    Profile profile;
    profile.id = trim(str(id));
    profile.title = str(title);
    profile.artist = str(artist);
    profile.duration_ms = static_cast<std::uint64_t>(duration_ms);
    profile.tags = split_csv(tags_csv);
    profile.notes = str(notes);
    if (const Profile* existing = h->catalog.find_profile(profile.id)) {
        profile.grids = existing->grids;  // metadata edit keeps grids
        profile.locked = existing->locked;
        profile.favorite = existing->favorite;
    }
    std::string error;
    if (!h->catalog.upsert_profile(std::move(profile), &error))
        return h->fail(error.empty() ? "core refused the profile" : error);
    return h->ok();
}
int lumen_beatdata_remove_profile(lumen_beatdata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string key = trim(str(id));
    if (!h->catalog.find_profile(key))
        return h->fail("profile not found");
    if (!h->catalog.erase_profile(key))
        return h->fail("profile is locked");
    return h->ok();
}
int lumen_beatdata_set_grid(lumen_beatdata* h, const char* profile_id,
                            const char* grid_id, double bpm,
                            int beats_per_bar, long long offset_ms,
                            double confidence, const char* markers_csv) {
    if (h == nullptr) return 0;
    const Profile* existing = h->catalog.find_profile(trim(str(profile_id)));
    if (existing == nullptr) return h->fail("profile not found");
    if (beats_per_bar < 0) return h->fail("beats_per_bar out of range");
    BeatGrid grid;
    grid.id = trim(str(grid_id));
    grid.bpm = bpm;
    grid.beats_per_bar = static_cast<std::uint32_t>(beats_per_bar);
    grid.offset_ms = offset_ms;
    grid.confidence = confidence;
    for (const auto& raw : split_csv(markers_csv)) {
        std::int64_t marker = 0;
        if (!parse_num(raw, marker))
            return h->fail("beat markers must be integer ms");
        grid.beat_markers_ms.push_back(marker);
    }
    Profile candidate = *existing;
    bool replaced = false;
    for (auto& g : candidate.grids) {
        if (g.id == grid.id) {
            g = grid;
            replaced = true;
        }
    }
    if (!replaced) candidate.grids.push_back(std::move(grid));
    std::string error;
    if (!h->catalog.upsert_profile(std::move(candidate), &error))
        return h->fail(error.empty() ? "core refused the grid" : error);
    return h->ok();
}
int lumen_beatdata_remove_grid(lumen_beatdata* h, const char* profile_id,
                               const char* grid_id) {
    if (h == nullptr) return 0;
    const Profile* existing = h->catalog.find_profile(trim(str(profile_id)));
    if (existing == nullptr) return h->fail("profile not found");
    Profile candidate = *existing;
    const std::string key = trim(str(grid_id));
    const auto before = candidate.grids.size();
    candidate.grids.erase(
        std::remove_if(candidate.grids.begin(), candidate.grids.end(),
                       [&](const BeatGrid& g) { return g.id == key; }),
        candidate.grids.end());
    if (candidate.grids.size() == before) return h->fail("grid not found");
    std::string error;
    if (!h->catalog.upsert_profile(std::move(candidate), &error))
        return h->fail(error.empty() ? "core refused the edit" : error);
    return h->ok();
}
int lumen_beatdata_set_preset(lumen_beatdata* h, const char* id,
                              const char* name, double bpm,
                              int beats_per_bar, long long offset_ms,
                              double confidence, const char* tags_csv) {
    if (h == nullptr) return 0;
    if (beats_per_bar < 0) return h->fail("beats_per_bar out of range");
    BeatGridPreset preset;
    preset.id = trim(str(id));
    preset.name = str(name);
    preset.bpm = bpm;
    preset.beats_per_bar = static_cast<std::uint32_t>(beats_per_bar);
    preset.offset_ms = offset_ms;
    preset.confidence = confidence;
    preset.tags = split_csv(tags_csv);
    if (const BeatGridPreset* existing = h->catalog.find_preset(preset.id)) {
        preset.locked = existing->locked;
        preset.favorite = existing->favorite;
        preset.note = existing->note;
    }
    std::string error;
    if (!h->catalog.upsert_preset(std::move(preset), &error))
        return h->fail(error.empty() ? "core refused the preset" : error);
    return h->ok();
}
int lumen_beatdata_remove_preset(lumen_beatdata* h, const char* id) {
    if (h == nullptr) return 0;
    std::string error;
    if (!h->catalog.erase_preset(trim(str(id)), &error))
        return h->fail(error.empty() ? "preset not found" : error);
    return h->ok();
}
int lumen_beatdata_apply_preset(lumen_beatdata* h, const char* profile_id,
                                const char* preset_id, const char* grid_id) {
    if (h == nullptr) return 0;
    std::string error;
    if (!h->catalog.apply_preset(trim(str(profile_id)), trim(str(preset_id)),
                                 trim(str(grid_id)), &error))
        return h->fail(error.empty() ? "core refused apply preset" : error);
    return h->ok();
}
int lumen_beatdata_import_profile(lumen_beatdata* h, const char* encoded) {
    if (h == nullptr || encoded == nullptr) return 0;
    std::string error;
    if (!h->catalog.import_profile(encoded, &error))
        return h->fail(error.empty() ? "invalid profile codec" : error);
    return h->ok();
}
int lumen_beatdata_search(lumen_beatdata* h, const char* text,
                          const char* tag, long long min_ms, long long max_ms,
                          double min_bpm, double max_bpm, int sort_idx,
                          int descending) {
    if (h == nullptr) return 0;
    if (sort_idx < 0 || sort_idx > 6) return h->fail("sort_idx out of range");
    if (min_ms < -1 || max_ms < -1)
        return h->fail("duration bounds must be -1 or >= 0");
    if ((min_bpm < 0 && min_bpm != -1) || (max_bpm < 0 && max_bpm != -1)
        || !std::isfinite(min_bpm) || !std::isfinite(max_bpm))
        return h->fail("bpm bounds must be -1 or >= 0");
    Filter filter;
    filter.text = str(text);
    const std::string tag_key = trim(str(tag));
    if (!tag_key.empty()) filter.tag = tag_key;
    if (min_ms >= 0)
        filter.min_duration_ms = static_cast<std::uint64_t>(min_ms);
    if (max_ms >= 0)
        filter.max_duration_ms = static_cast<std::uint64_t>(max_ms);
    if (min_bpm >= 0) filter.min_bpm = min_bpm;
    if (max_bpm >= 0) filter.max_bpm = max_bpm;
    h->filter = std::move(filter);
    h->sort_by = static_cast<SortBy>(sort_idx);
    h->descending = descending != 0;
    return h->ok();
}

int lumen_beatdata_state_json(const lumen_beatdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    const std::string state = encode_state(h->catalog);
    Catalog restored;
    std::string error;
    const bool codec_ok = decode_state(state, restored, error)
        && encode_state(restored) == state;
    const auto all = h->catalog.search({}, SortBy::id);
    const auto shown = h->catalog.search(h->filter, h->sort_by, h->descending);
    std::size_t grid_count = 0;
    for (const auto& p : all) grid_count += p.grids.size();

    std::string j = "{";
    j += "\"profileCount\":" + std::to_string(h->catalog.profile_count());
    j += ",\"presetCount\":" + std::to_string(h->catalog.presets().size());
    j += ",\"gridCount\":" + std::to_string(grid_count);
    j += ",\"shownProfiles\":" + std::to_string(shown.size());
    j += ",\"stateBytes\":" + std::to_string(state.size());
    j += ",\"codecOk\":" + std::string(codec_ok ? "true" : "false");
    j += ",\"txOff\":true";
    j += ",\"noAudioDevice\":true,\"outputBlocked\":true";
    const BeatStats stats = h->catalog.stats();
    j += ",\"lockedCount\":" + std::to_string(stats.locked);
    j += ",\"favoriteCount\":" + std::to_string(stats.favorites);
    j += ",\"issueCount\":" + std::to_string(stats.issue_count);
    j += ",\"diagnostics\":[";
    {
        bool dfirst = true;
        for (const auto& d : stats.diagnostics) {
            if (!dfirst) j += ",";
            dfirst = false;
            j += jq(d);
        }
    }
    j += "],\"registryOrder\":[";
    {
        bool ofirst = true;
        for (const auto& id : h->catalog.registry_order()) {
            if (!ofirst) j += ",";
            ofirst = false;
            j += jq(id);
        }
    }
    j += "],\"presetOrder\":[";
    {
        bool ofirst = true;
        for (const auto& id : h->catalog.preset_order()) {
            if (!ofirst) j += ",";
            ofirst = false;
            j += jq(id);
        }
    }
    j += "],\"batch\":{\"changed\":" + std::to_string(h->batch.changed)
       + ",\"locked\":" + std::to_string(h->batch.locked)
       + ",\"missing\":" + std::to_string(h->batch.missing)
       + ",\"skipped\":" + std::to_string(h->batch.skipped)
       + ",\"valid\":" + (h->batch.valid ? "true" : "false") + "}";
    j += ",\"importResult\":{\"added\":"
       + std::to_string(h->import_result.added)
       + ",\"replaced\":" + std::to_string(h->import_result.replaced)
       + ",\"renamed\":" + std::to_string(h->import_result.renamed)
       + ",\"skipped\":" + std::to_string(h->import_result.skipped)
       + ",\"valid\":" + (h->import_result.valid ? "true" : "false") + "}";
    j += ",\"report\":" + jq(h->report_text);
    j += ",\"teachAccepted\":" + std::to_string(h->teach.accepted);
    j += ",\"teachRejected\":" + std::to_string(h->teach.rejected);
    j += ",\"teachEdited\":" + std::to_string(h->teach.edited);
    j += ",\"savedSearches\":[";
    {
        bool sfirst = true;
        for (const auto& [name, saved] : h->saved_searches) {
            (void)saved;
            if (!sfirst) j += ",";
            sfirst = false;
            j += jq(name);
        }
    }
    j += "],\"proposal\":{\"valid\":"
       + std::string(h->proposal.valid ? "true" : "false");
    if (h->proposal.valid) {
        const Profile& pp = h->proposal.profile;
        const BeatGrid* pg = pp.grids.empty() ? nullptr : &pp.grids.front();
        j += ",\"score\":" + std::to_string(h->proposal.score);
        j += ",\"rationale\":" + jq(h->proposal.rationale);
        j += ",\"explain\":" + jq(h->proposal.explain);
        j += ",\"preview\":" + jq(h->preview_text);
        j += ",\"profile\":{\"id\":" + jq(pp.id)
           + ",\"title\":" + jq(pp.title)
           + ",\"artist\":" + jq(pp.artist)
           + ",\"durationMs\":" + std::to_string(pp.duration_ms)
           + ",\"bpm\":" + num(pg ? pg->bpm : 0)
           + ",\"beatsPerBar\":" + std::to_string(pg ? pg->beats_per_bar : 0)
           + ",\"confidence\":" + num(pg ? pg->confidence : 0)
           + ",\"favorite\":" + (pp.favorite ? "true" : "false")
           + ",\"tagsText\":" + jq(join(pp.tags, ","))
           + ",\"notes\":" + jq(pp.notes) + "}";
    }
    j += "}";
    j += ",\"stateExport\":" + jq(state);
    j += ",\"presets\":[";
    bool first = true;
    for (const auto& preset : h->catalog.presets()) {
        if (!first) j += ",";
        first = false;
        j += "{\"id\":" + jq(preset.id) + ",\"name\":" + jq(preset.name)
           + ",\"bpm\":" + num(preset.bpm)
           + ",\"beatsPerBar\":" + std::to_string(preset.beats_per_bar)
           + ",\"offsetMs\":" + std::to_string(preset.offset_ms)
           + ",\"confidence\":" + num(preset.confidence)
           + ",\"locked\":" + (preset.locked ? "true" : "false")
           + ",\"favorite\":" + (preset.favorite ? "true" : "false")
           + ",\"note\":" + jq(preset.note)
           + ",\"tagsText\":" + jq(join(preset.tags, ",")) + "}";
    }
    j += "],\"profiles\":[";
    first = true;
    for (const auto& p : shown) {
        if (!first) j += ",";
        first = false;
        double bpm_min = 0;
        for (const auto& g : p.grids)
            bpm_min = bpm_min == 0 ? g.bpm : std::min(bpm_min, g.bpm);
        std::string exported;
        encode_profile(p, exported);
        j += "{\"id\":" + jq(p.id) + ",\"title\":" + jq(p.title)
           + ",\"artist\":" + jq(p.artist)
           + ",\"durationMs\":" + std::to_string(p.duration_ms)
           + ",\"locked\":" + (p.locked ? "true" : "false")
           + ",\"favorite\":" + (p.favorite ? "true" : "false")
           + ",\"notes\":" + jq(p.notes)
           + ",\"tagsText\":" + jq(join(p.tags, ","))
           + ",\"bpmMin\":" + num(bpm_min)
           + ",\"gridCount\":" + std::to_string(p.grids.size())
           + ",\"export\":" + jq(exported) + ",\"grids\":[";
        bool gfirst = true;
        for (const auto& g : p.grids) {
            if (!gfirst) j += ",";
            gfirst = false;
            j += grid_json(g);
        }
        j += "]}";
    }
    j += "]}";
    return copy_out(j, out, cap);
}

int lumen_beatdata_encode(const lumen_beatdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    return copy_out(encode_state(h->catalog), out, cap);
}
int lumen_beatdata_decode(lumen_beatdata* h, const char* data) {
    if (h == nullptr || data == nullptr) return 0;
    Catalog candidate;
    std::string error;
    if (!decode_state(data, candidate, error))
        return h->fail(error.empty() ? "invalid beatdata state" : error);
    h->catalog = std::move(candidate);
    return h->ok();
}
const char* lumen_beatdata_last_error(const lumen_beatdata* h) {
    return h == nullptr ? "null handle" : h->last_error.c_str();
}

// ---- Depth C ABI (S22.91) -------------------------------------------
int lumen_beatdata_request_output(lumen_beatdata* h, int enabled) {
    if (h == nullptr) return 0;
    if (enabled)
        return h->fail("output interlock: ON refused, no audio device, "
                       "no playback, TX OFF");
    return h->ok();
}
namespace {
int depth_result(lumen_beatdata* h, bool ok, const std::string& error,
                 const char* fallback) {
    if (!ok) return h->fail(error.empty() ? fallback : error);
    return h->ok();
}
}  // namespace
int lumen_beatdata_set_locked(lumen_beatdata* h, const char* id, int value) {
    if (h == nullptr) return 0;
    std::string e;
    return depth_result(h, h->catalog.set_locked(trim(str(id)), value != 0, &e), e, "profile not found");
}
int lumen_beatdata_set_favorite(lumen_beatdata* h, const char* id, int value) {
    if (h == nullptr) return 0;
    std::string e;
    return depth_result(h, h->catalog.set_favorite(trim(str(id)), value != 0, &e), e, "profile not found");
}
int lumen_beatdata_set_note(lumen_beatdata* h, const char* id, const char* note) {
    if (h == nullptr) return 0;
    std::string e;
    return depth_result(h, h->catalog.set_note(trim(str(id)), str(note), &e), e, "profile not found");
}
int lumen_beatdata_set_tags(lumen_beatdata* h, const char* id, const char* tags_csv) {
    if (h == nullptr) return 0;
    std::string e;
    return depth_result(h, h->catalog.set_tags(trim(str(id)), split_csv(tags_csv), &e), e, "profile not found");
}
int lumen_beatdata_move_profile(lumen_beatdata* h, const char* id, int new_index) {
    if (h == nullptr) return 0;
    if (new_index < 0) return h->fail("registry index out of range");
    std::string e;
    return depth_result(h, h->catalog.move_profile(trim(str(id)),
        static_cast<std::size_t>(new_index), &e), e, "profile not found");
}
int lumen_beatdata_rename_profile(lumen_beatdata* h, const char* id, const char* new_id) {
    if (h == nullptr) return 0;
    std::string e;
    return depth_result(h, h->catalog.rename_profile(trim(str(id)), trim(str(new_id)), &e), e, "profile not found");
}
int lumen_beatdata_duplicate_profile(lumen_beatdata* h, const char* id, const char* new_id) {
    if (h == nullptr) return 0;
    std::string e;
    return depth_result(h, h->catalog.duplicate_profile(trim(str(id)), trim(str(new_id)), &e), e, "profile not found");
}
int lumen_beatdata_set_preset_locked(lumen_beatdata* h, const char* id, int value) {
    if (h == nullptr) return 0;
    std::string e;
    return depth_result(h, h->catalog.set_preset_locked(trim(str(id)), value != 0, &e), e, "preset not found");
}
int lumen_beatdata_set_preset_favorite(lumen_beatdata* h, const char* id, int value) {
    if (h == nullptr) return 0;
    std::string e;
    return depth_result(h, h->catalog.set_preset_favorite(trim(str(id)), value != 0, &e), e, "preset not found");
}
int lumen_beatdata_set_preset_note(lumen_beatdata* h, const char* id, const char* note) {
    if (h == nullptr) return 0;
    std::string e;
    return depth_result(h, h->catalog.set_preset_note(trim(str(id)), str(note), &e), e, "preset not found");
}
int lumen_beatdata_move_preset(lumen_beatdata* h, const char* id, int new_index) {
    if (h == nullptr) return 0;
    if (new_index < 0) return h->fail("registry index out of range");
    std::string e;
    return depth_result(h, h->catalog.move_preset(trim(str(id)),
        static_cast<std::size_t>(new_index), &e), e, "preset not found");
}
int lumen_beatdata_rename_preset(lumen_beatdata* h, const char* id, const char* new_name) {
    if (h == nullptr) return 0;
    std::string e;
    return depth_result(h, h->catalog.rename_preset(trim(str(id)), str(new_name), &e), e, "preset not found");
}
int lumen_beatdata_duplicate_preset(lumen_beatdata* h, const char* id, const char* new_id) {
    if (h == nullptr) return 0;
    std::string e;
    return depth_result(h, h->catalog.duplicate_preset(trim(str(id)), trim(str(new_id)), &e), e, "preset not found");
}
int lumen_beatdata_add_preset_from_grid(lumen_beatdata* h, const char* preset_id,
                                        const char* name, const char* profile_id,
                                        const char* grid_id) {
    if (h == nullptr) return 0;
    std::string e;
    return depth_result(h, h->catalog.add_preset_from_grid(trim(str(preset_id)),
        str(name), trim(str(profile_id)), trim(str(grid_id)), &e), e,
        "grid not found");
}
int lumen_beatdata_batch(lumen_beatdata* h, const char* op, const char* ids_csv,
                         const char* value_text, int value_int) {
    if (h == nullptr) return 0;
    std::string e;
    h->batch = h->catalog.batch_profiles(split_csv(ids_csv), trim(str(op)),
                                         str(value_text), value_int, &e);
    if (!h->batch.valid)
        return h->fail(e.empty() ? "batch refused" : e);
    return h->ok();
}
int lumen_beatdata_report(lumen_beatdata* h, int format_idx) {
    if (h == nullptr) return 0;
    std::string e;
    const auto report = h->catalog.report(format_idx, &e);
    if (!report) return h->fail(e.empty() ? "report refused" : e);
    h->report_text = *report;
    return h->ok();
}
int lumen_beatdata_import_policy(lumen_beatdata* h, const char* data,
                                 int policy_idx) {
    if (h == nullptr || data == nullptr) return 0;
    if (policy_idx < 0 || policy_idx > 3)
        return h->fail("import policy out of range");
    std::string e;
    if (!h->catalog.import_policy(data,
            static_cast<ImportPolicy>(policy_idx), &h->import_result, &e))
        return h->fail(e.empty() ? "import refused" : e);
    return h->ok();
}
int lumen_beatdata_search_filters(lumen_beatdata* h, const char* text,
                                  const char* tag, long long min_ms,
                                  long long max_ms, double min_bpm,
                                  double max_bpm, int sort_idx,
                                  int descending, const char* tags_any_csv,
                                  int favorites_only, int locked_only) {
    if (h == nullptr) return 0;
    if (!lumen_beatdata_search(h, text, tag, min_ms, max_ms, min_bpm,
                               max_bpm, sort_idx, descending))
        return 0;
    h->filter.tags_any = split_csv(tags_any_csv);
    h->filter.favorites_only = favorites_only != 0;
    h->filter.locked_only = locked_only != 0;
    return h->ok();
}
int lumen_beatdata_save_search(lumen_beatdata* h, const char* name) {
    if (h == nullptr) return 0;
    const std::string key = trim(str(name));
    if (key.empty()) return h->fail("saved search name must not be empty");
    h->saved_searches[key] = {h->filter, h->sort_by, h->descending};
    return h->ok();
}
int lumen_beatdata_apply_saved_search(lumen_beatdata* h, const char* name) {
    if (h == nullptr) return 0;
    const auto found = h->saved_searches.find(trim(str(name)));
    if (found == h->saved_searches.end())
        return h->fail("saved search not found");
    h->filter = found->second.filter;
    h->sort_by = found->second.sort_by;
    h->descending = found->second.descending;
    return h->ok();
}
int lumen_beatdata_delete_saved_search(lumen_beatdata* h, const char* name) {
    if (h == nullptr) return 0;
    if (!h->saved_searches.erase(trim(str(name))))
        return h->fail("saved search not found");
    return h->ok();
}
int lumen_beatdata_propose(lumen_beatdata* h, const char* purpose,
                           const char* tags_csv, int favorite) {
    if (h == nullptr) return 0;
    ProfileRequest request;
    request.purpose = trim(str(purpose));
    request.tags = split_csv(tags_csv);
    request.favorite = favorite != 0;
    h->proposal = propose_profile(h->catalog, request, h->teach);
    h->preview_text = preview_profile(h->catalog, h->proposal.profile);
    if (!h->proposal.valid) return h->fail("proposal invalid");
    return h->ok();
}
int lumen_beatdata_preview_proposal(lumen_beatdata* h,
                                    const char* profile_id) {
    if (h == nullptr) return 0;
    if (!h->proposal.valid) return h->fail("no proposal to preview");
    Profile candidate = h->proposal.profile;
    const std::string wanted = trim(str(profile_id));
    if (!wanted.empty()) candidate.id = wanted;
    h->preview_text = preview_profile(h->catalog, candidate);
    return h->ok();
}
int lumen_beatdata_apply_proposal(lumen_beatdata* h,
                                  const char* profile_id) {
    if (h == nullptr) return 0;
    if (!h->proposal.valid) return h->fail("no proposal to apply");
    Profile profile = h->proposal.profile;
    const std::string wanted = trim(str(profile_id));
    if (!wanted.empty()) profile.id = wanted;
    if (h->catalog.find_profile(profile.id))
        return h->fail("duplicate profile id: apply refused");
    std::string e;
    if (!h->catalog.upsert_profile(std::move(profile), &e))
        return h->fail(e.empty() ? "core refused the proposal" : e);
    h->preview_text = preview_profile(h->catalog, h->proposal.profile);
    return h->ok();
}
int lumen_beatdata_teach(lumen_beatdata* h, int mode) {
    if (h == nullptr) return 0;
    if (!h->proposal.valid) return h->fail("no proposal for teach feedback");
    if (mode == 0) ++h->teach.accepted;
    else if (mode == 1) {
        ++h->teach.rejected;
        h->teach.rejected_signatures.push_back(
            profile_signature(h->proposal.profile));
    } else if (mode == 2) ++h->teach.edited;
    else return h->fail("teach mode out of range");
    return h->ok();
}
int lumen_beatdata_export_data(const lumen_beatdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    return copy_out(h->catalog.export_catalog(), out, cap);
}

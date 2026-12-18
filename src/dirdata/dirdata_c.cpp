#include "lumen/dirdata/dirdata_c.h"
#include "lumen/dirdata/dirdata.hpp"

#include <algorithm>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

using namespace lumen::dirdata;

int lumen_dirdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    DirectorData data;
    data.styles().add({"house", "House", "Pumped club"});
    data.styles().add({"theatre", "Theatre", "Slow cues"});
    data.presets().add(
        {"night-drive", "Night Drive", "house", 128, 80, {"club"}, "demo"});
    DirectorProfile profile{"p1", "Night Drive Live", "house", 128, 80,
                            {"club"}, "synthetic demo"};
    data.save(profile);
    auto encoded = encode_profile(profile);
    auto decoded =
        encoded ? decode_profile(*encoded) : std::optional<DirectorProfile>{};
    bool codec = decoded && *decoded == profile;
    out[0] = static_cast<double>(data.size());
    out[1] = static_cast<double>(data.styles().all().size());
    out[2] = static_cast<double>(data.presets().all().size());
    out[3] = static_cast<double>(profile.bpm);
    out[4] = static_cast<double>(profile.intensity);
    out[5] = encoded ? static_cast<double>(encoded->size()) : 0.0;
    out[6] = codec ? 1.0 : 0.0;
    return 7;
}

namespace {

std::string trim(const std::string& s) {
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}
std::string str(const char* s) { return s ? s : ""; }

// "tag1,tag2": empty segments are kept as empty tags so the
// core refuses them instead of the C layer silently
// dropping user input; an entirely empty field means no tags.
std::vector<std::string> parse_tags(const char* text) {
    std::vector<std::string> tags;
    const std::string all = str(text);
    if (trim(all).empty()) return tags;
    std::string cur;
    for (std::size_t i = 0; i <= all.size(); ++i) {
        if (i == all.size() || all[i] == ',') {
            tags.push_back(trim(cur));
            cur.clear();
        } else {
            cur.push_back(all[i]);
        }
    }
    return tags;
}
std::string tags_text(const std::vector<std::string>& tags) {
    std::string out;
    for (const std::string& tag : tags) {
        if (!out.empty()) out += ",";
        out += tag;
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
std::string jq(const std::string& s) {
    return "\"" + json_escape(s) + "\"";
}

int copy_out(const std::string& text, char* out, int cap) {
    if (out == nullptr || cap <= 0
        || static_cast<int>(text.size()) + 1 > cap)
        return 0;
    std::copy(text.begin(), text.end(), out);
    out[text.size()] = '\0';
    return 1;
}

// Percent-encoding for the C-layer snapshot envelope lines
// (styles/presets); profiles ride the core codec instead.
std::string pct_encode(const std::string& value) {
    constexpr char hex[] = "0123456789ABCDEF";
    std::string out;
    for (unsigned char c : value) {
        const bool unreserved = (c >= 'a' && c <= 'z')
            || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
            || c == '-' || c == '_' || c == '.' || c == '~';
        if (unreserved) {
            out.push_back(static_cast<char>(c));
        } else {
            out.push_back('%');
            out.push_back(hex[c >> 4U]);
            out.push_back(hex[c & 0x0FU]);
        }
    }
    return out;
}
bool pct_decode(const std::string& value, std::string& out) {
    out.clear();
    auto hex_value = [](unsigned char c) {
        if (c >= '0' && c <= '9') return static_cast<int>(c - '0');
        if (c >= 'A' && c <= 'F') return static_cast<int>(c - 'A') + 10;
        if (c >= 'a' && c <= 'f') return static_cast<int>(c - 'a') + 10;
        return -1;
    };
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '%') {
            out.push_back(value[i]);
            continue;
        }
        if (i + 2U >= value.size()) return false;
        const int hi = hex_value(static_cast<unsigned char>(value[i + 1]));
        const int lo = hex_value(static_cast<unsigned char>(value[i + 2]));
        if (hi < 0 || lo < 0) return false;
        out.push_back(static_cast<char>((hi << 4) | lo));
        i += 2U;
    }
    return true;
}
std::vector<std::string> split(const std::string& line, char sep) {
    std::vector<std::string> fields;
    std::string cur;
    for (char c : line) {
        if (c == sep) {
            fields.push_back(cur);
            cur.clear();
        } else {
            cur.push_back(c);
        }
    }
    fields.push_back(cur);
    return fields;
}
bool parse_int(const std::string& text, int& value) {
    if (text.empty()) return false;
    try {
        std::size_t used = 0;
        value = std::stoi(text, &used);
        return used == text.size();
    } catch (...) {
        return false;
    }
}

std::string encode_state(const DirectorData& data) {
    std::string out = "LUMEN-DIRDATA-STATE/1\n";
    for (const DirectorStyle& s : data.styles().all()) {
        out += "STYLE\t" + pct_encode(s.id) + "\t" + pct_encode(s.name)
            + "\t" + pct_encode(s.description) + "\n";
    }
    for (const DirectorPreset& p : data.presets().all()) {
        std::string tags;
        for (const std::string& tag : p.tags) {
            if (!tags.empty()) tags += ",";
            tags += pct_encode(tag);
        }
        out += "PRESET\t" + pct_encode(p.id) + "\t" + pct_encode(p.name)
            + "\t" + pct_encode(p.style_id) + "\t"
            + std::to_string(p.bpm) + "\t" + std::to_string(p.intensity)
            + "\t" + tags + "\t" + pct_encode(p.notes) + "\n";
    }
    std::string order;
    for (const std::string& id : data.order()) {
        if (!order.empty()) order += ",";
        order += pct_encode(id);
    }
    out += "ORDER\t" + order + "\n";
    for (const std::string& id : data.order()) {
        const ProfileFeedback fb = data.feedback(id);
        if (fb == ProfileFeedback{}) continue;
        out += "FEEDBACK\t" + pct_encode(id) + "\t"
            + std::to_string(fb.usage_count) + "\t"
            + std::to_string(fb.last_used_day) + "\t"
            + std::to_string(fb.accepted) + "\t"
            + std::to_string(fb.rejected) + "\t"
            + std::to_string(fb.edited) + "\n";
    }
    out += data.export_text(); // core LUMEN-DIRDATA/1 profiles
    return out;
}

// Decode into a candidate validated by the core; on any
// failure the candidate is discarded by the caller.
bool decode_state(const std::string& text, DirectorData& candidate,
                  std::string& error) {
    const std::vector<std::string> lines = split(text, '\n');
    if (lines.empty() || trim(lines[0]) != "LUMEN-DIRDATA-STATE/1") {
        error = "invalid dirdata state header";
        return false;
    }
    std::string profiles_text;
    bool in_profiles = false;
    std::vector<std::string> pending_order;
    bool has_order = false;
    std::vector<std::pair<std::string, ProfileFeedback>>
        pending_feedback;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        std::string line = lines[i];
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (in_profiles) {
            profiles_text += line + "\n";
            continue;
        }
        if (line == "LUMEN-DIRDATA/1") {
            in_profiles = true;
            profiles_text = line + "\n";
            continue;
        }
        if (line.empty()) continue;
        const std::vector<std::string> f = split(line, '\t');
        if (f[0] == "STYLE" && f.size() == 4U) {
            DirectorStyle style;
            if (!pct_decode(f[1], style.id)
                || !pct_decode(f[2], style.name)
                || !pct_decode(f[3], style.description)
                || !candidate.styles().add(std::move(style))) {
                error = "invalid or duplicate style in state";
                return false;
            }
        } else if (f[0] == "PRESET" && f.size() == 8U) {
            DirectorPreset preset;
            int bpm = 0;
            int intensity = 0;
            bool tags_ok = true;
            if (!f[6].empty()) {
                for (const std::string& raw : split(f[6], ',')) {
                    std::string tag;
                    tags_ok = tags_ok && pct_decode(raw, tag);
                    preset.tags.push_back(std::move(tag));
                }
            }
            if (!pct_decode(f[1], preset.id)
                || !pct_decode(f[2], preset.name)
                || !pct_decode(f[3], preset.style_id)
                || !pct_decode(f[7], preset.notes) || !tags_ok
                || !parse_int(f[4], bpm) || bpm < 0 || bpm > 65535
                || !parse_int(f[5], intensity) || intensity < 0
                || intensity > 255) {
                error = "invalid preset in state";
                return false;
            }
            preset.bpm = static_cast<std::uint16_t>(bpm);
            preset.intensity = static_cast<std::uint8_t>(intensity);
            if (candidate.styles().find(preset.style_id) == nullptr
                || !candidate.presets().add(std::move(preset))) {
                error = "preset with unknown style or duplicate in state";
                return false;
            }
        } else if (f[0] == "ORDER" && f.size() == 2U) {
            has_order = true;
            if (!f[1].empty()) {
                for (const std::string& raw : split(f[1], ',')) {
                    std::string id;
                    if (!pct_decode(raw, id) || id.empty()) {
                        error = "invalid order in dirdata state";
                        return false;
                    }
                    pending_order.push_back(std::move(id));
                }
            }
        } else if (f[0] == "FEEDBACK" && f.size() == 7U) {
            std::string id;
            int usage = 0, day = 0, acc = 0, rej = 0, ed = 0;
            if (!pct_decode(f[1], id) || id.empty()
                || !parse_int(f[2], usage) || usage < 0
                || !parse_int(f[3], day)
                || !parse_int(f[4], acc) || acc < 0
                || !parse_int(f[5], rej) || rej < 0
                || !parse_int(f[6], ed) || ed < 0) {
                error = "invalid feedback in dirdata state";
                return false;
            }
            ProfileFeedback fb;
            fb.usage_count = static_cast<std::size_t>(usage);
            fb.last_used_day = day;
            fb.accepted = static_cast<std::size_t>(acc);
            fb.rejected = static_cast<std::size_t>(rej);
            fb.edited = static_cast<std::size_t>(ed);
            pending_feedback.emplace_back(std::move(id), fb);
        } else {
            error = "invalid line in dirdata state";
            return false;
        }
    }
    if (!in_profiles) {
        error = "missing profile section in dirdata state";
        return false;
    }
    const ImportSummary summary = candidate.import_text(profiles_text);
    if (!summary.header_valid || summary.rejected != 0U) {
        error = summary.errors.empty()
            ? "invalid profiles in dirdata state"
            : summary.errors.front();
        return false;
    }
    if (has_order && !candidate.restore_order(pending_order)) {
        error = "order is not a profile permutation in state";
        return false;
    }
    for (const auto& [id, fb] : pending_feedback) {
        if (!candidate.restore_feedback(id, fb)) {
            error = "feedback for unknown profile in state";
            return false;
        }
    }
    return true;
}

} // namespace

struct lumen_dirdata {
    DirectorData data;
    SearchOptions options;
    ProfileSort sort = ProfileSort::id;
    bool descending = false;
    std::string last_error;
    // Computed profile codec preview (core encode/decode).
    bool preview_valid = false;
    std::string preview_profile;
    std::string preview_encoded;
    bool preview_decoded_ok = false;
    // Depth state: batch/import results, report cache, AI intent.
    bool batch_valid = false;
    std::string batch_op;
    BatchResult batch_result;
    bool import_valid = false;
    ImportSummary import_result;
    int report_format = 0;
    std::string report_text;
    bool report_dirty = true;
    Intent intent;
    std::string intent_explain;

    lumen_dirdata() {
        // Seed demo, labelled. Profiles are data only: no
        // Director inference is run on them.
        data.styles().add(
            {"club", "Club (demo)", "Pumped club shaping (demo)"});
        data.styles().add(
            {"teatro", "Teatro (demo)", "Slow cue shaping (demo)"});
        data.presets().add({"night-drive", "Night Drive (demo)", "club",
                            128, 80, {"club", "peak"}, "seed demo"});
        data.presets().add({"scena-lenta", "Scena Lenta (demo)", "teatro",
                            72, 45, {"soft", "wide"}, "seed demo"});
        data.save({"p-club", "Night Drive Live (demo)", "club", 128, 80,
                   {"club", "peak"}, "seed demo"});
        data.save({"p-teatro", "Scena Lenta Live (demo)", "teatro", 72, 45,
                   {"soft", "wide"}, "seed demo"});
        preview("p-club");
    }

    int fail(const std::string& message) {
        last_error = message;
        return 0;
    }
    int ok() {
        last_error.clear();
        return 1;
    }
    int committed() {
        preview_valid = false; // described the old state
        report_dirty = true;
        if (!intent.profile_id.empty()
            && data.find(intent.profile_id) != nullptr) {
            intent = data.preview_apply(intent.profile_id);
            intent_explain = data.explain_intent(intent.profile_id);
        } else {
            intent = Intent{};
            intent_explain.clear();
        }
        return ok();
    }
    int preview(const std::string& profile_id) {
        const DirectorProfile* profile = data.find(profile_id);
        if (profile == nullptr) return fail("profile not found");
        auto encoded = encode_profile(*profile);
        if (!encoded)
            return fail("core refused the profile codec preview");
        const auto decoded = decode_profile(*encoded);
        preview_decoded_ok = decoded && *decoded == *profile;
        preview_profile = profile_id;
        preview_encoded = std::move(*encoded);
        preview_valid = true;
        return ok();
    }
};

lumen_dirdata* lumen_dirdata_create(void) { return new lumen_dirdata(); }
void lumen_dirdata_destroy(lumen_dirdata* handle) { delete handle; }

int lumen_dirdata_set_style(lumen_dirdata* h, const char* id,
                            const char* name,
                            const char* description) {
    if (h == nullptr) return 0;
    DirectorStyle style{trim(str(id)), str(name), str(description)};
    // Core registry is insert-only: upsert on a candidate.
    DirectorData candidate = h->data;
    candidate.styles().erase(style.id);
    if (!candidate.styles().add(std::move(style)))
        return h->fail("core refused the style (empty id or name)");
    h->data = std::move(candidate);
    return h->committed();
}
int lumen_dirdata_remove_style(lumen_dirdata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string sid = trim(str(id));
    if (h->data.styles().find(sid) == nullptr)
        return h->fail("style not found");
    std::string referents;
    for (const DirectorProfile& p : h->data.search()) {
        if (p.style_id == sid) {
            if (!referents.empty()) referents += ", ";
            referents += "profile " + p.id;
        }
    }
    for (const DirectorPreset& p : h->data.presets().all()) {
        if (p.style_id == sid) {
            if (!referents.empty()) referents += ", ";
            referents += "preset " + p.id;
        }
    }
    if (!referents.empty())
        return h->fail("style referenced by " + referents);
    if (!h->data.styles().erase(sid))
        return h->fail("core refused the style removal");
    return h->committed();
}
int lumen_dirdata_set_preset(lumen_dirdata* h, const char* id,
                             const char* name, const char* style_id,
                             int bpm, int intensity, const char* tags,
                             const char* notes) {
    if (h == nullptr) return 0;
    if (bpm < 0 || bpm > 65535 || intensity < 0 || intensity > 255)
        return h->fail("bpm/intensity out of range");
    DirectorPreset preset;
    preset.id = trim(str(id));
    preset.name = str(name);
    preset.style_id = trim(str(style_id));
    preset.bpm = static_cast<std::uint16_t>(bpm);
    preset.intensity = static_cast<std::uint8_t>(intensity);
    preset.tags = parse_tags(tags);
    preset.notes = str(notes);
    if (h->data.styles().find(preset.style_id) == nullptr)
        return h->fail("unknown style: " + preset.style_id);
    DirectorData candidate = h->data;
    candidate.presets().erase(preset.id);
    if (!candidate.presets().add(std::move(preset)))
        return h->fail(
            "core refused the preset (id/name, bpm 20..300, "
            "intensity 0..100, non-empty tags)");
    h->data = std::move(candidate);
    return h->committed();
}
int lumen_dirdata_remove_preset(lumen_dirdata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string pid = trim(str(id));
    if (h->data.presets().find(pid) == nullptr)
        return h->fail("preset not found");
    if (!h->data.presets().erase(pid))
        return h->fail("core refused the preset removal");
    return h->committed();
}
int lumen_dirdata_apply_preset(lumen_dirdata* h, const char* preset_id,
                               const char* new_profile_id,
                               const char* new_profile_name) {
    if (h == nullptr) return 0;
    const std::string pid = trim(str(new_profile_id));
    if (h->data.find(pid) != nullptr)
        return h->fail("profile id already exists: " + pid);
    auto profile = h->data.presets().instantiate(
        trim(str(preset_id)), pid, str(new_profile_name));
    if (!profile)
        return h->fail(
            "core refused the preset apply (unknown preset or "
            "empty id/name)");
    if (!h->data.save(std::move(*profile)))
        return h->fail("core refused the instantiated profile");
    return h->committed();
}
int lumen_dirdata_set_profile(lumen_dirdata* h, const char* id,
                              const char* name, const char* style_id,
                              int bpm, int intensity, const char* tags,
                              const char* notes) {
    if (h == nullptr) return 0;
    if (bpm < 0 || bpm > 65535 || intensity < 0 || intensity > 255)
        return h->fail("bpm/intensity out of range");
    DirectorProfile profile;
    profile.id = trim(str(id));
    profile.name = str(name);
    profile.style_id = trim(str(style_id));
    profile.bpm = static_cast<std::uint16_t>(bpm);
    profile.intensity = static_cast<std::uint8_t>(intensity);
    profile.tags = parse_tags(tags);
    profile.notes = str(notes);
    if (h->data.styles().find(profile.style_id) == nullptr)
        return h->fail("unknown style: " + profile.style_id);
    if (const DirectorProfile* existing = h->data.find(profile.id)) {
        profile.locked = existing->locked;
        profile.favorite = existing->favorite;
        if (existing->locked)
            return h->fail("profile locked: " + profile.id
                           + " (unlock to edit)");
    }
    if (!h->data.save(std::move(profile)))
        return h->fail(
            "core refused the profile (id/name, bpm 20..300, "
            "intensity 0..100, non-empty tags)");
    return h->committed();
}
int lumen_dirdata_remove_profile(lumen_dirdata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string pid = trim(str(id));
    const DirectorProfile* existing = h->data.find(pid);
    if (existing == nullptr) return h->fail("profile not found");
    if (existing->locked)
        return h->fail("profile locked: " + pid + " (unlock to remove)");
    if (!h->data.erase(pid))
        return h->fail("core refused the profile removal");
    return h->committed();
}
int lumen_dirdata_preview_profile_codec(lumen_dirdata* h,
                                        const char* profile_id) {
    if (h == nullptr) return 0;
    return h->preview(trim(str(profile_id)));
}
int lumen_dirdata_import_data_policy(lumen_dirdata* h,
                                     const char* encoded,
                                     int policy_idx) {
    if (h == nullptr || encoded == nullptr) return 0;
    if (policy_idx < 0 || policy_idx > 3)
        return h->fail("import policy out of range");
    // Core import is partial; run it on a candidate so a
    // refused import leaves the working state untouched.
    DirectorData candidate = h->data;
    const ImportSummary summary = candidate.import_text(
        encoded, static_cast<ImportPolicy>(policy_idx));
    if (!summary.header_valid || summary.rejected != 0U) {
        std::string message = "import refused by core";
        for (const std::string& error : summary.errors)
            message += "; " + error;
        return h->fail(message);
    }
    h->data = std::move(candidate);
    h->import_valid = true;
    h->import_result = summary;
    return h->committed();
}
int lumen_dirdata_import_data(lumen_dirdata* h, const char* encoded) {
    return lumen_dirdata_import_data_policy(h, encoded, 0);
}
int lumen_dirdata_search_filters(lumen_dirdata* h, const char* text,
                                 const char* style_id,
                                 const char* tag, int min_bpm,
                                 int max_bpm, int sort_idx,
                                 int descending, int favorites_only,
                                 int locked_only) {
    if (h == nullptr) return 0;
    if (sort_idx < 0 || sort_idx > 5)
        return h->fail("sort_idx out of range");
    if (min_bpm < 0 || min_bpm > 65535 || max_bpm < 0
        || max_bpm > 65535)
        return h->fail("bpm bound out of range");
    if (min_bpm != 0 && max_bpm != 0 && min_bpm > max_bpm)
        return h->fail("min bpm above max bpm");
    SearchOptions options;
    options.text = str(text);
    const std::string style = trim(str(style_id));
    if (!style.empty()) options.style_id = style;
    const std::string wanted_tag = trim(str(tag));
    if (!wanted_tag.empty()) options.tag = wanted_tag;
    if (min_bpm != 0)
        options.min_bpm = static_cast<std::uint16_t>(min_bpm);
    if (max_bpm != 0)
        options.max_bpm = static_cast<std::uint16_t>(max_bpm);
    options.favorites_only = favorites_only != 0;
    options.locked_only = locked_only != 0;
    h->options = std::move(options);
    h->sort = static_cast<ProfileSort>(sort_idx);
    h->descending = descending != 0;
    return h->ok();
}


int lumen_dirdata_search(lumen_dirdata* h, const char* text,
                         const char* style_id, const char* tag,
                         int min_bpm, int max_bpm, int sort_idx,
                         int descending) {
    return lumen_dirdata_search_filters(h, text, style_id, tag,
                                        min_bpm, max_bpm, sort_idx,
                                        descending, 0, 0);
}
int lumen_dirdata_move_profile(lumen_dirdata* h, const char* id,
                               int new_index) {
    if (h == nullptr || new_index < 0)
        return h ? h->fail("move index out of range") : 0;
    const std::string pid = trim(str(id));
    const DirectorProfile* existing = h->data.find(pid);
    if (existing == nullptr) return h->fail("profile not found");
    if (existing->locked)
        return h->fail("profile locked: " + pid + " (unlock to move)");
    if (!h->data.move(pid, static_cast<std::size_t>(new_index)))
        return h->fail("core refused the profile move");
    return h->committed();
}
int lumen_dirdata_duplicate_profile(lumen_dirdata* h, const char* id,
                                    const char* new_id,
                                    const char* new_name) {
    if (h == nullptr) return 0;
    if (!h->data.duplicate(trim(str(id)), trim(str(new_id)),
                           str(new_name)))
        return h->fail("core refused the duplicate (unknown source "
                       "or existing/empty new id/name)");
    return h->committed();
}
int lumen_dirdata_set_locked(lumen_dirdata* h, const char* id,
                             int locked) {
    if (h == nullptr) return 0;
    if (!h->data.set_locked(trim(str(id)), locked != 0))
        return h->fail("profile not found");
    return h->committed();
}
int lumen_dirdata_set_favorite(lumen_dirdata* h, const char* id,
                               int favorite) {
    if (h == nullptr) return 0;
    const std::string pid = trim(str(id));
    const DirectorProfile* existing = h->data.find(pid);
    if (existing == nullptr) return h->fail("profile not found");
    if (existing->locked)
        return h->fail("profile locked: " + pid);
    if (!h->data.set_favorite(pid, favorite != 0))
        return h->fail("core refused the favorite change");
    return h->committed();
}
int lumen_dirdata_batch(lumen_dirdata* h, const char* op,
                        const char* ids_csv, const char* value_text,
                        int value_int) {
    if (h == nullptr) return 0;
    std::vector<std::string> ids;
    for (const std::string& raw : split(str(ids_csv), ',')) {
        const std::string id = trim(raw);
        if (!id.empty()) ids.push_back(id);
    }
    const std::string operation = trim(str(op));
    BatchResult result;
    if (operation == "delete") result = h->data.batch_remove(ids);
    else if (operation == "add-tag")
        result = h->data.batch_add_tag(ids, trim(str(value_text)));
    else if (operation == "remove-tag")
        result = h->data.batch_remove_tag(ids, trim(str(value_text)));
    else if (operation == "intensity") {
        if (value_int < 0 || value_int > 100)
            return h->fail("batch intensity out of range 0..100");
        result = h->data.batch_set_intensity(
            ids, static_cast<std::uint8_t>(value_int));
    } else if (operation == "favorite")
        result = h->data.batch_set_favorite(ids, value_int != 0);
    else if (operation == "prefix-name")
        result = h->data.batch_prefix_name(ids, str(value_text));
    else return h->fail("unknown batch op: " + operation);
    h->batch_valid = true;
    h->batch_op = operation;
    h->batch_result = result;
    return h->committed();
}
int lumen_dirdata_report(lumen_dirdata* h, int format_idx) {
    if (h == nullptr) return 0;
    if (format_idx < 0 || format_idx > 2)
        return h->fail("report format out of range");
    h->report_format = format_idx;
    h->report_text = h->data.report(
        static_cast<ReportFormat>(format_idx));
    h->report_dirty = false;
    return h->ok();
}
int lumen_dirdata_preview_apply(lumen_dirdata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string pid = trim(str(id));
    h->intent = h->data.preview_apply(pid);
    h->intent_explain = h->data.explain_intent(pid);
    if (h->data.find(pid) == nullptr)
        return h->fail("profile not found");
    return h->ok();  // locked preview is shown, verdict refused
}
int lumen_dirdata_apply_intent(lumen_dirdata* h, const char* id,
                               int day) {
    if (h == nullptr) return 0;
    const std::string pid = trim(str(id));
    h->intent = h->data.apply_intent(pid, day);
    h->intent_explain = h->data.explain_intent(pid);
    if (!h->intent.valid) return h->fail(h->intent.explanation);
    return h->committed();
}
int lumen_dirdata_teach(lumen_dirdata* h, const char* id, int mode) {
    if (h == nullptr) return 0;
    if (mode < 0 || mode > 2) return h->fail("teach mode out of range");
    const std::string pid = trim(str(id));
    const DirectorProfile* existing = h->data.find(pid);
    if (existing == nullptr) return h->fail("profile not found");
    if (existing->locked)
        return h->fail("profile locked: " + pid + " (teach refused)");
    if (!h->data.teach(pid, static_cast<TeachMode>(mode)))
        return h->fail("core refused the teach feedback");
    return h->committed();
}
int lumen_dirdata_preview_situation(lumen_dirdata* h,
                                    const char* style_id,
                                    int target_bpm,
                                    int min_intensity) {
    if (h == nullptr) return 0;
    if (target_bpm < 0 || target_bpm > 65535 || min_intensity < 0
        || min_intensity > 255)
        return h->fail("suggestion bpm/intensity out of range");
    h->intent = h->data.propose(
        trim(str(style_id)),
        static_cast<std::uint16_t>(target_bpm),
        static_cast<std::uint8_t>(min_intensity));
    h->intent_explain = h->intent.profile_id.empty()
        ? h->intent.explanation
        : h->data.explain_intent(h->intent.profile_id);
    if (!h->intent.valid) return h->fail(h->intent.explanation);
    return h->ok();
}

int lumen_dirdata_state_json(const lumen_dirdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    const std::string state = encode_state(h->data);
    DirectorData restored;
    std::string error;
    const bool codec_ok = decode_state(state, restored, error)
        && encode_state(restored) == state;
    const auto shown =
        h->data.search(h->options, h->sort, h->descending);
    const auto all_profiles = h->data.search();

    std::string j = "{";
    j += "\"profileCount\":" + std::to_string(h->data.size());
    j += ",\"styleCount\":"
        + std::to_string(h->data.styles().all().size());
    j += ",\"presetCount\":"
        + std::to_string(h->data.presets().all().size());
    j += ",\"shownProfiles\":" + std::to_string(shown.size());
    j += ",\"stateBytes\":" + std::to_string(state.size());
    j += ",\"codecOk\":" + std::string(codec_ok ? "true" : "false");
    j += ",\"inferenceRun\":false";
    j += ",\"txOff\":true";
    const Stats stats = h->data.stats();
    j += ",\"lockedCount\":" + std::to_string(stats.locked);
    j += ",\"favoriteCount\":" + std::to_string(stats.favorites);
    j += ",\"averageBpm\":" + std::to_string(stats.average_bpm);
    j += ",\"averageIntensity\":"
        + std::to_string(stats.average_intensity);
    j += ",\"issueCount\":" + std::to_string(stats.issue_count);
    j += ",\"usageTotal\":" + std::to_string(stats.usage_total);
    j += ",\"teachAccepted\":" + std::to_string(stats.teach_accepted);
    j += ",\"teachRejected\":" + std::to_string(stats.teach_rejected);
    j += ",\"teachEdited\":" + std::to_string(stats.teach_edited);
    j += ",\"registryOrder\":[";
    {
        bool first_id = true;
        for (const std::string& id : h->data.order()) {
            if (!first_id) j += ",";
            first_id = false;
            j += jq(id);
        }
    }
    j += "]";
    j += ",\"stateExport\":" + jq(h->data.export_text());
    j += ",\"profiles\":[";
    bool first = true;
    for (const DirectorProfile& p : shown) {
        if (!first) j += ",";
        first = false;
        const DirectorStyle* style = h->data.styles().find(p.style_id);
        j += "{\"id\":" + jq(p.id) + ",\"name\":" + jq(p.name)
            + ",\"styleId\":" + jq(p.style_id) + ",\"styleName\":"
            + jq(style ? style->name : std::string())
            + ",\"bpm\":" + std::to_string(p.bpm)
            + ",\"intensity\":" + std::to_string(p.intensity)
            + ",\"tagsText\":" + jq(tags_text(p.tags))
            + ",\"notes\":" + jq(p.notes)
            + ",\"locked\":" + (p.locked ? "true" : "false")
            + ",\"favorite\":" + (p.favorite ? "true" : "false")
            + ",\"usageCount\":"
            + std::to_string(h->data.feedback(p.id).usage_count)
            + ",\"teachAccepted\":"
            + std::to_string(h->data.feedback(p.id).accepted)
            + ",\"teachRejected\":"
            + std::to_string(h->data.feedback(p.id).rejected)
            + ",\"teachEdited\":"
            + std::to_string(h->data.feedback(p.id).edited)
            + "}";
    }
    j += "],\"styles\":[";
    first = true;
    for (const DirectorStyle& s : h->data.styles().all()) {
        if (!first) j += ",";
        first = false;
        std::size_t profiles = 0;
        for (const DirectorProfile& p : all_profiles)
            if (p.style_id == s.id) ++profiles;
        std::size_t presets = 0;
        for (const DirectorPreset& p : h->data.presets().all())
            if (p.style_id == s.id) ++presets;
        j += "{\"id\":" + jq(s.id) + ",\"name\":" + jq(s.name)
            + ",\"description\":" + jq(s.description)
            + ",\"profileCount\":" + std::to_string(profiles)
            + ",\"presetCount\":" + std::to_string(presets) + "}";
    }
    j += "],\"presets\":[";
    first = true;
    for (const DirectorPreset& p : h->data.presets().all()) {
        if (!first) j += ",";
        first = false;
        const DirectorStyle* style = h->data.styles().find(p.style_id);
        j += "{\"id\":" + jq(p.id) + ",\"name\":" + jq(p.name)
            + ",\"styleId\":" + jq(p.style_id) + ",\"styleName\":"
            + jq(style ? style->name : std::string())
            + ",\"bpm\":" + std::to_string(p.bpm)
            + ",\"intensity\":" + std::to_string(p.intensity)
            + ",\"tagsText\":" + jq(tags_text(p.tags))
            + ",\"notes\":" + jq(p.notes) + "}";
    }
    j += "],\"preview\":{";
    j += "\"valid\":"
        + std::string(h->preview_valid ? "true" : "false");
    j += ",\"profileId\":" + jq(h->preview_profile);
    j += ",\"encodedBytes\":"
        + std::to_string(h->preview_valid
                             ? h->preview_encoded.size() : 0);
    j += ",\"header\":"
        + jq(h->preview_valid ? std::string("DIRPROFILE/1")
                              : std::string());
    j += ",\"decodedOk\":"
        + std::string(h->preview_valid && h->preview_decoded_ok
                          ? "true" : "false");
    j += "}";
    j += ",\"batch\":{\"valid\":"
        + std::string(h->batch_valid ? "true" : "false")
        + ",\"op\":" + jq(h->batch_op)
        + ",\"changed\":" + std::to_string(h->batch_result.changed)
        + ",\"skippedLocked\":"
        + std::to_string(h->batch_result.skipped_locked)
        + ",\"missing\":" + std::to_string(h->batch_result.missing)
        + "}";
    j += ",\"importResult\":{\"valid\":"
        + std::string(h->import_valid ? "true" : "false")
        + ",\"added\":" + std::to_string(h->import_result.imported)
        + ",\"replaced\":" + std::to_string(h->import_result.replaced)
        + ",\"renamed\":" + std::to_string(h->import_result.renamed)
        + ",\"skipped\":" + std::to_string(h->import_result.skipped)
        + ",\"rejected\":" + std::to_string(h->import_result.rejected)
        + "}";
    if (h->report_dirty) {
        // const handle: cache refresh only, no state mutation.
        auto* mut = const_cast<lumen_dirdata*>(h);
        mut->report_text = h->data.report(
            static_cast<ReportFormat>(h->report_format));
        mut->report_dirty = false;
    }
    j += ",\"reportFormat\":" + std::to_string(h->report_format);
    j += ",\"reportText\":" + jq(h->report_text);
    j += ",\"intent\":{\"valid\":"
        + std::string(h->intent.valid ? "true" : "false")
        + ",\"profileId\":" + jq(h->intent.profile_id)
        + ",\"styleId\":" + jq(h->intent.style_id)
        + ",\"bpm\":" + std::to_string(h->intent.bpm)
        + ",\"intensity\":" + std::to_string(h->intent.intensity)
        + ",\"confidence\":" + std::to_string(h->intent.confidence)
        + ",\"explanation\":" + jq(h->intent.explanation)
        + ",\"explain\":" + jq(h->intent_explain)
        + ",\"physicalOutputBlocked\":true}";
    j += "}";
    return copy_out(j, out, cap);
}

int lumen_dirdata_encode(const lumen_dirdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    return copy_out(encode_state(h->data), out, cap);
}
int lumen_dirdata_decode(lumen_dirdata* h, const char* data) {
    if (h == nullptr || data == nullptr) return 0;
    DirectorData candidate;
    std::string error;
    if (!decode_state(data, candidate, error)) return h->fail(error);
    h->data = std::move(candidate);
    return h->committed();
}
const char* lumen_dirdata_last_error(const lumen_dirdata* h) {
    return h == nullptr ? "null handle" : h->last_error.c_str();
}

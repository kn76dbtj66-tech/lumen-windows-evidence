#include "lumen/auddata/auddata_c.h"
#include "lumen/auddata/auddata.hpp"

#include <algorithm>
#include <map>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace lumen::auddata;

int lumen_auddata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    Library library; std::string error;
    AudioDeviceProfile profile; profile.id="main-in"; profile.name="Main Input";
    profile.device_id="demo-device"; profile.sample_rate_hz=48000; profile.channels=2;
    library.add_profile(profile, &error);
    library.add_preset({"live48","Live 48k",profile}, &error);
    library.add_capture({"cap1","Soundcheck","main-in",60000,"demo",{"live"}}, &error);
    auto encoded = library.export_text();
    auto restored = Library::import_text(encoded, &error);
    bool codec = restored && restored->export_text() == encoded;
    out[0]=static_cast<double>(library.profiles().all().size());
    out[1]=static_cast<double>(library.presets().size());
    out[2]=static_cast<double>(library.captures().size());
    out[3]=static_cast<double>(profile.sample_rate_hz);
    out[4]=static_cast<double>(profile.channels);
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

int copy_out(const std::string& text, char* out, int cap) {
    if (out == nullptr || cap <= 0
        || static_cast<int>(text.size()) + 1 > cap)
        return 0;
    std::copy(text.begin(), text.end(), out);
    out[text.size()] = '\0';
    return 1;
}

const char* format_name(SampleFormat format) {
    switch (format) {
    case SampleFormat::pcm_s16: return "s16";
    case SampleFormat::pcm_s24: return "s24";
    case SampleFormat::pcm_s32: return "s32";
    case SampleFormat::float_32: return "f32";
    }
    return "s16";
}
int format_idx(SampleFormat format) {
    switch (format) {
    case SampleFormat::pcm_s16: return 0;
    case SampleFormat::pcm_s24: return 1;
    case SampleFormat::pcm_s32: return 2;
    case SampleFormat::float_32: return 3;
    }
    return 0;
}

std::string profile_json(const AudioDeviceProfile& p) {
    return "{\"id\":" + jq(p.id) + ",\"name\":" + jq(p.name)
         + ",\"deviceId\":" + jq(p.device_id)
         + ",\"sampleRateHz\":" + std::to_string(p.sample_rate_hz)
         + ",\"channels\":" + std::to_string(p.channels)
         + ",\"bufferFrames\":" + std::to_string(p.buffer_frames)
         + ",\"format\":" + jq(format_name(p.sample_format))
         + ",\"formatIdx\":" + std::to_string(format_idx(p.sample_format))
         + ",\"tagsText\":" + jq(join(p.tags, ","))
         + ",\"note\":" + jq(p.note)
         + ",\"locked\":" + (p.locked ? "true" : "false")
         + ",\"favorite\":" + (p.favorite ? "true" : "false")
         + "}";
}

} // namespace

struct SavedProfileSearch {
    ProfileFilter filter;
    ProfileSort sort_by{ProfileSort::registry};
    bool descending{};
};
struct lumen_auddata {
    Library library;
    CaptureQuery query;
    ProfileFilter profile_filter;
    ProfileSort profile_sort{ProfileSort::registry};
    bool profile_descending{};
    BatchResult batch;
    ImportResult import_result;
    std::string report_text;
    ProfileProposal proposal;
    std::string preview_text;
    TeachFeedback teach;
    std::map<std::string, SavedProfileSearch> saved_searches;
    std::string last_error;

    lumen_auddata() {
        // Seed demo, labelled: registry data only, no device opened.
        std::string error;
        library.add_profile({"main-in", "Main Input (demo)",
                             "demo:main-in", 48000, 2, 512,
                             SampleFormat::pcm_s24}, &error);
        library.add_profile({"booth-in", "Booth Input (demo)",
                             "demo:booth-in", 44100, 2, 256,
                             SampleFormat::pcm_s16}, &error);
        library.add_preset({"live48", "Live 48k (demo)",
                            {"tpl-live48", "Template Live 48k",
                             "demo:template", 48000, 2, 512,
                             SampleFormat::pcm_s24}}, &error);
        library.add_preset({"podcast44", "Podcast 44.1k (demo)",
                            {"tpl-podcast", "Template Podcast",
                             "demo:template", 44100, 1, 256,
                             SampleFormat::pcm_s16}}, &error);
        library.add_capture({"cap-soundcheck", "Soundcheck (demo)",
                             "main-in", 60000, "seed demo, nessun audio",
                             {"live", "soundcheck"}}, &error);
        library.add_capture({"cap-roomtone", "Room tone (demo)",
                             "booth-in", 30000, "seed demo, nessun audio",
                             {"room", "studio"}}, &error);
        library.add_capture({"cap-rehearsal", "Prova generale (demo)",
                             "main-in", 180000, "seed demo, nessun audio",
                             {"live", "rehearsal"}}, &error);
        query.sort_by = CaptureSort::title;
        // Depth seed meta (labelled demo, registry data only).
        library.set_tags("main-in", {"live", "main"}, &error);
        library.set_note("main-in", "seed demo, nessun device", &error);
        library.set_favorite("main-in", true, &error);
        library.set_tags("booth-in", {"room", "studio"}, &error);
        library.set_preset_favorite("live48", true, &error);
        library.set_preset_note("live48", "template demo", &error);
        library.set_capture_favorite("cap-soundcheck", true, &error);
    }

    int fail(const std::string& message) {
        last_error = message;
        return 0;
    }
    int ok() {
        last_error.clear();
        return 1;
    }
    // Run a core Library mutation; core refusal keeps state untouched
    // (Library validates before mutating, import decodes first).
    template <typename Fn>
    int run(Fn&& fn) {
        std::string error;
        if (!fn(&error))
            return fail(error.empty() ? "core refused the edit" : error);
        return ok();
    }
};

namespace {

bool make_profile(const char* id, const char* name, const char* device_id,
                  int sample_rate_hz, int channels, int buffer_frames,
                  int format_idx_in, AudioDeviceProfile* out,
                  std::string* error) {
    if (sample_rate_hz < 0 || channels < 0 || channels > 65535
        || buffer_frames < 0) {
        *error = "profile numeric fields out of range";
        return false;
    }
    if (format_idx_in < 0 || format_idx_in > 3) {
        *error = "format_idx out of range";
        return false;
    }
    out->id = trim(str(id));
    out->name = str(name);
    out->device_id = trim(str(device_id));
    out->sample_rate_hz = static_cast<std::uint32_t>(sample_rate_hz);
    out->channels = static_cast<std::uint16_t>(channels);
    out->buffer_frames = static_cast<std::uint32_t>(buffer_frames);
    out->sample_format = static_cast<SampleFormat>(format_idx_in);
    return true;
}

} // namespace

lumen_auddata* lumen_auddata_create(void) { return new lumen_auddata(); }
void lumen_auddata_destroy(lumen_auddata* handle) { delete handle; }

int lumen_auddata_set_profile(lumen_auddata* h, const char* id,
                              const char* name, const char* device_id,
                              int sample_rate_hz, int channels,
                              int buffer_frames, int format_idx_in) {
    if (h == nullptr) return 0;
    AudioDeviceProfile profile;
    std::string error;
    if (!make_profile(id, name, device_id, sample_rate_hz, channels,
                      buffer_frames, format_idx_in, &profile, &error))
        return h->fail(error);
    const auto* existing = h->library.profiles().find(profile.id);
    const bool exists = existing != nullptr;
    if (exists) {
        profile.tags = existing->tags;
        profile.note = existing->note;
        profile.locked = existing->locked;
        profile.favorite = existing->favorite;
    }
    return h->run([&](std::string* e) {
        return exists ? h->library.update_profile(profile, e)
                      : h->library.add_profile(profile, e);
    });
}
int lumen_auddata_remove_profile(lumen_auddata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string key = trim(str(id));
    return h->run([&](std::string* e) {
        return h->library.remove_profile(key, e);
    });
}
int lumen_auddata_set_preset(lumen_auddata* h, const char* id,
                             const char* name, const char* template_id,
                             const char* template_name,
                             const char* template_device_id,
                             int sample_rate_hz, int channels,
                             int buffer_frames, int format_idx_in) {
    if (h == nullptr) return 0;
    ProfilePreset preset;
    preset.id = trim(str(id));
    preset.name = str(name);
    std::string error;
    if (!make_profile(template_id, template_name, template_device_id,
                      sample_rate_hz, channels, buffer_frames,
                      format_idx_in, &preset.profile, &error))
        return h->fail(error);
    const auto* existing = h->library.find_preset(preset.id);
    const bool exists = existing != nullptr;
    if (exists) {
        preset.locked = existing->locked;
        preset.favorite = existing->favorite;
        preset.note = existing->note;
        preset.profile.tags = existing->profile.tags;
        preset.profile.note = existing->profile.note;
        preset.profile.locked = existing->profile.locked;
        preset.profile.favorite = existing->profile.favorite;
    }
    return h->run([&](std::string* e) {
        return exists ? h->library.update_preset(preset, e)
                      : h->library.add_preset(preset, e);
    });
}
int lumen_auddata_remove_preset(lumen_auddata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string key = trim(str(id));
    return h->run([&](std::string* e) {
        return h->library.remove_preset(key, e);
    });
}
int lumen_auddata_apply_preset(lumen_auddata* h, const char* preset_id,
                               const char* profile_id,
                               const char* profile_name,
                               const char* device_id) {
    if (h == nullptr) return 0;
    return h->run([&](std::string* e) {
        return h->library.apply_preset(trim(str(preset_id)),
                                       trim(str(profile_id)),
                                       str(profile_name),
                                       trim(str(device_id)), e);
    });
}
int lumen_auddata_set_capture(lumen_auddata* h, const char* id,
                              const char* title, const char* profile_id,
                              long long duration_ms, const char* notes,
                              const char* tags_csv) {
    if (h == nullptr) return 0;
    if (duration_ms < 0) return h->fail("duration_ms must be >= 0");
    CaptureEntry capture;
    capture.id = trim(str(id));
    capture.title = str(title);
    capture.profile_id = trim(str(profile_id));
    capture.duration_ms = static_cast<std::uint64_t>(duration_ms);
    capture.notes = str(notes);
    capture.tags = split_csv(tags_csv);
    const auto* existing = h->library.find_capture(capture.id);
    const bool exists = existing != nullptr;
    if (exists) {
        capture.locked = existing->locked;
        capture.favorite = existing->favorite;
    }
    return h->run([&](std::string* e) {
        return exists ? h->library.update_capture(capture, e)
                      : h->library.add_capture(capture, e);
    });
}
int lumen_auddata_remove_capture(lumen_auddata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string key = trim(str(id));
    return h->run([&](std::string* e) {
        return h->library.remove_capture(key, e);
    });
}
int lumen_auddata_import_library(lumen_auddata* h, const char* encoded) {
    if (h == nullptr || encoded == nullptr) return 0;
    return h->run([&](std::string* e) {
        return h->library.import_catalog(encoded, e);
    });
}
int lumen_auddata_search(lumen_auddata* h, const char* text,
                         const char* profile_id, long long min_ms,
                         long long max_ms, const char* tags_csv,
                         int sort_idx, int descending) {
    if (h == nullptr) return 0;
    if (sort_idx < 0 || sort_idx > 5) return h->fail("sort_idx out of range");
    if (min_ms < -1 || max_ms < -1)
        return h->fail("duration bounds must be -1 or >= 0");
    CaptureQuery query;
    query.text = str(text);
    const std::string profile = trim(str(profile_id));
    if (!profile.empty()) query.profile_id = profile;
    if (min_ms >= 0) query.min_duration_ms = static_cast<std::uint64_t>(min_ms);
    if (max_ms >= 0) query.max_duration_ms = static_cast<std::uint64_t>(max_ms);
    query.required_tags = split_csv(tags_csv);
    query.sort_by = static_cast<CaptureSort>(sort_idx);
    query.descending = descending != 0;
    h->query = std::move(query);
    return h->ok();
}

int lumen_auddata_state_json(const lumen_auddata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    const std::string exported = h->library.export_catalog();
    std::string error;
    Library restored;
    const bool codec_ok = restored.import_catalog(exported, &error) &&
                          restored.export_catalog() == exported;
    const auto profiles = h->library.search_profiles(
        h->profile_filter, h->profile_sort, h->profile_descending);
    const auto presets = h->library.presets();
    const auto shown = h->library.search(h->query);
    const auto stats = h->library.stats();

    std::string j = "{";
    j += "\"profileCount\":" +
         std::to_string(h->library.profile_list().size());
    j += ",\"shownProfiles\":" + std::to_string(profiles.size());
    j += ",\"presetCount\":" + std::to_string(presets.size());
    j += ",\"captureCount\":" + std::to_string(h->library.captures().size());
    j += ",\"shownCaptures\":" + std::to_string(shown.size());
    j += ",\"libraryBytes\":" + std::to_string(exported.size());
    j += ",\"codecOk\":" + std::string(codec_ok ? "true" : "false");
    j += ",\"txOff\":true";
    j += ",\"noAudioDevice\":true";
    j += ",\"lockedCount\":" + std::to_string(stats.locked);
    j += ",\"favoriteCount\":" + std::to_string(stats.favorites);
    j += ",\"issueCount\":" + std::to_string(stats.issue_count);
    j += ",\"diagnostics\":" + jq(join(stats.diagnostics, "\n"));
    auto order_json = [](const std::vector<std::string>& order) {
        std::string out = "[";
        bool first_item = true;
        for (const auto& id : order) {
            if (!first_item) out += ",";
            first_item = false;
            out += jq(id);
        }
        return out + "]";
    };
    j += ",\"registryOrder\":" + order_json(h->library.registry_order());
    j += ",\"presetOrder\":" + order_json(h->library.preset_order());
    j += ",\"captureOrder\":" + order_json(h->library.capture_order());
    j += ",\"batch\":{\"changed\":" + std::to_string(h->batch.changed)
       + ",\"locked\":" + std::to_string(h->batch.locked)
       + ",\"missing\":" + std::to_string(h->batch.missing)
       + ",\"skipped\":" + std::to_string(h->batch.skipped)
       + ",\"valid\":" + (h->batch.valid ? "true" : "false") + "}";
    j += ",\"importResult\":{\"added\":" +
         std::to_string(h->import_result.added)
       + ",\"replaced\":" + std::to_string(h->import_result.replaced)
       + ",\"renamed\":" + std::to_string(h->import_result.renamed)
       + ",\"skipped\":" + std::to_string(h->import_result.skipped)
       + ",\"valid\":" + (h->import_result.valid ? "true" : "false") + "}";
    j += ",\"report\":" + jq(h->report_text);
    j += ",\"savedSearches\":[";
    {
        bool first_item = true;
        for (const auto& item : h->saved_searches) {
            if (!first_item) j += ",";
            first_item = false;
            j += jq(item.first);
        }
    }
    j += "]";
    j += ",\"teach\":{\"accepted\":" + std::to_string(h->teach.accepted)
       + ",\"rejected\":" + std::to_string(h->teach.rejected)
       + ",\"edited\":" + std::to_string(h->teach.edited) + "}";
    j += ",\"proposal\":{\"valid\":" +
         std::string(h->proposal.valid ? "true" : "false")
       + ",\"score\":" + std::to_string(h->proposal.score)
       + ",\"rationale\":" + jq(h->proposal.rationale)
       + ",\"explain\":" + jq(h->proposal.explain)
       + ",\"preview\":" + jq(h->preview_text)
       + ",\"profile\":" + profile_json(h->proposal.profile) + "}";
    j += ",\"libraryExport\":" + jq(exported);
    j += ",\"profiles\":[";
    bool first = true;
    for (const auto& p : profiles) {
        if (!first) j += ",";
        first = false;
        j += profile_json(p);
    }
    j += "],\"presets\":[";
    first = true;
    for (const auto& preset : presets) {
        if (!first) j += ",";
        first = false;
        j += "{\"id\":" + jq(preset.id) + ",\"name\":" + jq(preset.name)
           + ",\"locked\":" + (preset.locked ? "true" : "false")
           + ",\"favorite\":" + (preset.favorite ? "true" : "false")
           + ",\"note\":" + jq(preset.note)
           + ",\"profile\":" + profile_json(preset.profile) + "}";
    }
    j += "],\"captures\":[";
    first = true;
    for (const auto& c : shown) {
        if (!first) j += ",";
        first = false;
        j += "{\"id\":" + jq(c.id) + ",\"title\":" + jq(c.title)
           + ",\"profileId\":" + jq(c.profile_id)
           + ",\"durationMs\":" + std::to_string(c.duration_ms)
           + ",\"notes\":" + jq(c.notes)
           + ",\"tagsText\":" + jq(join(c.tags, ","))
           + ",\"locked\":" + (c.locked ? "true" : "false")
           + ",\"favorite\":" + (c.favorite ? "true" : "false") + "}";
    }
    j += "]}";
    return copy_out(j, out, cap);
}

int lumen_auddata_encode(const lumen_auddata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    return copy_out(h->library.export_catalog(), out, cap);
}
int lumen_auddata_decode(lumen_auddata* h, const char* data) {
    if (h == nullptr || data == nullptr) return 0;
    return lumen_auddata_import_library(h, data);
}
const char* lumen_auddata_last_error(const lumen_auddata* h) {
    return h == nullptr ? "null handle" : h->last_error.c_str();
}

// ---- Depth C ABI (S21.91) -------------------------------------------
int lumen_auddata_request_output(lumen_auddata* h, int enabled) {
    if (h == nullptr) return 0;
    if (enabled != 0)
        return h->fail("output ON refused by interlock: no audio device "
                       "opened, nothing recorded or played, TX OFF");
    return h->ok();
}
#define AUD_DEPTH_ID(fn, call) \
    int fn(lumen_auddata* h, const char* id, int value) { \
        if (h == nullptr) return 0; \
        const std::string key = trim(str(id)); \
        return h->run([&](std::string* e) { return call; }); \
    }
AUD_DEPTH_ID(lumen_auddata_set_locked,
             h->library.set_locked(key, value != 0, e))
AUD_DEPTH_ID(lumen_auddata_set_favorite,
             h->library.set_favorite(key, value != 0, e))
AUD_DEPTH_ID(lumen_auddata_set_preset_locked,
             h->library.set_preset_locked(key, value != 0, e))
AUD_DEPTH_ID(lumen_auddata_set_preset_favorite,
             h->library.set_preset_favorite(key, value != 0, e))
AUD_DEPTH_ID(lumen_auddata_set_capture_locked,
             h->library.set_capture_locked(key, value != 0, e))
AUD_DEPTH_ID(lumen_auddata_set_capture_favorite,
             h->library.set_capture_favorite(key, value != 0, e))
#undef AUD_DEPTH_ID
#define AUD_DEPTH_NOTE(fn, call) \
    int fn(lumen_auddata* h, const char* id, const char* note) { \
        if (h == nullptr) return 0; \
        const std::string key = trim(str(id)); \
        const std::string text = str(note); \
        return h->run([&](std::string* e) { return call; }); \
    }
AUD_DEPTH_NOTE(lumen_auddata_set_note, h->library.set_note(key, text, e))
AUD_DEPTH_NOTE(lumen_auddata_set_preset_note,
               h->library.set_preset_note(key, text, e))
#undef AUD_DEPTH_NOTE
int lumen_auddata_set_tags(lumen_auddata* h, const char* id,
                           const char* tags_csv) {
    if (h == nullptr) return 0;
    const std::string key = trim(str(id));
    auto tags = split_csv(tags_csv);
    return h->run([&](std::string* e) {
        return h->library.set_tags(key, tags, e);
    });
}
#define AUD_DEPTH_MOVE(fn, call) \
    int fn(lumen_auddata* h, const char* id, int new_index) { \
        if (h == nullptr) return 0; \
        if (new_index < 0) return h->fail("registry index out of range"); \
        const std::string key = trim(str(id)); \
        return h->run([&](std::string* e) { return call; }); \
    }
AUD_DEPTH_MOVE(lumen_auddata_move_profile,
    h->library.move_profile(key, static_cast<std::size_t>(new_index), e))
AUD_DEPTH_MOVE(lumen_auddata_move_preset,
    h->library.move_preset(key, static_cast<std::size_t>(new_index), e))
AUD_DEPTH_MOVE(lumen_auddata_move_capture,
    h->library.move_capture(key, static_cast<std::size_t>(new_index), e))
#undef AUD_DEPTH_MOVE
#define AUD_DEPTH_PAIR(fn, call) \
    int fn(lumen_auddata* h, const char* id, const char* other) { \
        if (h == nullptr) return 0; \
        const std::string key = trim(str(id)); \
        const std::string second = trim(str(other)); \
        return h->run([&](std::string* e) { return call; }); \
    }
AUD_DEPTH_PAIR(lumen_auddata_rename_profile,
               h->library.rename_profile(key, second, e))
AUD_DEPTH_PAIR(lumen_auddata_duplicate_profile,
               h->library.duplicate_profile(key, second, e))
AUD_DEPTH_PAIR(lumen_auddata_duplicate_preset,
               h->library.duplicate_preset(key, second, e))
AUD_DEPTH_PAIR(lumen_auddata_rename_capture,
               h->library.rename_capture(key, second, e))
AUD_DEPTH_PAIR(lumen_auddata_duplicate_capture,
               h->library.duplicate_capture(key, second, e))
#undef AUD_DEPTH_PAIR
int lumen_auddata_rename_preset(lumen_auddata* h, const char* id,
                                const char* new_name) {
    if (h == nullptr) return 0;
    const std::string key = trim(str(id));
    const std::string name = str(new_name);
    return h->run([&](std::string* e) {
        return h->library.rename_preset(key, name, e);
    });
}
int lumen_auddata_add_preset_from_profile(lumen_auddata* h,
                                          const char* preset_id,
                                          const char* name,
                                          const char* profile_id) {
    if (h == nullptr) return 0;
    return h->run([&](std::string* e) {
        return h->library.add_preset_from_profile(
            trim(str(preset_id)), str(name), trim(str(profile_id)), e);
    });
}
int lumen_auddata_batch(lumen_auddata* h, const char* op,
                        const char* ids_csv, const char* value_text,
                        int value_int) {
    if (h == nullptr) return 0;
    std::string error;
    h->batch = h->library.batch_profiles(
        split_csv(ids_csv), trim(str(op)), str(value_text), value_int,
        &error);
    if (!h->batch.valid)
        return h->fail(error.empty() ? "batch refused" : error);
    return h->ok();
}
int lumen_auddata_report(lumen_auddata* h, int format_idx) {
    if (h == nullptr) return 0;
    std::string error;
    auto report = h->library.report(format_idx, &error);
    if (!report) return h->fail(error);
    h->report_text = std::move(*report);
    return h->ok();
}
int lumen_auddata_import_policy(lumen_auddata* h, const char* data,
                                int policy_idx) {
    if (h == nullptr || data == nullptr) return 0;
    if (policy_idx < 0 || policy_idx > 3)
        return h->fail("import policy out of range");
    return h->run([&](std::string* e) {
        return h->library.import_policy(
            data, static_cast<ImportPolicy>(policy_idx),
            &h->import_result, e);
    });
}
int lumen_auddata_search_profiles(lumen_auddata* h, const char* text,
                                  const char* tag, int min_rate,
                                  int max_rate, int min_channels,
                                  int sort_idx, int descending,
                                  const char* tags_any_csv,
                                  int favorites_only, int locked_only) {
    if (h == nullptr) return 0;
    if (sort_idx < 0 || sort_idx > 6)
        return h->fail("profile sort_idx out of range");
    if (min_rate < -1 || max_rate < -1 || min_channels < -1 ||
        min_channels > 65535)
        return h->fail("profile filter bounds out of range");
    ProfileFilter filter;
    filter.text = str(text);
    const std::string exact_tag = trim(str(tag));
    if (!exact_tag.empty()) filter.tag = exact_tag;
    if (min_rate >= 0)
        filter.min_rate_hz = static_cast<std::uint32_t>(min_rate);
    if (max_rate >= 0)
        filter.max_rate_hz = static_cast<std::uint32_t>(max_rate);
    if (min_channels >= 0)
        filter.min_channels = static_cast<std::uint16_t>(min_channels);
    filter.tags_any = split_csv(tags_any_csv);
    filter.favorites_only = favorites_only != 0;
    filter.locked_only = locked_only != 0;
    h->profile_filter = std::move(filter);
    h->profile_sort = static_cast<ProfileSort>(sort_idx);
    h->profile_descending = descending != 0;
    return h->ok();
}
int lumen_auddata_search_capture_filters(
        lumen_auddata* h, const char* text, const char* profile_id,
        long long min_ms, long long max_ms, const char* tags_csv,
        int sort_idx, int descending, const char* tags_any_csv,
        int favorites_only, int locked_only) {
    if (!lumen_auddata_search(h, text, profile_id, min_ms, max_ms,
                              tags_csv, sort_idx, descending))
        return 0;
    h->query.tags_any = split_csv(tags_any_csv);
    h->query.favorites_only = favorites_only != 0;
    h->query.locked_only = locked_only != 0;
    return h->ok();
}
int lumen_auddata_save_search(lumen_auddata* h, const char* name) {
    if (h == nullptr) return 0;
    const std::string key = trim(str(name));
    if (key.empty()) return h->fail("saved search name must not be empty");
    h->saved_searches[key] = {h->profile_filter, h->profile_sort,
                              h->profile_descending};
    return h->ok();
}
int lumen_auddata_apply_saved_search(lumen_auddata* h, const char* name) {
    if (h == nullptr) return 0;
    const auto found = h->saved_searches.find(trim(str(name)));
    if (found == h->saved_searches.end())
        return h->fail("saved search not found");
    h->profile_filter = found->second.filter;
    h->profile_sort = found->second.sort_by;
    h->profile_descending = found->second.descending;
    return h->ok();
}
int lumen_auddata_delete_saved_search(lumen_auddata* h, const char* name) {
    if (h == nullptr) return 0;
    if (h->saved_searches.erase(trim(str(name))) == 0)
        return h->fail("saved search not found");
    return h->ok();
}
int lumen_auddata_propose(lumen_auddata* h, const char* purpose,
                          const char* tags_csv, int favorite) {
    if (h == nullptr) return 0;
    ProfileRequest request;
    request.purpose = trim(str(purpose));
    request.tags = split_csv(tags_csv);
    request.favorite = favorite != 0;
    h->proposal = propose_profile(h->library, request, h->teach);
    h->preview_text = preview_profile(h->library, h->proposal.profile);
    if (!h->proposal.valid) return h->fail("AI proposal invalid");
    return h->ok();
}
int lumen_auddata_preview_proposal(lumen_auddata* h,
                                   const char* profile_id) {
    if (h == nullptr) return 0;
    if (!h->proposal.valid) return h->fail("no AI proposal to preview");
    const std::string wanted = trim(str(profile_id));
    if (!wanted.empty() && wanted != h->proposal.profile.id)
        return h->fail("proposal id mismatch: " + h->proposal.profile.id);
    h->preview_text = preview_profile(h->library, h->proposal.profile);
    return h->ok();
}
int lumen_auddata_apply_proposal(lumen_auddata* h,
                                 const char* profile_id) {
    if (h == nullptr) return 0;
    if (!h->proposal.valid) return h->fail("no AI proposal to apply");
    const std::string wanted = trim(str(profile_id));
    if (!wanted.empty() && wanted != h->proposal.profile.id)
        return h->fail("proposal id mismatch: " + h->proposal.profile.id);
    h->preview_text = preview_profile(h->library, h->proposal.profile);
    if (h->preview_text.rfind("ok:", 0) != 0)
        return h->fail(h->preview_text);
    // Validated undoable intent at the bridge; registry data only.
    return h->run([&](std::string* e) {
        return h->library.add_profile(h->proposal.profile, e);
    });
}
int lumen_auddata_teach(lumen_auddata* h, int mode) {
    if (h == nullptr) return 0;
    if (mode < 0 || mode > 2) return h->fail("teach mode out of range");
    if (mode == 0) {
        ++h->teach.accepted;
    } else if (mode == 1) {
        ++h->teach.rejected;
        if (h->proposal.valid) {
            const std::string signature =
                profile_signature(h->proposal.profile);
            if (std::find(h->teach.rejected_signatures.begin(),
                          h->teach.rejected_signatures.end(), signature) ==
                h->teach.rejected_signatures.end())
                h->teach.rejected_signatures.push_back(signature);
        }
    } else {
        ++h->teach.edited;
    }
    return h->ok();
}
int lumen_auddata_export_data(const lumen_auddata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    return copy_out(h->library.export_catalog(), out, cap);
}

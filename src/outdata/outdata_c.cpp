#include "lumen/outdata/outdata_c.h"
#include "lumen/outdata/outdata.hpp"

#include <algorithm>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace lumen::outdata;

int lumen_outdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    Document document; std::string error;
    register_universe(document, {1, "Studio"}, &error);
    register_universe(document, {2, "Warehouse"}, &error);
    Profile alpha{"p-alpha","Alpha Fixture",1,ByteOrder::BigEndian,{{"coarse",1,2},{"strobe",3,1}},{},false,false,""};
    document.profiles={alpha};
    document.presets.push_back({"pr-basic","Basic","p-alpha",ChannelValues{{"coarse",0x1234},{"strobe",0}}});
    document.templates.push_back({"t-basic","Basic Layout",ByteOrder::BigEndian,{{"coarse",1,2},{"strobe",3,1}}});
    std::string encoded; export_document(document, encoded, &error);
    Document imported;
    bool codec = import_document(encoded, imported, &error) && !imported.output_enabled;
    out[0]=static_cast<double>(document.universes.size());
    out[1]=static_cast<double>(document.profiles.size());
    out[2]=static_cast<double>(document.presets.size());
    out[3]=static_cast<double>(document.templates.size());
    out[4]=document.output_enabled?1.0:0.0;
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

std::vector<std::string> split(const std::string& all, char sep) {
    std::vector<std::string> parts;
    std::string cur;
    for (std::size_t i = 0; i <= all.size(); ++i) {
        if (i == all.size() || all[i] == sep) {
            std::string part = trim(cur);
            if (!part.empty()) parts.push_back(part);
            cur.clear();
        } else {
            cur.push_back(all[i]);
        }
    }
    return parts;
}

// Strict non-negative integer; false on junk (C-layer parse
// refusal, named in last_error; semantic ranges stay core).
bool parse_uint(const std::string& text, long& value) {
    const std::string t = trim(text);
    if (t.empty() || t.size() > 6) return false;
    long v = 0;
    for (char ch : t) {
        if (ch < '0' || ch > '9') return false;
        v = v * 10 + (ch - '0');
    }
    value = v;
    return true;
}

// "name@slot:width;..." Malformed rows keep sentinel values
// (slot 0 / width 0 / empty name) so core validate() refuses
// them instead of the C layer silently dropping user input.
std::vector<Channel> parse_channels(const char* text) {
    std::vector<Channel> channels;
    for (const std::string& row : split(str(text), ';')) {
        Channel channel;
        const auto at = row.find('@');
        const auto colon = row.rfind(':');
        long slot = 0;
        long width = 0;
        if (at == std::string::npos || colon == std::string::npos
            || colon < at
            || !parse_uint(row.substr(at + 1, colon - at - 1), slot)
            || !parse_uint(row.substr(colon + 1), width)
            || slot > 65535 || width > 255) {
            channel.name = trim(row.substr(0, at));
            channel.slot = 0;
            channel.width = 0;
        } else {
            channel.name = trim(row.substr(0, at));
            channel.slot = static_cast<std::uint16_t>(slot);
            channel.width = static_cast<std::uint8_t>(width);
        }
        channels.push_back(std::move(channel));
    }
    return channels;
}
std::string channels_text(const std::vector<Channel>& channels) {
    std::string out;
    for (const Channel& c : channels) {
        if (!out.empty()) out += ";";
        out += c.name + "@" + std::to_string(c.slot) + ":"
            + std::to_string(static_cast<int>(c.width));
    }
    return out;
}

// "name=value;..." A row without '=', a junk value or a
// value above 65535 sets invalid (C-layer parse refusal,
// never silently truncated); per-channel maxima and
// unknown channels stay core validate()/encode refusals.
ChannelValues parse_values(const char* text, bool& invalid) {
    ChannelValues values;
    invalid = false;
    for (const std::string& row : split(str(text), ';')) {
        const auto eq = row.find('=');
        long value = 0;
        if (eq == std::string::npos
            || !parse_uint(row.substr(eq + 1), value)
            || value > 65535) {
            invalid = true;
            continue;
        }
        if (!values.emplace(trim(row.substr(0, eq)),
                            static_cast<std::uint16_t>(value))
                 .second)
            invalid = true; // duplicate channel
    }
    return values;
}
std::string values_text(const ChannelValues& values) {
    std::string out;
    for (const auto& [name, value] : values) {
        if (!out.empty()) out += ";";
        out += name + "=" + std::to_string(value);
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

const char* order_text(ByteOrder order) {
    return order == ByteOrder::LittleEndian ? "LE" : "BE";
}

} // namespace

struct lumen_outdata {
    Document document;
    ProfileQuery query;
    std::string last_error;
    // Computed slot preview (core encode/decode), never sent.
    bool preview_valid = false;
    std::string preview_profile;
    ChannelValues preview_values;
    EncodedProfile preview_slots{};
    bool preview_decoded_ok = false;
    BatchResult batch; bool batch_valid = false;
    ImportResult import_result; bool import_valid = false;
    std::string report_text;
    ProfileProposal proposal;
    TeachFeedback teach;
    std::string preview_text;
    std::map<std::string, ProfileQuery, std::less<>> saved_searches;

    lumen_outdata() {
        // Seed demo, labelled. Output locked OFF, TX OFF:
        // profiles/presets are document data, nothing is
        // transmitted and no adapter is opened.
        std::string error;
        register_universe(document, {1, "Studio (demo)"}, &error);
        register_universe(document, {2, "Warehouse (demo)"}, &error);
        document.profiles = {
            {"p-alpha", "Alpha Fixture (demo)", 1,
             ByteOrder::BigEndian,
             {{"coarse", 1, 2}, {"strobe", 3, 1}}, {}, false, false, ""},
            {"p-beta", "Beta Fixture (demo)", 2,
             ByteOrder::LittleEndian,
             {{"pan", 1, 2}, {"tilt", 3, 2}, {"dimmer", 5, 1}},
             {}, false, false, ""}};
        document.presets = {
            {"pr-basic", "Basic (demo)", "p-alpha",
             ChannelValues{{"coarse", 0x1234}, {"strobe", 0}}},
            {"pr-home", "Home (demo)", "p-beta",
             ChannelValues{{"pan", 32768}, {"tilt", 32768},
                           {"dimmer", 255}}}};
        document.templates = {
            {"t-basic", "Basic Layout (demo)", ByteOrder::BigEndian,
             {{"coarse", 1, 2}, {"strobe", 3, 1}}},
            {"t-pt", "Pan/Tilt (demo)", ByteOrder::LittleEndian,
             {{"pan", 1, 2}, {"tilt", 3, 2}, {"dimmer", 5, 1}}}};
        document.profiles[0].tags = {"moving", "show"};
        document.profiles[0].favorite = true;
        document.profiles[0].note = "Seed demo (data only)";
        document.profiles[1].tags = {"moving"};
        document.profile_order = {"p-alpha", "p-beta"};
        document.output_enabled = false;
        query.sort_by = SortField::Universe;
        preview("p-alpha",
                ChannelValues{{"coarse", 0x1234}, {"strobe", 200}});
    }

    int fail(const std::string& message) {
        last_error = message;
        return 0;
    }
    int ok() {
        last_error.clear();
        return 1;
    }
    // Candidate-document mutation: core validate() decides,
    // failed edits leave the working document untouched and
    // the preview is dropped (it described the old state).
    int commit(Document candidate, std::string& error) {
        candidate.output_enabled = false; // interlock, always
        // Registry order stays a permutation: drop removed ids,
        // append new profiles in document order.
        std::vector<std::string> order;
        for (const std::string& id : candidate.profile_order)
            if (std::any_of(candidate.profiles.begin(),
                            candidate.profiles.end(),
                            [&](const Profile& p) { return p.id == id; }) &&
                std::find(order.begin(), order.end(), id) == order.end())
                order.push_back(id);
        for (const Profile& p : candidate.profiles)
            if (std::find(order.begin(), order.end(), p.id) == order.end())
                order.push_back(p.id);
        candidate.profile_order = std::move(order);
        if (!validate(candidate, &error))
            return fail(error.empty() ? "core refused the edit"
                                      : error);
        document = std::move(candidate);
        preview_valid = false;
        return ok();
    }
    const Profile* find_profile(const std::string& id) const {
        for (const Profile& p : document.profiles)
            if (p.id == id) return &p;
        return nullptr;
    }
    int preview(const std::string& profile_id,
                const ChannelValues& values) {
        const Profile* profile = find_profile(profile_id);
        if (profile == nullptr) return fail("profile not found");
        EncodedProfile encoded;
        std::string error;
        if (!encode_profile(*profile, values, encoded, &error))
            return fail(error.empty() ? "core refused the preview"
                                      : error);
        ChannelValues decoded;
        preview_decoded_ok =
            decode_profile(*profile, encoded, decoded, &error)
            && decoded == values;
        preview_profile = profile_id;
        preview_values = values;
        preview_slots = encoded;
        preview_valid = true;
        return ok();
    }
};

lumen_outdata* lumen_outdata_create(void) { return new lumen_outdata(); }
void lumen_outdata_destroy(lumen_outdata* handle) { delete handle; }

int lumen_outdata_register_universe(lumen_outdata* h, int id,
                                    const char* name) {
    if (h == nullptr) return 0;
    if (id < 0 || id > 65535)
        return h->fail("universe id out of range 0..65535");
    Document candidate = h->document;
    std::string error;
    if (!register_universe(
            candidate,
            {static_cast<std::uint16_t>(id), str(name)}, &error))
        return h->fail(error.empty() ? "core refused the universe"
                                     : error);
    return h->commit(std::move(candidate), error);
}
int lumen_outdata_unregister_universe(lumen_outdata* h, int id) {
    if (h == nullptr) return 0;
    if (id < 0 || id > 65535)
        return h->fail("universe id out of range 0..65535");
    Document candidate = h->document;
    std::string error;
    if (!unregister_universe(
            candidate, static_cast<std::uint16_t>(id), &error))
        return h->fail(error.empty() ? "core refused the removal"
                                     : error);
    return h->commit(std::move(candidate), error);
}
int lumen_outdata_set_profile(lumen_outdata* h, const char* id,
                              const char* name, int universe,
                              int byte_order, const char* channels) {
    if (h == nullptr) return 0;
    if (universe < 0 || universe > 65535)
        return h->fail("universe out of range 0..65535");
    if (byte_order < 0 || byte_order > 1)
        return h->fail("byte_order out of range 0..1");
    Profile profile;
    profile.id = trim(str(id));
    profile.name = str(name);
    profile.universe_id = static_cast<std::uint16_t>(universe);
    profile.byte_order = byte_order == 1 ? ByteOrder::LittleEndian
                                         : ByteOrder::BigEndian;
    profile.channels = parse_channels(channels);
    Document candidate = h->document;
    const auto it = std::find_if(
        candidate.profiles.begin(), candidate.profiles.end(),
        [&](const Profile& p) { return p.id == profile.id; });
    if (it == candidate.profiles.end()) {
        candidate.profiles.push_back(std::move(profile));
    } else {
        if (it->locked) return h->fail("profile is locked");
        profile.tags = it->tags; profile.favorite = it->favorite;
        profile.note = it->note; profile.locked = it->locked;
        *it = std::move(profile);
    }
    std::string error;
    return h->commit(std::move(candidate), error);
}
int lumen_outdata_remove_profile(lumen_outdata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string pid = trim(str(id));
    if (h->find_profile(pid) == nullptr)
        return h->fail("profile not found");
    if (h->find_profile(pid)->locked)
        return h->fail("profile is locked");
    std::string referents;
    for (const Preset& preset : h->document.presets) {
        if (preset.profile_id == pid) {
            if (!referents.empty()) referents += ", ";
            referents += preset.id;
        }
    }
    if (!referents.empty())
        return h->fail("profile referenced by preset(s): "
                       + referents);
    Document candidate = h->document;
    candidate.profiles.erase(
        std::remove_if(candidate.profiles.begin(),
                       candidate.profiles.end(),
                       [&](const Profile& p) { return p.id == pid; }),
        candidate.profiles.end());
    std::string error;
    return h->commit(std::move(candidate), error);
}
int lumen_outdata_set_preset(lumen_outdata* h, const char* id,
                             const char* name, const char* profile_id,
                             const char* values) {
    if (h == nullptr) return 0;
    bool invalid = false;
    Preset preset;
    preset.id = trim(str(id));
    preset.name = str(name);
    preset.profile_id = trim(str(profile_id));
    preset.values = parse_values(values, invalid);
    if (invalid)
        return h->fail("invalid or duplicate channel value in preset");
    Document candidate = h->document;
    const auto it = std::find_if(
        candidate.presets.begin(), candidate.presets.end(),
        [&](const Preset& p) { return p.id == preset.id; });
    if (it == candidate.presets.end())
        candidate.presets.push_back(std::move(preset));
    else
        *it = std::move(preset);
    std::string error;
    return h->commit(std::move(candidate), error);
}
int lumen_outdata_remove_preset(lumen_outdata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string pid = trim(str(id));
    Document candidate = h->document;
    const auto before = candidate.presets.size();
    candidate.presets.erase(
        std::remove_if(candidate.presets.begin(),
                       candidate.presets.end(),
                       [&](const Preset& p) { return p.id == pid; }),
        candidate.presets.end());
    if (candidate.presets.size() == before)
        return h->fail("preset not found");
    std::string error;
    return h->commit(std::move(candidate), error);
}
int lumen_outdata_set_template(lumen_outdata* h, const char* id,
                               const char* name, int byte_order,
                               const char* channels) {
    if (h == nullptr) return 0;
    if (byte_order < 0 || byte_order > 1)
        return h->fail("byte_order out of range 0..1");
    Template value;
    value.id = trim(str(id));
    value.name = str(name);
    value.byte_order = byte_order == 1 ? ByteOrder::LittleEndian
                                       : ByteOrder::BigEndian;
    value.channels = parse_channels(channels);
    Document candidate = h->document;
    const auto it = std::find_if(
        candidate.templates.begin(), candidate.templates.end(),
        [&](const Template& t) { return t.id == value.id; });
    if (it == candidate.templates.end())
        candidate.templates.push_back(std::move(value));
    else
        *it = std::move(value);
    std::string error;
    return h->commit(std::move(candidate), error);
}
int lumen_outdata_remove_template(lumen_outdata* h, const char* id) {
    if (h == nullptr) return 0;
    const std::string tid = trim(str(id));
    Document candidate = h->document;
    const auto before = candidate.templates.size();
    candidate.templates.erase(
        std::remove_if(candidate.templates.begin(),
                       candidate.templates.end(),
                       [&](const Template& t) { return t.id == tid; }),
        candidate.templates.end());
    if (candidate.templates.size() == before)
        return h->fail("template not found");
    std::string error;
    return h->commit(std::move(candidate), error);
}
int lumen_outdata_apply_template(lumen_outdata* h,
                                 const char* profile_id,
                                 const char* template_id) {
    if (h == nullptr) return 0;
    const std::string pid = trim(str(profile_id));
    const std::string tid = trim(str(template_id));
    const Template* value = nullptr;
    for (const Template& t : h->document.templates)
        if (t.id == tid) value = &t;
    if (value == nullptr) return h->fail("template not found");
    Document candidate = h->document;
    Profile* target = nullptr;
    for (Profile& p : candidate.profiles)
        if (p.id == pid) target = &p;
    if (target == nullptr) return h->fail("profile not found");
    if (target->locked) return h->fail("profile is locked");
    std::string error;
    // Core apply keeps id/name/universe, takes byte order and
    // channels; commit() then revalidates the whole document,
    // so presets broken by the new layout refuse atomically.
    if (!apply_template(*target, *value, &error))
        return h->fail(error.empty() ? "core refused the template"
                                     : error);
    return h->commit(std::move(candidate), error);
}
int lumen_outdata_preview_values(lumen_outdata* h,
                                 const char* profile_id,
                                 const char* values) {
    if (h == nullptr) return 0;
    bool invalid = false;
    ChannelValues parsed = parse_values(values, invalid);
    if (invalid)
        return h->fail("invalid or duplicate channel value in preview");
    return h->preview(trim(str(profile_id)), parsed);
}
int lumen_outdata_preview_preset(lumen_outdata* h, const char* preset_id) {
    if (h == nullptr) return 0;
    const std::string pid = trim(str(preset_id));
    for (const Preset& preset : h->document.presets)
        if (preset.id == pid)
            return h->preview(preset.profile_id, preset.values);
    return h->fail("preset not found");
}
int lumen_outdata_request_output(lumen_outdata* h, int enabled) {
    if (h == nullptr) return 0;
    if (enabled != 0)
        return h->fail(
            "physical output blocked in demo (interlock OFF, TX OFF)");
    h->document.output_enabled = false;
    return h->ok();
}
int lumen_outdata_import_document(lumen_outdata* h,
                                  const char* encoded) {
    if (h == nullptr || encoded == nullptr) return 0;
    Document candidate = h->document;
    std::string error;
    // Core import is atomic and refuses safety != OFF.
    if (!import_document(encoded, candidate, &error))
        return h->fail(error.empty() ? "invalid outdata document"
                                     : error);
    return h->commit(std::move(candidate), error);
}
int lumen_outdata_search(lumen_outdata* h, const char* text,
                         int universe, int sort_idx, int descending) {
    if (h == nullptr) return 0;
    if (universe < -1 || universe > 65535)
        return h->fail("universe out of range -1..65535");
    if (sort_idx < 0 || sort_idx > 5)
        return h->fail("sort_idx out of range");
    ProfileQuery query;
    query.text = str(text);
    if (universe >= 0)
        query.universe_id = static_cast<std::uint16_t>(universe);
    query.sort_by = static_cast<SortField>(sort_idx);
    query.descending = descending != 0;
    h->query = std::move(query);
    return h->ok();
}

int lumen_outdata_state_json(const lumen_outdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    std::string state;
    std::string error;
    const bool exported = export_document(h->document, state, &error);
    Document restored;
    const bool codec_ok = exported
        && import_document(state, restored, &error)
        && !restored.output_enabled;
    std::string round_trip;
    const bool codec_same = codec_ok
        && export_document(restored, round_trip, &error)
        && round_trip == state;
    const auto shown = search_profiles(h->document, h->query);

    std::string j = "{";
    j += "\"universeCount\":"
        + std::to_string(h->document.universes.size());
    j += ",\"profileCount\":"
        + std::to_string(h->document.profiles.size());
    j += ",\"presetCount\":"
        + std::to_string(h->document.presets.size());
    j += ",\"templateCount\":"
        + std::to_string(h->document.templates.size());
    j += ",\"shownProfiles\":" + std::to_string(shown.size());
    j += ",\"stateBytes\":" + std::to_string(state.size());
    j += ",\"codecOk\":"
        + std::string(codec_ok && codec_same ? "true" : "false");
    j += ",\"outputEnabled\":false";
    j += ",\"txOff\":true";
    const OutputStats summary = stats(h->document);
    j += ",\"lockedCount\":" + std::to_string(summary.locked);
    j += ",\"favoriteCount\":" + std::to_string(summary.favorites);
    j += ",\"issueCount\":" + std::to_string(summary.issue_count);
    j += ",\"exportBytes\":" + std::to_string(state.size());
    j += ",\"reportText\":" + jq(h->report_text);
    j += ",\"previewText\":" + jq(h->preview_text);
    j += ",\"teachAccepted\":" + std::to_string(h->teach.accepted);
    j += ",\"teachRejected\":" + std::to_string(h->teach.rejected);
    j += ",\"teachEdited\":" + std::to_string(h->teach.edited);
    j += ",\"registryOrder\":[";
    { bool f = true;
      for (const std::string& id : registry_order(h->document)) {
          if (!f) j += ",";
          f = false; j += jq(id); } }
    j += "],\"diagnostics\":[";
    { bool f = true;
      for (const std::string& d : summary.diagnostics) {
          if (!f) j += ",";
          f = false; j += jq(d); } }
    j += "],\"savedSearches\":[";
    { bool f = true;
      for (const auto& entry : h->saved_searches) {
          if (!f) j += ",";
          f = false; j += jq(entry.first); } }
    j += "],\"batch\":{\"valid\":"
        + std::string(h->batch_valid ? "true" : "false")
        + ",\"changed\":" + std::to_string(h->batch.changed)
        + ",\"locked\":" + std::to_string(h->batch.locked)
        + ",\"missing\":" + std::to_string(h->batch.missing)
        + ",\"skipped\":" + std::to_string(h->batch.skipped) + "}";
    j += ",\"importResult\":{\"valid\":"
        + std::string(h->import_valid ? "true" : "false")
        + ",\"added\":" + std::to_string(h->import_result.added)
        + ",\"replaced\":" + std::to_string(h->import_result.replaced)
        + ",\"renamed\":" + std::to_string(h->import_result.renamed)
        + ",\"skipped\":" + std::to_string(h->import_result.skipped) + "}";
    j += ",\"proposal\":{\"valid\":"
        + std::string(h->proposal.valid ? "true" : "false")
        + ",\"score\":" + std::to_string(h->proposal.score)
        + ",\"rationale\":" + jq(h->proposal.rationale)
        + ",\"explain\":" + jq(h->proposal.explain)
        + ",\"profile\":{\"id\":" + jq(h->proposal.profile.id)
        + ",\"name\":" + jq(h->proposal.profile.name)
        + ",\"universe\":" + std::to_string(h->proposal.profile.universe_id)
        + ",\"channelsText\":" + jq(channels_text(h->proposal.profile.channels))
        + "}}";
    j += ",\"stateExport\":" + jq(state);
    j += ",\"universes\":[";
    bool first = true;
    for (const Universe& u : h->document.universes) {
        if (!first) j += ",";
        first = false;
        std::size_t used = 0;
        for (const Profile& p : h->document.profiles)
            if (p.universe_id == u.id) ++used;
        j += "{\"id\":" + std::to_string(u.id)
            + ",\"name\":" + jq(u.name)
            + ",\"profileCount\":" + std::to_string(used) + "}";
    }
    j += "],\"profiles\":[";
    first = true;
    for (const Profile& p : shown) {
        if (!first) j += ",";
        first = false;
        j += "{\"id\":" + jq(p.id) + ",\"name\":" + jq(p.name)
            + ",\"universe\":" + std::to_string(p.universe_id)
            + ",\"byteOrder\":" + jq(order_text(p.byte_order))
            + ",\"channelCount\":"
            + std::to_string(p.channels.size())
            + ",\"channelsText\":" + jq(channels_text(p.channels))
            + ",\"locked\":" + std::string(p.locked ? "true" : "false")
            + ",\"favorite\":" + std::string(p.favorite ? "true" : "false")
            + ",\"note\":" + jq(p.note);
        std::string tags_text;
        j += ",\"tags\":[";
        { bool f = true;
          for (const std::string& tag : p.tags) {
              if (!f) { j += ","; tags_text += ","; }
              f = false; j += jq(tag); tags_text += tag; } }
        std::size_t preset_count = 0;
        for (const Preset& preset : h->document.presets)
            if (preset.profile_id == p.id) ++preset_count;
        j += "],\"tagsText\":" + jq(tags_text)
            + ",\"presetCount\":" + std::to_string(preset_count)
            + "}";
    }
    j += "],\"presets\":[";
    first = true;
    for (const Preset& p : h->document.presets) {
        if (!first) j += ",";
        first = false;
        j += "{\"id\":" + jq(p.id) + ",\"name\":" + jq(p.name)
            + ",\"profileId\":" + jq(p.profile_id)
            + ",\"valuesText\":" + jq(values_text(p.values)) + "}";
    }
    j += "],\"templates\":[";
    first = true;
    for (const Template& t : h->document.templates) {
        if (!first) j += ",";
        first = false;
        j += "{\"id\":" + jq(t.id) + ",\"name\":" + jq(t.name)
            + ",\"byteOrder\":" + jq(order_text(t.byte_order))
            + ",\"channelsText\":" + jq(channels_text(t.channels))
            + "}";
    }
    j += "],\"preview\":{";
    j += "\"valid\":"
        + std::string(h->preview_valid ? "true" : "false");
    j += ",\"profileId\":" + jq(h->preview_profile);
    j += ",\"valuesText\":"
        + jq(h->preview_valid ? values_text(h->preview_values)
                              : std::string());
    std::string slots;
    std::size_t nonzero = 0;
    if (h->preview_valid) {
        for (std::size_t i = 0; i < universe_slots; ++i) {
            const int byte = h->preview_slots.slots[i];
            if (byte == 0) continue;
            ++nonzero;
            if (!slots.empty()) slots += ";";
            char hex[8];
            std::snprintf(hex, sizeof(hex), "0x%02x", byte);
            slots += std::to_string(i + 1) + "="
                + std::to_string(byte) + " (" + hex + ")";
        }
        if (slots.empty()) slots = "tutti zero";
    }
    j += ",\"slotsText\":" + jq(slots);
    j += ",\"nonZero\":" + std::to_string(nonzero);
    j += ",\"decodedOk\":"
        + std::string(h->preview_valid && h->preview_decoded_ok
                          ? "true" : "false");
    j += "}}";
    return copy_out(j, out, cap);
}

int lumen_outdata_encode(const lumen_outdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    std::string state;
    std::string error;
    if (!export_document(h->document, state, &error)) return 0;
    return copy_out(state, out, cap);
}
int lumen_outdata_decode(lumen_outdata* h, const char* data) {
    if (h == nullptr || data == nullptr) return 0;
    Document candidate = h->document;
    std::string error;
    if (!import_document(data, candidate, &error))
        return h->fail(error.empty() ? "invalid outdata state"
                                     : error);
    return h->commit(std::move(candidate), error);
}
const char* lumen_outdata_last_error(const lumen_outdata* h) {
    return h == nullptr ? "null handle" : h->last_error.c_str();
}

// ---- Depth C API (S25.91; output OFF, ON refused, TX OFF) ----
namespace {
std::vector<std::string> parse_csv(const char* text) {
    return split(str(text), ',');
}
template <typename Fn>
int mutate_doc(lumen_outdata* h, Fn&& fn, const char* fallback) {
    Document candidate = h->document;
    std::string error;
    if (!fn(candidate, error))
        return h->fail(error.empty() ? fallback : error);
    return h->commit(std::move(candidate), error);
}
} // namespace
int lumen_outdata_set_locked(lumen_outdata* h, const char* id, int value) {
    if (h == nullptr) return 0;
    return mutate_doc(h, [&](Document& d, std::string& e) {
        return set_locked(d, trim(str(id)), value != 0, &e);
    }, "core refused lock change");
}
int lumen_outdata_set_favorite(lumen_outdata* h, const char* id, int value) {
    if (h == nullptr) return 0;
    return mutate_doc(h, [&](Document& d, std::string& e) {
        return set_favorite(d, trim(str(id)), value != 0, &e);
    }, "core refused favorite change");
}
int lumen_outdata_set_note(lumen_outdata* h, const char* id, const char* note) {
    if (h == nullptr) return 0;
    return mutate_doc(h, [&](Document& d, std::string& e) {
        return set_note(d, trim(str(id)), str(note), &e);
    }, "core refused note change");
}
int lumen_outdata_set_tags(lumen_outdata* h, const char* id, const char* tags_csv) {
    if (h == nullptr) return 0;
    return mutate_doc(h, [&](Document& d, std::string& e) {
        return set_tags(d, trim(str(id)), parse_csv(tags_csv), &e);
    }, "core refused tags change");
}
int lumen_outdata_move_profile(lumen_outdata* h, const char* id, int new_index) {
    if (h == nullptr) return 0;
    if (new_index < 0) return h->fail("index out of range");
    return mutate_doc(h, [&](Document& d, std::string& e) {
        return move_profile(d, trim(str(id)),
                            static_cast<std::size_t>(new_index), &e);
    }, "core refused move");
}
int lumen_outdata_rename_profile(lumen_outdata* h, const char* id,
                                 const char* new_id) {
    if (h == nullptr) return 0;
    return mutate_doc(h, [&](Document& d, std::string& e) {
        return rename_profile(d, trim(str(id)), trim(str(new_id)), &e);
    }, "core refused rename");
}
int lumen_outdata_duplicate_profile(lumen_outdata* h, const char* id,
                                    const char* new_id) {
    if (h == nullptr) return 0;
    return mutate_doc(h, [&](Document& d, std::string& e) {
        return bool(duplicate_profile(d, trim(str(id)),
                                      trim(str(new_id)), &e));
    }, "core refused duplicate");
}
int lumen_outdata_batch(lumen_outdata* h, const char* op, const char* ids_csv,
                        const char* value_text, int value_int) {
    if (h == nullptr) return 0;
    Document candidate = h->document;
    std::string error;
    BatchResult result = batch_profiles(candidate, parse_csv(ids_csv),
                                        trim(str(op)), str(value_text),
                                        value_int, &error);
    h->batch = result;
    h->batch_valid = result.valid;
    if (!result.valid)
        return h->fail(error.empty() ? "batch refused" : error);
    return h->commit(std::move(candidate), error);
}
int lumen_outdata_report(lumen_outdata* h, int format_idx) {
    if (h == nullptr) return 0;
    std::string error;
    const auto text = report(h->document, format_idx, &error);
    if (!text) return h->fail(error.empty() ? "report refused" : error);
    h->report_text = *text;
    return h->ok();
}
int lumen_outdata_import_policy(lumen_outdata* h, const char* encoded,
                                int policy_idx) {
    if (h == nullptr || encoded == nullptr) return 0;
    if (policy_idx < 0 || policy_idx > 3)
        return h->fail("policy out of range");
    Document candidate = h->document;
    std::string error;
    ImportResult result;
    const bool done = import_policy(
        encoded, candidate, static_cast<ImportPolicy>(policy_idx),
        &result, &error);
    h->import_result = result;
    h->import_valid = done;
    if (!done)
        return h->fail(error.empty() ? "invalid outdata document" : error);
    return h->commit(std::move(candidate), error);
}
int lumen_outdata_search_filters(lumen_outdata* h, const char* text,
                                 int universe, const char* tag,
                                 int sort_idx, int descending,
                                 int favorites_only, int locked_only) {
    if (h == nullptr) return 0;
    if (universe < -1 || universe > 65535)
        return h->fail("universe out of range -1..65535");
    if (sort_idx < 0 || sort_idx > 5)
        return h->fail("sort_idx out of range");
    ProfileQuery query;
    query.text = str(text);
    if (universe >= 0)
        query.universe_id = static_cast<std::uint16_t>(universe);
    query.tag = trim(str(tag));
    query.sort_by = static_cast<SortField>(sort_idx);
    query.descending = descending != 0;
    query.favorites_only = favorites_only != 0;
    query.locked_only = locked_only != 0;
    h->query = std::move(query);
    return h->ok();
}
int lumen_outdata_add_template_from_profile(lumen_outdata* h,
                                            const char* template_id,
                                            const char* name,
                                            const char* profile_id) {
    if (h == nullptr) return 0;
    return mutate_doc(h, [&](Document& d, std::string& e) {
        return add_template_from_profile(d, trim(str(template_id)),
                                         str(name), trim(str(profile_id)), &e);
    }, "core refused template creation");
}
int lumen_outdata_rename_template(lumen_outdata* h, const char* template_id,
                                  const char* new_name) {
    if (h == nullptr) return 0;
    return mutate_doc(h, [&](Document& d, std::string& e) {
        return rename_template(d, trim(str(template_id)), str(new_name), &e);
    }, "core refused template rename");
}
int lumen_outdata_instantiate_template(lumen_outdata* h,
                                       const char* template_id,
                                       const char* profile_id,
                                       const char* name, int universe) {
    if (h == nullptr) return 0;
    if (universe < 0 || universe > 65535)
        return h->fail("universe out of range 0..65535");
    return mutate_doc(h, [&](Document& d, std::string& e) {
        return instantiate_template(
            d, trim(str(template_id)), trim(str(profile_id)), str(name),
            static_cast<std::uint16_t>(universe), nullptr, &e);
    }, "core refused template instantiate");
}
int lumen_outdata_save_search(lumen_outdata* h, const char* name) {
    if (h == nullptr) return 0;
    const std::string key = trim(str(name));
    if (key.empty()) return h->fail("saved search name is required");
    h->saved_searches[key] = h->query;
    return h->ok();
}
int lumen_outdata_apply_saved_search(lumen_outdata* h, const char* name) {
    if (h == nullptr) return 0;
    const auto it = h->saved_searches.find(trim(str(name)));
    if (it == h->saved_searches.end())
        return h->fail("saved search not found");
    h->query = it->second;
    return h->ok();
}
int lumen_outdata_delete_saved_search(lumen_outdata* h, const char* name) {
    if (h == nullptr) return 0;
    if (!h->saved_searches.erase(trim(str(name))))
        return h->fail("saved search not found");
    return h->ok();
}
int lumen_outdata_propose(lumen_outdata* h, const char* purpose,
                          const char* tags_csv, int favorite, int universe) {
    if (h == nullptr) return 0;
    if (universe < 0 || universe > 65535)
        return h->fail("universe out of range 0..65535");
    ProfileRequest request;
    request.purpose = str(purpose);
    request.tags = parse_csv(tags_csv);
    request.favorite = favorite != 0;
    request.universe_id = static_cast<std::uint16_t>(universe);
    h->proposal = propose_profile(h->document, request, h->teach);
    h->preview_text.clear();
    if (!h->proposal.valid)
        return h->fail(h->proposal.rationale.empty()
                           ? "no proposal available" : h->proposal.rationale);
    return h->ok();
}
int lumen_outdata_preview_proposal(lumen_outdata* h, const char* profile_id) {
    if (h == nullptr) return 0;
    if (!h->proposal.valid) return h->fail("no AI proposal to preview");
    Profile candidate = h->proposal.profile;
    const std::string wanted = trim(str(profile_id));
    if (!wanted.empty()) candidate.id = wanted;
    h->preview_text = preview_profile(h->document, candidate);
    return h->ok();
}
int lumen_outdata_apply_proposal(lumen_outdata* h, const char* profile_id) {
    if (h == nullptr) return 0;
    if (!h->proposal.valid) return h->fail("no AI proposal to apply");
    Profile candidate = h->proposal.profile;
    const std::string wanted = trim(str(profile_id));
    if (!wanted.empty()) candidate.id = wanted;
    if (h->find_profile(candidate.id) != nullptr)
        return h->fail("profile already exists: " + candidate.id);
    // Validated undoable intent (bridge snapshot): layout data
    // only, output OFF, no adapter opened, TX OFF.
    Document document_candidate = h->document;
    document_candidate.profiles.push_back(candidate);
    document_candidate.profile_order.push_back(candidate.id);
    std::string error;
    const int done = h->commit(std::move(document_candidate), error);
    if (done) { h->proposal.valid = false; h->preview_text.clear(); }
    return done;
}
int lumen_outdata_teach(lumen_outdata* h, int mode) {
    if (h == nullptr) return 0;
    if (mode < 0 || mode > 2) return h->fail("teach mode out of range");
    if (mode == 0) ++h->teach.accepted;
    else if (mode == 2) ++h->teach.edited;
    else {
        ++h->teach.rejected;
        if (h->proposal.valid) {
            h->teach.rejected_signatures.push_back(
                profile_signature(h->proposal.profile));
            h->proposal.valid = false;
        }
    }
    return h->ok();
}
int lumen_outdata_export_data(const lumen_outdata* h, char* out, int cap) {
    if (h == nullptr) return 0;
    std::string state;
    std::string error;
    if (!export_document(h->document, state, &error)) return 0;
    return copy_out(state, out, cap);
}

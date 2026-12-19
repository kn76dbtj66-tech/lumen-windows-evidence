#include "lumen/videodata/videodata_c.h"
#include "lumen/videodata/videodata.hpp"
#include <algorithm>
#include <cstdint>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
using namespace lumen::videodata;
namespace {
struct SavedSearch { std::string name, text, tags_csv;
    int kind_idx = -1, sort_idx = 3;
    bool favorites_only = false, locked_only = false; };
std::string S(const char* v) { return v ? v : ""; }
std::vector<std::string> split(const std::string& t, char sep) {
    std::vector<std::string> out; std::string cur;
    for (char c : t) {
        if (c == sep) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur); return out;
}
std::vector<std::string> csv(const std::string& t) {
    std::vector<std::string> out;
    for (auto& part : split(t, ',')) if (!part.empty()) out.push_back(part);
    return out;
}
std::string join_csv(const std::vector<std::string>& v) {
    std::string out;
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (i) out += ',';
        out += v[i];
    }
    return out;
}
std::string esc(const std::string& v) {
    std::string out;
    for (unsigned char c : v) {
        if (c == '"') out += "\\\"";
        else if (c == '\\') out += "\\\\";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else if (c == '\t') out += "\\t";
        else if (c < 0x20U) {
            const char* hex = "0123456789abcdef";
            out += "\\u00"; out += hex[c >> 4U]; out += hex[c & 15U];
        } else out += static_cast<char>(c);
    }
    return out;
}
EntryKind kind_of(int i) {
    return i == 1 ? EntryKind::Preset
                  : i == 2 ? EntryKind::Template : EntryKind::Layer;
}
int idx_of(EntryKind k) {
    return k == EntryKind::Preset ? 1 : k == EntryKind::Template ? 2 : 0;
}
const char* kind_text(EntryKind k) {
    return k == EntryKind::Preset ? "preset"
           : k == EntryKind::Template ? "template" : "layer";
}
SortOrder sort_of(int i) {
    switch (i) {
    case 0: return SortOrder::NameAscending;
    case 1: return SortOrder::NameDescending;
    case 2: return SortOrder::KindThenName;
    case 4: return SortOrder::Favorite;
    default: return SortOrder::Registry;
    }
}
bool u64(const std::string& t, std::uint64_t& v) {
    try { std::size_t used = 0; v = std::stoull(t, &used);
          return used == t.size(); } catch (...) { return false; }
}
bool profile_body(const std::string& body, Profile& p,
                  std::string& error) {
    auto parts = split(body, ';');
    if (parts.size() != 6U) {
        error = "profile body: codec;pixel;width;height;fpsNum;fpsDen";
        return false;
    }
    std::uint64_t v[6] = {};
    for (int i = 0; i < 6; ++i)
        if (!u64(parts[i], v[i]) || v[i] > 0xffffffffULL) {
            error = "profile body: numeric field invalid"; return false;
        }
    p.codec = static_cast<Codec>(v[0]);
    p.pixel_format = static_cast<PixelFormat>(v[1]);
    p.width = static_cast<std::uint32_t>(v[2]);
    p.height = static_cast<std::uint32_t>(v[3]);
    p.fps_numerator = static_cast<std::uint32_t>(v[4]);
    p.fps_denominator = static_cast<std::uint32_t>(v[5]);
    return p.validate(&error);
}
VideoDocument seed() {
    VideoDocument doc;
    doc.title = "Seed Demo Video (etichettato)";
    doc.profile = Profile{Codec::raw, PixelFormat::rgba8,
                          1920, 1080, 30, 1};
    VideoLayer bg; bg.id = "bg"; bg.name = "Background";
    bg.source = "demo:background"; bg.last_frame = 2700;
    bg.opacity_milli = 850; bg.tags = {"ambient", "show"};
    bg.note = "seed demo"; bg.favorite = true;
    (void)doc.layers.insert(bg);
    VideoLayer key; key.id = "key"; key.name = "Key Visual";
    key.source = "demo:key"; key.first_frame = 300;
    key.last_frame = 1800; key.stack_order = 1;
    key.tags = {"show"};
    (void)doc.layers.insert(key);
    VideoLayer logo; logo.id = "logo"; logo.name = "Logo";
    logo.source = "demo:logo"; logo.last_frame = 600;
    logo.stack_order = 2; logo.locked = true;
    logo.tags = {"logo"}; logo.note = "locked seed";
    (void)doc.layers.insert(logo);
    Preset hd; hd.name = "hd30"; hd.profile = doc.profile;
    hd.tags = {"show"}; hd.favorite = true;
    (void)doc.presets.insert(hd);
    Preset compact; compact.name = "compact";
    compact.profile = doc.profile; compact.profile.width = 1280;
    compact.profile.height = 720; compact.profile.codec = Codec::rle;
    (void)doc.presets.insert(compact);
    VideoTemplate starter; starter.name = "starter";
    starter.profile = doc.profile; starter.layers = {bg, key};
    starter.tags = {"show"};
    (void)doc.templates.insert(starter);
    doc.order = registry_order(doc);
    return doc;
}
bool write_out(const std::string& text, char* out, int cap) {
    if (!out || cap <= 0 ||
        text.size() + 1U > static_cast<std::size_t>(cap)) return false;
    std::copy(text.begin(), text.end(), out);
    out[text.size()] = '\0'; return true;
}
void write_len(std::ostringstream& out, const std::string& v) {
    out << v.size() << ':' << v << ' ';
}
bool read_len(std::istringstream& in, std::string& v) {
    std::uint64_t len = 0; char delim = '\0';
    if (!(in >> len) || !in.get(delim) || delim != ':' ||
        len > 16U * 1024U * 1024U) return false;
    v.resize(static_cast<std::size_t>(len));
    if (len) {
        in.read(v.data(), static_cast<std::streamsize>(len));
        if (in.gcount() != static_cast<std::streamsize>(len))
            return false;
    }
    return true;
}
} // namespace
struct lumen_videodata {
    VideoDocument doc = seed();
    std::string error, query_text, query_tags_csv, batch_op;
    std::string proposal_preview, report_text, status_text;
    SearchQuery query;
    BatchResult batch;
    ImportResult import_result;
    LayerProposal proposal;
    TeachFeedback teach;
    std::vector<SavedSearch> saved;
    bool fail(const std::string& m) { error = m; return false; }
    bool ok() { error.clear(); return true; }
    template <typename Fn> bool guard(Fn&& fn) {
        try { fn(); return ok(); }
        catch (const std::exception& e) { return fail(e.what()); }
    }
};
namespace {
std::string snapshot_encode(const lumen_videodata& h) {
    std::string error;
    auto text = export_document(h.doc, &error);
    if (text.empty()) return {};
    std::ostringstream out;
    out << text << "\nLUMEN-VD-HANDLE 1\nteach " << h.teach.accepted
        << ' ' << h.teach.rejected << ' ' << h.teach.edited << ' '
        << h.teach.rejected_signatures.size() << '\n';
    for (auto& sig : h.teach.rejected_signatures) {
        out << "sig "; write_len(out, sig); out << '\n';
    }
    out << "saved " << h.saved.size() << '\n';
    for (auto& e : h.saved) {
        out << "search "; write_len(out, e.name);
        write_len(out, e.text);
        out << e.kind_idx << ' ' << e.sort_idx << ' ';
        write_len(out, e.tags_csv);
        out << (e.favorites_only ? 1 : 0) << ' '
            << (e.locked_only ? 1 : 0) << '\n';
    }
    return out.str();
}
bool snapshot_decode(lumen_videodata& h, const std::string& data,
                     std::string& error) {
    const std::string marker = "\nLUMEN-VD-HANDLE 1\n";
    auto at = data.find(marker);
    VideoDocument doc; TeachFeedback teach;
    std::vector<SavedSearch> saved;
    if (at == std::string::npos) {
        if (!import_document(data, doc, &error)) return false;
    } else {
        if (!import_document(data.substr(0, at), doc, &error))
            return false;
        std::istringstream in(data.substr(at + marker.size()));
        std::string token; std::uint64_t count = 0;
        if (!(in >> token >> teach.accepted >> teach.rejected >>
              teach.edited >> count) || token != "teach" ||
            count > 4096U) { error = "invalid teach record"; return false; }
        for (std::uint64_t i = 0; i < count; ++i) {
            std::string sig;
            if (!(in >> token) || token != "sig" ||
                !read_len(in, sig)) {
                error = "invalid teach signature"; return false;
            }
            teach.rejected_signatures.push_back(sig);
        }
        if (!(in >> token >> count) || token != "saved" ||
            count > 4096U) { error = "invalid saved record"; return false; }
        for (std::uint64_t i = 0; i < count; ++i) {
            SavedSearch e; unsigned fav = 0, locked = 0;
            if (!(in >> token) || token != "search" ||
                !read_len(in, e.name) || !read_len(in, e.text) ||
                !(in >> e.kind_idx >> e.sort_idx) ||
                !read_len(in, e.tags_csv) || !(in >> fav >> locked)) {
                error = "invalid saved search entry"; return false;
            }
            e.favorites_only = fav != 0U;
            e.locked_only = locked != 0U;
            saved.push_back(e);
        }
    }
    h.doc = std::move(doc); h.teach = std::move(teach);
    h.saved = std::move(saved);
    return true;
}
} // namespace
int lumen_videodata_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    auto doc = seed(); std::string error;
    auto encoded = export_document(doc, &error);
    VideoDocument restored;
    bool codec = !encoded.empty() &&
        import_document(encoded, restored, &error) &&
        restored.layers.size() == doc.layers.size();
    out[0] = static_cast<double>(doc.layers.size());
    out[1] = static_cast<double>(doc.presets.size());
    out[2] = static_cast<double>(doc.templates.size());
    out[3] = doc.profile.width; out[4] = doc.profile.height;
    out[5] = static_cast<double>(encoded.size());
    out[6] = codec ? 1.0 : 0.0;
    return 7;
}
lumen_videodata* lumen_videodata_create(void) {
    return new lumen_videodata();
}
void lumen_videodata_destroy(lumen_videodata* h) { delete h; }
int lumen_videodata_set_layer(lumen_videodata* h, const char* id,
                              const char* name, const char* body) {
    if (!h) return 0;
    auto parts = split(S(body), ';');
    std::uint64_t first = 0, last = 0, stack = 0, vis = 0, op = 0;
    if (parts.size() != 6U || !u64(parts[1], first) ||
        !u64(parts[2], last) || !u64(parts[3], stack) ||
        !u64(parts[4], vis) || !u64(parts[5], op) ||
        stack > 0xffffffffULL || vis > 1U || op > 1000U) {
        h->fail("layer body: source;first;last;stack;visible;opacity");
        return 0;
    }
    return h->guard([&] {
        VideoLayer layer;
        const auto* existing = h->doc.layers.find(S(id));
        if (existing) {
            if (existing->locked)
                throw std::invalid_argument("layer is locked: " + S(id));
            layer = *existing;
        }
        layer.id = S(id); layer.name = S(name); layer.source = parts[0];
        layer.first_frame = first; layer.last_frame = last;
        layer.stack_order = static_cast<std::uint32_t>(stack);
        layer.visible = vis != 0U;
        layer.opacity_milli = static_cast<std::uint16_t>(op);
        std::string error;
        if (!validate_layer(layer, &error))
            throw std::invalid_argument(error);
        bool done = existing ? h->doc.layers.update(layer)
                             : h->doc.layers.insert(layer);
        if (!done) throw std::invalid_argument("layer save refused");
        h->doc.order = registry_order(h->doc);
    }) ? 1 : 0;
}
int lumen_videodata_remove_layer(lumen_videodata* h, const char* id) {
    if (!h) return 0;
    return h->guard([&] { remove_entry(h->doc, EntryKind::Layer, S(id)); })
               ? 1 : 0;
}
int lumen_videodata_set_preset(lumen_videodata* h, const char* name,
                               const char* body) {
    if (!h) return 0;
    Profile profile; std::string error;
    if (!profile_body(S(body), profile, error)) { h->fail(error); return 0; }
    return h->guard([&] {
        Preset preset;
        const auto* existing = h->doc.presets.find(S(name));
        if (existing) {
            if (existing->locked)
                throw std::invalid_argument("preset is locked: " + S(name));
            preset = *existing;
        }
        preset.name = S(name); preset.profile = profile;
        bool done = existing ? h->doc.presets.update(preset)
                             : h->doc.presets.insert(preset);
        if (!done) throw std::invalid_argument("preset save refused");
        h->doc.order = registry_order(h->doc);
    }) ? 1 : 0;
}
int lumen_videodata_remove_preset(lumen_videodata* h, const char* name) {
    if (!h) return 0;
    return h->guard([&] {
        remove_entry(h->doc, EntryKind::Preset, S(name)); }) ? 1 : 0;
}
int lumen_videodata_set_template(lumen_videodata* h, const char* name,
                                 const char* body) {
    if (!h) return 0;
    Profile profile; std::string error;
    if (!profile_body(S(body), profile, error)) { h->fail(error); return 0; }
    return h->guard([&] {
        VideoTemplate tpl;
        const auto* existing = h->doc.templates.find(S(name));
        if (existing) {
            if (existing->locked)
                throw std::invalid_argument("template is locked: " + S(name));
            tpl = *existing;
        } else tpl.layers = h->doc.layers.list();
        tpl.name = S(name); tpl.profile = profile;
        bool done = existing ? h->doc.templates.update(tpl)
                             : h->doc.templates.insert(tpl);
        if (!done) throw std::invalid_argument("template save refused");
        h->doc.order = registry_order(h->doc);
    }) ? 1 : 0;
}
int lumen_videodata_remove_template(lumen_videodata* h,
                                    const char* name) {
    if (!h) return 0;
    return h->guard([&] {
        remove_entry(h->doc, EntryKind::Template, S(name)); }) ? 1 : 0;
}
int lumen_videodata_set_title(lumen_videodata* h, const char* title) {
    if (!h) return 0;
    if (S(title).empty()) { h->fail("title must not be empty"); return 0; }
    h->doc.title = S(title); return h->ok() ? 1 : 0;
}
int lumen_videodata_import_document(lumen_videodata* h,
                                    const char* encoded) {
    if (!h) return 0;
    VideoDocument doc; std::string error;
    if (!import_document(S(encoded), doc, &error)) {
        h->fail("import refused: " + error); return 0;
    }
    h->doc = std::move(doc); h->proposal = LayerProposal{};
    return h->ok() ? 1 : 0;
}
int lumen_videodata_search_filters(lumen_videodata* h,
                                   const char* text, int kind_idx,
                                   int sort_idx, const char* tags_csv,
                                   int favorites_only,
                                   int locked_only) {
    if (!h) return 0;
    h->query_text = S(text); h->query_tags_csv = S(tags_csv);
    h->query.text = h->query_text;
    h->query.tags_any = csv(h->query_tags_csv);
    h->query.kind = kind_idx < 0
        ? std::nullopt
        : std::optional<EntryKind>(kind_of(kind_idx));
    h->query.order = sort_of(sort_idx);
    h->query.favorites_only = favorites_only != 0;
    h->query.locked_only = locked_only != 0;
    return h->ok() ? 1 : 0;
}
int lumen_videodata_search(lumen_videodata* h, const char* text,
                           int kind_idx, int sort_idx) {
    return lumen_videodata_search_filters(h, text, kind_idx, sort_idx,
                                          "", 0, 0);
}
int lumen_videodata_state_json(const lumen_videodata* h, char* out,
                               int cap) {
    if (!h) return 0;
    const auto& doc = h->doc;
    auto summary = stats(doc);
    auto entries = search_entries_ex(doc, h->query);
    auto order = registry_order(doc);
    std::string error;
    auto encoded = export_document(doc, &error);
    VideoDocument restored;
    bool codec_ok = !encoded.empty() &&
        import_document(encoded, restored, &error);
    std::ostringstream j;
    j << "{\"title\":\"" << esc(doc.title)
      << "\",\"layerCount\":" << doc.layers.size()
      << ",\"presetCount\":" << doc.presets.size()
      << ",\"templateCount\":" << doc.templates.size()
      << ",\"entryCount\":"
      << doc.layers.size() + doc.presets.size() + doc.templates.size()
      << ",\"shownEntries\":" << entries.size()
      << ",\"lockedCount\":" << summary.locked
      << ",\"favoriteCount\":" << summary.favorites
      << ",\"issueCount\":" << summary.issue_count
      << ",\"docBytes\":" << encoded.size()
      << ",\"codecOk\":" << (codec_ok ? "true" : "false")
      << ",\"outputBlocked\":true,\"txOff\":true,\"profile\":\""
      << doc.profile.width << 'x' << doc.profile.height << ' '
      << doc.profile.fps_numerator << '/' << doc.profile.fps_denominator
      << " fps\",\"entries\":[";
    for (std::size_t i = 0; i < entries.size(); ++i) {
        const auto& e = entries[i];
        auto key = entry_key(e.kind, e.name);
        auto rank = std::find(order.begin(), order.end(), key);
        if (i) j << ',';
        j << "{\"key\":\"" << esc(key) << "\",\"kind\":\""
          << kind_text(e.kind) << "\",\"kindIdx\":" << idx_of(e.kind)
          << ",\"name\":\"" << esc(e.name) << "\",\"description\":\""
          << esc(e.description) << "\",\"detailText\":\""
          << esc(e.detail) << "\",\"tagsText\":\""
          << esc(join_csv(e.tags)) << "\",\"note\":\"" << esc(e.note)
          << "\",\"locked\":" << (e.locked ? "true" : "false")
          << ",\"favorite\":" << (e.favorite ? "true" : "false")
          << ",\"registryIndex\":"
          << (rank == order.end()
                  ? order.size()
                  : static_cast<std::size_t>(rank - order.begin()))
          << '}';
    }
    j << "],\"diagnostics\":[";
    for (std::size_t i = 0; i < summary.diagnostics.size(); ++i) {
        if (i) j << ',';
        j << '"' << esc(summary.diagnostics[i]) << '"';
    }
    j << "],\"batch\":{\"valid\":"
      << (h->batch.valid ? "true" : "false") << ",\"op\":\""
      << esc(h->batch_op) << "\",\"changed\":" << h->batch.changed
      << ",\"locked\":" << h->batch.locked
      << ",\"missing\":" << h->batch.missing
      << ",\"skipped\":" << h->batch.skipped
      << "},\"importResult\":{\"valid\":"
      << (h->import_result.valid ? "true" : "false")
      << ",\"added\":" << h->import_result.added
      << ",\"replaced\":" << h->import_result.replaced
      << ",\"renamed\":" << h->import_result.renamed
      << ",\"skipped\":" << h->import_result.skipped
      << "},\"proposal\":{\"valid\":"
      << (h->proposal.valid ? "true" : "false") << ",\"name\":\""
      << esc(h->proposal.layer.id) << "\",\"score\":" << h->proposal.score
      << ",\"detailText\":\""
      << esc(h->proposal.valid
                 ? preview_layer(doc, h->proposal.layer) : "")
      << "\",\"preview\":\"" << esc(h->proposal_preview)
      << "\",\"explain\":\"" << esc(h->proposal.explain)
      << "\"},\"savedSearches\":[";
    for (std::size_t i = 0; i < h->saved.size(); ++i) {
        if (i) j << ',';
        j << "{\"name\":\"" << esc(h->saved[i].name) << "\"}";
    }
    j << "],\"teach\":{\"accepted\":" << h->teach.accepted
      << ",\"rejected\":" << h->teach.rejected
      << ",\"edited\":" << h->teach.edited
      << "},\"reportText\":\"" << esc(h->report_text)
      << "\",\"statusText\":\"" << esc(h->status_text) << "\"}";
    return write_out(j.str(), out, cap) ? 1 : 0;
}
int lumen_videodata_encode(const lumen_videodata* h, char* out,
                           int cap) {
    if (!h) return 0;
    auto text = snapshot_encode(*h);
    return !text.empty() && write_out(text, out, cap) ? 1 : 0;
}
int lumen_videodata_decode(lumen_videodata* h, const char* data) {
    if (!h) return 0;
    std::string error;
    if (!snapshot_decode(*h, S(data), error)) {
        h->fail("decode refused: " + error); return 0;
    }
    return h->ok() ? 1 : 0;
}
int lumen_videodata_request_output(lumen_videodata* h, int enabled) {
    if (!h) return 0;
    if (enabled) {
        h->fail("output interlock: enabling video output refused, "
                "metadata only, TX OFF");
        return 0;
    }
    return h->ok() ? 1 : 0;
}
#define GUARD1(expr) \
    if (!h) return 0; \
    return h->guard([&] { expr; }) ? 1 : 0
int lumen_videodata_set_locked(lumen_videodata* h, int kind_idx,
                               const char* name, int value) {
    GUARD1(set_locked(h->doc, kind_of(kind_idx), S(name), value != 0));
}
int lumen_videodata_set_favorite(lumen_videodata* h, int kind_idx,
                                 const char* name, int value) {
    GUARD1(set_favorite(h->doc, kind_of(kind_idx), S(name),
                        value != 0));
}
int lumen_videodata_set_note(lumen_videodata* h, int kind_idx,
                             const char* name, const char* note) {
    GUARD1(set_note(h->doc, kind_of(kind_idx), S(name), S(note)));
}
int lumen_videodata_set_tags(lumen_videodata* h, int kind_idx,
                             const char* name, const char* tags_csv) {
    GUARD1(set_tags(h->doc, kind_of(kind_idx), S(name),
                    csv(S(tags_csv))));
}
int lumen_videodata_move_entry(lumen_videodata* h, int kind_idx,
                               const char* name, int new_index) {
    if (!h || new_index < 0) return 0;
    GUARD1(move_entry(h->doc, kind_of(kind_idx), S(name),
                      static_cast<std::size_t>(new_index)));
}
int lumen_videodata_rename_entry(lumen_videodata* h, int kind_idx,
                                 const char* name,
                                 const char* new_name) {
    GUARD1(rename_entry(h->doc, kind_of(kind_idx), S(name),
                        S(new_name)));
}
int lumen_videodata_duplicate_entry(lumen_videodata* h, int kind_idx,
                                    const char* name,
                                    const char* new_name) {
    GUARD1(duplicate_entry(h->doc, kind_of(kind_idx), S(name),
                           S(new_name)));
}
int lumen_videodata_add_preset_from_document(lumen_videodata* h,
                                             const char* name) {
    GUARD1(add_preset_from_document(h->doc, S(name)));
}
int lumen_videodata_add_template_from_layers(lumen_videodata* h,
                                             const char* name) {
    GUARD1(add_template_from_layers(h->doc, S(name)));
}
int lumen_videodata_instantiate_template(lumen_videodata* h,
                                         const char* name,
                                         const char* id_prefix) {
    GUARD1(h->status_text =
               "template instantiated: " +
               std::to_string(instantiate_template(h->doc, S(name),
                                                   S(id_prefix))) +
               " layer (metadata only, TX OFF)");
}
int lumen_videodata_batch(lumen_videodata* h, const char* op,
                          const char* ids_csv,
                          const char* value_text, int value_int) {
    GUARD1(h->batch = batch_entries(h->doc, csv(S(ids_csv)), S(op),
                                    S(value_text), value_int);
           h->batch_op = S(op));
}
int lumen_videodata_report(lumen_videodata* h, int format_idx) {
    GUARD1(h->report_text = report(h->doc, format_idx));
}
int lumen_videodata_import_policy(lumen_videodata* h, const char* data,
                                  int policy_idx) {
    if (!h) return 0;
    if (policy_idx < 0 || policy_idx > 3) {
        h->fail("unknown import policy"); return 0;
    }
    GUARD1(h->import_result = import_policy(
               h->doc, S(data),
               static_cast<ImportPolicy>(policy_idx));
           if (!h->import_result.valid)
               throw std::invalid_argument(
                   "import policy reject: conflicts present, "
                   "document untouched"));
}
#undef GUARD1
int lumen_videodata_save_search(lumen_videodata* h, const char* name) {
    if (!h || S(name).empty()) return 0;
    SavedSearch e;
    e.name = S(name); e.text = h->query_text;
    e.kind_idx = h->query.kind ? idx_of(*h->query.kind) : -1;
    e.sort_idx = h->query.order == SortOrder::NameAscending ? 0
        : h->query.order == SortOrder::NameDescending ? 1
        : h->query.order == SortOrder::KindThenName ? 2
        : h->query.order == SortOrder::Favorite ? 4 : 3;
    e.tags_csv = h->query_tags_csv;
    e.favorites_only = h->query.favorites_only;
    e.locked_only = h->query.locked_only;
    h->saved.erase(std::remove_if(h->saved.begin(), h->saved.end(),
        [&](const SavedSearch& s) { return s.name == e.name; }),
        h->saved.end());
    h->saved.push_back(e);
    return h->ok() ? 1 : 0;
}
int lumen_videodata_apply_saved_search(lumen_videodata* h,
                                       const char* name) {
    if (!h) return 0;
    for (auto& e : h->saved)
        if (e.name == S(name))
            return lumen_videodata_search_filters(
                h, e.text.c_str(), e.kind_idx, e.sort_idx,
                e.tags_csv.c_str(), e.favorites_only ? 1 : 0,
                e.locked_only ? 1 : 0);
    h->fail("saved search not found: " + S(name)); return 0;
}
int lumen_videodata_delete_saved_search(lumen_videodata* h,
                                        const char* name) {
    if (!h) return 0;
    auto before = h->saved.size();
    h->saved.erase(std::remove_if(h->saved.begin(), h->saved.end(),
        [&](const SavedSearch& s) { return s.name == S(name); }),
        h->saved.end());
    if (h->saved.size() == before) {
        h->fail("saved search not found: " + S(name)); return 0;
    }
    return h->ok() ? 1 : 0;
}
int lumen_videodata_propose(lumen_videodata* h, const char* purpose,
                            const char* tags_csv, int favorite) {
    if (!h) return 0;
    LayerRequest request;
    request.purpose = S(purpose);
    request.tags = csv(S(tags_csv));
    request.favorite = favorite != 0;
    h->proposal = propose_layer(h->doc, request, h->teach);
    h->proposal_preview = preview_layer(h->doc, h->proposal.layer);
    if (!h->proposal.valid) { h->fail("AI proposal invalid"); return 0; }
    return h->ok() ? 1 : 0;
}
static bool proposal_named(lumen_videodata* h, const char* name) {
    if (!h->proposal.valid) { h->fail("no AI proposal"); return false; }
    if (!S(name).empty() && S(name) != h->proposal.layer.id) {
        h->fail("proposal name mismatch"); return false;
    }
    return true;
}
int lumen_videodata_preview_proposal(lumen_videodata* h,
                                     const char* name) {
    if (!h || !proposal_named(h, name)) return 0;
    h->proposal_preview = preview_layer(h->doc, h->proposal.layer);
    return h->ok() ? 1 : 0;
}
int lumen_videodata_apply_proposal(lumen_videodata* h,
                                   const char* name) {
    if (!h || !proposal_named(h, name)) return 0;
    return h->guard([&] {
        std::string error;
        if (!validate_layer(h->proposal.layer, &error))
            throw std::invalid_argument("AI apply refused: " + error);
        if (!h->doc.layers.insert(h->proposal.layer))
            throw std::invalid_argument(
                "AI apply refused: layer id exists");
        h->doc.order = registry_order(h->doc);
        h->status_text = "AI layer applied as undoable intent "
                         "(metadata only, output blocked, TX OFF)";
    }) ? 1 : 0;
}
int lumen_videodata_teach(lumen_videodata* h, int mode) {
    if (!h || !h->proposal.valid) {
        if (h) h->fail("no AI proposal for teach feedback");
        return 0;
    }
    if (mode == 0) ++h->teach.accepted;
    else if (mode == 1) {
        ++h->teach.rejected;
        auto sig = layer_signature(h->proposal.layer);
        if (std::find(h->teach.rejected_signatures.begin(),
                      h->teach.rejected_signatures.end(), sig) ==
            h->teach.rejected_signatures.end())
            h->teach.rejected_signatures.push_back(sig);
    } else if (mode == 2) ++h->teach.edited;
    else { h->fail("unknown teach mode"); return 0; }
    return h->ok() ? 1 : 0;
}
int lumen_videodata_export_data(const lumen_videodata* h, char* out,
                                int cap) {
    if (!h) return 0;
    std::string error;
    auto text = export_document(h->doc, &error);
    return !text.empty() && write_out(text, out, cap) ? 1 : 0;
}
const char* lumen_videodata_last_error(const lumen_videodata* h) {
    return h ? h->error.c_str() : "no handle";
}

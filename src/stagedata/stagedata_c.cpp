#include "lumen/stagedata/stagedata_c.h"
#include "lumen/stagedata/stagedata.hpp"
#include <algorithm>
#include <cstdint>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
using namespace lumen::stagedata;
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
                  : i == 2 ? EntryKind::Template : EntryKind::Plot;
}
int idx_of(EntryKind k) {
    return k == EntryKind::Preset ? 1 : k == EntryKind::Template ? 2 : 0;
}
const char* kind_text(EntryKind k) {
    return k == EntryKind::Preset ? "preset"
           : k == EntryKind::Template ? "template" : "plot";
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
bool dbl(const std::string& t, double& v) {
    try { std::size_t used = 0; v = std::stod(t, &used);
          return used == t.size(); } catch (...) { return false; }
}
bool u64(const std::string& t, std::uint64_t& v) {
    try { std::size_t used = 0; v = std::stoull(t, &used);
          return used == t.size(); } catch (...) { return false; }
}
Fixture fixture(const char* id, const char* name, const char* tpl,
                const char* type, std::uint16_t address, double x,
                double y) {
    Fixture f;
    f.id = id; f.name = name; f.template_id = tpl; f.type = type;
    f.universe = 1; f.address = address; f.x_mm = x; f.y_mm = y;
    return f;
}
StagePlotRegistry seed() {
    StagePlotRegistry r;
    FixtureTemplate wash;
    wash.id = "wash-template"; wash.name = "Wash LED"; wash.type = "wash";
    wash.channels = 16; wash.width_mm = 300; wash.height_mm = 300;
    wash.tags = {"show"}; wash.favorite = true;
    (void)r.set_template(wash);
    FixtureTemplate beam;
    beam.id = "beam-template"; beam.name = "Beam"; beam.type = "beam";
    beam.channels = 14; beam.width_mm = 350; beam.height_mm = 350;
    beam.locked = true; beam.tags = {"beam"};
    beam.note = "locked seed";
    (void)r.set_template(beam);
    StagePlot main_plot;
    main_plot.id = "main-stage"; main_plot.name = "Main Stage";
    main_plot.width_mm = 12000; main_plot.height_mm = 8000;
    main_plot.fixtures = {
        fixture("f1", "Wash Left", "wash-template", "wash", 1, 2000, 2000),
        fixture("f2", "Wash Right", "wash-template", "wash", 17, 10000, 2000),
        fixture("f3", "Beam Center", "beam-template", "beam", 33, 6000, 5000),
    };
    main_plot.tags = {"concert", "show"};
    main_plot.note = "seed demo";
    main_plot.favorite = true;
    (void)r.set_plot(main_plot);
    StagePlot club;
    club.id = "small-club"; club.name = "Small Club";
    club.width_mm = 8000; club.height_mm = 6000;
    club.fixtures = {
        fixture("c1", "Club Wash", "wash-template", "wash", 1, 4000, 1500),
    };
    club.tags = {"club"};
    (void)r.set_plot(club);
    Preset front;
    front.id = "front-wash"; front.name = "Front wash";
    front.fixtures = {main_plot.fixtures[0], main_plot.fixtures[1]};
    front.tags = {"show"}; front.favorite = true;
    (void)r.set_preset(front);
    Preset back;
    back.id = "back-beam"; back.name = "Back beam";
    back.fixtures = {main_plot.fixtures[2]};
    (void)r.set_preset(back);
    r.set_order(registry_order(r));
    return r;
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
struct lumen_stagedata {
    StagePlotRegistry reg = seed();
    std::string title = "Seed Demo Stage (etichettato)";
    std::string error, query_text, query_tags_csv, batch_op;
    std::string proposal_preview, report_text, status_text;
    SearchQuery query;
    BatchResult batch;
    ImportResult import_result;
    PlotProposal proposal;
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
std::string snapshot_encode(const lumen_stagedata& h) {
    auto encoded = encode_registry(h.reg);
    if (!encoded) return {};
    std::ostringstream out;
    out << *encoded.value << "\nLUMEN-SD-HANDLE 1\ntitle ";
    write_len(out, h.title);
    out << "\nteach " << h.teach.accepted << ' ' << h.teach.rejected
        << ' ' << h.teach.edited << ' '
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
bool snapshot_decode(lumen_stagedata& h, const std::string& data,
                     std::string& error) {
    const std::string marker = "\nLUMEN-SD-HANDLE 1\n";
    auto at = data.find(marker);
    TeachFeedback teach;
    std::vector<SavedSearch> saved;
    std::string title = h.title;
    auto decoded = decode_registry(
        at == std::string::npos ? data : data.substr(0, at));
    if (!decoded) { error = decoded.error; return false; }
    if (at != std::string::npos) {
        std::istringstream in(data.substr(at + marker.size()));
        std::string token; std::uint64_t count = 0;
        if (!(in >> token) || token != "title" || !read_len(in, title)) {
            error = "invalid title record"; return false;
        }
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
    h.reg = std::move(*decoded.value); h.teach = std::move(teach);
    h.saved = std::move(saved); h.title = std::move(title);
    return true;
}
} // namespace
int lumen_stagedata_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    auto reg = seed();
    auto encoded = encode_registry(reg);
    auto restored = encoded ? decode_registry(*encoded.value)
                            : Result<StagePlotRegistry>{};
    bool codec = restored &&
                 restored.value->plots().size() == reg.plots().size();
    std::size_t fixtures = 0;
    for (const auto& p : reg.plots()) fixtures += p.fixtures.size();
    auto hits = search_entries_ex(reg, SearchQuery{"wash"});
    out[0] = static_cast<double>(reg.templates().size());
    out[1] = static_cast<double>(reg.presets().size());
    out[2] = static_cast<double>(reg.plots().size());
    out[3] = static_cast<double>(fixtures);
    out[4] = static_cast<double>(hits.size());
    out[5] = encoded ? static_cast<double>(encoded.value->size()) : 0.0;
    out[6] = codec ? 1.0 : 0.0;
    return 7;
}
lumen_stagedata* lumen_stagedata_create(void) {
    return new lumen_stagedata();
}
void lumen_stagedata_destroy(lumen_stagedata* h) { delete h; }
int lumen_stagedata_set_plot(lumen_stagedata* h, const char* id,
                             const char* name, const char* body) {
    if (!h) return 0;
    auto parts = split(S(body), ';');
    double width = 0, height = 0;
    if ((parts.size() != 2U && parts.size() != 3U) ||
        !dbl(parts[0], width) || !dbl(parts[1], height)) {
        h->fail("plot body: width_mm;height_mm[;fixtureCount]");
        return 0;
    }
    return h->guard([&] {
        StagePlot plot;
        const auto* existing = h->reg.find_plot(S(id));
        if (existing) {
            if (existing->locked)
                throw std::invalid_argument("plot is locked: " + S(id));
            plot = *existing;
        }
        plot.id = S(id); plot.name = S(name);
        plot.width_mm = width; plot.height_mm = height;
        if (!valid(plot))
            throw std::invalid_argument("plot save refused (invalid)");
        if (!h->reg.set_plot(plot))
            throw std::invalid_argument("plot save refused");
        h->reg.set_order(registry_order(h->reg));
    }) ? 1 : 0;
}
int lumen_stagedata_remove_plot(lumen_stagedata* h, const char* id) {
    if (!h) return 0;
    return h->guard([&] { remove_entry(h->reg, EntryKind::Plot, S(id)); })
               ? 1 : 0;
}
int lumen_stagedata_set_preset(lumen_stagedata* h, const char* id,
                               const char* name, const char* body) {
    if (!h) return 0;
    std::uint64_t count = 0;
    if (!S(body).empty() && !u64(S(body), count)) {
        h->fail("preset body: fixtureCount");
        return 0;
    }
    return h->guard([&] {
        Preset preset;
        const auto* existing = h->reg.find_preset(S(id));
        if (existing) {
            if (existing->locked)
                throw std::invalid_argument("preset is locked: " + S(id));
            preset = *existing;
        }
        preset.id = S(id);
        preset.name = S(name).empty() ? S(id) : S(name);
        if (!valid(preset) || !h->reg.set_preset(preset))
            throw std::invalid_argument("preset save refused");
        h->reg.set_order(registry_order(h->reg));
    }) ? 1 : 0;
}
int lumen_stagedata_remove_preset(lumen_stagedata* h, const char* id) {
    if (!h) return 0;
    return h->guard([&] {
        remove_entry(h->reg, EntryKind::Preset, S(id)); }) ? 1 : 0;
}
int lumen_stagedata_set_template(lumen_stagedata* h, const char* id,
                                 const char* name, const char* body) {
    if (!h) return 0;
    auto parts = split(S(body), ';');
    std::uint64_t channels = 0;
    double width = 0, height = 0;
    if (parts.size() != 4U || parts[0].empty() ||
        !u64(parts[1], channels) || channels < 1 || channels > 512 ||
        !dbl(parts[2], width) || !dbl(parts[3], height)) {
        h->fail("template body: type;channels;width_mm;height_mm");
        return 0;
    }
    return h->guard([&] {
        FixtureTemplate tpl;
        const auto* existing = h->reg.find_template(S(id));
        if (existing) {
            if (existing->locked)
                throw std::invalid_argument("template is locked: " + S(id));
            tpl = *existing;
        }
        tpl.id = S(id);
        tpl.name = S(name).empty() ? S(id) : S(name);
        tpl.type = parts[0];
        tpl.channels = static_cast<std::uint16_t>(channels);
        tpl.width_mm = width; tpl.height_mm = height;
        if (!valid(tpl) || !h->reg.set_template(tpl))
            throw std::invalid_argument("template save refused");
        h->reg.set_order(registry_order(h->reg));
    }) ? 1 : 0;
}
int lumen_stagedata_remove_template(lumen_stagedata* h, const char* id) {
    if (!h) return 0;
    return h->guard([&] {
        remove_entry(h->reg, EntryKind::Template, S(id)); }) ? 1 : 0;
}
int lumen_stagedata_set_title(lumen_stagedata* h, const char* title) {
    if (!h) return 0;
    if (S(title).empty()) { h->fail("title must not be empty"); return 0; }
    h->title = S(title); return h->ok() ? 1 : 0;
}
int lumen_stagedata_import_document(lumen_stagedata* h,
                                    const char* encoded) {
    if (!h) return 0;
    auto decoded = decode_registry(S(encoded));
    if (!decoded) {
        h->fail("import refused: " + decoded.error); return 0;
    }
    h->reg = std::move(*decoded.value);
    h->proposal = PlotProposal{};
    return h->ok() ? 1 : 0;
}
int lumen_stagedata_search_filters(lumen_stagedata* h,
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
    return h->guard([&] { (void)search_entries_ex(h->reg, h->query); })
               ? 1 : 0;
}
int lumen_stagedata_search(lumen_stagedata* h, const char* text,
                           int kind_idx, int sort_idx) {
    return lumen_stagedata_search_filters(h, text, kind_idx, sort_idx,
                                          "", 0, 0);
}
int lumen_stagedata_state_json(const lumen_stagedata* h, char* out,
                               int cap) {
    if (!h) return 0;
    const auto& reg = h->reg;
    auto summary = stats(reg);
    std::vector<SearchEntry> entries;
    try { entries = search_entries_ex(reg, h->query); } catch (...) {}
    auto order = registry_order(reg);
    auto encoded = encode_registry(reg);
    bool codec_ok = encoded && decode_registry(*encoded.value);
    std::ostringstream j;
    j << "{\"title\":\"" << esc(h->title)
      << "\",\"plotCount\":" << reg.plots().size()
      << ",\"presetCount\":" << reg.presets().size()
      << ",\"templateCount\":" << reg.templates().size()
      << ",\"fixtureCount\":" << summary.fixtures
      << ",\"entryCount\":"
      << reg.plots().size() + reg.presets().size() + reg.templates().size()
      << ",\"shownEntries\":" << entries.size()
      << ",\"lockedCount\":" << summary.locked
      << ",\"favoriteCount\":" << summary.favorites
      << ",\"issueCount\":" << summary.issue_count
      << ",\"docBytes\":" << (encoded ? encoded.value->size() : 0)
      << ",\"codecOk\":" << (codec_ok ? "true" : "false")
      << ",\"outputBlocked\":true,\"txOff\":true,\"entries\":[";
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
      << esc(h->proposal.plot.id) << "\",\"score\":" << h->proposal.score
      << ",\"detailText\":\""
      << esc(h->proposal.valid ? preview_plot(reg, h->proposal.plot) : "")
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
int lumen_stagedata_encode(const lumen_stagedata* h, char* out,
                           int cap) {
    if (!h) return 0;
    auto text = snapshot_encode(*h);
    return !text.empty() && write_out(text, out, cap) ? 1 : 0;
}
int lumen_stagedata_decode(lumen_stagedata* h, const char* data) {
    if (!h) return 0;
    std::string error;
    if (!snapshot_decode(*h, S(data), error)) {
        h->fail("decode refused: " + error); return 0;
    }
    return h->ok() ? 1 : 0;
}
int lumen_stagedata_request_output(lumen_stagedata* h, int enabled) {
    if (!h) return 0;
    if (enabled) {
        h->fail("output interlock: enabling output refused, "
                "model only, TX OFF");
        return 0;
    }
    return h->ok() ? 1 : 0;
}
#define GUARD1(expr) \
    if (!h) return 0; \
    return h->guard([&] { expr; }) ? 1 : 0
int lumen_stagedata_set_locked(lumen_stagedata* h, int kind_idx,
                               const char* name, int value) {
    GUARD1(set_locked(h->reg, kind_of(kind_idx), S(name), value != 0));
}
int lumen_stagedata_set_favorite(lumen_stagedata* h, int kind_idx,
                                 const char* name, int value) {
    GUARD1(set_favorite(h->reg, kind_of(kind_idx), S(name),
                        value != 0));
}
int lumen_stagedata_set_note(lumen_stagedata* h, int kind_idx,
                             const char* name, const char* note) {
    GUARD1(set_note(h->reg, kind_of(kind_idx), S(name), S(note)));
}
int lumen_stagedata_set_tags(lumen_stagedata* h, int kind_idx,
                             const char* name, const char* tags_csv) {
    GUARD1(set_tags(h->reg, kind_of(kind_idx), S(name),
                    csv(S(tags_csv))));
}
int lumen_stagedata_move_entry(lumen_stagedata* h, int kind_idx,
                               const char* name, int new_index) {
    if (!h || new_index < 0) return 0;
    GUARD1(move_entry(h->reg, kind_of(kind_idx), S(name),
                      static_cast<std::size_t>(new_index)));
}
int lumen_stagedata_rename_entry(lumen_stagedata* h, int kind_idx,
                                 const char* name,
                                 const char* new_name) {
    GUARD1(rename_entry(h->reg, kind_of(kind_idx), S(name),
                        S(new_name)));
}
int lumen_stagedata_duplicate_entry(lumen_stagedata* h, int kind_idx,
                                    const char* name,
                                    const char* new_name) {
    GUARD1(duplicate_entry(h->reg, kind_of(kind_idx), S(name),
                           S(new_name)));
}
int lumen_stagedata_add_preset_from_plot(lumen_stagedata* h,
                                         const char* plot_id,
                                         const char* new_id) {
    GUARD1(add_preset_from_plot(h->reg, S(plot_id), S(new_id)));
}
int lumen_stagedata_add_template_from_fixture(lumen_stagedata* h,
                                              const char* plot_id,
                                              const char* fixture_id,
                                              const char* new_id) {
    GUARD1(add_template_from_fixture(h->reg, S(plot_id), S(fixture_id),
                                     S(new_id)));
}
int lumen_stagedata_instantiate_preset(lumen_stagedata* h,
                                       const char* plot_id,
                                       const char* preset_id) {
    GUARD1(instantiate_preset(h->reg, S(plot_id), S(preset_id));
           h->status_text =
               "preset instantiated on plot (model only, TX OFF)");
}
int lumen_stagedata_batch(lumen_stagedata* h, const char* op,
                          const char* ids_csv,
                          const char* value_text, int value_int) {
    GUARD1(h->batch = batch_entries(h->reg, csv(S(ids_csv)), S(op),
                                    S(value_text), value_int);
           h->batch_op = S(op));
}
int lumen_stagedata_report(lumen_stagedata* h, int format_idx) {
    GUARD1(h->report_text = report(h->reg, format_idx));
}
int lumen_stagedata_import_policy(lumen_stagedata* h, const char* data,
                                  int policy_idx) {
    if (!h) return 0;
    if (policy_idx < 0 || policy_idx > 3) {
        h->fail("unknown import policy"); return 0;
    }
    GUARD1(h->import_result = import_policy(
               h->reg, S(data),
               static_cast<ImportPolicy>(policy_idx)));
}
#undef GUARD1
int lumen_stagedata_save_search(lumen_stagedata* h, const char* name) {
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
int lumen_stagedata_apply_saved_search(lumen_stagedata* h,
                                       const char* name) {
    if (!h) return 0;
    for (auto& e : h->saved)
        if (e.name == S(name))
            return lumen_stagedata_search_filters(
                h, e.text.c_str(), e.kind_idx, e.sort_idx,
                e.tags_csv.c_str(), e.favorites_only ? 1 : 0,
                e.locked_only ? 1 : 0);
    h->fail("saved search not found: " + S(name)); return 0;
}
int lumen_stagedata_delete_saved_search(lumen_stagedata* h,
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
int lumen_stagedata_propose(lumen_stagedata* h, const char* purpose,
                            const char* tags_csv, int favorite) {
    if (!h) return 0;
    PlotRequest request;
    request.purpose = S(purpose);
    request.tags = csv(S(tags_csv));
    request.favorite = favorite != 0;
    return h->guard([&] {
        h->proposal = propose_plot(h->reg, request, h->teach);
        h->proposal_preview = preview_plot(h->reg, h->proposal.plot);
        if (!h->proposal.valid)
            throw std::invalid_argument("AI proposal invalid");
    }) ? 1 : 0;
}
static bool proposal_named(lumen_stagedata* h, const char* name) {
    if (!h->proposal.valid) { h->fail("no AI proposal"); return false; }
    if (!S(name).empty() && S(name) != h->proposal.plot.id) {
        h->fail("proposal name mismatch"); return false;
    }
    return true;
}
int lumen_stagedata_preview_proposal(lumen_stagedata* h,
                                     const char* name) {
    if (!h || !proposal_named(h, name)) return 0;
    h->proposal_preview = preview_plot(h->reg, h->proposal.plot);
    return h->ok() ? 1 : 0;
}
int lumen_stagedata_apply_proposal(lumen_stagedata* h,
                                   const char* name) {
    if (!h || !proposal_named(h, name)) return 0;
    return h->guard([&] {
        if (!valid(h->proposal.plot))
            throw std::invalid_argument("AI apply refused: invalid plot");
        if (h->reg.find_plot(h->proposal.plot.id))
            throw std::invalid_argument(
                "AI apply refused: plot id exists");
        if (!h->reg.set_plot(h->proposal.plot))
            throw std::invalid_argument("AI apply refused");
        h->reg.set_order(registry_order(h->reg));
        h->status_text = "AI plot applied as undoable intent "
                         "(model only, output blocked, TX OFF)";
    }) ? 1 : 0;
}
int lumen_stagedata_teach(lumen_stagedata* h, int mode) {
    if (!h || !h->proposal.valid) {
        if (h) h->fail("no AI proposal for teach feedback");
        return 0;
    }
    if (mode == 0) ++h->teach.accepted;
    else if (mode == 1) {
        ++h->teach.rejected;
        auto sig = plot_signature(h->proposal.plot);
        if (std::find(h->teach.rejected_signatures.begin(),
                      h->teach.rejected_signatures.end(), sig) ==
            h->teach.rejected_signatures.end())
            h->teach.rejected_signatures.push_back(sig);
    } else if (mode == 2) ++h->teach.edited;
    else { h->fail("unknown teach mode"); return 0; }
    return h->ok() ? 1 : 0;
}
int lumen_stagedata_export_data(const lumen_stagedata* h, char* out,
                                int cap) {
    if (!h) return 0;
    auto encoded = encode_registry(h->reg);
    return encoded && write_out(*encoded.value, out, cap) ? 1 : 0;
}
const char* lumen_stagedata_last_error(const lumen_stagedata* h) {
    return h ? h->error.c_str() : "no handle";
}

#include "lumen/fx2/fxedit_depth_c.h"
#include "lumen/fx2/fxedit_depth.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
using namespace lumen::fx2::fxedit;
struct lumen_fxedit {
    Library lib; std::string error;
    std::vector<Preset> hits; bool searched = false;
    BatchResult batch{}; bool has_batch = false;
    ImportResult import{}; bool has_import = false;
    std::string report; std::string preview;
    PresetProposal proposal{}; bool has_proposal = false;
    TeachFeedback teach{};
    struct Saved { std::string text; int wave = -1; std::string tag;
                   int sort = 0; bool desc = false; bool fav = false; bool locked = false; };
    std::map<std::string, Saved> saved;
    Saved last_search{};
};
namespace {
std::string S(const char* s) { return s ? s : ""; }
std::vector<std::string> csv(const char* s) { std::vector<std::string> o;
    std::string v = S(s); std::size_t b = 0;
    while (b <= v.size()) { auto p = v.find(',', b);
        auto t = v.substr(b, p == std::string::npos ? p : p - b);
        if (!t.empty()) o.push_back(t);
        if (p == std::string::npos) break;
        b = p + 1; } return o; }
int done(lumen_fxedit* h, bool ok) { if (ok) h->error.clear(); return ok ? 1 : 0; }
std::string jesc(const std::string& s) { std::string o;
    for (char c : s) { if (c == '"') o += "\\\""; else if (c == '\\') o += "\\\\";
        else if (c == '\n') o += "\\n"; else if ((unsigned char)c < 0x20) o += ' ';
        else o += c; } return o; }
std::string num(double v) { char b[32]; std::snprintf(b, sizeof b, "%.6g", v); return b; }
std::string tags_json(const std::vector<std::string>& t) { std::string o = "[";
    for (std::size_t i = 0; i < t.size(); ++i) o += (i ? "," : "") + std::string("\"") + jesc(t[i]) + "\"";
    return o + "]"; }
std::string preset_json(const Preset& p) {
    return "{\"id\":\"" + jesc(p.id) + "\",\"name\":\"" + jesc(p.name)
        + "\",\"wave\":" + std::to_string(p.wave) + ",\"speedHz\":" + num(p.speed_hz)
        + ",\"size\":" + num(p.size) + ",\"spread\":" + num(p.spread)
        + ",\"low\":" + num(p.low) + ",\"high\":" + num(p.high)
        + ",\"tags\":" + tags_json(p.tags)
        + ",\"locked\":" + (p.locked ? "true" : "false")
        + ",\"favorite\":" + (p.favorite ? "true" : "false")
        + ",\"note\":\"" + jesc(p.note) + "\"}"; }
int write_buf(const std::string& s, char* out, int cap) {
    if (!out || cap <= 0 || int(s.size()) + 1 > cap) return 0;
    std::memcpy(out, s.c_str(), s.size() + 1); return 1; }
void run_search(lumen_fxedit* h, const lumen_fxedit::Saved& q) {
    PresetFilter f; f.text = q.text; f.wave = q.wave; f.tag = q.tag;
    f.favorites_only = q.fav; f.locked_only = q.locked;
    auto sort = q.sort >= 0 && q.sort <= 5 ? PresetSort(q.sort) : PresetSort::id;
    h->hits = h->lib.search(f, sort, !q.desc); h->searched = true; h->last_search = q; }
void seed(lumen_fxedit* h) {
    auto add = [&](Preset p) { std::string e; h->lib.put_preset(p, &e); };
    Preset a; a.id = "factory-wave"; a.name = "Factory Wave"; a.wave = 0; a.speed_hz = 0.5;
    a.tags = {"factory", "wave"}; a.locked = true; a.favorite = true; a.note = "seed demo etichettato";
    add(a);
    Preset b; b.id = "factory-chase"; b.name = "Factory Chase"; b.wave = 2; b.speed_hz = 1.0;
    b.tags = {"factory", "chase"}; b.locked = true; add(b);
    Preset c; c.id = "wash-lento"; c.name = "Wash lento"; c.wave = 1; c.speed_hz = 0.2;
    c.size = 0.7; c.low = 0.15; c.high = 0.95; c.tags = {"wash", "colore"}; c.favorite = true; add(c);
    Preset d; d.id = "pulse-beat"; d.name = "Pulse beat"; d.wave = 5; d.speed_hz = 1.0;
    d.size = 0.9; d.spread = 0.5; d.low = 0.1; d.tags = {"pulse", "ritmo"}; add(d);
    Preset e; e.id = "sweep-pan"; e.name = "Sweep pan"; e.wave = 0; e.speed_hz = 0.25;
    e.size = 0.8; e.low = 0.2; e.high = 0.8; e.tags = {"movimento"}; add(e);
    Preset f; f.id = "teatro-calmo"; f.name = "Teatro calmo"; f.wave = 0; f.speed_hz = 0.12;
    f.size = 0.5; f.spread = 0.6; f.low = 0.3; f.high = 0.85; f.tags = {"teatro"}; add(f);
    std::string err;
    h->lib.put_template({"tpl-chase", "Template chase", 2, 1.0, 1.0, 1.0, 0.0, 1.0, {"chase"}}, &err);
    h->lib.put_template({"tpl-wash", "Template wash", 1, 0.2, 0.7, 1.0, 0.15, 0.95, {"wash"}}, &err);
    h->lib.put_template({"tpl-pulse", "Template pulse", 5, 1.0, 0.9, 0.5, 0.1, 1.0, {"pulse"}}, &err);
}
} // namespace
extern "C" {
lumen_fxedit* lumen_fxedit_create(void) { auto* h = new lumen_fxedit(); seed(h); return h; }
void lumen_fxedit_destroy(lumen_fxedit* h) { delete h; }
const char* lumen_fxedit_last_error(const lumen_fxedit* h) { return h ? h->error.c_str() : "handle nullo"; }
int lumen_fxedit_set_preset(lumen_fxedit* h, const char* id, const char* name, int wave,
                            double sp, double sz, double spr, double lo, double hi, const char* tags) {
    if (!h) return 0;
    Preset p; p.id = S(id); p.name = S(name); p.wave = wave;
    p.speed_hz = sp; p.size = sz; p.spread = spr; p.low = lo; p.high = hi; p.tags = csv(tags);
    auto old = h->lib.find_preset(p.id);
    if (old) { p.locked = old->locked; p.favorite = old->favorite; p.note = old->note; }
    return done(h, h->lib.put_preset(p, &h->error)); }
int lumen_fxedit_remove_preset(lumen_fxedit* h, const char* id) {
    return h ? done(h, h->lib.erase_preset(S(id), &h->error)) : 0; }
int lumen_fxedit_set_template(lumen_fxedit* h, const char* id, const char* name, int wave,
                              double sp, double sz, double spr, double lo, double hi, const char* tags) {
    if (!h) return 0;
    return done(h, h->lib.put_template({S(id), S(name), wave, sp, sz, spr, lo, hi, csv(tags)}, &h->error)); }
int lumen_fxedit_remove_template(lumen_fxedit* h, const char* id) {
    return h ? done(h, h->lib.erase_template(S(id), &h->error)) : 0; }
int lumen_fxedit_apply_template(lumen_fxedit* h, const char* pid, const char* tid) {
    return h ? done(h, h->lib.apply_template(S(pid), S(tid), &h->error)) : 0; }
int lumen_fxedit_preview_preset_codec(lumen_fxedit* h, const char* pid) {
    if (!h) return 0;
    auto p = h->lib.find_preset(S(pid));
    if (!p) { h->error = "preset non trovato: " + S(pid); return 0; }
    auto back = Library::decode_preset(Library::encode_preset(*p), &h->error);
    if (!back || !(*back == *p)) { if (h->error.empty()) h->error = "round-trip codec fallito"; return 0; }
    h->preview = preview_preset(h->lib, *p) + "; codec round-trip ok";
    return done(h, true); }
int lumen_fxedit_import_data(lumen_fxedit* h, const char* encoded) {
    return h ? done(h, h->lib.import_data(S(encoded), &h->error)) : 0; }
int lumen_fxedit_search(lumen_fxedit* h, const char* text, int wave, const char* tag,
                        int sort_idx, int descending) {
    return lumen_fxedit_search_filters(h, text, wave, tag, sort_idx, descending, 0, 0); }
int lumen_fxedit_search_filters(lumen_fxedit* h, const char* text, int wave, const char* tag,
                                int sort_idx, int descending, int fav, int locked) {
    if (!h) return 0;
    lumen_fxedit::Saved q; q.text = S(text); q.wave = wave; q.tag = S(tag);
    q.sort = sort_idx; q.desc = descending != 0; q.fav = fav != 0; q.locked = locked != 0;
    run_search(h, q); return done(h, true); }
int lumen_fxedit_set_locked(lumen_fxedit* h, const char* id, int v) {
    return h ? done(h, h->lib.set_locked(S(id), v != 0, &h->error)) : 0; }
int lumen_fxedit_set_favorite(lumen_fxedit* h, const char* id, int v) {
    return h ? done(h, h->lib.set_favorite(S(id), v != 0, &h->error)) : 0; }
int lumen_fxedit_set_note(lumen_fxedit* h, const char* id, const char* note) {
    return h ? done(h, h->lib.set_note(S(id), S(note), &h->error)) : 0; }
int lumen_fxedit_move_preset(lumen_fxedit* h, const char* id, int idx) {
    return h && idx >= 0 ? done(h, h->lib.move(S(id), std::size_t(idx), &h->error)) : 0; }
int lumen_fxedit_rename_preset(lumen_fxedit* h, const char* id, const char* nid) {
    return h ? done(h, h->lib.rename_id(S(id), S(nid), &h->error)) : 0; }
int lumen_fxedit_duplicate_preset(lumen_fxedit* h, const char* id, const char* nid) {
    return h ? done(h, h->lib.duplicate(S(id), S(nid), &h->error).has_value()) : 0; }
int lumen_fxedit_batch(lumen_fxedit* h, const char* op, const char* ids,
                       const char* value_text, int value_int) {
    if (!h) return 0;
    h->batch = h->lib.batch(csv(ids), S(op), S(value_text), value_int, &h->error);
    h->has_batch = h->batch.valid; return done(h, h->batch.valid); }
int lumen_fxedit_report(lumen_fxedit* h, int format_idx) {
    if (!h) return 0;
    auto r = h->lib.report(format_idx, &h->error);
    if (!r) return 0;
    h->report = *r; return done(h, true); }
int lumen_fxedit_import_policy(lumen_fxedit* h, const char* encoded, int policy_idx) {
    if (!h || policy_idx < 0 || policy_idx > 3) { if (h) h->error = "policy import non valida"; return 0; }
    bool ok = h->lib.import_policy(S(encoded), ImportPolicy(policy_idx), &h->import, &h->error);
    h->has_import = ok; return done(h, ok); }
int lumen_fxedit_add_template_from_preset(lumen_fxedit* h, const char* tid,
                                          const char* name, const char* pid) {
    return h ? done(h, h->lib.add_template_from_preset(S(tid), S(name), S(pid), &h->error)) : 0; }
int lumen_fxedit_rename_template(lumen_fxedit* h, const char* tid, const char* name) {
    return h ? done(h, h->lib.rename_template(S(tid), S(name), &h->error)) : 0; }
int lumen_fxedit_instantiate_template(lumen_fxedit* h, const char* tid,
                                      const char* pid, const char* name) {
    return h ? done(h, h->lib.instantiate_template(S(tid), S(pid), S(name), nullptr, &h->error)) : 0; }
int lumen_fxedit_save_search(lumen_fxedit* h, const char* name) {
    if (!h || S(name).empty()) { if (h) h->error = "nome ricerca salvata vuoto"; return 0; }
    h->saved[S(name)] = h->last_search; return done(h, true); }
int lumen_fxedit_apply_saved_search(lumen_fxedit* h, const char* name) {
    if (!h) return 0;
    auto it = h->saved.find(S(name));
    if (it == h->saved.end()) { h->error = "ricerca salvata non trovata: " + S(name); return 0; }
    run_search(h, it->second); return done(h, true); }
int lumen_fxedit_delete_saved_search(lumen_fxedit* h, const char* name) {
    if (!h || !h->saved.erase(S(name))) { if (h) h->error = "ricerca salvata non trovata: " + S(name); return 0; }
    return done(h, true); }
int lumen_fxedit_propose(lumen_fxedit* h, const char* purpose, const char* tags,
                         int favorite, int energy) {
    if (!h) return 0;
    PresetRequest r; r.purpose = S(purpose); r.tags = csv(tags);
    r.favorite = favorite != 0; r.energy = energy;
    h->proposal = propose_preset(h->lib, r, h->teach); h->has_proposal = true;
    h->preview = preview_preset(h->lib, h->proposal.preset);
    if (!h->proposal.valid) { h->error = h->proposal.explain; return 0; }
    return done(h, true); }
int lumen_fxedit_preview_proposal(lumen_fxedit* h, const char* preset_id) {
    if (!h) return 0;
    if (h->has_proposal && (S(preset_id).empty() || S(preset_id) == h->proposal.preset.id)) {
        h->preview = preview_preset(h->lib, h->proposal.preset); return done(h, true); }
    return lumen_fxedit_preview_preset_codec(h, preset_id); }
int lumen_fxedit_apply_proposal(lumen_fxedit* h, const char* preset_id) {
    if (!h || !h->has_proposal) { if (h) h->error = "nessuna proposta AI da applicare"; return 0; }
    Preset p = h->proposal.preset;
    if (!S(preset_id).empty()) p.id = S(preset_id);
    // Validated undoable intent at bridge; insert only, draft load
    // and any output remain separate explicit intents (TX OFF).
    if (!h->lib.put_preset(p, &h->error)) return 0;
    h->has_proposal = false; return done(h, true); }
int lumen_fxedit_teach(lumen_fxedit* h, int mode) {
    if (!h || mode < 0 || mode > 2) { if (h) h->error = "modo teach non valido 0..2"; return 0; }
    if (mode == 0) ++h->teach.accepted;
    else if (mode == 2) ++h->teach.edited;
    else { ++h->teach.rejected;
        if (h->has_proposal) h->teach.rejected_signatures.push_back(preset_signature(h->proposal.preset));
        h->has_proposal = false; }
    return done(h, true); }
int lumen_fxedit_export_data(const lumen_fxedit* h, char* out, int cap) {
    return h ? write_buf(h->lib.export_data(), out, cap) : 0; }
int lumen_fxedit_encode(const lumen_fxedit* h, char* out, int cap) {
    if (!h) return 0;
    std::string s = "LUMEN-FXEDIT-SNAPSHOT-1\n" + h->lib.export_data();
    s += "teach\t" + std::to_string(h->teach.accepted) + "\t" + std::to_string(h->teach.rejected)
       + "\t" + std::to_string(h->teach.edited) + "\n";
    for (auto& sig : h->teach.rejected_signatures) s += "rejected\t" + sig + "\n";
    for (auto& [name, q] : h->saved)
        s += "saved\t" + name + "\t" + q.text + "\t" + std::to_string(q.wave) + "\t" + q.tag
           + "\t" + std::to_string(q.sort) + "\t" + (q.desc ? "1" : "0") + "\t"
           + (q.fav ? "1" : "0") + "\t" + (q.locked ? "1" : "0") + "\n";
    return write_buf(s, out, cap); }
int lumen_fxedit_decode(lumen_fxedit* h, const char* data) {
    if (!h) return 0;
    std::string s = S(data);
    const std::string snap = "LUMEN-FXEDIT-SNAPSHOT-1\n";
    if (s.rfind(snap, 0) != 0) return done(h, h->lib.import_data(s, &h->error));
    std::string rest = s.substr(snap.size());
    // Codec block ends where snapshot-only lines begin.
    std::size_t cut = rest.size();
    for (const char* mark : {"\nteach\t", "\nrejected\t", "\nsaved\t"}) {
        auto p = rest.find(mark); if (p != std::string::npos) cut = std::min(cut, p + 1); }
    Library lib;
    if (!lib.import_data(rest.substr(0, cut), &h->error)) return 0;
    TeachFeedback teach; std::map<std::string, lumen_fxedit::Saved> saved;
    std::size_t b = cut;
    while (b < rest.size()) { auto p = rest.find('\n', b);
        std::string line = rest.substr(b, p == std::string::npos ? p : p - b);
        b = p == std::string::npos ? rest.size() : p + 1;
        if (line.empty()) continue;
        std::vector<std::string> f; std::size_t fb = 0;
        while (true) { auto fp = line.find('\t', fb);
            f.push_back(line.substr(fb, fp == std::string::npos ? fp : fp - fb));
            if (fp == std::string::npos) break;
            fb = fp + 1; }
        try {
            if (f[0] == "teach" && f.size() == 4) { teach.accepted = std::stoul(f[1]);
                teach.rejected = std::stoul(f[2]); teach.edited = std::stoul(f[3]); }
            else if (f[0] == "rejected" && f.size() == 2) teach.rejected_signatures.push_back(f[1]);
            else if (f[0] == "saved" && f.size() == 9) { lumen_fxedit::Saved q;
                q.text = f[2]; q.wave = std::stoi(f[3]); q.tag = f[4]; q.sort = std::stoi(f[5]);
                q.desc = f[6] == "1"; q.fav = f[7] == "1"; q.locked = f[8] == "1";
                saved[f[1]] = q; }
            else { h->error = "riga snapshot fxedit non valida"; return 0; }
        } catch (...) { h->error = "snapshot fxedit corrotto"; return 0; } }
    h->lib = std::move(lib); h->teach = teach; h->saved = saved;
    h->has_proposal = false; h->searched = false; h->hits.clear();
    return done(h, true); }
int lumen_fxedit_state_json(const lumen_fxedit* h, char* out, int cap) {
    if (!h) return 0;
    auto shown = h->searched ? h->hits : h->lib.presets();
    auto st = h->lib.stats();
    std::string o = "{\"presetCount\":" + std::to_string(st.presets)
        + ",\"templateCount\":" + std::to_string(st.templates)
        + ",\"lockedCount\":" + std::to_string(st.locked)
        + ",\"favoriteCount\":" + std::to_string(st.favorites)
        + ",\"issueCount\":" + std::to_string(st.issue_count)
        + ",\"shownPresets\":" + std::to_string(shown.size())
        + ",\"outputBlocked\":true,\"presets\":[";
    for (std::size_t i = 0; i < shown.size(); ++i) o += (i ? "," : "") + preset_json(shown[i]);
    o += "],\"templates\":[";
    auto tpls = h->lib.templates();
    for (std::size_t i = 0; i < tpls.size(); ++i) { auto& t = tpls[i];
        Preset p; p.id = t.id; p.name = t.name; p.wave = t.wave; p.speed_hz = t.speed_hz;
        p.size = t.size; p.spread = t.spread; p.low = t.low; p.high = t.high; p.tags = t.tags;
        o += (i ? "," : "") + preset_json(p); }
    o += "],\"registryOrder\":[";
    auto order = h->lib.registry_order();
    for (std::size_t i = 0; i < order.size(); ++i) o += (i ? "," : "") + std::string("\"") + jesc(order[i]) + "\"";
    o += "],\"diagnostics\":[";
    for (std::size_t i = 0; i < st.diagnostics.size(); ++i)
        o += (i ? "," : "") + std::string("\"") + jesc(st.diagnostics[i]) + "\"";
    o += "],\"savedSearches\":[";
    bool first = true;
    for (auto& [name, q] : h->saved) { (void)q;
        o += (first ? "" : ",") + std::string("\"") + jesc(name) + "\""; first = false; }
    o += "],\"batch\":";
    o += h->has_batch ? "{\"changed\":" + std::to_string(h->batch.changed)
        + ",\"locked\":" + std::to_string(h->batch.locked)
        + ",\"missing\":" + std::to_string(h->batch.missing)
        + ",\"skipped\":" + std::to_string(h->batch.skipped) + "}" : "{}";
    o += ",\"importResult\":";
    o += h->has_import ? "{\"added\":" + std::to_string(h->import.added)
        + ",\"replaced\":" + std::to_string(h->import.replaced)
        + ",\"renamed\":" + std::to_string(h->import.renamed)
        + ",\"skipped\":" + std::to_string(h->import.skipped) + "}" : "{}";
    o += ",\"proposal\":";
    o += h->has_proposal ? "{\"valid\":" + std::string(h->proposal.valid ? "true" : "false")
        + ",\"score\":" + std::to_string(h->proposal.score)
        + ",\"rationale\":\"" + jesc(h->proposal.rationale)
        + "\",\"explain\":\"" + jesc(h->proposal.explain)
        + "\",\"preset\":" + preset_json(h->proposal.preset) + "}" : "{}";
    o += ",\"preview\":\"" + jesc(h->preview) + "\",\"report\":\"" + jesc(h->report)
       + "\",\"teach\":{\"accepted\":" + std::to_string(h->teach.accepted)
       + ",\"rejected\":" + std::to_string(h->teach.rejected)
       + ",\"edited\":" + std::to_string(h->teach.edited) + "}}";
    return write_buf(o, out, cap); }
} // extern "C"

#include "lumen/selsync/seldepth_c.h"
#include "lumen/selsync/seldepth.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
using namespace lumen::seldepth;
struct lumen_seldepth {
    Registry lib; std::string error;
    std::vector<SelTransform> hits; bool searched = false;
    BatchResult batch{}; bool has_batch = false;
    ImportResult import{}; bool has_import = false;
    std::string report; std::string preview;
    Proposal proposal{}; bool has_proposal = false;
    TeachFeedback teach{};
    struct Saved { std::string text; int mode = -1; std::string tag;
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
int done(lumen_seldepth* h, bool ok) { if (ok) h->error.clear(); return ok ? 1 : 0; }
std::string jesc(const std::string& s) { std::string o;
    for (char c : s) { if (c == '"') o += "\\\""; else if (c == '\\') o += "\\\\";
        else if (c == '\n') o += "\\n"; else if ((unsigned char)c < 0x20) o += ' ';
        else o += c; } return o; }
std::string tags_json(const std::vector<std::string>& t) { std::string o = "[";
    for (std::size_t i = 0; i < t.size(); ++i) o += (i ? "," : "") + std::string("\"") + jesc(t[i]) + "\"";
    return o + "]"; }
std::string entry_json(const SelTransform& a) {
    return "{\"id\":\"" + jesc(a.id) + "\",\"name\":\"" + jesc(a.name)
        + "\",\"mode\":" + std::to_string(a.mode) + ",\"filter\":" + std::to_string(a.filter)
        + ",\"seed\":" + std::to_string(a.seed)
        + ",\"step\":" + std::to_string(a.step)
        + ",\"blocks\":" + std::to_string(a.blocks)
        + ",\"wings\":" + std::to_string(a.wings)
        + ",\"groups\":" + std::to_string(a.groups)
        + ",\"centre\":" + std::to_string(a.centre)
        + ",\"offset\":" + std::to_string(a.offset)
        + ",\"repeat\":" + std::to_string(a.repeat)
        + ",\"scope\":" + std::to_string(a.scope)
        + ",\"source\":" + std::to_string(a.source)
        + ",\"invert\":" + (a.invert ? "true" : "false")
        + ",\"mirror\":" + (a.mirror ? "true" : "false")
        + ",\"tags\":" + tags_json(a.tags)
        + ",\"locked\":" + (a.locked ? "true" : "false")
        + ",\"favorite\":" + (a.favorite ? "true" : "false")
        + ",\"note\":\"" + jesc(a.note) + "\"}"; }
int write_buf(const std::string& s, char* out, int cap) {
    if (!out || cap <= 0 || int(s.size()) + 1 > cap) return 0;
    std::memcpy(out, s.c_str(), s.size() + 1); return 1; }
void run_search(lumen_seldepth* h, const lumen_seldepth::Saved& q) {
    Filter f; f.text = q.text; f.mode = q.mode; f.tag = q.tag;
    f.favorites_only = q.fav; f.locked_only = q.locked;
    auto sort = q.sort >= 0 && q.sort <= 5 ? Sort(q.sort) : Sort::id;
    h->hits = h->lib.search(f, sort, !q.desc); h->searched = true; h->last_search = q; }
void seed(lumen_seldepth* h) {
    auto add = [&](SelTransform a) { std::string e; h->lib.put(a, &e); };
    SelTransform a; a.id="factory-original"; a.name="Factory Original"; a.mode=0;
    a.tags={"factory","original"}; a.locked=true; a.favorite=true;
    a.note="seed demo etichettato: ordine catturato"; add(a);
    SelTransform b; b.id="factory-fan"; b.name="Factory Fan"; b.mode=1; b.wings=2;
    b.mirror=true; b.tags={"factory","fan"}; b.locked=true; add(b);
    SelTransform c; c.id="wing-symmetric"; c.name="Wing Symmetric"; c.mode=2;
    c.blocks=2; c.wings=2; c.groups=2; c.mirror=true;
    c.tags={"wing","simmetrico"}; c.favorite=true; add(c);
    SelTransform d; d.id="shuffle-42"; d.name="Shuffle 42"; d.mode=3; d.seed=42;
    d.tags={"shuffle","seed"}; add(d);
    SelTransform e; e.id="odd-even-chase"; e.name="Odd Even Chase"; e.mode=5;
    e.filter=1; e.step=2; e.tags={"chase","dispari"}; add(e);
    SelTransform f; f.id="centre-out"; f.name="Centre Out"; f.mode=6;
    f.mirror=true; f.tags={"centro","fan"}; add(f);
    SelTransform g; g.id="grid-2x3"; g.name="Grid 2x3"; g.mode=9;
    g.blocks=2; g.wings=2; g.groups=3; g.mirror=true; g.source=1;
    g.tags={"griglia","selgrid"}; add(g);
    std::string err;
    h->lib.put_template({"tpl-fan","Template fan",1,0,0,1,1,2,0,1,0,1,0,0,false,true,{"fan"}}, &err);
    h->lib.put_template({"tpl-wing","Template wing",2,0,0,1,2,2,2,1,0,1,0,0,false,true,{"wing"}}, &err);
    h->lib.put_template({"tpl-shuffle","Template shuffle",3,0,42,1,1,1,0,1,0,1,0,0,false,false,{"shuffle"}}, &err);
}
} // namespace
extern "C" {
lumen_seldepth* lumen_seldepth_create(void) { auto* h = new lumen_seldepth(); seed(h); return h; }
void lumen_seldepth_destroy(lumen_seldepth* h) { delete h; }
const char* lumen_seldepth_last_error(const lumen_seldepth* h) { return h ? h->error.c_str() : "handle nullo"; }
int lumen_seldepth_set_entry(lumen_seldepth* h, const char* id, const char* name,
    int mode, int filter, int seed, int step, int blocks,
    int wings, int groups, int centre, int offset,
    int repeat, int scope, int source, int flags, const char* tags) {
    if (!h) return 0;
    SelTransform a; a.id=S(id); a.name=S(name); a.mode=mode; a.filter=filter;
    a.seed=seed; a.step=step; a.blocks=blocks;
    a.wings=wings; a.groups=groups; a.centre=centre;
    a.offset=offset; a.repeat=repeat;
    a.scope=scope; a.source=source;
    a.invert=(flags&1)!=0; a.mirror=(flags&2)!=0; a.tags=csv(tags);
    auto old=h->lib.find(a.id);
    if (old) { a.locked=old->locked; a.favorite=old->favorite; a.note=old->note; }
    return done(h, h->lib.put(a, &h->error)); }
int lumen_seldepth_remove_entry(lumen_seldepth* h, const char* id) {
    return h ? done(h, h->lib.erase(S(id), &h->error)) : 0; }
int lumen_seldepth_set_template(lumen_seldepth* h, const char* id, const char* name,
    int mode, int filter, int seed, int step, int blocks, int wings,
    int groups, int centre, int offset, int repeat, int scope,
    int source, int flags, const char* tags) {
    if (!h) return 0;
    return done(h, h->lib.put_template({S(id),S(name),mode,filter,seed,step,blocks,
        wings,groups,centre,offset,repeat,scope,
        source,(flags&1)!=0,(flags&2)!=0,csv(tags)}, &h->error)); }
int lumen_seldepth_remove_template(lumen_seldepth* h, const char* id) {
    return h ? done(h, h->lib.erase_template(S(id), &h->error)) : 0; }
int lumen_seldepth_apply_template(lumen_seldepth* h, const char* pid, const char* tid) {
    return h ? done(h, h->lib.apply_template(S(pid), S(tid), &h->error)) : 0; }
int lumen_seldepth_preview_entry_codec(lumen_seldepth* h, const char* pid) {
    if (!h) return 0;
    auto p = h->lib.find(S(pid));
    if (!p) { h->error = "entry non trovato: " + S(pid); return 0; }
    auto back = Registry::decode_entry(Registry::encode_entry(*p), &h->error);
    if (!back || !(*back == *p)) { if (h->error.empty()) h->error = "round-trip codec fallito"; return 0; }
    h->preview = preview(h->lib, *p) + "; codec round-trip ok";
    return done(h, true); }
int lumen_seldepth_import_data(lumen_seldepth* h, const char* encoded) {
    return h ? done(h, h->lib.import_data(S(encoded), &h->error)) : 0; }
int lumen_seldepth_search(lumen_seldepth* h, const char* text, int mode, const char* tag,
                        int sort_idx, int descending) {
    return lumen_seldepth_search_filters(h, text, mode, tag, sort_idx, descending, 0, 0); }
int lumen_seldepth_search_filters(lumen_seldepth* h, const char* text, int mode, const char* tag,
                                int sort_idx, int descending, int fav, int locked) {
    if (!h) return 0;
    lumen_seldepth::Saved q; q.text = S(text); q.mode = mode; q.tag = S(tag);
    q.sort = sort_idx; q.desc = descending != 0; q.fav = fav != 0; q.locked = locked != 0;
    run_search(h, q); return done(h, true); }
int lumen_seldepth_set_locked(lumen_seldepth* h, const char* id, int v) {
    return h ? done(h, h->lib.set_locked(S(id), v != 0, &h->error)) : 0; }
int lumen_seldepth_set_favorite(lumen_seldepth* h, const char* id, int v) {
    return h ? done(h, h->lib.set_favorite(S(id), v != 0, &h->error)) : 0; }
int lumen_seldepth_set_note(lumen_seldepth* h, const char* id, const char* note) {
    return h ? done(h, h->lib.set_note(S(id), S(note), &h->error)) : 0; }
int lumen_seldepth_move_entry(lumen_seldepth* h, const char* id, int idx) {
    return h && idx >= 0 ? done(h, h->lib.move(S(id), std::size_t(idx), &h->error)) : 0; }
int lumen_seldepth_rename_entry(lumen_seldepth* h, const char* id, const char* nid) {
    return h ? done(h, h->lib.rename_id(S(id), S(nid), &h->error)) : 0; }
int lumen_seldepth_duplicate_entry(lumen_seldepth* h, const char* id, const char* nid) {
    return h ? done(h, h->lib.duplicate(S(id), S(nid), &h->error).has_value()) : 0; }
int lumen_seldepth_batch(lumen_seldepth* h, const char* op, const char* ids,
                       const char* value_text, int value_int) {
    if (!h) return 0;
    h->batch = h->lib.batch(csv(ids), S(op), S(value_text), value_int, &h->error);
    h->has_batch = h->batch.valid; return done(h, h->batch.valid); }
int lumen_seldepth_report(lumen_seldepth* h, int format_idx) {
    if (!h) return 0;
    auto r = h->lib.report(format_idx, &h->error);
    if (!r) return 0;
    h->report = *r; return done(h, true); }
int lumen_seldepth_import_policy(lumen_seldepth* h, const char* encoded, int policy_idx) {
    if (!h || policy_idx < 0 || policy_idx > 3) { if (h) h->error = "policy import non valida"; return 0; }
    bool ok = h->lib.import_policy(S(encoded), ImportPolicy(policy_idx), &h->import, &h->error);
    h->has_import = ok; return done(h, ok); }
int lumen_seldepth_add_template_from(lumen_seldepth* h, const char* tid,
                                          const char* name, const char* pid) {
    return h ? done(h, h->lib.add_template_from(S(tid), S(name), S(pid), &h->error)) : 0; }
int lumen_seldepth_rename_template(lumen_seldepth* h, const char* tid, const char* name) {
    return h ? done(h, h->lib.rename_template(S(tid), S(name), &h->error)) : 0; }
int lumen_seldepth_instantiate_template(lumen_seldepth* h, const char* tid,
                                      const char* aid, const char* name,
                                      int mode, int seed, int filter) {
    return h ? done(h, h->lib.instantiate_template(S(tid), S(aid), S(name), mode, seed, filter, nullptr, &h->error)) : 0; }
int lumen_seldepth_save_search(lumen_seldepth* h, const char* name) {
    if (!h || S(name).empty()) { if (h) h->error = "nome ricerca salvata vuoto"; return 0; }
    h->saved[S(name)] = h->last_search; return done(h, true); }
int lumen_seldepth_apply_saved_search(lumen_seldepth* h, const char* name) {
    if (!h) return 0;
    auto it = h->saved.find(S(name));
    if (it == h->saved.end()) { h->error = "ricerca salvata non trovata: " + S(name); return 0; }
    run_search(h, it->second); return done(h, true); }
int lumen_seldepth_delete_saved_search(lumen_seldepth* h, const char* name) {
    if (!h || !h->saved.erase(S(name))) { if (h) h->error = "ricerca salvata non trovata: " + S(name); return 0; }
    return done(h, true); }
int lumen_seldepth_propose(lumen_seldepth* h, const char* purpose, const char* tags,
                         int favorite, int energy) {
    if (!h) return 0;
    Request r; r.purpose = S(purpose); r.tags = csv(tags);
    r.favorite = favorite != 0; r.energy = energy;
    h->proposal = propose(h->lib, r, h->teach); h->has_proposal = true;
    h->preview = preview(h->lib, h->proposal.entry);
    if (!h->proposal.valid) { h->error = h->proposal.explain; return 0; }
    return done(h, true); }
int lumen_seldepth_preview_proposal(lumen_seldepth* h, const char* entry_id) {
    if (!h) return 0;
    if (h->has_proposal && (S(entry_id).empty() || S(entry_id) == h->proposal.entry.id)) {
        h->preview = preview(h->lib, h->proposal.entry); return done(h, true); }
    return lumen_seldepth_preview_entry_codec(h, entry_id); }
int lumen_seldepth_apply_proposal(lumen_seldepth* h, const char* entry_id) {
    if (!h || !h->has_proposal) { if (h) h->error = "nessuna proposta AI da applicare"; return 0; }
    SelTransform p = h->proposal.entry;
    if (!S(entry_id).empty()) p.id = S(entry_id);
    // Validated undoable intent at bridge; insert only, live-engine
    // apply and any output remain separate explicit intents (TX OFF).
    if (!h->lib.put(p, &h->error)) return 0;
    h->has_proposal = false; return done(h, true); }
int lumen_seldepth_teach(lumen_seldepth* h, int mode) {
    if (!h || mode < 0 || mode > 2) { if (h) h->error = "modo teach non valido 0..2"; return 0; }
    if (mode == 0) ++h->teach.accepted;
    else if (mode == 2) ++h->teach.edited;
    else { ++h->teach.rejected;
        if (h->has_proposal) h->teach.rejected_signatures.push_back(signature(h->proposal.entry));
        h->has_proposal = false; }
    return done(h, true); }
int lumen_seldepth_export_data(const lumen_seldepth* h, char* out, int cap) {
    return h ? write_buf(h->lib.export_data(), out, cap) : 0; }
int lumen_seldepth_encode(const lumen_seldepth* h, char* out, int cap) {
    if (!h) return 0;
    std::string s = "LUMEN-SELDEPTH-SNAPSHOT-1\n" + h->lib.export_data();
    s += "teach\t" + std::to_string(h->teach.accepted) + "\t" + std::to_string(h->teach.rejected)
       + "\t" + std::to_string(h->teach.edited) + "\n";
    for (auto& sig : h->teach.rejected_signatures) s += "rejected\t" + sig + "\n";
    for (auto& [name, q] : h->saved)
        s += "saved\t" + name + "\t" + q.text + "\t" + std::to_string(q.mode) + "\t" + q.tag
           + "\t" + std::to_string(q.sort) + "\t" + (q.desc ? "1" : "0") + "\t"
           + (q.fav ? "1" : "0") + "\t" + (q.locked ? "1" : "0") + "\n";
    return write_buf(s, out, cap); }
int lumen_seldepth_decode(lumen_seldepth* h, const char* data) {
    if (!h) return 0;
    std::string s = S(data);
    const std::string snap = "LUMEN-SELDEPTH-SNAPSHOT-1\n";
    if (s.rfind(snap, 0) != 0) return done(h, h->lib.import_data(s, &h->error));
    std::string rest = s.substr(snap.size());
    // Codec block ends where snapshot-only lines begin.
    std::size_t cut = rest.size();
    for (const char* mark : {"\nteach\t", "\nrejected\t", "\nsaved\t"}) {
        auto p = rest.find(mark); if (p != std::string::npos) cut = std::min(cut, p + 1); }
    Registry lib;
    if (!lib.import_data(rest.substr(0, cut), &h->error)) return 0;
    TeachFeedback teach; std::map<std::string, lumen_seldepth::Saved> saved;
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
            else if (f[0] == "saved" && f.size() == 9) { lumen_seldepth::Saved q;
                q.text = f[2]; q.mode = std::stoi(f[3]); q.tag = f[4]; q.sort = std::stoi(f[5]);
                q.desc = f[6] == "1"; q.fav = f[7] == "1"; q.locked = f[8] == "1";
                saved[f[1]] = q; }
            else { h->error = "riga snapshot seldepth non valida"; return 0; }
        } catch (...) { h->error = "snapshot seldepth corrotto"; return 0; } }
    h->lib = std::move(lib); h->teach = teach; h->saved = saved;
    h->has_proposal = false; h->searched = false; h->hits.clear();
    return done(h, true); }
int lumen_seldepth_state_json(const lumen_seldepth* h, char* out, int cap) {
    if (!h) return 0;
    auto shown = h->searched ? h->hits : h->lib.entries();
    auto st = h->lib.stats();
    std::string o = "{\"entryCount\":" + std::to_string(st.entries)
        + ",\"templateCount\":" + std::to_string(st.templates)
        + ",\"lockedCount\":" + std::to_string(st.locked)
        + ",\"favoriteCount\":" + std::to_string(st.favorites)
        + ",\"issueCount\":" + std::to_string(st.issue_count)
        + ",\"shownEntries\":" + std::to_string(shown.size())
        + ",\"outputBlocked\":true,\"entries\":[";
    for (std::size_t i = 0; i < shown.size(); ++i) o += (i ? "," : "") + entry_json(shown[i]);
    o += "],\"templates\":[";
    auto tpls = h->lib.templates();
    for (std::size_t i = 0; i < tpls.size(); ++i) { auto& t = tpls[i];
        SelTransform p; p.id=t.id; p.name=t.name; p.mode=t.mode; p.filter=t.filter; p.seed=t.seed; p.step=t.step; p.blocks=t.blocks; p.wings=t.wings; p.groups=t.groups; p.centre=t.centre; p.offset=t.offset; p.repeat=t.repeat; p.scope=t.scope; p.source=t.source; p.invert=t.invert; p.mirror=t.mirror; p.tags=t.tags;
        o += (i ? "," : "") + entry_json(p); }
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
        + "\",\"entry\":" + entry_json(h->proposal.entry) + "}" : "{}";
    o += ",\"preview\":\"" + jesc(h->preview) + "\",\"report\":\"" + jesc(h->report)
       + "\",\"teach\":{\"accepted\":" + std::to_string(h->teach.accepted)
       + ",\"rejected\":" + std::to_string(h->teach.rejected)
       + ",\"edited\":" + std::to_string(h->teach.edited) + "}}";
    return write_buf(o, out, cap); }
} // extern "C"

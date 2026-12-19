#include "lumen/engine/execdepth_c.h"
#include "lumen/engine/execdepth.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>
using namespace lumen::engine::execdepth;
struct lumen_execdepth {
    Registry lib; std::string error;
    std::vector<Assignment> hits; bool searched = false;
    BatchResult batch{}; bool has_batch = false;
    ImportResult import{}; bool has_import = false;
    std::string report; std::string preview;
    Proposal proposal{}; bool has_proposal = false;
    TeachFeedback teach{};
    struct Saved { std::string text; int page = -1; std::string tag;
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
int done(lumen_execdepth* h, bool ok) { if (ok) h->error.clear(); return ok ? 1 : 0; }
std::string jesc(const std::string& s) { std::string o;
    for (char c : s) { if (c == '"') o += "\\\""; else if (c == '\\') o += "\\\\";
        else if (c == '\n') o += "\\n"; else if ((unsigned char)c < 0x20) o += ' ';
        else o += c; } return o; }
std::string tags_json(const std::vector<std::string>& t) { std::string o = "[";
    for (std::size_t i = 0; i < t.size(); ++i) o += (i ? "," : "") + std::string("\"") + jesc(t[i]) + "\"";
    return o + "]"; }
std::string assignment_json(const Assignment& a) {
    return "{\"id\":\"" + jesc(a.id) + "\",\"name\":\"" + jesc(a.name)
        + "\",\"page\":" + std::to_string(a.page) + ",\"slot\":" + std::to_string(a.slot)
        + ",\"sequenceId\":" + std::to_string(a.sequence_id)
        + ",\"priority\":" + std::to_string(a.priority)
        + ",\"faderMode\":" + std::to_string(a.fader_mode)
        + ",\"buttonMode\":" + std::to_string(a.button_mode)
        + ",\"fixed\":" + (a.fixed ? "true" : "false")
        + ",\"killProtect\":" + (a.kill_protect ? "true" : "false")
        + ",\"exclusiveGroup\":" + std::to_string(a.exclusive_group)
        + ",\"tags\":" + tags_json(a.tags)
        + ",\"locked\":" + (a.locked ? "true" : "false")
        + ",\"favorite\":" + (a.favorite ? "true" : "false")
        + ",\"note\":\"" + jesc(a.note) + "\"}"; }
int write_buf(const std::string& s, char* out, int cap) {
    if (!out || cap <= 0 || int(s.size()) + 1 > cap) return 0;
    std::memcpy(out, s.c_str(), s.size() + 1); return 1; }
void run_search(lumen_execdepth* h, const lumen_execdepth::Saved& q) {
    Filter f; f.text = q.text; f.page = q.page; f.tag = q.tag;
    f.favorites_only = q.fav; f.locked_only = q.locked;
    auto sort = q.sort >= 0 && q.sort <= 5 ? Sort(q.sort) : Sort::id;
    h->hits = h->lib.search(f, sort, !q.desc); h->searched = true; h->last_search = q; }
void seed(lumen_execdepth* h) {
    auto add = [&](Assignment a) { std::string e; h->lib.put(a, &e); };
    Assignment a; a.id="factory-main"; a.name="Factory Main"; a.page=1; a.slot=1; a.sequence_id=1;
    a.priority=20; a.fixed=true; a.kill_protect=true; a.tags={"factory","main"};
    a.locked=true; a.favorite=true; a.note="seed demo etichettato"; add(a);
    Assignment b; b.id="factory-house"; b.name="Factory House"; b.page=1; b.slot=2; b.sequence_id=2;
    b.priority=20; b.button_mode=1; b.fixed=true; b.kill_protect=true; b.tags={"factory","house"}; b.locked=true; add(b);
    Assignment c; c.id="wash-verse"; c.name="Wash Verse"; c.page=1; c.slot=3; c.sequence_id=3;
    c.tags={"wash","colore"}; c.favorite=true; add(c);
    Assignment d; d.id="beam-chorus"; d.name="Beam Chorus"; d.page=1; d.slot=4; d.sequence_id=4;
    d.button_mode=2; d.exclusive_group=3; d.tags={"beam"}; add(d);
    Assignment e; e.id="fx-temp"; e.name="FX Temp"; e.page=2; e.slot=1; e.sequence_id=5;
    e.fader_mode=2; e.button_mode=1; e.exclusive_group=2; e.tags={"fx"}; add(e);
    Assignment f; f.id="chase-speed"; f.name="Chase Speed"; f.page=2; f.slot=2; f.sequence_id=6;
    f.fader_mode=3; f.exclusive_group=1; f.tags={"chase"}; add(f);
    std::string err;
    h->lib.put_template({"tpl-main","Template main",1,20,0,0,true,true,0,{"main"}}, &err);
    h->lib.put_template({"tpl-wash","Template wash",3,0,0,0,false,false,0,{"wash"}}, &err);
    h->lib.put_template({"tpl-fx","Template fx",5,0,2,1,false,false,2,{"fx"}}, &err);
}
} // namespace
extern "C" {
lumen_execdepth* lumen_execdepth_create(void) { auto* h = new lumen_execdepth(); seed(h); return h; }
void lumen_execdepth_destroy(lumen_execdepth* h) { delete h; }
const char* lumen_execdepth_last_error(const lumen_execdepth* h) { return h ? h->error.c_str() : "handle nullo"; }
int lumen_execdepth_set_assignment(lumen_execdepth* h, const char* id, const char* name,
    int page, int slot, int sequence_id, int priority, int fader_mode,
    int button_mode, int flags, int exclusive_group, const char* tags) {
    if (!h) return 0;
    Assignment a; a.id=S(id); a.name=S(name); a.page=page; a.slot=slot;
    a.sequence_id=sequence_id; a.priority=priority; a.fader_mode=fader_mode;
    a.button_mode=button_mode; a.fixed=(flags&1)!=0; a.kill_protect=(flags&2)!=0;
    a.exclusive_group=exclusive_group; a.tags=csv(tags);
    auto old=h->lib.find(a.id);
    if (old) { a.locked=old->locked; a.favorite=old->favorite; a.note=old->note; }
    return done(h, h->lib.put(a, &h->error)); }
int lumen_execdepth_remove_assignment(lumen_execdepth* h, const char* id) {
    return h ? done(h, h->lib.erase(S(id), &h->error)) : 0; }
int lumen_execdepth_set_template(lumen_execdepth* h, const char* id, const char* name,
    int sequence_id, int priority, int fader_mode, int button_mode,
    int flags, int exclusive_group, const char* tags) {
    if (!h) return 0;
    return done(h, h->lib.put_template({S(id),S(name),sequence_id,priority,fader_mode,
        button_mode,(flags&1)!=0,(flags&2)!=0,exclusive_group,csv(tags)}, &h->error)); }
int lumen_execdepth_remove_template(lumen_execdepth* h, const char* id) {
    return h ? done(h, h->lib.erase_template(S(id), &h->error)) : 0; }
int lumen_execdepth_apply_template(lumen_execdepth* h, const char* pid, const char* tid) {
    return h ? done(h, h->lib.apply_template(S(pid), S(tid), &h->error)) : 0; }
int lumen_execdepth_preview_assignment_codec(lumen_execdepth* h, const char* pid) {
    if (!h) return 0;
    auto p = h->lib.find(S(pid));
    if (!p) { h->error = "assignment non trovato: " + S(pid); return 0; }
    auto back = Registry::decode_assignment(Registry::encode_assignment(*p), &h->error);
    if (!back || !(*back == *p)) { if (h->error.empty()) h->error = "round-trip codec fallito"; return 0; }
    h->preview = preview(h->lib, *p) + "; codec round-trip ok";
    return done(h, true); }
int lumen_execdepth_import_data(lumen_execdepth* h, const char* encoded) {
    return h ? done(h, h->lib.import_data(S(encoded), &h->error)) : 0; }
int lumen_execdepth_search(lumen_execdepth* h, const char* text, int page, const char* tag,
                        int sort_idx, int descending) {
    return lumen_execdepth_search_filters(h, text, page, tag, sort_idx, descending, 0, 0); }
int lumen_execdepth_search_filters(lumen_execdepth* h, const char* text, int page, const char* tag,
                                int sort_idx, int descending, int fav, int locked) {
    if (!h) return 0;
    lumen_execdepth::Saved q; q.text = S(text); q.page = page; q.tag = S(tag);
    q.sort = sort_idx; q.desc = descending != 0; q.fav = fav != 0; q.locked = locked != 0;
    run_search(h, q); return done(h, true); }
int lumen_execdepth_set_locked(lumen_execdepth* h, const char* id, int v) {
    return h ? done(h, h->lib.set_locked(S(id), v != 0, &h->error)) : 0; }
int lumen_execdepth_set_favorite(lumen_execdepth* h, const char* id, int v) {
    return h ? done(h, h->lib.set_favorite(S(id), v != 0, &h->error)) : 0; }
int lumen_execdepth_set_note(lumen_execdepth* h, const char* id, const char* note) {
    return h ? done(h, h->lib.set_note(S(id), S(note), &h->error)) : 0; }
int lumen_execdepth_move_assignment(lumen_execdepth* h, const char* id, int idx) {
    return h && idx >= 0 ? done(h, h->lib.move(S(id), std::size_t(idx), &h->error)) : 0; }
int lumen_execdepth_rename_assignment(lumen_execdepth* h, const char* id, const char* nid) {
    return h ? done(h, h->lib.rename_id(S(id), S(nid), &h->error)) : 0; }
int lumen_execdepth_duplicate_assignment(lumen_execdepth* h, const char* id, const char* nid) {
    return h ? done(h, h->lib.duplicate(S(id), S(nid), &h->error).has_value()) : 0; }
int lumen_execdepth_batch(lumen_execdepth* h, const char* op, const char* ids,
                       const char* value_text, int value_int) {
    if (!h) return 0;
    h->batch = h->lib.batch(csv(ids), S(op), S(value_text), value_int, &h->error);
    h->has_batch = h->batch.valid; return done(h, h->batch.valid); }
int lumen_execdepth_report(lumen_execdepth* h, int format_idx) {
    if (!h) return 0;
    auto r = h->lib.report(format_idx, &h->error);
    if (!r) return 0;
    h->report = *r; return done(h, true); }
int lumen_execdepth_import_policy(lumen_execdepth* h, const char* encoded, int policy_idx) {
    if (!h || policy_idx < 0 || policy_idx > 3) { if (h) h->error = "policy import non valida"; return 0; }
    bool ok = h->lib.import_policy(S(encoded), ImportPolicy(policy_idx), &h->import, &h->error);
    h->has_import = ok; return done(h, ok); }
int lumen_execdepth_add_template_from(lumen_execdepth* h, const char* tid,
                                          const char* name, const char* pid) {
    return h ? done(h, h->lib.add_template_from(S(tid), S(name), S(pid), &h->error)) : 0; }
int lumen_execdepth_rename_template(lumen_execdepth* h, const char* tid, const char* name) {
    return h ? done(h, h->lib.rename_template(S(tid), S(name), &h->error)) : 0; }
int lumen_execdepth_instantiate_template(lumen_execdepth* h, const char* tid,
                                      const char* aid, const char* name,
                                      int page, int slot) {
    return h ? done(h, h->lib.instantiate_template(S(tid), S(aid), S(name), page, slot, nullptr, &h->error)) : 0; }
int lumen_execdepth_save_search(lumen_execdepth* h, const char* name) {
    if (!h || S(name).empty()) { if (h) h->error = "nome ricerca salvata vuoto"; return 0; }
    h->saved[S(name)] = h->last_search; return done(h, true); }
int lumen_execdepth_apply_saved_search(lumen_execdepth* h, const char* name) {
    if (!h) return 0;
    auto it = h->saved.find(S(name));
    if (it == h->saved.end()) { h->error = "ricerca salvata non trovata: " + S(name); return 0; }
    run_search(h, it->second); return done(h, true); }
int lumen_execdepth_delete_saved_search(lumen_execdepth* h, const char* name) {
    if (!h || !h->saved.erase(S(name))) { if (h) h->error = "ricerca salvata non trovata: " + S(name); return 0; }
    return done(h, true); }
int lumen_execdepth_propose(lumen_execdepth* h, const char* purpose, const char* tags,
                         int favorite, int energy) {
    if (!h) return 0;
    Request r; r.purpose = S(purpose); r.tags = csv(tags);
    r.favorite = favorite != 0; r.energy = energy;
    h->proposal = propose(h->lib, r, h->teach); h->has_proposal = true;
    h->preview = preview(h->lib, h->proposal.assignment);
    if (!h->proposal.valid) { h->error = h->proposal.explain; return 0; }
    return done(h, true); }
int lumen_execdepth_preview_proposal(lumen_execdepth* h, const char* assignment_id) {
    if (!h) return 0;
    if (h->has_proposal && (S(assignment_id).empty() || S(assignment_id) == h->proposal.assignment.id)) {
        h->preview = preview(h->lib, h->proposal.assignment); return done(h, true); }
    return lumen_execdepth_preview_assignment_codec(h, assignment_id); }
int lumen_execdepth_apply_proposal(lumen_execdepth* h, const char* assignment_id) {
    if (!h || !h->has_proposal) { if (h) h->error = "nessuna proposta AI da applicare"; return 0; }
    Assignment p = h->proposal.assignment;
    if (!S(assignment_id).empty()) p.id = S(assignment_id);
    // Validated undoable intent at bridge; insert only, live-engine
    // apply and any output remain separate explicit intents (TX OFF).
    if (!h->lib.put(p, &h->error)) return 0;
    h->has_proposal = false; return done(h, true); }
int lumen_execdepth_teach(lumen_execdepth* h, int mode) {
    if (!h || mode < 0 || mode > 2) { if (h) h->error = "modo teach non valido 0..2"; return 0; }
    if (mode == 0) ++h->teach.accepted;
    else if (mode == 2) ++h->teach.edited;
    else { ++h->teach.rejected;
        if (h->has_proposal) h->teach.rejected_signatures.push_back(signature(h->proposal.assignment));
        h->has_proposal = false; }
    return done(h, true); }
int lumen_execdepth_export_data(const lumen_execdepth* h, char* out, int cap) {
    return h ? write_buf(h->lib.export_data(), out, cap) : 0; }
int lumen_execdepth_encode(const lumen_execdepth* h, char* out, int cap) {
    if (!h) return 0;
    std::string s = "LUMEN-EXECDEPTH-SNAPSHOT-1\n" + h->lib.export_data();
    s += "teach\t" + std::to_string(h->teach.accepted) + "\t" + std::to_string(h->teach.rejected)
       + "\t" + std::to_string(h->teach.edited) + "\n";
    for (auto& sig : h->teach.rejected_signatures) s += "rejected\t" + sig + "\n";
    for (auto& [name, q] : h->saved)
        s += "saved\t" + name + "\t" + q.text + "\t" + std::to_string(q.page) + "\t" + q.tag
           + "\t" + std::to_string(q.sort) + "\t" + (q.desc ? "1" : "0") + "\t"
           + (q.fav ? "1" : "0") + "\t" + (q.locked ? "1" : "0") + "\n";
    return write_buf(s, out, cap); }
int lumen_execdepth_decode(lumen_execdepth* h, const char* data) {
    if (!h) return 0;
    std::string s = S(data);
    const std::string snap = "LUMEN-EXECDEPTH-SNAPSHOT-1\n";
    if (s.rfind(snap, 0) != 0) return done(h, h->lib.import_data(s, &h->error));
    std::string rest = s.substr(snap.size());
    // Codec block ends where snapshot-only lines begin.
    std::size_t cut = rest.size();
    for (const char* mark : {"\nteach\t", "\nrejected\t", "\nsaved\t"}) {
        auto p = rest.find(mark); if (p != std::string::npos) cut = std::min(cut, p + 1); }
    Registry lib;
    if (!lib.import_data(rest.substr(0, cut), &h->error)) return 0;
    TeachFeedback teach; std::map<std::string, lumen_execdepth::Saved> saved;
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
            else if (f[0] == "saved" && f.size() == 9) { lumen_execdepth::Saved q;
                q.text = f[2]; q.page = std::stoi(f[3]); q.tag = f[4]; q.sort = std::stoi(f[5]);
                q.desc = f[6] == "1"; q.fav = f[7] == "1"; q.locked = f[8] == "1";
                saved[f[1]] = q; }
            else { h->error = "riga snapshot execdepth non valida"; return 0; }
        } catch (...) { h->error = "snapshot execdepth corrotto"; return 0; } }
    h->lib = std::move(lib); h->teach = teach; h->saved = saved;
    h->has_proposal = false; h->searched = false; h->hits.clear();
    return done(h, true); }
int lumen_execdepth_state_json(const lumen_execdepth* h, char* out, int cap) {
    if (!h) return 0;
    auto shown = h->searched ? h->hits : h->lib.assignments();
    auto st = h->lib.stats();
    std::string o = "{\"assignmentCount\":" + std::to_string(st.assignments)
        + ",\"templateCount\":" + std::to_string(st.templates)
        + ",\"lockedCount\":" + std::to_string(st.locked)
        + ",\"favoriteCount\":" + std::to_string(st.favorites)
        + ",\"issueCount\":" + std::to_string(st.issue_count)
        + ",\"shownAssignments\":" + std::to_string(shown.size())
        + ",\"outputBlocked\":true,\"assignments\":[";
    for (std::size_t i = 0; i < shown.size(); ++i) o += (i ? "," : "") + assignment_json(shown[i]);
    o += "],\"templates\":[";
    auto tpls = h->lib.templates();
    for (std::size_t i = 0; i < tpls.size(); ++i) { auto& t = tpls[i];
        Assignment p; p.id=t.id; p.name=t.name; p.sequence_id=t.sequence_id; p.priority=t.priority;
        p.fader_mode=t.fader_mode; p.button_mode=t.button_mode; p.fixed=t.fixed;
        p.kill_protect=t.kill_protect; p.exclusive_group=t.exclusive_group; p.tags=t.tags;
        o += (i ? "," : "") + assignment_json(p); }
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
        + "\",\"assignment\":" + assignment_json(h->proposal.assignment) + "}" : "{}";
    o += ",\"preview\":\"" + jesc(h->preview) + "\",\"report\":\"" + jesc(h->report)
       + "\",\"teach\":{\"accepted\":" + std::to_string(h->teach.accepted)
       + ",\"rejected\":" + std::to_string(h->teach.rejected)
       + ",\"edited\":" + std::to_string(h->teach.edited) + "}}";
    return write_buf(o, out, cap); }
} // extern "C"

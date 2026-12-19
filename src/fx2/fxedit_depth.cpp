#include "lumen/fx2/fxedit_depth.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <unordered_set>
namespace lumen::fx2::fxedit {
namespace {
bool fail(std::string* e, const std::string& m) { if (e) *e = m; return false; }
std::string lower(std::string s) { for (auto& c : s) c = char(std::tolower((unsigned char)c)); return s; }
std::string trim(const std::string& s) {
    auto b = s.find_first_not_of(" \t\r\n"); if (b == std::string::npos) return "";
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1); }
bool slug_ok(const std::string& s) {
    if (s.empty() || s.size() > 64) return false;
    for (char c : s) if (!(std::islower((unsigned char)c) || std::isdigit((unsigned char)c) || c == '-' || c == '_')) return false;
    return std::isalnum((unsigned char)s.front()); }
std::vector<std::string> norm_tags(const std::vector<std::string>& in, bool* ok) {
    std::vector<std::string> out; std::set<std::string> seen; *ok = true;
    for (auto t : in) { t = lower(trim(t));
        if (t.empty() || t.size() > 32 || t.find_first_of(",\t\n|") != std::string::npos) { *ok = false; return {}; }
        if (seen.insert(t).second) out.push_back(t); }
    if (out.size() > 16) *ok = false;
    return out; }
std::string esc(const std::string& s) { std::string o;
    for (char c : s) { if (c == '\\') o += "\\\\"; else if (c == '\t') o += "\\t";
        else if (c == '\n') o += "\\n"; else o += c; } return o; }
std::string unesc(const std::string& s) { std::string o;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\\' && i + 1 < s.size()) { ++i;
            o += s[i] == 't' ? '\t' : s[i] == 'n' ? '\n' : s[i]; }
        else o += s[i]; } return o; }
std::vector<std::string> split(const std::string& s, char d) {
    std::vector<std::string> o; std::size_t b = 0;
    for (;;) { auto p = s.find(d, b);
        o.push_back(s.substr(b, p == std::string::npos ? p : p - b));
        if (p == std::string::npos) return o;
        b = p + 1; } }
std::string join(const std::vector<std::string>& v, const char* d) {
    std::string o; for (std::size_t i = 0; i < v.size(); ++i) { if (i) o += d; o += v[i]; } return o; }
std::string num(double v) { char b[32]; std::snprintf(b, sizeof b, "%.6g", v); return b; }
bool parse_num(const std::string& s, double& v) {
    try { std::size_t n = 0; v = std::stod(s, &n); return n == s.size() && std::isfinite(v); }
    catch (...) { return false; } }
bool params_ok(int wave, double sp, double sz, double spr, double lo, double hi, std::string* e) {
    if (wave < 0 || wave > 7) return fail(e, "wave fuori range 0..7");
    if (!std::isfinite(sp) || sp < 0.01 || sp > 10.0) return fail(e, "speed_hz fuori range 0.01..10");
    if (!std::isfinite(sz) || sz < 0.0 || sz > 2.0) return fail(e, "size fuori range 0..2");
    if (!std::isfinite(spr) || spr < -2.0 || spr > 2.0) return fail(e, "spread fuori range -2..2");
    if (!std::isfinite(lo) || !std::isfinite(hi) || lo < 0 || hi > 1 || lo > hi)
        return fail(e, "low/high fuori range 0..1 o low>high");
    return true; }
} // namespace
bool Library::validate_preset(const Preset& p, std::string* e) {
    if (!slug_ok(p.id)) return fail(e, "id preset non valido (slug minuscolo): " + p.id);
    if (trim(p.name).empty() || p.name.size() > 96) return fail(e, "nome preset vuoto/troppo lungo");
    if (!params_ok(p.wave, p.speed_hz, p.size, p.spread, p.low, p.high, e)) return false;
    bool ok = false; norm_tags(p.tags, &ok);
    if (!ok) return fail(e, "tag preset non validi");
    if (p.note.size() > 512) return fail(e, "nota troppo lunga");
    return true; }
bool Library::put_preset(Preset p, std::string* e) {
    bool ok = false; p.tags = norm_tags(p.tags, &ok); p.name = trim(p.name);
    if (!validate_preset(p, e)) return false;
    auto it = presets_.find(p.id);
    if (it != presets_.end() && it->second.locked)
        return fail(e, "preset bloccato: " + p.id + " (sblocca esplicitamente)");
    if (it == presets_.end()) order_.push_back(p.id);
    presets_[p.id] = std::move(p); return true; }
std::optional<Preset> Library::find_preset(std::string_view id) const {
    auto it = presets_.find(id); return it == presets_.end() ? std::nullopt : std::optional<Preset>(it->second); }
bool Library::erase_preset(std::string_view id, std::string* e) {
    auto it = presets_.find(id);
    if (it == presets_.end()) return fail(e, "preset non trovato: " + std::string(id));
    if (it->second.locked) return fail(e, "preset bloccato: " + std::string(id));
    presets_.erase(it);
    order_.erase(std::remove(order_.begin(), order_.end(), std::string(id)), order_.end());
    return true; }
bool Library::put_template(PresetTemplate t, std::string* e) {
    bool ok = false; t.tags = norm_tags(t.tags, &ok); t.name = trim(t.name);
    if (!slug_ok(t.id)) return fail(e, "id template non valido: " + t.id);
    if (t.name.empty() || t.name.size() > 96) return fail(e, "nome template vuoto/troppo lungo");
    if (!ok) return fail(e, "tag template non validi");
    if (!params_ok(t.wave, t.speed_hz, t.size, t.spread, t.low, t.high, e)) return false;
    templates_[t.id] = std::move(t); return true; }
std::optional<PresetTemplate> Library::find_template(std::string_view id) const {
    auto it = templates_.find(id); return it == templates_.end() ? std::nullopt : std::optional<PresetTemplate>(it->second); }
bool Library::erase_template(std::string_view id, std::string* e) {
    if (!templates_.erase(std::string(id))) return fail(e, "template non trovato: " + std::string(id));
    return true; }
bool Library::apply_template(std::string_view pid, std::string_view tid, std::string* e) {
    auto p = find_preset(pid); if (!p) return fail(e, "preset non trovato: " + std::string(pid));
    auto t = find_template(tid); if (!t) return fail(e, "template non trovato: " + std::string(tid));
    if (p->locked) return fail(e, "preset bloccato: " + std::string(pid));
    p->wave = t->wave; p->speed_hz = t->speed_hz; p->size = t->size;
    p->spread = t->spread; p->low = t->low; p->high = t->high; p->tags = t->tags;
    presets_[p->id] = *p; return true; }
bool Library::add_template_from_preset(std::string tid, std::string name, std::string_view pid, std::string* e) {
    auto p = find_preset(pid); if (!p) return fail(e, "preset non trovato: " + std::string(pid));
    if (templates_.count(tid)) return fail(e, "template gia' esistente: " + tid);
    return put_template({tid, name, p->wave, p->speed_hz, p->size, p->spread, p->low, p->high, p->tags}, e); }
bool Library::rename_template(std::string_view tid, std::string name, std::string* e) {
    auto t = find_template(tid); if (!t) return fail(e, "template non trovato: " + std::string(tid));
    t->name = name; return put_template(*t, e); }
bool Library::instantiate_template(std::string_view tid, std::string pid, std::string name, Preset* created, std::string* e) {
    auto t = find_template(tid); if (!t) return fail(e, "template non trovato: " + std::string(tid));
    if (presets_.count(pid)) return fail(e, "preset gia' esistente: " + pid);
    Preset p; p.id = pid; p.name = name; p.wave = t->wave; p.speed_hz = t->speed_hz;
    p.size = t->size; p.spread = t->spread; p.low = t->low; p.high = t->high; p.tags = t->tags;
    if (!put_preset(p, e)) return false;
    if (created) *created = p;
    return true; }
std::vector<Preset> Library::presets() const {
    std::vector<Preset> o; for (auto& id : order_) { auto p = find_preset(id); if (p) o.push_back(*p); } return o; }
std::vector<PresetTemplate> Library::templates() const {
    std::vector<PresetTemplate> o; for (auto& [k, v] : templates_) o.push_back(v); return o; }
std::vector<Preset> Library::search(const PresetFilter& f, PresetSort sort, bool asc) const {
    std::vector<Preset> o; std::string text = lower(trim(f.text)), tag = lower(trim(f.tag));
    for (auto& p : presets()) {
        if (f.wave >= 0 && p.wave != f.wave) continue;
        if (f.favorites_only && !p.favorite) continue;
        if (f.locked_only && !p.locked) continue;
        if (!tag.empty() && std::find(p.tags.begin(), p.tags.end(), tag) == p.tags.end()) continue;
        if (!text.empty()) { std::string hay = lower(p.id + " " + p.name + " " + join(p.tags, " ") + " " + p.note);
            if (hay.find(text) == std::string::npos) continue; }
        o.push_back(p); }
    if (sort != PresetSort::registry) std::stable_sort(o.begin(), o.end(), [&](const Preset& a, const Preset& b) {
        bool lt = false;
        switch (sort) { case PresetSort::name: lt = lower(a.name) < lower(b.name); break;
            case PresetSort::speed: lt = a.speed_hz < b.speed_hz; break;
            case PresetSort::wave: lt = a.wave < b.wave; break;
            case PresetSort::favorite: lt = (a.favorite != b.favorite) ? a.favorite : a.id < b.id; break;
            default: lt = a.id < b.id; }
        return asc ? lt : !lt && !(a.id == b.id); });
    else if (!asc) std::reverse(o.begin(), o.end());
    return o; }
bool Library::set_locked(std::string_view id, bool v, std::string* e) {
    auto it = presets_.find(id); if (it == presets_.end()) return fail(e, "preset non trovato: " + std::string(id));
    it->second.locked = v; return true; }
bool Library::set_favorite(std::string_view id, bool v, std::string* e) {
    auto it = presets_.find(id); if (it == presets_.end()) return fail(e, "preset non trovato: " + std::string(id));
    if (it->second.locked) return fail(e, "preset bloccato: " + std::string(id));
    it->second.favorite = v; return true; }
bool Library::set_note(std::string_view id, std::string note, std::string* e) {
    auto it = presets_.find(id); if (it == presets_.end()) return fail(e, "preset non trovato: " + std::string(id));
    if (it->second.locked) return fail(e, "preset bloccato: " + std::string(id));
    if (note.size() > 512) return fail(e, "nota troppo lunga");
    it->second.note = std::move(note); return true; }
bool Library::move(std::string_view id, std::size_t idx, std::string* e) {
    auto p = find_preset(id); if (!p) return fail(e, "preset non trovato: " + std::string(id));
    if (p->locked) return fail(e, "preset bloccato: " + std::string(id));
    auto it = std::find(order_.begin(), order_.end(), std::string(id));
    order_.erase(it); idx = std::min(idx, order_.size());
    order_.insert(order_.begin() + (long)idx, std::string(id)); return true; }
bool Library::rename_id(std::string_view id, std::string nid, std::string* e) {
    auto p = find_preset(id); if (!p) return fail(e, "preset non trovato: " + std::string(id));
    if (p->locked) return fail(e, "preset bloccato: " + std::string(id));
    if (!slug_ok(nid)) return fail(e, "nuovo id non valido: " + nid);
    if (presets_.count(nid)) return fail(e, "preset gia' esistente: " + nid);
    presets_.erase(std::string(id)); p->id = nid; presets_[nid] = *p;
    std::replace(order_.begin(), order_.end(), std::string(id), nid); return true; }
std::optional<Preset> Library::duplicate(std::string_view id, std::string nid, std::string* e) {
    auto p = find_preset(id); if (!p) { fail(e, "preset non trovato: " + std::string(id)); return std::nullopt; }
    if (presets_.count(nid)) { fail(e, "preset gia' esistente: " + nid); return std::nullopt; }
    p->id = nid; p->locked = false; p->name += " copia";
    if (!put_preset(*p, e)) return std::nullopt;
    return p; }
BatchResult Library::batch(const std::vector<std::string>& ids, std::string_view op,
                           std::string_view value_text, int value_int, std::string* e) {
    BatchResult r;
    static const std::set<std::string> ops{"delete","add-tag","remove-tag","prefix-name","favorite","lock","set-wave","scale-speed"};
    if (!ops.count(std::string(op))) { fail(e, "operazione batch sconosciuta: " + std::string(op)); return r; }
    if (op == "set-wave" && (value_int < 0 || value_int > 7)) { fail(e, "wave fuori range 0..7"); return r; }
    if (op == "scale-speed" && (value_int < 10 || value_int > 400)) { fail(e, "percentuale speed fuori range 10..400"); return r; }
    std::string tag = lower(trim(std::string(value_text))); bool tag_ok = true;
    if (op == "add-tag" || op == "remove-tag") norm_tags({tag}, &tag_ok);
    if (!tag_ok || ((op == "add-tag" || op == "remove-tag") && tag.empty())) { fail(e, "tag batch non valido"); return r; }
    r.valid = true;
    for (auto& id : ids) { auto it = presets_.find(id);
        if (it == presets_.end()) { ++r.missing; continue; }
        Preset& p = it->second;
        if (op == "lock") { bool v = value_int != 0;
            if (p.locked == v) ++r.skipped; else { p.locked = v; ++r.changed; } continue; }
        if (p.locked) { ++r.locked; continue; }
        if (op == "delete") { erase_preset(id); ++r.changed; }
        else if (op == "add-tag") { if (std::find(p.tags.begin(), p.tags.end(), tag) != p.tags.end()) ++r.skipped;
            else if (p.tags.size() >= 16) ++r.skipped; else { p.tags.push_back(tag); ++r.changed; } }
        else if (op == "remove-tag") { auto t = std::find(p.tags.begin(), p.tags.end(), tag);
            if (t == p.tags.end()) ++r.skipped; else { p.tags.erase(t); ++r.changed; } }
        else if (op == "prefix-name") { std::string n = std::string(value_text) + p.name;
            if (trim(std::string(value_text)).empty() || n.size() > 96) ++r.skipped; else { p.name = n; ++r.changed; } }
        else if (op == "favorite") { bool v = value_int != 0;
            if (p.favorite == v) ++r.skipped; else { p.favorite = v; ++r.changed; } }
        else if (op == "set-wave") { if (p.wave == value_int) ++r.skipped; else { p.wave = value_int; ++r.changed; } }
        else if (op == "scale-speed") { double v = std::clamp(p.speed_hz * value_int / 100.0, 0.01, 10.0);
            if (v == p.speed_hz) ++r.skipped; else { p.speed_hz = v; ++r.changed; } } }
    return r; }
LibraryStats Library::stats() const {
    LibraryStats s; s.presets = presets_.size(); s.templates = templates_.size();
    std::map<std::string, int> names;
    for (auto& p : presets()) { s.locked += p.locked; s.favorites += p.favorite; ++names[lower(p.name)];
        if (p.tags.empty()) s.diagnostics.push_back("untagged: " + p.id);
        if ((p.wave == 4 || p.wave == 5) && p.speed_hz > 4.0)
            s.diagnostics.push_back("strobe-fast: " + p.id + " square/pulse " + num(p.speed_hz) + " Hz (avviso, non certificazione)");
        if (std::abs(p.spread) > 1.5) s.diagnostics.push_back("extreme-spread: " + p.id); }
    for (auto& [n, c] : names) if (c > 1) s.diagnostics.push_back("duplicate-name: " + n);
    s.issue_count = s.diagnostics.size(); return s; }
std::size_t Library::favorite_tag_hits(const std::vector<std::string>& tags) const {
    std::size_t n = 0;
    for (auto& p : presets()) if (p.favorite)
        for (auto& t : tags) if (std::find(p.tags.begin(), p.tags.end(), lower(trim(t))) != p.tags.end()) ++n;
    return n; }
std::optional<std::string> Library::report(int format, std::string* e) const {
    if (format < 0 || format > 2) { fail(e, "formato report non valido 0..2"); return std::nullopt; }
    auto st = stats(); std::string o;
    if (format == 1) o = "id,name,wave,speed_hz,size,spread,low,high,tags,locked,favorite\n";
    else if (format == 2) o = "# FX preset report (S14.01, TX OFF)\n\n| id | name | wave | Hz | size | spread | tags | locked | favorite |\n|---|---|---|---|---|---|---|---|---|\n";
    else o = "FX preset report S14.01 (output bloccato, TX OFF)\npresets=" + std::to_string(st.presets)
           + " templates=" + std::to_string(st.templates) + " locked=" + std::to_string(st.locked)
           + " favorites=" + std::to_string(st.favorites) + " issues=" + std::to_string(st.issue_count) + "\n";
    for (auto& p : presets()) {
        if (format == 1) o += p.id + "," + p.name + "," + std::to_string(p.wave) + "," + num(p.speed_hz) + ","
            + num(p.size) + "," + num(p.spread) + "," + num(p.low) + "," + num(p.high) + ","
            + join(p.tags, ";") + "," + (p.locked ? "1" : "0") + "," + (p.favorite ? "1" : "0") + "\n";
        else if (format == 2) o += "| " + p.id + " | " + p.name + " | " + std::to_string(p.wave) + " | "
            + num(p.speed_hz) + " | " + num(p.size) + " | " + num(p.spread) + " | " + join(p.tags, ";")
            + " | " + (p.locked ? "yes" : "no") + " | " + (p.favorite ? "yes" : "no") + " |\n";
        else o += "- " + p.id + " " + p.name + " wave=" + std::to_string(p.wave) + " hz=" + num(p.speed_hz)
            + " size=" + num(p.size) + " spread=" + num(p.spread) + " tags=" + join(p.tags, ",")
            + (p.locked ? " locked" : "") + (p.favorite ? " favorite" : "") + "\n"; }
    for (auto& d : st.diagnostics) o += (format == 1 ? "# " : "") + d + "\n";
    return o; }
std::string Library::encode_preset(const Preset& p) {
    return "preset\t" + p.id + "\t" + esc(p.name) + "\t" + std::to_string(p.wave) + "\t"
        + num(p.speed_hz) + "\t" + num(p.size) + "\t" + num(p.spread) + "\t" + num(p.low)
        + "\t" + num(p.high) + "\t" + join(p.tags, ",") + "\t" + (p.locked ? "1" : "0")
        + "\t" + (p.favorite ? "1" : "0") + "\t" + esc(p.note); }
std::optional<Preset> Library::decode_preset(std::string_view line, std::string* e) {
    auto f = split(std::string(line), '\t');
    if ((f.size() != 13 && f.size() != 10) || f[0] != "preset") { fail(e, "riga preset non valida"); return std::nullopt; }
    Preset p; p.id = f[1]; p.name = unesc(f[2]);
    double w = 0; if (!parse_num(f[3], w) || w != std::floor(w)) { fail(e, "wave non valida"); return std::nullopt; }
    p.wave = int(w);
    if (!parse_num(f[4], p.speed_hz) || !parse_num(f[5], p.size) || !parse_num(f[6], p.spread)
        || !parse_num(f[7], p.low) || !parse_num(f[8], p.high)) { fail(e, "parametri preset non validi"); return std::nullopt; }
    if (!f[9].empty()) p.tags = split(f[9], ',');
    if (f.size() == 13) { p.locked = f[10] == "1"; p.favorite = f[11] == "1"; p.note = unesc(f[12]); }
    bool ok = false; p.tags = norm_tags(p.tags, &ok);
    if (!validate_preset(p, e)) return std::nullopt;
    return p; }
std::string Library::export_data() const {
    std::string o = "LUMEN-FXEDIT-2\n";
    for (auto& p : presets()) o += encode_preset(p) + "\n";
    for (auto& t : templates())
        o += "template\t" + t.id + "\t" + esc(t.name) + "\t" + std::to_string(t.wave) + "\t"
           + num(t.speed_hz) + "\t" + num(t.size) + "\t" + num(t.spread) + "\t" + num(t.low)
           + "\t" + num(t.high) + "\t" + join(t.tags, ",") + "\n";
    o += "order\t" + join(order_, ",") + "\n"; return o; }
bool Library::import_data(std::string_view encoded, std::string* e) {
    Library tmp; ImportResult r;
    // Reuse policy merge into empty library, then swap (atomic).
    if (!tmp.import_policy(encoded, ImportPolicy::Reject, &r, e)) return false;
    *this = std::move(tmp); return true; }
bool Library::import_policy(std::string_view encoded, ImportPolicy policy, ImportResult* result, std::string* e) {
    auto lines = split(std::string(encoded), '\n');
    if (lines.empty() || (lines[0] != "LUMEN-FXEDIT-2" && lines[0] != "LUMEN-FXEDIT-1"))
        return fail(e, "header codec fxedit non valido");
    Library incoming; std::vector<std::string> in_order;
    for (std::size_t i = 1; i < lines.size(); ++i) { if (lines[i].empty()) continue;
        auto f = split(lines[i], '\t');
        if (f[0] == "preset") { auto p = decode_preset(lines[i], e); if (!p) return false;
            if (incoming.presets_.count(p->id)) return fail(e, "preset duplicato in import: " + p->id);
            incoming.presets_[p->id] = *p; incoming.order_.push_back(p->id); }
        else if (f[0] == "template") { if (f.size() != 10) return fail(e, "riga template non valida");
            PresetTemplate t; t.id = f[1]; t.name = unesc(f[2]); double w = 0;
            if (!parse_num(f[3], w) || !parse_num(f[4], t.speed_hz) || !parse_num(f[5], t.size)
                || !parse_num(f[6], t.spread) || !parse_num(f[7], t.low) || !parse_num(f[8], t.high))
                return fail(e, "parametri template non validi");
            t.wave = int(w); if (!f[9].empty()) t.tags = split(f[9], ',');
            if (!incoming.put_template(t, e)) return false; }
        else if (f[0] == "order" && f.size() == 2) { if (!f[1].empty()) in_order = split(f[1], ','); }
        else return fail(e, "riga codec sconosciuta: " + f[0]); }
    if (!in_order.empty()) { std::vector<std::string> ord;
        std::unordered_set<std::string> seen;
        for (auto& id : in_order) if (incoming.presets_.count(id) && seen.insert(id).second) ord.push_back(id);
        for (auto& id : incoming.order_) if (seen.insert(id).second) ord.push_back(id);
        incoming.order_ = ord; }
    Library merged = *this; ImportResult r; r.valid = true;
    for (auto& t : incoming.templates()) if (!merged.templates_.count(t.id)) merged.templates_[t.id] = t;
    for (auto& p : incoming.presets()) { auto it = merged.presets_.find(p.id);
        if (it == merged.presets_.end()) { merged.presets_[p.id] = p; merged.order_.push_back(p.id); ++r.added; }
        else if (policy == ImportPolicy::Reject) return fail(e, "preset gia' esistente: " + p.id);
        else if (policy == ImportPolicy::SkipExisting) ++r.skipped;
        else if (policy == ImportPolicy::ReplaceUnlocked) {
            if (it->second.locked) ++r.skipped; else { it->second = p; ++r.replaced; } }
        else { std::string nid = p.id + "-import"; int n = 2;
            while (merged.presets_.count(nid)) nid = p.id + "-import" + std::to_string(n++);
            Preset q = p; q.id = nid; q.locked = false;
            merged.presets_[nid] = q; merged.order_.push_back(nid); ++r.renamed; } }
    *this = std::move(merged); if (result) *result = r; return true; }
std::string preset_signature(const Preset& p) {
    return std::to_string(p.wave) + ":" + num(p.speed_hz) + ":" + num(p.size) + ":" + num(p.spread); }
PresetProposal propose_preset(const Library& lib, const PresetRequest& req, const TeachFeedback& teach) {
    PresetProposal out; std::string purpose = lower(trim(req.purpose));
    int energy = std::clamp(req.energy, 0, 100);
    struct Base { int wave; double hz, size, spread, lo, hi; const char* why; };
    Base b{0, 0.5, 1.0, 1.0, 0.0, 1.0, "custom: sine morbida"};
    int purpose_score = 20;
    auto has = [&](const char* k) { return purpose.find(k) != std::string::npos; };
    if (has("chase") || has("insegu")) { b = {2, 1.0, 1.0, 1.0, 0.0, 1.0, "chase: saw inseguimento"}; purpose_score = 40; }
    else if (has("strobe") || has("flash")) { b = {5, 2.0, 1.0, 0.0, 0.0, 1.0, "flash: pulse cappata sotto envelope strobo"}; purpose_score = 40; }
    else if (has("pulse") || has("beat") || has("ritm")) { b = {5, 1.0, 0.9, 0.5, 0.1, 1.0, "pulse sul beat"}; purpose_score = 40; }
    else if (has("sweep") || has("pan") || has("mov")) { b = {0, 0.25, 0.8, 1.0, 0.2, 0.8, "sweep lento movimento"}; purpose_score = 40; }
    else if (has("color") || has("colore") || has("wash")) { b = {1, 0.2, 0.7, 1.0, 0.15, 0.95, "wash colore triangolo lento"}; purpose_score = 40; }
    else if (has("calm") || has("teatro") || has("theatre") || has("ballad")) { b = {0, 0.12, 0.5, 0.6, 0.3, 0.85, "calmo teatrale"}; purpose_score = 40; }
    else if (has("party") || has("club") || has("energia")) { b = {1, 1.5, 1.0, 1.0, 0.0, 1.0, "party triangolo energico"}; purpose_score = 40; }
    else if (has("wave") || has("onda")) { b = {0, 0.5, 1.0, 1.0, 0.0, 1.0, "onda sine classica"}; purpose_score = 40; }
    double scale = 0.5 + energy / 100.0;  // 0.5..1.5
    Preset p; p.wave = b.wave; p.size = std::clamp(b.size * (0.7 + energy / 200.0), 0.0, 2.0);
    p.spread = b.spread; p.low = b.lo; p.high = b.hi;
    p.speed_hz = std::clamp(b.hz * scale, 0.01, (b.wave == 4 || b.wave == 5) ? 3.0 : 6.0);
    bool ok = false; p.tags = norm_tags(req.tags, &ok); if (!ok) p.tags.clear();
    if (p.tags.empty()) p.tags = {"ai"};
    p.favorite = req.favorite;
    std::string base_id = "ai-" + (purpose.empty() ? std::string("custom") : purpose.substr(0, 24));
    for (auto& c : base_id) if (!std::islower((unsigned char)c) && !std::isdigit((unsigned char)c)) c = '-';
    int variant = int(teach.rejected) + 1;
    for (;;) { p.id = base_id + "-" + std::to_string(variant);
        p.name = "AI " + (purpose.empty() ? std::string("custom") : purpose) + " " + std::to_string(variant);
        if (variant > 1) p.speed_hz = std::clamp(p.speed_hz * (1.0 + 0.1 * (variant - 1)), 0.01, 6.0);
        bool rejected = std::find(teach.rejected_signatures.begin(), teach.rejected_signatures.end(),
                                  preset_signature(p)) != teach.rejected_signatures.end();
        if (!rejected && !lib.find_preset(p.id)) break;
        if (++variant > 50) break; }
    p.note = "proposta AI deterministica locale";
    std::string err;
    out.valid = Library::validate_preset(p, &err);
    out.preset = p;
    int tag_score = int(std::min<std::size_t>(20, lib.favorite_tag_hits(p.tags) * 5));
    int energy_fit = 20 - std::abs(energy - int(std::clamp(p.speed_hz / 3.0, 0.0, 1.0) * 100)) / 5;
    out.score = std::clamp(purpose_score + tag_score + std::max(0, energy_fit), 0, 100);
    out.rationale = std::string(b.why) + "; energia " + std::to_string(energy);
    out.explain = "purpose=" + (purpose.empty() ? std::string("custom") : purpose)
        + " score=" + std::to_string(out.score) + " (purpose " + std::to_string(purpose_score)
        + " + favorite-tag " + std::to_string(tag_score) + " + energy-fit "
        + std::to_string(std::max(0, energy_fit)) + ") wave=" + std::to_string(p.wave)
        + " hz=" + num(p.speed_hz) + " envelope: speed cappata, output bloccato TX OFF"
        + (out.valid ? "" : " INVALID: " + err);
    return out; }
std::string preview_preset(const Library& lib, const Preset& p) {
    std::string err;
    if (!Library::validate_preset(p, &err)) return "invalid: " + err;
    std::string o = "valid";
    if (lib.find_preset(p.id)) o += "; duplicate-id: " + p.id;
    for (auto& q : lib.presets()) if (lower(q.name) == lower(p.name) && q.id != p.id)
        o += "; duplicate-name: " + q.id;
    if ((p.wave == 4 || p.wave == 5) && p.speed_hz > 4.0) o += "; strobe-warning: square/pulse >4 Hz";
    o += "; envelope ok, output bloccato TX OFF";
    return o; }
} // namespace lumen::fx2::fxedit

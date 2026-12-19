#include "lumen/chandepth/chandepth.hpp"
#include "lumen/prog10/prog10.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::chandepth {
namespace {
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
bool has(std::string_view h, std::string_view n) {
    if (n.empty()) return true;
    if (n.size() > h.size()) return false;
    for (size_t i = 0; i + n.size() <= h.size(); i++) {
        bool ok = true;
        for (size_t k = 0; k < n.size(); k++)
            if (std::tolower((unsigned char)h[i + k]) !=
                std::tolower((unsigned char)n[k])) { ok = false; break; }
        if (ok) return true;
    }
    return false;
}
std::string esc(std::string_view s) {
    std::string o; char b[4];
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '_' || c == '.') o += char(c);
        else { std::snprintf(b, sizeof b, "%%%02X", c); o += b; }
    }
    return o;
}
std::string unesc(std::string_view s) {
    std::string o;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size()) {
            o += char(std::stoi(std::string(s.substr(i + 1, 2)), nullptr, 16));
            i += 2;
        } else o += s[i];
    }
    return o;
}
std::vector<std::string> split(std::string_view s, char d) {
    std::vector<std::string> o; size_t a = 0;
    while (true) {
        size_t p = s.find(d, a);
        o.emplace_back(s.substr(a, p == std::string_view::npos ? p : p - a));
        if (p == std::string_view::npos) break;
        a = p + 1;
    }
    return o;
}
std::string jesc(std::string_view s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (c == '\n') o += "\\n";
        else o += c;
    }
    return o;
}
std::string tags_str(const Profile& x) {
    std::string o;
    for (size_t i = 0; i < x.tags.size(); i++) {
        if (i) o += ",";
        o += x.tags[i];
    }
    return o;
}
bool fail(std::string* e, const char* m) { if (e) *e = m; return false; }
bool kind_ok(std::string_view k) {
    return k == "shutter" || k == "strobe" || k == "gobo" ||
           k == "prism" || k == "iris" || k == "color" || k == "custom";
}
bool snap_ok(std::string_view k) {
    return prog10::snapModeFromName(std::string(k)).has_value();
}
// prog10 FunctionBook built from the profile: overlapping ranges are
// refused by add(), so coverage/gaps/label/snap/step are the book's
// real semantics, not re-derived arithmetic.
prog10::FunctionBook book_of(const Profile& x) {
    prog10::FunctionBook book;
    for (const Fn& f : x.functions) {
        prog10::ChannelFunction cf;
        cf.attribute = x.attribute;
        cf.label = f.label;
        cf.lo = f.lo / 1000.0;
        cf.hi = f.hi / 1000.0;
        if (f.snap >= 0) cf.snapValue = f.snap / 1000.0;
        cf.notes = f.notes;
        book.add(cf);
    }
    return book;
}
bool raw_overlap(const Profile& x) {
    std::vector<Fn> v = x.functions;
    std::sort(v.begin(), v.end(),
              [](const Fn& a, const Fn& b) { return a.lo < b.lo; });
    for (size_t i = 1; i < v.size(); i++)
        if (v[i].lo < v[i - 1].hi) return true;
    return false;
}
std::string fns_codec(const Profile& x) {
    std::string o;
    for (size_t i = 0; i < x.functions.size(); i++) {
        const Fn& f = x.functions[i];
        if (i) o += ";";
        o += esc(f.label) + ":" + std::to_string(f.lo) + ":" +
             std::to_string(f.hi) + ":" + std::to_string(f.snap) + ":" +
             esc(f.notes);
    }
    return o;
}
bool parse_fns_codec(std::string_view s, std::vector<Fn>& out) {
    out.clear();
    if (s.empty()) return false;
    try {
        for (auto& part : split(s, ';')) {
            auto t = split(part, ':');
            if (t.size() < 4) return false;
            Fn f;
            f.label = unesc(t[0]);
            f.lo = std::stoi(t[1]);
            f.hi = std::stoi(t[2]);
            f.snap = std::stoi(t[3]);
            if (t.size() > 4) f.notes = unesc(t[4]);
            out.push_back(f);
        }
    } catch (...) { return false; }
    return !out.empty();
}
std::string line_of(const Profile& x) {
    std::ostringstream o;
    o << "profile " << esc(x.id) << ' ' << esc(x.name) << ' ' << esc(x.kind)
      << ' ' << esc(x.snap) << ' ' << esc(x.attribute) << ' '
      << esc(x.fixture_type) << ' ' << x.channel << ' ' << x.bit_depth
      << ' ' << x.probe << ' ' << x.fixture_refs << ' ' << x.cue_refs
      << ' ' << x.preset_refs << ' ' << (x.locked ? 1 : 0) << ' '
      << (x.favorite ? 1 : 0) << ' ' << esc(tags_str(x)) << ' '
      << esc(x.note) << ' ' << esc(fns_codec(x));
    return o.str();
}
bool parse_line(const std::vector<std::string>& t, Profile& x, bool v1) {
    if (t.size() < (v1 ? 6u : 18u)) return false;
    try {
        size_t i = 1;
        x.id = unesc(t[i++]); x.name = unesc(t[i++]); x.kind = unesc(t[i++]);
        if (v1) {
            x.attribute = unesc(t[i++]);
            x.channel = std::stoi(t[i++]);
            x.snap = "centre"; x.fixture_type = "generic";
            x.functions = {{"open", 0, 1000, -1, "v1 default"}};
            return true;
        }
        x.snap = unesc(t[i++]); x.attribute = unesc(t[i++]);
        x.fixture_type = unesc(t[i++]);
        x.channel = std::stoi(t[i++]); x.bit_depth = std::stoi(t[i++]);
        x.probe = std::stoi(t[i++]); x.fixture_refs = std::stoi(t[i++]);
        x.cue_refs = std::stoi(t[i++]); x.preset_refs = std::stoi(t[i++]);
        x.locked = t[i++] != "0"; x.favorite = t[i++] != "0";
        auto tg = unesc(t[i++]);
        x.tags = tg.empty() ? std::vector<std::string>{} : split(tg, ',');
        x.note = unesc(t[i++]);
        return parse_fns_codec(unesc(t[i++]), x.functions);
    } catch (...) { return false; }
}
std::string signature(const Profile& x) {
    return x.id + "|" + x.kind + "|" + x.snap + "|" + x.attribute + "|" +
           std::to_string(x.channel) + "|" + fns_codec(x);
}
std::vector<Fn> segments(const std::vector<std::string>& labels) {
    std::vector<Fn> out;
    int n = int(labels.size());
    for (int i = 0; i < n; i++)
        out.push_back({labels[i], i * 1000 / n, (i + 1) * 1000 / n, -1, ""});
    if (!out.empty()) out.back().hi = 1000;
    return out;
}
} // namespace
std::string functions_text(const Profile& x) {
    std::string o;
    for (size_t i = 0; i < x.functions.size(); i++) {
        const Fn& f = x.functions[i];
        if (i) o += ";";
        o += f.label + ":" + std::to_string(f.lo) + "-" +
             std::to_string(f.hi);
        if (f.snap >= 0) o += "@" + std::to_string(f.snap);
        if (!f.notes.empty()) o += "#" + f.notes;
    }
    return o;
}
bool parse_functions(std::string_view text, std::vector<Fn>& out,
                     std::string* err) {
    out.clear();
    if (text.empty()) return fail(err, "funzioni vuote (label:lo-hi;...)");
    try {
        for (auto& part : split(text, ';')) {
            if (part.empty()) continue;
            Fn f;
            std::string rest = part;
            auto hash = rest.find('#');
            if (hash != std::string::npos) {
                f.notes = rest.substr(hash + 1);
                rest = rest.substr(0, hash);
            }
            auto at = rest.find('@');
            if (at != std::string::npos) {
                f.snap = std::stoi(rest.substr(at + 1));
                rest = rest.substr(0, at);
            }
            auto colon = rest.find(':');
            auto dash = rest.rfind('-');
            if (colon == std::string::npos || dash == std::string::npos ||
                dash <= colon)
                return fail(err, "funzione non valida (label:lo-hi[@snap])");
            f.label = rest.substr(0, colon);
            f.lo = std::stoi(rest.substr(colon + 1, dash - colon - 1));
            f.hi = std::stoi(rest.substr(dash + 1));
            out.push_back(f);
        }
    } catch (...) { return fail(err, "funzioni non numeriche"); }
    if (out.empty()) return fail(err, "funzioni vuote (label:lo-hi;...)");
    return true;
}
Stats stats(const Profile& x) {
    static std::unordered_map<std::string, Stats> cache;
    std::string key = signature(x) + "|" + std::to_string(x.probe) + "|" +
                      std::to_string(x.fixture_refs) + "|" +
                      std::to_string(x.cue_refs) + "|" +
                      std::to_string(x.preset_refs);
    auto hit = cache.find(key);
    if (hit != cache.end()) return hit->second;
    Stats s;
    auto book = book_of(x);
    s.fn_count = double(x.functions.size());
    s.coverage = book.coverage(x.attribute);
    auto gaps = book.gaps(x.attribute);
    s.gap_count = double(gaps.size());
    for (auto& g : gaps) s.gap_total += g.second - g.first;
    s.gap = s.gap_total > 1e-9;
    s.overlap = raw_overlap(x);
    double sum = 0;
    s.min_width = x.functions.empty() ? 0 : 1;
    for (const Fn& f : x.functions) {
        double w = (f.hi - f.lo) / 1000.0;
        sum += w;
        s.min_width = std::min(s.min_width, w);
        s.max_width = std::max(s.max_width, w);
    }
    s.mean_width = x.functions.empty() ? 0 : sum / x.functions.size();
    double probe = x.probe / 1000.0;
    if (auto lab = book.labelFor(x.attribute, probe)) s.probe_label = *lab;
    auto mode = prog10::snapModeFromName(x.snap)
                    .value_or(prog10::SnapMode::Centre);
    if (auto v = book.snap(x.attribute, probe, mode)) s.snap_value = *v * 1000;
    if (auto v = book.step(x.attribute, probe, 1, false))
        s.step_next = *v * 1000;
    if (auto v = book.step(x.attribute, probe, -1, false))
        s.step_prev = *v * 1000;
    s.total_refs = x.fixture_refs + x.cue_refs + x.preset_refs;
    s.valid = !s.overlap && book.validate().empty() &&
              book.size() == x.functions.size();
    s.warnings = int(book.validate().size());
    if (s.overlap) s.warnings++;
    if (s.gap) s.warnings++;
    if (s.probe_label.empty()) s.warnings++;
    if (s.min_width > 0 && s.min_width < 0.01) s.warnings++;
    if (s.total_refs > 5000) s.warnings++;
    s.confidence = std::clamp(1.0 - 0.15 * s.warnings -
                                  (1.0 - s.coverage) * 0.4, 0.0, 1.0);
    double sc = 100;
    if (!s.valid) sc -= 45;
    if (s.overlap) sc -= 25;
    sc -= (1.0 - s.coverage) * 30;
    if (s.probe_label.empty()) sc -= 10;
    if (s.min_width > 0 && s.min_width < 0.01) sc -= 8;
    if (s.total_refs > 5000) sc -= 8;
    sc -= std::min(12, s.warnings * 3);
    s.score = int(std::clamp(std::lround(sc), 0L, 100L));
    s.grade = s.score >= 90 ? "A" : s.score >= 75 ? "B"
              : s.score >= 60 ? "C" : s.score >= 40 ? "D" : "F";
    if (cache.size() > 20000) cache.clear();
    cache.emplace(key, s);
    return s;
}
bool validate(const Profile& x, std::string* err) {
    if (x.id.empty() || x.name.empty()) return fail(err, "id/nome vuoti");
    if (!kind_ok(x.kind))
        return fail(err, "kind sconosciuto (shutter/strobe/gobo/prism/iris/color/custom)");
    if (!snap_ok(x.snap))
        return fail(err, "snap mode sconosciuto (prog10)");
    if (x.attribute.empty()) return fail(err, "attributo vuoto");
    if (x.channel < 1 || x.channel > 512)
        return fail(err, "canale fuori range 1..512");
    if (x.bit_depth != 8 && x.bit_depth != 16)
        return fail(err, "bit depth 8 o 16");
    if (x.probe < 0 || x.probe > 1000)
        return fail(err, "probe fuori range 0..1000 milli");
    if (x.fixture_refs < 0 || x.fixture_refs > 100000 ||
        x.cue_refs < 0 || x.cue_refs > 100000 ||
        x.preset_refs < 0 || x.preset_refs > 100000)
        return fail(err, "riferimenti fuori range 0..100000");
    if (x.functions.empty() || x.functions.size() > 64)
        return fail(err, "funzioni 1..64");
    std::set<std::string> labels;
    for (const Fn& f : x.functions) {
        if (f.label.empty()) return fail(err, "label funzione vuota");
        if (!labels.insert(lower(f.label)).second)
            return fail(err, "label funzione duplicata");
        if (f.lo < 0 || f.hi > 1000 || f.lo >= f.hi)
            return fail(err, "range funzione non valido (0<=lo<hi<=1000)");
        if (f.snap != -1 && (f.snap < f.lo || f.snap > f.hi))
            return fail(err, "snap fuori dal range della funzione");
    }
    if (x.tags.size() > 16) return fail(err, "troppi tag (max 16)");
    return true;
}
Registry::Registry() {
    Profile a; a.id = "shutter-concert"; a.name = "Shutter concerto";
    a.kind = "shutter"; a.snap = "centre"; a.attribute = "shutter";
    a.fixture_type = "beam"; a.channel = 1; a.bit_depth = 8; a.probe = 300;
    a.fixture_refs = 24; a.cue_refs = 120; a.preset_refs = 40;
    a.functions = {{"closed", 0, 50, 0, ""}, {"open", 50, 550, -1, ""},
                   {"strobe slow", 550, 750, -1, ""},
                   {"strobe fast", 750, 950, -1, ""},
                   {"random strobe", 950, 1000, -1, ""}};
    a.favorite = true; a.tags = {"concert", "shutter"};
    a.note = "seed etichettato demo, intent non applicato";
    Profile b; b.id = "gobo-theatre"; b.name = "Gobo teatro";
    b.kind = "gobo"; b.snap = "centre"; b.attribute = "gobo";
    b.fixture_type = "spot"; b.channel = 9; b.bit_depth = 8; b.probe = 200;
    b.fixture_refs = 12; b.cue_refs = 200; b.preset_refs = 60;
    b.functions = segments({"open", "gobo 1", "gobo 2", "gobo 3",
                            "gobo 4", "gobo 5", "gobo 6", "gobo 7"});
    b.tags = {"theatre", "gobo"};
    Profile c; c.id = "prism-festival"; c.name = "Prism festival";
    c.kind = "prism"; c.snap = "keep-if-inside"; c.attribute = "prism";
    c.fixture_type = "beam"; c.channel = 12; c.bit_depth = 16;
    c.probe = 750; c.fixture_refs = 32; c.cue_refs = 80;
    c.preset_refs = 25;
    c.functions = {{"out", 0, 500, 0, ""}, {"in", 500, 1000, 1000, ""}};
    c.tags = {"festival", "prism"};
    profiles_ = {a, b, c};
    Profile t = a; t.id = "tpl-concert"; t.name = "Concert shutter";
    templates_.push_back(t);
    t = b; t.id = "tpl-theatre"; t.name = "Theatre gobo";
    templates_.push_back(t);
    t = c; t.id = "tpl-festival"; t.name = "Festival prism";
    templates_.push_back(t);
    log("seed demo (TX OFF)");
}
const Profile* Registry::find(std::string_view id) const {
    for (auto& x : profiles_) if (x.id == id) return &x;
    return nullptr;
}
Profile* Registry::find_mut(std::string_view id) {
    for (auto& x : profiles_) if (x.id == id) return &x;
    return nullptr;
}
bool Registry::upsert(Profile x, std::string* err) {
    if (!validate(x, err)) return false;
    if (auto* q = find_mut(x.id)) {
        if (q->locked && !(x == *q))
            return fail(err, "profilo bloccato (locked)");
        *q = std::move(x);
    } else profiles_.push_back(std::move(x));
    log("upsert");
    return true;
}
bool Registry::remove(std::string_view id, std::string* err) {
    auto* q = find_mut(id);
    if (!q) return fail(err, "profilo non trovato");
    if (q->locked) return fail(err, "profilo bloccato (locked)");
    profiles_.erase(std::remove_if(profiles_.begin(), profiles_.end(),
                                   [&](const Profile& x) {
                                       return x.id == id;
                                   }),
                    profiles_.end());
    log("remove");
    return true;
}
bool Registry::duplicate(std::string_view id, std::string nid,
                         std::string* err) {
    auto* q = find(id);
    if (!q) return fail(err, "profilo non trovato");
    if (find(nid)) return fail(err, "id duplicato");
    Profile x = *q; x.id = nid; x.name += " copy"; x.locked = false;
    return upsert(std::move(x), err);
}
bool Registry::rename(std::string_view id, std::string name,
                      std::string* err) {
    auto* q = find_mut(id);
    if (!q) return fail(err, "profilo non trovato");
    if (q->locked) return fail(err, "profilo bloccato (locked)");
    if (name.empty()) return fail(err, "nome vuoto");
    q->name = std::move(name); log("rename");
    return true;
}
bool Registry::move(std::string_view id, int delta, std::string* err) {
    int i = -1;
    for (int k = 0; k < (int)profiles_.size(); k++)
        if (profiles_[k].id == id) i = k;
    if (i < 0) return fail(err, "profilo non trovato");
    int j = std::clamp(i + delta, 0, (int)profiles_.size() - 1);
    Profile x = profiles_[i];
    profiles_.erase(profiles_.begin() + i);
    profiles_.insert(profiles_.begin() + j, x);
    log("move");
    return true;
}
bool Registry::set_locked(std::string_view id, bool v, std::string* err) {
    auto* q = find_mut(id);
    if (!q) return fail(err, "profilo non trovato");
    q->locked = v; log("lock");
    return true;
}
bool Registry::set_favorite(std::string_view id, bool v, std::string* err) {
    auto* q = find_mut(id);
    if (!q) return fail(err, "profilo non trovato");
    q->favorite = v; log("favorite");
    return true;
}
bool Registry::set_note(std::string_view id, std::string note,
                        std::string* err) {
    auto* q = find_mut(id);
    if (!q) return fail(err, "profilo non trovato");
    if (q->locked) return fail(err, "profilo bloccato (locked)");
    q->note = std::move(note); log("note");
    return true;
}
BatchResult Registry::batch(const std::vector<std::string>& ids,
                            std::string_view op, std::string_view arg,
                            int num) {
    BatchResult r;
    std::set<std::string> seen;
    for (auto& id : ids) {
        if (!seen.insert(id).second) continue;
        auto* q = find_mut(id);
        if (!q) { r.missing++; continue; }
        bool unlock_op = (op == "unlock" || op == "lock" ||
                          op == "favorite" || op == "unfavorite");
        if (q->locked && !unlock_op) { r.skipped_locked++; continue; }
        bool ok = true;
        if (op == "delete") ok = remove(id);
        else if (op == "favorite") q->favorite = true;
        else if (op == "unfavorite") q->favorite = false;
        else if (op == "lock") q->locked = true;
        else if (op == "unlock") q->locked = false;
        else if (op == "add-tag") {
            if (std::find(q->tags.begin(), q->tags.end(), arg) ==
                    q->tags.end() && q->tags.size() < 16)
                q->tags.emplace_back(arg);
            else ok = false;
        } else if (op == "remove-tag") {
            auto it = std::find(q->tags.begin(), q->tags.end(), arg);
            if (it != q->tags.end()) q->tags.erase(it); else ok = false;
        } else if (op == "prefix-name") q->name = std::string(arg) + q->name;
        else if (op == "channel") {
            int v = std::clamp(q->channel + num, 1, 512);
            ok = v != q->channel; q->channel = v;
        } else if (op == "probe") {
            int v = std::clamp(q->probe + num, 0, 1000);
            ok = v != q->probe; q->probe = v;
        } else if (op == "fixture-refs") {
            int v = std::clamp(q->fixture_refs + num, 0, 100000);
            ok = v != q->fixture_refs; q->fixture_refs = v;
        } else if (op == "cue-refs") {
            int v = std::clamp(q->cue_refs + num, 0, 100000);
            ok = v != q->cue_refs; q->cue_refs = v;
        } else if (op == "preset-refs") {
            int v = std::clamp(q->preset_refs + num, 0, 100000);
            ok = v != q->preset_refs; q->preset_refs = v;
        } else if (op == "kind") {
            ok = kind_ok(arg) && q->kind != arg;
            if (ok) q->kind = std::string(arg);
        } else if (op == "snap") {
            ok = snap_ok(arg) && q->snap != arg;
            if (ok) q->snap = std::string(arg);
        } else if (op == "bit-depth") {
            int v = arg == "16" ? 16 : arg == "8" ? 8 : 0;
            ok = v != 0 && q->bit_depth != v;
            if (ok) q->bit_depth = v;
        } else ok = false;
        if (ok) r.changed++;
    }
    log("batch " + std::string(op));
    return r;
}
std::vector<Profile> Registry::search(std::string_view text, int sort_idx,
                                      bool desc, std::string_view tag,
                                      bool fav, bool locked) const {
    std::vector<Profile> o;
    std::string needle = lower(std::string(text));
    for (auto& x : profiles_) {
        if (fav && !x.favorite) continue;
        if (locked && !x.locked) continue;
        if (!tag.empty() &&
            std::find(x.tags.begin(), x.tags.end(), tag) == x.tags.end())
            continue;
        if (!needle.empty()) {
            std::string hay = lower(x.id + " " + x.name + " " + x.kind +
                                    " " + x.snap + " " + x.attribute +
                                    " " + x.fixture_type + " " +
                                    functions_text(x) + " " +
                                    tags_str(x) + " " + x.note);
            if (hay.find(needle) == std::string::npos) continue;
        }
        o.push_back(x);
    }
    if (sort_idx == 6)
        std::sort(o.begin(), o.end(), [&](auto& a, auto& b) {
            return desc ? a.name > b.name : a.name < b.name;
        });
    else if (sort_idx > 0) {
        std::vector<std::pair<double, size_t>> keys;
        keys.reserve(o.size());
        for (size_t i = 0; i < o.size(); i++) {
            Stats st; if (sort_idx != 1) st = stats(o[i]);
            double k = 0;
            switch (sort_idx) {
                case 1: k = o[i].channel; break;
                case 2: k = st.coverage; break;
                case 3: k = st.score; break;
                case 4: k = st.fn_count; break;
                case 5: k = st.gap_total; break;
                default: k = 0;
            }
            keys.emplace_back(k, i);
        }
        std::sort(keys.begin(), keys.end(), [&](auto& a, auto& b) {
            return desc ? a.first > b.first : a.first < b.first;
        });
        std::vector<Profile> sorted; sorted.reserve(o.size());
        for (auto& k : keys) sorted.push_back(o[k.second]);
        o = std::move(sorted);
    } else if (desc) std::reverse(o.begin(), o.end());
    return o;
}
std::vector<std::string> Registry::diagnostics() const {
    std::vector<std::string> o;
    std::set<std::string> names;
    for (auto& x : profiles_) {
        auto s = stats(x);
        if (!s.valid)
            o.push_back(x.id + ": set funzioni non valido (prog10 validate)");
        if (s.overlap)
            o.push_back(x.id + ": range funzioni sovrapposti");
        if (s.gap)
            o.push_back(x.id + ": copertura incompleta (gap nel range)");
        if (s.probe_label.empty())
            o.push_back(x.id + ": probe in un gap (nessuna label)");
        if (s.min_width > 0 && s.min_width < 0.01)
            o.push_back(x.id + ": funzione piu stretta di 1% (hint)");
        if (s.total_refs > 5000)
            o.push_back(x.id + ": oltre 5000 riferimenti (hint)");
        if (x.cue_refs == 0)
            o.push_back(x.id + ": nessun riferimento cue dichiarato");
        if (x.tags.empty()) o.push_back(x.id + ": nessun tag");
        if (!names.insert(lower(x.name)).second)
            o.push_back(x.id + ": nome duplicato");
    }
    if (profiles_.empty()) o.push_back("registro vuoto");
    return o;
}
std::string Registry::report(int fmt) const {
    std::ostringstream o;
    if (fmt == 1)
        o << "id,name,kind,snap,attribute,fixture_type,channel,bit_depth,"
             "probe,functions,coverage,gap_total,probe_label,snap_value,"
             "total_refs,confidence,score,grade,locked,favorite,tags\n";
    else if (fmt == 2)
        o << "| id | name | kind | attribute | ch | coverage | grade |\n"
             "|---|---|---|---|---|---|---|\n";
    else
        o << "CHANNEL-FUNCTION EDITOR REPORT (registry, intent only, "
             "prog10 FunctionBook preview, TX OFF)\n";
    for (auto& x : profiles_) {
        auto s = stats(x); char buf[1536];
        if (fmt == 1)
            std::snprintf(buf, sizeof buf,
                "%s,%s,%s,%s,%s,%s,%d,%d,%d,%.0f,%.3f,%.3f,%s,%.0f,%.0f,"
                "%.3f,%d,%s,%d,%d,%s\n",
                x.id.c_str(), x.name.c_str(), x.kind.c_str(),
                x.snap.c_str(), x.attribute.c_str(),
                x.fixture_type.c_str(), x.channel, x.bit_depth, x.probe,
                s.fn_count, s.coverage, s.gap_total,
                s.probe_label.c_str(), s.snap_value, s.total_refs,
                s.confidence, s.score, s.grade.c_str(),
                x.locked ? 1 : 0, x.favorite ? 1 : 0,
                tags_str(x).c_str());
        else if (fmt == 2)
            std::snprintf(buf, sizeof buf,
                "| %s | %s | %s | %s | %d | %.2f | %s |\n",
                x.id.c_str(), x.name.c_str(), x.kind.c_str(),
                x.attribute.c_str(), x.channel, s.coverage,
                s.grade.c_str());
        else
            std::snprintf(buf, sizeof buf,
                "%s %s kind=%s snap=%s attr=%s type=%s ch=%d %dbit "
                "probe=%d label=%s snapVal=%.0f fns=%.0f coverage=%.2f "
                "gaps=%.0f/%.2f widths=%.3f..%.3f totalRefs=%.0f "
                "confidence=%.2f score=%d%s%s%s\n",
                x.id.c_str(), x.name.c_str(), x.kind.c_str(),
                x.snap.c_str(), x.attribute.c_str(),
                x.fixture_type.c_str(), x.channel, x.bit_depth, x.probe,
                s.probe_label.empty() ? "-" : s.probe_label.c_str(),
                s.snap_value, s.fn_count, s.coverage, s.gap_count,
                s.gap_total, s.min_width, s.max_width, s.total_refs,
                s.confidence, s.score, s.grade.c_str(),
                x.locked ? " locked" : "", s.overlap ? " OVERLAP" : "");
        o << buf;
    }
    return o.str();
}
std::string Registry::encode() const {
    std::ostringstream o; o << "LUMEN-CHAN-2\n";
    o << "safety txOff=1 intentOnly=1 previewOnly=1\n";
    for (auto& x : profiles_) o << line_of(x) << "\n";
    for (auto& t : templates_) o << "template " << line_of(t).substr(8) << "\n";
    for (auto& s : saved_) o << "saved " << esc(s.first) << ' '
                             << esc(s.second) << "\n";
    for (auto& s : teach_excluded_) o << "teach-excluded " << esc(s) << "\n";
    o << "end\n";
    return o.str();
}
std::string Registry::snapshot() const {
    return "LUMEN-CHAN-SNAPSHOT-1\n" + encode();
}
bool Registry::decode(std::string_view data, std::string* err) {
    if (has(data, "txOff=0") || has(data, "txOff=false"))
        return fail(err, "payload txOff false rifiutato");
    auto lines = split(data, '\n'); size_t i = 0;
    if (i < lines.size() && lines[i] == "LUMEN-CHAN-SNAPSHOT-1") i++;
    bool v1 = false;
    if (i < lines.size() && lines[i] == "LUMEN-CHAN-1") v1 = true;
    else if (!(i < lines.size() && lines[i] == "LUMEN-CHAN-2"))
        return fail(err, "header codec non riconosciuto");
    i++;
    Registry tmp; tmp.profiles_.clear(); tmp.templates_.clear();
    tmp.saved_.clear();
    for (; i < lines.size(); i++) {
        auto& t = lines[i];
        if (t.empty() || t == "end") continue;
        auto tok = split(t, ' ');
        if (tok[0] == "safety") continue;
        if (tok[0] == "profile" || tok[0] == "template") {
            Profile x;
            if (!parse_line(tok, x, v1) || !validate(x, err))
                return fail(err, "riga profilo non valida");
            (tok[0] == "profile" ? tmp.profiles_ : tmp.templates_)
                .push_back(x);
        } else if (tok[0] == "saved" && tok.size() >= 3)
            tmp.saved_.emplace_back(unesc(tok[1]), unesc(tok[2]));
        else if (tok[0] == "teach-excluded" && tok.size() >= 2)
            tmp.teach_excluded_.push_back(unesc(tok[1]));
        else return fail(err, "riga codec sconosciuta");
    }
    std::set<std::string> ids;
    for (auto& x : tmp.profiles_)
        if (!ids.insert(x.id).second)
            return fail(err, "id duplicati nel codec");
    profiles_ = tmp.profiles_; templates_ = tmp.templates_;
    saved_ = tmp.saved_; teach_excluded_ = tmp.teach_excluded_;
    staged_.clear(); log("decode");
    return true;
}
bool Registry::import_policy(std::string_view data, int policy,
                             std::string* err, BatchResult* counts) {
    Registry tmp;
    if (!tmp.decode(data, err)) return false;
    BatchResult r;
    if (policy == 0)
        for (auto& x : tmp.profiles_)
            if (find(x.id)) return fail(err, "conflitto id (policy reject)");
    for (auto x : tmp.profiles_) {
        auto* q = find_mut(x.id);
        if (!q) { profiles_.push_back(x); r.changed++; continue; }
        if (policy == 1) { r.missing++; continue; }
        if (policy == 2) {
            if (q->locked) { r.skipped_locked++; continue; }
            *q = x; r.changed++; continue;
        }
        if (policy == 3) {
            std::string base = x.id + "-imported"; x.id = base; int k = 2;
            while (find(x.id)) x.id = base + std::to_string(k++);
            x.locked = false; profiles_.push_back(x); r.changed++;
            continue;
        }
        r.missing++;
    }
    if (counts) *counts = r;
    log("import");
    return true;
}
bool Registry::add_template_from(std::string_view pid, std::string tid,
                                 std::string name, std::string* err) {
    auto* q = find(pid);
    if (!q) return fail(err, "profilo non trovato");
    for (auto& t : templates_)
        if (t.id == tid) return fail(err, "template duplicato");
    Profile t = *q; t.id = tid; t.name = name; t.locked = false;
    templates_.push_back(t); log("template-add");
    return true;
}
bool Registry::rename_template(std::string_view tid, std::string name,
                               std::string* err) {
    for (auto& t : templates_)
        if (t.id == tid) {
            if (name.empty()) return fail(err, "nome vuoto");
            t.name = std::move(name);
            return true;
        }
    return fail(err, "template non trovato");
}
bool Registry::remove_template(std::string_view tid, std::string* err) {
    auto n = templates_.size();
    templates_.erase(std::remove_if(templates_.begin(), templates_.end(),
                                    [&](const Profile& t) {
                                        return t.id == tid;
                                    }),
                     templates_.end());
    return templates_.size() != n ? true
                                  : fail(err, "template non trovato");
}
bool Registry::instantiate_template(std::string_view tid, std::string id,
                                    std::string name, std::string* err) {
    for (auto& t : templates_)
        if (t.id == tid) {
            Profile x = t; x.id = id; x.name = name; x.locked = false;
            if (find(id)) return fail(err, "id duplicato");
            return upsert(std::move(x), err);
        }
    return fail(err, "template non trovato");
}
bool Registry::save_search(std::string name, std::string query,
                           std::string* err) {
    if (name.empty()) return fail(err, "nome ricerca vuoto");
    for (auto& s : saved_)
        if (s.first == name) { s.second = query; return true; }
    saved_.emplace_back(std::move(name), std::move(query));
    return true;
}
std::optional<std::string> Registry::saved_search(
    std::string_view name) const {
    for (auto& s : saved_) if (s.first == name) return s.second;
    return std::nullopt;
}
bool Registry::delete_saved_search(std::string_view name) {
    auto n = saved_.size();
    saved_.erase(std::remove_if(saved_.begin(), saved_.end(),
                                [&](auto& s) { return s.first == name; }),
                 saved_.end());
    return saved_.size() != n;
}
std::vector<std::string> Registry::saved_search_names() const {
    std::vector<std::string> o;
    for (auto& s : saved_) o.push_back(s.first);
    return o;
}
std::string Registry::ai_read() const {
    std::ostringstream o;
    o << "profiles=" << profiles_.size()
      << " templates=" << templates_.size() << " previewOnly=1 txOff=1";
    for (auto& x : profiles_) {
        auto s = stats(x);
        o << "\n" << x.id << " kind " << x.kind << " attr " << x.attribute
          << " ch " << x.channel << " fns " << s.fn_count
          << " coverage " << s.coverage << " probeLabel "
          << (s.probe_label.empty() ? "-" : s.probe_label)
          << " grade " << s.grade << (s.overlap ? " overlap" : "");
    }
    return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view purpose,
                                          std::string_view tags,
                                          bool fav_only, int energy,
                                          std::string* err) const {
    struct Base { const char* name; const char* kind; const char* attr;
                  const char* type; int channel; int cues; };
    static const Base bases[] = {
        {"concert", "shutter", "shutter", "beam", 1, 120},
        {"theatre", "gobo", "gobo", "spot", 9, 200},
        {"club", "strobe", "strobe", "beam", 2, 60},
        {"broadcast", "iris", "iris", "spot", 11, 150},
        {"corporate", "prism", "prism", "wash", 12, 20},
        {"worship", "color", "colorwheel", "wash", 6, 90},
        {"festival", "gobo", "gobo", "beam", 9, 80},
        {"custom", "shutter", "shutter", "generic", 1, 50}};
    const Base* bs = &bases[7];
    for (auto& b : bases) if (purpose == b.name) bs = &b;
    auto want = tags.empty() ? std::vector<std::string>{} : split(tags, ',');
    Proposal best; bool have = false;
    for (int variant = 0; variant < 8; variant++) {
        Profile x;
        x.id = "ai-" + std::string(bs->name) +
               (variant ? "-" + std::to_string(variant) : "");
        x.name = "AI " + std::string(bs->name) + " " + bs->kind;
        x.kind = bs->kind; x.attribute = bs->attr;
        x.fixture_type = bs->type;
        x.snap = variant % 2 ? "keep-if-inside" : "centre";
        x.channel = std::clamp(bs->channel + variant, 1, 512);
        x.bit_depth = variant % 3 == 2 ? 16 : 8;
        x.probe = std::clamp(energy * 10, 0, 1000);
        x.cue_refs = std::clamp(bs->cues + energy, 0, 100000);
        x.preset_refs = bs->cues / 3;
        x.fixture_refs = 8 + variant * 4;
        // Deterministic full-coverage function set per kind; energy
        // widens gobo/color segment counts within 4..12.
        int segs = std::clamp(4 + energy / 15, 4, 12);
        if (x.kind == "shutter")
            x.functions = {{"closed", 0, 50, 0, ""},
                           {"open", 50, 550, -1, ""},
                           {"strobe slow", 550, 750, -1, ""},
                           {"strobe fast", 750, 950, -1, ""},
                           {"random strobe", 950, 1000, -1, ""}};
        else if (x.kind == "strobe")
            x.functions = {{"off", 0, 50, 0, ""},
                           {"slow", 50, 500, -1, ""},
                           {"fast", 500, 1000, -1, ""}};
        else if (x.kind == "iris")
            x.functions = {{"closed", 0, 50, 0, ""},
                           {"open", 50, 1000, -1, ""}};
        else if (x.kind == "prism")
            x.functions = {{"out", 0, 500, 0, ""},
                           {"in", 500, 1000, 1000, ""}};
        else {
            std::vector<std::string> labels;
            labels.push_back(x.kind == "color" ? "open white" : "open");
            for (int i = 1; i < segs; i++)
                labels.push_back(std::string(bs->kind) + " " +
                                 std::to_string(i));
            x.functions = segments(labels);
        }
        x.tags = {std::string(bs->name)};
        x.tags.insert(x.tags.end(), want.begin(), want.end());
        x.note = "proposta AI deterministica, intent da verificare";
        if (find(x.id)) continue;
        if (std::find(teach_excluded_.begin(), teach_excluded_.end(),
                      signature(x)) != teach_excluded_.end())
            continue;
        double score = 50 - std::abs(energy - 50) * 0.2 - variant * 2;
        for (auto& q : profiles_) {
            if (fav_only && !q.favorite) continue;
            for (auto& t : x.tags)
                if (std::find(q.tags.begin(), q.tags.end(), t) !=
                    q.tags.end())
                    score += 4;
            if (q.favorite) score += 2;
        }
        auto s = stats(x);
        if (!s.valid) score -= 40;
        if (s.overlap) score -= 15;
        score += (s.score - 70) * 0.1 + s.coverage * 5;
        if (!have || score > best.score) {
            best = {x, score, std::string(bs->name),
                    "kind/attributo scopo + tag preferiti + copertura/"
                    "funzioni prog10"};
            have = true;
        }
    }
    if (!have) {
        if (err) *err = "nessuna proposta (id/teach esclusi)";
        return std::nullopt;
    }
    return best;
}
std::string Registry::preview(const Proposal& p) const {
    std::string err; auto s = stats(p.profile);
    std::ostringstream o;
    o << (validate(p.profile, &err) ? "valid" : "invalid: " + err)
      << (find(p.profile.id) ? " duplicate-id" : "")
      << (s.overlap ? " overlap" : "") << " kind " << p.profile.kind
      << " attr " << p.profile.attribute << " ch " << p.profile.channel
      << " fns " << s.fn_count << " coverage " << s.coverage
      << " probeLabel "
      << (s.probe_label.empty() ? "-" : s.probe_label)
      << " snapVal " << s.snap_value << " grade " << s.grade
      << " score " << p.score << " previewOnly=1 txOff=1";
    return o.str();
}
bool Registry::apply_proposal(const Proposal& p, std::string* err) {
    if (find(p.profile.id)) return fail(err, "id duplicato");
    if (!validate(p.profile, err)) return false;
    profiles_.push_back(p.profile); log("ai-apply");
    return true;
}
bool Registry::teach(std::string_view verdict, const Proposal& p,
                     std::string* err) {
    if (verdict == "accept") { log("teach-accept"); return true; }
    if (verdict == "reject") {
        teach_excluded_.push_back(signature(p.profile));
        log("teach-reject");
        return true;
    }
    if (verdict == "edit") { log("teach-edit"); return true; }
    return fail(err, "verdict teach sconosciuto");
}
std::string Registry::explain(const Proposal& p) const {
    std::ostringstream o;
    o << "purpose=" << p.purpose << " score=" << p.score
      << " rationale=" << p.rationale << " inputs=registry "
      << profiles_.size() << " profiles, teach-excluded "
      << teach_excluded_.size()
      << " envelope=canale 1..512, range milli 0..1000 senza overlap, "
         "copertura prog10, intent only, output bloccato (TX OFF)";
    return o.str();
}
bool Registry::stage_intent(std::string_view id, std::string* err) {
    auto* q = find(id);
    if (!q) return fail(err, "profilo non trovato");
    if (!validate(*q, err)) return false;
    auto s = stats(*q);
    if (!s.valid || s.overlap)
        return fail(err, "overlap/set non valido: intent rifiutato");
    if (s.coverage < 0.99)
        return fail(err, "copertura <99%: intent rifiutato");
    staged_ = std::string(id); log("stage-intent");
    return true;
}
bool Registry::request_output(bool on, std::string* err) const {
    if (on) return fail(err, "output bloccato: demo mode, TX OFF (interlock)");
    return true;
}
std::string Registry::state_json(std::string_view text, int sort_idx,
                                 bool desc, std::string_view tag, bool fav,
                                 bool locked) const {
    auto rows = search(text, sort_idx, desc, tag, fav, locked);
    std::string o; o.reserve(256 + rows.size() * 640);
    char buf[2048];
    std::snprintf(buf, sizeof buf,
        "{\"txOff\":true,\"previewOnly\":true,\"count\":%zu,\"shown\":%zu,"
        "\"staged\":\"%s\",\"profiles\":[",
        profiles_.size(), rows.size(), jesc(staged_).c_str());
    o += buf;
    for (size_t i = 0; i < rows.size(); i++) {
        auto& x = rows[i]; auto s = stats(x);
        if (i) o += ',';
        std::snprintf(buf, sizeof buf,
            "{\"id\":\"%s\",\"name\":\"%s\",\"kind\":\"%s\","
            "\"snap\":\"%s\",\"attribute\":\"%s\",\"fixtureType\":\"%s\","
            "\"channel\":%d,\"bitDepth\":%d,\"probe\":%d,"
            "\"fixtureRefs\":%d,\"cueRefs\":%d,\"presetRefs\":%d,"
            "\"functions\":\"%s\",\"locked\":%s,\"favorite\":%s,"
            "\"note\":\"%s\",\"tags\":[",
            jesc(x.id).c_str(), jesc(x.name).c_str(),
            jesc(x.kind).c_str(), jesc(x.snap).c_str(),
            jesc(x.attribute).c_str(), jesc(x.fixture_type).c_str(),
            x.channel, x.bit_depth, x.probe, x.fixture_refs, x.cue_refs,
            x.preset_refs, jesc(functions_text(x)).c_str(),
            x.locked ? "true" : "false", x.favorite ? "true" : "false",
            jesc(x.note).c_str());
        o += buf;
        for (size_t k = 0; k < x.tags.size(); k++) {
            if (k) o += ',';
            o += '"'; o += jesc(x.tags[k]); o += '"';
        }
        std::snprintf(buf, sizeof buf,
            "],\"valid\":%s,\"coverage\":%.4f,\"gapTotal\":%.4f,"
            "\"fnCount\":%.0f,\"gapCount\":%.0f,\"minWidth\":%.4f,"
            "\"maxWidth\":%.4f,\"meanWidth\":%.4f,\"probeLabel\":\"%s\","
            "\"snapValue\":%.0f,\"stepNext\":%.0f,\"stepPrev\":%.0f,"
            "\"totalRefs\":%.0f,\"confidence\":%.3f,\"score\":%d,"
            "\"grade\":\"%s\",\"overlap\":%s,\"gap\":%s}",
            s.valid ? "true" : "false", s.coverage, s.gap_total,
            s.fn_count, s.gap_count, s.min_width, s.max_width,
            s.mean_width, jesc(s.probe_label).c_str(), s.snap_value,
            s.step_next, s.step_prev, s.total_refs, s.confidence,
            s.score, s.grade.c_str(), s.overlap ? "true" : "false",
            s.gap ? "true" : "false");
        o += buf;
    }
    o += "],\"templates\":[";
    for (size_t i = 0; i < templates_.size(); i++) {
        if (i) o += ',';
        std::snprintf(buf, sizeof buf, "{\"id\":\"%s\",\"name\":\"%s\"}",
                      jesc(templates_[i].id).c_str(),
                      jesc(templates_[i].name).c_str());
        o += buf;
    }
    o += "],\"savedSearches\":[";
    for (size_t i = 0; i < saved_.size(); i++) {
        if (i) o += ',';
        o += '"'; o += jesc(saved_[i].first); o += '"';
    }
    o += "],\"diagnostics\":[";
    auto d = diagnostics();
    for (size_t i = 0; i < d.size(); i++) {
        if (i) o += ',';
        o += '"'; o += jesc(d[i]); o += '"';
    }
    o += "],\"audit\":[";
    size_t start = audit_.size() > 8 ? audit_.size() - 8 : 0;
    for (size_t i = start; i < audit_.size(); i++) {
        if (i > start) o += ',';
        o += '"'; o += jesc(audit_[i]); o += '"';
    }
    o += "]}";
    return o;
}
} // namespace lumen::chandepth

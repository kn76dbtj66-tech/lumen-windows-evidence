// S02.06 palette implementation (Vega). Stdlib only, deterministic.
#include "lumen/palette/palette.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>

namespace lumen::palette {
namespace {

bool starts_with(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}
std::vector<std::string> words(const std::string& norm) {
    std::vector<std::string> out; std::string cur;
    for (char c : norm) {
        if (c == ' ') { if (!cur.empty()) { out.push_back(cur); cur.clear(); } }
        else cur += c;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
// IT -> EN canonical synonym expansion for query tokens (and vice versa via
// aliases on entries). Keeps "faro wash" / "scena ritornello" working.
const std::map<std::string, std::string>& synonyms() {
    static const std::map<std::string, std::string> m = {
        {"faro", "fixture"}, {"fari", "fixture"}, {"luce", "fixture"},
        {"luci", "fixture"}, {"proiettore", "fixture"},
        {"gruppo", "group"}, {"gruppi", "group"},
        {"scena", "cue"}, {"scene", "cue"}, {"quadro", "cue"},
        {"esecutore", "executor"}, {"fader", "executor"},
        {"pagina", "page"}, {"pagine", "page"},
        {"azione", "action"}, {"comando", "action"}, {"comandi", "action"},
        {"ritornello", "chorus"}, {"strofa", "verse"}, {"ponte", "bridge"},
        {"ingresso", "intro"}, {"finale", "finale"}, {"buio", "blackout"},
        {"colore", "color"}, {"colori", "color"}, {"posizione", "position"},
        {"movimento", "movement"}, {"salva", "save"}, {"apri", "open"},
        {"chiudi", "close"}, {"cerca", "search"}, {"vai", "go"},
        {"rosso", "red"}, {"blu", "blue"}, {"verde", "green"},
        {"ambra", "amber"}, {"bianco", "white"}, {"caldo", "warm"},
        {"freddo", "cold"}, {"pubblico", "audience"}, {"palco", "stage"},
        {"frontale", "front"}, {"controluce", "backlight"},
    };
    return m;
}
std::string expand_synonyms(const std::string& norm) {
    std::string out;
    for (const auto& w : words(norm)) {
        if (!out.empty()) out += ' ';
        out += w;
        auto it = synonyms().find(w);
        if (it != synonyms().end()) { out += ' '; out += it->second; }
    }
    return out;
}
// Subsequence score 0..1: bonuses for consecutive + word-boundary hits.
double subsequence_score(const std::string& q, const std::string& t) {
    if (q.empty() || t.empty()) return 0.0;
    std::size_t qi = 0; int score = 0; bool prev_hit = false;
    for (std::size_t i = 0; i < t.size() && qi < q.size(); ++i) {
        if (t[i] == q[qi]) {
            score += 10;
            if (prev_hit) score += 8;
            if (i == 0 || t[i - 1] == ' ') score += 6;
            ++qi; prev_hit = true;
        } else prev_hit = false;
    }
    if (qi < q.size()) return 0.0;
    double base = static_cast<double>(score) / (24.0 * static_cast<double>(q.size()));
    double len_pen = static_cast<double>(q.size()) / static_cast<double>(t.size());
    return std::min(1.0, base * 0.7 + len_pen * 0.3);
}
int recency_bonus(std::uint64_t last, std::uint64_t now) {
    if (last == 0 || now == 0 || last > now) return 0;
    double age = static_cast<double>(now - last);
    return static_cast<int>(std::lround(80.0 * std::exp(-age / 3600.0)));
}
std::string json_escape(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (static_cast<unsigned char>(c) < 0x20) out += ' ';
        else out += c;
    }
    return out;
}

struct Scored { int score; Tier tier; std::string matched; };
// Score one normalized field against normalized+expanded query.
Scored score_field(const std::string& q, const std::string& field,
                   const std::string& label, bool is_alias) {
    if (q.empty() || field.empty()) return {0, Tier::None, ""};
    if (field == q)
        return {is_alias ? 950 : 1000, is_alias ? Tier::AliasExact : Tier::Exact, label};
    if (starts_with(field, q))
        return {is_alias ? 800 : 850, Tier::Prefix, label};
    for (const auto& w : words(field))
        if (starts_with(w, q)) return {is_alias ? 700 : 750, Tier::WordPrefix, label};
    if (field.find(q) != std::string::npos)
        return {is_alias ? 600 : 650, Tier::Substring, label};
    // Multi-token: every query token must hit some field word (prefix/substr).
    auto qw = words(q);
    if (qw.size() > 1) {
        auto fw = words(field); int hits = 0;
        for (const auto& tok : qw)
            for (const auto& w : fw)
                if (starts_with(w, tok) || w.find(tok) != std::string::npos) { ++hits; break; }
        if (hits == static_cast<int>(qw.size())) return {620, Tier::Substring, label};
        if (hits > 1 && hits >= static_cast<int>(qw.size()) - 1)
            return {420, Tier::Fuzzy, label};
    }
    // Typo: single token, edit distance 1..2 vs a field word.
    if (qw.size() == 1 && q.size() >= 4) {
        int best = 99;
        for (const auto& w : words(field)) best = std::min(best, edit_distance(q, w));
        if (best == 1) return {480, Tier::Typo, label};
        if (best == 2 && q.size() >= 6) return {380, Tier::Typo, label};
    }
    double sub = subsequence_score(q, field);
    if (sub > 0.25)
        return {200 + static_cast<int>(std::lround(280.0 * sub)), Tier::Fuzzy, label};
    return {0, Tier::None, ""};
}
}  // namespace

const char* kind_name(Kind k) {
    switch (k) {
        case Kind::Fixture: return "fixture"; case Kind::Group: return "group";
        case Kind::Preset: return "preset"; case Kind::Cue: return "cue";
        case Kind::Executor: return "executor"; case Kind::Page: return "page";
        case Kind::Action: return "action";
    }
    return "action";
}
const char* kind_name_it(Kind k) {
    switch (k) {
        case Kind::Fixture: return "faro"; case Kind::Group: return "gruppo";
        case Kind::Preset: return "preset"; case Kind::Cue: return "scena";
        case Kind::Executor: return "esecutore"; case Kind::Page: return "pagina";
        case Kind::Action: return "azione";
    }
    return "azione";
}
std::optional<Kind> kind_from_word(const std::string& word) {
    std::string w = normalize(word);
    static const std::map<std::string, Kind> m = {
        {"fixture", Kind::Fixture}, {"fixtures", Kind::Fixture},
        {"fix", Kind::Fixture}, {"faro", Kind::Fixture}, {"fari", Kind::Fixture},
        {"luce", Kind::Fixture}, {"luci", Kind::Fixture},
        {"group", Kind::Group}, {"groups", Kind::Group}, {"grp", Kind::Group},
        {"gruppo", Kind::Group}, {"gruppi", Kind::Group},
        {"preset", Kind::Preset}, {"presets", Kind::Preset}, {"pre", Kind::Preset},
        {"cue", Kind::Cue}, {"cues", Kind::Cue}, {"scena", Kind::Cue},
        {"scene", Kind::Cue}, {"quadro", Kind::Cue},
        {"executor", Kind::Executor}, {"executors", Kind::Executor},
        {"exec", Kind::Executor}, {"esecutore", Kind::Executor},
        {"fader", Kind::Executor},
        {"page", Kind::Page}, {"pages", Kind::Page}, {"pagina", Kind::Page},
        {"pagine", Kind::Page},
        {"action", Kind::Action}, {"actions", Kind::Action}, {"act", Kind::Action},
        {"cmd", Kind::Action}, {"azione", Kind::Action}, {"comando", Kind::Action},
    };
    auto it = m.find(w);
    if (it == m.end()) return std::nullopt;
    return it->second;
}
const char* tier_name(Tier t) {
    switch (t) {
        case Tier::Recent: return "recent"; case Tier::Exact: return "exact";
        case Tier::AliasExact: return "alias-exact"; case Tier::Prefix: return "prefix";
        case Tier::WordPrefix: return "word-prefix";
        case Tier::Substring: return "substring"; case Tier::Typo: return "typo";
        case Tier::Fuzzy: return "fuzzy"; case Tier::None: return "none";
    }
    return "none";
}
const char* add_error_name(AddError e) {
    switch (e) {
        case AddError::Ok: return "ok"; case AddError::EmptyId: return "empty-id";
        case AddError::BadIdChars: return "bad-id-chars";
        case AddError::EmptyTitle: return "empty-title";
        case AddError::DuplicateId: return "duplicate-id";
        case AddError::BadNumber: return "bad-number";
    }
    return "ok";
}

std::string normalize(const std::string& s) {
    std::string out; bool last_space = true;
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        char folded = 0;
        if (c == 0xC3 && i + 1 < s.size()) {  // Latin-1 supplement accents
            unsigned char d = static_cast<unsigned char>(s[i + 1]);
            if ((d >= 0xA0 && d <= 0xA5) || (d >= 0x80 && d <= 0x85)) folded = 'a';
            else if ((d >= 0xA8 && d <= 0xAB) || (d >= 0x88 && d <= 0x8B)) folded = 'e';
            else if ((d >= 0xAC && d <= 0xAF) || (d >= 0x8C && d <= 0x8F)) folded = 'i';
            else if ((d >= 0xB2 && d <= 0xB6) || (d >= 0x92 && d <= 0x96)) folded = 'o';
            else if ((d >= 0xB9 && d <= 0xBC) || (d >= 0x99 && d <= 0x9C)) folded = 'u';
            else if (d == 0xB1 || d == 0x91) folded = 'n';
            else if (d == 0xA7 || d == 0x87) folded = 'c';
            i += 2;
            if (!folded) continue;
        } else if (c < 0x80) {
            folded = static_cast<char>(std::tolower(c)); ++i;
        } else { ++i; continue; }  // drop other UTF-8 bytes
        if ((folded >= 'a' && folded <= 'z') || (folded >= '0' && folded <= '9')) {
            out += folded; last_space = false;
        } else if (!last_space) { out += ' '; last_space = true; }
    }
    if (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}
int edit_distance(const std::string& a, const std::string& b) {
    std::vector<int> prev(b.size() + 1), cur(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) prev[j] = static_cast<int>(j);
    for (std::size_t i = 1; i <= a.size(); ++i) {
        cur[0] = static_cast<int>(i);
        for (std::size_t j = 1; j <= b.size(); ++j)
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1,
                               prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
        prev.swap(cur);
    }
    return prev[b.size()];
}
ParsedQuery parse_query(const std::string& raw) {
    ParsedQuery p; p.text = raw;
    auto colon = raw.find(':');
    if (colon != std::string::npos && colon > 0 && colon <= 12) {
        auto k = kind_from_word(raw.substr(0, colon));
        if (k) {
            p.kind_filter = k;
            std::size_t s = raw.find_first_not_of(" \t", colon + 1);
            p.text = (s == std::string::npos) ? "" : raw.substr(s);
        }
    }
    return p;
}

AddError Index::add(Entry e) {
    if (e.id.empty()) return AddError::EmptyId;
    for (char c : e.id)
        if (!(std::islower(static_cast<unsigned char>(c)) ||
              std::isdigit(static_cast<unsigned char>(c)) ||
              c == '.' || c == '_' || c == '-'))
            return AddError::BadIdChars;
    if (normalize(e.title).empty()) return AddError::EmptyTitle;
    if (e.number < -1 || e.number > 99999) return AddError::BadNumber;
    if (find(e.id)) return AddError::DuplicateId;
    std::set<std::string> seen; std::vector<std::string> dedup;
    for (auto& a : e.aliases) {
        std::string n = normalize(a);
        if (!n.empty() && seen.insert(n).second) dedup.push_back(a);
    }
    e.aliases = dedup;
    entries_.push_back(std::move(e));
    return AddError::Ok;
}
bool Index::remove(const std::string& id) {
    auto it = std::remove_if(entries_.begin(), entries_.end(),
                             [&](const Entry& e) { return e.id == id; });
    bool hit = it != entries_.end(); entries_.erase(it, entries_.end());
    return hit;
}
void Index::clear() { entries_.clear(); }
std::size_t Index::count(Kind k) const {
    return static_cast<std::size_t>(std::count_if(
        entries_.begin(), entries_.end(), [&](const Entry& e) { return e.kind == k; }));
}
const Entry* Index::find(const std::string& id) const {
    for (const auto& e : entries_) if (e.id == id) return &e;
    return nullptr;
}
bool Index::record_use(const std::string& id, std::uint64_t tick) {
    for (auto& e : entries_)
        if (e.id == id) { e.last_used_tick = tick; return true; }
    return false;
}
bool Index::set_last_used(const std::string& id, std::uint64_t tick) {
    return record_use(id, tick);
}

std::vector<Result> Index::search(const Query& q) const {
    ParsedQuery pq = parse_query(q.text);
    std::optional<Kind> filter = q.kind_filter ? q.kind_filter : pq.kind_filter;
    std::string norm = normalize(pq.text);
    std::string expanded = expand_synonyms(norm);
    std::vector<Result> out;
    for (const auto& e : entries_) {
        if (filter && e.kind != *filter) continue;
        if (!e.enabled && !q.include_disabled) continue;
        Result r; r.id = e.id; r.kind = e.kind; r.title = e.title;
        r.subtitle = e.subtitle; r.enabled = e.enabled;
        if (norm.empty()) {
            r.tier = Tier::Recent; r.matched = "recent";
            r.score_milli = 100 + recency_bonus(e.last_used_tick, q.now_tick) +
                            (e.last_used_tick ? 200 : 0);
            out.push_back(r); continue;
        }
        Scored best{0, Tier::None, ""};
        auto consider = [&](Scored s) { if (s.score > best.score) best = s; };
        // Numeric exact (fixture/cue/executor number) is a strong exact hit.
        if (e.number >= 0 && norm == std::to_string(e.number))
            consider({1000, Tier::Exact, "number"});
        std::string title_n = normalize(e.title);
        consider(score_field(norm, title_n, "title", false));
        if (expanded != norm) consider(score_field(expanded, title_n, "title", false));
        consider(score_field(norm, normalize(e.subtitle), "subtitle", true));
        consider(score_field(norm, std::string(kind_name(e.kind)), "kind", true));
        consider(score_field(norm, std::string(kind_name_it(e.kind)), "kind-it", true));
        for (const auto& a : e.aliases) {
            consider(score_field(norm, normalize(a), "alias:" + a, true));
            if (expanded != norm)
                consider(score_field(expanded, normalize(a), "alias:" + a, true));
        }
        if (best.score <= 0) continue;
        r.score_milli = best.score + recency_bonus(e.last_used_tick, q.now_tick);
        r.tier = best.tier; r.matched = best.matched;
        out.push_back(r);
    }
    std::sort(out.begin(), out.end(), [](const Result& a, const Result& b) {
        if (a.score_milli != b.score_milli) return a.score_milli > b.score_milli;
        if (a.title != b.title) return a.title < b.title;
        return a.id < b.id;
    });
    if (out.size() > q.limit) out.resize(q.limit);
    return out;
}
std::string Index::export_json() const {
    std::string s = "{\"schema\":\"lumen.palette/1\",\"demo\":true,\"entries\":[";
    bool first = true;
    for (const auto& e : entries_) {
        if (!first) s += ',';
        first = false;
        s += "{\"id\":\"" + json_escape(e.id) + "\",\"kind\":\"" + kind_name(e.kind) +
             "\",\"title\":\"" + json_escape(e.title) + "\",\"number\":" +
             std::to_string(e.number) + ",\"enabled\":" + (e.enabled ? "true" : "false") +
             ",\"aliases\":[";
        bool fa = true;
        for (const auto& a : e.aliases) {
            if (!fa) s += ',';
            fa = false;
            s += '"' + json_escape(a) + '"';
        }
        s += "]}";
    }
    return s + "]}";
}

// ---- Navigator ------------------------------------------------------------
void Navigator::set_count(std::size_t n) {
    count_ = n;
    if (n == 0) selected_ = -1;
    else if (selected_ < 0) selected_ = 0;
    else if (selected_ >= static_cast<int>(n)) selected_ = static_cast<int>(n) - 1;
}
bool Navigator::select(int i) {
    if (i < 0 || i >= static_cast<int>(count_)) return false;
    selected_ = i; return true;
}
NavEvent Navigator::handle(Key k) {
    if (k == Key::CtrlK) return NavEvent::Open;
    if (k == Key::Escape) return NavEvent::Cancel;
    if (count_ == 0) return NavEvent::None;
    int n = static_cast<int>(count_);
    int before = selected_;
    switch (k) {
        case Key::Down: case Key::CtrlN: selected_ = (selected_ + 1) % n; break;
        case Key::Up: case Key::CtrlP: selected_ = (selected_ - 1 + n) % n; break;
        case Key::PageDown: selected_ = std::min(n - 1, selected_ + 10); break;
        case Key::PageUp: selected_ = std::max(0, selected_ - 10); break;
        case Key::Home: selected_ = 0; break;
        case Key::End: selected_ = n - 1; break;
        case Key::Enter: return NavEvent::Accept;
        case Key::Tab: return NavEvent::Complete;
        default: return NavEvent::None;
    }
    return selected_ != before ? NavEvent::SelectionChanged : NavEvent::None;
}

// ---- Dispatch -------------------------------------------------------------
bool is_physical_verb(const std::string& verb) {
    std::string v = normalize(verb);
    static const std::set<std::string> blocked = {
        "dmx tx", "dmx send", "artnet send", "sacn send", "rdm discover",
        "rdm set", "laser on", "laser enable", "output enable",
        "physical output", "tx", "transmit",
    };
    if (blocked.count(v)) return true;
    // Underscore forms normalize to spaces, so "dmx_tx" -> "dmx tx" above.
    return v.rfind("laser", 0) == 0 || v.rfind("rdm", 0) == 0;
}
std::vector<std::string> allowed_verbs(Kind k) {
    switch (k) {
        case Kind::Fixture: return {"select", "locate_sim", "highlight_sim"};
        case Kind::Group: return {"select", "recall_sim"};
        case Kind::Preset: return {"recall_sim", "preview"};
        case Kind::Cue: return {"go_sim", "goto_sim", "preview"};
        case Kind::Executor: return {"toggle_sim", "flash_sim", "release_sim",
                                     "go_sim", "back_sim"};
        case Kind::Page: return {"open"};
        case Kind::Action: return {"run_sim", "preview"};
    }
    return {"run_sim"};
}
std::string default_verb_for(const Entry& e) {
    if (!e.default_verb.empty()) return e.default_verb;
    auto v = allowed_verbs(e.kind);
    return v.empty() ? "run_sim" : v.front();
}
const char* dispatch_error_name(DispatchError e) {
    switch (e) {
        case DispatchError::Ok: return "ok";
        case DispatchError::UnknownEntry: return "unknown-entry";
        case DispatchError::Disabled: return "disabled";
        case DispatchError::UnknownVerb: return "unknown-verb";
        case DispatchError::BlockedPhysical: return "blocked-physical";
        case DispatchError::NeedsConfirmation: return "needs-confirmation";
    }
    return "ok";
}
DispatchError Dispatcher::dispatch(Index& index, const std::string& entry_id,
                                   const std::string& verb_in, std::uint64_t tick,
                                   bool confirmed, Intent* out) {
    std::string verb = verb_in.empty() ? "" : verb_in;
    if (!verb.empty() && is_physical_verb(verb)) { ++blocked_; return DispatchError::BlockedPhysical; }
    const Entry* e = index.find(entry_id);
    if (!e) return DispatchError::UnknownEntry;
    if (!e->enabled) return DispatchError::Disabled;
    if (verb.empty()) verb = default_verb_for(*e);
    if (is_physical_verb(verb)) { ++blocked_; return DispatchError::BlockedPhysical; }
    auto allowed = allowed_verbs(e->kind);
    if (std::find(allowed.begin(), allowed.end(), verb) == allowed.end())
        return DispatchError::UnknownVerb;
    if (e->requires_confirmation && !confirmed)
        return DispatchError::NeedsConfirmation;
    Intent in;
    in.seq = ++seq_; in.entry_id = e->id; in.kind = e->kind; in.verb = verb;
    in.demo_only = true; in.undoable = true; in.tick = tick;
    in.explain = std::string("SIM intent: ") + verb + " -> " + kind_name(e->kind) +
                 " '" + e->title + "' (demo only, no output)";
    log_.push_back(in);
    index.record_use(entry_id, tick);
    if (out) *out = in;
    return DispatchError::Ok;
}

bool Dispatcher::pop_last(Intent* out) {
    if (log_.empty()) return false;
    if (out) *out = log_.back();
    log_.pop_back();
    return true;
}
void Dispatcher::push_restored(const Intent& in) { log_.push_back(in); }

// ---- Live session (Nova) --------------------------------------------------
AddError Session::add_entry(Entry e) {
    AddError rc = index_.add(std::move(e));
    last_error_ = rc == AddError::Ok ? "" : add_error_name(rc);
    return rc;
}
bool Session::remove_entry(const std::string& id) {
    bool ok = index_.remove(id);
    if (ok && pending_ && pending_->first == id) pending_.reset();
    last_error_ = ok ? "" : "unknown-entry";
    return ok;
}
void Session::clear_entries() {
    index_.clear(); last_.clear(); nav_.set_count(0); pending_.reset();
    seeded_ = false; last_error_.clear();
}
void Session::seed_demo() {
    index_ = make_demo_index();
    dispatcher_ = Dispatcher{}; undo_.clear(); redo_.clear(); pending_.reset();
    tick_ = 100000;
    search("scena ritornello", 10);
    nav_.handle(Key::Down); nav_.handle(Key::Up);
    if (!last_.empty()) do_dispatch(last_.front().id, "", true);
    dispatcher_.dispatch(index_, "fix.101", "dmx_tx", ++tick_, true, nullptr);
    seeded_ = !dispatcher_.log().empty();
    last_error_.clear();
}
const std::vector<Result>& Session::search(const std::string& text,
                                           std::size_t limit) {
    query_ = text.substr(0, 128);
    Query q; q.text = query_; q.now_tick = tick_;
    q.limit = limit < 1 ? 1 : (limit > 50 ? 50 : limit);
    last_ = index_.search(q);
    nav_.set_count(last_.size());
    return last_;
}
const Result* Session::selected_result() const {
    int s = nav_.selected();
    return (s >= 0 && s < static_cast<int>(last_.size())) ? &last_[s] : nullptr;
}
DispatchError Session::do_dispatch(const std::string& id,
                                   const std::string& verb, bool confirmed) {
    const Entry* e = index_.find(id);
    std::uint64_t prev = e ? e->last_used_tick : 0;
    Intent in;
    DispatchError rc = dispatcher_.dispatch(index_, id, verb, ++tick_,
                                            confirmed, &in);
    if (rc == DispatchError::Ok) {
        undo_.push_back({in, prev});
        redo_.clear();
        pending_.reset();
        last_error_.clear();
    } else if (rc == DispatchError::NeedsConfirmation) {
        pending_ = std::make_pair(id, verb);
        last_error_ = dispatch_error_name(rc);
    } else {
        last_error_ = dispatch_error_name(rc);
    }
    return rc;
}
DispatchError Session::dispatch(const std::string& entry_id,
                                const std::string& verb, bool confirmed) {
    if (entry_id.empty() || entry_id.size() > 96 || verb.size() > 48) {
        last_error_ = "invalid-input";
        return DispatchError::UnknownEntry;
    }
    return do_dispatch(entry_id, verb, confirmed);
}
DispatchError Session::dispatch_selected(const std::string& verb,
                                         bool confirmed) {
    const Result* r = selected_result();
    if (!r) { last_error_ = "no-selection"; return DispatchError::UnknownEntry; }
    return do_dispatch(r->id, verb, confirmed);
}
std::string Session::pending_text() const {
    if (!pending_) return "";
    const Entry* e = index_.find(pending_->first);
    std::string verb = pending_->second.empty() && e
        ? default_verb_for(*e) : pending_->second;
    return verb + " -> " + (e ? e->title : pending_->first) +
           " (conferma richiesta, TX OFF)";
}
DispatchError Session::confirm_pending() {
    if (!pending_) { last_error_ = "no-pending"; return DispatchError::UnknownEntry; }
    auto p = *pending_;
    return do_dispatch(p.first, p.second, true);
}
bool Session::cancel_pending() {
    if (!pending_) return false;
    pending_.reset(); last_error_.clear();
    return true;
}
bool Session::undo() {
    if (undo_.empty()) return false;
    Hist h = undo_.back(); undo_.pop_back();
    Intent popped;
    if (!dispatcher_.pop_last(&popped) || popped.seq != h.intent.seq) {
        last_error_ = "history-desync"; return false;
    }
    index_.set_last_used(h.intent.entry_id, h.prev_last_used);
    redo_.push_back(h);
    last_error_.clear();
    return true;
}
bool Session::retract_last() {
    // Roll back a just-dispatched intent whose real (virtual) execution
    // failed in the bridge: like undo, but no redo is left behind, so a
    // later redo can never resurrect an intent that never executed.
    if (undo_.empty()) return false;
    Hist h = undo_.back(); undo_.pop_back();
    Intent popped;
    if (!dispatcher_.pop_last(&popped) || popped.seq != h.intent.seq) {
        last_error_ = "history-desync"; return false;
    }
    index_.set_last_used(h.intent.entry_id, h.prev_last_used);
    last_error_.clear();
    return true;
}
bool Session::redo() {
    if (redo_.empty()) return false;
    Hist h = redo_.back(); redo_.pop_back();
    dispatcher_.push_restored(h.intent);
    index_.set_last_used(h.intent.entry_id, h.intent.tick);
    undo_.push_back(h);
    last_error_.clear();
    return true;
}
std::string Session::undo_label() const {
    return undo_.empty() ? "" : "intent " + undo_.back().intent.verb +
        " " + undo_.back().intent.entry_id;
}
std::string Session::redo_label() const {
    return redo_.empty() ? "" : "intent " + redo_.back().intent.verb +
        " " + redo_.back().intent.entry_id;
}

// ---- Demo index -----------------------------------------------------------
Index make_demo_index() {
    Index ix;
    auto add = [&](Entry e) { ix.add(std::move(e)); };
    // Fixtures
    add({"fix.101", Kind::Fixture, "Wash Front Left", "Universe 1 addr 101 (SIM)",
         {"faro wash sinistro", "wash frontale", "luce frontale"}, 101});
    add({"fix.102", Kind::Fixture, "Wash Front Right", "Universe 1 addr 102 (SIM)",
         {"faro wash destro", "wash frontale"}, 102});
    add({"fix.201", Kind::Fixture, "Spot Back Center", "Universe 2 addr 201 (SIM)",
         {"spot controluce", "faro spot centrale"}, 201});
    add({"fix.301", Kind::Fixture, "Beam Stage Left", "Universe 3 addr 301 (SIM)",
         {"beam palco sinistro", "faro beam"}, 301});
    add({"fix.401", Kind::Fixture, "Audience Blinder", "Universe 4 addr 401 (SIM)",
         {"accecante pubblico", "blinder"}, 401, true, true});
    add({"fix.501", Kind::Fixture, "Hazer", "Universe 5 addr 501 (SIM)",
         {"macchina fumo", "nebbia"}, 501});
    // Groups
    add({"grp.front", Kind::Group, "Front Wash", "2 fixtures (SIM)",
         {"gruppo frontale", "wash frontali"}});
    add({"grp.back", Kind::Group, "Backlight", "4 fixtures (SIM)",
         {"controluce", "gruppo controluce"}});
    add({"grp.all", Kind::Group, "All Fixtures", "24 fixtures (SIM)",
         {"tutti i fari", "tutto", "gruppo completo"}});
    // Presets
    add({"pre.red", Kind::Preset, "Color Red", "color preset (SIM)",
         {"colore rosso", "rosso"}});
    add({"pre.blue", Kind::Preset, "Color Deep Blue", "color preset (SIM)",
         {"colore blu", "blu profondo"}});
    add({"pre.amber", Kind::Preset, "Color Warm Amber", "color preset (SIM)",
         {"ambra calda", "colore ambra"}});
    add({"pre.center", Kind::Preset, "Position Center Stage", "position preset (SIM)",
         {"posizione centro palco", "centro"}});
    add({"pre.fan", Kind::Preset, "Movement Fan Out", "movement preset (SIM)",
         {"movimento ventaglio", "ventaglio"}});
    // Cues
    add({"cue.1", Kind::Cue, "Intro Fade In", "cue 1 (SIM)",
         {"scena ingresso", "apertura"}, 1});
    add({"cue.2", Kind::Cue, "Verse Warm", "cue 2 (SIM)",
         {"scena strofa calda", "strofa"}, 2});
    add({"cue.3", Kind::Cue, "Chorus Drop", "cue 3 (SIM)",
         {"scena ritornello", "ritornello", "drop"}, 3});
    add({"cue.4", Kind::Cue, "Bridge Blue", "cue 4 (SIM)",
         {"scena ponte blu", "ponte"}, 4});
    add({"cue.5", Kind::Cue, "Finale White", "cue 5 (SIM)",
         {"scena finale bianca", "finale"}, 5});
    add({"cue.6", Kind::Cue, "Blackout", "cue 6 (SIM)",
         {"buio", "scena buio"}, 6, true, true});
    // Executors
    add({"exec.1", Kind::Executor, "Executor 1 Main Chase", "page 1 (SIM)",
         {"esecutore principale", "chase"}, 1});
    add({"exec.2", Kind::Executor, "Executor 2 Strobe Sim", "page 1 (SIM)",
         {"esecutore strobo", "strobo"}, 2, true, true});
    add({"exec.3", Kind::Executor, "Executor 3 Audience", "page 1 (SIM)",
         {"esecutore pubblico"}, 3});
    // Pages
    add({"page.show", Kind::Page, "Page Show", "workspace page (SIM)",
         {"pagina spettacolo", "spettacolo"}});
    add({"page.patch", Kind::Page, "Page Patch", "workspace page (SIM)",
         {"pagina patch", "indirizzi"}});
    add({"page.audio", Kind::Page, "Page Audio", "workspace page (SIM)",
         {"pagina audio", "musica"}});
    add({"page.stage", Kind::Page, "Page Stage Designer", "workspace page (SIM)",
         {"pagina palco", "designer palco"}});
    // Actions
    add({"act.save", Kind::Action, "Save Show", "action (SIM)",
         {"salva spettacolo", "salva"}});
    add({"act.search", Kind::Action, "Open Command Palette", "action (SIM)",
         {"apri ricerca", "cerca comando", "palette"}});
    add({"act.clear", Kind::Action, "Clear Programmer Sim", "action (SIM)",
         {"pulisci programmatore", "clear"}});
    add({"act.blackout", Kind::Action, "Blackout Sim", "action (SIM)",
         {"buio totale", "blackout"}, -1, true, true});
    add({"act.undo", Kind::Action, "Undo Last Intent", "action (SIM)",
         {"annulla", "indietro"}});
    add({"act.disabled", Kind::Action, "Export Legacy Format", "disabled demo (SIM)",
         {"esporta formato vecchio"}, -1, false});
    return ix;
}

}  // namespace lumen::palette

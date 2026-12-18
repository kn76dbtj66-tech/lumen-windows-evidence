#include "lumen/annotate/annotate.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <utility>

namespace lumen::annotate {
namespace {

std::string lower(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
bool finiteIn(double v, double hi) { return std::isfinite(v) && v >= 0.0 && v <= hi; }
bool validColor(const std::string& c) {
    if (c.size() != 7 || c[0] != '#') return false;
    for (std::size_t i = 1; i < 7; ++i)
        if (!std::isxdigit(static_cast<unsigned char>(c[i]))) return false;
    return true;
}
std::string fmtNum(double v) {
    char buf[40];
    std::snprintf(buf, sizeof buf, "%.6g", v);
    return buf;
}
std::string jsonEscape(const std::string& s) {
    std::string o;
    for (char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b;
                } else o += c;
        }
    }
    return o;
}
std::string csvField(const std::string& s) {
    if (s.find_first_of(",\"\n\r") == std::string::npos) return s;
    std::string o = "\"";
    for (char c : s) { if (c == '"') o += "\"\""; else o += c; }
    return o + "\"";
}

// Minimal JSON reader for our export shape: array of flat objects whose
// values are string / number / array-of-strings. Anything else = ParseError.
struct Json {
    const std::string& s; std::size_t i = 0;
    explicit Json(const std::string& str) : s(str) {}
    void ws() { while (i < s.size() && std::isspace(static_cast<unsigned char>(s[i]))) ++i; }
    bool eat(char c) { ws(); if (i < s.size() && s[i] == c) { ++i; return true; } return false; }
    bool str(std::string& out) {
        ws(); if (i >= s.size() || s[i] != '"') return false; ++i; out.clear();
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c == '\\') {
                if (i >= s.size()) return false;
                char e = s[i++];
                switch (e) {
                    case '"': out += '"'; break; case '\\': out += '\\'; break;
                    case '/': out += '/'; break; case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break; case 't': out += '\t'; break;
                    case 'b': out += '\b'; break; case 'f': out += '\f'; break;
                    case 'u': {
                        if (i + 4 > s.size()) return false;
                        unsigned cp = 0;
                        for (int k = 0; k < 4; ++k) {
                            char h = s[i++]; cp <<= 4;
                            if (h >= '0' && h <= '9') cp += unsigned(h - '0');
                            else if (h >= 'a' && h <= 'f') cp += unsigned(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp += unsigned(h - 'A' + 10);
                            else return false;
                        }
                        if (cp < 0x80) out += static_cast<char>(cp);
                        else if (cp < 0x800) {
                            out += static_cast<char>(0xC0 | (cp >> 6));
                            out += static_cast<char>(0x80 | (cp & 0x3F));
                        } else {
                            out += static_cast<char>(0xE0 | (cp >> 12));
                            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                            out += static_cast<char>(0x80 | (cp & 0x3F));
                        }
                        break;
                    }
                    default: return false;
                }
            } else out += c;
        }
        if (i >= s.size()) return false;
        ++i; return true;
    }
    bool num(double& out) {
        ws(); std::size_t b = i;
        if (i < s.size() && (s[i] == '-' || s[i] == '+')) ++i;
        bool any = false;
        while (i < s.size() && (std::isdigit(static_cast<unsigned char>(s[i])) ||
               s[i] == '.' || s[i] == 'e' || s[i] == 'E' || s[i] == '-' || s[i] == '+')) {
            if (std::isdigit(static_cast<unsigned char>(s[i]))) any = true;
            ++i;
        }
        if (!any) return false;
        try { out = std::stod(s.substr(b, i - b)); } catch (...) { return false; }
        return std::isfinite(out);
    }
};

// RFC4180-ish rows.
bool parseCsv(const std::string& text, std::vector<std::vector<std::string>>& rows) {
    std::vector<std::string> row; std::string field; bool quoted = false;
    auto endField = [&] { row.push_back(field); field.clear(); };
    auto endRow = [&] { endField(); rows.push_back(row); row.clear(); };
    for (std::size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        if (quoted) {
            if (c == '"') {
                if (i + 1 < text.size() && text[i + 1] == '"') { field += '"'; ++i; }
                else quoted = false;
            } else field += c;
        } else if (c == '"') {
            if (!field.empty()) return false;
            quoted = true;
        } else if (c == ',') endField();
        else if (c == '\n') endRow();
        else if (c != '\r') field += c;
    }
    if (quoted) return false;
    if (!field.empty() || !row.empty()) endRow();
    return true;
}

struct Pairing { std::vector<std::pair<std::size_t, std::size_t>> pairs;
                 std::vector<double> ious; };
Pairing matchPairs(const std::vector<Annotation>& a,
                   const std::vector<Annotation>& b, double thr) {
    struct Cand { double v; std::size_t i, j; };
    std::vector<Cand> cands;
    for (std::size_t i = 0; i < a.size(); ++i)
        for (std::size_t j = 0; j < b.size(); ++j) {
            if (a[i].kind != b[j].kind) continue;
            double v = iou(a[i], b[j]);
            if (v >= thr && v > 0.0) cands.push_back({v, i, j});
        }
    std::sort(cands.begin(), cands.end(), [](const Cand& x, const Cand& y) {
        if (x.v != y.v) return x.v > y.v;
        if (x.i != y.i) return x.i < y.i;
        return x.j < y.j;
    });
    std::set<std::size_t> ua, ub; Pairing p;
    for (const auto& c : cands)
        if (!ua.count(c.i) && !ub.count(c.j)) {
            ua.insert(c.i); ub.insert(c.j);
            p.pairs.emplace_back(c.i, c.j); p.ious.push_back(c.v);
        }
    return p;
}
double tagJaccard(const Annotation& a, const Annotation& b) {
    std::set<std::string> sa, sb;
    for (auto& t : a.tags) sa.insert(lower(t));
    for (auto& t : b.tags) sb.insert(lower(t));
    if (sa.empty() && sb.empty()) return 1.0;
    std::size_t inter = 0;
    for (auto& t : sa) if (sb.count(t)) ++inter;
    std::size_t uni = sa.size() + sb.size() - inter;
    return uni ? double(inter) / double(uni) : 1.0;
}
}  // namespace

const char* errorName(Error e) {
    switch (e) {
        case Error::None: return "none";
        case Error::InvalidRange: return "invalid_range";
        case Error::EmptyLabel: return "empty_label";
        case Error::LabelTooLong: return "label_too_long";
        case Error::AuthorTooLong: return "author_too_long";
        case Error::TagTooLong: return "tag_too_long";
        case Error::TooManyTags: return "too_many_tags";
        case Error::InvalidRating: return "invalid_rating";
        case Error::InvalidColor: return "invalid_color";
        case Error::DuplicateId: return "duplicate_id";
        case Error::NotFound: return "not_found";
        case Error::OverlapConflict: return "overlap_conflict";
        case Error::CapacityExceeded: return "capacity_exceeded";
        case Error::InvalidGrid: return "invalid_grid";
        case Error::ParseError: return "parse_error";
        case Error::InvalidArgument: return "invalid_argument";
        case Error::UndoEmpty: return "undo_empty";
        case Error::RedoEmpty: return "redo_empty";
    }
    return "unknown";
}

bool overlaps(const Annotation& a, const Annotation& b) {
    return a.startSec < b.endSec && b.startSec < a.endSec;
}
double iou(const Annotation& a, const Annotation& b) {
    double inter = std::max(0.0, std::min(a.endSec, b.endSec) -
                                     std::max(a.startSec, b.startSec));
    double uni = (a.endSec - a.startSec) + (b.endSec - b.startSec) - inter;
    return uni > 0.0 ? inter / uni : 0.0;
}

const Annotation* Store::find(std::uint64_t id) const {
    for (const auto& a : items_) if (a.id == id) return &a;
    return nullptr;
}
void Store::sortItems() {
    std::sort(items_.begin(), items_.end(), [](const Annotation& x, const Annotation& y) {
        if (x.startSec != y.startSec) return x.startSec < y.startSec;
        if (x.endSec != y.endSec) return x.endSec < y.endSec;
        return x.id < y.id;
    });
}
void Store::pushUndo() {
    undo_.push_back({items_, nextId_});
    if (undo_.size() > caps_.maxUndo) undo_.erase(undo_.begin());
    redo_.clear();
}

Error Store::validate(const Annotation& a) const {
    if (!finiteIn(a.startSec, caps_.maxTimeSec) ||
        !finiteIn(a.endSec, caps_.maxTimeSec) || a.endSec <= a.startSec)
        return Error::InvalidRange;
    if (a.label.empty()) return Error::EmptyLabel;
    if (a.label.size() > caps_.maxLabel) return Error::LabelTooLong;
    if (a.author.size() > caps_.maxAuthor) return Error::AuthorTooLong;
    if (a.note.size() > caps_.maxNote) return Error::InvalidArgument;
    if (a.tags.size() > caps_.maxTags) return Error::TooManyTags;
    for (const auto& t : a.tags)
        if (t.empty() || t.size() > caps_.maxTag) return Error::TagTooLong;
    if (a.rating < 0 || a.rating > 5) return Error::InvalidRating;
    if (!validColor(a.color)) return Error::InvalidColor;
    return Error::None;
}

std::vector<std::uint64_t> Store::conflicts(const Annotation& a,
                                            std::uint64_t excludeId) const {
    std::vector<std::uint64_t> out;
    if (policy_ == OverlapPolicy::Allow) return out;
    for (const auto& b : items_) {
        if (b.id == excludeId || !overlaps(a, b)) continue;
        if (policy_ == OverlapPolicy::ForbidAll || a.kind == b.kind)
            out.push_back(b.id);
    }
    return out;
}

Error Store::add(Annotation a, std::uint64_t* assignedId) {
    if (Error e = validate(a); e != Error::None) return e;
    if (items_.size() >= caps_.maxAnnotations) return Error::CapacityExceeded;
    if (a.id != 0 && find(a.id)) return Error::DuplicateId;
    if (!conflicts(a).empty()) return Error::OverlapConflict;
    pushUndo();
    if (a.id == 0) a.id = nextId_;
    nextId_ = std::max(nextId_, a.id + 1);
    if (assignedId) *assignedId = a.id;
    items_.push_back(std::move(a));
    sortItems();
    return Error::None;
}
Error Store::update(std::uint64_t id, Annotation a) {
    auto it = std::find_if(items_.begin(), items_.end(),
                           [&](const Annotation& x) { return x.id == id; });
    if (it == items_.end()) return Error::NotFound;
    a.id = id;
    if (Error e = validate(a); e != Error::None) return e;
    if (!conflicts(a, id).empty()) return Error::OverlapConflict;
    pushUndo();
    *it = std::move(a);
    sortItems();
    return Error::None;
}
Error Store::remove(std::uint64_t id) {
    auto it = std::find_if(items_.begin(), items_.end(),
                           [&](const Annotation& x) { return x.id == id; });
    if (it == items_.end()) return Error::NotFound;
    pushUndo();
    items_.erase(it);
    return Error::None;
}
Error Store::clear() {
    if (items_.empty()) return Error::None;
    pushUndo();
    items_.clear();
    return Error::None;
}
Error Store::undo() {
    if (undo_.empty()) return Error::UndoEmpty;
    redo_.push_back({items_, nextId_});
    items_ = undo_.back().items; nextId_ = undo_.back().nextId;
    undo_.pop_back();
    return Error::None;
}
Error Store::redo() {
    if (redo_.empty()) return Error::RedoEmpty;
    undo_.push_back({items_, nextId_});
    items_ = redo_.back().items; nextId_ = redo_.back().nextId;
    redo_.pop_back();
    return Error::None;
}

std::vector<Annotation> Store::search(const Filter& f) const {
    std::vector<Annotation> out;
    std::string text = lower(f.text), tag = lower(f.tag), author = lower(f.author);
    for (const auto& a : items_) {
        if (f.kind && a.kind != *f.kind) continue;
        if (a.rating < f.minRating) continue;
        if (!author.empty() && lower(a.author) != author) continue;
        if (!tag.empty()) {
            bool hit = false;
            for (auto& t : a.tags) if (lower(t) == tag) hit = true;
            if (!hit) continue;
        }
        if (f.windowStart && f.windowEnd &&
            !(a.startSec < *f.windowEnd && *f.windowStart < a.endSec)) continue;
        if (!text.empty()) {
            bool hit = lower(a.label).find(text) != std::string::npos ||
                       lower(a.author).find(text) != std::string::npos ||
                       lower(a.note).find(text) != std::string::npos;
            for (auto& t : a.tags)
                if (lower(t).find(text) != std::string::npos) hit = true;
            if (!hit) continue;
        }
        out.push_back(a);
    }
    if (f.sort == SortBy::RatingDesc)
        std::sort(out.begin(), out.end(), [](const Annotation& x, const Annotation& y) {
            if (x.rating != y.rating) return x.rating > y.rating;
            return x.startSec < y.startSec;
        });
    else if (f.sort == SortBy::Label)
        std::sort(out.begin(), out.end(), [](const Annotation& x, const Annotation& y) {
            std::string lx = lower(x.label), ly = lower(y.label);
            if (lx != ly) return lx < ly;
            return x.startSec < y.startSec;
        });
    return out;  // Start: items_ already sorted
}

Stats Store::stats() const {
    Stats st; st.total = items_.size();
    std::set<std::string> authors; double ratingSum = 0; std::size_t rated = 0;
    double curS = -1, curE = -1;
    for (const auto& a : items_) {
        (a.kind == Kind::Look ? st.looks : st.sections)++;
        if (!a.author.empty()) authors.insert(lower(a.author));
        if (a.rating > 0) { ratingSum += a.rating; ++rated; }
        if (curS < 0) { curS = a.startSec; curE = a.endSec; }
        else if (a.startSec <= curE) curE = std::max(curE, a.endSec);
        else { st.unionDurationSec += curE - curS; curS = a.startSec; curE = a.endSec; }
    }
    if (curS >= 0) st.unionDurationSec += curE - curS;
    st.authors = authors.size();
    st.meanRating = rated ? ratingSum / double(rated) : 0.0;
    return st;
}

Error Store::snapTime(double t, const Grid& g, SnapMode mode,
                      double toleranceSec, double& out, bool& snapped) const {
    out = t; snapped = false;
    if (!std::isfinite(t) || !std::isfinite(toleranceSec) || toleranceSec < 0)
        return Error::InvalidArgument;
    if (g.beats.size() + g.sections.size() > caps_.maxGridPoints)
        return Error::InvalidGrid;
    double best = toleranceSec; bool found = false; double bestVal = t;
    auto scan = [&](const std::vector<double>& v) -> bool {
        for (std::size_t i = 0; i < v.size(); ++i) {
            if (!finiteIn(v[i], caps_.maxTimeSec)) return false;
            if (i && v[i] < v[i - 1]) return false;  // must be sorted
            double d = std::abs(v[i] - t);
            if (d <= best) { best = d; bestVal = v[i]; found = true; }
        }
        return true;
    };
    if (mode != SnapMode::Section && !scan(g.beats)) return Error::InvalidGrid;
    if (mode != SnapMode::Beat && !scan(g.sections)) return Error::InvalidGrid;
    if (found) { out = bestVal; snapped = (bestVal != t); }
    return Error::None;
}

Error Store::snapAnnotation(std::uint64_t id, const Grid& g, SnapMode mode,
                            double toleranceSec, bool& changed) {
    changed = false;
    const Annotation* cur = find(id);
    if (!cur) return Error::NotFound;
    Annotation a = *cur;
    bool s1 = false, s2 = false; double ns = 0, ne = 0;
    if (Error e = snapTime(a.startSec, g, mode, toleranceSec, ns, s1);
        e != Error::None) return e;
    if (Error e = snapTime(a.endSec, g, mode, toleranceSec, ne, s2);
        e != Error::None) return e;
    if (ns == a.startSec && ne == a.endSec) return Error::None;
    a.startSec = ns; a.endSec = ne;
    if (Error e = validate(a); e != Error::None) return e;  // e.g. collapsed
    if (!conflicts(a, id).empty()) return Error::OverlapConflict;
    pushUndo();
    for (auto& x : items_) if (x.id == id) x = a;
    sortItems();
    changed = true;
    return Error::None;
}

std::string Store::exportJson() const {
    std::string o = "[\n";
    for (std::size_t i = 0; i < items_.size(); ++i) {
        const auto& a = items_[i];
        o += "{\"id\":" + std::to_string(a.id) +
             ",\"start\":" + fmtNum(a.startSec) + ",\"end\":" + fmtNum(a.endSec) +
             ",\"kind\":\"" + (a.kind == Kind::Look ? "look" : "section") +
             "\",\"label\":\"" + jsonEscape(a.label) + "\",\"tags\":[";
        for (std::size_t k = 0; k < a.tags.size(); ++k) {
            if (k) o += ",";
            o += "\"" + jsonEscape(a.tags[k]) + "\"";
        }
        o += "],\"rating\":" + std::to_string(a.rating) +
             ",\"author\":\"" + jsonEscape(a.author) +
             "\",\"color\":\"" + jsonEscape(a.color) +
             "\",\"note\":\"" + jsonEscape(a.note) + "\"}";
        o += (i + 1 < items_.size() ? ",\n" : "\n");
    }
    return o + "]\n";
}

Error Store::loadAll(std::vector<Annotation> v, bool replace) {
    std::vector<Annotation> base = replace ? std::vector<Annotation>{} : items_;
    if (base.size() + v.size() > caps_.maxAnnotations)
        return Error::CapacityExceeded;
    std::set<std::uint64_t> ids;
    for (auto& b : base) ids.insert(b.id);
    std::uint64_t nxt = nextId_;
    for (auto& a : v) {
        if (Error e = validate(a); e != Error::None) return e;
        if (a.id != 0 && ids.count(a.id) && !replace) a.id = 0;  // append: renumber
        if (a.id == 0) { while (ids.count(nxt)) ++nxt; a.id = nxt; }
        if (ids.count(a.id)) return Error::DuplicateId;
        ids.insert(a.id);
        nxt = std::max(nxt, a.id + 1);
    }
    // Overlap policy checked against the would-be full set, atomically.
    Store probe(caps_, policy_);
    probe.items_ = base;
    for (auto& a : v) {
        if (!probe.conflicts(a).empty()) return Error::OverlapConflict;
        probe.items_.push_back(a);
    }
    pushUndo();
    items_ = std::move(probe.items_);
    nextId_ = nxt;
    sortItems();
    return Error::None;
}

Error Store::importJson(const std::string& text, bool replace) {
    Json j(text);
    std::vector<Annotation> v;
    if (!j.eat('[')) return Error::ParseError;
    if (!j.eat(']')) {
        while (true) {
            Annotation a; bool haveStart = false, haveEnd = false, haveLabel = false;
            if (!j.eat('{')) return Error::ParseError;
            if (!j.eat('}')) {
                while (true) {
                    std::string key;
                    if (!j.str(key) || !j.eat(':')) return Error::ParseError;
                    if (key == "tags") {
                        if (!j.eat('[')) return Error::ParseError;
                        if (!j.eat(']')) {
                            while (true) {
                                std::string t;
                                if (!j.str(t)) return Error::ParseError;
                                a.tags.push_back(t);
                                if (j.eat(']')) break;
                                if (!j.eat(',')) return Error::ParseError;
                            }
                        }
                    } else if (key == "label" || key == "author" || key == "color" ||
                               key == "note" || key == "kind") {
                        std::string val;
                        if (!j.str(val)) return Error::ParseError;
                        if (key == "label") { a.label = val; haveLabel = true; }
                        else if (key == "author") a.author = val;
                        else if (key == "color") a.color = val;
                        else if (key == "note") a.note = val;
                        else if (val == "look") a.kind = Kind::Look;
                        else if (val == "section") a.kind = Kind::Section;
                        else return Error::ParseError;
                    } else if (key == "id" || key == "start" || key == "end" ||
                               key == "rating") {
                        double d = 0.0;
                        if (!j.num(d)) return Error::ParseError;
                        if (key == "id") {
                            if (d < 0 || d != std::floor(d)) return Error::ParseError;
                            a.id = static_cast<std::uint64_t>(d);
                        } else if (key == "start") { a.startSec = d; haveStart = true; }
                        else if (key == "end") { a.endSec = d; haveEnd = true; }
                        else a.rating = static_cast<int>(d);
                    } else return Error::ParseError;  // unknown key: strict
                    if (j.eat('}')) break;
                    if (!j.eat(',')) return Error::ParseError;
                }
            }
            if (!haveStart || !haveEnd || !haveLabel) return Error::ParseError;
            v.push_back(std::move(a));
            if (v.size() > caps_.maxAnnotations) return Error::CapacityExceeded;
            if (j.eat(']')) break;
            if (!j.eat(',')) return Error::ParseError;
        }
    }
    j.ws();
    if (j.i != text.size()) return Error::ParseError;
    return loadAll(std::move(v), replace);
}

std::string Store::exportCsv() const {
    std::string o = "id,start,end,kind,label,tags,rating,author,color,note\n";
    for (const auto& a : items_) {
        std::string tags;
        for (std::size_t k = 0; k < a.tags.size(); ++k) {
            if (k) tags += ";";
            tags += a.tags[k];
        }
        o += std::to_string(a.id) + "," + fmtNum(a.startSec) + "," +
             fmtNum(a.endSec) + "," + (a.kind == Kind::Look ? "look" : "section") +
             "," + csvField(a.label) + "," + csvField(tags) + "," +
             std::to_string(a.rating) + "," + csvField(a.author) + "," +
             csvField(a.color) + "," + csvField(a.note) + "\n";
    }
    return o;
}

Error Store::importCsv(const std::string& text, bool replace) {
    std::vector<std::vector<std::string>> rows;
    if (!parseCsv(text, rows) || rows.empty()) return Error::ParseError;
    const std::vector<std::string> header = {"id","start","end","kind","label",
                                             "tags","rating","author","color","note"};
    if (rows[0] != header) return Error::ParseError;
    std::vector<Annotation> v;
    for (std::size_t r = 1; r < rows.size(); ++r) {
        const auto& c = rows[r];
        if (c.size() == 1 && c[0].empty()) continue;  // blank line
        if (c.size() != header.size()) return Error::ParseError;
        Annotation a;
        try {
            std::size_t used = 0;
            a.id = c[0].empty() ? 0 : std::stoull(c[0], &used);
            if (!c[0].empty() && used != c[0].size()) return Error::ParseError;
            a.startSec = std::stod(c[1], &used); if (used != c[1].size()) return Error::ParseError;
            a.endSec = std::stod(c[2], &used); if (used != c[2].size()) return Error::ParseError;
            a.rating = std::stoi(c[6], &used); if (used != c[6].size()) return Error::ParseError;
        } catch (...) { return Error::ParseError; }
        if (c[3] == "look") a.kind = Kind::Look;
        else if (c[3] == "section") a.kind = Kind::Section;
        else return Error::ParseError;
        a.label = c[4];
        if (!c[5].empty()) {
            std::size_t b = 0;
            while (true) {
                std::size_t p = c[5].find(';', b);
                a.tags.push_back(c[5].substr(b, p == std::string::npos ? p : p - b));
                if (p == std::string::npos) break;
                b = p + 1;
            }
        }
        a.author = c[7]; a.color = c[8].empty() ? "#6366f1" : c[8]; a.note = c[9];
        v.push_back(std::move(a));
        if (v.size() > caps_.maxAnnotations) return Error::CapacityExceeded;
    }
    return loadAll(std::move(v), replace);
}

Error agreement(const std::vector<Annotation>& a,
                const std::vector<Annotation>& b, double iouThreshold,
                Agreement& out) {
    if (!std::isfinite(iouThreshold) || iouThreshold < 0.0 || iouThreshold > 1.0)
        return Error::InvalidArgument;
    Pairing p = matchPairs(a, b, iouThreshold);
    out = Agreement{};
    out.matched = p.pairs.size();
    out.onlyA = a.size() - out.matched;
    out.onlyB = b.size() - out.matched;
    if (out.matched == 0) return Error::None;
    double iouSum = 0, labelHit = 0, ratingDiff = 0, jac = 0;
    for (std::size_t k = 0; k < p.pairs.size(); ++k) {
        const auto& x = a[p.pairs[k].first];
        const auto& y = b[p.pairs[k].second];
        iouSum += p.ious[k];
        if (lower(x.label) == lower(y.label)) labelHit += 1;
        ratingDiff += std::abs(x.rating - y.rating);
        jac += tagJaccard(x, y);
    }
    double n = double(out.matched);
    out.meanIoU = iouSum / n;
    out.labelAgreement = labelHit / n;
    out.ratingMeanAbsDiff = ratingDiff / n;
    out.tagJaccard = jac / n;
    return Error::None;
}

Error Store::merge(const Store& other, MergeStrategy strategy,
                   double iouThreshold, Store& out, Agreement& agr) const {
    if (Error e = agreement(items_, other.items_, iouThreshold, agr);
        e != Error::None) return e;
    Pairing p = matchPairs(items_, other.items_, iouThreshold);
    std::set<std::size_t> matchedA, matchedB;
    for (auto& pr : p.pairs) { matchedA.insert(pr.first); matchedB.insert(pr.second); }

    std::vector<Annotation> merged;
    if (strategy == MergeStrategy::KeepBoth) {
        merged = items_;
        merged.insert(merged.end(), other.items_.begin(), other.items_.end());
    } else {
        for (auto& pr : p.pairs) {
            const auto& x = items_[pr.first];
            const auto& y = other.items_[pr.second];
            Annotation m = x;
            m.id = 0;
            m.startSec = (x.startSec + y.startSec) / 2.0;
            m.endSec = (x.endSec + y.endSec) / 2.0;
            if (lower(x.label) != lower(y.label)) m.label = x.label + " / " + y.label;
            if (m.label.size() > caps_.maxLabel) m.label = x.label;
            m.rating = static_cast<int>(std::lround((x.rating + y.rating) / 2.0));
            m.author = x.author == y.author ? x.author : x.author + "+" + y.author;
            if (m.author.size() > caps_.maxAuthor) m.author = x.author;
            std::set<std::string> seen;
            m.tags.clear();
            for (auto* src : {&x, &y})
                for (auto& t : src->tags)
                    if (seen.insert(lower(t)).second &&
                        m.tags.size() < caps_.maxTags) m.tags.push_back(t);
            merged.push_back(std::move(m));
        }
        for (std::size_t i = 0; i < items_.size(); ++i)
            if (!matchedA.count(i)) { Annotation a = items_[i]; a.id = 0; merged.push_back(a); }
        for (std::size_t j = 0; j < other.items_.size(); ++j)
            if (!matchedB.count(j)) { Annotation a = other.items_[j]; a.id = 0; merged.push_back(a); }
    }
    if (merged.size() > caps_.maxAnnotations) return Error::CapacityExceeded;
    Store result(caps_, OverlapPolicy::Allow);  // merged set may overlap by design
    for (auto& a : merged) { a.id = 0; }
    if (Error e = result.loadAll(std::move(merged), true); e != Error::None)
        return e;
    result.undo_.clear(); result.redo_.clear();  // fresh history for merged store
    result.policy_ = policy_;
    out = std::move(result);
    return Error::None;
}

}  // namespace lumen::annotate

// LUMEN media3 — content-library depth. See library.hpp.
#include "lumen/media3/library.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <numeric>
#include <sstream>

namespace lumen::media3 {
namespace {
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n");
    return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}
std::uint64_t fnv(const std::string& s) {
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}
// Escape for the line-based serializations in this file: %XX for specials.
std::string esc(const std::string& s) {
    std::string out;
    for (unsigned char c : s) {
        if (c == '%' || c == '|' || c == ',' || c == '\n' || c == '=' || c == ';') {
            char buf[4]; std::snprintf(buf, sizeof buf, "%%%02X", c); out += buf;
        } else out += char(c);
    }
    return out;
}
std::string unesc(const std::string& s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() &&
            std::isxdigit((unsigned char)s[i + 1]) && std::isxdigit((unsigned char)s[i + 2])) {
            out += char(std::stoi(s.substr(i + 1, 2), nullptr, 16)); i += 2;
        } else out += s[i];
    }
    return out;
}
std::vector<std::string> split(const std::string& s, char sep) {
    std::vector<std::string> out; std::string cur;
    for (char c : s) { if (c == sep) { out.push_back(cur); cur.clear(); } else cur += c; }
    out.push_back(cur);
    return out;
}
bool parseNum(const std::string& s, double& v) {
    try { size_t n = 0; v = std::stod(s, &n); return n == s.size(); }
    catch (...) { return false; }
}
} // namespace

// ---- text helpers -----------------------------------------------------------
std::string slugify(const std::string& s) {
    std::string out; bool dash = false;
    for (unsigned char c : s) {
        if (std::isalnum(c)) { out += char(std::tolower(c)); dash = false; }
        else if (!out.empty() && !dash) { out += '-'; dash = true; }
    }
    while (!out.empty() && out.back() == '-') out.pop_back();
    return out.empty() ? "asset" : out;
}
std::vector<std::string> tokenize(const std::string& s) {
    std::vector<std::string> out; std::string cur;
    for (unsigned char c : s) {
        if (std::isalnum(c)) cur += char(std::tolower(c));
        else if (!cur.empty()) { out.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
int levenshtein(const std::string& a, const std::string& b) {
    std::vector<int> prev(b.size() + 1), cur(b.size() + 1);
    std::iota(prev.begin(), prev.end(), 0);
    for (size_t i = 1; i <= a.size(); ++i) {
        cur[0] = int(i);
        for (size_t j = 1; j <= b.size(); ++j)
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1,
                               prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
        prev = cur;
    }
    return prev[b.size()];
}
double similarity01(const std::string& a, const std::string& b) {
    std::string x = lower(a), y = lower(b);
    if (x.empty() && y.empty()) return 1;
    size_t m = std::max(x.size(), y.size());
    return m ? 1.0 - double(levenshtein(x, y)) / double(m) : 1;
}
std::string stableAssetId(const std::string& path, std::uint64_t checksum) {
    std::string base = media2::baseNameOf(path);
    auto dot = base.rfind('.');
    if (dot != std::string::npos && dot > 0) base = base.substr(0, dot);
    std::uint64_t h = fnv(lower(path)) ^ (checksum * 1099511628211ull);
    char buf[16]; std::snprintf(buf, sizeof buf, "%08x", unsigned(h & 0xffffffffu));
    return slugify(base) + "-" + buf;
}

// ---- search -------------------------------------------------------------------
namespace {
struct QNode {
    enum Kind { Term, And, Or, Not } kind = Term;
    std::string term;
    std::vector<QNode> kids;
};
struct QParser {
    std::vector<std::string> toks; size_t pos = 0; std::string error;
    std::string peek() const { return pos < toks.size() ? toks[pos] : ""; }
    bool eat(const std::string& t) { if (peek() == t) { ++pos; return true; } return false; }
    QNode parseOr() {
        QNode left = parseAnd();
        while (peek() == "OR") { ++pos; QNode n; n.kind = QNode::Or;
            n.kids.push_back(std::move(left)); n.kids.push_back(parseAnd());
            left = std::move(n); }
        return left;
    }
    QNode parseAnd() {
        QNode left = parseUnary();
        while (true) {
            if (eat("AND")) { /* explicit */ }
            else if (peek().empty() || peek() == "OR" || peek() == ")") break;
            QNode n; n.kind = QNode::And;
            n.kids.push_back(std::move(left)); n.kids.push_back(parseUnary());
            left = std::move(n);
        }
        return left;
    }
    QNode parseUnary() {
        if (eat("NOT") || eat("-")) { QNode n; n.kind = QNode::Not;
            n.kids.push_back(parseUnary()); return n; }
        if (eat("(")) { QNode n = parseOr();
            if (!eat(")")) error = "missing closing parenthesis";
            return n; }
        QNode n; n.kind = QNode::Term;
        if (pos < toks.size()) n.term = toks[pos++];
        else error = "unexpected end of query";
        if (!n.term.empty() && n.term[0] == '-' && n.term.size() > 1) {
            QNode neg; neg.kind = QNode::Not; n.term = n.term.substr(1);
            neg.kids.push_back(std::move(n)); return neg;
        }
        return n;
    }
};
std::vector<std::string> queryTokens(const std::string& text) {
    std::vector<std::string> out; std::string cur;
    auto flush = [&] { if (!cur.empty()) { out.push_back(cur); cur.clear(); } };
    for (char c : text) {
        if (c == '(' || c == ')') { flush(); out.emplace_back(1, c); }
        else if (std::isspace((unsigned char)c)) flush();
        else cur += c;
    }
    flush();
    for (auto& t : out) {
        std::string u = t;
        for (char& c : u) c = char(std::toupper((unsigned char)c));
        if (u == "AND" || u == "OR" || u == "NOT") t = u;
    }
    return out;
}
std::string printQuery(const QNode& n) {
    switch (n.kind) {
    case QNode::Term: return n.term;
    case QNode::Not: return "NOT " + printQuery(n.kids[0]);
    case QNode::And: return "(" + printQuery(n.kids[0]) + " AND " + printQuery(n.kids[1]) + ")";
    case QNode::Or: return "(" + printQuery(n.kids[0]) + " OR " + printQuery(n.kids[1]) + ")";
    }
    return "";
}
bool parseQueryTree(const std::string& text, QNode& out, std::string& error) {
    QParser p; p.toks = queryTokens(text);
    if (p.toks.empty()) { error = "empty query"; return false; }
    out = p.parseOr();
    if (!p.error.empty()) { error = p.error; return false; }
    if (p.pos != p.toks.size()) { error = "trailing tokens in query"; return false; }
    return true;
}
// Score one leaf term against an asset; <0 means no match.
double leafScore(const std::string& rawTerm, const MediaAsset& a) {
    std::string term = lower(rawTerm);
    auto fieldNum = [&](const std::string& name, double value) -> std::optional<double> {
        if (term.rfind(name, 0) != 0) return std::nullopt;
        std::string rest = term.substr(name.size());
        for (auto [op, fn] : {std::pair{">=", 0}, {">", 1}, {"<=", 2}, {"<", 3}, {"=", 4}}) {
            if (rest.rfind(op, 0) == 0) {
                double v; if (!parseNum(rest.substr(std::string(op).size()), v)) return -1;
                bool ok = fn == 0 ? value >= v : fn == 1 ? value > v :
                          fn == 2 ? value <= v : fn == 3 ? value < v : value == v;
                return ok ? 2.0 : -1.0;
            }
        }
        return std::nullopt;
    };
    for (auto [name, value] : {std::pair{"rating", double(a.rating)},
                               {"dur", a.effectiveDuration()},
                               {"duration", a.effectiveDuration()},
                               {"width", double(a.width)}, {"height", double(a.height)},
                               {"size", double(a.fileSizeBytes)},
                               {"plays", double(a.playCount)}, {"fps", a.fps}}) {
        if (auto r = fieldNum(name, value)) return *r;
    }
    auto colon = term.find(':');
    if (colon != std::string::npos) {
        std::string field = term.substr(0, colon), value = term.substr(colon + 1);
        if (field == "tag") return a.tags.count(value) ? 3.0 : -1;
        if (field == "kind") return media2::toString(a.kind) == value ? 2.0 : -1;
        if (field == "folder")
            return lower(a.folder).rfind(value, 0) == 0 ? 2.0 : -1;
        if (field == "label") return lower(a.colorLabel) == value ? 2.0 : -1;
        if (field == "codec") return lower(a.codec) == value ? 2.0 : -1;
        if (field == "missing") return a.missing == (value == "true" || value == "1") ? 2.0 : -1;
        if (field == "healthy") return a.healthy() == (value == "true" || value == "1") ? 2.0 : -1;
        if (field == "proxy") return media2::toString(a.proxy) == value ? 2.0 : -1;
        return -1; // unknown field never matches (parseQuery flags it)
    }
    // Bare word: exact token > prefix > substring > fuzzy token.
    std::vector<std::string> words;
    for (auto* src : {&a.name, &a.path, &a.notes, &a.folder})
        for (auto& w : tokenize(*src)) words.push_back(w);
    for (auto& t : a.tags) words.push_back(lower(t));
    double best = -1;
    for (auto& w : words) {
        if (w == term) best = std::max(best, 4.0);
        else if (w.rfind(term, 0) == 0) best = std::max(best, 3.0);
        else if (w.find(term) != std::string::npos) best = std::max(best, 2.0);
        else if (term.size() >= 4 && similarity01(w, term) >= 0.6)
            best = std::max(best, 1.0 + similarity01(w, term));
    }
    return best;
}
struct EvalResult { bool match = false; double score = 0; std::vector<std::string> matched; };
EvalResult evalQuery(const QNode& n, const MediaAsset& a) {
    switch (n.kind) {
    case QNode::Term: {
        double s = leafScore(n.term, a);
        return {s >= 0, std::max(0.0, s), s >= 0 ? std::vector{n.term} : std::vector<std::string>{}};
    }
    case QNode::Not: { auto r = evalQuery(n.kids[0], a); return {!r.match, 0, {}}; }
    case QNode::And: {
        auto l = evalQuery(n.kids[0], a), r = evalQuery(n.kids[1], a);
        if (!l.match || !r.match) return {};
        l.score += r.score;
        l.matched.insert(l.matched.end(), r.matched.begin(), r.matched.end());
        return {true, l.score, l.matched};
    }
    case QNode::Or: {
        auto l = evalQuery(n.kids[0], a), r = evalQuery(n.kids[1], a);
        if (!l.match && !r.match) return {};
        EvalResult out{true, 0, {}};
        if (l.match) { out.score += l.score; out.matched = l.matched; }
        if (r.match) { out.score += r.score;
            out.matched.insert(out.matched.end(), r.matched.begin(), r.matched.end()); }
        return out;
    }
    }
    return {};
}
bool knownFieldTerm(const std::string& term, std::string& error) {
    std::string t = lower(term);
    auto colon = t.find(':');
    if (colon == std::string::npos) return true;
    std::string field = t.substr(0, colon);
    static const std::set<std::string> fields = {"tag", "kind", "folder", "label",
        "codec", "missing", "healthy", "proxy"};
    if (!fields.count(field)) { error = "unknown search field: " + field; return false; }
    return true;
}
void collectTerms(const QNode& n, std::vector<std::string>& out) {
    if (n.kind == QNode::Term) out.push_back(n.term);
    for (auto& k : n.kids) collectTerms(k, out);
}
} // namespace

ParsedQuery parseQuery(const std::string& text) {
    ParsedQuery out;
    if (trim(text).empty()) { out.ok = true; out.normalized = ""; return out; }
    QNode tree; std::string error;
    if (!parseQueryTree(text, tree, error)) { out.error = error; return out; }
    std::vector<std::string> terms; collectTerms(tree, terms);
    for (auto& t : terms) if (!knownFieldTerm(t, error)) { out.error = error; return out; }
    out.ok = true; out.normalized = printQuery(tree);
    return out;
}

void SearchIndex::build(const ContentLibrary& lib) {
    assets_.clear(); vocabulary_.clear();
    for (auto& [id, a] : lib.assets()) {
        assets_.push_back(a);
        for (auto* src : {&a.name, &a.path, &a.folder})
            for (auto& w : tokenize(*src)) vocabulary_.insert(w);
        for (auto& t : a.tags) { vocabulary_.insert(lower(t)); vocabulary_.insert("tag:" + lower(t)); }
        vocabulary_.insert("kind:" + media2::toString(a.kind));
    }
}
std::vector<SearchHit> SearchIndex::query(const std::string& text, std::size_t limit) const {
    std::vector<SearchHit> hits;
    if (trim(text).empty()) {
        for (auto& a : assets_) hits.push_back({a.id, 0, {}});
    } else {
        QNode tree; std::string error;
        if (!parseQueryTree(text, tree, error)) return {};
        for (auto& a : assets_) {
            auto r = evalQuery(tree, a);
            if (r.match) hits.push_back({a.id, r.score, r.matched});
        }
    }
    std::map<std::string, std::string> names;
    for (auto& a : assets_) names[a.id] = lower(a.name);
    std::sort(hits.begin(), hits.end(), [&](const SearchHit& x, const SearchHit& y) {
        if (x.score != y.score) return x.score > y.score;
        return names[x.assetId] < names[y.assetId];
    });
    if (limit && hits.size() > limit) hits.resize(limit);
    return hits;
}
std::vector<std::string> SearchIndex::suggest(const std::string& prefix, std::size_t limit) const {
    std::string p = lower(trim(prefix));
    std::vector<std::string> out;
    for (auto& w : vocabulary_)
        if (w.rfind(p, 0) == 0 && w != p) out.push_back(w);
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) {
        return a.size() != b.size() ? a.size() < b.size() : a < b;
    });
    if (out.size() > limit) out.resize(limit);
    return out;
}

// ---- rules ----------------------------------------------------------------------
Rule Rule::leaf(std::string field, Cmp cmp, std::string value) {
    Rule r; r.op = RuleOp::Leaf; r.field = std::move(field); r.cmp = cmp;
    r.value = std::move(value); return r;
}
Rule Rule::all(std::vector<Rule> kids) { Rule r; r.op = RuleOp::All; r.children = std::move(kids); return r; }
Rule Rule::any(std::vector<Rule> kids) { Rule r; r.op = RuleOp::Any; r.children = std::move(kids); return r; }
Rule Rule::negate(Rule kid) { Rule r; r.op = RuleOp::Not; r.children = {std::move(kid)}; return r; }

bool Rule::matches(const MediaAsset& a) const {
    switch (op) {
    case RuleOp::All:
        return std::all_of(children.begin(), children.end(),
                           [&](const Rule& c) { return c.matches(a); });
    case RuleOp::Any:
        return std::any_of(children.begin(), children.end(),
                           [&](const Rule& c) { return c.matches(a); });
    case RuleOp::Not:
        return children.empty() || !children[0].matches(a);
    case RuleOp::Leaf: break;
    }
    std::string f = lower(field), v = lower(value);
    if (cmp == Cmp::HasTag || f == "tag") return a.tags.count(v) > 0;
    if (cmp == Cmp::InFolder || f == "folder") {
        std::string folder = lower(a.folder);
        return folder == v || folder.rfind(v + "/", 0) == 0;
    }
    std::optional<double> num;
    if (f == "rating") num = a.rating;
    else if (f == "duration" || f == "dur") num = a.effectiveDuration();
    else if (f == "width") num = a.width;
    else if (f == "height") num = a.height;
    else if (f == "size") num = double(a.fileSizeBytes);
    else if (f == "plays") num = double(a.playCount);
    if (num) {
        double target; if (!parseNum(value, target)) return false;
        switch (cmp) {
        case Cmp::Eq: return *num == target; case Cmp::Ne: return *num != target;
        case Cmp::Gt: return *num > target; case Cmp::Ge: return *num >= target;
        case Cmp::Lt: return *num < target; case Cmp::Le: return *num <= target;
        default: return false;
        }
    }
    std::string actual;
    if (f == "name") actual = lower(a.name);
    else if (f == "kind") actual = media2::toString(a.kind);
    else if (f == "label") actual = lower(a.colorLabel);
    else if (f == "codec") actual = lower(a.codec);
    else if (f == "missing") actual = a.missing ? "true" : "false";
    else if (f == "healthy") actual = a.healthy() ? "true" : "false";
    else return false;
    switch (cmp) {
    case Cmp::Eq: return actual == v;
    case Cmp::Ne: return actual != v;
    case Cmp::Contains: return actual.find(v) != std::string::npos;
    default: return false;
    }
}
std::string Rule::describe() const {
    switch (op) {
    case RuleOp::All: case RuleOp::Any: {
        std::string out = op == RuleOp::All ? "ALL(" : "ANY(";
        for (size_t i = 0; i < children.size(); ++i) {
            if (i) out += ", ";
            out += children[i].describe();
        }
        return out + ")";
    }
    case RuleOp::Not: return "NOT(" + (children.empty() ? "" : children[0].describe()) + ")";
    case RuleOp::Leaf: {
        const char* ops[] = {"=", "!=", "~", ">", ">=", "<", "<=", " has-tag ", " in "};
        return field + ops[int(cmp)] + value;
    }
    }
    return "";
}
std::string Rule::serialize() const {
    // S-expression: (all child...) (any ...) (not child) (leaf field cmp value)
    switch (op) {
    case RuleOp::All: case RuleOp::Any: {
        std::string out = op == RuleOp::All ? "(all" : "(any";
        for (auto& c : children) out += " " + c.serialize();
        return out + ")";
    }
    case RuleOp::Not:
        return "(not " + (children.empty() ? std::string("(all)") : children[0].serialize()) + ")";
    case RuleOp::Leaf:
        return "(leaf " + esc(field) + " " + std::to_string(int(cmp)) + " " + esc(value) + ")";
    }
    return "";
}
std::optional<Rule> Rule::deserialize(const std::string& s) {
    std::vector<std::string> toks; std::string cur;
    for (char c : s) {
        if (c == '(' || c == ')') { if (!cur.empty()) { toks.push_back(cur); cur.clear(); }
            toks.emplace_back(1, c); }
        else if (std::isspace((unsigned char)c)) { if (!cur.empty()) { toks.push_back(cur); cur.clear(); } }
        else cur += c;
    }
    if (!cur.empty()) toks.push_back(cur);
    size_t pos = 0;
    std::function<std::optional<Rule>()> parse = [&]() -> std::optional<Rule> {
        if (pos >= toks.size() || toks[pos++] != "(") return std::nullopt;
        if (pos >= toks.size()) return std::nullopt;
        std::string head = toks[pos++];
        Rule r;
        if (head == "leaf") {
            if (pos + 3 >= toks.size()) return std::nullopt;
            r = Rule::leaf(unesc(toks[pos]), Cmp(std::stoi(toks[pos + 1])), unesc(toks[pos + 2]));
            pos += 3;
        } else if (head == "all" || head == "any") {
            r.op = head == "all" ? RuleOp::All : RuleOp::Any;
            while (pos < toks.size() && toks[pos] == "(") {
                auto kid = parse(); if (!kid) return std::nullopt;
                r.children.push_back(std::move(*kid));
            }
        } else if (head == "not") {
            auto kid = parse(); if (!kid) return std::nullopt;
            r = Rule::negate(std::move(*kid));
        } else return std::nullopt;
        if (pos >= toks.size() || toks[pos++] != ")") return std::nullopt;
        return r;
    };
    auto out = parse();
    if (!out || pos != toks.size()) return std::nullopt;
    return out;
}
std::vector<const MediaAsset*> applyRule(const ContentLibrary& lib, const Rule& r) {
    std::vector<const MediaAsset*> out;
    for (auto& [id, a] : lib.assets()) if (r.matches(a)) out.push_back(&a);
    return out;
}

// ---- ingest -----------------------------------------------------------------------
IngestReport ingestBatch(ContentLibrary& lib, std::vector<MediaAsset> items,
                         const IngestOptions& opts) {
    IngestReport rep;
    for (auto& item : items) {
        if (item.id.empty() && opts.inferId) item.id = stableAssetId(item.path, item.checksum);
        if (item.folder.empty()) item.folder = opts.defaultFolder;
        for (auto& t : opts.defaultTags) item.tags.insert(t);
        media2::normalizeAsset(item);
        if (opts.skipUnhealthy && !item.healthy()) {
            ++rep.rejected;
            rep.errors.push_back(item.path + ": unhealthy asset rejected");
            continue;
        }
        std::string error;
        if (!lib.find(item.id)) {
            if (lib.add(item, &error)) { ++rep.added; rep.addedIds.push_back(item.id); }
            else { ++rep.rejected; rep.errors.push_back(item.path + ": " + error); }
            continue;
        }
        switch (opts.policy) {
        case ConflictPolicy::Skip: ++rep.skipped; break;
        case ConflictPolicy::Replace:
            if (lib.update(item, &error)) { ++rep.replaced; rep.addedIds.push_back(item.id); }
            else { ++rep.rejected; rep.errors.push_back(item.path + ": " + error); }
            break;
        case ConflictPolicy::KeepBoth:
        case ConflictPolicy::RenameIncoming: {
            std::string base = item.id; int n = 2;
            while (lib.find(item.id)) item.id = base + "-" + std::to_string(n++);
            if (opts.policy == ConflictPolicy::RenameIncoming)
                item.name += " (copy)";
            if (lib.add(item, &error)) { ++rep.renamed; ++rep.added; rep.addedIds.push_back(item.id); }
            else { ++rep.rejected; rep.errors.push_back(item.path + ": " + error); }
            break;
        }
        }
    }
    return rep;
}

// ---- collections ---------------------------------------------------------------------
bool CollectionTree::add(Collection c, std::string* error) {
    if (c.id.empty()) { if (error) *error = "empty collection id"; return false; }
    if (cols_.count(c.id)) { if (error) *error = "duplicate collection id: " + c.id; return false; }
    if (!c.parentId.empty() && !cols_.count(c.parentId)) {
        { if (error) *error = "unknown parent: " + c.parentId; return false; }
    }
    cols_[c.id] = std::move(c);
    return true;
}
bool CollectionTree::remove(const std::string& id) {
    auto it = cols_.find(id);
    if (it == cols_.end()) return false;
    std::string parent = it->second.parentId;
    for (auto& [cid, c] : cols_) if (c.parentId == id) c.parentId = parent;
    cols_.erase(it);
    return true;
}
bool CollectionTree::move(const std::string& id, const std::string& newParentId) {
    auto it = cols_.find(id);
    if (it == cols_.end()) return false;
    if (!newParentId.empty() && !cols_.count(newParentId)) return false;
    // Cycle check: new parent must not be the node or its descendant.
    for (std::string cur = newParentId; !cur.empty();) {
        if (cur == id) return false;
        auto p = cols_.find(cur);
        cur = p == cols_.end() ? "" : p->second.parentId;
    }
    it->second.parentId = newParentId;
    return true;
}
const Collection* CollectionTree::find(const std::string& id) const {
    auto it = cols_.find(id);
    return it == cols_.end() ? nullptr : &it->second;
}
std::vector<std::string> CollectionTree::childrenOf(const std::string& id) const {
    std::vector<std::string> out;
    for (auto& [cid, c] : cols_) if (c.parentId == id) out.push_back(cid);
    return out;
}
std::vector<std::string> CollectionTree::descendantsOf(const std::string& id) const {
    std::vector<std::string> out, stack = childrenOf(id);
    while (!stack.empty()) {
        std::string cur = stack.back(); stack.pop_back();
        out.push_back(cur);
        for (auto& k : childrenOf(cur)) stack.push_back(k);
    }
    std::sort(out.begin(), out.end());
    return out;
}
std::string CollectionTree::pathOf(const std::string& id) const {
    std::vector<std::string> parts;
    for (std::string cur = id; !cur.empty();) {
        auto it = cols_.find(cur);
        if (it == cols_.end()) break;
        parts.push_back(it->second.name.empty() ? it->second.id : it->second.name);
        cur = it->second.parentId;
    }
    std::reverse(parts.begin(), parts.end());
    std::string out;
    for (size_t i = 0; i < parts.size(); ++i) { if (i) out += "/"; out += parts[i]; }
    return out;
}
std::set<std::string> CollectionTree::assetsRecursive(const std::string& id) const {
    std::set<std::string> out;
    auto addFrom = [&](const std::string& cid) {
        if (auto* c = find(cid)) out.insert(c->assetIds.begin(), c->assetIds.end());
    };
    addFrom(id);
    for (auto& d : descendantsOf(id)) addFrom(d);
    return out;
}
std::set<std::string> CollectionTree::effectiveTags(const std::string& id) const {
    std::set<std::string> out;
    for (std::string cur = id; !cur.empty();) {
        auto it = cols_.find(cur);
        if (it == cols_.end()) break;
        out.insert(it->second.inheritedTags.begin(), it->second.inheritedTags.end());
        cur = it->second.parentId;
    }
    return out;
}
bool CollectionTree::addAsset(const std::string& colId, const std::string& assetId) {
    auto it = cols_.find(colId);
    if (it == cols_.end()) return false;
    it->second.assetIds.insert(assetId);
    return true;
}
bool CollectionTree::removeAssetEverywhere(const std::string& assetId) {
    bool any = false;
    for (auto& [cid, c] : cols_) any = c.assetIds.erase(assetId) > 0 || any;
    return any;
}
std::vector<std::string> CollectionTree::collectionsOf(const std::string& assetId) const {
    std::vector<std::string> out;
    for (auto& [cid, c] : cols_) if (c.assetIds.count(assetId)) out.push_back(cid);
    return out;
}
std::string CollectionTree::serialize() const {
    std::string out = "lumen-media3-collections v1\n";
    for (auto& [id, c] : cols_) {
        out += esc(c.id) + "|" + esc(c.name) + "|" + esc(c.parentId) + "|" +
               esc(c.colorLabel) + "|";
        bool first = true;
        for (auto& a : c.assetIds) { if (!first) out += ","; out += esc(a); first = false; }
        out += "|";
        first = true;
        for (auto& t : c.inheritedTags) { if (!first) out += ","; out += esc(t); first = false; }
        out += "\n";
    }
    return out;
}
bool CollectionTree::deserialize(const std::string& s, std::string* error) {
    auto lines = split(s, '\n');
    if (lines.empty() || lines[0] != "lumen-media3-collections v1") {
        { if (error) *error = "bad collections header"; return false; }
    }
    std::map<std::string, Collection> fresh;
    for (size_t i = 1; i < lines.size(); ++i) {
        if (trim(lines[i]).empty()) continue;
        auto f = split(lines[i], '|');
        if (f.size() != 6) { if (error) *error = "bad collection line"; return false; }
        Collection c;
        c.id = unesc(f[0]); c.name = unesc(f[1]); c.parentId = unesc(f[2]);
        c.colorLabel = unesc(f[3]);
        if (!f[4].empty()) for (auto& a : split(f[4], ',')) c.assetIds.insert(unesc(a));
        if (!f[5].empty()) for (auto& t : split(f[5], ',')) c.inheritedTags.insert(unesc(t));
        if (c.id.empty() || fresh.count(c.id)) {
            { if (error) *error = "duplicate/empty collection id"; return false; }
        }
        fresh[c.id] = std::move(c);
    }
    for (auto& [id, c] : fresh)
        if (!c.parentId.empty() && !fresh.count(c.parentId)) {
            { if (error) *error = "unknown parent: " + c.parentId; return false; }
        }
    cols_ = std::move(fresh);
    return true;
}

// ---- metadata ---------------------------------------------------------------------------
bool MetadataSchema::define(CustomFieldDef def, std::string* error) {
    if (def.key.empty()) { if (error) *error = "empty field key"; return false; }
    if (defs_.count(def.key)) { if (error) *error = "duplicate field: " + def.key; return false; }
    if (def.type == FieldType::Choice && def.choices.empty()) {
        { if (error) *error = "choice field needs choices"; return false; }
    }
    if (!def.defaultValue.empty()) {
        // Validate default against the def being added.
        MetadataSchema probe; probe.defs_[def.key] = def;
        std::string e = probe.validateValue(def.key, def.defaultValue);
        if (!e.empty()) { if (error) *error = e; return false; }
    }
    defs_[def.key] = std::move(def);
    return true;
}
const CustomFieldDef* MetadataSchema::field(const std::string& key) const {
    auto it = defs_.find(key);
    return it == defs_.end() ? nullptr : &it->second;
}
std::vector<std::string> MetadataSchema::keys() const {
    std::vector<std::string> out;
    for (auto& [k, d] : defs_) out.push_back(k);
    return out;
}
std::string MetadataSchema::validateValue(const std::string& key,
                                          const std::string& value) const {
    const auto* def = field(key);
    if (!def) return "unknown field: " + key;
    if (value.empty()) return def->required ? "required field empty: " + key : "";
    switch (def->type) {
    case FieldType::Text: return "";
    case FieldType::Number: { double v; return parseNum(value, v) ? "" : "not a number: " + key; }
    case FieldType::Bool:
        return (value == "true" || value == "false" || value == "1" || value == "0")
                   ? "" : "not a bool: " + key;
    case FieldType::Date: { // YYYY-MM-DD with sane ranges
        if (value.size() != 10 || value[4] != '-' || value[7] != '-')
            return "date must be YYYY-MM-DD: " + key;
        int y, m, d;
        try { y = std::stoi(value.substr(0, 4)); m = std::stoi(value.substr(5, 2));
              d = std::stoi(value.substr(8, 2)); }
        catch (...) { return "bad date: " + key; }
        return (y >= 1900 && y <= 2200 && m >= 1 && m <= 12 && d >= 1 && d <= 31)
                   ? "" : "date out of range: " + key;
    }
    case FieldType::Choice:
        return std::find(def->choices.begin(), def->choices.end(), value) != def->choices.end()
                   ? "" : "not an allowed choice: " + key;
    }
    return "";
}
std::vector<std::string> MetadataSchema::validateRecord(
    const std::map<std::string, std::string>& values) const {
    std::vector<std::string> errors;
    for (auto& [k, v] : values) {
        std::string e = validateValue(k, v);
        if (!e.empty()) errors.push_back(e);
    }
    for (auto& [k, def] : defs_)
        if (def.required && !values.count(k))
            errors.push_back("missing required field: " + k);
    return errors;
}
std::map<std::string, std::string> MetadataSchema::withDefaults(
    std::map<std::string, std::string> values) const {
    for (auto& [k, def] : defs_)
        if (!values.count(k) && !def.defaultValue.empty()) values[k] = def.defaultValue;
    return values;
}
bool MetadataStore::set(const std::string& assetId, const std::string& key,
                        const std::string& value, std::string* error) {
    std::string e = schema_.validateValue(key, value);
    if (!e.empty()) { if (error) *error = e; return false; }
    if (value.empty()) data_[assetId].erase(key);
    else data_[assetId][key] = value;
    return true;
}
std::optional<std::string> MetadataStore::get(const std::string& assetId,
                                              const std::string& key) const {
    auto it = data_.find(assetId);
    if (it == data_.end()) return std::nullopt;
    auto kv = it->second.find(key);
    return kv == it->second.end() ? std::nullopt : std::optional(kv->second);
}
std::map<std::string, std::string> MetadataStore::record(const std::string& assetId) const {
    auto it = data_.find(assetId);
    return schema_.withDefaults(it == data_.end()
        ? std::map<std::string, std::string>{} : it->second);
}
std::vector<std::string> MetadataStore::assetsWhere(const std::string& key,
                                                    const std::string& value) const {
    std::vector<std::string> out;
    for (auto& [id, rec] : data_) {
        auto it = rec.find(key);
        if (it != rec.end() && it->second == value) out.push_back(id);
    }
    return out;
}
void MetadataStore::eraseAsset(const std::string& assetId) { data_.erase(assetId); }
std::string MetadataStore::serialize() const {
    std::string out = "lumen-media3-metadata v1\n";
    for (auto& [id, rec] : data_)
        for (auto& [k, v] : rec)
            out += esc(id) + "|" + esc(k) + "|" + esc(v) + "\n";
    return out;
}
bool MetadataStore::deserialize(const std::string& s, std::string* error) {
    auto lines = split(s, '\n');
    if (lines.empty() || lines[0] != "lumen-media3-metadata v1") {
        { if (error) *error = "bad metadata header"; return false; }
    }
    std::map<std::string, std::map<std::string, std::string>> fresh;
    for (size_t i = 1; i < lines.size(); ++i) {
        if (trim(lines[i]).empty()) continue;
        auto f = split(lines[i], '|');
        if (f.size() != 3) { if (error) *error = "bad metadata line"; return false; }
        std::string id = unesc(f[0]), key = unesc(f[1]), value = unesc(f[2]);
        std::string e = schema_.validateValue(key, value);
        if (!e.empty()) { if (error) *error = e; return false; }
        fresh[id][key] = value;
    }
    data_ = std::move(fresh);
    return true;
}

// ---- usage --------------------------------------------------------------------------------
void UsageIndex::add(UsageRef ref) {
    if (std::find(refs_.begin(), refs_.end(), ref) == refs_.end())
        refs_.push_back(std::move(ref));
}
void UsageIndex::removeConsumer(const std::string& kind, const std::string& consumerId) {
    refs_.erase(std::remove_if(refs_.begin(), refs_.end(), [&](const UsageRef& r) {
        return r.consumerKind == kind && r.consumerId == consumerId;
    }), refs_.end());
}
std::vector<UsageRef> UsageIndex::usagesOf(const std::string& assetId) const {
    std::vector<UsageRef> out;
    for (auto& r : refs_) if (r.assetId == assetId) out.push_back(r);
    return out;
}
std::size_t UsageIndex::usageCount(const std::string& assetId) const {
    return usagesOf(assetId).size();
}
std::vector<std::string> UsageIndex::unusedAssets(const ContentLibrary& lib) const {
    std::set<std::string> used;
    for (auto& r : refs_) used.insert(r.assetId);
    std::vector<std::string> out;
    for (auto& [id, a] : lib.assets()) if (!used.count(id)) out.push_back(id);
    return out;
}
std::map<std::string, std::vector<UsageRef>> UsageIndex::impactOf(
    const std::vector<std::string>& assetIds) const {
    std::map<std::string, std::vector<UsageRef>> out;
    for (auto& id : assetIds) {
        auto uses = usagesOf(id);
        if (!uses.empty()) out[id] = uses;
    }
    return out;
}
void UsageIndex::indexPlaylists(const ContentLibrary& lib) {
    removeConsumer("playlist", ""); // no-op safeguard; real removal below
    refs_.erase(std::remove_if(refs_.begin(), refs_.end(),
        [](const UsageRef& r) { return r.consumerKind == "playlist"; }), refs_.end());
    for (auto& [pid, p] : lib.playlists())
        for (auto& aid : p.assetIds) add({aid, "playlist", pid, p.name});
}

// ---- audit -----------------------------------------------------------------------------------
std::vector<AuditIssue> auditLibrary(const ContentLibrary& lib,
                                     const AuditOptions& opts,
                                     const UsageIndex* usage) {
    std::vector<AuditIssue> issues;
    std::set<std::string> dupIds;
    for (auto& group : lib.duplicateGroups())
        for (auto& id : group) dupIds.insert(id);
    for (auto& [id, a] : lib.assets()) {
        auto add = [&](const char* code, Severity sev, std::string msg, std::string fix) {
            issues.push_back({id, code, std::move(msg), std::move(fix), sev});
        };
        if (a.missing) add("missing", Severity::Error, "media file missing: " + a.path,
                           "relink by basename or mark removed");
        if (a.kind == MediaKind::Unknown)
            add("unknown-kind", Severity::Warning, "unrecognized media kind",
                "check extension/codec");
        if ((a.kind == MediaKind::Video || a.kind == MediaKind::Image) &&
            (a.width <= 0 || a.height <= 0))
            add("bad-resolution", Severity::Error, "missing resolution", "re-probe media");
        if (a.kind == MediaKind::Video && a.durationSec <= 0)
            add("zero-duration", Severity::Error, "video with zero duration", "re-probe media");
        if (a.kind == MediaKind::Video && opts.minVideoHeight > 0 &&
            a.height > 0 && a.height < opts.minVideoHeight)
            add("low-resolution", Severity::Warning,
                "video height below show minimum", "replace with higher-res master");
        if (a.kind == MediaKind::Video && a.fileSizeBytes > opts.proxyAboveBytes &&
            a.proxy == media2::ProxyState::None)
            add("no-proxy", Severity::Warning, "large video without proxy",
                "generate proxy (see planProxies)");
        if (a.proxy == media2::ProxyState::Failed)
            add("proxy-failed", Severity::Warning, "proxy generation failed", "retry proxy");
        if (dupIds.count(id))
            add("duplicate", Severity::Info, "duplicate content in library",
                "review and keep one master");
        if (a.rating == 0 && a.playCount == 0)
            add("unrated-unused", Severity::Info, "never played and unrated",
                "rate it or archive it");
        if (opts.staleAfterUs > 0 && a.addedAtUs > 0 &&
            opts.nowUs - a.addedAtUs > opts.staleAfterUs && a.playCount == 0)
            add("stale", Severity::Info, "old and never played", "archive candidate");
        if (a.inSec > 0 && a.outSec > 0 && a.outSec <= a.inSec)
            add("bad-trim", Severity::Error, "trim out <= in", "fix trim points");
        if (opts.flagUnused && usage && usage->usageCount(id) == 0)
            add("unused", Severity::Info, "not referenced by any consumer",
                "safe to remove after review");
    }
    std::sort(issues.begin(), issues.end(), [](const AuditIssue& x, const AuditIssue& y) {
        if (x.severity != y.severity) return int(x.severity) > int(y.severity);
        return x.assetId != y.assetId ? x.assetId < y.assetId : x.code < y.code;
    });
    return issues;
}
std::vector<RepairStep> repairPlan(const std::vector<AuditIssue>& issues) {
    std::vector<RepairStep> plan;
    std::set<std::pair<std::string, std::string>> seen;
    for (auto& i : issues) {
        RepairAction action = RepairAction::None;
        if (i.code == "missing") action = RepairAction::Relink;
        else if (i.code == "no-proxy" || i.code == "proxy-failed")
            action = RepairAction::GenerateProxy;
        else if (i.code == "duplicate") action = RepairAction::ReviewDuplicate;
        else if (i.code == "bad-trim" || i.code == "unknown-kind")
            action = RepairAction::Normalize;
        else if (i.code == "unused" || i.code == "stale")
            action = RepairAction::RemoveAsset; // suggestion only; never auto-applied
        if (action != RepairAction::None && seen.insert({i.assetId, i.code}).second)
            plan.push_back({i.assetId, i.code, action});
    }
    return plan;
}
std::size_t applySafeRepairs(ContentLibrary& lib, const std::vector<RepairStep>& plan) {
    std::size_t applied = 0;
    for (auto& step : plan) {
        if (step.action != RepairAction::Normalize) continue;
        if (auto* a = lib.find(step.assetId)) {
            MediaAsset copy = *a;
            media2::normalizeAsset(copy);
            if (lib.update(copy)) ++applied;
        }
    }
    return applied;
}

// ---- proxy / cache ------------------------------------------------------------------------------
std::int64_t estimateProxyBytes(const MediaAsset& a, int proxyHeight) {
    if (a.kind != MediaKind::Video || a.height <= 0 || proxyHeight <= 0) return 0;
    double scale = std::min(1.0, double(proxyHeight) / a.height);
    double w = a.width * scale, h = a.height * scale;
    double fps = a.fps > 0 ? a.fps : 25;
    // ~0.12 bits/pixel/frame for a mezzanine proxy codec.
    double bytesPerSec = w * h * fps * 0.12 / 8.0;
    return std::int64_t(bytesPerSec * std::max(0.0, a.effectiveDuration()));
}
std::vector<ProxyJob> planProxies(const ContentLibrary& lib, std::int64_t budgetBytes,
                                  int maxProxyHeight) {
    std::vector<ProxyJob> candidates;
    for (auto& [id, a] : lib.assets()) {
        if (a.kind != MediaKind::Video || a.missing) continue;
        if (a.proxy == media2::ProxyState::Ready ||
            a.proxy == media2::ProxyState::NotNeeded) continue;
        if (a.height <= maxProxyHeight) continue; // already small
        ProxyJob job;
        job.assetId = id; job.srcW = a.width; job.srcH = a.height;
        job.proxyH = maxProxyHeight;
        job.proxyW = int(std::lround(double(a.width) * maxProxyHeight / a.height));
        job.proxyW = std::max(2, job.proxyW & ~1);
        job.estBytes = estimateProxyBytes(a, maxProxyHeight);
        job.priority = a.rating * 10 + std::min(50.0, double(a.playCount)) +
                       std::min(20.0, double(a.fileSizeBytes) / 1e8);
        job.reason = "rating " + std::to_string(a.rating) + ", plays " +
                     std::to_string(a.playCount);
        if (job.estBytes > 0) candidates.push_back(job);
    }
    std::sort(candidates.begin(), candidates.end(),
              [](const ProxyJob& x, const ProxyJob& y) {
                  double rx = x.priority / std::max<std::int64_t>(1, x.estBytes);
                  double ry = y.priority / std::max<std::int64_t>(1, y.estBytes);
                  return rx != ry ? rx > ry : x.assetId < y.assetId;
              });
    std::vector<ProxyJob> plan;
    std::int64_t spent = 0;
    for (auto& job : candidates) {
        if (spent + job.estBytes <= budgetBytes) { plan.push_back(job); spent += job.estBytes; }
    }
    return plan;
}
EvictionPlan planEviction(std::vector<CacheEntry> entries, std::int64_t budgetBytes) {
    EvictionPlan plan;
    std::int64_t total = 0;
    for (auto& e : entries) total += e.bytes;
    std::sort(entries.begin(), entries.end(), [](const CacheEntry& a, const CacheEntry& b) {
        if (a.lastUsedUs != b.lastUsedUs) return a.lastUsedUs < b.lastUsedUs;
        return a.id < b.id;
    });
    for (auto& e : entries) {
        if (total <= budgetBytes) break;
        if (e.pinned) continue;
        plan.evictIds.push_back(e.id);
        plan.bytesFreed += e.bytes;
        total -= e.bytes;
    }
    plan.fitsBudget = total <= budgetBytes;
    return plan;
}

// ---- revisions --------------------------------------------------------------------------------------
std::vector<FieldChange> diffAssets(const MediaAsset& a, const MediaAsset& b) {
    std::vector<FieldChange> out;
    auto cmp = [&](const char* field, const std::string& x, const std::string& y) {
        if (x != y) out.push_back({field, x, y});
    };
    auto num = [](double v) { char buf[32]; std::snprintf(buf, sizeof buf, "%.4g", v); return std::string(buf); };
    cmp("name", a.name, b.name); cmp("path", a.path, b.path);
    cmp("kind", media2::toString(a.kind), media2::toString(b.kind));
    cmp("width", std::to_string(a.width), std::to_string(b.width));
    cmp("height", std::to_string(a.height), std::to_string(b.height));
    cmp("duration", num(a.durationSec), num(b.durationSec));
    cmp("folder", a.folder, b.folder);
    cmp("rating", std::to_string(a.rating), std::to_string(b.rating));
    cmp("label", a.colorLabel, b.colorLabel);
    cmp("trim", num(a.inSec) + "-" + num(a.outSec), num(b.inSec) + "-" + num(b.outSec));
    cmp("loop", a.loop ? "true" : "false", b.loop ? "true" : "false");
    cmp("missing", a.missing ? "true" : "false", b.missing ? "true" : "false");
    cmp("notes", a.notes, b.notes);
    auto joinTags = [](const std::set<std::string>& tags) {
        std::string s; for (auto& t : tags) { if (!s.empty()) s += ","; s += t; } return s;
    };
    cmp("tags", joinTags(a.tags), joinTags(b.tags));
    return out;
}
int RevisionStore::record(const MediaAsset& asset, std::string note, std::int64_t atUs) {
    auto& vec = revs_[asset.id];
    AssetRevision rev;
    rev.rev = int(vec.size()) + 1; rev.atUs = atUs; rev.note = std::move(note);
    rev.snapshot = asset;
    vec.push_back(std::move(rev));
    return vec.back().rev;
}
std::vector<AssetRevision> RevisionStore::history(const std::string& assetId) const {
    auto it = revs_.find(assetId);
    return it == revs_.end() ? std::vector<AssetRevision>{} : it->second;
}
std::optional<AssetRevision> RevisionStore::at(const std::string& assetId, int rev) const {
    for (auto& r : history(assetId)) if (r.rev == rev) return r;
    return std::nullopt;
}
std::vector<FieldChange> RevisionStore::diff(const std::string& assetId,
                                             int revA, int revB) const {
    auto a = at(assetId, revA), b = at(assetId, revB);
    if (!a || !b) return {};
    return diffAssets(a->snapshot, b->snapshot);
}
bool RevisionStore::rollback(ContentLibrary& lib, const std::string& assetId, int rev,
                             std::string* error) const {
    auto r = at(assetId, rev);
    if (!r) { if (error) *error = "unknown revision"; return false; }
    if (!lib.find(assetId)) { if (error) *error = "asset not in library"; return false; }
    return lib.update(r->snapshot, error);
}
void RevisionStore::prune(const std::string& assetId, std::size_t keepLast) {
    auto it = revs_.find(assetId);
    if (it == revs_.end()) return;
    auto& vec = it->second;
    if (vec.size() > keepLast)
        vec.erase(vec.begin(), vec.begin() + (vec.size() - keepLast));
}

// ---- near duplicates + contact sheet ------------------------------------------------------------------
std::vector<NearDupGroup> nearDuplicateGroups(const ContentLibrary& lib, double threshold) {
    std::vector<const MediaAsset*> assets;
    for (auto& [id, a] : lib.assets()) assets.push_back(&a);
    std::vector<int> parent(assets.size());
    std::iota(parent.begin(), parent.end(), 0);
    std::function<int(int)> find = [&](int i) {
        return parent[i] == i ? i : parent[i] = find(parent[i]);
    };
    std::map<std::pair<int, int>, double> sims;
    auto stem = [](const MediaAsset& a) {
        std::string n = lower(media2::baseNameOf(a.path.empty() ? a.name : a.path));
        auto dot = n.rfind('.');
        if (dot != std::string::npos) n = n.substr(0, dot);
        // Strip common version suffixes so intro_v2 ~ intro_final compare well.
        std::string out;
        for (char c : n) if (std::isalnum((unsigned char)c)) out += c;
        return out;
    };
    for (size_t i = 0; i < assets.size(); ++i)
        for (size_t j = i + 1; j < assets.size(); ++j) {
            const auto& a = *assets[i]; const auto& b = *assets[j];
            if (a.kind != b.kind) continue;
            if (a.checksum && a.checksum == b.checksum) continue; // exact dup: media2
            double sim = similarity01(stem(a), stem(b));
            bool durClose = std::abs(a.durationSec - b.durationSec) <=
                            std::max(1.0, 0.1 * std::max(a.durationSec, b.durationSec));
            if (sim >= threshold && durClose) {
                parent[find(int(i))] = find(int(j));
                sims[{int(i), int(j)}] = sim;
            }
        }
    std::map<int, NearDupGroup> groups;
    for (size_t i = 0; i < assets.size(); ++i) {
        auto& g = groups[find(int(i))];
        g.assetIds.push_back(assets[i]->id);
        if (g.minSimilarity == 0) g.minSimilarity = 1;
    }
    for (auto& [pair, sim] : sims) {
        auto& g = groups[find(pair.first)];
        g.minSimilarity = std::min(g.minSimilarity, sim);
    }
    std::vector<NearDupGroup> out;
    for (auto& [root, g] : groups) if (g.assetIds.size() >= 2) {
        std::sort(g.assetIds.begin(), g.assetIds.end());
        out.push_back(g);
    }
    return out;
}

ledvideo::Frame makeContactSheet(const ContentLibrary& lib,
                                 const std::vector<std::string>& assetIds,
                                 int cols, int thumbW, int thumbH, int gap,
                                 ledvideo::Pixel background) {
    if (cols < 1 || thumbW < 8 || thumbH < 8) return {};
    int rows = int((assetIds.size() + cols - 1) / cols);
    if (rows == 0) rows = 1;
    int W = cols * thumbW + (cols + 1) * gap;
    int H = rows * thumbH + (rows + 1) * gap;
    ledvideo::Frame frame(W, H, background);
    static const std::map<MediaKind, ledvideo::Pixel> kindColor = {
        {MediaKind::Video, {34, 211, 238, 255}}, {MediaKind::Image, {99, 102, 241, 255}},
        {MediaKind::Audio, {245, 158, 11, 255}}, {MediaKind::Generative, {217, 70, 239, 255}},
        {MediaKind::Text, {240, 253, 255, 255}}, {MediaKind::SolidColor, {148, 163, 184, 255}},
        {MediaKind::LiveInput, {239, 68, 68, 255}}, {MediaKind::Playlist, {34, 197, 94, 255}},
        {MediaKind::Unknown, {100, 116, 139, 255}}};
    for (size_t i = 0; i < assetIds.size(); ++i) {
        int cx = gap + int(i % cols) * (thumbW + gap);
        int cy = gap + int(i / cols) * (thumbH + gap);
        const MediaAsset* a = lib.find(assetIds[i]);
        ledvideo::Pixel fill = a ? a->thumbColor() : ledvideo::Pixel{60, 60, 60, 255};
        frame.fillRect({cx, cy, thumbW, thumbH}, fill);
        if (!a) continue;
        frame.fillRect({cx, cy, thumbW, 4}, kindColor.at(a->kind)); // kind stripe
        for (int r = 0; r < a->rating && r < 5; ++r)                 // rating pips
            frame.fillRect({cx + 4 + r * 8, cy + thumbH - 10, 5, 5},
                           {255, 214, 64, 255});
        if (a->missing) { // magenta X
            for (int k = 0; k < std::min(thumbW, thumbH); ++k) {
                frame.set(cx + k * thumbW / std::max(1, std::min(thumbW, thumbH)),
                          cy + k, {255, 0, 255, 255});
                frame.set(cx + thumbW - 1 - k * thumbW / std::max(1, std::min(thumbW, thumbH)),
                          cy + k, {255, 0, 255, 255});
            }
        }
    }
    return frame;
}

} // namespace lumen::media3

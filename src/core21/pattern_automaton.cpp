#include "lumen/core21/pattern_automaton.hpp"

#include <algorithm>
#include <bitset>
#include <cmath>
#include <initializer_list>
#include <map>
#include <queue>
#include <set>
#include <stdexcept>
#include <utility>

namespace lumen::core21 {
namespace {
namespace json = core::json;
using ByteSet = std::bitset<256>;
// Portable lowest set bit (std::bitset has no such accessor).
int firstSet(const ByteSet& s) {
    for (int b = 0; b < 256; ++b)
        if (s.test(static_cast<std::size_t>(b))) return b;
    return 256;
}

[[noreturn]] void failAt(const std::string& msg, std::size_t offset) {
    throw std::invalid_argument("pattern: " + msg + " at byte offset " +
                                std::to_string(offset));
}

bool isDigitByte(unsigned char c) { return c >= '0' && c <= '9'; }
bool isAlphaByte(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}
ByteSet digitSet() {
    ByteSet s;
    for (int c = '0'; c <= '9'; ++c) s.set(static_cast<std::size_t>(c));
    return s;
}
ByteSet wordSet() {
    ByteSet s = digitSet();
    for (int c = 'a'; c <= 'z'; ++c) s.set(static_cast<std::size_t>(c));
    for (int c = 'A'; c <= 'Z'; ++c) s.set(static_cast<std::size_t>(c));
    s.set('_');
    return s;
}
ByteSet spaceSet() {
    ByteSet s;
    for (char c : {' ', '\t', '\n', '\r', '\f', '\v'})
        s.set(static_cast<unsigned char>(c));
    return s;
}
ByteSet posixSet(const std::string& name, std::size_t offset) {
    ByteSet s;
    auto range = [&s](int lo, int hi) {
        for (int c = lo; c <= hi; ++c) s.set(static_cast<std::size_t>(c));
    };
    if (name == "alpha") { range('a', 'z'); range('A', 'Z'); }
    else if (name == "digit") range('0', '9');
    else if (name == "alnum") { range('a', 'z'); range('A', 'Z'); range('0', '9'); }
    else if (name == "upper") range('A', 'Z');
    else if (name == "lower") range('a', 'z');
    else if (name == "xdigit") { range('0', '9'); range('a', 'f'); range('A', 'F'); }
    else if (name == "space") return spaceSet();
    else if (name == "blank") { s.set(' '); s.set('\t'); }
    else if (name == "cntrl") { range(0, 31); s.set(127); }
    else if (name == "print") range(32, 126);
    else if (name == "graph") range(33, 126);
    else if (name == "punct") {
        range(33, 47); range(58, 64); range(91, 96); range(123, 126);
    } else {
        failAt("unknown POSIX class [:" + name + ":]", offset);
    }
    return s;
}

// ---------------------------------------------------------------- AST
struct Node {
    enum class Kind { Empty, Bytes, Concat, Alt, Repeat };
    Kind kind = Kind::Empty;
    ByteSet set;                 // Bytes
    std::vector<Node> kids;      // Concat/Alt; Repeat has 1 kid
    std::size_t minRepeat = 0;   // Repeat
    long long maxRepeat = -1;    // Repeat, -1 = unbounded
};

struct Parser {
    const std::string& p;
    PatternOptions opt;
    std::size_t pos = 0;

    bool atEnd() const { return pos >= p.size(); }
    unsigned char peek() const {
        return atEnd() ? 0 : static_cast<unsigned char>(p[pos]);
    }
    unsigned char peekAt(std::size_t k) const {
        return pos + k < p.size()
                   ? static_cast<unsigned char>(p[pos + k])
                   : 0;
    }
    ByteSet fold(ByteSet s) const {
        if (!opt.caseInsensitive) return s;
        for (int c = 'a'; c <= 'z'; ++c)
            if (s.test(static_cast<std::size_t>(c)))
                s.set(static_cast<std::size_t>(c - 'a' + 'A'));
        for (int c = 'A'; c <= 'Z'; ++c)
            if (s.test(static_cast<std::size_t>(c)))
                s.set(static_cast<std::size_t>(c - 'A' + 'a'));
        return s;
    }
    Node bytesNode(ByteSet s) const {
        Node n;
        n.kind = Node::Kind::Bytes;
        n.set = s;
        return n;
    }

    Node parseAlt(std::size_t depth) {
        std::vector<Node> branches;
        branches.push_back(parseConcat(depth));
        while (!atEnd() && peek() == '|') {
            ++pos;
            branches.push_back(parseConcat(depth));
        }
        if (branches.size() == 1) return std::move(branches[0]);
        Node n;
        n.kind = Node::Kind::Alt;
        n.kids = std::move(branches);
        return n;
    }
    Node parseConcat(std::size_t depth) {
        std::vector<Node> items;
        while (!atEnd() && peek() != '|' && peek() != ')')
            items.push_back(parseRepeat(depth));
        if (items.empty()) return Node{};
        if (items.size() == 1) return std::move(items[0]);
        Node n;
        n.kind = Node::Kind::Concat;
        n.kids = std::move(items);
        return n;
    }
    Node parseRepeat(std::size_t depth) {
        Node atom = parseAtom(depth);
        if (atEnd()) return atom;
        const std::size_t qpos = pos;
        std::size_t mn = 0;
        long long mx = -1;
        bool quantified = true;
        switch (peek()) {
            case '*': mn = 0; mx = -1; ++pos; break;
            case '+': mn = 1; mx = -1; ++pos; break;
            case '?': mn = 0; mx = 1; ++pos; break;
            case '{': {
                if (!scanBraceQuantifier(mn, mx)) return atom;  // literal '{'
                break;
            }
            default: quantified = false; break;
        }
        if (!quantified) return atom;
        if (!atEnd() && peek() == '?')
            failAt("lazy quantifiers are not supported (language-only "
                   "matching has no lazy semantics to honour)",
                   qpos);
        if (!atEnd() && (peek() == '*' || peek() == '+' || peek() == '?'))
            failAt("stacked quantifier", pos);
        Node n;
        n.kind = Node::Kind::Repeat;
        n.minRepeat = mn;
        n.maxRepeat = mx;
        n.kids.push_back(std::move(atom));
        return n;
    }
    // At '{'. Returns false (consuming nothing) when the text is
    // not quantifier-shaped, so '{' stays a literal; throws on
    // quantifier-shaped but invalid bounds.
    bool scanBraceQuantifier(std::size_t& mn, long long& mx) {
        std::size_t i = pos + 1;
        auto digits = [&](std::size_t& value) {
            bool any = false;
            value = 0;
            while (i < p.size() && isDigitByte(static_cast<unsigned char>(p[i]))) {
                any = true;
                value = value * 10 + static_cast<std::size_t>(p[i] - '0');
                if (value > PatternAutomaton::kMaxRepeat)
                    failAt("repeat bound over 1000 cap", pos);
                ++i;
            }
            return any;
        };
        std::size_t lo = 0;
        if (!digits(lo)) {
            if (i < p.size() && p[i] == ',')
                failAt("{,n} quantifiers are not supported; write {0,n}",
                       pos);
            return false;
        }
        if (i < p.size() && p[i] == '}') {
            mn = lo;
            mx = static_cast<long long>(lo);
            pos = i + 1;
            return true;
        }
        if (i >= p.size() || p[i] != ',') return false;
        ++i;
        if (i < p.size() && p[i] == '}') {
            mn = lo;
            mx = -1;
            pos = i + 1;
            return true;
        }
        std::size_t hi = 0;
        if (!digits(hi)) return false;
        if (i >= p.size() || p[i] != '}') return false;
        if (hi < lo) failAt("repeat upper bound below lower bound", pos);
        mn = lo;
        mx = static_cast<long long>(hi);
        pos = i + 1;
        return true;
    }

    Node parseAtom(std::size_t depth) {
        const std::size_t start = pos;
        const unsigned char c = peek();
        switch (c) {
            case '(': {
                if (depth >= PatternAutomaton::kMaxNesting)
                    failAt("group nesting over 200 cap", start);
                ++pos;
                if (!atEnd() && peek() == '?') {
                    if (peekAt(1) == ':') {
                        pos += 2;
                    } else if (peekAt(1) == '=' || peekAt(1) == '!')
                        failAt("lookahead is not supported", start);
                    else if (peekAt(1) == '<')
                        failAt("lookbehind is not supported", start);
                    else
                        failAt("unsupported group construct '(?'", start);
                }
                Node inner = parseAlt(depth + 1);
                if (atEnd() || peek() != ')')
                    failAt("unterminated group", start);
                ++pos;
                return inner;
            }
            case '[': return bytesNode(parseClass());
            case '.': {
                ++pos;
                ByteSet s;
                s.set();
                if (!opt.dotAll) s.reset('\n');
                return bytesNode(s);
            }
            case '^':
            case '$':
                failAt(std::string("anchor '") + static_cast<char>(c) +
                           "' is not supported; fullMatch/search define "
                           "the anchoring",
                       start);
            case '*':
            case '+':
            case '?':
                failAt("quantifier without a target", start);
            case '\\': {
                ++pos;
                return bytesNode(fold(parseEscape(start)));
            }
            default: {
                ++pos;
                ByteSet s;
                s.set(c);
                return bytesNode(fold(s));
            }
        }
    }

    // After the backslash. Returns the byte set (unfolded).
    ByteSet parseEscape(std::size_t start) {
        if (atEnd()) failAt("trailing backslash", start);
        const unsigned char c = peek();
        ++pos;
        ByteSet s;
        switch (c) {
            case 'd': return digitSet();
            case 'D': return ~digitSet();
            case 'w': return wordSet();
            case 'W': return ~wordSet();
            case 's': return spaceSet();
            case 'S': return ~spaceSet();
            case 'n': s.set('\n'); return s;
            case 'r': s.set('\r'); return s;
            case 't': s.set('\t'); return s;
            case 'f': s.set('\f'); return s;
            case 'v': s.set('\v'); return s;
            case '0':
                if (!atEnd() && isDigitByte(peek()))
                    failAt("octal escapes are not supported; use \\xHH",
                           start);
                s.set(0);
                return s;
            case 'x': {
                auto hex = [&](unsigned char h) -> int {
                    if (h >= '0' && h <= '9') return h - '0';
                    if (h >= 'a' && h <= 'f') return h - 'a' + 10;
                    if (h >= 'A' && h <= 'F') return h - 'A' + 10;
                    return -1;
                };
                const int hi = atEnd() ? -1 : hex(peek());
                const int lo = peekAt(1) ? hex(peekAt(1)) : -1;
                if (hi < 0 || lo < 0)
                    failAt("\\x needs exactly two hex digits", start);
                pos += 2;
                s.set(static_cast<std::size_t>(hi * 16 + lo));
                return s;
            }
            case 'b':
            case 'B':
            case 'A':
            case 'z':
            case 'G':
                failAt(std::string("anchor escape '\\") +
                           static_cast<char>(c) + "' is not supported",
                       start);
            default:
                if (c >= '1' && c <= '9')
                    failAt("backreferences are not supported (they are "
                           "not regular)",
                           start);
                if (isAlphaByte(c))
                    failAt(std::string("unknown escape '\\") +
                               static_cast<char>(c) + "'",
                           start);
                s.set(c);  // escaped punctuation is the literal byte
                return s;
        }
    }

    // At '['. Returns the (folded, possibly negated) byte set.
    ByteSet parseClass() {
        const std::size_t start = pos;
        ++pos;  // '['
        bool negated = false;
        if (!atEnd() && peek() == '^') {
            negated = true;
            ++pos;
        }
        ByteSet set;
        bool first = true;
        while (true) {
            if (atEnd()) failAt("unterminated character class", start);
            if (peek() == ']' && !first) {
                ++pos;
                break;
            }
            first = false;
            // POSIX class [:name:] / [:^name:]
            if (peek() == '[' && peekAt(1) == ':') {
                const std::size_t pstart = pos;
                pos += 2;
                bool pneg = false;
                if (!atEnd() && peek() == '^') {
                    pneg = true;
                    ++pos;
                }
                std::string name;
                while (!atEnd() && isAlphaByte(peek())) {
                    name += static_cast<char>(peek());
                    ++pos;
                }
                if (peek() != ':' || peekAt(1) != ']')
                    failAt("malformed POSIX class", pstart);
                pos += 2;
                ByteSet ps = posixSet(name, pstart);
                set |= pneg ? ~ps : ps;
                continue;
            }
            // One class item: a set (escape class) or a single byte
            // that may open a range.
            ByteSet item;
            bool single = false;
            unsigned char lo = 0;
            if (peek() == '\\') {
                const std::size_t estart = pos;
                ++pos;
                item = parseEscape(estart);
                if (item.count() == 1) {
                    single = true;
                    lo = static_cast<unsigned char>(
                        firstSet(item));
                }
            } else {
                lo = peek();
                ++pos;
                item.set(lo);
                single = true;
            }
            if (single && !atEnd() && peek() == '-' && peekAt(1) != ']' &&
                peekAt(1) != 0) {
                ++pos;  // '-'
                unsigned char hi = 0;
                if (peek() == '\\') {
                    const std::size_t estart = pos;
                    ++pos;
                    ByteSet endSet = parseEscape(estart);
                    if (endSet.count() != 1)
                        failAt("range endpoint must be a single byte",
                               estart);
                    hi = static_cast<unsigned char>(firstSet(endSet));
                } else {
                    hi = peek();
                    ++pos;
                }
                if (hi < lo) failAt("character range is reversed", start);
                for (int b = lo; b <= hi; ++b)
                    set.set(static_cast<std::size_t>(b));
            } else {
                set |= item;
            }
        }
        set = fold(set);
        return negated ? ~set : set;
    }
};

// ---------------------------------------------------------------- NFA
struct NfaState {
    std::vector<std::pair<ByteSet, int>> trans;
    std::vector<int> eps;
};
struct Builder {
    std::vector<NfaState> states;
    int newState() {
        if (states.size() >= PatternAutomaton::kMaxNfaStates)
            throw std::invalid_argument(
                "pattern: NFA state cap 20000 exceeded (repeat "
                "expansion); refusing rather than truncating");
        states.emplace_back();
        return static_cast<int>(states.size()) - 1;
    }
    struct Frag { int start, accept; };
    Frag build(const Node& n) {
        switch (n.kind) {
            case Node::Kind::Empty: {
                const int s = newState(), a = newState();
                states[s].eps.push_back(a);
                return {s, a};
            }
            case Node::Kind::Bytes: {
                const int s = newState(), a = newState();
                if (n.set.any()) states[s].trans.emplace_back(n.set, a);
                return {s, a};
            }
            case Node::Kind::Concat: {
                Frag cur = build(n.kids[0]);
                for (std::size_t i = 1; i < n.kids.size(); ++i) {
                    Frag nxt = build(n.kids[i]);
                    states[cur.accept].eps.push_back(nxt.start);
                    cur.accept = nxt.accept;
                }
                return cur;
            }
            case Node::Kind::Alt: {
                const int s = newState(), a = newState();
                for (const Node& kid : n.kids) {
                    Frag f = build(kid);
                    states[s].eps.push_back(f.start);
                    states[f.accept].eps.push_back(a);
                }
                return {s, a};
            }
            case Node::Kind::Repeat: {
                // min mandatory copies, then a star (unbounded) or
                // (max-min) optional copies. Sequential optionals
                // accept exactly the same counts as nested ones.
                std::vector<Frag> parts;
                for (std::size_t i = 0; i < n.minRepeat; ++i)
                    parts.push_back(build(n.kids[0]));
                if (n.maxRepeat < 0) {
                    parts.push_back(star(n.kids[0]));
                } else {
                    const auto extra = static_cast<std::size_t>(
                        n.maxRepeat - static_cast<long long>(n.minRepeat));
                    for (std::size_t i = 0; i < extra; ++i)
                        parts.push_back(quest(n.kids[0]));
                }
                if (parts.empty()) {  // {0} / {0,0}
                    const int s = newState(), a = newState();
                    states[s].eps.push_back(a);
                    return {s, a};
                }
                Frag cur = parts[0];
                for (std::size_t i = 1; i < parts.size(); ++i) {
                    states[cur.accept].eps.push_back(parts[i].start);
                    cur.accept = parts[i].accept;
                }
                return cur;
            }
        }
        throw std::invalid_argument("pattern: internal node kind");
    }
    Frag star(const Node& inner) {
        const int s = newState(), a = newState();
        Frag f = build(inner);
        states[s].eps.push_back(f.start);
        states[s].eps.push_back(a);
        states[f.accept].eps.push_back(f.start);
        states[f.accept].eps.push_back(a);
        return {s, a};
    }
    Frag quest(const Node& inner) {
        const int s = newState(), a = newState();
        Frag f = build(inner);
        states[s].eps.push_back(f.start);
        states[s].eps.push_back(a);
        states[f.accept].eps.push_back(a);
        return {s, a};
    }
};

std::vector<int> epsClosure(const std::vector<NfaState>& nfa,
                            const std::vector<int>& seeds) {
    std::vector<char> seen(nfa.size(), 0);
    std::vector<int> stack = seeds, out;
    for (int s : seeds) seen[static_cast<std::size_t>(s)] = 1;
    while (!stack.empty()) {
        const int s = stack.back();
        stack.pop_back();
        out.push_back(s);
        for (int t : nfa[static_cast<std::size_t>(s)].eps)
            if (!seen[static_cast<std::size_t>(t)]) {
                seen[static_cast<std::size_t>(t)] = 1;
                stack.push_back(t);
            }
    }
    std::sort(out.begin(), out.end());
    return out;
}

void strictKeys(const json::Value& v, std::initializer_list<const char*> keys,
                const char* what) {
    if (!v.isObject())
        throw std::invalid_argument(std::string(what) + ": not an object");
    std::set<std::string> seen;
    for (const auto& [k, val] : v.asObject()) {
        (void)val;
        if (!seen.insert(k).second)
            throw std::invalid_argument(std::string(what) +
                                        ": duplicate key '" + k + "'");
        bool known = false;
        for (const char* kk : keys) known |= (k == kk);
        if (!known)
            throw std::invalid_argument(std::string(what) +
                                        ": unknown key '" + k + "'");
    }
}
std::uint64_t countField(const json::Value& v, const char* key,
                         const char* what) {
    const auto* f = v.find(key);
    if (!f || !f->isNumber() || !std::isfinite(f->asNumber()))
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    const double d = f->asNumber();
    if (d < 0 || std::floor(d) != d || d > 9007199254740992.0)
        throw std::invalid_argument(std::string(what) + ": bad " + key);
    return static_cast<std::uint64_t>(d);
}
json::Value num(std::uint64_t x) { return json::Value(static_cast<double>(x)); }
}  // namespace

PatternAutomaton::PatternAutomaton(std::string pattern, PatternOptions options)
    : pattern_(std::move(pattern)), options_(options) {
    if (pattern_.size() > kMaxPatternLen)
        throw std::invalid_argument("pattern: pattern over 8192-byte cap");
    Parser parser{pattern_, options_, 0};
    Node ast = parser.parseAlt(0);
    if (!parser.atEnd()) {
        if (parser.peek() == ')')
            failAt("unmatched ')'", parser.pos);
        failAt("unexpected trailing input", parser.pos);
    }
    Builder builder;
    const Builder::Frag frag = builder.build(ast);
    nfaStates_ = builder.states.size();

    // Alphabet partition: split byte classes by every NFA
    // transition set until each class is uniform for all of them.
    std::vector<ByteSet> classes;
    {
        ByteSet all;
        all.set();
        classes.push_back(all);
        for (const NfaState& st : builder.states)
            for (const auto& [set, target] : st.trans) {
                (void)target;
                std::vector<ByteSet> next;
                for (const ByteSet& cls : classes) {
                    const ByteSet in = cls & set;
                    const ByteSet out = cls & ~set;
                    if (in.any()) next.push_back(in);
                    if (out.any()) next.push_back(out);
                }
                classes = std::move(next);
            }
        std::sort(classes.begin(), classes.end(),
                  [](const ByteSet& a, const ByteSet& b) {
                      return firstSet(a) < firstSet(b);
                  });
    }
    classCount_ = classes.size();
    for (std::size_t ci = 0; ci < classes.size(); ++ci)
        for (int b = 0; b < 256; ++b)
            if (classes[ci].test(static_cast<std::size_t>(b)))
                byteClass_[b] = static_cast<std::uint8_t>(ci);

    // Subset construction.
    std::vector<std::vector<int>> dfaTrans;  // -1 = missing
    std::vector<bool> dfaAccept;
    std::map<std::vector<int>, int> idOf;
    std::queue<int> work;
    auto intern = [&](const std::vector<int>& subset) {
        auto it = idOf.find(subset);
        if (it != idOf.end()) return it->second;
        if (dfaTrans.size() >= kMaxDfaStates)
            throw std::invalid_argument(
                "pattern: DFA state cap 20000 exceeded; refusing "
                "rather than truncating");
        const int id = static_cast<int>(dfaTrans.size());
        idOf.emplace(subset, id);
        dfaTrans.emplace_back(classes.size(), -1);
        dfaAccept.push_back(
            std::binary_search(subset.begin(), subset.end(), frag.accept));
        work.push(id);
        return id;
    };
    intern(epsClosure(builder.states, {frag.start}));
    std::vector<std::vector<int>> subsets;  // parallel to dfaTrans
    subsets.emplace_back(epsClosure(builder.states, {frag.start}));
    while (!work.empty()) {
        const int id = work.front();
        work.pop();
        const std::vector<int> subset = subsets[static_cast<std::size_t>(id)];
        for (std::size_t ci = 0; ci < classes.size(); ++ci) {
            const auto rep = static_cast<unsigned char>(
                firstSet(classes[ci]));
            std::vector<int> moved;
            for (int s : subset)
                for (const auto& [set, target] :
                     builder.states[static_cast<std::size_t>(s)].trans)
                    if (set.test(rep)) moved.push_back(target);
            if (moved.empty()) continue;
            std::vector<int> closure =
                epsClosure(builder.states, moved);
            const std::size_t before = dfaTrans.size();
            const int target = intern(closure);
            if (dfaTrans.size() > before) subsets.push_back(closure);
            dfaTrans[static_cast<std::size_t>(id)][ci] = target;
        }
    }
    dfaStates_ = dfaTrans.size();

    // Complete with a dead sink, then minimise (Moore refinement).
    bool needsSink = false;
    for (const auto& row : dfaTrans)
        for (int t : row) needsSink |= (t < 0);
    if (needsSink) {
        const int sink = static_cast<int>(dfaTrans.size());
        for (auto& row : dfaTrans)
            for (int& t : row)
                if (t < 0) t = sink;
        dfaTrans.emplace_back(classes.size(), sink);
        dfaAccept.push_back(false);
    }
    const std::size_t nStates = dfaTrans.size();
    std::vector<int> block(nStates);
    for (std::size_t i = 0; i < nStates; ++i) block[i] = dfaAccept[i] ? 1 : 0;
    // Collapse to actually-used initial blocks.
    {
        std::map<int, int> remap;
        for (int& b : block) {
            auto [it, inserted] =
                remap.emplace(b, static_cast<int>(remap.size()));
            (void)inserted;
            b = it->second;
        }
    }
    while (true) {
        std::map<std::vector<int>, int> sigIds;
        std::vector<int> next(nStates);
        for (std::size_t i = 0; i < nStates; ++i) {
            std::vector<int> sig;
            sig.reserve(classes.size() + 1);
            sig.push_back(block[i]);
            for (std::size_t ci = 0; ci < classes.size(); ++ci)
                sig.push_back(block[static_cast<std::size_t>(
                    dfaTrans[i][ci])]);
            auto [it, inserted] =
                sigIds.emplace(sig, static_cast<int>(sigIds.size()));
            (void)inserted;
            next[i] = it->second;
        }
        const std::size_t oldCount =
            static_cast<std::size_t>(*std::max_element(block.begin(),
                                                       block.end())) + 1;
        block = std::move(next);
        if (sigIds.size() == oldCount) break;
    }
    const std::size_t blockCount =
        static_cast<std::size_t>(*std::max_element(block.begin(),
                                                   block.end())) + 1;
    // Renumber blocks BFS from the start block, classes in order,
    // so state 0 is the start and numbering is deterministic.
    std::vector<int> rep(blockCount, -1);
    for (std::size_t i = 0; i < nStates; ++i)
        if (rep[static_cast<std::size_t>(block[i])] < 0)
            rep[static_cast<std::size_t>(block[i])] = static_cast<int>(i);
    std::vector<int> newId(blockCount, -1);
    std::queue<int> bfs;
    newId[static_cast<std::size_t>(block[0])] = 0;
    bfs.push(block[0]);
    int assigned = 1;
    while (!bfs.empty()) {
        const int b = bfs.front();
        bfs.pop();
        const int r = rep[static_cast<std::size_t>(b)];
        for (std::size_t ci = 0; ci < classes.size(); ++ci) {
            const int tb =
                block[static_cast<std::size_t>(dfaTrans[r][ci])];
            if (newId[static_cast<std::size_t>(tb)] < 0) {
                newId[static_cast<std::size_t>(tb)] = assigned++;
                bfs.push(tb);
            }
        }
    }
    for (std::size_t b = 0; b < blockCount; ++b)
        if (newId[b] < 0) newId[b] = assigned++;  // unreachable: none expected
    trans_.assign(blockCount,
                  std::vector<std::uint32_t>(classes.size(), 0));
    accept_.assign(blockCount, false);
    for (std::size_t b = 0; b < blockCount; ++b) {
        const int r = rep[b];
        const std::size_t nid = static_cast<std::size_t>(newId[b]);
        accept_[nid] = dfaAccept[static_cast<std::size_t>(r)];
        for (std::size_t ci = 0; ci < classes.size(); ++ci)
            trans_[nid][ci] = static_cast<std::uint32_t>(
                newId[static_cast<std::size_t>(
                    block[static_cast<std::size_t>(dfaTrans[r][ci])])]);
    }
}

[[noreturn]] void PatternAutomaton::reject(const std::string& msg) const {
    ++stats_.rejected;
    throw std::invalid_argument("pattern: " + msg);
}

bool PatternAutomaton::fullMatch(const std::string& input) const {
    if (input.size() > kMaxInputLen) reject("input over 10M-byte cap");
    ++stats_.queries;
    std::uint32_t state = 0;
    for (unsigned char c : input)
        state = trans_[state][byteClass_[c]];
    return accept_[state];
}

namespace {
// Leftmost-longest search at or after `from`. Sink states (non-
// accepting, all self-loops) end a scan early.
std::optional<PatternMatch> searchFrom(
    const std::vector<std::vector<std::uint32_t>>& trans,
    const std::vector<bool>& accept, const std::uint8_t* byteClass,
    const std::string& input, std::size_t from) {
    std::vector<char> isSink(trans.size(), 0);
    for (std::size_t s = 0; s < trans.size(); ++s) {
        if (accept[s]) continue;
        bool self = true;
        for (std::uint32_t t : trans[s]) self &= (t == s);
        isSink[s] = self ? 1 : 0;
    }
    for (std::size_t start = from; start <= input.size(); ++start) {
        std::uint32_t state = 0;
        long long lastAccept = accept[0] ? static_cast<long long>(start) : -1;
        for (std::size_t i = start; i < input.size(); ++i) {
            state = trans[state][byteClass[static_cast<unsigned char>(
                input[i])]];
            if (accept[state]) lastAccept = static_cast<long long>(i + 1);
            if (isSink[state]) break;
        }
        if (lastAccept >= 0)
            return PatternMatch{start, static_cast<std::size_t>(lastAccept)};
    }
    return std::nullopt;
}
}  // namespace

std::optional<PatternMatch> PatternAutomaton::search(
    const std::string& input) const {
    if (input.size() > kMaxSearchLen)
        reject("search input over 200k-byte cap (leftmost-longest "
               "rescans per offset)");
    ++stats_.queries;
    return searchFrom(trans_, accept_, byteClass_, input, 0);
}

std::vector<PatternMatch> PatternAutomaton::findAll(
    const std::string& input) const {
    if (input.size() > kMaxSearchLen)
        reject("search input over 200k-byte cap (leftmost-longest "
               "rescans per offset)");
    ++stats_.queries;
    std::vector<PatternMatch> out;
    std::size_t pos = 0;
    while (pos <= input.size()) {
        auto m = searchFrom(trans_, accept_, byteClass_, input, pos);
        if (!m) break;
        out.push_back(*m);
        // Empty match: advance one byte so findAll terminates.
        pos = m->end > m->begin ? m->end : m->end + 1;
    }
    return out;
}

bool PatternAutomaton::equivalentTo(const PatternAutomaton& other) const {
    ++stats_.queries;
    std::set<std::pair<std::uint32_t, std::uint32_t>> seen;
    std::queue<std::pair<std::uint32_t, std::uint32_t>> work;
    seen.emplace(0, 0);
    work.emplace(0, 0);
    while (!work.empty()) {
        const auto [a, b] = work.front();
        work.pop();
        if (accept_[a] != other.accept_[b]) return false;
        for (int byte = 0; byte < 256; ++byte) {
            const std::uint32_t na = trans_[a][byteClass_[byte]];
            const std::uint32_t nb =
                other.trans_[b][other.byteClass_[byte]];
            if (seen.emplace(na, nb).second) work.emplace(na, nb);
        }
    }
    return true;
}

std::optional<std::string> PatternAutomaton::shortestAccepted() const {
    ++stats_.queries;
    if (accept_[0]) return std::string{};
    // BFS expanding bytes in ascending order: the first accepting
    // string generated is shortest, then bytewise-lexicographically
    // smallest among shortest.
    std::vector<int> parent(trans_.size(), -2);
    std::vector<unsigned char> via(trans_.size(), 0);
    parent[0] = -1;
    std::queue<std::uint32_t> work;
    work.push(0);
    while (!work.empty()) {
        const std::uint32_t state = work.front();
        work.pop();
        for (int byte = 0; byte < 256; ++byte) {
            const std::uint32_t next = trans_[state][byteClass_[byte]];
            if (parent[next] != -2) continue;
            parent[next] = static_cast<int>(state);
            via[next] = static_cast<unsigned char>(byte);
            if (accept_[next]) {
                std::string out;
                for (std::uint32_t s = next; parent[s] >= 0;
                     s = static_cast<std::uint32_t>(parent[s]))
                    out.push_back(static_cast<char>(via[s]));
                std::reverse(out.begin(), out.end());
                return out;
            }
            work.push(next);
        }
    }
    return std::nullopt;  // empty language
}

std::string PatternAutomaton::explain() const {
    return "Regular pattern compiled Thompson NFA -> subset DFA -> "
           "minimised DFA; matching is linear with no backtracking, "
           "so adversarial patterns cannot blow up. Bytes, not "
           "Unicode (UTF-8 matched bytewise; case-insensitivity is "
           "ASCII only). Groups do not capture; anchors, "
           "backreferences, lookaround and lazy quantifiers are "
           "refused by name. search() is leftmost-longest. "
           "Planning/search only — no physical output (demo).";
}

core::json::Value PatternAutomaton::toJson() const {
    json::Value::Object opt;
    opt.emplace_back("caseInsensitive", json::Value(options_.caseInsensitive));
    opt.emplace_back("dotAll", json::Value(options_.dotAll));
    json::Value::Object st;
    st.emplace_back("queries", num(stats_.queries));
    st.emplace_back("rejected", num(stats_.rejected));
    json::Value::Object root;
    root.emplace_back("format", json::Value("lumen-core21-pattern/1"));
    root.emplace_back("pattern", json::Value(pattern_));
    root.emplace_back("options", json::Value(std::move(opt)));
    root.emplace_back("nfaStates", num(nfaStates_));
    root.emplace_back("dfaStates", num(dfaStates_));
    root.emplace_back("minimizedStates", num(trans_.size()));
    root.emplace_back("stats", json::Value(std::move(st)));
    return json::Value(std::move(root));
}

PatternAutomaton PatternAutomaton::fromJson(const core::json::Value& v) {
    strictKeys(v,
               {"format", "pattern", "options", "nfaStates", "dfaStates",
                "minimizedStates", "stats"},
               "pattern");
    const auto* fmt = v.find("format");
    if (!fmt || !fmt->isString() || fmt->asString() != "lumen-core21-pattern/1")
        throw std::invalid_argument("pattern: bad format");
    const auto* pat = v.find("pattern");
    if (!pat || !pat->isString())
        throw std::invalid_argument("pattern: bad pattern");
    const auto* opt = v.find("options");
    if (!opt) throw std::invalid_argument("pattern: missing options");
    strictKeys(*opt, {"caseInsensitive", "dotAll"}, "pattern.options");
    const auto* ci = opt->find("caseInsensitive");
    const auto* da = opt->find("dotAll");
    if (!ci || !ci->isBool() || !da || !da->isBool())
        throw std::invalid_argument("pattern: bad options");
    PatternAutomaton a(pat->asString(),
                       PatternOptions{ci->asBool(), da->asBool()});
    if (countField(v, "nfaStates", "pattern") != a.nfaStates_ ||
        countField(v, "dfaStates", "pattern") != a.dfaStates_ ||
        countField(v, "minimizedStates", "pattern") != a.trans_.size())
        throw std::invalid_argument(
            "pattern: state counts do not reproduce on recompile");
    const auto* st = v.find("stats");
    if (!st) throw std::invalid_argument("pattern: missing stats");
    strictKeys(*st, {"queries", "rejected"}, "pattern.stats");
    a.stats_.queries = countField(*st, "queries", "pattern.stats");
    a.stats_.rejected = countField(*st, "rejected", "pattern.stats");
    return a;
}

}  // namespace lumen::core21

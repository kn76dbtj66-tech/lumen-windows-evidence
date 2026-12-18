// cmd3 common: language tags, text folding, fuzzy matching, small helpers.
#include "internal.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace lumen::cmd3 {

Lang parseLang(const std::string& tag) {
    std::string t = detail::lowerAscii(detail::trim(tag));
    if (t.rfind("it", 0) == 0 || t == "italiano" || t == "italian") return Lang::It;
    return Lang::En;
}
std::string langTag(Lang l) { return l == Lang::It ? "it" : "en"; }

// Fold one UTF-8 code point to an ASCII base letter where a common Latin
// diacritic is involved; returns 0 for "drop", else the folded char(s) via out.
static void foldCp(unsigned cp, std::string& out) {
    if (cp < 128) { out += char(std::tolower((unsigned char)cp)); return; }
    // Latin-1 supplement letters.
    struct Map { unsigned lo, hi; char base; };
    static const Map maps[] = {
        {0xC0,0xC5,'a'},{0xE0,0xE5,'a'},{0xC8,0xCB,'e'},{0xE8,0xEB,'e'},
        {0xCC,0xCF,'i'},{0xEC,0xEF,'i'},{0xD2,0xD6,'o'},{0xF2,0xF6,'o'},
        {0xD9,0xDC,'u'},{0xF9,0xFC,'u'},{0xC7,0xC7,'c'},{0xE7,0xE7,'c'},
        {0xD1,0xD1,'n'},{0xF1,0xF1,'n'},{0xDD,0xDD,'y'},{0xFD,0xFD,'y'},
        {0xFF,0xFF,'y'},{0xD8,0xD8,'o'},{0xF8,0xF8,'o'}};
    for (auto& m : maps) if (cp >= m.lo && cp <= m.hi) { out += m.base; return; }
    if (cp == 0xC6 || cp == 0xE6) { out += "ae"; return; }
    if (cp == 0xDF) { out += "ss"; return; }
    // Unknown non-ASCII: keep bytes so distinct strings stay distinct.
    if (cp < 0x800) {
        out += char(0xC0 | (cp >> 6)); out += char(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += char(0xE0 | (cp >> 12)); out += char(0x80 | ((cp >> 6) & 0x3F));
        out += char(0x80 | (cp & 0x3F));
    } else {
        out += char(0xF0 | (cp >> 18)); out += char(0x80 | ((cp >> 12) & 0x3F));
        out += char(0x80 | ((cp >> 6) & 0x3F)); out += char(0x80 | (cp & 0x3F));
    }
}

std::string fold(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = (unsigned char)s[i];
        unsigned cp; std::size_t len;
        if (c < 0x80) { cp = c; len = 1; }
        else if ((c & 0xE0) == 0xC0 && i + 1 < s.size()) {
            cp = ((c & 0x1F) << 6) | ((unsigned char)s[i + 1] & 0x3F); len = 2;
        } else if ((c & 0xF0) == 0xE0 && i + 2 < s.size()) {
            cp = ((c & 0x0F) << 12) | (((unsigned char)s[i + 1] & 0x3F) << 6) |
                 ((unsigned char)s[i + 2] & 0x3F); len = 3;
        } else if ((c & 0xF8) == 0xF0 && i + 3 < s.size()) {
            cp = ((c & 0x07) << 18) | (((unsigned char)s[i + 1] & 0x3F) << 12) |
                 (((unsigned char)s[i + 2] & 0x3F) << 6) |
                 ((unsigned char)s[i + 3] & 0x3F); len = 4;
        } else { cp = c; len = 1; }
        foldCp(cp, out);
        i += len;
    }
    return out;
}

int fuzzyScore(const std::string& query, const std::string& candidate) {
    std::string q = fold(query), c = fold(candidate);
    if (q.empty()) return 50;
    if (c == q) return 200;
    if (c.rfind(q, 0) == 0) return 150 - int(std::min<std::size_t>(c.size() - q.size(), 40));
    // Word-prefix (after space/_/-/::) beats plain subsequence.
    for (std::size_t k = 1; k + q.size() <= c.size(); ++k)
        if ((c[k - 1] == ' ' || c[k - 1] == '_' || c[k - 1] == '-' || c[k - 1] == ':') &&
            c.compare(k, q.size(), q) == 0)
            return 110 - int(std::min<std::size_t>(k, 30));
    std::size_t qi = 0; int score = 60; std::size_t lastHit = 0;
    for (std::size_t k = 0; k < c.size() && qi < q.size(); ++k) {
        if (c[k] == q[qi]) {
            if (qi > 0 && k == lastHit + 1) score += 4;          // consecutive
            if (k == 0 || c[k - 1] == ' ' || c[k - 1] == '_') score += 5;
            lastHit = k; ++qi;
        }
    }
    if (qi != q.size()) return -1;
    return score - int(std::min<std::size_t>(c.size() / 4, 20));
}

int editDistance(const std::string& aIn, const std::string& bIn) {
    std::string a = fold(aIn), b = fold(bIn);
    std::vector<int> prev(b.size() + 1), cur(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j) prev[j] = int(j);
    for (std::size_t i = 1; i <= a.size(); ++i) {
        cur[0] = int(i);
        for (std::size_t j = 1; j <= b.size(); ++j)
            cur[j] = std::min({prev[j] + 1, cur[j - 1] + 1,
                               prev[j - 1] + (a[i - 1] == b[j - 1] ? 0 : 1)});
        std::swap(prev, cur);
    }
    return prev[b.size()];
}

namespace detail {
std::string trim(const std::string& s) {
    std::size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    return s.substr(a, s.find_last_not_of(" \t\r\n") - a + 1);
}
std::string lowerAscii(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
bool startsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}
bool isIdentStart(char c) { return std::isalpha((unsigned char)c) || c == '_'; }
bool isIdentChar(char c) {
    return std::isalnum((unsigned char)c) || c == '_' || c == '-';
}
bool isValidIdent(const std::string& s) {
    if (s.empty() || !isIdentStart(s[0])) return false;
    for (char c : s) if (!isIdentChar(c)) return false;
    return true;
}
bool parseNumber(const std::string& s, double& out) {
    std::string t = trim(s);
    if (t.empty()) return false;
    try {
        std::size_t used = 0;
        out = std::stod(t, &used);
        return used == t.size() && std::isfinite(out);
    } catch (...) { return false; }
}
std::string formatNumber(double v) {
    if (v == std::floor(v) && std::abs(v) < 1e15)
        return std::to_string((long long)v);
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.6f", v);
    std::string s = buf;
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}
std::string quote(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if (c == '\n') out += "\\n";
        else if (c == '\t') out += "\\t";
        else out += c;
    }
    return out + "\"";
}
bool unquote(const std::string& s, std::string& out) {
    std::string t = trim(s);
    if (t.size() < 2 || t.front() != '"' || t.back() != '"') return false;
    out.clear();
    for (std::size_t i = 1; i + 1 < t.size(); ++i) {
        if (t[i] == '\\' && i + 2 < t.size()) {
            char n = t[++i];
            out += n == 'n' ? '\n' : n == 't' ? '\t' : n;
        } else out += t[i];
    }
    return true;
}
std::vector<std::string> splitWords(const std::string& s) {
    std::vector<std::string> out;
    std::size_t i = 0;
    while (i < s.size()) {
        while (i < s.size() && std::isspace((unsigned char)s[i])) ++i;
        if (i >= s.size()) break;
        std::size_t start = i; bool inQ = false;
        while (i < s.size() && (inQ || !std::isspace((unsigned char)s[i]))) {
            if (s[i] == '\\' && inQ && i + 1 < s.size()) ++i;
            else if (s[i] == '"') inQ = !inQ;
            ++i;
        }
        out.push_back(s.substr(start, i - start));
    }
    return out;
}
std::vector<std::string> splitChar(const std::string& s, char sep) {
    std::vector<std::string> out; std::string cur;
    for (char c : s) {
        if (c == sep) { out.push_back(cur); cur.clear(); }
        else cur += c;
    }
    out.push_back(cur);
    return out;
}
std::string join(const std::vector<std::string>& parts, const std::string& sep) {
    std::string out;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (i) out += sep;
        out += parts[i];
    }
    return out;
}
std::pair<int, int> lineCol(const std::string& src, std::size_t pos) {
    int line = 1; std::size_t lineStart = 0;
    for (std::size_t k = 0; k < std::min(pos, src.size()); ++k)
        if (src[k] == '\n') { ++line; lineStart = k + 1; }
    int col = 1;
    for (std::size_t k = lineStart; k < std::min(pos, src.size()); ++k)
        if (((unsigned char)src[k] & 0xC0) != 0x80) ++col;  // count code points
    return {line, col};
}
}  // namespace detail
}  // namespace lumen::cmd3

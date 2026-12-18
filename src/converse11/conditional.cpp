// converse11: utils + conditionals / counterfactuals / causal /
// concessive clause analysis. A hypothetical clause is never an
// asserted fact; this file only describes logical form.
#include "lumen/converse11/converse11.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>

namespace lumen::converse11 {

// ---------------------------------------------------------------- utils
std::uint64_t fnv1a64(const std::string& s) {
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ull; }
    return h;
}

std::string foldText(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char d = static_cast<unsigned char>(s[i + 1]);
            char base = 0;
            if ((d >= 0xA0 && d <= 0xA5) || (d >= 0x80 && d <= 0x85)) base = 'a';
            else if (d == 0xA7 || d == 0x87) base = 'c';
            else if ((d >= 0xA8 && d <= 0xAB) || (d >= 0x88 && d <= 0x8B)) base = 'e';
            else if ((d >= 0xAC && d <= 0xAF) || (d >= 0x8C && d <= 0x8F)) base = 'i';
            else if (d == 0xB1 || d == 0x91) base = 'n';
            else if ((d >= 0xB2 && d <= 0xB6) || (d >= 0x92 && d <= 0x96)) base = 'o';
            else if ((d >= 0xB9 && d <= 0xBC) || (d >= 0x99 && d <= 0x9C)) base = 'u';
            else if (d == 0xBD || d == 0xBF || d == 0x9D) base = 'y';
            if (base) { out += base; i += 2; continue; }
        }
        if (c == 0xE2 && i + 2 < s.size() &&
            static_cast<unsigned char>(s[i + 1]) == 0x80 &&
            (static_cast<unsigned char>(s[i + 2]) == 0x99 ||
             static_cast<unsigned char>(s[i + 2]) == 0x98)) {
            out += '\'';
            i += 3;
            continue;
        }
        out += static_cast<char>(std::tolower(c));
        ++i;
    }
    return out;
}

std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::vector<std::string> splitWords(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            if (!cur.empty()) { out.push_back(cur); cur.clear(); }
        } else cur += c;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

std::string escapeField(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '\t': out += "\\t"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case ',': out += "\\,"; break;
            default: out += c;
        }
    }
    return out;
}

std::optional<std::string> unescapeField(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\') { out += s[i]; continue; }
        if (++i >= s.size()) return std::nullopt;
        switch (s[i]) {
            case '\\': out += '\\'; break;
            case 't': out += '\t'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case ',': out += ','; break;
            default: return std::nullopt;
        }
    }
    return out;
}

double clamp01(double v) {
    if (!(v >= 0.0)) return 0.0;
    return v > 1.0 ? 1.0 : v;
}

bool containsPhrase(const std::string& hay, const std::string& needle) {
    if (needle.empty() || needle.size() > hay.size()) return false;
    auto boundary = [](char c) {
        return !std::isalnum(static_cast<unsigned char>(c)) && c != '\'';
    };
    for (std::size_t pos = hay.find(needle); pos != std::string::npos;
         pos = hay.find(needle, pos + 1)) {
        bool left = pos == 0 || boundary(hay[pos - 1]);
        std::size_t end = pos + needle.size();
        bool right = end == hay.size() || boundary(hay[end]);
        if (left && right) return true;
    }
    return false;
}

std::string withChecksum(const std::string& body) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "checksum\t%016llx\n",
                  static_cast<unsigned long long>(fnv1a64(body)));
    return body + buf;
}

std::optional<std::string> stripChecksum(const std::string& data) {
    const std::string tag = "checksum\t";
    std::size_t pos = data.rfind(tag);
    if (pos == std::string::npos) return std::nullopt;
    if (pos > 0 && data[pos - 1] != '\n') return std::nullopt;
    std::string body = data.substr(0, pos);
    std::string line = trim(data.substr(pos));
    char buf[32];
    std::snprintf(buf, sizeof buf, "checksum\t%016llx",
                  static_cast<unsigned long long>(fnv1a64(body)));
    if (line != buf) return std::nullopt;
    return body;
}

std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> out;
    std::size_t start = 0;
    for (;;) {
        std::size_t pos = line.find('\t', start);
        if (pos == std::string::npos) { out.push_back(line.substr(start)); break; }
        out.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    return out;
}

std::optional<long long> parseWordNumber(const std::string& tokIn) {
    std::string tok = trim(tokIn);
    while (!tok.empty() && std::ispunct(static_cast<unsigned char>(tok.back())) &&
           tok.back() != '\'')
        tok.pop_back();
    while (!tok.empty() && std::ispunct(static_cast<unsigned char>(tok.front())))
        tok.erase(tok.begin());
    if (tok.empty()) return std::nullopt;
    bool digits = true;
    for (char c : tok) if (!std::isdigit(static_cast<unsigned char>(c))) digits = false;
    if (digits) {
        long long v = 0;
        for (char c : tok) { v = v * 10 + (c - '0'); if (v > 1000000000LL) break; }
        return v;
    }
    static const std::map<std::string, long long> kWords = {
        {"zero",0},{"uno",1},{"una",1},{"un",1},{"due",2},{"tre",3},
        {"quattro",4},{"cinque",5},{"sei",6},{"sette",7},{"otto",8},
        {"nove",9},{"dieci",10},{"undici",11},{"dodici",12},{"tredici",13},
        {"quattordici",14},{"quindici",15},{"sedici",16},{"diciassette",17},
        {"diciotto",18},{"diciannove",19},{"venti",20},{"trenta",30},
        {"quaranta",40},{"cinquanta",50},{"sessanta",60},{"settanta",70},
        {"ottanta",80},{"novanta",90},{"cento",100},{"mille",1000},
        {"one",1},{"two",2},{"three",3},{"four",4},{"five",5},{"six",6},
        {"seven",7},{"eight",8},{"nine",9},{"ten",10},{"eleven",11},
        {"twelve",12},{"thirteen",13},{"fourteen",14},{"fifteen",15},
        {"sixteen",16},{"seventeen",17},{"eighteen",18},{"nineteen",19},
        {"twenty",20},{"thirty",30},{"forty",40},{"fifty",50},{"sixty",60},
        {"seventy",70},{"eighty",80},{"ninety",90},{"hundred",100},
        {"thousand",1000},{"a",1},{"an",1},{"mezzo",0},{"half",0},
    };
    auto it = kWords.find(tok);
    if (it == kWords.end()) return std::nullopt;
    return it->second;
}

// ---------------------------------------------------------- conditionals
namespace {

// Strip clause punctuation / leading conjunctions left over from a split.
std::string cleanClause(std::string s) {
    s = trim(s);
    while (!s.empty() && (s.back() == '.' || s.back() == '!' ||
                          s.back() == '?' || s.back() == ';' ||
                          s.back() == ','))
        s.pop_back();
    s = trim(s);
    for (const char* lead : {"allora ", "then ", "e ", "and ", "quindi ",
                             "so "}) {
        if (s.rfind(lead, 0) == 0) { s = trim(s.substr(std::string(lead).size())); break; }
    }
    return s;
}

bool clauseNegated(const std::string& foldedClause) {
    for (const char* m : {"non", "not", "never", "mai", "no", "niente",
                          "nessuno", "nessuna", "without", "senza"})
        if (containsPhrase(foldedClause, m)) return true;
    return foldedClause.find("n't") != std::string::npos;
}

// Find phrase with word boundaries; returns npos when absent.
std::size_t findPhrase(const std::string& hay, const std::string& needle) {
    if (needle.empty() || needle.size() > hay.size()) return std::string::npos;
    auto boundary = [](char c) {
        return !std::isalnum(static_cast<unsigned char>(c)) && c != '\'';
    };
    for (std::size_t pos = hay.find(needle); pos != std::string::npos;
         pos = hay.find(needle, pos + 1)) {
        bool left = pos == 0 || boundary(hay[pos - 1]);
        std::size_t end = pos + needle.size();
        bool right = end == hay.size() || boundary(hay[end]);
        if (left && right) return pos;
    }
    return std::string::npos;
}

bool anyPhrase(const std::string& f, std::initializer_list<const char*> ps) {
    for (const char* p : ps) if (containsPhrase(f, p)) return true;
    return false;
}

struct Marker { const char* phrase; CondKind kind; double confidence; };
// Longest / most specific first: "anche se" and "come se" must win
// over the bare "se" inside them, causal/concessive over open.
const Marker kMarkers[] = {
    {"anche se", CondKind::Concessive, 0.92},
    {"even if", CondKind::Concessive, 0.92},
    {"nonostante", CondKind::Concessive, 0.88},
    {"although", CondKind::Concessive, 0.9},
    {"even though", CondKind::Concessive, 0.9},
    {"come se", CondKind::Simile, 0.9},
    {"as if", CondKind::Simile, 0.9},
    {"as though", CondKind::Simile, 0.88},
    {"ogni volta che", CondKind::Habitual, 0.9},
    {"every time", CondKind::Habitual, 0.88},
    {"whenever", CondKind::Habitual, 0.85},
    {"dato che", CondKind::Causal, 0.9},
    {"visto che", CondKind::Causal, 0.88},
    {"siccome", CondKind::Causal, 0.9},
    {"perche", CondKind::Causal, 0.85},
    {"because", CondKind::Causal, 0.9},
    {"since", CondKind::Causal, 0.7},
    {"se", CondKind::Open, 0.85},
    {"if", CondKind::Open, 0.85},
    {"qualora", CondKind::Open, 0.85},
    {"nel caso in cui", CondKind::Open, 0.88},
    {"in case", CondKind::Open, 0.8},
    {"a patto che", CondKind::Open, 0.88},
    {"purche", CondKind::Open, 0.85},
    {"provided that", CondKind::Open, 0.85},
    {"unless", CondKind::Open, 0.88},
    {"a meno che", CondKind::Open, 0.88},
};

bool counterfactualMood(const std::string& f) {
    // IT imperfect/pluperfect subjunctive + conditional, EN were/would.
    return anyPhrase(f, {"avessi", "avesse", "avessimo", "avessero",
                         "fossi", "fosse", "fossimo", "fossero", "avrei",
                         "avrebbe", "avremmo", "sarei", "sarebbe",
                         "saremmo", "sarebbero", "potessi", "potesse",
                         "sapessi", "sapesse", "would have", "had i",
                         "had we", "if i were", "if it were", "if we were",
                         "if he were", "if she were", "were i"});
}

}  // namespace

ConditionalReport analyzeConditional(const std::string& text) {
    ConditionalReport r;
    std::string f = foldText(trim(text));
    if (f.empty()) return r;

    // Nesting: count conditional markers (se/if/qualora/unless...).
    for (const char* m : {"se", "if", "qualora", "unless", "whenever"}) {
        std::size_t pos = 0;
        while (true) {
            std::size_t p = findPhrase(f.substr(pos), m);
            if (p == std::string::npos) break;
            ++r.nestingLevel;
            pos += p + std::string(m).size();
        }
    }

    const Marker* hit = nullptr;
    std::size_t hitPos = std::string::npos;
    for (const auto& m : kMarkers) {
        std::size_t p = findPhrase(f, m.phrase);
        if (p != std::string::npos) { hit = &m; hitPos = p; break; }
    }
    if (!hit) { r.nestingLevel = 0; return r; }
    // Embedded question ("chiedi se e' pronto", "non so se viene")
    // and why-questions ("perche' e' blu?") are not conditionals.
    {
        std::string beforeHit = f.substr(0, hitPos);
        bool embedded = anyPhrase(beforeHit, {"chiedi", "chiede", "chiedere",
            "domanda", "domandare", "ask", "asks", "wonder", "non so",
            "dimmi", "sai", "sapere"});
        bool whyQuestion = std::string(hit->phrase) == "perche" &&
            hitPos <= 2 && !f.empty() && f.back() == '?';
        if ((embedded && std::string(hit->phrase) == "se") || whyQuestion) {
            r.nestingLevel = 0;
            return r;
        }
    }

    r.kind = hit->kind;
    r.confidence = hit->confidence;
    std::size_t after = hitPos + std::string(hit->phrase).size();
    std::string before = cleanClause(f.substr(0, hitPos));
    std::string rest = trim(f.substr(after));

    if (hitPos <= 2 || before.empty()) {
        // Marker first: antecedent runs to the first comma (or to an
        // "allora/then"), consequent is the remainder.
        std::size_t comma = rest.find(',');
        std::size_t allora = findPhrase(rest, "allora");
        if (allora == std::string::npos) allora = findPhrase(rest, "then");
        std::size_t split = std::string::npos;
        if (comma != std::string::npos) split = comma;
        if (allora != std::string::npos &&
            (split == std::string::npos || allora < split))
            split = allora;
        if (split == std::string::npos) {
            r.antecedent = cleanClause(rest);
            r.consequent.clear();
        } else {
            r.antecedent = cleanClause(rest.substr(0, split));
            std::string tail = rest.substr(split);
            if (!tail.empty() && tail[0] == ',') tail = tail.substr(1);
            r.consequent = cleanClause(tail);
        }
    } else {
        // Main clause first: "chiudiamo se piove" / "buio perche' ...".
        r.consequent = before;
        r.antecedent = cleanClause(rest);
        // A trailing comma clause after the antecedent belongs to
        // neither side cleanly; keep antecedent to first comma when
        // a further main clause follows it.
        std::size_t comma = r.antecedent.find(',');
        if (comma != std::string::npos && r.kind == CondKind::Open)
            r.antecedent = cleanClause(r.antecedent.substr(0, comma));
    }

    if (r.kind == CondKind::Open && counterfactualMood(f)) {
        r.kind = CondKind::Counterfactual;
        r.confidence = std::max(r.confidence, 0.9);
    }
    if (r.kind == CondKind::Habitual &&
        !anyPhrase(f, {"sempre", "always", "ogni volta", "every time",
                       "whenever", "di solito", "usually"}))
        r.confidence *= 0.8;

    r.antecedentNegated = clauseNegated(r.antecedent);
    r.consequentNegated = clauseNegated(r.consequent);
    // "a meno che / unless" already negates its antecedent reading.
    if (std::string(hit->phrase) == "unless" ||
        std::string(hit->phrase) == "a meno che")
        r.antecedentNegated = !r.antecedentNegated;

    r.hypotheticalOnly = r.kind == CondKind::Open ||
                         r.kind == CondKind::Counterfactual ||
                         r.kind == CondKind::Simile ||
                         r.kind == CondKind::Concessive;
    r.needsClarification = r.antecedent.empty() || r.consequent.empty();
    if (r.nestingLevel == 0) r.nestingLevel = 1;
    return r;
}

}  // namespace lumen::converse11

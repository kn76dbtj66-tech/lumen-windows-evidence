// converse18: utils + evaluative morphology
// ("un pochino" / "fortissimo" / "luciaccia" / "faretto").
#include "lumen/converse18/converse18.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <utility>

namespace lumen::converse18 {

std::uint64_t fnv1a64(const std::string& s) {
    std::uint64_t h = 1469598103934665603ULL;
    for (unsigned char c : s) { h ^= c; h *= 1099511628211ULL; }
    return h;
}

std::string foldText(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {  // Latin-1 supplement accents
            unsigned char d = static_cast<unsigned char>(s[i + 1]);
            char base = 0;
            if ((d >= 0x80 && d <= 0x85) || (d >= 0xA0 && d <= 0xA5)) base = 'a';
            else if (d == 0x87 || d == 0xA7) base = 'c';
            else if ((d >= 0x88 && d <= 0x8B) || (d >= 0xA8 && d <= 0xAB)) base = 'e';
            else if ((d >= 0x8C && d <= 0x8F) || (d >= 0xAC && d <= 0xAF)) base = 'i';
            else if (d == 0x91 || d == 0xB1) base = 'n';
            else if ((d >= 0x92 && d <= 0x96) || (d >= 0xB2 && d <= 0xB6)) base = 'o';
            else if ((d >= 0x99 && d <= 0x9C) || (d >= 0xB9 && d <= 0xBC)) base = 'u';
            if (base) { out += base; i += 2; continue; }
        }
        if (c < 0x80) out += static_cast<char>(std::tolower(c));
        else out += s[i];
        ++i;
    }
    return out;
}

std::string trim(const std::string& s) {
    std::size_t b = 0, e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

std::vector<std::string> splitWords(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (std::isalnum(static_cast<unsigned char>(c)) || c == '\'' ||
            c == '%' || c == ':' || c == '#' || c == '/' || c == '.' ||
            c == ',') {
            cur += c;
        } else if (!cur.empty()) { out.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) out.push_back(cur);
    for (auto& w : out)
        while (w.size() > 1 && (w.back() == ',' || w.back() == '.'))
            w.pop_back();
    return out;
}

std::string escapeField(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '\\') out += "\\\\";
        else if (c == '\t') out += "\\t";
        else if (c == '\n') out += "\\n";
        else if (c == ',') out += "\\,";
        else out += c;
    }
    return out;
}

std::optional<std::string> unescapeField(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\') { out += s[i]; continue; }
        if (++i >= s.size()) return std::nullopt;
        if (s[i] == '\\') out += '\\';
        else if (s[i] == 't') out += '\t';
        else if (s[i] == 'n') out += '\n';
        else if (s[i] == ',') out += ',';
        else return std::nullopt;
    }
    return out;
}

double clamp01(double v) { return std::max(0.0, std::min(1.0, v)); }

bool containsPhrase(const std::string& hay, const std::string& needle) {
    if (needle.empty()) return false;
    std::size_t pos = 0;
    while ((pos = hay.find(needle, pos)) != std::string::npos) {
        bool leftOk = pos == 0 ||
            !std::isalnum(static_cast<unsigned char>(hay[pos - 1]));
        std::size_t end = pos + needle.size();
        bool rightOk = end >= hay.size() ||
            !std::isalnum(static_cast<unsigned char>(hay[end]));
        if (leftOk && rightOk) return true;
        ++pos;
    }
    return false;
}

std::string withChecksum(const std::string& body) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "#%016llx\n",
                  static_cast<unsigned long long>(fnv1a64(body)));
    return body + buf;
}

std::optional<std::string> stripChecksum(const std::string& data) {
    if (data.size() < 19 || data[data.size() - 1] != '\n') return std::nullopt;
    std::size_t hashPos = data.rfind('#', data.size() - 2);
    if (hashPos == std::string::npos) return std::nullopt;
    std::string body = data.substr(0, hashPos);
    if (withChecksum(body) != data) return std::nullopt;
    return body;
}

std::vector<std::string> splitTabs(const std::string& line) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        std::size_t tab = line.find('\t', start);
        if (tab == std::string::npos) { out.push_back(line.substr(start)); break; }
        out.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
    return out;
}

std::optional<long long> parseWordNumber(const std::string& t) {
    static const std::pair<const char*, long long> kWords[] = {
        {"zero",0},{"uno",1},{"una",1},{"un",1},{"due",2},{"tre",3},
        {"quattro",4},{"cinque",5},{"sei",6},{"sette",7},{"otto",8},
        {"nove",9},{"dieci",10},{"undici",11},{"dodici",12},{"tredici",13},
        {"quattordici",14},{"quindici",15},{"sedici",16},{"diciassette",17},
        {"diciotto",18},{"diciannove",19},{"venti",20},{"trenta",30},
        {"quaranta",40},{"cinquanta",50},{"sessanta",60},{"settanta",70},
        {"ottanta",80},{"novanta",90},{"cento",100},
        {"one",1},{"two",2},{"three",3},{"four",4},{"five",5},{"six",6},
        {"seven",7},{"eight",8},{"nine",9},{"ten",10},{"eleven",11},
        {"twelve",12},{"twenty",20},{"thirty",30},{"forty",40},
        {"fifty",50},{"sixty",60},{"seventy",70},{"eighty",80},
        {"ninety",90},{"hundred",100},
    };
    for (auto& [w, v] : kWords) if (t == w) return v;
    if (t.empty()) return std::nullopt;
    long long v = 0;
    for (char c : t) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return std::nullopt;
        v = v * 10 + (c - '0');
        if (v > 1000000000LL) return std::nullopt;
    }
    return v;
}

std::optional<double> numericAnchor(const std::string& foldedText) {
    for (const std::string& w : splitWords(foldedText)) {
        std::string t = w;
        while (!t.empty() && (t.back() == '%' || t.back() == '.'))
            t.pop_back();
        if (t.empty() || t == "un" || t == "una" || t == "uno" ||
            t == "one")
            continue;
        if (auto n = parseWordNumber(t)) return static_cast<double>(*n);
        // Decimal stated with dot or comma: "2.5" / "2,5".
        bool digits = false, sep = false, ok = true;
        for (char c : t) {
            if (std::isdigit(static_cast<unsigned char>(c))) digits = true;
            else if ((c == '.' || c == ',') && !sep) sep = true;
            else { ok = false; break; }
        }
        if (ok && digits && sep) {
            std::string d = t;
            for (char& c : d) if (c == ',') c = '.';
            return std::stod(d);
        }
    }
    return std::nullopt;
}

namespace {

struct MorphDef {
    const char* form;
    MorphKind kind;
    const char* base;
};

// Lexicon only, longest first. Suffixes are never read off an
// unknown stem ("macchina", "mattina" end in -ina by accident);
// known-stem forms below are the whole claim.
const MorphDef kDefs[] = {
    // Small amount: states smallness, never a value.
    {"un pochino", MorphKind::SmallAmount, "poco"},
    {"un tantino", MorphKind::SmallAmount, "tanto"},
    {"un attimino", MorphKind::SmallAmount, "attimo"},
    {"un momentino", MorphKind::SmallAmount, "momento"},
    {"un goccino", MorphKind::SmallAmount, "goccia"},
    {"un briciolino", MorphKind::SmallAmount, "briciola"},
    {"un pezzettino", MorphKind::SmallAmount, "pezzo"},
    {"a tiny bit", MorphKind::SmallAmount, "a bit"},
    {"a wee bit", MorphKind::SmallAmount, "a bit"},
    {"just a hair", MorphKind::SmallAmount, "a hair"},
    {"pochino", MorphKind::SmallAmount, "poco"},
    {"tantino", MorphKind::SmallAmount, "tanto"},
    {"attimino", MorphKind::SmallAmount, "attimo"},
    {"momentino", MorphKind::SmallAmount, "momento"},
    {"goccino", MorphKind::SmallAmount, "goccia"},
    {"briciolino", MorphKind::SmallAmount, "briciola"},
    {"pezzettino", MorphKind::SmallAmount, "pezzo"},
    {"filino", MorphKind::SmallAmount, "filo"},
    {"a tad", MorphKind::SmallAmount, "a little"},
    {"a smidge", MorphKind::SmallAmount, "a little"},
    {"a touch", MorphKind::SmallAmount, "a little"},
    // Intensified scalar adjectives (-issimo / augmentative):
    // the scale is raised, no level is stated.
    {"fortissimo", MorphKind::Intensified, "forte"},
    {"pianissimo", MorphKind::Intensified, "piano"},
    {"velocissimo", MorphKind::Intensified, "veloce"},
    {"lentissimo", MorphKind::Intensified, "lento"},
    {"caldissimo", MorphKind::Intensified, "caldo"},
    {"freddissimo", MorphKind::Intensified, "freddo"},
    {"altissimo", MorphKind::Intensified, "alto"},
    {"bassissimo", MorphKind::Intensified, "basso"},
    {"grandissimo", MorphKind::Intensified, "grande"},
    {"piccolissimo", MorphKind::Intensified, "piccolo"},
    {"larghissimo", MorphKind::Intensified, "largo"},
    {"strettissimo", MorphKind::Intensified, "stretto"},
    {"luminosissimo", MorphKind::Intensified, "luminoso"},
    {"scurissimo", MorphKind::Intensified, "scuro"},
    {"luciona", MorphKind::Intensified, "luce"},
    {"lucione", MorphKind::Intensified, "luce"},
    {"colorone", MorphKind::Intensified, "colore"},
    {"spotone", MorphKind::Intensified, "spot"},
    // Pejorative: evaluates, does not identify which one.
    {"luciaccia", MorphKind::Pejorative, "luce"},
    {"coloraccio", MorphKind::Pejorative, "colore"},
    {"robaccia", MorphKind::Pejorative, "roba"},
    {"cosaccia", MorphKind::Pejorative, "cosa"},
    {"macchinaccia", MorphKind::Pejorative, "macchina"},
    // Affectionate diminutive: clear, implies no value.
    {"tesorino", MorphKind::Affectionate, "tesoro"},
    {"fratellino", MorphKind::Affectionate, "fratello"},
    {"sorellina", MorphKind::Affectionate, "sorella"},
    {"amichetto", MorphKind::Affectionate, "amico"},
    // Lexicalised: fixture/venue terms, not small versions.
    {"faretto", MorphKind::Lexicalised, "fixture"},
    {"faretti", MorphKind::Lexicalised, "fixture"},
    {"siparietto", MorphKind::Lexicalised, "interlude"},
    {"palchetto", MorphKind::Lexicalised, "small stage (term)"},
    {"ritornello", MorphKind::Lexicalised, "refrain"},
    {"lucina", MorphKind::Lexicalised, "small light (term)"},
    {"lucine", MorphKind::Lexicalised, "small lights (term)"},
};

int severity(MorphKind k) {
    switch (k) {
        case MorphKind::SmallAmount: return 4;
        case MorphKind::Intensified: return 3;
        case MorphKind::Pejorative: return 2;
        case MorphKind::Affectionate: return 1;
        case MorphKind::Lexicalised: return 1;
        case MorphKind::None: return 0;
    }
    return 0;
}

}  // namespace

MorphReport analyzeMorphology(const std::string& text) {
    MorphReport r;
    const std::string folded = foldText(text);
    const auto anchor = numericAnchor(folded);
    std::vector<std::pair<std::size_t, std::size_t>> consumed;
    for (const MorphDef& def : kDefs) {
        const std::string needle = def.form;
        std::size_t pos = 0;
        while ((pos = folded.find(needle, pos)) != std::string::npos) {
            const std::size_t end = pos + needle.size();
            const bool leftOk = pos == 0 ||
                !std::isalnum(static_cast<unsigned char>(folded[pos - 1]));
            const bool rightOk = end >= folded.size() ||
                !std::isalnum(static_cast<unsigned char>(folded[end]));
            bool overlap = false;
            for (const auto& span : consumed)
                if (pos < span.second && span.first < end) overlap = true;
            if (leftOk && rightOk && !overlap) {
                consumed.emplace_back(pos, end);
                MorphFinding f;
                f.form = needle;
                f.kind = def.kind;
                f.base = def.base;
                const bool needsValue =
                    def.kind == MorphKind::SmallAmount ||
                    def.kind == MorphKind::Intensified ||
                    def.kind == MorphKind::Pejorative;
                if (needsValue && anchor) {
                    f.anchor = anchor;
                    f.resolved = true;
                }
                f.ambiguous = needsValue && !f.resolved;
                r.findings.push_back(f);
                break;  // one finding per form
            }
            ++pos;
        }
    }
    for (const MorphFinding& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
    }
    r.needsClarification = r.ambiguous;
    r.confidence = r.findings.empty() ? 0.0 : (r.ambiguous ? 0.85 : 0.95);
    if (r.needsClarification)
        r.reason = "evaluative morphology states no value/identity";
    else if (!r.findings.empty())
        r.reason = "evaluative morphology resolved or value-free";
    return r;
}

}  // namespace lumen::converse18

// converse13: utils + selection sets (ordinals, ranges, parity,
// steps, alternating, first/last-N). A selection that points
// outside the group is reported, never clipped into another one.
#include "lumen/converse13/converse13.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <set>

namespace lumen::converse13 {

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

std::optional<double> parseDecimal(const std::string& tokIn) {
    std::string tok = trim(tokIn);
    while (!tok.empty() && std::ispunct(static_cast<unsigned char>(tok.back())) &&
           tok.back() != '%')
        tok.pop_back();
    if (!tok.empty() && tok.back() == '%') tok.pop_back();
    while (!tok.empty() && std::ispunct(static_cast<unsigned char>(tok.front())) &&
           tok.front() != '-' && tok.front() != '+')
        tok.erase(tok.begin());
    if (tok.empty()) return std::nullopt;
    // A clock time or ratio is not a decimal quantity.
    if (tok.find(':') != std::string::npos) return std::nullopt;
    bool anyDigit = false, seenSep = false;
    std::string norm;
    for (std::size_t i = 0; i < tok.size(); ++i) {
        char c = tok[i];
        if (std::isdigit(static_cast<unsigned char>(c))) {
            anyDigit = true; norm += c;
        } else if ((c == '.' || c == ',') && !seenSep && anyDigit) {
            seenSep = true; norm += '.';
        } else if ((c == '-' || c == '+') && i == 0) {
            norm += c;
        } else return std::nullopt;
    }
    if (!anyDigit) return std::nullopt;
    try { return std::stod(norm); } catch (...) { return std::nullopt; }
}

// ---------------------------------------------------------- selection sets
namespace {

std::string cleanTok(std::string t) {
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.back())) &&
           t.back() != '\'')
        t.pop_back();
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.front())))
        t.erase(t.begin());
    return t;
}
std::vector<std::string> toks(const std::string& f) {
    std::vector<std::string> out;
    for (auto& w : splitWords(f)) {
        std::string t = cleanTok(w);
        if (!t.empty()) out.push_back(t);
    }
    return out;
}
bool isArticle(const std::string& t) {
    static const std::set<std::string> k = {
        "il","lo","la","i","gli","le","l'","the","un","una","uno","a","an"};
    return k.count(t) != 0;
}
bool isSelNoun(const std::string& t) {
    static const std::set<std::string> k = {
        "wash","fixture","fixtures","cue","canale","canali","channel",
        "channels","spot","testa","teste","par","led","strobo","gruppo",
        "group","faro","fari","proiettore","proiettori","luce","luci",
        "light","lights","one","ones","moving","beam","profile"};
    return k.count(t) != 0;
}
std::optional<int> ordinalOf(const std::string& t) {
    static const std::map<std::string, int> k = {
        {"primo",1},{"prima",1},{"first",1},
        {"secondo",2},{"seconda",2},{"second",2},
        {"terzo",3},{"terza",3},{"third",3},
        {"quarto",4},{"quarta",4},{"fourth",4},
        {"quinto",5},{"quinta",5},{"fifth",5},
        {"sesto",6},{"sesta",6},{"sixth",6},
        {"settimo",7},{"settima",7},{"seventh",7},
        {"ottavo",8},{"ottava",8},{"eighth",8},
        {"nono",9},{"nona",9},{"ninth",9},
        {"decimo",10},{"decima",10},{"tenth",10},
        {"undicesimo",11},{"undicesima",11},{"eleventh",11},
        {"dodicesimo",12},{"dodicesima",12},{"twelfth",12}};
    auto it = k.find(t);
    if (it == k.end()) return std::nullopt;
    return it->second;
}
std::optional<int> numAt(const std::vector<std::string>& w, std::size_t i) {
    if (i >= w.size()) return std::nullopt;
    auto v = parseWordNumber(w[i]);
    if (!v || *v < 0 || *v > 100000) return std::nullopt;
    // "un/una/a" as 1 is an article here, not a stated number.
    if (w[i] == "un" || w[i] == "una" || w[i] == "uno" || w[i] == "a" ||
        w[i] == "an")
        return std::nullopt;
    return static_cast<int>(*v);
}

}  // namespace

SelectionReport analyzeSelection(const std::string& text, int universeSize) {
    SelectionReport r;
    std::string f = foldText(text);
    auto w = toks(f);
    auto& m = r.markers;
    const int uni = universeSize > 0 ? universeSize : 0;

    auto finishRange = [&](int a, int b) {
        r.kind = SelKind::Range;
        r.from = a; r.to = b; r.inclusive = true;
        r.reversed = a > b;
        int lo = std::min(a, b), hi = std::max(a, b);
        if (lo < 1 || (uni > 0 && hi > uni)) r.outOfRange = true;
        if (hi - lo <= 10000) {
            if (!r.reversed) {
                for (int i = std::max(a, 1); i <= b; ++i)
                    if (uni == 0 || i <= uni) r.indices.push_back(i);
            } else {
                for (int i = a; i >= std::max(b, 1); --i)
                    if (uni == 0 || i <= uni) r.indices.push_back(i);
            }
        } else r.needsClarification = true;
    };

    // 1. Explicit ranges: "3-7", "dal 3 al 7", "da 3 a 7",
    //    "from 3 to 7". A hyphen between words is not a range.
    for (std::size_t i = 0; i < w.size(); ++i) {
        auto dash = w[i].find('-');
        if (dash != std::string::npos && dash > 0 &&
            dash + 1 < w[i].size()) {
            auto a = parseWordNumber(w[i].substr(0, dash));
            auto b = parseWordNumber(w[i].substr(dash + 1));
            if (a && b && *a > 0 && *b > 0) {
                m.push_back(w[i]);
                finishRange(static_cast<int>(*a), static_cast<int>(*b));
                r.needsClarification = r.needsClarification || r.outOfRange;
                return r;
            }
        }
        if ((w[i] == "dal" || w[i] == "da" || w[i] == "from") &&
            i + 3 < w.size()) {
            auto a = numAt(w, i + 1);
            std::size_t j = i + 2;
            if (j < w.size() && isArticle(w[j])) ++j;
            if (a && j + 1 < w.size() &&
                (w[j] == "al" || w[j] == "a" || w[j] == "to" ||
                 w[j] == "alla" || w[j] == "allo")) {
                auto b = numAt(w, j + 1);
                if (b && *a > 0 && *b > 0) {
                    m.push_back(w[i] + " ... " + w[j]);
                    finishRange(*a, *b);
                    r.needsClarification =
                        r.needsClarification || r.outOfRange;
                    return r;
                }
            }
        }
    }

    // 2. First-N / last-N: "primi tre", "first three", "ultimi due".
    for (std::size_t i = 0; i + 1 < w.size(); ++i) {
        bool firstN = (w[i] == "primi" || w[i] == "prime" ||
                       w[i] == "first");
        bool lastN = (w[i] == "ultimi" || w[i] == "ultime" ||
                      w[i] == "last");
        if (!firstN && !lastN) continue;
        auto n = numAt(w, i + 1);
        if (!n || *n <= 0) continue;
        // "first" + noun is an ordinal phrase, not first-N; the
        // number requirement above already excludes that.
        r.kind = firstN ? SelKind::FirstN : SelKind::LastN;
        r.count = *n;
        m.push_back(w[i]);
        if (firstN) {
            r.from = 1; r.to = *n;
            if (uni > 0 && *n > uni) r.outOfRange = true;
            for (int k = 1; k <= *n && (uni == 0 || k <= uni); ++k)
                r.indices.push_back(k);
        } else if (uni > 0) {
            if (*n > uni) r.outOfRange = true;
            r.from = std::max(1, uni - *n + 1); r.to = uni;
            for (int k = *r.from; k <= uni; ++k) r.indices.push_back(k);
        } else r.needsUniverse = true;
        r.needsClarification = r.outOfRange;
        return r;
    }

    // 3. Parity: pari/dispari; EN even/odd only with a selection
    //    noun or article, so "that's odd" selects nothing.
    {
        bool odd = containsPhrase(f, "dispari") ||
                   containsPhrase(f, "odd ones") ||
                   containsPhrase(f, "odd fixtures") ||
                   containsPhrase(f, "the odd");
        bool even = containsPhrase(f, "pari") ||
                    containsPhrase(f, "even ones") ||
                    containsPhrase(f, "even fixtures") ||
                    containsPhrase(f, "the even");
        // "dispari" contains "pari": the odd reading wins alone.
        if (odd && !containsPhrase(f, " pari") &&
            !containsPhrase(f, "even"))
            even = false;
        if (odd || even) {
            r.kind = SelKind::Parity;
            r.parityOdd = odd; r.parityEven = even;
            m.push_back(odd ? "dispari/odd" : "pari/even");
            if (uni > 0) {
                for (int k = 1; k <= uni; ++k)
                    if ((k % 2 == 1 && odd) || (k % 2 == 0 && even))
                        r.indices.push_back(k);
            } else r.needsUniverse = true;
            return r;
        }
    }

    // 4. Step / alternating: "ogni due", "every third",
    //    "uno si' uno no", "alternati", "a scacchiera".
    {
        std::optional<int> step;
        bool alternating = containsPhrase(f, "uno si' uno no") ||
                           containsPhrase(f, "uno si uno no") ||
                           containsPhrase(f, "alternati") ||
                           containsPhrase(f, "alternate") ||
                           containsPhrase(f, "alternating") ||
                           containsPhrase(f, "a scacchiera") ||
                           containsPhrase(f, "checkerboard");
        for (std::size_t i = 0; i + 1 < w.size(); ++i) {
            if (w[i] == "ogni" || w[i] == "every") {
                if (auto n = numAt(w, i + 1); n && *n >= 2) step = *n;
                else if (auto o = ordinalOf(w[i + 1]); o && *o >= 2)
                    step = *o;
                if (step) m.push_back(w[i]);
            }
        }
        if (alternating && !step) { step = 2; m.push_back("alternati"); }
        if (step) {
            r.kind = alternating ? SelKind::Alternating : SelKind::Step;
            r.step = *step;
            // Starting offset: "partendo dal secondo" / "dal primo".
            int start = 1;
            bool startStated = false;
            for (std::size_t i = 0; i < w.size(); ++i) {
                if ((w[i] == "partendo" || w[i] == "starting") &&
                    i + 2 < w.size()) {
                    std::size_t j = i + 1;
                    if (w[j] == "dal" || w[j] == "da" || w[j] == "from" ||
                        w[j] == "at")
                        ++j;
                    if (j < w.size() && isArticle(w[j])) ++j;
                    if (j < w.size()) {
                        if (auto o = ordinalOf(w[j])) {
                            start = *o; startStated = true;
                        } else if (auto n = numAt(w, j)) {
                            start = *n; startStated = true;
                        }
                    }
                }
            }
            r.from = start;
            r.ambiguousStart = !startStated;
            r.needsClarification = r.ambiguousStart;
            if (uni > 0) {
                if (start > uni) r.outOfRange = true;
                for (int k = start; k <= uni; k += *step)
                    r.indices.push_back(k);
            } else r.needsUniverse = true;
            r.needsClarification =
                r.needsClarification || r.outOfRange;
            return r;
        }
    }

    // 5. Singular ordinal / last / penultimate. An ordinal needs
    //    an article before it or a selection noun after it, so
    //    "prima accendi" (sequence), "secondo me" (opinion) and
    //    "un secondo" (a second of time) select nothing.
    for (std::size_t i = 0; i < w.size(); ++i) {
        int fromEnd = 0;  // 1 = last, 2 = penultimate, 3 = antepenult.
        if (w[i] == "ultimo" || w[i] == "ultima" || w[i] == "last")
            fromEnd = 1;
        else if (w[i] == "penultimo" || w[i] == "penultima")
            fromEnd = 2;
        else if (w[i] == "terzultimo" || w[i] == "terzultima")
            fromEnd = 3;
        else if (w[i] == "last" && i > 0 && w[i - 1] == "second")
            fromEnd = 2;
        if (w[i] == "last" && i > 0 && w[i - 1] == "second")
            fromEnd = 2;
        bool framed = (i > 0 && isArticle(w[i - 1])) ||
                      (i + 1 < w.size() && isSelNoun(w[i + 1])) ||
                      (i > 0 && (w[i - 1] == "l'" || w[i - 1] == "dal" ||
                                 w[i - 1] == "al"));
        // "l'ultimo" folds to one token with the apostrophe.
        std::string bare = w[i];
        if (bare.rfind("l'", 0) == 0) {
            bare = bare.substr(2);
            framed = true;
            if (bare == "ultimo" || bare == "ultima") fromEnd = 1;
            else if (bare == "penultimo" || bare == "penultima")
                fromEnd = 2;
        }
        if (fromEnd > 0 && framed) {
            r.kind = SelKind::Ordinal;
            m.push_back(w[i]);
            if (uni > 0) {
                int pos = uni - fromEnd + 1;
                if (pos < 1) r.outOfRange = true;
                else { r.from = pos; r.indices.push_back(pos); }
            } else r.needsUniverse = true;
            r.needsClarification = r.outOfRange;
            return r;
        }
        auto ord = ordinalOf(w[i]);
        if (!ord) continue;
        if (w[i] == "secondo" && i + 1 < w.size() && w[i + 1] == "me")
            continue;  // secondo me = in my opinion
        if ((w[i] == "secondo" || w[i] == "second") && i > 0 &&
            (w[i - 1] == "un" || w[i - 1] == "a" || w[i - 1] == "one"))
            continue;  // un secondo = one second (time)
        if (!framed) continue;
        r.kind = SelKind::Ordinal;
        r.from = *ord;
        m.push_back(w[i]);
        if (uni > 0 && *ord > uni) r.outOfRange = true;
        else r.indices.push_back(*ord);
        r.needsClarification = r.outOfRange;
        return r;
    }
    return r;
}

}  // namespace lumen::converse13

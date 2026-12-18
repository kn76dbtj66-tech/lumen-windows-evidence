// converse12: utils + aspect (completed / not yet / still /
// ongoing / habitual / intended / again). Aspect decides whether
// an action is already done, still pending or merely intended;
// a completed action is never re-executed from a report of it.
#include "lumen/converse12/converse12.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>

namespace lumen::converse12 {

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

// ---------------------------------------------------------------- aspect
namespace {

bool anyPhrase(const std::string& f, std::initializer_list<const char*> ps,
               std::vector<std::string>& markers) {
    bool hit = false;
    for (const char* p : ps)
        if (containsPhrase(f, p)) { markers.emplace_back(p); hit = true; }
    return hit;
}

}  // namespace

AspectReport analyzeAspect(const std::string& text) {
    AspectReport r;
    std::string f = foldText(text);
    auto& m = r.markers;

    // Not-yet first: "non ancora" must win over bare "ancora".
    r.notYet = anyPhrase(f, {"non ancora", "not yet", "ancora da fare",
                             "deve ancora", "devono ancora", "still to do",
                             "yet to", "non e' ancora", "non e ancora"}, m);
    // Completed: explicit done/finished and "gia'" + participle-ish
    // forms; a bare imperative ("fallo") never counts as completed.
    r.completed = anyPhrase(
        f, {"gia' fatto", "gia fatto", "gia' finito", "gia finito",
            "e' fatto", "e fatto", "fatto", "finito", "completato",
            "ho fatto", "abbiamo fatto", "ho gia'", "ho gia",
            "gia' alzato", "gia alzato", "gia' acceso", "gia acceso",
            "gia' spento", "gia spento", "gia' pronto", "gia pronto",
            "already done", "already finished", "done", "finished",
            "completed", "already on", "already off", "all set"}, m);
    // "non fatto / not done" is the opposite of completed.
    if (containsPhrase(f, "non fatto") || containsPhrase(f, "not done") ||
        containsPhrase(f, "non e' fatto") || containsPhrase(f, "non e fatto")) {
        r.completed = false;
        r.notYet = true;
        m.emplace_back("non fatto");
    }
    // Still: "ancora" + state, EN "still". Bare "ancora" after an
    // imperative is repetition, handled below, not stillness.
    r.still = anyPhrase(f, {"ancora acceso", "ancora spento", "ancora aperto",
                            "ancora chiuso", "ancora attivo", "tuttora",
                            "still on", "still off", "still open",
                            "still running", "still"}, m) && !r.notYet;
    if (r.notYet) r.still = false;
    // Ongoing: progressive auxiliaries / in-progress phrases.
    r.ongoing = anyPhrase(f, {"sta salendo", "sta scendendo", "sta facendo",
                              "stanno salendo", "in corso", "in progress",
                              "ongoing", "is fading", "is running",
                              "currently", "in questo momento sta",
                              "sta andando", "sta cambiando"}, m);
    if (!r.ongoing) {
        // Generic IT progressive: sta/stanno + gerund (-ando/-endo).
        for (auto& w : splitWords(f)) {
            std::string t = w;
            while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.back())))
                t.pop_back();
            if ((t.size() > 4 && t.rfind("ando") == t.size() - 4) ||
                (t.size() > 4 && t.rfind("endo") == t.size() - 4)) {
                if (containsPhrase(f, "sta") || containsPhrase(f, "stanno") ||
                    containsPhrase(f, "sto")) {
                    r.ongoing = true; m.emplace_back("progressivo");
                }
            }
        }
    }
    r.habitual = anyPhrase(f, {"di solito", "solitamente", "abitualmente",
                               "usually", "normally", "ogni sera",
                               "ogni volta", "every time", "sempre cosi'",
                               "sempre cosi", "di norma"}, m);
    r.intended = anyPhrase(f, {"voglio", "vorrei", "intendo", "pensavo di",
                               "i want", "i would like", "i'd like",
                               "plan to", "intend to", "mi piacerebbe"}, m);
    if (containsPhrase(f, "non voglio") || containsPhrase(f, "don't want") ||
        containsPhrase(f, "do not want")) {
        r.intended = false;
        m.emplace_back("non voglio");
    }
    r.future = anyPhrase(f, {"faro'", "faremo", "sara'", "will", "going to",
                             "andra'", "andremo", "poi faremo"}, m);
    r.repeated = anyPhrase(f, {"di nuovo", "ancora una volta", "un'altra volta",
                               "un altra volta", "again", "once more",
                               "rifallo", "rifai", "ripeti", "repeat"}, m);
    if (!r.repeated && !r.notYet && !r.still) {
        // Imperative + trailing "ancora" = do it again.
        std::string t = trim(f);
        while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.back())))
            t.pop_back();
        if (t.size() > 6 && t.rfind("ancora") == t.size() - 6 &&
            t[t.size() - 7] == ' ') {
            r.repeated = true; m.emplace_back("ancora (ripetizione)");
        }
    }
    r.instant = anyPhrase(f, {"subito", "immediatamente", "right now",
                              "immediately", "adesso stesso", "ora stesso",
                              "istantaneamente"}, m);

    r.conflicting = (r.completed && r.notYet) ||
                    (r.completed && r.ongoing && containsPhrase(f, "ma"));
    r.doNotReexecute = r.completed;
    r.needsClarification = r.conflicting;

    // Dominant kind by safety relevance: a state report about the
    // past/pending outranks intention or habit.
    if (r.notYet) r.kind = AspectKind::NotYet;
    else if (r.completed) r.kind = AspectKind::Completed;
    else if (r.ongoing) r.kind = AspectKind::Ongoing;
    else if (r.still) r.kind = AspectKind::Still;
    else if (r.repeated) r.kind = AspectKind::Repeated;
    else if (r.instant) r.kind = AspectKind::Instant;
    else if (r.intended) r.kind = AspectKind::Intended;
    else if (r.future) r.kind = AspectKind::Future;
    else if (r.habitual) r.kind = AspectKind::Habitual;
    r.confidence = m.empty() ? 0.0 : (r.conflicting ? 0.4 : 0.9);
    return r;
}

}  // namespace lumen::converse12

// converse14: utils + anaphora (pronoun/demonstrative/same/other).
#include "lumen/converse14/converse14.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace lumen::converse14 {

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
            c == '%' || c == ':' || c == '#' || c == '/' || c == '.') {
            cur += c;
        } else if (!cur.empty()) { out.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) out.push_back(cur);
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

std::optional<double> parseDecimal(const std::string& t) {
    if (t.empty() || t.find(':') != std::string::npos) return std::nullopt;
    std::string s = t;
    std::replace(s.begin(), s.end(), ',', '.');
    try {
        std::size_t used = 0;
        double v = std::stod(s, &used);
        if (used != s.size() || !std::isfinite(v)) return std::nullopt;
        return v;
    } catch (...) { return std::nullopt; }
}

namespace {

bool anyPhrase(const std::string& f, std::initializer_list<const char*> ps) {
    for (const char* p : ps) if (containsPhrase(f, p)) return true;
    return false;
}

}  // namespace

AnaphoraReport analyzeAnaphora(const std::string& text,
                               const std::vector<Antecedent>& antecedents) {
    AnaphoraReport r;
    std::string f = foldText(text);
    auto words = splitWords(f);

    // Other first: "un altro" must not fall through to pronoun rules.
    if (anyPhrase(f, {"un altro", "un'altra", "l'altro", "l'altra",
                      "altri", "another", "the other", "a different one"})) {
        r.kind = AnaKind::Other;
        r.expression = "altro";
    } else if (anyPhrase(f, {"lo stesso", "la stessa", "gli stessi",
                             "le stesse", "stesso", "stessa",
                             "the same", "same one"})) {
        r.kind = AnaKind::Same;
        r.expression = "stesso";
    } else if (anyPhrase(f, {"questo", "questa", "questi", "queste",
                             "quello", "quella", "quelli", "quelle",
                             "this one", "that one", "these", "those"})) {
        // Demonstrative only when it stands for a thing, not when it
        // merely modifies a following noun ("questo wash" is fine and
        // unambiguous: the noun itself identifies the referent).
        bool modifiesNoun = false;
        static const char* kNouns[] = {"wash","spot","beam","luce","luci",
            "fixture","gruppo","scena","colore","faro","par","strobo"};
        for (std::size_t i = 0; i + 1 < words.size(); ++i) {
            if (words[i] == "questo" || words[i] == "questa" ||
                words[i] == "quello" || words[i] == "quella") {
                for (const char* n : kNouns)
                    if (words[i + 1] == n) modifiesNoun = true;
            }
        }
        if (!modifiesNoun) {
            r.kind = AnaKind::Demonstrative;
            r.expression = "quello/questo";
        }
    }
    if (r.kind == AnaKind::None) {
        // Enclitic pronouns glued to an imperative: accendilo,
        // spegnila, alzali, portale, dimmelo... Require a known verb
        // stem so nouns ending in -lo/-la ("tavolo") never match.
        static const char* kStems[] = {
            "accendi","spegni","alza","abbassa","metti","porta","cambia",
            "muovi","gira","apri","chiudi","lascia","tieni","dimmi",
            "mostra","salva","cancella","riprova","ferma","avvia"};
        static const char* kClitics[] = {"lo","la","li","le","gli","ne"};
        for (const std::string& w : words) {
            for (const char* stem : kStems) {
                std::string s = stem;
                if (w.size() > s.size() && w.rfind(s, 0) == 0) {
                    std::string tail = w.substr(s.size());
                    for (const char* c : kClitics)
                        if (tail == c) {
                            r.kind = AnaKind::Pronoun;
                            r.expression = w;
                        }
                }
            }
        }
        // Standalone EN pronouns / IT "esso/essi/loro" as object.
        if (r.kind == AnaKind::None &&
            anyPhrase(f, {"turn it", "dim it", "raise it", "lower it",
                          "move it", "turn them", "dim them",
                          "esso", "essi"})) {
            r.kind = AnaKind::Pronoun;
            r.expression = "it/them";
        }
    }
    if (r.kind == AnaKind::None) { r.confidence = 1.0; return r; }

    if (antecedents.empty()) {
        r.noAntecedent = true;
        r.needsClarification = true;
        r.confidence = 0.3;
        r.reason = "anaphoric expression with no antecedent in context";
        return r;
    }
    std::vector<Antecedent> sorted = antecedents;
    std::sort(sorted.begin(), sorted.end(),
              [](const Antecedent& a, const Antecedent& b) {
                  return a.salience > b.salience;
              });
    for (const auto& a : sorted) r.candidates.push_back(a.label);

    if (r.kind == AnaKind::Other) {
        // "Another" = a different one: exclude the most salient.
        r.excluded = sorted.front().label;
        if (sorted.size() == 1) {
            r.ambiguous = true;
            r.needsClarification = true;
            r.confidence = 0.4;
            r.reason = "'another' but only one candidate is known";
        } else {
            r.resolved = sorted[1].label;
            r.confidence = 0.75;
            r.reason = "resolved to next candidate, excluding most salient";
        }
        return r;
    }
    if (sorted.size() == 1) {
        r.resolved = sorted.front().label;
        r.confidence = 0.92;
        r.reason = "single antecedent";
        return r;
    }
    double margin = sorted[0].salience - sorted[1].salience;
    if (margin >= 0.25) {
        r.resolved = sorted[0].label;
        r.confidence = 0.8;
        r.reason = "most salient antecedent wins by a clear margin";
    } else {
        r.ambiguous = true;
        r.needsClarification = true;
        r.confidence = 0.45;
        r.reason = "two antecedents are almost equally salient";
    }
    return r;
}

}  // namespace lumen::converse14

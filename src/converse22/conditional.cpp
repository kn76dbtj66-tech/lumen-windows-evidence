// converse22: utils + conditional mood (polite request vs
// hypothetical vs desire vs ability). Conditional clauses are
// converse11, politeness converse10; the mood itself is new.
#include "lumen/converse22/converse22.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <utility>

namespace lumen::converse22 {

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
        bool digits = false, sep = false, ok = true;
        for (char c : t) {
            if (std::isdigit(static_cast<unsigned char>(c))) digits = true;
            else if ((c == '.' || c == ',') && !sep) sep = true;
            else { ok = false; break; }
        }
        if (ok && digits && sep) {
            std::string d = t;
            std::replace(d.begin(), d.end(), ',', '.');
            try { return std::stod(d); } catch (...) { return std::nullopt; }
        }
    }
    return std::nullopt;
}

namespace {

bool inList(const std::string& w, const char* const* list, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) if (w == list[i]) return true;
    return false;
}
template <std::size_t N>
bool inList(const std::string& w, const char* const (&list)[N]) {
    return inList(w, list, N);
}

const char* const kImperatives[] = {
    "accendi","spegni","alza","abbassa","metti","porta","fai","lascia",
    "imposta","regola","aumenta","diminuisci","apri","chiudi","attiva",
    "disattiva","cambia","passa","vai","torna","ferma","fermati","aspetta",
    "dimmi","mostrami","dammi","crea","aggiungi","togli","sposta","gira",
    "illumina","oscura","accendete","spegnete","alzate","abbassate",
    "turn","switch","dim","raise","lower","set","put","make","let","show",
    "bring","fade","cut","kill","hit","open","close","change","move",
    "give","create","add","remove","light",
};
const char* const kFixtures[] = {
    "wash","spot","luce","luci","faretto","faretti","led","dimmer",
    "strobo","strobe","beam","par","fresnel","sagomatore","sagomatori",
    "testa","teste","moving","laser","proiettore","schermo","fondale",
    "sipario","cue","scena","gruppo","master","canale","fixture",
    "fixtures","lights","lamp","lamps","head","heads","haze",
    "followspot","blinder","blinders","stroboscopio",
};

}  // namespace

bool hasImperativeVerb(const std::string& foldedText) {
    for (const std::string& w : splitWords(foldedText))
        if (inList(w, kImperatives)) return true;
    return false;
}

bool hasFixtureWord(const std::string& foldedText) {
    for (const std::string& w : splitWords(foldedText))
        if (inList(w, kFixtures)) return true;
    return false;
}


// ---------------------------------------------------------- conditional mood
namespace {

bool endsWith(const std::string& w, const char* suf) {
    std::size_t n = std::string(suf).size();
    return w.size() > n && w.compare(w.size() - n, n, suf) == 0;
}

// Person of an Italian conditional form, 0 = not conditional.
// Regular -erei/-irei families by suffix; irregular stems
// (farei, vorrei, potrei...) share the same endings except
// the -arei family, listed explicitly.
int conditionalPerson(const std::string& w) {
    static const char* const kIrregular[] = {
        "farei","darei","starei","farebbe","darebbe","starebbe",
    };
    static const char* const kIrregular2[] = {
        "faresti","daresti","staresti",
    };
    if (inList(w, kIrregular)) return w.size() > 5 ? 3 : 1;
    if (inList(w, kIrregular2)) return 2;
    // Irregular stems take the short endings: vorr-ei,
    // potr-esti, avr-ebbe, dovr-emmo, far-ebbero...
    static const char* const kIrregularStems[] = {
        "vorr","potr","avr","dovr","sapr","terr","verr","andr",
        "far","dar","star",
    };
    for (const char* stem : kIrregularStems) {
        std::string st = stem;
        if (w.size() <= st.size() || w.compare(0, st.size(), st) != 0)
            continue;
        std::string tail = w.substr(st.size());
        if (tail == "ei" || tail == "ai") return 1;
        if (tail == "esti" || tail == "asti") return 2;
        if (tail == "ebbe" || tail == "abbe") return 3;
        if (tail == "emmo" || tail == "ammo") return 4;
        if (tail == "este" || tail == "aste") return 5;
        if (tail == "ebbero" || tail == "abbero") return 6;
    }
    if (w.size() < 7) return 0;
    if (endsWith(w, "erebbero") || endsWith(w, "irebbero")) return 6;
    if (endsWith(w, "eremmo") || endsWith(w, "iremmo")) return 4;
    if (endsWith(w, "ereste") || endsWith(w, "ireste")) return 5;
    if (endsWith(w, "erebbe") || endsWith(w, "irebbe")) return 3;
    if (endsWith(w, "eresti") || endsWith(w, "iresti")) return 2;
    if (endsWith(w, "erei") || endsWith(w, "irei")) return 1;
    return 0;
}

const char* const kStateWords[] = {
    "acceso","accesa","accesi","accese","spento","spenta","spenti","spente",
    "alto","alta","basso","bassa","on","off","up","down","rosso","rossa",
    "blu","verde","bianco","bianca","caldo","calda","freddo","fredda",
};
const char* const kInfinitives[] = {
    "accendere","spegnere","alzare","abbassare","mettere","fare","impostare",
    "regolare","aumentare","diminuire","aprire","chiudere","attivare",
    "cambiare","illuminare","portare","lasciare",
};
const char* const kParticiples[] = {
    "acceso","accesa","spento","spenta","alzato","abbassato","messo","fatto",
    "impostato","regolato","aperto","chiuso","attivato","cambiato",
    "illuminato","portato","lasciato",
};
const char* const kEnVerbs[] = {
    "turn","switch","dim","raise","lower","set","put","make","bring","fade",
    "cut","kill","hit","open","close","change","move","give","light","add",
    "remove","show","create",
};
const char* const kEnParticiples[] = {
    "turned","switched","dimmed","raised","lowered","set","put","made",
    "brought","faded","cut","killed","opened","closed","changed","moved",
    "given","lit","added","removed","shown","created",
};

int severity(CondKind k) {
    switch (k) {
        case CondKind::PoliteQuestion: return 5;
        case CondKind::DesireConditional: return 4;
        case CondKind::Hypothetical: return 3;
        case CondKind::ConditionalPerfect: return 2;
        case CondKind::AbilityConditional: return 1;
        case CondKind::None: return 0;
    }
    return 0;
}

}  // namespace

CondReport analyzeConditional(const std::string& text) {
    CondReport r;
    std::string folded = foldText(text);
    std::vector<std::string> words = splitWords(folded);
    if (words.empty()) return r;
    // Reported conditional belongs to quotation (converse11).
    if (containsPhrase(folded, "detto che") ||
        containsPhrase(folded, "dice che") ||
        containsPhrase(folded, "said that") ||
        containsPhrase(folded, "says that"))
        return r;
    bool please = containsPhrase(folded, "per favore") ||
                  containsPhrase(folded, "please");
    // "se puoi / if you can" is a softener, not a condition.
    bool conditionStated =
        (containsPhrase(folded, "se") || containsPhrase(folded, "if")) &&
        !containsPhrase(folded, "se puoi") &&
        !containsPhrase(folded, "se riesci") &&
        !containsPhrase(folded, "if you can");
    bool question = text.find('?') != std::string::npos;
    bool desireSettled = hasFixtureWord(folded) &&
        (numericAnchor(folded).has_value() ||
         [&] { for (const auto& w : words)
                   if (inList(w, kStateWords) ||
                       inList(w, kInfinitives)) return true;
               return false; }());

    auto add = [&](CondKind kind, const std::string& form, bool resolved,
                   bool ambiguous) {
        for (const auto& f : r.findings)
            if (f.kind == kind && f.form == form) return;
        CondFinding f;
        f.form = form;
        f.kind = kind;
        f.resolved = resolved;
        f.ambiguous = ambiguous;
        r.findings.push_back(f);
    };

    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::string& w = words[i];
        std::string next = i + 1 < words.size() ? words[i + 1] : "";
        // ---- Italian conditional forms
        int person = conditionalPerson(w);
        if (person != 0) {
            bool desire = w.rfind("vorr", 0) == 0;
            bool ability = w.rfind("potr", 0) == 0 && person != 2;
            bool perfectAux = w.rfind("avr", 0) == 0 &&
                              inList(next, kParticiples);
            if (perfectAux) {
                add(CondKind::ConditionalPerfect, w + " " + next, false,
                    false);
            } else if (desire && person != 2) {
                add(CondKind::DesireConditional, w, desireSettled,
                    !desireSettled);
            } else if (ability) {
                add(CondKind::AbilityConditional, w, false, false);
            } else if (person == 2 && !conditionStated) {
                // Polite request or hypothetical willingness?
                // "per favore" settles it; a bare fragment gates
                // the same way a question does.
                (void)question;
                add(CondKind::PoliteQuestion, w, please, !please);
            } else {
                add(CondKind::Hypothetical, w, false, false);
            }
            continue;
        }
        // ---- English would / could
        if (w == "would" || w == "could") {
            std::string subj = i > 0 ? words[i - 1] : "";
            if (next == "that") continue;  // optative: converse21
            if (next == "have" && i + 2 < words.size() &&
                inList(words[i + 2], kEnParticiples)) {
                add(CondKind::ConditionalPerfect, w + " have", false,
                    false);
            } else if (w == "would" && next == "like") {
                add(CondKind::DesireConditional, "would like",
                    desireSettled, !desireSettled);
            } else if (next == "you" && i + 2 < words.size() &&
                       inList(words[i + 2], kEnVerbs) &&
                       !conditionStated) {
                add(CondKind::PoliteQuestion, w + " you", please,
                    !please);
            } else if (w == "could" &&
                       (subj == "i" || subj == "we") &&
                       inList(next, kEnVerbs)) {
                add(CondKind::AbilityConditional, "could", false, false);
            } else if (subj == "i" || subj == "we" || subj == "he" ||
                       subj == "she" || subj == "they" ||
                       (subj == "you" && conditionStated)) {
                if (inList(next, kEnVerbs))
                    add(CondKind::Hypothetical, w, false, false);
            }
            // "could i...?" is permission (deontic, converse10).
        }
    }

    if (r.findings.empty()) return r;
    for (const auto& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
        if (f.kind == CondKind::Hypothetical ||
            f.kind == CondKind::ConditionalPerfect ||
            f.kind == CondKind::AbilityConditional)
            r.withhold = true;
    }
    if (r.ambiguous) r.needsClarification = true;
    r.confidence = r.ambiguous ? 0.85 : 0.9;
    r.reason = r.needsClarification
        ? "conditional: polite request, hypothetical, or vague desire?"
        : r.withhold ? "hypothetical/ability conditional, no commitment"
                     : "conditional settled by please or stated desire";
    return r;
}

}  // namespace lumen::converse22

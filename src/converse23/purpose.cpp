// converse23: utils + per/for (purpose, deadline,
// distributive, time-of-day). Benefactive per is converse22,
// duration per converse13, entro-deadlines converse11.
#include "lumen/converse23/converse23.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <utility>

namespace lumen::converse23 {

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
    "illumina","oscura","prepara","tieni","alterna","accendete","spegnete","alzate","abbassate",
    "turn","switch","dim","raise","lower","set","put","make","let","show",
    "bring","fade","cut","kill","hit","open","close","change","move",
    "give","create","add","remove","light","prepare","keep",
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



// ------------------------------------------------------- per / for phrases
namespace {

bool inList2(const std::string& w, const char* const* list, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) if (w == list[i]) return true;
    return false;
}
template <std::size_t N>
bool inList2(const std::string& w, const char* const (&list)[N]) {
    return inList2(w, list, N);
}

const char* const kInfinitives[] = {
    "accendere","spegnere","illuminare","alzare","abbassare","mettere",
    "fare","impostare","regolare","aumentare","diminuire","aprire",
    "chiudere","attivare","cambiare","portare","lasciare","preparare",
    "vedere","creare","oscurare",
};
const char* const kEnBaseVerbs[] = {
    "light","turn","switch","dim","raise","lower","set","make","bring",
    "fade","open","close","change","move","prepare","illuminate",
};
const char* const kDistributive[] = {
    "lato","parte","fixture","gruppo","side","group","row","fila",
    "persona","person","testa","head",
};
const char* const kTimeOfDay[] = {
    "sera","mattina","notte","pomeriggio","evening","morning","night",
    "afternoon",
};
const char* const kDeadlineDay[] = {
    "domani","dopodomani","tomorrow","stasera","stanotte","tonight",
};

int severity(PerKind k) {
    switch (k) {
        case PerKind::TimeOfDayPer: return 4;
        case PerKind::DeadlinePer: return 3;
        case PerKind::PurposeClause: return 2;
        case PerKind::DistributivePer: return 1;
        case PerKind::None: return 0;
    }
    return 0;
}

}  // namespace

PerReport analyzePer(const std::string& text) {
    PerReport r;
    std::string folded = foldText(text);
    std::vector<std::string> words = splitWords(folded);
    if (words.empty()) return r;
    bool imperative = hasImperativeVerb(folded);
    bool nowWord = containsPhrase(folded, "subito") ||
                   containsPhrase(folded, "adesso") ||
                   containsPhrase(folded, "ora") ||
                   containsPhrase(folded, "now") ||
                   containsPhrase(folded, "right away");
    bool throughSettled = containsPhrase(folded, "tutta la") ||
                          containsPhrase(folded, "tutto il") ||
                          containsPhrase(folded, "all evening") ||
                          containsPhrase(folded, "all morning") ||
                          containsPhrase(folded, "all night") ||
                          containsPhrase(folded, "prima di") ||
                          containsPhrase(folded, "before");

    auto add = [&](PerKind kind, const std::string& form,
                   std::vector<std::string> readings, bool resolved,
                   bool ambiguous) {
        for (const auto& f : r.findings)
            if (f.kind == kind && f.form == form) return;
        PerFinding f;
        f.form = form;
        f.kind = kind;
        f.readings = std::move(readings);
        f.resolved = resolved;
        f.ambiguous = ambiguous;
        r.findings.push_back(std::move(f));
    };

    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::string& w = words[i];
        if (w != "per" && w != "for") continue;
        std::string n1 = i + 1 < words.size() ? words[i + 1] : "";
        std::string n2 = i + 2 < words.size() ? words[i + 2] : "";
        std::string n3 = i + 3 < words.size() ? words[i + 3] : "";
        // Not claimed here: per favore (22), per esempio (19),
        // per Marco / per il cantante benefactive (22, person
        // or role after per with no other reading below),
        // per due ore duration (13), per fixture (15).
        if (n1 == "favore" || n1 == "esempio" || n1 == "example" ||
            n1 == "fixture" || n1 == "caso")
            continue;
        // Purpose: per + infinitive, for + gerund-less base
        // after "in order" is rare; EN purpose is "to light",
        // so EN "for" + -ing ("for lighting") is purpose.
        bool purpose = (w == "per" && inList2(n1, kInfinitives)) ||
                       (w == "for" && n1.size() > 4 &&
                        n1.compare(n1.size() - 3, 3, "ing") == 0);
        if (purpose) {
            // Sole purpose frame delays; with a main clause
            // (imperative elsewhere) it is settled.
            bool mainClause = imperative;
            add(PerKind::PurposeClause, w + " " + n1, {"purpose"},
                mainClause, false);
            continue;
        }
        // Distributive: per lato/parte, for each side. The
        // bare "per fixture" case is converse15, skipped
        // above; "per ogni lato" also distributes.
        std::string distNoun;
        if (inList2(n1, kDistributive) && n1 != "fixture")
            distNoun = n1;
        else if ((n1 == "ogni" || n1 == "each") &&
                 inList2(n2, kDistributive))
            distNoun = n2;
        if (!distNoun.empty()) {
            add(PerKind::DistributivePer, w + " " + distNoun,
                {"distribution"}, true, false);
            continue;
        }
        // Time of day: per la sera / for the evening.
        std::string tod;
        if (inList2(n1, kTimeOfDay)) tod = n1;
        else if ((n1 == "la" || n1 == "il" || n1 == "the") &&
                 inList2(n2, kTimeOfDay))
            tod = n2;
        else if ((n1 == "tutta" || n1 == "tutto") &&
                 inList2(n3, kTimeOfDay))
            tod = n3;
        else if (n1 == "all" && inList2(n2, kTimeOfDay))
            tod = n2;
        if (!tod.empty()) {
            add(PerKind::TimeOfDayPer, w + " " + tod,
                {"by that time", "through that time"},
                throughSettled, !throughSettled);
            continue;
        }
        // Deadline: per le otto / per le 20 / per domani,
        // for eight / for tomorrow. A clock hour after an
        // article, or a deadline day word.
        bool clockHour = (n1 == "le" || n1 == "l" || n1 == "the") &&
                         parseWordNumber(n2).has_value();
        bool bareHour = w == "for" && parseWordNumber(n1).has_value() &&
                        n2.empty();
        if (clockHour || bareHour || inList2(n1, kDeadlineDay) ||
            (n1 == "day" && n2 == "after" && n3 == "tomorrow")) {
            std::string form = w + " " + n1;
            if (clockHour) form += " " + n2;
            // "subito ... per domani" contradicts itself.
            add(PerKind::DeadlinePer, form, {"deadline"}, !nowWord,
                nowWord);
            continue;
        }
        // Anything else after per/for (person, event, price,
        // duration) belongs to earlier layers: not claimed.
    }

    if (r.findings.empty()) return r;
    for (const auto& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
        if (f.kind == PerKind::DeadlinePer && !f.ambiguous)
            r.delay = true;
        if (f.kind == PerKind::PurposeClause && !f.resolved)
            r.delay = true;
    }
    if (r.ambiguous) r.needsClarification = true;
    r.confidence = r.ambiguous ? 0.85 : 0.9;
    r.reason = r.needsClarification
        ? "per/for: by that time, through it, or now vs deadline?"
        : r.delay ? "per/for frame or deadline: not a now-instruction"
                  : "per/for settled by main clause or distribution";
    return r;
}

}  // namespace lumen::converse23

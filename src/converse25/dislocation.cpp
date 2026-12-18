// converse25: utils + topic dislocation.
// Focus particles converse13, anaphora/ellipsis converse14,
// headed relatives converse23, headless relatives converse24.
#include "lumen/converse25/converse25.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <utility>

namespace lumen::converse25 {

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
    "illumina","oscura","prepara","tieni","alterna","segui","seguilo","abbassalo",
    "alzalo","accendilo","spegnilo","tienilo","lascialo","accendete","spegnete","alzate","abbassate",
    "alzala","accendila","spegnila","abbassala","tienila","lasciala","alzali","accendili","spegnili",
    "rendilo","rendila","fallo","falla","mettilo","giralo","spostalo","guarda","ascolta","prova",
    "cerca","tenta","ricordati","assicurati","evita","ensure","avoid","remember","forget","try","leave",
    "turn","switch","dim","raise","lower","set","put","make","let","show",
    "bring","fade","cut","kill","hit","open","close","change","move",
    "give","create","add","remove","light","prepare","keep","hold","follow",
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



// ------------------------------------------------------- topic dislocation
namespace {

template <std::size_t N>
bool inListD(const std::string& w, const char* const (&list)[N]) {
    for (const char* x : list) if (w == x) return true;
    return false;
}

const char* const kFixtureWords[] = {
    "wash","spot","luce","luci","faretto","faretti","led","dimmer",
    "strobo","strobe","beam","par","fresnel","sagomatore","sagomatori",
    "testa","teste","moving","laser","proiettore","schermo","fondale",
    "sipario","cue","scena","gruppo","master","canale","fixture",
    "fixtures","lights","lamp","lamps","head","heads","haze",
    "followspot","blinder","blinders","stroboscopio",
};
const char* const kTopicFiller[] = {
    "il","lo","la","i","gli","le","un","uno","una","the","a","an",
    "questo","questa","questi","queste","this","that","these","those",
    "rosso","rossa","blu","verde","giallo","gialla","bianco","bianca",
    "nero","nera","viola","arancione","rosa","red","blue","green",
    "yellow","white","black","purple","orange","pink","sinistra",
    "destra","left","right","centrale","center","centre","frontale",
    "laterale","di","del","della","dei","delle","sul","sulla","on",
    "stage","palco",
};
const char* const kCopulaD[] = {
    "e","e'","era","erano","sono","is","are","was","were","sembra",
    "seems","resta","remains",
};
const char* const kCliticImp[] = {
    "alzalo","accendilo","spegnilo","abbassalo","tienilo","lascialo",
    "alzala","accendila","spegnila","abbassala","tienila","lasciala",
    "alzali","accendili","spegnili","abbassali","rendilo","rendila",
    "mettilo","giralo","spostalo","seguilo",
};

std::vector<std::string> segmentsOf(const std::string& folded) {
    std::vector<std::string> out;
    std::size_t start = 0;
    while (true) {
        std::size_t c = folded.find(',', start);
        if (c == std::string::npos) {
            out.push_back(folded.substr(start));
            break;
        }
        out.push_back(folded.substr(start, c - start));
        start = c + 1;
    }
    return out;
}

// First fixture word in a segment, "" if none.
std::string fixtureOf(const std::string& seg) {
    for (const std::string& w : splitWords(seg))
        if (inListD(w, kFixtureWords)) return w;
    return "";
}

// A bare topic noun phrase: fixture plus filler/numbers only.
bool isTopicPhrase(const std::string& seg) {
    std::vector<std::string> words = splitWords(seg);
    if (words.empty() || fixtureOf(seg).empty()) return false;
    for (const std::string& w : words) {
        if (inListD(w, kFixtureWords) || inListD(w, kTopicFiller) ||
            parseWordNumber(w))
            continue;
        return false;
    }
    return true;
}

bool hasCopula(const std::string& seg) {
    for (const std::string& w : splitWords(seg))
        if (inListD(w, kCopulaD)) return true;
    return false;
}

bool hasCliticImp(const std::string& seg) {
    for (const std::string& w : splitWords(seg))
        if (inListD(w, kCliticImp)) return true;
    return false;
}

int severity(DislKind k) {
    switch (k) {
        case DislKind::TopicMismatch: return 5;
        case DislKind::TopicStatement: return 4;
        case DislKind::TopicFragment: return 3;
        case DislKind::LeftDislocation: return 2;
        case DislKind::RightDislocation: return 1;
        case DislKind::None: return 0;
    }
    return 0;
}

}  // namespace

DislReport analyzeDislocation(const std::string& text) {
    DislReport r;
    std::string folded = foldText(text);
    std::string trimmed = trim(folded);
    if (splitWords(folded).empty()) return r;
    if (!trimmed.empty() && trimmed.back() == '?') return r;
    // No comma, no dislocation claim.
    if (folded.find(',') == std::string::npos) return r;
    std::vector<std::string> segs = segmentsOf(folded);

    auto add = [&](DislKind kind, const std::string& form,
                   std::vector<std::string> readings, bool resolved,
                   bool ambiguous) {
        for (const auto& f : r.findings)
            if (f.kind == kind && f.form == form) return;
        DislFinding f;
        f.form = form;
        f.kind = kind;
        f.readings = std::move(readings);
        f.resolved = resolved;
        f.ambiguous = ambiguous;
        r.findings.push_back(std::move(f));
    };

    // Sole topic noun phrase, trailing comma: "il wash,"
    if (segs.size() == 2 && trim(segs[1]).empty() &&
        isTopicPhrase(segs[0])) {
        add(DislKind::TopicFragment, fixtureOf(segs[0]),
            {"topic stated", "clause still missing"}, false, false);
        r.delay = true;
    } else if (segs.size() >= 2 && isTopicPhrase(segs[0])) {
        // Left dislocation: topic first, clause after.
        std::string topic = fixtureOf(segs[0]);
        std::string rest;
        for (std::size_t i = 1; i < segs.size(); ++i) rest += segs[i] + " ";
        std::string clauseFixture = fixtureOf(rest);
        if (hasImperativeVerb(rest)) {
            if (!clauseFixture.empty() && clauseFixture != topic &&
                !hasCliticImp(rest)) {
                add(DislKind::TopicMismatch, topic,
                    {"topic fixture", "different clause fixture"},
                    false, true);
            } else {
                add(DislKind::LeftDislocation, topic,
                    {"topic resumed by clause"}, true, false);
            }
        } else if (hasCopula(rest)) {
            add(DislKind::TopicStatement, topic,
                {"comment on the topic", "no instruction"},
                false, false);
            r.withhold = true;
        }
    } else if (segs.size() >= 2 && isTopicPhrase(segs.back())) {
        // Right dislocation: clause first, topic repeated last.
        std::string topic = fixtureOf(segs.back());
        std::string head;
        for (std::size_t i = 0; i + 1 < segs.size(); ++i)
            head += segs[i] + " ";
        std::string clauseFixture = fixtureOf(head);
        if (hasImperativeVerb(head)) {
            if (!clauseFixture.empty() && clauseFixture != topic &&
                !hasCliticImp(head)) {
                add(DislKind::TopicMismatch, topic,
                    {"clause fixture", "different topic fixture"},
                    false, true);
            } else {
                add(DislKind::RightDislocation, topic,
                    {"topic repeated after clause"}, true, false);
            }
        } else if (hasCopula(head)) {
            add(DislKind::TopicStatement, topic,
                {"comment on the topic", "no instruction"},
                false, false);
            r.withhold = true;
        }
    }

    if (r.findings.empty()) return r;
    for (const auto& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
    }
    if (r.ambiguous) r.needsClarification = true;
    r.confidence = r.ambiguous ? 0.85 : 0.9;
    r.reason = r.needsClarification
        ? "topic dislocation: topic and clause name different fixtures"
        : r.delay ? "topic dislocation: clause awaited after topic"
        : r.withhold ? "topic statement, no instruction stated"
                     : "topic dislocation settled by resumed fixture";
    return r;
}

}  // namespace lumen::converse25

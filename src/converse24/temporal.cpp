// converse24: utils + event-triggered temporal clauses.
// Clock time is converse11, fade timing converse13,
// temporal presupposition converse10, discourse tags converse8.
#include "lumen/converse24/converse24.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <utility>

namespace lumen::converse24 {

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



// ------------------------------------------- event-triggered temporal clauses
namespace {

bool inList2(const std::string& w, const char* const* list, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) if (w == list[i]) return true;
    return false;
}
template <std::size_t N>
bool inList2(const std::string& w, const char* const (&list)[N]) {
    return inList2(w, list, N);
}

const char* const kCopula[] = {
    "e", "e'", "era", "erano", "sono", "is", "are", "was", "were",
};
// Clock/duration words after EN before/after: converse11/13.
const char* const kClockAfter[] = {
    "second", "seconds", "minute", "minutes", "hour", "hours",
    "secondi", "minuti", "ore", "that", "it", "this",
};

int severity(TempKind k) {
    switch (k) {
        case TempKind::VagueTrigger: return 4;
        case TempKind::TemporalStatement: return 3;
        case TempKind::EventTrigger: return 2;
        case TempKind::BoundedWhile: return 1;
        case TempKind::None: return 0;
    }
    return 0;
}

}  // namespace

TempReport analyzeTemporal(const std::string& text) {
    TempReport r;
    std::string folded = foldText(text);
    std::string trimmed = trim(folded);
    std::vector<std::string> words = splitWords(folded);
    if (words.empty()) return r;
    // Wh-questions ("quando accendi il wash?") are converse10.
    if (!trimmed.empty() && trimmed.back() == '?') return r;
    bool imperative = hasImperativeVerb(folded);
    bool copula = false;
    for (const std::string& w : words)
        if (inList2(w, kCopula)) copula = true;
    bool nowWord = containsPhrase(folded, "subito") ||
                   containsPhrase(folded, "adesso") ||
                   containsPhrase(folded, "right away") ||
                   containsPhrase(folded, "now");
    // Vague triggers state no event. "quando vuoi/puoi" is a
    // converse10 politeness hedge and is not claimed here.
    static const char* const kVague[] = {
        "quando capita", "quando succede qualcosa",
        "quando viene il momento", "quando e il momento",
        "finche vuoi", "finche'", "finche ti pare",
        "when something happens", "until whenever",
        "when the time comes",
    };
    // "finche'" alone is not vague; only the phrases above
    // with a following word are. Handled by phrase scan below
    // skipping the bare entry.
    std::string vagueForm;
    for (const char* p : kVague) {
        if (std::string(p) == "finche'") continue;
        if (containsPhrase(folded, p)) { vagueForm = p; break; }
    }

    auto add = [&](TempKind kind, const std::string& form,
                   std::vector<std::string> readings, bool resolved,
                   bool ambiguous) {
        for (const auto& f : r.findings)
            if (f.kind == kind && f.form == form) return;
        TempFinding f;
        f.form = form;
        f.kind = kind;
        f.readings = std::move(readings);
        f.resolved = resolved;
        f.ambiguous = ambiguous;
        r.findings.push_back(std::move(f));
    };

    // Marker scan. Multi-word markers first at each position.
    struct Hit { std::string form; bool bounded; };
    std::vector<Hit> hits;
    for (std::size_t i = 0; i < words.size(); ++i) {
        std::string w = words[i];
        std::string n1 = i + 1 < words.size() ? words[i + 1] : "";
        std::string n2 = i + 2 < words.size() ? words[i + 2] : "";
        if (w == "non" && n1 == "appena") {
            hits.push_back({"non appena", false}); ++i; continue;
        }
        if ((w == "dopo" || w == "prima") && n1 == "che") {
            hits.push_back({w + " che", false}); ++i; continue;
        }
        if (w == "as" && n1 == "soon" && n2 == "as") {
            hits.push_back({"as soon as", false}); i += 2; continue;
        }
        if (w == "quando" || w == "when") {
            // Politeness hedge (converse10), not a trigger here.
            if (n1 == "vuoi" || n1 == "puoi" || n1 == "you")
                continue;
            hits.push_back({w, false}); continue;
        }
        if (w == "mentre" || w == "while") {
            hits.push_back({w, true}); continue;
        }
        if (w == "finche" || w == "finche'" || w == "until") {
            hits.push_back({w, true}); continue;
        }
        if (w == "before" || w == "after") {
            // "after 2 seconds / before eight / after that":
            // clock, duration or sequence (converse11/13).
            if (parseWordNumber(n1) || inList2(n1, kClockAfter) ||
                inList2(n2, kClockAfter))
                continue;
            if (n1.empty()) continue;
            hits.push_back({w, false}); continue;
        }
    }
    if (hits.empty() && vagueForm.empty()) return r;

    if (!vagueForm.empty()) {
        // A vague trigger gates with an imperative; alone it
        // still states no event to wait for, so it gates too
        // rather than delaying on an unstated event.
        add(TempKind::VagueTrigger, vagueForm,
            {"no event stated", "when, exactly?"}, false, true);
        // The vague marker subsumes its own temporal marker.
        hits.clear();
    }
    for (const Hit& h : hits) {
        if (!imperative && copula) {
            add(TempKind::TemporalStatement, h.form,
                {"description of a past or ongoing scene"},
                false, false);
        } else if (!imperative) {
            // Sole clause awaiting its main clause: delay,
            // reported under its own kind, unresolved.
            add(h.bounded ? TempKind::BoundedWhile
                          : TempKind::EventTrigger,
                h.form, {"awaiting main clause"}, false, false);
        } else if (h.bounded) {
            add(TempKind::BoundedWhile, h.form,
                {"hold bounded by stated event"}, true, false);
        } else if (nowWord) {
            add(TempKind::EventTrigger, h.form,
                {"at the stated event", "right now"}, false, true);
        } else {
            add(TempKind::EventTrigger, h.form,
                {"at the stated event, not now"}, true, false);
        }
    }

    for (const auto& f : r.findings) {
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        if (f.ambiguous) r.ambiguous = true;
        if (f.kind == TempKind::TemporalStatement) r.withhold = true;
        if (f.kind == TempKind::EventTrigger && !f.ambiguous)
            r.delay = true;
        if (!imperative && !copula &&
            f.kind != TempKind::VagueTrigger)
            r.delay = true;  // sole clause, main clause missing
    }
    if (r.ambiguous) r.needsClarification = true;
    r.confidence = r.ambiguous ? 0.85 : 0.9;
    r.reason = r.needsClarification
        ? "temporal clause: which event, or now vs at the event?"
        : r.delay ? "temporal clause: event trigger or main clause awaited"
        : r.withhold ? "temporal statement, no instruction stated"
                     : "temporal bound settled by stated event";
    return r;
}

}  // namespace lumen::converse24

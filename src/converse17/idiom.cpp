// converse17: utils + idioms / fixed expressions
// ("a manetta" / "a occhio" / "in bocca al lupo").
#include "lumen/converse17/converse17.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>

namespace lumen::converse17 {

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

namespace {

struct IdiomDef {
    const char* phrase;
    IdiomKind kind;
    const char* meaning;
    // LiteralOrFigurative only: cue phrases picking each side.
    std::vector<const char*> literalCues;
    std::vector<const char*> figurativeCues;
};

// Longest phrases first within each kind so "in quattro e
// quattr'otto" wins over any inner match; matching is on word
// boundaries and consumed spans never match twice.
const std::vector<IdiomDef>& idiomTable() {
    static const std::vector<IdiomDef> kTable = {
        {"in quattro e quattr'otto", IdiomKind::Urgency,
         "very quickly, right away", {}, {}},
        {"in bocca al lupo", IdiomKind::Ritual,
         "good luck (theatre ritual greeting)", {}, {}},
        {"dietro le quinte", IdiomKind::LiteralOrFigurative,
         "behind the scenes",
         {"del palco", "sul palco", "del teatro", "fisiche"},
         {"della trattativa", "della decisione", "del progetto",
          "politiche"}},
        {"sotto i riflettori", IdiomKind::LiteralOrFigurative,
         "in the spotlight",
         {"sul palco", "in scena", "del palco"},
         {"dei media", "della stampa", "dell'opinione pubblica"}},
        {"colpo di scena", IdiomKind::LiteralOrFigurative,
         "plot twist / sudden change",
         {"in scena", "sul palco", "del copione"},
         {"nella trattativa", "politico", "inaspettato"}},
        {"dare una mano", IdiomKind::Figurative, "to help", {}, {}},
        {"dammi una mano", IdiomKind::Figurative, "help me", {}, {}},
        {"give me a hand", IdiomKind::Figurative, "help me", {}, {}},
        {"give a hand", IdiomKind::Figurative, "to help", {}, {}},
        {"acqua in bocca", IdiomKind::Secrecy,
         "keep it secret, do not repeat", {}, {}},
        {"keep it under your hat", IdiomKind::Secrecy,
         "keep it secret, do not repeat", {}, {}},
        {"break a leg", IdiomKind::Ritual,
         "good luck (theatre ritual greeting)", {}, {}},
        {"a tutto gas", IdiomKind::Intensity, "at full power", {}, {}},
        {"a tutta birra", IdiomKind::Intensity, "at full power", {}, {}},
        {"full blast", IdiomKind::Intensity, "at full power", {}, {}},
        {"flat out", IdiomKind::Intensity, "at full power", {}, {}},
        {"a manetta", IdiomKind::Intensity, "at maximum", {}, {}},
        {"a palla", IdiomKind::Intensity, "at maximum", {}, {}},
        {"a chiodo", IdiomKind::Intensity, "at maximum", {}, {}},
        {"a occhio", IdiomKind::Approximation,
         "by eye, approximately", {}, {}},
        {"a spanne", IdiomKind::Approximation,
         "roughly, approximately", {}, {}},
        {"by eye", IdiomKind::Approximation,
         "by eye, approximately", {}, {}},
        {"in un lampo", IdiomKind::Urgency, "in a flash", {}, {}},
        {"in a flash", IdiomKind::Urgency, "in a flash", {}, {}},
        {"al volo", IdiomKind::Urgency, "on the fly, quickly", {}, {}},
        {"di corsa", IdiomKind::Urgency, "in a hurry", {}, {}},
        {"right away", IdiomKind::Urgency, "immediately", {}, {}},
        {"in prima fila", IdiomKind::LiteralOrFigurative,
         "in the front row / at the forefront",
         {"della platea", "dei posti", "a sedere"},
         {"nella lotta", "tra i sostenitori", "del movimento"}},
    };
    return kTable;
}

// First explicit numeric value in the utterance (digits, % or a
// word number above the article-like uno/una/un/one), if any.
std::optional<double> numericAnchor(const std::vector<std::string>& words) {
    for (std::string w : words) {
        if (!w.empty() && w.back() == '%') w.pop_back();
        if (!w.empty() && std::isdigit(static_cast<unsigned char>(w[0]))) {
            std::string s = w;
            std::replace(s.begin(), s.end(), ',', '.');
            try {
                std::size_t used = 0;
                double v = std::stod(s, &used);
                if (used == s.size()) return v;
            } catch (...) {
            }
            continue;
        }
        if (auto n = parseWordNumber(w); n && (*n > 1 || *n == 0))
            return static_cast<double>(*n);
    }
    return std::nullopt;
}

int severity(IdiomKind k) {
    switch (k) {
        case IdiomKind::None: return 0;
        case IdiomKind::Figurative: return 1;
        case IdiomKind::Urgency: return 2;
        case IdiomKind::Ritual: return 3;
        case IdiomKind::Secrecy: return 4;
        case IdiomKind::Intensity: return 5;
        case IdiomKind::Approximation: return 6;
        case IdiomKind::LiteralOrFigurative: return 7;
    }
    return 0;
}

}  // namespace

IdiomReport analyzeIdioms(const std::string& text) {
    IdiomReport out;
    const std::string folded = foldText(text);
    if (trim(folded).empty()) {
        out.reason = "empty utterance";
        return out;
    }
    const auto words = splitWords(folded);
    const auto anchor = numericAnchor(words);

    // Consumed character spans, so a shorter idiom inside a
    // longer matched one is never reported twice.
    std::vector<std::pair<std::size_t, std::size_t>> consumed;
    auto overlaps = [&](std::size_t b, std::size_t e) {
        for (auto& [cb, ce] : consumed)
            if (b < ce && cb < e) return true;
        return false;
    };

    for (const IdiomDef& def : idiomTable()) {
        const std::string phrase = def.phrase;
        std::size_t pos = 0;
        while ((pos = folded.find(phrase, pos)) != std::string::npos) {
            const std::size_t end = pos + phrase.size();
            const bool leftOk = pos == 0 ||
                !std::isalnum(static_cast<unsigned char>(folded[pos - 1]));
            const bool rightOk = end >= folded.size() ||
                !std::isalnum(static_cast<unsigned char>(folded[end]));
            if (!leftOk || !rightOk || overlaps(pos, end)) {
                ++pos;
                continue;
            }
            consumed.push_back({pos, end});
            IdiomFinding f;
            f.phrase = phrase;
            f.kind = def.kind;
            f.meaning = def.meaning;
            switch (def.kind) {
                case IdiomKind::Intensity:
                case IdiomKind::Approximation:
                    // The figure states no level/value; only an
                    // explicit numeric anchor in the same
                    // utterance settles what to apply.
                    f.anchor = anchor;
                    f.resolved = anchor.has_value();
                    f.ambiguous = !anchor.has_value();
                    break;
                case IdiomKind::LiteralOrFigurative: {
                    bool literal = false, figurative = false;
                    for (const char* c : def.literalCues)
                        if (containsPhrase(folded, c)) literal = true;
                    for (const char* c : def.figurativeCues)
                        if (containsPhrase(folded, c)) figurative = true;
                    f.resolved = literal != figurative;
                    f.ambiguous = !f.resolved;
                    if (literal && !figurative)
                        f.meaning += " (literal, per stated cue)";
                    if (figurative && !literal)
                        f.meaning += " (figurative, per stated cue)";
                    break;
                }
                case IdiomKind::Figurative:
                case IdiomKind::Urgency:
                case IdiomKind::Ritual:
                case IdiomKind::Secrecy:
                    f.resolved = true;
                    break;
                case IdiomKind::None:
                    break;
            }
            out.findings.push_back(f);
            pos = end;
        }
    }

    if (out.findings.empty()) {
        out.confidence = 0.9;
        out.reason = "no idiom or fixed expression stated";
        return out;
    }
    for (const IdiomFinding& f : out.findings) {
        if (severity(f.kind) > severity(out.kind)) out.kind = f.kind;
        if (f.kind == IdiomKind::Urgency) out.urgencyImplied = true;
        if (f.kind == IdiomKind::Ritual || f.kind == IdiomKind::Secrecy)
            out.withhold = true;
        if (f.ambiguous) out.ambiguous = true;
    }
    out.needsClarification = out.ambiguous;
    out.confidence = out.ambiguous ? 0.45 : 0.9;
    if (out.ambiguous)
        out.reason = "idiom states no exact level/value, or is live "
                     "both literally and figuratively: clarify";
    else if (out.withhold)
        out.reason = "ritual greeting or secrecy idiom: withhold, "
                     "do not treat as an instruction";
    else if (out.urgencyImplied)
        out.reason = "urgency implied by idiom; no deadline stated, "
                     "none may be invented";
    else
        out.reason = "idiom recognised figuratively; nothing literal "
                     "to apply";
    return out;
}

}  // namespace lumen::converse17

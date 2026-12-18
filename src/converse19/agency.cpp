// converse19: utils + agency/voice (agentless passive, impersonal
// and anticausative "si", fare/lasciare, hortative, ci/ne).
#include "lumen/converse19/converse19.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <utility>

namespace lumen::converse19 {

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

bool inList(const std::string& w, const char* const* list, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) if (w == list[i]) return true;
    return false;
}
template <std::size_t N>
bool inList(const std::string& w, const char* const (&list)[N]) {
    return inList(w, list, N);
}

const char* const kImperative[] = {
    "accendi","spegni","alza","abbassa","metti","porta","chiudi","apri",
    "riporta","riportala","accendila","accendilo","spegnila","spegnilo","alzala",
    "abbassala","mettila","mettilo","turn","set","raise","lower","dim",
    "bring","switch","open","close"};
const char* const kInfinitive[] = {
    "accendere","spegnere","alzare","abbassare","mettere","portare",
    "chiudere","aprire"};
const char* const kBaseVerb[] = {
    "turn","set","raise","lower","dim","switch","bring","open","close"};
const char* const kParticiple[] = {
    "accesa","acceso","accese","accesi","spenta","spento","spente",
    "spenti","abbassata","abbassato","abbassate","abbassati","alzata",
    "alzato","alzate","alzati","chiusa","chiuso","aperta","aperto",
    "dimmed","raised","lowered","turned","switched","opened","closed"};
const char* const kPresentSi[] = {
    "accende","spegne","alza","abbassa","mette","usa","vede","sente",
    "fa","va","dice","chiude","apre","prega"};
const char* const kFixture[] = {
    "luce","luci","wash","spot","beam","strobo","par","led","proiettore",
    "proiettori","scena","fixture","fixtures","light","lights","console",
    "lampada","lampade","sipario"};
const char* const kRole[] = {
    "tecnico","operatore","regista","fonico","elettricista","lui","lei",
    "me","te","noi","voi","loro","him","her","them","technician",
    "operator","qualcuno","someone","somebody"};
const char* const kHortative[] = {
    "accendiamo","spegniamo","alziamo","abbassiamo","mettiamo",
    "chiudiamo","apriamo"};
const char* const kStateWord[] = {
    "acceso","accesa","accese","accesi","spento","spenta","spente",
    "spenti","cosi","on","off","as"};

// A person is a role/pronoun word, or a capitalised token in the
// original text that is not sentence-initial (a name). Folded and
// original token lists align: folding never splits or merges words.
bool isPerson(const std::vector<std::string>& folded,
              const std::vector<std::string>& orig, std::size_t i) {
    if (i >= folded.size()) return false;
    if (inList(folded[i], kRole)) return true;
    if (i == 0 || i >= orig.size() || orig[i].empty()) return false;
    unsigned char c = static_cast<unsigned char>(orig[i][0]);
    return c >= 'A' && c <= 'Z';
}

int severity(AgencyKind k) {
    if (k == AgencyKind::None) return 0;
    switch (k) {
        case AgencyKind::CausativeNoAgent: return 9;
        case AgencyKind::ImpersonalSi: return 8;
        case AgencyKind::Hortative: return 7;
        case AgencyKind::PartitiveNe: return 6;
        case AgencyKind::Permissive: return 5;
        case AgencyKind::AgentlessPassive: return 4;
        case AgencyKind::Anticausative: return 3;
        case AgencyKind::Existential: return 2;
        default: return 1;
    }
}

// Original-case tokens aligned with folded tokens: UTF-8 bytes
// count as word characters so an accented word ("è") does not
// shift the alignment the way splitWords would.
std::vector<std::string> origWords(const std::string& text) {
    std::vector<std::string> out;
    std::string cur;
    for (char ch : text) {
        unsigned char c = static_cast<unsigned char>(ch);
        if (std::isalnum(c) || c >= 0x80 || ch == '\'') cur += ch;
        else if (!cur.empty()) { out.push_back(cur); cur.clear(); }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

}  // namespace

AgencyReport analyzeAgency(const std::string& text) {
    AgencyReport r;
    std::string folded = foldText(text);
    std::vector<std::string> w = splitWords(folded);
    for (auto& tok : w)  // "secco:" -> "secco"
        while (tok.size() > 1 && tok.back() == ':') tok.pop_back();
    std::vector<std::string> orig = origWords(text);
    if (w.empty()) return r;

    bool hasImperative = false;
    for (const auto& t : w) if (inList(t, kImperative)) hasImperative = true;

    auto push = [&](AgencyFinding f) {
        if (f.ambiguous) r.ambiguous = true;
        r.findings.push_back(std::move(f));
    };
    auto join = [&](std::size_t a, std::size_t b) {  // words [a,b)
        std::string s;
        for (std::size_t i = a; i < b && i < w.size(); ++i) {
            if (!s.empty()) s += ' ';
            s += w[i];
        }
        return s;
    };

    for (std::size_t i = 0; i < w.size(); ++i) {
        const std::string& t = w[i];

        // ---- formal request: "si prega di ..."
        if (t == "si" && i + 1 < w.size() && w[i + 1] == "prega") {
            AgencyFinding f;
            f.form = "si prega"; f.kind = AgencyKind::FormalRequest;
            f.resolved = true;
            push(f); ++i; continue;
        }

        // ---- anticausative past: "si e' spenta" (also after a noun)
        if (t == "si" && i + 2 < w.size() && w[i + 1] == "e" &&
            inList(w[i + 2], kParticiple)) {
            AgencyFinding f;
            f.form = join(i, i + 3); f.kind = AgencyKind::Anticausative;
            f.soleContent = !hasImperative;
            if (i + 4 < w.size() && w[i + 3] == "da" &&
                (w[i + 4] == "sola" || w[i + 4] == "solo")) {
                f.agent = "self"; f.resolved = true;
            }
            if (f.soleContent) r.withhold = true;
            push(f); i += 2; continue;
        }

        // ---- "si" + present: impersonal (bare) vs middle (noun before)
        if (t == "si" && i + 1 < w.size() && inList(w[i + 1], kPresentSi)) {
            bool nounBefore = i > 0 && inList(w[i - 1], kFixture);
            AgencyFinding f;
            f.form = join(i, i + 2);
            if (nounBefore) {  // "la luce si accende alle 20"
                f.kind = AgencyKind::Anticausative;
                f.soleContent = !hasImperative;
                if (f.soleContent) r.withhold = true;
            } else if (w[i + 1] == "dice") {  // hearsay report
                f.kind = AgencyKind::ImpersonalSi;
                f.soleContent = !hasImperative;
                f.resolved = true;
                if (f.soleContent) r.withhold = true;
            } else {  // bare "si accende il wash": statement or order?
                f.kind = AgencyKind::ImpersonalSi;
                f.ambiguous = true;
            }
            push(f); ++i; continue;
        }

        // ---- passive: aux + participle, optional da/by agent
        {
            std::size_t part = w.size();
            if ((t == "e" || t == "sono") && i + 2 < w.size() &&
                (w[i + 1] == "stata" || w[i + 1] == "stato" ||
                 w[i + 1] == "state" || w[i + 1] == "stati") &&
                inList(w[i + 2], kParticiple))
                part = i + 2;
            else if ((t == "fu" || t == "viene" || t == "venne" ||
                      t == "was" || t == "were" || t == "been") &&
                     i + 1 < w.size() && inList(w[i + 1], kParticiple))
                part = i + 1;
            if (part < w.size()) {
                AgencyFinding f;
                f.form = join(i, part + 1);
                f.soleContent = !hasImperative;
                std::size_t j = part + 1;
                // skip a short adverbial ("abbassata ieri da Marco")
                if (j < w.size() && (w[j] == "ieri" || w[j] == "yesterday" ||
                                     w[j] == "prima" || w[j] == "appena"))
                    ++j;
                bool agentPrep = j < w.size() &&
                    (w[j] == "da" || w[j] == "dal" || w[j] == "dalla" ||
                     w[j] == "dai" || w[j] == "dagli" || w[j] == "dalle" ||
                     w[j] == "by");
                if (agentPrep && j + 1 < w.size() &&
                    (w[j + 1] == "sola" || w[j + 1] == "solo" ||
                     w[j + 1] == "itself")) {
                    f.kind = AgencyKind::PassiveWithAgent;
                    f.agent = "self"; f.resolved = true;
                } else if (agentPrep &&
                           isPerson(w, orig, j + 1 < w.size() ? j + 1 : j) &&
                           j + 1 < w.size()) {
                    f.kind = AgencyKind::PassiveWithAgent;
                    f.agent = w[j + 1]; f.resolved = true;
                } else if (agentPrep && j + 1 < w.size() &&
                           (w[j] == "dal" || w[j] == "dalla" ||
                            w[j] == "dagli" || w[j] == "dalle") &&
                           inList(w[j + 1], kRole)) {
                    f.kind = AgencyKind::PassiveWithAgent;
                    f.agent = w[j + 1]; f.resolved = true;
                } else {
                    f.kind = AgencyKind::AgentlessPassive;
                }
                if (f.soleContent) r.withhold = true;
                push(f); i = part; continue;
            }
        }

        // ---- causative fare + infinitive
        if ((t == "fai" || t == "fa" || t == "fate") &&
            i + 1 < w.size() && inList(w[i + 1], kInfinitive)) {
            AgencyFinding f;
            f.form = join(i, i + 2);
            for (std::size_t j = i + 2; j < w.size(); ++j) {
                if ((w[j] == "a" || w[j] == "ad" || w[j] == "al" ||
                     w[j] == "alla" || w[j] == "ai" || w[j] == "agli" ||
                     w[j] == "alle") &&
                    j + 1 < w.size() && isPerson(w, orig, j + 1)) {
                    f.agent = w[j + 1]; break;
                }
                if (w[j] == "tu" || (w[j] == "da" && j + 1 < w.size() &&
                                     w[j + 1] == "te")) {
                    f.agent = "addressee"; break;
                }
            }
            f.resolved = !f.agent.empty();
            f.kind = f.resolved ? AgencyKind::CausativeWithAgent
                                : AgencyKind::CausativeNoAgent;
            f.ambiguous = !f.resolved;
            push(f); ++i; continue;
        }
        // EN causative: "have Marco turn ..." / "have it dimmed"
        if ((t == "have" || t == "get") && i + 2 < w.size() &&
            isPerson(w, orig, i + 1) && inList(w[i + 2], kBaseVerb)) {
            AgencyFinding f;
            f.form = join(i, i + 3);
            f.kind = AgencyKind::CausativeWithAgent;
            f.agent = w[i + 1]; f.resolved = true;
            push(f); i += 2; continue;
        }
        if (t == "have" && i + 2 < w.size() &&
            (w[i + 1] == "it" || w[i + 1] == "them") &&
            inList(w[i + 2], kParticiple)) {
            AgencyFinding f;
            f.form = join(i, i + 3);
            f.kind = AgencyKind::CausativeNoAgent;
            f.ambiguous = true;
            push(f); i += 2; continue;
        }

        // ---- lasciare: leave-as-is vs permissive
        if (t == "lascia" || t == "lasciate" || t == "leave") {
            AgencyFinding f;
            f.form = t;
            if (i + 1 < w.size() && w[i + 1] == "che") {
                f.kind = AgencyKind::Permissive; f.resolved = true;
                if (i + 2 < w.size() && isPerson(w, orig, i + 2))
                    f.agent = w[i + 2];
                push(f); continue;
            }
            // object words may intervene: "lascia il wash acceso"
            bool state = false, infinitive = false;
            std::size_t infAt = w.size();
            for (std::size_t j = i + 1; j < w.size() && j <= i + 4; ++j) {
                if (inList(w[j], kStateWord)) state = true;
                if (inList(w[j], kInfinitive)) { infinitive = true; infAt = j; }
                if (w[j] == "com'e" || w[j] == "cosi") state = true;
            }
            if (state && !infinitive) {
                f.kind = AgencyKind::LeaveAsIs; f.resolved = true;
                push(f); continue;
            }
            if (infinitive) {
                f.kind = AgencyKind::Permissive;
                f.form = join(i, infAt + 1);
                for (std::size_t j = infAt + 1; j < w.size(); ++j)
                    if (isPerson(w, orig, j)) { f.agent = w[j]; break; }
                f.resolved = !f.agent.empty();
                f.ambiguous = !f.resolved;
                push(f); i = infAt; continue;
            }
            continue;
        }
        if (t == "let" && i + 2 < w.size() && isPerson(w, orig, i + 1) &&
            inList(w[i + 2], kBaseVerb)) {
            AgencyFinding f;
            f.form = join(i, i + 3);
            f.kind = AgencyKind::Permissive;
            f.agent = w[i + 1]; f.resolved = true;
            push(f); i += 2; continue;
        }

        // ---- hortative
        bool hort = inList(t, kHortative) ||
            (t == "andiamo" && i + 2 < w.size() &&
             (w[i + 1] == "a" || w[i + 1] == "ad") &&
             inList(w[i + 2], kInfinitive)) ||
            ((t == "let's" || (t == "let" && i + 1 < w.size() &&
                               w[i + 1] == "us")) &&
             i + (t == "let" ? 2 : 1) < w.size() &&
             inList(w[i + (t == "let" ? 2 : 1)], kBaseVerb));
        if (hort) {
            AgencyFinding f;
            f.form = t;
            bool ours = false, joint = false;
            for (std::size_t j = 0; j < w.size(); ++j) {
                if (w[j] == "noi" && j != i) ours = true;
                if (w[j] == "insieme" || w[j] == "together") joint = true;
            }
            if (joint) {
                f.kind = AgencyKind::Hortative; f.resolved = true;
                f.agent = "joint";
            } else if (ours) {
                f.kind = AgencyKind::HortativeOurs; f.resolved = true;
                f.agent = "speakers"; f.soleContent = true;
                r.withhold = true;
            } else {
                f.kind = AgencyKind::Hortative; f.ambiguous = true;
            }
            push(f); continue;
        }

        // ---- existential ci / there is
        if (t == "c'e" || (t == "ci" && i + 1 < w.size() &&
                           w[i + 1] == "sono") ||
            (t == "there" && i + 1 < w.size() &&
             (w[i + 1] == "is" || w[i + 1] == "are"))) {
            AgencyFinding f;
            f.form = (t == "c'e") ? t : join(i, i + 2);
            f.kind = AgencyKind::Existential;
            f.soleContent = !hasImperative;
            f.resolved = true;
            if (f.soleContent) r.withhold = true;
            push(f); continue;
        }

        // ---- partitive ne + verb + count
        if (t == "ne" && i + 2 < w.size() &&
            inList(w[i + 1], kImperative)) {
            auto n = parseWordNumber(w[i + 2]);
            if (n && w[i + 2] != "un" && w[i + 2] != "una" &&
                w[i + 2] != "uno" && w[i + 2] != "one") {
                AgencyFinding f;
                f.form = join(i, i + 3);
                f.kind = AgencyKind::PartitiveNe;
                for (std::size_t j = 0; j + 1 < w.size(); ++j)
                    if (w[j] == "di" && inList(w[j + 1], kFixture))
                        f.resolved = true;
                f.ambiguous = !f.resolved;
                push(f); i += 2; continue;
            }
        }
    }

    for (const auto& f : r.findings)
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
    r.needsClarification = r.ambiguous;
    r.confidence = r.findings.empty() ? 0.0 : 0.9;
    if (r.needsClarification)
        r.reason = "agency: who acts / which set is unstated";
    else if (r.withhold)
        r.reason = "agency: statement or speakers' own job, no instruction";
    else if (!r.findings.empty())
        r.reason = "agency stated or construction clear";
    return r;
}

}  // namespace lumen::converse19

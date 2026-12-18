// converse19: syntactic attachment & modifier scope
// ("la luce con il telefono", "la luce della scena che e' rotta",
// "luci rosse e blu", "piu' forte di Marco").
#include "lumen/converse19/converse19.hpp"

#include <cctype>
#include <utility>

namespace lumen::converse19 {
namespace {

template <std::size_t N>
bool inList(const std::string& w, const char* const (&list)[N]) {
    for (std::size_t i = 0; i < N; ++i) if (w == list[i]) return true;
    return false;
}

const char* const kFixture[] = {
    "luce","luci","wash","spot","beam","strobo","par","led","proiettore",
    "proiettori","lampada","lampade","fixture","fixtures","light","lights"};
const char* const kTool[] = {
    "telefono","tablet","console","telecomando","app","phone",
    "controller","remote","computer","pc"};
const char* const kVerb[] = {
    "accendi","spegni","alza","abbassa","metti","porta","chiudi","apri",
    "turn","set","raise","lower","dim","bring","switch"};
const char* const kRole[] = {
    "tecnico","operatore","regista","fonico","lui","lei","technician",
    "operator","him","her"};
const char* const kEvent[] = {
    "spettacolo","scena","concerto","show","prova","serata","finale",
    "apertura","chiusura"};
const char* const kColor[] = {
    "rossa","rosse","rosso","rossi","blu","verde","verdi","gialla",
    "gialle","bianca","bianche","bianco","calda","calde","fredda",
    "fredde","viola","arancione","red","blue","green","white","warm",
    "cool","yellow","purple"};
const char* const kPreAdj[] = {
    "vecchie","vecchia","vecchi","nuove","nuova","nuovi","grandi",
    "piccole","piccola","altre","altra","old","new","big","small"};
// Noun gender for relative-clause agreement: 'f', 'm', or 0 unknown.
char nounGender(const std::string& w) {
    static const char* const kFem[] = {
        "luce","luci","scena","console","lampada","lampade","americana",
        "barra","torre"};
    static const char* const kMasc[] = {
        "wash","spot","palco","proiettore","proiettori","beam","strobo",
        "par","led","sipario","traliccio","fixture"};
    if (inList(w, kFem)) return 'f';
    if (inList(w, kMasc)) return 'm';
    return 0;
}
bool isPerson(const std::vector<std::string>& folded,
              const std::vector<std::string>& orig, std::size_t i) {
    if (i >= folded.size()) return false;
    if (inList(folded[i], kRole)) return true;
    if (i == 0 || i >= orig.size() || orig[i].empty()) return false;
    unsigned char c = static_cast<unsigned char>(orig[i][0]);
    return c >= 'A' && c <= 'Z';
}
// Was there a comma in the original text just before word i?
// splitWords strips commas, so re-scan: count words in the
// original up to each comma. Approximation: a comma anywhere
// before the folded phrase position settles attachment only if
// it directly precedes the marker word in the raw text.
bool commaBefore(const std::string& raw, const std::string& marker) {
    std::string folded = foldText(raw);
    std::size_t pos = 0;
    while ((pos = folded.find(marker, pos)) != std::string::npos) {
        bool leftOk = pos == 0 ||
            !std::isalnum(static_cast<unsigned char>(folded[pos - 1]));
        std::size_t end = pos + marker.size();
        bool rightOk = end >= folded.size() ||
            !std::isalnum(static_cast<unsigned char>(folded[end]));
        if (leftOk && rightOk) {
            std::size_t k = pos;
            while (k > 0 && folded[k - 1] == ' ') --k;
            return k > 0 && folded[k - 1] == ',';
        }
        ++pos;
    }
    return false;
}

int severity(AttachKind k) {
    if (k == AttachKind::None) return 0;
    switch (k) {
        case AttachKind::RelativeClause: return 5;
        case AttachKind::PpInstrument: return 4;
        case AttachKind::ModifierScope: return 3;
        case AttachKind::ComparativeEllipsis: return 2;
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

AttachReport analyzeAttachment(const std::string& text) {
    AttachReport r;
    std::string folded = foldText(text);
    std::vector<std::string> w = splitWords(folded);
    for (auto& tok : w)  // "secco:" -> "secco"
        while (tok.size() > 1 && tok.back() == ':') tok.pop_back();
    std::vector<std::string> orig = origWords(text);
    if (w.empty()) return r;

    auto push = [&](AttachFinding f) {
        if (f.ambiguous) r.ambiguous = true;
        r.findings.push_back(std::move(f));
    };
    auto join = [&](std::size_t a, std::size_t b) {
        std::string s;
        for (std::size_t i = a; i < b && i < w.size(); ++i) {
            if (!s.empty()) s += ' ';
            s += w[i];
        }
        return s;
    };
    auto hasVerbBefore = [&](std::size_t at) {
        for (std::size_t j = 0; j < at; ++j)
            if (inList(w[j], kVerb)) return true;
        return false;
    };

    for (std::size_t i = 0; i < w.size(); ++i) {
        const std::string& t = w[i];

        // ---- PP instrument: fixture + con/with + tool, verb before
        if (inList(t, kFixture) && i + 3 < w.size() &&
            (w[i + 1] == "con" || w[i + 1] == "with") &&
            (w[i + 2] == "il" || w[i + 2] == "la" || w[i + 2] == "lo" ||
             w[i + 2] == "the" || w[i + 2] == "un" || w[i + 2] == "una") &&
            inList(w[i + 3], kTool) && hasVerbBefore(i)) {
            AttachFinding f;
            f.form = join(i, i + 4);
            f.kind = AttachKind::PpInstrument;
            f.readings = {"instrument of the verb",
                          "attribute of the fixture"};
            f.resolved = commaBefore(text, w[i + 1]);
            f.ambiguous = !f.resolved;
            push(f); i += 3; continue;
        }
        // fronted tool phrase / usando: resolved instrument
        if ((t == "usando" || t == "using") && i + 2 < w.size() &&
            inList(w[i + 2], kTool)) {
            AttachFinding f;
            f.form = join(i, i + 3);
            f.kind = AttachKind::PpInstrument;
            f.readings = {"instrument of the verb"};
            f.resolved = true;
            push(f); i += 2; continue;
        }
        if (i == 0 && (t == "con" || t == "with") && w.size() > 3 &&
            inList(w[2], kTool)) {
            AttachFinding f;
            f.form = join(0, 3);
            f.kind = AttachKind::PpInstrument;
            f.readings = {"instrument of the verb"};
            f.resolved = true;
            push(f); i += 2; continue;
        }

        // ---- PP beneficiary: fixture + per/for + person
        if (inList(t, kFixture) && i + 2 < w.size() &&
            (w[i + 1] == "per" || w[i + 1] == "for") &&
            isPerson(w, orig, i + 2)) {
            AttachFinding f;
            f.form = join(i, i + 3);
            f.kind = AttachKind::PpBeneficiary;
            f.readings = {"for the person", "on behalf of the person",
                          "instead of the person's"};
            f.ambiguous = true;
            push(f); i += 2; continue;
        }
        if (inList(t, kFixture) && i + 2 < w.size() &&
            (w[i + 1] == "per" || w[i + 1] == "for") &&
            (inList(w[i + 2], kEvent) ||
             (i + 3 < w.size() && inList(w[i + 3], kEvent)))) {
            AttachFinding f;
            f.form = join(i, i + 3);
            f.kind = AttachKind::PpBeneficiary;
            f.readings = {"purpose"};
            f.resolved = true;
            push(f); i += 2; continue;
        }

        // ---- PP source: fixture + da/from + person
        if (inList(t, kFixture) && i + 2 < w.size() &&
            (w[i + 1] == "da" || w[i + 1] == "from") &&
            isPerson(w, orig, i + 2) && hasVerbBefore(i)) {
            AttachFinding f;
            f.form = join(i, i + 3);
            f.kind = AttachKind::PpSource;
            f.readings = {"from the person's position",
                          "the person's fixture"};
            f.ambiguous = true;
            push(f); i += 2; continue;
        }

        // ---- relative clause: noun1 + di/del.. + noun2 + che/that
        if (nounGender(t) != 0 && i + 4 < w.size() &&
            (w[i + 1] == "di" || w[i + 1] == "del" || w[i + 1] == "della" ||
             w[i + 1] == "delle" || w[i + 1] == "dei" ||
             w[i + 1] == "of") &&
            nounGender(w[i + 2]) != 0 &&
            (w[i + 3] == "che" || w[i + 3] == "that" ||
             w[i + 3] == "which")) {
            AttachFinding f;
            f.form = join(i, i + 4);
            f.kind = AttachKind::RelativeClause;
            f.readings = {"clause about " + t,
                          "clause about " + w[i + 2]};
            // Gender agreement on a following participle/adjective
            // ("che e' rotta/rotto") fits only one candidate.
            char g1 = nounGender(t), g2 = nounGender(w[i + 2]);
            // Only known gendered participles/adjectives count as
            // agreement evidence; a verb ("che lampeggia") does not.
            static const char* const kFemAdj[] = {
                "rotta","accesa","spenta","nuova","vecchia","alta",
                "bassa","chiusa","aperta","rossa","bianca"};
            static const char* const kMascAdj[] = {
                "rotto","acceso","spento","nuovo","vecchio","alto",
                "basso","chiuso","aperto","rosso","bianco"};
            char agree = 0;
            for (std::size_t j = i + 4; j < w.size() && j <= i + 6; ++j) {
                if (inList(w[j], kFemAdj)) agree = 'f';
                else if (inList(w[j], kMascAdj)) agree = 'm';
                if (agree) break;
            }
            if (commaBefore(text, w[i + 3]))
                f.resolved = true;  // non-restrictive: head noun
            else if (agree && g1 != g2 && (agree == g1 || agree == g2))
                f.resolved = true;
            f.ambiguous = !f.resolved;
            push(f); i += 3; continue;
        }

        // ---- modifier scope: fixture + colour + e/and + colour
        if (inList(t, kFixture) && i + 3 < w.size() &&
            inList(w[i + 1], kColor) &&
            (w[i + 2] == "e" || w[i + 2] == "and") &&
            inList(w[i + 3], kColor)) {
            AttachFinding f;
            f.form = join(i, i + 4);
            f.kind = AttachKind::ModifierScope;
            f.readings = {"each fixture both colours",
                          "two groups, one colour each"};
            for (const auto& x : w)
                if (x == "ciascuna" || x == "ciascuno" || x == "ognuna" ||
                    x == "ognuno" || x == "each" || x == "meta" ||
                    x == "half")
                    f.resolved = true;
            f.ambiguous = !f.resolved;
            push(f); i += 3; continue;
        }
        // adjective before coordinated nouns: "vecchie luci e wash"
        if (inList(t, kPreAdj) && i + 3 < w.size() &&
            inList(w[i + 1], kFixture) &&
            (w[i + 2] == "e" || w[i + 2] == "and") &&
            inList(w[i + 3], kFixture)) {
            AttachFinding f;
            f.form = join(i, i + 4);
            f.kind = AttachKind::ModifierScope;
            f.readings = {"adjective over both nouns",
                          "adjective over the first noun only"};
            f.ambiguous = true;
            push(f); i += 3; continue;
        }

        // ---- comparative ellipsis: piu'/meno + adj + di + person
        if ((t == "piu" || t == "meno" || t == "more" || t == "less") &&
            i + 3 < w.size() &&
            (w[i + 2] == "di" || w[i + 2] == "del" || w[i + 2] == "than") &&
            isPerson(w, orig, i + 3)) {
            AttachFinding f;
            f.form = join(i, i + 4);
            f.kind = AttachKind::ComparativeEllipsis;
            f.readings = {"than the person is",
                          "than the person's fixture"};
            f.resolved = numericAnchor(folded).has_value();
            f.ambiguous = !f.resolved;
            push(f); i += 3; continue;
        }
    }

    for (const auto& f : r.findings)
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
    r.needsClarification = r.ambiguous;
    r.confidence = r.findings.empty() ? 0.0 : 0.85;
    if (r.needsClarification)
        r.reason = "attachment: phrase/clause/modifier fits two readings";
    else if (!r.findings.empty())
        r.reason = "attachment settled by comma/fronting/agreement/anchor";
    return r;
}

}  // namespace lumen::converse19

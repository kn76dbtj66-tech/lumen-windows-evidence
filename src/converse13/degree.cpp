// converse13: degree semantics (appena / poco / abbastanza /
// molto / troppo). Gradable words are threshold claims, not
// values: "troppo luminoso" says a limit is exceeded without
// naming it, and that missing reference must not be invented.
#include "lumen/converse13/converse13.hpp"

#include <cctype>
#include <set>

namespace lumen::converse13 {
namespace {

std::string stripPunct(std::string t) {
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.back())) &&
           t.back() != '\'')
        t.pop_back();
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.front())))
        t.erase(t.begin());
    return t;
}
bool isQuantityNoun(const std::string& t) {
    // "molti wash" quantifies fixtures; it is not degree.
    static const std::set<std::string> k = {
        "wash","fixture","fixtures","luci","fari","canali","channels",
        "cue","spot","teste","proiettori","lights","gruppi","groups"};
    return k.count(t) != 0;
}

struct Marker {
    const char* phrase;
    DegreeKind kind;
    double intensity;
};
const Marker kMarkers[] = {
    {"appena", DegreeKind::Barely, 0.10},
    {"barely", DegreeKind::Barely, 0.10},
    {"pochissimo", DegreeKind::Barely, 0.05},
    {"pochissima", DegreeKind::Barely, 0.05},
    {"leggermente", DegreeKind::Slight, 0.30},
    {"slightly", DegreeKind::Slight, 0.30},
    {"poco", DegreeKind::Slight, 0.25},
    {"poca", DegreeKind::Slight, 0.25},
    {"a little", DegreeKind::Slight, 0.30},
    {"moderatamente", DegreeKind::Moderate, 0.50},
    {"moderately", DegreeKind::Moderate, 0.50},
    {"abbastanza", DegreeKind::Enough, 0.65},
    {"enough", DegreeKind::Enough, 0.65},
    {"piuttosto", DegreeKind::Much, 0.70},
    {"rather", DegreeKind::Much, 0.70},
    {"molto", DegreeKind::Much, 0.85},
    {"molta", DegreeKind::Much, 0.85},
    {"very", DegreeKind::Much, 0.85},
    {"moltissimo", DegreeKind::Extreme, 0.97},
    {"moltissima", DegreeKind::Extreme, 0.97},
    {"estremamente", DegreeKind::Extreme, 0.95},
    {"extremely", DegreeKind::Extreme, 0.95},
    {"troppo", DegreeKind::Excessive, 1.00},
    {"troppa", DegreeKind::Excessive, 1.00},
    {"eccessivamente", DegreeKind::Excessive, 0.98},
    {"too", DegreeKind::Excessive, 1.00},
    {"insufficiente", DegreeKind::Insufficient, 0.35},
    {"insufficient", DegreeKind::Insufficient, 0.35},
};

}  // namespace

DegreeReport analyzeDegree(const std::string& text) {
    DegreeReport r;
    std::string f = foldText(text);
    auto raw = splitWords(f);
    std::vector<std::string> w;
    for (auto& t : raw) w.push_back(stripPunct(t));
    auto& m = r.markers;

    // Insufficiency phrases first: "non abbastanza" and "troppo
    // poco" must not also fire sufficiency/excess markers.
    bool insuffPhrase =
        containsPhrase(f, "non abbastanza") ||
        containsPhrase(f, "not enough") ||
        containsPhrase(f, "troppo poco") ||
        containsPhrase(f, "troppo poca") ||
        containsPhrase(f, "too little") ||
        containsPhrase(f, "non e' abbastanza") ||
        containsPhrase(f, "non e abbastanza");
    if (insuffPhrase) {
        r.insufficient = true;
        r.needsReference = true;
        m.push_back("non abbastanza/troppo poco");
    }

    std::vector<DegreeKind> kinds;
    double bestIntensity = -1.0;
    DegreeKind bestKind = DegreeKind::None;
    for (const auto& mk : kMarkers) {
        std::string phrase = mk.phrase;
        auto pw = splitWords(phrase);
        for (std::size_t i = 0; i + pw.size() <= w.size(); ++i) {
            bool match = true;
            for (std::size_t k = 0; k < pw.size(); ++k)
                if (w[i + k] != pw[k]) { match = false; break; }
            if (!match) continue;
            std::size_t after = i + pw.size();
            std::string next = after < w.size() ? w[after] : "";
            std::string prev = i > 0 ? w[i - 1] : "";
            // "appena acceso" is recent-past aspect, not degree.
            if (phrase == "appena" &&
                (next == "acceso" || next == "spento" ||
                 next == "fatto" || next == "finito" ||
                 next == "arrivato" || next == "iniziato"))
                continue;
            // Quantity readings are not degree.
            if ((phrase == "molto" || phrase == "molta" ||
                 phrase == "poco" || phrase == "poca") &&
                isQuantityNoun(next))
                continue;
            if (phrase == "too" && next != "" &&
                (next == "much" || next == "many"))
                continue;  // quantity excess, handled as such
            // Consumed by an insufficiency phrase.
            if (insuffPhrase &&
                (phrase == "abbastanza" || phrase == "enough" ||
                 phrase == "troppo" || phrase == "troppa" ||
                 phrase == "poco" || phrase == "poca" ||
                 phrase == "too"))
                continue;
            bool negatedHere =
                prev == "non" || prev == "not" || prev == "no" ||
                (i > 1 && (w[i - 2] == "non" || w[i - 2] == "not"));
            if (negatedHere && mk.kind != DegreeKind::Insufficient) {
                // "non molto luminoso" is a lowered claim, not a
                // strong one; "non troppo" denies excess.
                r.negated = true;
                m.push_back(std::string("non ") + phrase);
                double lowered = mk.intensity * 0.4;
                kinds.push_back(DegreeKind::Moderate);
                if (lowered > bestIntensity) {
                    bestIntensity = lowered;
                    bestKind = DegreeKind::Moderate;
                }
                if (r.attribute.empty() && !next.empty())
                    r.attribute = next;
                continue;
            }
            kinds.push_back(mk.kind);
            m.push_back(phrase);
            if (mk.intensity > bestIntensity) {
                bestIntensity = mk.intensity;
                bestKind = mk.kind;
            }
            if (r.attribute.empty() && !next.empty() &&
                next != "da" && next != "per" && next != "to")
                r.attribute = next;
            break;  // one hit per marker spelling
        }
    }

    auto has = [&](DegreeKind k) {
        for (auto x : kinds) if (x == k) return true;
        return false;
    };
    r.barely = has(DegreeKind::Barely);
    r.excessive = has(DegreeKind::Excessive);
    r.sufficient = has(DegreeKind::Enough) && !r.insufficient;
    r.insufficient = r.insufficient || has(DegreeKind::Insufficient);
    if (r.excessive || r.sufficient || r.insufficient)
        r.needsReference = true;
    // Opposite ends of the scale in one claim conflict; adjacent
    // reinforcement ("molto, moltissimo") does not.
    r.conflicting =
        (r.barely && (r.excessive || has(DegreeKind::Extreme))) ||
        (has(DegreeKind::Slight) && has(DegreeKind::Much) &&
         !r.negated) ||
        (r.excessive && r.insufficient);

    if (r.insufficient && bestKind == DegreeKind::None) {
        r.kind = DegreeKind::Insufficient;
        r.intensity = 0.35;
    } else if (bestKind != DegreeKind::None) {
        r.kind = r.insufficient && !r.excessive
                     ? DegreeKind::Insufficient
                     : bestKind;
        r.intensity = bestIntensity;
        if (r.kind == DegreeKind::Insufficient)
            r.intensity = 0.35;
    }
    return r;
}

}  // namespace lumen::converse13

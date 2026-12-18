// converse12: spatial relations & reference frames. Left/right
// without a frame is mirror-ambiguous (stage left == house
// right); this file flags it instead of silently picking one.
#include "lumen/converse12/converse12.hpp"

#include <cctype>

namespace lumen::converse12 {
namespace {

std::string cleanTok(std::string t) {
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.back())) &&
           t.back() != '\'')
        t.pop_back();
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.front())))
        t.erase(t.begin());
    return t;
}

// Landmark after a relation: skip prepositions/articles, take up
// to two content words ("vicino al wash" -> "wash",
// "sopra la truss" -> "truss", "dietro il fondale" -> "fondale").
std::string landmarkAfter(const std::string& f, std::size_t pos) {
    static const char* kSkip[] = {
        "a", "al", "alla", "allo", "ai", "agli", "alle", "di", "del",
        "della", "dello", "dei", "degli", "delle", "il", "lo", "la",
        "i", "gli", "le", "un", "una", "uno", "the", "to", "of", "from",
        "da", "dal", "dalla", "e'", "e",
    };
    auto words = splitWords(f.substr(pos));
    std::string out;
    int taken = 0;
    for (auto& w0 : words) {
        std::string w = cleanTok(w0);
        if (w.empty()) continue;
        bool skip = false;
        for (const char* s : kSkip) if (w == s) skip = true;
        if (skip && taken == 0) continue;
        if (w == "e" || w == "and" || w == "ma" || w == "but") break;
        if (!out.empty()) out += ' ';
        out += w;
        if (++taken >= 2) break;
        // Stop after one word if the raw token ended a clause.
        if (!w0.empty() && (w0.back() == ',' || w0.back() == '.')) break;
    }
    return out;
}

struct Rule {
    const char* phrase;
    SpatialRel rel;
    bool vague;
};

}  // namespace

SpatialReport analyzeSpatial(const std::string& text) {
    SpatialReport r;
    std::string f = foldText(text);

    // Longest/most specific first; consumed spans are blanked so
    // "a sinistra del palco" does not also fire bare "sinistra".
    static const Rule kRules[] = {
        {"a sinistra del palco", SpatialRel::Left, false},
        {"sinistra del palco", SpatialRel::Left, false},
        {"stage left", SpatialRel::Left, false},
        {"a destra del palco", SpatialRel::Right, false},
        {"destra del palco", SpatialRel::Right, false},
        {"stage right", SpatialRel::Right, false},
        {"sinistra del pubblico", SpatialRel::Left, false},
        {"destra del pubblico", SpatialRel::Right, false},
        {"audience left", SpatialRel::Left, false},
        {"audience right", SpatialRel::Right, false},
        {"house left", SpatialRel::Left, false},
        {"house right", SpatialRel::Right, false},
        {"mia sinistra", SpatialRel::Left, false},
        {"mia destra", SpatialRel::Right, false},
        {"my left", SpatialRel::Left, false},
        {"my right", SpatialRel::Right, false},
        {"alla tua sinistra", SpatialRel::Left, false},
        {"alla tua destra", SpatialRel::Right, false},
        {"in mezzo a", SpatialRel::Between, false},
        {"in mezzo", SpatialRel::Center, false},
        {"al centro", SpatialRel::Center, false},
        {"in centro", SpatialRel::Center, false},
        {"in the middle", SpatialRel::Center, false},
        {"in the center", SpatialRel::Center, false},
        {"in the centre", SpatialRel::Center, false},
        {"ai lati", SpatialRel::Edge, false},
        {"sul bordo", SpatialRel::Edge, false},
        {"at the edge", SpatialRel::Edge, false},
        {"upstage", SpatialRel::Upstage, false},
        {"downstage", SpatialRel::Downstage, false},
        {"in fondo al palco", SpatialRel::Upstage, false},
        {"davanti al palco", SpatialRel::Downstage, false},
        {"sopra", SpatialRel::Above, false},
        {"above", SpatialRel::Above, false},
        {"sotto", SpatialRel::Below, false},
        {"below", SpatialRel::Below, false},
        {"under", SpatialRel::Below, false},
        {"dietro", SpatialRel::Behind, false},
        {"behind", SpatialRel::Behind, false},
        {"davanti", SpatialRel::Front, false},
        {"in front of", SpatialRel::Front, false},
        {"dentro", SpatialRel::Inside, false},
        {"inside", SpatialRel::Inside, false},
        {"fuori", SpatialRel::Outside, false},
        {"outside", SpatialRel::Outside, false},
        {"vicino", SpatialRel::Near, true},
        {"accanto", SpatialRel::Near, true},
        {"next to", SpatialRel::Near, true},
        {"near", SpatialRel::Near, true},
        {"lontano", SpatialRel::Far, true},
        {"far from", SpatialRel::Far, true},
        {"tra", SpatialRel::Between, false},
        {"fra", SpatialRel::Between, false},
        {"between", SpatialRel::Between, false},
        {"a sinistra", SpatialRel::Left, false},
        {"sinistra", SpatialRel::Left, false},
        {"left", SpatialRel::Left, false},
        {"a destra", SpatialRel::Right, false},
        {"destra", SpatialRel::Right, false},
        {"right", SpatialRel::Right, false},
    };

    std::string work = f;
    for (const Rule& rule : kRules) {
        std::string needle = rule.phrase;
        for (std::size_t pos = work.find(needle); pos != std::string::npos;
             pos = work.find(needle, pos + 1)) {
            auto boundary = [](char c) {
                return !std::isalnum(static_cast<unsigned char>(c)) && c != '\'';
            };
            bool left = pos == 0 || boundary(work[pos - 1]);
            std::size_t end = pos + needle.size();
            bool right = end == work.size() || boundary(work[end]);
            if (!left || !right) continue;
            // "fra/tra" as a time preposition ("tra 5 minuti")
            // is temporal, not spatial between-ness.
            if ((needle == "tra" || needle == "fra")) {
                auto rest = splitWords(work.substr(end));
                if (!rest.empty()) {
                    std::string n = cleanTok(rest[0]);
                    if (parseWordNumber(n) || parseDecimal(n)) continue;
                    if (n == "poco" || n == "un" || n == "una") continue;
                }
            }
            // "right now" is temporal, not a direction.
            if (needle == "right" && containsPhrase(work.substr(end), "now") &&
                trim(work.substr(end)).rfind("now", 0) == 0)
                continue;
            SpatialExpr e;
            e.rel = rule.rel;
            e.text = needle;
            e.vague = rule.vague;
            e.landmark = landmarkAfter(f, end);
            // Reference frame.
            if (needle.find("palco") != std::string::npos ||
                needle.rfind("stage", 0) == 0 ||
                e.rel == SpatialRel::Upstage ||
                e.rel == SpatialRel::Downstage)
                e.frame = RefFrame::Stage;
            else if (needle.find("pubblico") != std::string::npos ||
                     needle.rfind("audience", 0) == 0 ||
                     needle.rfind("house", 0) == 0)
                e.frame = RefFrame::Audience;
            else if (needle.find("mia") != std::string::npos ||
                     needle.find("tua") != std::string::npos ||
                     needle.rfind("my ", 0) == 0)
                e.frame = RefFrame::Speaker;
            else if ((e.rel == SpatialRel::Left ||
                      e.rel == SpatialRel::Right) &&
                     !e.landmark.empty() && e.landmark != "palco")
                e.frame = RefFrame::Fixture;
            if ((e.rel == SpatialRel::Left || e.rel == SpatialRel::Right) &&
                e.frame == RefFrame::Unspecified)
                e.ambiguousFrame = true;
            r.items.push_back(e);
            for (std::size_t i = pos; i < end; ++i) work[i] = ' ';
            break;  // one item per rule phrase
        }
    }
    for (auto& e : r.items)
        if (e.ambiguousFrame) {
            r.mirrorAmbiguous = true;
            r.needsFrameClarification = true;
        }
    return r;
}

}  // namespace lumen::converse12

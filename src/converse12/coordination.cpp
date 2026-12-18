// converse12: coordination & exclusion. "A e B" vs "A o B"
// (inclusive or exclusive?) vs "tutti tranne A" vs "A ma non B":
// the item list and the excluded set decide what may change.
#include "lumen/converse12/converse12.hpp"

#include <cctype>

namespace lumen::converse12 {
namespace {

std::string cleanItem(std::string s) {
    s = trim(s);
    while (!s.empty() && (s.back() == '.' || s.back() == '!' ||
                          s.back() == '?' || s.back() == ';' ||
                          s.back() == ','))
        s.pop_back();
    s = trim(s);
    // Strip a leading imperative verb / article from the first
    // item so "alza il wash e lo spot" yields wash / spot.
    static const char* kLead[] = {
        "alza", "abbassa", "accendi", "spegni", "metti", "porta",
        "raise", "lower", "turn", "set", "dim", "il", "lo", "la",
        "i", "gli", "le", "the", "un", "una", "uno", "a", "an",
        "tutti", "tutte", "all", "sia", "ne'", "ne", "either",
        "neither", "o", "or",
    };
    for (;;) {
        auto words = splitWords(s);
        if (words.size() < 2) break;
        bool strip = false;
        for (const char* v : kLead) if (words[0] == v) strip = true;
        if (!strip) break;
        s = trim(s.substr(words[0].size()));
    }
    return s;
}

// Split on a folded separator phrase with word boundaries.
std::vector<std::string> splitOn(const std::string& f,
                                 const std::string& sep) {
    std::vector<std::string> out;
    std::size_t start = 0;
    for (std::size_t pos = f.find(sep, start); pos != std::string::npos;
         pos = f.find(sep, pos + 1)) {
        auto boundary = [](char c) {
            return !std::isalnum(static_cast<unsigned char>(c)) && c != '\'';
        };
        // Punctuation separators (",") sit against the words.
        bool punct = sep.size() == 1 &&
                     std::ispunct(static_cast<unsigned char>(sep[0]));
        bool left = punct || pos == 0 || boundary(f[pos - 1]);
        std::size_t end = pos + sep.size();
        bool right = punct || end == f.size() || boundary(f[end]);
        if (!left || !right) continue;
        out.push_back(f.substr(start, pos - start));
        start = end;
    }
    out.push_back(f.substr(start));
    return out;
}

std::vector<std::string> cleanItems(std::vector<std::string> raw) {
    std::vector<std::string> out;
    for (auto& s : raw) {
        // Comma lists inside a segment: "wash, spot e beam".
        for (auto& part : splitOn(s, ",")) {
            std::string c = cleanItem(part);
            if (!c.empty()) out.push_back(c);
        }
    }
    return out;
}

}  // namespace

CoordReport analyzeCoordination(const std::string& text, double stakes) {
    CoordReport r;
    // Protect the copula "e'" with grave accent: folded it would
    // collide with the conjunction "e" ("il wash e' blu" is not
    // a coordination of wash and blue).
    std::string protectedText = text;
    for (const char* cop : {" \xc3\xa8 ", " \xc3\x88 "}) {
        std::size_t pos = 0;
        while ((pos = protectedText.find(cop, pos)) != std::string::npos) {
            protectedText.replace(pos, 4, " \x01 ");
            pos += 3;
        }
    }
    std::string f = foldText(protectedText);

    // Exclusion first: it scopes over the whole coordination.
    for (const char* sep : {" tranne ", " eccetto ", " except ",
                            " escluso ", " excluding "}) {
        if (f.find(sep) != std::string::npos) {
            auto parts = splitOn(f, trim(sep));
            if (parts.size() >= 2) {
                r.kind = CoordKind::Except;
                r.items = cleanItems({parts[0]});
                for (std::size_t i = 1; i < parts.size(); ++i)
                    for (auto& e : cleanItems({parts[i]}))
                        r.excluded.push_back(e);
                return r;
            }
        }
    }
    for (const char* sep : {" ma non ", " but not ", " pero' non ",
                            " pero non "}) {
        if (f.find(sep) != std::string::npos) {
            auto parts = splitOn(f, trim(sep));
            if (parts.size() >= 2) {
                r.kind = CoordKind::ButNot;
                r.items = cleanItems({parts[0]});
                for (std::size_t i = 1; i < parts.size(); ++i)
                    for (auto& e : cleanItems({parts[i]}))
                        r.excluded.push_back(e);
                return r;
            }
        }
    }
    for (const char* sep : {" invece di ", " instead of ", " al posto di "}) {
        if (f.find(sep) != std::string::npos) {
            auto parts = splitOn(f, trim(sep));
            if (parts.size() >= 2) {
                r.kind = CoordKind::Instead;
                r.items = cleanItems({parts[0]});
                for (std::size_t i = 1; i < parts.size(); ++i)
                    for (auto& e : cleanItems({parts[i]}))
                        r.excluded.push_back(e);
                return r;
            }
        }
    }
    // Neither/nor: both items excluded by negation.
    if (splitOn(f, "ne'").size() >= 3 || splitOn(f, "ne").size() >= 3) {
        r.kind = CoordKind::NeitherNor;
        r.negated = true;
        auto parts = splitOn(f, "ne'").size() >= 3 ? splitOn(f, "ne'")
                                                   : splitOn(f, "ne");
        for (std::size_t i = 1; i < parts.size(); ++i)
            for (auto& e : cleanItems({parts[i]})) r.items.push_back(e);
        r.excluded = r.items;
        return r;
    }
    if (containsPhrase(f, "neither") && containsPhrase(f, "nor")) {
        r.kind = CoordKind::NeitherNor;
        r.negated = true;
        auto after = splitOn(f, "neither");
        if (after.size() >= 2) {
            auto parts = splitOn(after[1], "nor");
            r.items = cleanItems(parts);
            r.excluded = r.items;
        }
        return r;
    }
    // Both/and: explicitly inclusive conjunction.
    if (splitOn(f, "sia").size() >= 3) {
        r.kind = CoordKind::BothAnd;
        auto parts = splitOn(f, "sia");
        for (std::size_t i = 1; i < parts.size(); ++i)
            for (auto& e : cleanItems({parts[i]})) r.items.push_back(e);
        return r;
    }
    if (containsPhrase(f, "both") && containsPhrase(f, "and")) {
        auto after = splitOn(f, "both");
        if (after.size() >= 2) {
            r.kind = CoordKind::BothAnd;
            r.items = cleanItems(splitOn(after[1], "and"));
            return r;
        }
    }
    // Either/or and o...o: explicitly exclusive.
    if (containsPhrase(f, "either") && containsPhrase(f, "or")) {
        auto after = splitOn(f, "either");
        if (after.size() >= 2) {
            r.kind = CoordKind::ExclusiveOr;
            r.exclusive = true;
            r.items = cleanItems(splitOn(after[1], "or"));
            return r;
        }
    }
    {
        auto parts = splitOn(f, "o");
        // "o A o B": a leading empty segment marks the doubling.
        if (parts.size() >= 3 && trim(parts[0]).empty()) {
            r.kind = CoordKind::ExclusiveOr;
            r.exclusive = true;
            for (std::size_t i = 1; i < parts.size(); ++i)
                for (auto& e : cleanItems({parts[i]})) r.items.push_back(e);
            return r;
        }
    }
    // Plain or: inclusive vs exclusive is genuinely ambiguous.
    for (const char* sep : {"o", "or", "oppure"}) {
        auto parts = splitOn(f, sep);
        if (parts.size() >= 2 && !trim(parts[0]).empty()) {
            // Guard: "o" inside a question about identity is
            // still a choice; keep it, flagged ambiguous.
            r.kind = CoordKind::Or;
            r.ambiguousOr = true;
            r.items = cleanItems(parts);
            r.needsClarification = stakes >= 0.5;
            return r;
        }
    }
    // Plain and / comma list.
    for (const char* sep : {"e", "and", "ed"}) {
        auto parts = splitOn(f, sep);
        if (parts.size() >= 2 && !trim(parts[0]).empty() &&
            !trim(parts.back()).empty()) {
            r.kind = CoordKind::And;
            r.items = cleanItems(parts);
            return r;
        }
    }
    if (f.find(',') != std::string::npos) {
        auto items = cleanItems({f});
        bool shortItems = true;
        for (auto& it : items)
            if (splitWords(it).size() > 3) shortItems = false;
        if (items.size() >= 2 && shortItems) {
            r.kind = CoordKind::And;
            r.items = items;
            return r;
        }
    }
    return r;
}

}  // namespace lumen::converse12

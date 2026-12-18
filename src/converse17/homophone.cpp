// converse17: homophones & Italian accent loss
// (e/e', a/ha, o/ho, la/la' ...; EN cue/queue, scene/seen ...).
#include "lumen/converse17/converse17.hpp"

#include <algorithm>
#include <set>

namespace lumen::converse17 {
namespace {

bool in(const std::set<std::string>& s, const std::string& w) {
    return s.count(w) > 0;
}
bool isNumber(const std::string& w) {
    if (w.empty()) return false;
    std::string t = w;
    if (t.back() == '%') t.pop_back();
    if (std::isdigit(static_cast<unsigned char>(t[0]))) return true;
    auto n = parseWordNumber(t);
    return n && (*n > 1 || *n == 0);
}
bool isInfinitive(const std::string& w) {
    auto ends = [&](const char* suf) {
        std::string s = suf;
        return w.size() > s.size() + 1 &&
               w.compare(w.size() - s.size(), s.size(), s) == 0;
    };
    return ends("are") || ends("ere") || ends("ire") || ends("arsi") ||
           ends("ersi") || ends("irsi");
}
bool isParticiple(const std::string& w) {
    static const std::set<std::string> kSet = {
        "detto", "fatto", "visto", "messo", "preso", "aperto", "chiuso",
        "acceso", "spento", "rotto", "pronto", "finito", "iniziato",
        "cambiato", "alzato", "abbassato", "spostato", "caricato",
        "salvato", "andato", "venuto", "stato", "dato", "lasciato"};
    if (in(kSet, w)) return true;
    auto ends = [&](const char* suf) {
        std::string s = suf;
        return w.size() > s.size() + 2 &&
               w.compare(w.size() - s.size(), s.size(), s) == 0;
    };
    return ends("ato") || ends("uto") || ends("ito") || ends("ata") ||
           ends("uta") || ends("ita");
}
bool isArticle(const std::string& w) {
    static const std::set<std::string> kSet = {
        "il", "lo", "la", "i", "gli", "le", "un", "uno", "una",
        "the", "a", "an", "this", "that", "my", "your", "his", "her"};
    return in(kSet, w);
}
bool isVerbish(const std::string& w) {
    static const std::set<std::string> kSet = {
        "puo", "deve", "accende", "spegne", "fa", "va", "vede", "sente",
        "usa", "mette", "alza", "abbassa", "accendi", "spegni", "metti",
        "alzi", "abbassi", "vuole", "vuoi", "voglio", "sono", "sei",
        "siamo", "hanno", "avete", "dico", "dici", "dice", "parla",
        "lavora", "funziona", "cambia", "arriva", "torna"};
    return in(kSet, w) || isInfinitive(w);
}
bool isAdjective(const std::string& w) {
    static const std::set<std::string> kSet = {
        "acceso", "spento", "pronto", "rotto", "aperto", "chiuso",
        "blu", "rosso", "verde", "bianco", "nero", "alto", "basso",
        "forte", "piano", "caldo", "freddo", "nuovo", "vecchio",
        "much", "many", "late", "early", "loud", "bright", "dark",
        "hot", "cold", "ready", "open", "closed"};
    return in(kSet, w);
}

struct Ctx {
    std::string prev, next, next2;
    bool hasPrev = false, hasNext = false;
    int occurrences = 0;  // of this token in the utterance
};

// Italian accent-loss pairs. Returns the resolved reading, or
// nullopt when no stated syntactic cue separates the pair.
std::optional<std::string> resolveItalian(const std::string& tok,
                                          const Ctx& c, std::string& cue) {
    auto yes = [&](const char* reading, const std::string& why) {
        cue = why;
        return std::optional<std::string>(reading);
    };
    if (tok == "di'") return yes("say (di')", "apostrophe stated");
    if (!c.hasNext) {
        // A trailing accent-loss token: only a few positions are
        // readable at all ("mettilo la" = there, "dimmi si" = yes).
        if (tok == "la" && c.hasPrev && !isArticle(c.prev))
            return yes("there (la')", "final position after content");
        if (tok == "si" && c.hasPrev)
            return yes("yes (si')", "final answer position");
        if (tok == "ne" && c.hasPrev && isVerbish(c.prev))
            return yes("of it (ne)", "after verb, final");
        return std::nullopt;
    }
    if (tok == "e") {
        if (isParticiple(c.next) || isAdjective(c.next))
            return yes("is (e')", "before participle/adjective");
        static const std::set<std::string> kAndNext = {
            "poi", "allora", "dopo", "anche", "quindi", "inoltre"};
        if (in(kAndNext, c.next)) return yes("and (e)", "e poi/allora");
        if (!c.hasPrev) return std::nullopt;  // "e il wash?" either way
        return yes("and (e)", "between stated items");
    }
    if (tok == "a") {
        if (isParticiple(c.next))
            return yes("has (ha)", "before participle");
        return yes("to/at (a)", "before value/place/infinitive/noun");
    }
    if (tok == "o") {
        if (isParticiple(c.next))
            return yes("I have (ho)", "before participle");
        return yes("or (o)", "between alternatives");
    }
    if (tok == "ai") {
        if (isParticiple(c.next))
            return yes("you have (hai)", "before participle");
        return yes("to the (ai)", "before noun");
    }
    if (tok == "la") {
        if (isVerbish(c.next) && !isArticle(c.next))
            return yes("her/it (la)", "before verb");
        if (isParticiple(c.next)) return std::nullopt;
        return yes("the (la)", "before noun");
    }
    if (tok == "si") {
        if (isVerbish(c.next) || c.next == "puo")
            return yes("reflexive/impersonal (si)", "before verb");
        return std::nullopt;
    }
    if (tok == "da") {
        static const std::set<std::string> kGiven = {
            "via", "segnale", "ok", "start", "consenso"};
        if (isArticle(c.next) && in(kGiven, c.next2))
            return yes("gives (da')", "da il via / segnale");
        return yes("from/by (da)", "before place/time/noun");
    }
    if (tok == "ne") {
        if (c.occurrences >= 2)
            return yes("neither (ne')", "ne ... ne pair stated");
        if (isVerbish(c.next) || isNumber(c.next))
            return yes("of it (ne)", "before verb/value");
        return std::nullopt;
    }
    if (tok == "se") {
        if (c.next == "stesso" || c.next == "stessa" || c.next == "stessi")
            return yes("itself (se')", "se stesso stated");
        if (isVerbish(c.next) || isArticle(c.next) || isNumber(c.next))
            return yes("if (se)", "before clause");
        return std::nullopt;
    }
    if (tok == "li") {
        if (isVerbish(c.next)) return yes("them (li)", "before verb");
        return std::nullopt;  // "li wash": there? them? undecided
    }
    if (tok == "di") return yes("of (di)", "before noun/name");
    return std::nullopt;
}

const std::map<std::string, std::vector<std::string>>& italianPairs() {
    static const std::map<std::string, std::vector<std::string>> kMap = {
        {"e", {"and (e)", "is (e')"}},
        {"a", {"to/at (a)", "has (ha)"}},
        {"o", {"or (o)", "I have (ho)"}},
        {"ai", {"to the (ai)", "you have (hai)"}},
        {"la", {"the (la)", "her/it (la)", "there (la')"}},
        {"si", {"reflexive/impersonal (si)", "yes (si')"}},
        {"da", {"from/by (da)", "gives (da')"}},
        {"ne", {"of it (ne)", "neither (ne')"}},
        {"se", {"if (se)", "itself (se')"}},
        {"li", {"them (li)", "there (li')"}},
        {"di", {"of (di)", "say (di')"}},
        {"di'", {"say (di')", "of (di)"}},
    };
    return kMap;
}

// English homophones: spelling is evidence only in writing, so
// these are examined solely for ASR transcripts. A stated cue
// (number, article, auxiliary, collocate) resolves; else gate.
std::optional<std::string> resolveEnglish(const std::string& tok,
                                          const Ctx& c, std::string& cue) {
    auto yes = [&](const char* reading, const std::string& why) {
        cue = why;
        return std::optional<std::string>(reading);
    };
    const std::string& p = c.prev;
    const std::string& n = c.next;
    if (tok == "cue" || tok == "queue") {
        if (isNumber(n)) return yes("cue", "before number");
        if (n == "up" || p == "in") return yes("queue", "queue up / in queue");
        if (n == "list" || n == "stack") return yes("cue", "cue list/stack");
        return std::nullopt;
    }
    if (tok == "scene" || tok == "seen") {
        if (p == "have" || p == "has" || p == "had")
            return yes("seen", "after auxiliary");
        if (isNumber(n) || n == "change") return yes("scene", "scene number/change");
        return std::nullopt;
    }
    if (tok == "bass" || tok == "base") {
        static const std::set<std::string> kBass = {
            "note", "frequency", "guitar", "line", "drum", "boost"};
        static const std::set<std::string> kBase = {
            "stand", "plate", "of", "unit", "mount"};
        if (in(kBass, n)) return yes("bass", "bass collocate");
        if (in(kBase, n)) return yes("base", "base collocate");
        return std::nullopt;
    }
    if (tok == "pair" || tok == "pare" || tok == "pear") {
        if (n == "of") return yes("pair", "pair of");
        if (n == "down") return yes("pare", "pare down");
        return std::nullopt;
    }
    if (tok == "right" || tok == "write") {
        if (n == "now" || n == "away" || n == "side" || n == "here")
            return yes("right", "right now/away/side");
        if (n == "down" || n == "it" || n == "that")
            return yes("write", "write down/it");
        return std::nullopt;
    }
    if (tok == "four" || tok == "for" || tok == "fore") {
        if (isArticle(n) || n == "me" || n == "you" || n == "us")
            return yes("for", "before article/pronoun");
        if (c.hasNext && !isNumber(n) && !isVerbish(n))
            return yes("four", "before counted noun");
        return std::nullopt;
    }
    if (tok == "to" || tok == "two" || tok == "too") {
        if (isAdjective(n) || n == "much" || n == "many")
            return yes("too", "before adjective/much");
        if (isArticle(n) || isVerbish(n) || n == "the")
            return yes("to", "before article/verb");
        if (c.hasNext && !isNumber(n))
            return yes("two", "before counted noun");
        return std::nullopt;
    }
    if (tok == "there" || tok == "their") {
        if (p == "is" || p == "are" || p == "over" || p == "right")
            return yes("there", "after is/are/over");
        if (c.hasNext && !isVerbish(n) && !isArticle(n))
            return yes("their", "before possessed noun");
        return std::nullopt;
    }
    if (tok == "wait" || tok == "weight") {
        if (n == "for" || n == "until" || n == "in" || n == "here")
            return yes("wait", "wait for/until/in");
        if (p == "the" || isNumber(p) || n == "kg" || n == "limit")
            return yes("weight", "weight collocate");
        return std::nullopt;
    }
    if (tok == "chord" || tok == "cord") {
        static const std::set<std::string> kChord = {
            "note", "major", "minor", "change", "progression"};
        static const std::set<std::string> kCord = {
            "cable", "power", "extension", "lead"};
        if (in(kChord, n)) return yes("chord", "chord collocate");
        if (in(kCord, n)) return yes("cord", "cord collocate");
        return std::nullopt;
    }
    if (tok == "break" || tok == "brake") {
        if (n == "leg" || n == "down" || n == "time")
            return yes("break", "break collocate");
        if (n == "pedal" || n == "disc" || n == "disk")
            return yes("brake", "brake collocate");
        return std::nullopt;
    }
    if (tok == "aisle" || tok == "isle") {
        if (p == "the" || p == "down" || n == "seat")
            return yes("aisle", "aisle collocate");
        if (n == "of" || p == "desert") return yes("isle", "isle collocate");
        return std::nullopt;
    }
    if (tok == "altar" || tok == "alter") {
        if (isArticle(n) || n == "the" || n == "plan")
            return yes("alter", "alter + object");
        if (p == "the" || p == "church") return yes("altar", "altar collocate");
        return std::nullopt;
    }
    return std::nullopt;
}

const std::map<std::string, std::vector<std::string>>& englishPairs() {
    static const std::map<std::string, std::vector<std::string>> kMap = {
        {"cue", {"cue", "queue"}},       {"queue", {"queue", "cue"}},
        {"scene", {"scene", "seen"}},    {"seen", {"seen", "scene"}},
        {"bass", {"bass", "base"}},      {"base", {"base", "bass"}},
        {"pair", {"pair", "pare", "pear"}},
        {"pare", {"pare", "pair"}},      {"pear", {"pear", "pair"}},
        {"right", {"right", "write"}},   {"write", {"write", "right"}},
        {"four", {"four", "for"}},       {"for", {"for", "four"}},
        {"fore", {"fore", "four", "for"}},
        {"to", {"to", "two", "too"}},    {"two", {"two", "to", "too"}},
        {"too", {"too", "to", "two"}},
        {"there", {"there", "their"}},   {"their", {"their", "there"}},
        {"wait", {"wait", "weight"}},    {"weight", {"weight", "wait"}},
        {"chord", {"chord", "cord"}},    {"cord", {"cord", "chord"}},
        {"break", {"break", "brake"}},   {"brake", {"brake", "break"}},
        {"aisle", {"aisle", "isle"}},    {"isle", {"isle", "aisle"}},
        {"altar", {"altar", "alter"}},   {"alter", {"alter", "altar"}},
    };
    return kMap;
}

}  // namespace

HomophoneReport analyzeHomophones(const std::string& text, bool fromSpeech) {
    HomophoneReport out;
    const std::string folded = foldText(text);
    const auto words = splitWords(folded);
    if (words.empty()) {
        out.reason = "empty utterance";
        return out;
    }
    std::map<std::string, int> counts;
    for (const std::string& w : words) ++counts[w];

    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::string& w = words[i];
        Ctx c;
        c.hasPrev = i > 0;
        c.hasNext = i + 1 < words.size();
        if (c.hasPrev) c.prev = words[i - 1];
        if (c.hasNext) c.next = words[i + 1];
        if (i + 2 < words.size()) c.next2 = words[i + 2];
        c.occurrences = counts[w];

        HomophoneFinding f;
        f.token = w;
        auto itIt = italianPairs().find(w);
        auto itEn = englishPairs().find(w);
        if (itIt != italianPairs().end() &&
            !(w == "a" && !fromSpeech && c.hasNext && isArticle(c.next))) {
            // Note: bare EN article "a" before a noun is not the
            // Italian accent pair; written evidence settles it.
            f.readings = itIt->second;
            f.accentLoss = true;
            f.resolved = resolveItalian(w, c, f.cue);
        } else if (itEn != englishPairs().end() && fromSpeech) {
            f.readings = itEn->second;
            f.resolved = resolveEnglish(w, c, f.cue);
        } else {
            continue;
        }
        f.ambiguous = !f.resolved.has_value();
        out.findings.push_back(f);
    }

    if (out.findings.empty()) {
        out.confidence = 0.9;
        out.reason = fromSpeech ? "no homophone stated"
                                : "no accent-loss token; written English "
                                  "spelling is taken as evidence";
        return out;
    }
    out.ambiguous = std::any_of(out.findings.begin(), out.findings.end(),
                                [](const HomophoneFinding& f) {
                                    return f.ambiguous;
                                });
    out.kind = out.ambiguous ? HomophoneKind::Ambiguous
                             : HomophoneKind::Resolved;
    out.needsClarification = out.ambiguous;
    out.confidence = out.ambiguous ? 0.45 : 0.88;
    out.reason = out.ambiguous
        ? "homophone/accent-loss token with no resolving cue: clarify"
        : "every homophone resolved by a stated syntactic cue";
    return out;
}

}  // namespace lumen::converse17

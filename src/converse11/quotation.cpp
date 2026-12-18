// converse11: quotation & reported speech. Words inside quotes
// are mentioned/reported, not used: a quoted imperative is data
// about someone else's utterance and is never executable here.
#include "lumen/converse11/converse11.hpp"

#include <algorithm>
#include <cctype>

namespace lumen::converse11 {
namespace {

// Quote delimiter at byte i: returns byte length and a family id
// (open/close pairing), 0 when none. Families: 1 straight double,
// 2 guillemets, 3 curly double, 4 curly single, 5 straight single.
struct Delim { int family; bool opening; std::size_t len; };
Delim delimAt(const std::string& s, std::size_t i) {
    unsigned char c = static_cast<unsigned char>(s[i]);
    if (c == '"') return {1, true, 1};  // toggles; handled by stack
    if (c == 0xC2 && i + 1 < s.size()) {
        unsigned char d = static_cast<unsigned char>(s[i + 1]);
        if (d == 0xAB) return {2, true, 2};   // <<
        if (d == 0xBB) return {2, false, 2};  // >>
    }
    if (c == 0xE2 && i + 2 < s.size() &&
        static_cast<unsigned char>(s[i + 1]) == 0x80) {
        unsigned char d = static_cast<unsigned char>(s[i + 2]);
        if (d == 0x9C) return {3, true, 3};   // left double
        if (d == 0x9D) return {3, false, 3};  // right double
        if (d == 0x98) return {4, true, 3};   // left single
        if (d == 0x99) return {4, false, 3};  // right single / apostrophe
    }
    return {0, false, 0};
}

bool wordChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) ||
           static_cast<unsigned char>(c) >= 0x80;
}

bool quotedCommand(const std::string& foldedInside) {
    // Imperative-ish openers (IT/EN) at the start of the quote or
    // after sentence punctuation inside it.
    static const char* kVerbs[] = {
        "alza", "abbassa", "spegni", "accendi", "metti", "togli",
        "chiudi", "apri", "ferma", "vai", "dimmi", "fai", "porta",
        "turn", "dim", "raise", "lower", "switch", "open", "close",
        "stop", "go", "bring", "set", "kill", "blackout",
    };
    auto words = splitWords(foldedInside);
    for (std::size_t i = 0; i < words.size(); ++i) {
        std::string w = words[i];
        while (!w.empty() &&
               std::ispunct(static_cast<unsigned char>(w.front())))
            w.erase(w.begin());
        while (!w.empty() &&
               std::ispunct(static_cast<unsigned char>(w.back())))
            w.pop_back();
        bool sentenceStart = i == 0;
        if (i > 0) {
            const std::string& prev = words[i - 1];
            if (!prev.empty() &&
                (prev.back() == '.' || prev.back() == '!' ||
                 prev.back() == ':' || prev.back() == ';'))
                sentenceStart = true;
        }
        if (!sentenceStart) continue;
        for (const char* v : kVerbs) if (w == v) return true;
    }
    return false;
}

}  // namespace

QuotationReport analyzeQuotation(const std::string& text) {
    QuotationReport r;
    struct Open { int family; std::size_t start; std::size_t innerStart; };
    std::vector<Open> stack;
    std::vector<std::pair<std::size_t, std::size_t>> outerSpans;

    for (std::size_t i = 0; i < text.size();) {
        Delim d = delimAt(text, i);
        if (d.family == 0) { ++i; continue; }
        bool closesTop = !stack.empty() && stack.back().family == d.family &&
                         (!d.opening || d.family == 1);
        // Curly-single close doubles as apostrophe: only treat as a
        // delimiter when a matching quote is open and it is not
        // between two word characters (l'alba).
        if (d.family == 4 && !d.opening) {
            bool betweenWords = i > 0 && wordChar(text[i - 1]) &&
                                i + d.len < text.size() &&
                                wordChar(text[i + d.len]);
            if (betweenWords || stack.empty() ||
                stack.back().family != 4) {
                i += d.len;
                continue;
            }
        }
        if (closesTop) {
            Open o = stack.back();
            stack.pop_back();
            QuoteSpan span;
            span.start = o.start;
            span.end = i + d.len;
            span.depth = static_cast<int>(stack.size()) + 1;
            span.text = text.substr(o.innerStart, i - o.innerStart);
            std::string folded = foldText(span.text);
            auto innerWords = splitWords(trim(folded));
            std::string before = foldText(
                text.substr(0, std::min(o.start, text.size())));
            bool mentionCue =
                containsPhrase(before, "parola") ||
                containsPhrase(before, "termine") ||
                containsPhrase(before, "cosiddetto") ||
                containsPhrase(before, "cosiddetta") ||
                containsPhrase(before, "so-called") ||
                containsPhrase(before, "word");
            if (mentionCue && innerWords.size() <= 3)
                span.kind = QuoteKind::Mention;
            else if (innerWords.size() <= 2 && span.depth == 1 &&
                     !quotedCommand(folded)) {
                span.kind = QuoteKind::ScareQuote;
                r.ambiguousMention = true;
            } else
                span.kind = QuoteKind::DirectQuote;
            if (quotedCommand(folded)) r.containsQuotedCommand = true;
            if (span.depth == 1) outerSpans.push_back({span.start, span.end});
            r.spans.push_back(span);
            i += d.len;
        } else if (d.opening) {
            stack.push_back({d.family, i, i + d.len});
            i += d.len;
        } else {
            // Closing delimiter with nothing to close.
            r.unbalanced = true;
            i += d.len;
        }
    }
    if (!stack.empty()) r.unbalanced = true;
    std::sort(r.spans.begin(), r.spans.end(),
              [](const QuoteSpan& a, const QuoteSpan& b) {
                  return a.start < b.start;
              });

    // Unquoted text: original minus outermost quoted spans.
    std::sort(outerSpans.begin(), outerSpans.end());
    std::string unquoted;
    std::size_t cursor = 0;
    for (auto& sp : outerSpans) {
        if (sp.first > cursor) unquoted += text.substr(cursor, sp.first - cursor);
        cursor = std::max(cursor, sp.second);
    }
    if (cursor < text.size()) unquoted += text.substr(cursor);
    r.unquotedText = trim(unquoted);
    while (r.unquotedText.find("  ") != std::string::npos)
        r.unquotedText.replace(r.unquotedText.find("  "), 2, " ");

    // Reported speech without quotes: "Marco ha detto che ...",
    // "dice che", "said that", "chiede se", "asked whether".
    std::string f = foldText(text);
    struct RepDef { const char* phrase; };
    const RepDef kReps[] = {{"ha detto che"}, {"dice che"},
                            {"disse che"}, {"said that"}, {"says that"},
                            {"chiede se"}, {"ha chiesto se"},
                            {"asked whether"}, {"asked if"}};
    for (const auto& def : kReps) {
        std::size_t p = f.find(def.phrase);
        if (p == std::string::npos) continue;
        // Skip when the reporting clause itself sits inside quotes.
        bool insideQuote = false;
        for (auto& sp : r.spans)
            if (p >= sp.start && p < sp.end) insideQuote = true;
        if (insideQuote) continue;
        QuoteSpan span;
        span.kind = QuoteKind::ReportedSpeech;
        span.start = p;
        span.end = text.size();
        std::size_t inner = p + std::string(def.phrase).size();
        span.text = trim(text.substr(std::min(inner, text.size())));
        while (!span.text.empty() &&
               (span.text.back() == '.' || span.text.back() == '!' ||
                span.text.back() == '?'))
            span.text.pop_back();
        span.text = trim(span.text);
        if (quotedCommand(foldText(span.text)))
            r.containsQuotedCommand = true;
        r.spans.push_back(span);
        break;
    }

    // Speaker: capitalised token right before a reporting verb, or
    // after "secondo" ("secondo Marco").
    auto words = splitWords(text);
    auto foldedWords = splitWords(f);
    auto cleanTok = [](std::string w) {
        while (!w.empty() &&
               std::ispunct(static_cast<unsigned char>(w.back())))
            w.pop_back();
        while (!w.empty() &&
               std::ispunct(static_cast<unsigned char>(w.front())))
            w.erase(w.begin());
        return w;
    };
    for (std::size_t i = 0; i < foldedWords.size(); ++i) {
        std::string fw = cleanTok(foldedWords[i]);
        bool reportingVerb = fw == "dice" || fw == "disse" ||
                             fw == "said" || fw == "says" ||
                             fw == "chiede" || fw == "asked";
        bool haDetto = fw == "detto" && i > 0 &&
                       cleanTok(foldedWords[i - 1]) == "ha";
        if ((reportingVerb || haDetto) && i > 0) {
            std::size_t cand = haDetto ? i - 2 : i - 1;
            if (cand < words.size()) {
                std::string name = cleanTok(words[cand]);
                if (!name.empty() &&
                    std::isupper(static_cast<unsigned char>(name[0]))) {
                    r.speaker = name;
                    break;
                }
            }
        }
        if (fw == "secondo" && i + 1 < words.size()) {
            std::string name = cleanTok(words[i + 1]);
            if (!name.empty() &&
                std::isupper(static_cast<unsigned char>(name[0])) &&
                foldText(name) != "me") {
                r.speaker = name;
                break;
            }
        }
    }

    r.executeQuoted = false;  // invariant, by design
    return r;
}

}  // namespace lumen::converse11

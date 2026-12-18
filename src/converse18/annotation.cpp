// converse18: non-speech annotations, placeholders, locators
// ("[ride]" / "{{nome}}" / a URL that is never echoed back).
#include "lumen/converse18/converse18.hpp"

#include <cctype>
#include <utility>
#include <vector>

namespace lumen::converse18 {
namespace {

bool isAlnum(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0;
}

bool nonSpeechContent(const std::string& folded) {
    static const char* kWords[] = {
        "ride", "risate", "risata", "applausi", "applause", "laughs",
        "laughter", "sussurra", "whispers", "whispering", "pausa",
        "pause", "silenzio", "silence", "musica", "music", "rumore",
        "noise", "incomprensibile", "inaudible", "tossisce", "coughs",
        "sospira", "sighs", "piange", "cries", "grida", "shouts",
        "canta", "sings", "fischia", "whistles",
    };
    const std::string t = trim(folded);
    for (const char* w : kWords)
        if (t == w || t.rfind(std::string(w) + " ", 0) == 0) return true;
    return false;
}

int severity(AnnotationKind k) {
    switch (k) {
        case AnnotationKind::Placeholder: return 5;
        case AnnotationKind::Malformed: return 5;
        case AnnotationKind::Locator: return 4;
        case AnnotationKind::NonSpeech: return 3;
        case AnnotationKind::Aside: return 3;
        case AnnotationKind::Tag: return 2;
        case AnnotationKind::None: return 0;
    }
    return 0;
}

struct Span { std::size_t begin, end; };

}  // namespace

AnnotationReport analyzeAnnotations(const std::string& text) {
    AnnotationReport r;
    std::vector<Span> spans;  // annotation spans, for sole-content test
    auto add = [&](AnnotationKind kind, const std::string& shown,
                   std::size_t begin, std::size_t end, bool ambiguous) {
        for (const AnnotationFinding& f : r.findings)
            if (f.kind == kind && f.text == shown) return;
        AnnotationFinding f;
        f.kind = kind;
        f.text = shown;
        f.ambiguous = ambiguous;
        r.findings.push_back(f);
        spans.push_back({begin, end});
    };

    // Paired delimiters, longest openers first.
    struct Delim { const char* open; const char* close; };
    static const Delim kDelims[] = {{"{{", "}}"}, {"${", "}"},
                                    {"[", "]"},   {"(", ")"}};
    std::vector<Span> claimed;
    auto insideClaimed = [&](std::size_t pos) {
        for (const Span& s : claimed)
            if (pos >= s.begin && pos < s.end) return true;
        return false;
    };
    for (const Delim& d : kDelims) {
        const std::string open = d.open, close = d.close;
        std::size_t pos = 0;
        while ((pos = text.find(open, pos)) != std::string::npos) {
            if (insideClaimed(pos)) { ++pos; continue; }
            const std::size_t contentBegin = pos + open.size();
            const std::size_t closePos = text.find(close, contentBegin);
            if (closePos == std::string::npos) {
                add(AnnotationKind::Malformed, open, pos, text.size(), true);
                claimed.push_back({pos, text.size()});
                break;
            }
            const std::size_t end = closePos + close.size();
            const std::string content =
                foldText(text.substr(contentBegin, closePos - contentBegin));
            claimed.push_back({pos, end});
            if (open == "{{" || open == "${") {
                add(AnnotationKind::Placeholder, trim(content), pos, end,
                    true);
            } else if (open == "[") {
                const std::string t = trim(content);
                bool numeric = !t.empty();
                for (char c : t) if (!std::isdigit(
                        static_cast<unsigned char>(c))) numeric = false;
                if (numeric) {
                    // "[1]" reference marker: not an annotation claim.
                } else if (nonSpeechContent(t)) {
                    add(AnnotationKind::NonSpeech, t, pos, end, false);
                } else {
                    // Unknown bracket: placeholder or unknown stage
                    // direction -- either way, never invent a value.
                    add(AnnotationKind::Placeholder, t, pos, end, true);
                }
            } else {  // "("
                const std::string t = trim(content);
                if (nonSpeechContent(t))
                    add(AnnotationKind::NonSpeech, t, pos, end, false);
                else
                    add(AnnotationKind::Aside, t, pos, end, false);
            }
            pos = end;
        }
    }

    // Single-asterisk actions: "*ride*". "**bold**" is emphasis.
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '*' || insideClaimed(i)) continue;
        if (i + 1 < text.size() && text[i + 1] == '*') { ++i; continue; }
        const std::size_t closePos = text.find('*', i + 1);
        if (closePos == std::string::npos || closePos == i + 1) break;
        const std::string content =
            foldText(text.substr(i + 1, closePos - i - 1));
        if (content.find(' ') == std::string::npos ||
            nonSpeechContent(content)) {
            add(AnnotationKind::NonSpeech, trim(content), i, closePos + 1,
                false);
            claimed.push_back({i, closePos + 1});
        }
        i = closePos;
    }

    // Angle-bracket placeholder "<valore>": no spaces, letter first,
    // so a comparison ("a < b") is never claimed.
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '<' || insideClaimed(i)) continue;
        const std::size_t closePos = text.find('>', i + 1);
        if (closePos == std::string::npos || closePos == i + 1) continue;
        const std::string inner = text.substr(i + 1, closePos - i - 1);
        bool ok = std::isalpha(static_cast<unsigned char>(inner[0])) ||
                  inner[0] == '_';
        for (char c : inner)
            if (!isAlnum(c) && c != '_' && c != '-') ok = false;
        if (ok) {
            add(AnnotationKind::Placeholder, foldText(inner), i,
                closePos + 1, true);
            claimed.push_back({i, closePos + 1});
        }
        i = closePos;
    }

    // Bare tokens: locators, placeholders, tags/mentions.
    std::size_t i = 0;
    while (i < text.size()) {
        while (i < text.size() &&
               std::isspace(static_cast<unsigned char>(text[i]))) ++i;
        if (i >= text.size()) break;
        std::size_t j = i;
        while (j < text.size() &&
               !std::isspace(static_cast<unsigned char>(text[j]))) ++j;
        const std::string raw = text.substr(i, j - i);
        const std::size_t begin = i;
        i = j;
        if (insideClaimed(begin)) continue;
        std::string tok = raw;
        while (!tok.empty() && std::string(".,;:!?\"'").find(tok.back()) !=
                                   std::string::npos)
            tok.pop_back();
        while (!tok.empty() && std::string("\"'").find(tok.front()) !=
                                   std::string::npos)
            tok.erase(tok.begin());
        if (tok.empty()) continue;
        const std::string folded = foldText(tok);
        int digits = 0;
        for (char c : tok)
            if (std::isdigit(static_cast<unsigned char>(c))) ++digits;

        if (folded.find("://") != std::string::npos ||
            folded.rfind("www.", 0) == 0) {
            add(AnnotationKind::Locator, "[redacted-url]", begin, j, false);
        } else if (tok.find('@') != std::string::npos &&
                   tok.find('.', tok.find('@')) != std::string::npos) {
            add(AnnotationKind::Locator, "[redacted-email]", begin, j,
                false);
        } else if ((tok[0] == '+' && digits >= 7) ||
                   (digits >= 9 && tok.find('-') != std::string::npos &&
                    tok.size() == static_cast<std::size_t>(digits) + 2)) {
            add(AnnotationKind::Locator, "[redacted-phone]", begin, j,
                false);
        } else if ((tok[0] == '/' &&
                    tok.find('/', 1) != std::string::npos) ||
                   tok.rfind("~/", 0) == 0 || tok.rfind("./", 0) == 0 ||
                   tok.rfind("../", 0) == 0 ||
                   (tok.size() > 2 && tok[1] == ':' && tok[2] == '\\')) {
            add(AnnotationKind::Locator, "[redacted-path]", begin, j, false);
        } else if (folded == "xxx" || folded == "tbd" || folded == "todo" ||
                   folded == "placeholder" ||
                   (tok.size() >= 2 &&
                    tok.find_first_not_of('_') == std::string::npos)) {
            add(AnnotationKind::Placeholder, folded, begin, j, true);
        } else if ((tok[0] == '@' || tok[0] == '#') && tok.size() > 1 &&
                   isAlnum(tok[1])) {
            add(AnnotationKind::Tag, folded, begin, j, false);
        }
    }
    if (containsPhrase(foldText(text), "lorem ipsum"))
        add(AnnotationKind::Placeholder, "lorem ipsum", 0, text.size(),
            true);

    // Sole content: nothing alphanumeric outside every span.
    std::string outside;
    for (std::size_t p = 0; p < text.size(); ++p) {
        bool inSpan = false;
        for (const Span& s : spans)
            if (p >= s.begin && p < s.end) inSpan = true;
        if (!inSpan) outside += text[p];
    }
    bool sole = true;
    for (char c : outside) if (isAlnum(c)) sole = false;
    if (r.findings.empty()) sole = false;

    for (AnnotationFinding& f : r.findings) {
        f.soleContent = sole;
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        switch (f.kind) {
            case AnnotationKind::Placeholder:
            case AnnotationKind::Malformed:
                r.needsClarification = true;
                r.ambiguous = true;
                break;
            case AnnotationKind::Locator:
                r.withhold = true;  // never echo or act on a locator
                break;
            case AnnotationKind::NonSpeech:
            case AnnotationKind::Aside:
                if (sole) r.withhold = true;
                break;
            case AnnotationKind::Tag:
                if (sole) {
                    r.needsClarification = true;
                    r.ambiguous = true;
                    f.ambiguous = true;
                }
                break;
            case AnnotationKind::None:
                break;
        }
    }
    r.confidence = r.findings.empty() ? 0.0 : 0.95;
    if (r.needsClarification)
        r.reason = "unfilled placeholder, malformed annotation or lone tag";
    else if (r.withhold)
        r.reason = "annotation-only utterance or locator withheld";
    else if (!r.findings.empty())
        r.reason = "annotation reported, instruction outside it";
    return r;
}

}  // namespace lumen::converse18

// converse5: claim-level grounding verification.
#include "lumen/converse5/converse5.hpp"

#include <algorithm>
#include <cctype>
#include <set>

namespace lumen::converse5 {

std::vector<int> extractCitations(const std::string& text) {
    std::vector<int> out;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '[') continue;
        std::size_t j = i + 1;
        long value = 0;
        bool any = false;
        while (j < text.size() && std::isdigit((unsigned char)text[j])) {
            value = value * 10 + (text[j] - '0');
            ++j;
            any = true;
            if (value > 100000) break;
        }
        if (any && j < text.size() && text[j] == ']' &&
            std::find(out.begin(), out.end(), (int)value) == out.end())
            out.push_back((int)value);
        i = j;
    }
    return out;
}

namespace {
// Normalise a numeric token: "1.024" / "1,024" thousands vs decimal is
// ambiguous; rule: a separator followed by exactly 3 digits and then a
// non-digit (or another separator group) is thousands; a separator
// followed by 1-2 digits (or 3+ digits not grouping) is decimal.
// Decimal comma becomes a dot. Trailing zeros in the fraction drop.
std::string normaliseNumber(const std::string& raw) {
    std::string s;
    for (char c : raw)
        if (c != ' ' && c != '\'') s += c;
    // Find last separator.
    std::size_t sep = s.find_last_of(".,");
    std::string intPart = s, fracPart;
    if (sep != std::string::npos) {
        std::string after = s.substr(sep + 1);
        bool thousands = after.size() == 3 &&
                         s.find_first_of(".,") == sep &&
                         sep > 0 && sep <= 3;
        // "512.0" style stays decimal; "1.024" thousands only when the
        // integer part is short (<=3) — "1024.500" is decimal-ish.
        if (!thousands) {
            intPart = s.substr(0, sep);
            fracPart = after;
        }
    }
    std::string digits;
    for (char c : intPart)
        if (std::isdigit((unsigned char)c)) digits += c;
    // Strip leading zeros (keep one).
    std::size_t nz = digits.find_first_not_of('0');
    digits = nz == std::string::npos ? "0" : digits.substr(nz);
    while (!fracPart.empty() && fracPart.back() == '0') fracPart.pop_back();
    if (!fracPart.empty()) digits += "." + fracPart;
    return digits;
}
}  // namespace

std::vector<std::string> extractNumbers(const std::string& text) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < text.size();) {
        // Skip citation markers [n].
        if (text[i] == '[') {
            std::size_t close = text.find(']', i);
            if (close != std::string::npos && close - i <= 8) {
                bool digits = close > i + 1;
                for (std::size_t k = i + 1; k < close; ++k)
                    if (!std::isdigit((unsigned char)text[k])) digits = false;
                if (digits) { i = close + 1; continue; }
            }
        }
        if (!std::isdigit((unsigned char)text[i])) { ++i; continue; }
        // A number must not be glued to a preceding letter (e.g. "DMX512"
        // is a name, not a claim) — but "canale512" likewise. Require a
        // non-alnum boundary before, allowing a leading minus/plus sign
        // only when it itself has a boundary.
        if (i > 0 && std::isalpha((unsigned char)text[i - 1])) {
            while (i < text.size() &&
                   std::isalnum((unsigned char)text[i]))
                ++i;
            continue;
        }
        std::size_t j = i;
        while (j < text.size() &&
               (std::isdigit((unsigned char)text[j]) || text[j] == '.' ||
                text[j] == ','))
            ++j;
        // Trim trailing separators ("fine. 3." -> "3").
        std::size_t end = j;
        while (end > i && (text[end - 1] == '.' || text[end - 1] == ','))
            --end;
        // Reject glued suffix letters that make it a name ("512ch" is
        // still a channel count in practice; keep it). Only reject when
        // the token is like "3d"/"2x" single-letter units? Keep simple:
        // accept.
        std::string norm = normaliseNumber(text.substr(i, end - i));
        if (std::find(out.begin(), out.end(), norm) == out.end())
            out.push_back(norm);
        i = j;
    }
    return out;
}

namespace {
bool isNonFactual(const std::string& claim) {
    std::string f = trim(foldText(claim));
    if (f.empty()) return true;
    if (f.back() == '?') return true;  // a question asserts nothing
    auto words = splitWords(f);
    static const char* kAck[] = {
        "ok", "perfetto", "certo", "va bene", "capito", "grazie",
        "sure", "got it", "understood", "thanks", "bene", "ottimo",
        "fatto", "done", "pronto", "ready",
    };
    if (words.size() <= 3) {
        for (const char* a : kAck)
            if (containsPhrase(f, a)) return true;
    }
    // Offers / questions in disguise.
    static const char* kOffer[] = {
        "vuoi che", "posso", "shall i", "would you like", "ti va",
        "se vuoi", "if you want", "dimmi", "let me know",
    };
    for (const char* o : kOffer)
        if (containsPhrase(f, o)) return true;
    return false;
}
}  // namespace

ClaimVerdict verifyClaim(const std::string& claim,
                         const std::vector<EvidenceItem>& evidence) {
    ClaimVerdict v;
    v.claim = trim(claim);
    v.citations = extractCitations(claim);
    v.hasCitation = !v.citations.empty();

    std::set<std::string> supportedNumbers;
    for (int cid : v.citations) {
        const EvidenceItem* item = nullptr;
        for (const auto& e : evidence)
            if (e.id == cid) item = &e;
        if (!item) {
            v.badCitations.push_back(cid);
            continue;
        }
        for (const auto& n : extractNumbers(item->text))
            supportedNumbers.insert(n);
    }

    for (const auto& n : extractNumbers(claim))
        if (!supportedNumbers.count(n)) v.unsupportedNumbers.push_back(n);

    if (!v.badCitations.empty()) {
        v.supported = false;
        v.reason = "citation does not exist in evidence";
    } else if (!v.unsupportedNumbers.empty()) {
        v.supported = false;
        v.reason = v.hasCitation
                       ? "number not present in cited evidence"
                       : "numeric claim without citation";
    } else if (!v.hasCitation && !isNonFactual(claim)) {
        v.supported = false;
        v.reason = "factual claim without citation";
    } else {
        v.supported = true;
        v.reason = v.hasCitation ? "grounded in cited evidence"
                                 : "non-factual, no citation needed";
    }
    return v;
}

std::vector<ClaimVerdict> verifyAnswer(
    const std::string& answer, const std::vector<EvidenceItem>& evidence) {
    std::vector<ClaimVerdict> out;
    std::string cur;
    auto flush = [&]() {
        std::string s = trim(cur);
        cur.clear();
        if (s.size() >= 2) out.push_back(verifyClaim(s, evidence));
    };
    for (std::size_t i = 0; i < answer.size(); ++i) {
        char c = answer[i];
        cur += c;
        if (c == '\n') { flush(); continue; }
        if ((c == '.' || c == '!' || c == '?')) {
            // Not a sentence end inside a decimal number.
            bool decimal = c == '.' && i > 0 && i + 1 < answer.size() &&
                           std::isdigit((unsigned char)answer[i - 1]) &&
                           std::isdigit((unsigned char)answer[i + 1]);
            if (!decimal) flush();
        }
    }
    flush();
    return out;
}

double supportedRatio(const std::vector<ClaimVerdict>& verdicts) {
    if (verdicts.empty()) return 1.0;
    std::size_t ok = 0;
    for (const auto& v : verdicts)
        if (v.supported) ++ok;
    return static_cast<double>(ok) / static_cast<double>(verdicts.size());
}

}  // namespace lumen::converse5

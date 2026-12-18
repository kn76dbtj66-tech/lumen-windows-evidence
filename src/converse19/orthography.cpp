// converse19: expressive orthography (letter lengthening,
// repeated/mixed punctuation, ALL-CAPS shouting, typed
// laughter, asterisk correction vs emphasis).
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
const char* const kAcronym[] = {
    "dmx","led","rgb","usb","pa","ok","dj","tv","pc","cue","gobo"};
const char* const kAgree[] = {"si","ok","bene","certo","yes","yeah","va"};
const char* const kRefuse[] = {"no","mai","never","basta"};
const char* const kHesitate[] = {"ehm","uhm","mmm","mm","hmm","eh"};
const char* const kCommand[] = {
    "accendi","spegni","alza","abbassa","metti","vai","stop","turn",
    "set","dim","go"};
const char* const kNonSpeech[] = {
    "applausi","ride","risata","applause","laughs","pausa","silenzio"};

// Collapse every letter run of length >= 3 to a single letter;
// returns the longest run found (0 if none).
int collapseRuns(const std::string& folded, std::string& base) {
    base.clear();
    int longest = 0;
    for (std::size_t i = 0; i < folded.size();) {
        std::size_t j = i;
        while (j < folded.size() && folded[j] == folded[i]) ++j;
        int run = static_cast<int>(j - i);
        if (std::isalpha(static_cast<unsigned char>(folded[i])) &&
            run >= 3) {
            longest = run > longest ? run : longest;
            base += folded[i];
        } else {
            base.append(folded, i, j - i);
        }
        i = j;
    }
    return longest;
}

bool isLaughter(const std::string& t) {
    if (t == "lol" || t == "rofl" || t == "lmao" || t == "ahah" ||
        t == "haha")
        return true;
    // (ha|ah|he|eh|hi|ih) repeated at least twice, nothing else.
    if (t.size() < 4 || t.size() % 2 != 0) return false;
    for (std::size_t i = 0; i + 1 < t.size(); i += 2) {
        std::string syl = t.substr(i, 2);
        if (syl != "ha" && syl != "ah" && syl != "he" && syl != "eh" &&
            syl != "hi" && syl != "ih")
            return false;
    }
    return true;
}

int severity(OrthoKind k) {
    if (k == OrthoKind::None) return 0;
    switch (k) {
        case OrthoKind::AsteriskCorrection: return 6;
        case OrthoKind::MixedPunct: return 5;
        case OrthoKind::RepeatedPunct: return 4;
        case OrthoKind::Lengthening: return 3;
        case OrthoKind::TypedLaughter: return 2;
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

OrthoReport analyzeOrthography(const std::string& text) {
    OrthoReport r;
    std::string folded = foldText(text);
    std::vector<std::string> w = splitWords(folded);
    for (auto& tok : w)  // "secco:" -> "secco"
        while (tok.size() > 1 && tok.back() == ':') tok.pop_back();
    std::vector<std::string> orig = origWords(text);
    bool hasCommand = false;
    for (const auto& t : w) if (inList(t, kCommand)) hasCommand = true;

    auto push = [&](OrthoFinding f) {
        if (f.ambiguous) r.ambiguous = true;
        if (f.urgent) r.urgent = true;
        r.findings.push_back(std::move(f));
    };

    // ---- per-token: lengthening, laughter, caps
    int capsWords = 0, alphaWords = 0;
    for (std::size_t i = 0; i < w.size(); ++i) {
        const std::string& t = w[i];
        bool sole = w.size() == 1;

        if (isLaughter(t)) {
            OrthoFinding f;
            f.form = i < orig.size() ? orig[i] : t;
            f.kind = OrthoKind::TypedLaughter;
            f.base = "laughter";
            f.soleContent = sole;
            if (sole) r.withhold = true;
            push(f);
            continue;
        }

        std::string base;
        int run = collapseRuns(t, base);
        if (run >= 3) {
            OrthoFinding f;
            f.form = i < orig.size() ? orig[i] : t;
            f.kind = OrthoKind::Lengthening;
            f.base = base;
            f.count = run;
            f.soleContent = sole;
            if (sole && inList(base, kAgree)) r.withhold = true;
            else if (sole && inList(base, kRefuse)) r.withhold = true;
            else if (sole && inList(base, kHesitate)) r.delay = true;
            else if (sole && (base == "dai" || base == "forza" ||
                              base == "come"))
                f.ambiguous = true;  // encouragement or go-command?
            else if (inList(base, kCommand)) f.urgent = true;
            push(f);
            continue;
        }

        // caps accounting on the original token
        if (i < orig.size()) {
            int letters = 0, upper = 0;
            for (char c : orig[i])
                if (std::isalpha(static_cast<unsigned char>(c))) {
                    ++letters;
                    if (std::isupper(static_cast<unsigned char>(c))) ++upper;
                }
            if (letters >= 2) {
                ++alphaWords;
                if (upper == letters && !inList(t, kAcronym)) ++capsWords;
            }
        }
    }
    // Shouting: at least two caps words, or a lone caps word that
    // is not a known acronym. A lone acronym is not shouting.
    if (capsWords >= 2 || (capsWords == 1 && alphaWords == 1)) {
        OrthoFinding f;
        f.form = trim(text);
        f.kind = OrthoKind::CapsShout;
        f.count = capsWords;
        f.soleContent = w.size() == 1;
        f.urgent = true;
        push(f);
    }

    // ---- punctuation runs in the raw text
    for (std::size_t i = 0; i < text.size();) {
        char c = text[i];
        if (c != '!' && c != '?') { ++i; continue; }
        std::size_t j = i;
        int bang = 0, quest = 0;
        while (j < text.size() && (text[j] == '!' || text[j] == '?')) {
            if (text[j] == '!') ++bang; else ++quest;
            ++j;
        }
        int total = bang + quest;
        if (total >= 2) {
            OrthoFinding f;
            f.form = text.substr(i, j - i);
            f.count = total;
            f.soleContent = w.empty();
            if (bang > 0 && quest > 0) {
                f.kind = OrthoKind::MixedPunct;
                f.base = "surprise/doubt";
                // Doubt over an embedded imperative gates it; a
                // bare "?!" asks what happened and gates too.
                f.ambiguous = hasCommand || w.empty();
                if (w.empty()) f.ambiguous = true;
            } else if (bang >= 2) {
                f.kind = OrthoKind::RepeatedPunct;
                f.base = "urgency";
                f.urgent = !w.empty();
                if (w.empty()) r.withhold = true;
            } else {  // "???" doubt / repeat request
                f.kind = OrthoKind::RepeatedPunct;
                f.base = "doubt";
                f.ambiguous = true;
            }
            push(f);
        }
        i = j;
    }

    // ---- asterisk: paired emphasis vs lone correction
    {
        std::size_t first = text.find('*');
        if (first != std::string::npos) {
            std::size_t second = text.find('*', first + 1);
            if (second != std::string::npos && second > first + 1) {
                std::string inner = foldText(
                    text.substr(first + 1, second - first - 1));
                std::vector<std::string> iw = splitWords(inner);
                bool nonSpeech = iw.size() == 1 &&
                                 inList(iw[0], kNonSpeech);
                if (!nonSpeech && !iw.empty()) {
                    OrthoFinding f;
                    f.form = text.substr(first, second - first + 1);
                    f.kind = OrthoKind::AsteriskEmphasis;
                    f.base = inner;
                    push(f);
                }
            } else if (second == std::string::npos) {
                // Lone "*word": chat correction of an unstated word.
                std::string rest = foldText(text.substr(first + 1));
                std::vector<std::string> rw = splitWords(rest);
                if (!rw.empty()) {
                    OrthoFinding f;
                    f.form = "*" + rw[0];
                    f.kind = OrthoKind::AsteriskCorrection;
                    f.base = rw[0];
                    f.soleContent = w.size() == 1;
                    f.ambiguous = true;
                    push(f);
                }
            }
        }
    }

    for (const auto& f : r.findings)
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
    r.needsClarification = r.ambiguous;
    r.confidence = r.findings.empty() ? 0.0 : 0.9;
    if (r.needsClarification)
        r.reason = "orthography: doubt/correction/encouragement unstated";
    else if (r.delay)
        r.reason = "orthography: lengthened hesitation, wait";
    else if (r.withhold)
        r.reason = "orthography: sole laughter/agreement/refusal, "
                   "no instruction";
    else if (r.urgent)
        r.reason = "orthography: emphasis reported urgent, clear";
    else if (!r.findings.empty())
        r.reason = "orthography reported, clear";
    return r;
}

}  // namespace lumen::converse19

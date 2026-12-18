// converse18: interjections, hesitation, fillers
// ("ehm" delays, "boh" gates, sole "uffa" is withheld).
#include "lumen/converse18/converse18.hpp"

#include <cctype>
#include <vector>

namespace lumen::converse18 {
namespace {

struct Tok {
    std::string word;  // folded, punctuation stripped
    bool question = false;
};

std::vector<Tok> tokenize(const std::string& text) {
    std::vector<Tok> out;
    std::string cur;
    bool question = false;
    auto flush = [&]() {
        if (!cur.empty()) out.push_back({foldText(cur), question});
        cur.clear();
        question = false;
    };
    for (char c : text) {
        if (std::isalnum(static_cast<unsigned char>(c)) ||
            static_cast<unsigned char>(c) >= 0x80) {
            cur += c;
        } else {
            if (c == '?') question = true;
            if (c != '\'') flush();
        }
    }
    flush();
    return out;
}

bool inList(const std::string& w, const char* const* list, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) if (w == list[i]) return true;
    return false;
}
template <std::size_t N>
bool inList(const std::string& w, const char* const (&list)[N]) {
    return inList(w, list, N);
}

int severity(InterjectionKind k) {
    switch (k) {
        case InterjectionKind::Uncertainty: return 6;
        case InterjectionKind::RepeatRequest: return 5;
        case InterjectionKind::Encouragement: return 4;
        case InterjectionKind::Mistake: return 4;
        case InterjectionKind::Hesitation: return 3;
        case InterjectionKind::Filler: return 2;
        case InterjectionKind::Affect: return 1;
        case InterjectionKind::Agreement: return 1;
        case InterjectionKind::None: return 0;
    }
    return 0;
}

}  // namespace

InterjectionReport analyzeInterjections(const std::string& text) {
    InterjectionReport r;
    const std::vector<Tok> toks = tokenize(text);
    if (toks.empty()) return r;
    std::vector<bool> matched(toks.size(), false);
    struct Raw { std::string form; InterjectionKind kind; std::size_t at;
                 std::size_t len; };
    std::vector<Raw> raw;

    // Phrases first.
    static const struct { const char* a; const char* b;
                          InterjectionKind kind; } kPhrases[] = {
        {"come", "on", InterjectionKind::Encouragement},
        {"lets", "go", InterjectionKind::Encouragement},
        {"eh", "gia", InterjectionKind::Agreement},
        {"ma", "va", InterjectionKind::Affect},
    };
    for (std::size_t i = 0; i + 1 < toks.size(); ++i) {
        if (matched[i] || matched[i + 1]) continue;
        for (const auto& p : kPhrases) {
            if (toks[i].word == p.a && toks[i + 1].word == p.b) {
                raw.push_back({std::string(p.a) + " " + p.b, p.kind, i, 2});
                matched[i] = matched[i + 1] = true;
            }
        }
    }

    static const char* kHesitation[] = {"ehm", "emm", "uh", "um", "uhm",
                                        "er", "mmh", "mmm", "hmm"};
    static const char* kUncertainty[] = {"boh", "mah", "chissa"};
    static const char* kEncourage[] = {"dai", "forza"};
    static const char* kMistake[] = {"ops", "oops"};
    static const char* kAffect[] = {"uffa", "wow", "ah", "oh", "ahi",
                                    "ouch", "evviva", "accidenti", "cavolo"};
    static const char* kAgreement[] = {"appunto", "infatti", "gia"};
    static const char* kFillerAny[] = {"cioe", "insomma", "praticamente"};
    static const char* kFillerInitial[] = {"allora", "dunque", "ecco",
                                           "well", "so", "like"};

    for (std::size_t i = 0; i < toks.size(); ++i) {
        if (matched[i]) continue;
        const std::string& w = toks[i].word;
        InterjectionKind kind = InterjectionKind::None;
        if (inList(w, kHesitation)) kind = InterjectionKind::Hesitation;
        else if (inList(w, kUncertainty)) kind = InterjectionKind::Uncertainty;
        else if (w == "eh" || ((w == "come" || w == "cosa") &&
                               toks.size() == 1))
            kind = InterjectionKind::RepeatRequest;
        else if (inList(w, kEncourage)) kind = InterjectionKind::Encouragement;
        else if (inList(w, kMistake)) kind = InterjectionKind::Mistake;
        else if (inList(w, kAffect)) kind = InterjectionKind::Affect;
        else if (inList(w, kAgreement)) kind = InterjectionKind::Agreement;
        else if (inList(w, kFillerAny)) kind = InterjectionKind::Filler;
        else if (inList(w, kFillerInitial) && i == 0)
            kind = InterjectionKind::Filler;
        if (kind != InterjectionKind::None) {
            raw.push_back({w, kind, i, 1});
            matched[i] = true;
        }
    }

    bool sole = true;
    for (bool m : matched) if (!m) sole = false;

    for (const Raw& item : raw) {
        InterjectionFinding f;
        f.form = item.form;
        f.kind = item.kind;
        f.soleContent = sole;
        f.trailing = item.at + item.len == toks.size();
        switch (item.kind) {
            case InterjectionKind::Hesitation:
                if (sole || f.trailing) r.delay = true;
                break;
            case InterjectionKind::Uncertainty:
                f.ambiguous = true;
                r.needsClarification = true;
                break;
            case InterjectionKind::RepeatRequest:
                // Sole "eh / come? / cosa?" asks for a repeat; a
                // mixed "eh" is affect, not a request.
                if (sole) {
                    f.ambiguous = true;
                    r.needsClarification = true;
                } else {
                    f.kind = InterjectionKind::Affect;
                }
                break;
            case InterjectionKind::Encouragement:
            case InterjectionKind::Mistake:
                if (sole) {
                    f.ambiguous = true;
                    r.needsClarification = true;
                }
                break;
            case InterjectionKind::Affect:
            case InterjectionKind::Agreement:
                if (sole) r.withhold = true;
                break;
            case InterjectionKind::Filler:
                if (sole) r.delay = true;
                break;
            case InterjectionKind::None:
                break;
        }
        if (f.ambiguous) r.ambiguous = true;
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
        r.findings.push_back(f);
    }
    r.confidence = r.findings.empty() ? 0.0 : 0.9;
    if (r.needsClarification)
        r.reason = "uncertainty, repeat request, or sole encouragement/mistake";
    else if (r.delay)
        r.reason = "hesitation or sole filler: speaker not finished";
    else if (r.withhold)
        r.reason = "sole affect/agreement carries no instruction";
    else if (!r.findings.empty())
        r.reason = "interjection reported, instruction stands";
    return r;
}

}  // namespace lumen::converse18

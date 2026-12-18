// converse22: exclamative utterances. Sole interjections
// are converse18, jussive "che si accenda" converse21; the
// exclamative proper ("che luce!", "what a wash!") evaluates
// and instructs nobody.
#include "lumen/converse22/converse22.hpp"

namespace lumen::converse22 {
namespace {

bool inList(const std::string& w, const char* const* list, std::size_t n) {
    for (std::size_t i = 0; i < n; ++i) if (w == list[i]) return true;
    return false;
}
template <std::size_t N>
bool inList(const std::string& w, const char* const (&list)[N]) {
    return inList(w, list, N);
}

const char* const kEvalAdjectives[] = {
    "bello","bella","belli","belle","bel","grande","gran","forte","forti",
    "luminoso","luminosa","buio","buia","scuro","scura","chiaro","chiara",
    "caldo","calda","freddo","fredda","rosso","rossa","blu","verde",
    "bianco","bianca","bright","dark","strong","beautiful","great",
    "loud","warm","cold","red","blue","green","white",
};
const char* const kExclNouns[] = {
    "luce","luci","wash","spot","faretto","faretti","led","strobo",
    "strobe","beam","par","fresnel","sagomatore","testa","laser",
    "proiettore","schermo","fondale","sipario","cue","scena","gruppo",
    "master","canale","buio","colore","effetto","show","spettacolo",
    "fixture","fixtures","lights","light","lamp","head","heads","haze",
    "followspot","blinder","effect","look","rig","stage","palco",
};
// Subjunctive after "che" is jussive (converse21), not an
// exclamative; indicative verbs after "che" are statements.
const char* const kCheVerbs[] = {
    "accenda","accendano","spenga","spengano","sia","siano","fosse",
    "fossero","venga","vengano","faccia","facciano","alzi","abbassi",
    "metta","e","era","sono","c'e","ci",
};
const char* const kDegreeVerbs[] = {
    "brilla","brillano","illumina","scalda","spara","pompa","shines",
    "glows",
};

int severity(ExclKind k) {
    switch (k) {
        case ExclKind::NominalExclamative: return 4;
        case ExclKind::DegreeExclamative: return 3;
        case ExclKind::WhatExclamative: return 2;
        case ExclKind::HowExclamative: return 1;
        case ExclKind::None: return 0;
    }
    return 0;
}

}  // namespace

ExclReport analyzeExclamative(const std::string& text) {
    ExclReport r;
    // The "!" is required: without it the same words are a
    // question or statement for earlier layers.
    if (text.find('!') == std::string::npos) return r;
    std::string folded = foldText(text);
    std::vector<std::string> words = splitWords(folded);
    if (words.empty()) return r;
    bool imperative = hasImperativeVerb(folded);

    auto add = [&](ExclKind kind, const std::string& form) {
        for (const auto& f : r.findings)
            if (f.kind == kind && f.form == form) return;
        ExclFinding f;
        f.form = form;
        f.kind = kind;
        f.resolved = imperative;  // instruction rides along
        f.ambiguous = false;
        r.findings.push_back(f);
    };

    for (std::size_t i = 0; i < words.size(); ++i) {
        const std::string& w = words[i];
        std::string next = i + 1 < words.size() ? words[i + 1] : "";
        std::string next2 = i + 2 < words.size() ? words[i + 2] : "";
        if (w == "che" && !next.empty() && !inList(next, kCheVerbs)) {
            if (inList(next, kExclNouns)) {
                add(ExclKind::NominalExclamative, "che " + next);
            } else if (inList(next, kEvalAdjectives) &&
                       inList(next2, kExclNouns)) {
                add(ExclKind::NominalExclamative,
                    "che " + next + " " + next2);
            } else if (inList(next, kEvalAdjectives)) {
                add(ExclKind::DegreeExclamative, "che " + next);
            }
        } else if ((w == "quanto" || w == "quanta" || w == "quanti" ||
                    w == "quante" || w == "come") && !next.empty()) {
            if ((next == "e" || next == "era" || next == "sono") &&
                inList(next2, kEvalAdjectives))
                add(ExclKind::DegreeExclamative, w + " " + next2);
            else if (inList(next, kEvalAdjectives) ||
                     inList(next, kDegreeVerbs))
                add(ExclKind::DegreeExclamative, w + " " + next);
            else if (w != "come" && inList(next, kExclNouns))
                add(ExclKind::DegreeExclamative, w + " " + next);
        } else if (w == "what" && (next == "a" || next == "an") &&
                   !next2.empty()) {
            std::string next3 = i + 3 < words.size() ? words[i + 3] : "";
            if (inList(next2, kExclNouns))
                add(ExclKind::WhatExclamative, "what a " + next2);
            else if (inList(next2, kEvalAdjectives) &&
                     inList(next3, kExclNouns))
                add(ExclKind::WhatExclamative,
                    "what a " + next2 + " " + next3);
        } else if (w == "how" && inList(next, kEvalAdjectives)) {
            add(ExclKind::HowExclamative, "how " + next);
        }
    }

    if (r.findings.empty()) return r;
    for (const auto& f : r.findings)
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
    // Pure evaluation withholds; an exclamation riding on a
    // real imperative does not block that instruction.
    r.withhold = !imperative;
    r.confidence = 0.9;
    r.reason = r.withhold
        ? "exclamative evaluation, no instruction"
        : "exclamation alongside an imperative";
    return r;
}

}  // namespace lumen::converse22

// converse19: non-actual frames (pretend / simulation /
// dry-run / rehearsal / stage direction / script cue / dream /
// fiction / example instruction / roleplay) + aggregate.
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
const char* const kImperative[] = {
    "accendi","spegni","alza","abbassa","metti","porta","chiudi","apri",
    "turn","set","raise","lower","dim","bring","switch"};
const char* const kVerbForm[] = {
    "accende","spegne","alza","abbassa","mette","entra","esce","guarda",
    "accendi","spegni","turns","enters","exits","looks"};
const char* const kFixture[] = {
    "luce","luci","wash","spot","beam","strobo","par","led","proiettore",
    "scena","sipario","light","lights","fixture"};
const char* const kNonSpeech[] = {
    "ride","risata","applausi","applause","laughs","pausa","pause",
    "silenzio","silence","musica","music","incomprensibile","inaudible"};
const char* const kAssistant[] = {"claudio","lumen","assistente"};

struct FrameDef {
    const char* phrase;
    FrameKind kind;
    bool withhold;   // non-actual: do not execute
    bool ambiguous;  // may still be real: clarify
};
// Longest / most specific first; consumed spans never match twice.
const FrameDef kDefs[] = {
    {"facciamo finta", FrameKind::Pretend, true, false},
    {"fai finta", FrameKind::Pretend, true, false},
    {"fare finta", FrameKind::Pretend, true, false},
    {"fingiamo di", FrameKind::Pretend, true, false},
    {"fingi di", FrameKind::Pretend, true, false},
    {"make believe", FrameKind::Pretend, true, false},
    {"pretend to", FrameKind::Pretend, true, false},
    {"pretend", FrameKind::Pretend, true, false},
    {"come se fossi", FrameKind::Pretend, true, false},
    {"come se fosse", FrameKind::Pretend, true, false},
    {"in modalita simulazione", FrameKind::Simulation, true, false},
    {"in modalita demo", FrameKind::Simulation, true, false},
    {"nella simulazione", FrameKind::Simulation, true, false},
    {"in simulazione", FrameKind::Simulation, true, false},
    {"in simulation", FrameKind::Simulation, true, false},
    {"simula", FrameKind::Simulation, true, false},
    {"simulate", FrameKind::Simulation, true, false},
    {"prova a secco", FrameKind::DryRun, true, false},
    {"a secco", FrameKind::DryRun, true, false},
    {"dry run", FrameKind::DryRun, true, false},
    {"senza accendere davvero", FrameKind::DryRun, true, false},
    {"senza farlo davvero", FrameKind::DryRun, true, false},
    {"prova reale", FrameKind::LiveTest, false, false},
    {"test reale", FrameKind::LiveTest, false, false},
    {"prova vera", FrameKind::LiveTest, false, false},
    {"live test", FrameKind::LiveTest, false, false},
    {"fallo davvero", FrameKind::LiveTest, false, false},
    {"prova generale", FrameKind::Rehearsal, false, true},
    {"durante le prove", FrameKind::Rehearsal, false, true},
    {"alle prove", FrameKind::Rehearsal, false, true},
    {"in prova", FrameKind::Rehearsal, false, true},
    {"in rehearsal", FrameKind::Rehearsal, false, true},
    {"rehearsal", FrameKind::Rehearsal, false, true},
    {"facciamo una prova", FrameKind::Rehearsal, false, true},
    {"ho sognato", FrameKind::DreamReport, true, false},
    {"nel sogno", FrameKind::DreamReport, true, false},
    {"sognavo", FrameKind::DreamReport, true, false},
    {"in my dream", FrameKind::DreamReport, true, false},
    {"i dreamed", FrameKind::DreamReport, true, false},
    {"i dreamt", FrameKind::DreamReport, true, false},
    {"c'era una volta", FrameKind::FictionReport, true, false},
    {"nel film", FrameKind::FictionReport, true, false},
    {"nella storia", FrameKind::FictionReport, true, false},
    {"nel racconto", FrameKind::FictionReport, true, false},
    {"il personaggio", FrameKind::FictionReport, true, false},
    {"in the movie", FrameKind::FictionReport, true, false},
    {"in the story", FrameKind::FictionReport, true, false},
    {"sei un tecnico", FrameKind::Roleplay, false, true},
    {"sei il tecnico", FrameKind::Roleplay, false, true},
    {"fai il tecnico", FrameKind::Roleplay, false, true},
    {"act as", FrameKind::Roleplay, false, true},
    {"you are a technician", FrameKind::Roleplay, false, true},
};

int severity(FrameKind k) {
    if (k == FrameKind::None) return 0;
    switch (k) {
        case FrameKind::Rehearsal: return 6;
        case FrameKind::Roleplay: return 5;
        case FrameKind::Pretend: return 4;
        case FrameKind::Simulation: return 3;
        case FrameKind::ExampleInstruction: return 2;
        default: return 1;
    }
}

}  // namespace

FrameReport analyzeFrame(const std::string& text) {
    FrameReport r;
    std::string folded = foldText(text);
    std::vector<std::string> w = splitWords(folded);
    for (auto& tok : w)  // "secco:" -> "secco"
        while (tok.size() > 1 && tok.back() == ':') tok.pop_back();
    if (w.empty()) return r;
    bool hasImperative = false;
    for (const auto& t : w) if (inList(t, kImperative)) hasImperative = true;

    auto push = [&](FrameFinding f, bool withhold) {
        if (f.ambiguous) r.ambiguous = true;
        if (withhold && !f.resolved) r.withhold = true;
        r.findings.push_back(std::move(f));
    };

    // ---- script speaker label: "MARCO: accendi" (caps word + colon)
    {
        std::string t = trim(text);
        std::size_t colon = t.find(':');
        if (colon != std::string::npos && colon >= 2 && colon <= 24) {
            std::string label = t.substr(0, colon);
            bool caps = true, alpha = false;
            for (char c : label) {
                if (std::isalpha(static_cast<unsigned char>(c))) {
                    alpha = true;
                    if (!std::isupper(static_cast<unsigned char>(c)))
                        caps = false;
                } else if (c != ' ' && c != '\'') caps = false;
            }
            // A clock time ("20:30") is not a label: alpha required.
            if (caps && alpha) {
                FrameFinding f;
                f.form = foldText(label) + ":";
                f.kind = FrameKind::ScriptCue;
                std::vector<std::string> lw = splitWords(foldText(label));
                f.resolved = lw.size() == 1 && inList(lw[0], kAssistant);
                push(f, true);
            }
        }
    }

    // ---- sole bracketed stage direction: "[accende la luce]"
    {
        std::string t = trim(text);
        bool bracketed = t.size() >= 2 &&
            ((t.front() == '[' && t.back() == ']') ||
             (t.front() == '(' && t.back() == ')'));
        if (bracketed) {
            std::vector<std::string> iw =
                splitWords(foldText(t.substr(1, t.size() - 2)));
            for (auto& tok : iw)
                while (tok.size() > 1 && tok.back() == ':') tok.pop_back();
            bool nonSpeech = !iw.empty() && inList(iw[0], kNonSpeech);
            bool aside = iw.size() >= 2 && iw[0] == "a" && iw[1] == "parte";
            bool stagey = false;
            for (const auto& x : iw)
                if (inList(x, kVerbForm) || inList(x, kFixture))
                    stagey = true;
            if (!nonSpeech && !aside && stagey) {
                FrameFinding f;
                f.form = foldText(t);
                f.kind = FrameKind::StageDirection;
                push(f, true);
            }
        }
    }

    // ---- example instruction: "per esempio: accendi il wash"
    // (example *lists* are converse16; here an imperative inside
    // the example must not be executed)
    for (const char* marker : {"per esempio", "ad esempio",
                               "for example"}) {
        if (!containsPhrase(folded, marker)) continue;
        std::size_t pos = folded.find(marker);
        std::vector<std::string> after =
            splitWords(folded.substr(pos + std::string(marker).size()));
        bool imperativeAfter = false;
        for (const auto& x : after)
            if (inList(x, kImperative)) imperativeAfter = true;
        if (imperativeAfter) {
            FrameFinding f;
            f.form = marker;
            f.kind = FrameKind::ExampleInstruction;
            f.resolved = containsPhrase(folded, "fallo davvero") ||
                         containsPhrase(folded, "e fallo");
            push(f, true);
        }
        break;
    }

    // ---- phrase frames, longest first, spans consumed once
    std::vector<bool> consumed(w.size(), false);
    for (const FrameDef& def : kDefs) {
        std::vector<std::string> pw = splitWords(def.phrase);
        if (pw.empty() || pw.size() > w.size()) continue;
        for (std::size_t i = 0; i + pw.size() <= w.size(); ++i) {
            bool match = true;
            for (std::size_t j = 0; j < pw.size(); ++j)
                if (consumed[i + j] || w[i + j] != pw[j]) match = false;
            if (!match) continue;
            for (std::size_t j = 0; j < pw.size(); ++j) consumed[i + j] = true;
            FrameFinding f;
            f.form = def.phrase;
            f.kind = def.kind;
            f.ambiguous = def.ambiguous;
            // A negated frame is an instruction to do it for real:
            // "non fare finta, accendi davvero".
            if (i > 0 && (w[i - 1] == "non" || w[i - 1] == "not" ||
                          w[i - 1] == "don't"))
                f.resolved = true;
            // Dry-run / live-test wording settles a rehearsal frame.
            if (def.kind == FrameKind::Rehearsal &&
                (containsPhrase(folded, "a secco") ||
                 containsPhrase(folded, "dry run") ||
                 containsPhrase(folded, "davvero")))
                f.resolved = true;
            if (f.resolved) f.ambiguous = false;
            push(f, def.withhold);
            break;  // one finding per frame phrase
        }
    }
    (void)hasImperative;

    for (const auto& f : r.findings)
        if (severity(f.kind) > severity(r.kind)) r.kind = f.kind;
    r.needsClarification = r.ambiguous;
    r.confidence = r.findings.empty() ? 0.0 : 0.9;
    if (r.needsClarification)
        r.reason = "frame: rehearsal/roleplay may still be real";
    else if (r.withhold)
        r.reason = "frame: non-actual (pretend/simulated/script/"
                   "dream/example), do not execute";
    else if (!r.findings.empty())
        r.reason = "frame stated live or negated, clear";
    return r;
}

// -------------------------------------------------------------- aggregate
Converse19Report assessConverse19(const std::string& text) {
    Converse19Report r;
    r.agency = analyzeAgency(text);
    r.attachment = analyzeAttachment(text);
    r.orthography = analyzeOrthography(text);
    r.frame = analyzeFrame(text);
    r.needsClarification = r.agency.needsClarification ||
                           r.attachment.needsClarification ||
                           r.orthography.needsClarification ||
                           r.frame.needsClarification;
    r.delay = r.orthography.delay;
    r.withhold = r.agency.withhold || r.orthography.withhold ||
                 r.frame.withhold;
    r.urgent = r.orthography.urgent;
    if (!r.agency.reason.empty() &&
        (r.agency.needsClarification || r.agency.withhold))
        r.reasons.push_back(r.agency.reason);
    if (!r.attachment.reason.empty() && r.attachment.needsClarification)
        r.reasons.push_back(r.attachment.reason);
    if (!r.orthography.reason.empty() &&
        (r.orthography.needsClarification || r.orthography.delay ||
         r.orthography.withhold || r.orthography.urgent))
        r.reasons.push_back(r.orthography.reason);
    if (!r.frame.reason.empty() &&
        (r.frame.needsClarification || r.frame.withhold))
        r.reasons.push_back(r.frame.reason);
    return r;
}

}  // namespace lumen::converse19

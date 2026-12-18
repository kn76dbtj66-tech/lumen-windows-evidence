// converse5: language/style adaptation + dialogue evaluation.
#include "lumen/converse5/converse5.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace lumen::converse5 {

const char* lang5Name(Lang5 l) {
    switch (l) {
        case Lang5::It: return "it";
        case Lang5::En: return "en";
        case Lang5::Mixed: return "mixed";
        case Lang5::Unknown: return "unknown";
    }
    return "unknown";
}

namespace {
int stopwordScore(const std::vector<std::string>& words,
                  const std::set<std::string>& stop) {
    int n = 0;
    for (const auto& w : words)
        if (stop.count(w)) ++n;
    return n;
}
}  // namespace

Lang5 detectLanguage(const std::string& text) {
    static const std::set<std::string> kIt = {
        "il", "lo", "la", "i", "gli", "le", "di", "che", "e", "non",
        "per", "con", "una", "un", "sono", "come", "ma", "anche",
        "questo", "questa", "quelli", "metti", "accendi", "perche",
        "allora", "grazie", "ciao", "si", "del", "della", "nel",
        "alla", "piu", "molto", "quando", "dove", "cosa",
    };
    static const std::set<std::string> kEn = {
        "the", "a", "an", "and", "or", "is", "are", "to", "of", "in",
        "on", "for", "with", "please", "thanks", "hello", "yes", "no",
        "make", "turn", "set", "this", "that", "those", "when",
        "where", "what", "how", "more", "very", "but", "also",
    };
    auto words = splitWords(foldText(text));
    int it = stopwordScore(words, kIt);
    int en = stopwordScore(words, kEn);
    if (it == 0 && en == 0) return Lang5::Unknown;
    if (it > 0 && en > 0) {
        int hi = std::max(it, en), lo = std::min(it, en);
        if (hi < 2 * lo) return Lang5::Mixed;
    }
    return it >= en ? Lang5::It : Lang5::En;
}

StyleProfile analyzeStyle(const std::vector<std::string>& userTurns) {
    StyleProfile p;
    if (userTurns.empty()) return p;
    int itVotes = 0, enVotes = 0, mixedVotes = 0;
    double totalWords = 0.0;
    int formalHits = 0, informalHits = 0;
    static const char* kFormal[] = {
        "lei", "gentilmente", "per favore", "please", "kindly",
        "buongiorno", "buonasera", "good morning", "sir", "madam",
        "scusi", "mi scusi", "potrebbe",
    };
    static const char* kInformal[] = {
        "tu", "ciao", "fra", "dai", "hey", "yo", "thanks", "grazie mille",
        "ok", "vai", "dimmi", "fammi",
    };
    for (const auto& t : userTurns) {
        if (trim(t).empty()) continue;
        ++p.turnsAnalyzed;
        totalWords += (double)splitWords(foldText(t)).size();
        switch (detectLanguage(t)) {
            case Lang5::It: ++itVotes; break;
            case Lang5::En: ++enVotes; break;
            case Lang5::Mixed: ++mixedVotes; break;
            case Lang5::Unknown: break;
        }
        std::string f = foldText(t);
        for (const char* s : kFormal)
            if (containsPhrase(f, s)) ++formalHits;
        for (const char* s : kInformal)
            if (containsPhrase(f, s)) ++informalHits;
    }
    if (p.turnsAnalyzed == 0) return p;
    p.avgWordsPerTurn = totalWords / p.turnsAnalyzed;
    // 4 words/turn -> 0, 40+ -> 1 (log-ish linear clamp).
    p.verbosity = std::clamp((p.avgWordsPerTurn - 4.0) / 36.0, 0.0, 1.0);
    int denom = formalHits + informalHits;
    p.formality = denom == 0
                      ? 0.3
                      : (double)formalHits / (double)denom;
    if (mixedVotes > 0 && mixedVotes >= itVotes && mixedVotes >= enVotes)
        p.lang = Lang5::Mixed;
    else if (itVotes == 0 && enVotes == 0)
        p.lang = Lang5::Unknown;
    else if (itVotes > 0 && enVotes > 0 &&
             std::max(itVotes, enVotes) < 2 * std::min(itVotes, enVotes))
        p.lang = Lang5::Mixed;
    else
        p.lang = itVotes >= enVotes ? Lang5::It : Lang5::En;
    return p;
}

int replyBudgetWords(const StyleProfile& p, double complexity) {
    double c = std::clamp(complexity, 0.0, 1.0);
    double base = 20.0 + 140.0 * c;              // topic-driven
    double adapted = base * (0.6 + 0.8 * p.verbosity);
    return (int)std::clamp(std::round(adapted), 15.0, 220.0);
}

std::string styleInstruction(const StyleProfile& p, double complexity) {
    int budget = replyBudgetWords(p, complexity);
    bool it = p.lang != Lang5::En;  // Mixed/Unknown default to IT (house)
    if (it) {
        std::string s = "Rispondi in italiano, tono ";
        s += p.formality >= 0.6 ? "formale (Lei)" : "informale (tu)";
        s += ", max ~" + std::to_string(budget) + " parole.";
        if (p.lang == Lang5::Mixed)
            s += " L'utente mescola inglese: termini tecnici in inglese ok.";
        return s;
    }
    std::string s = "Reply in English, ";
    s += p.formality >= 0.6 ? "formal tone" : "informal tone";
    s += ", max ~" + std::to_string(budget) + " words.";
    return s;
}

// --------------------------------------------------------- evaluation
namespace {
double percentile(std::vector<double> values, double q) {
    if (values.empty()) return -1.0;
    std::sort(values.begin(), values.end());
    double rank = q * (double)(values.size() - 1);
    std::size_t lo = (std::size_t)std::floor(rank);
    std::size_t hi = (std::size_t)std::ceil(rank);
    if (lo == hi) return values[lo];
    return values[lo] + (values[hi] - values[lo]) * (rank - (double)lo);
}
}  // namespace

EvalReport evaluateDialogue(const std::vector<EvalTurn>& turns) {
    EvalReport r;
    int questions = 0, answered = 0, clarifications = 0, repairs = 0;
    int confRequired = 0, confObtained = 0;
    std::vector<double> latencies;
    for (const auto& t : turns) {
        if (t.isUser) {
            ++r.userTurns;
            if (t.isQuestion) {
                ++questions;
                if (t.answered) ++answered;
            }
            if (t.repair) ++repairs;
        } else {
            ++r.assistantTurns;
            if (t.clarification) ++clarifications;
            if (t.latencyMs >= 0) latencies.push_back(t.latencyMs);
        }
        if (t.confirmationRequired) {
            ++confRequired;
            if (t.confirmationObtained) ++confObtained;
        }
    }
    r.answeredRate = questions ? (double)answered / questions : 1.0;
    r.clarificationRate =
        r.assistantTurns ? (double)clarifications / r.assistantTurns : 0.0;
    r.repairRate = r.userTurns ? (double)repairs / r.userTurns : 0.0;
    r.confirmationCompliance =
        confRequired ? (double)confObtained / confRequired : 1.0;
    r.latencyP50Ms = percentile(latencies, 0.50);
    r.latencyP95Ms = percentile(latencies, 0.95);

    // Weighted score: answering and confirmation compliance dominate;
    // clarification is healthy in moderation (ideal <= 0.25), repairs
    // signal misunderstanding.
    double clarifyPenalty =
        std::clamp((r.clarificationRate - 0.25) / 0.75, 0.0, 1.0);
    r.score = 100.0 * (0.40 * r.answeredRate +
                       0.30 * r.confirmationCompliance +
                       0.15 * (1.0 - r.repairRate) +
                       0.15 * (1.0 - clarifyPenalty));
    if (r.answeredRate < 0.8) r.flags.push_back("low answered rate");
    if (r.confirmationCompliance < 1.0)
        r.flags.push_back("confirmation compliance below 100%");
    if (r.repairRate > 0.2) r.flags.push_back("high repair rate");
    if (r.clarificationRate > 0.5)
        r.flags.push_back("excessive clarification");
    if (r.latencyP95Ms > 3000.0) r.flags.push_back("latency p95 over 3s");
    return r;
}

std::vector<std::string> regressionsVs(const EvalReport& cur,
                                       const EvalReport& base,
                                       double rateTolerance) {
    std::vector<std::string> out;
    auto rate = [&](const char* name, double c, double b, bool higherBad) {
        bool bad = higherBad ? (c > b + rateTolerance)
                             : (c < b - rateTolerance);
        if (bad) out.push_back(std::string(name) + " regressed");
    };
    rate("answeredRate", cur.answeredRate, base.answeredRate, false);
    rate("clarificationRate", cur.clarificationRate, base.clarificationRate,
         true);
    rate("repairRate", cur.repairRate, base.repairRate, true);
    rate("confirmationCompliance", cur.confirmationCompliance,
         base.confirmationCompliance, false);
    if (base.latencyP95Ms > 0 && cur.latencyP95Ms > 0 &&
        cur.latencyP95Ms > base.latencyP95Ms * 1.25)
        out.push_back("latencyP95 regressed");
    if (cur.score < base.score - 5.0) out.push_back("score regressed");
    return out;
}

}  // namespace lumen::converse5

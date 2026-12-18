#include "lumen/converse4/converse4.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace lumen::converse4 {
namespace {

bool hasAny(const std::string& folded, std::initializer_list<const char*> ps) {
    for (const char* p : ps)
        if (folded.find(p) != std::string::npos) return true;
    return false;
}
bool isQuestion(const std::string& text) {
    return trim(text).find('?') != std::string::npos;
}
bool isAbstention(const std::string& folded) {
    return hasAny(folded, {"non lo so", "non so", "non ho trovato",
                           "non sono sicuro", "i don't know", "i do not know",
                           "not sure", "no evidence", "nessuna evidenza",
                           "non posso rispondere"});
}
void pushUnique(std::vector<std::string>& v, const std::string& item) {
    std::string f = foldText(trim(item));
    for (const auto& x : v)
        if (foldText(trim(x)) == f) return;
    v.push_back(trim(item));
}
std::vector<std::string> words(const std::string& folded) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : folded) {
        if (std::isalnum((unsigned char)c)) cur += c;
        else {
            if (!cur.empty()) out.push_back(cur);
            cur.clear();
        }
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
const std::set<std::string>& stopwords() {
    static const std::set<std::string> sw = {
        // IT
        "che", "con", "per", "una", "uno", "del", "della", "delle", "dei",
        "gli", "le", "il", "lo", "la", "di", "da", "in", "su", "e", "o",
        "ma", "se", "non", "come", "questo", "questa", "questi", "quelle",
        "quelli", "anche", "sono", "essere", "fare", "fai", "metti",
        "vorrei", "voglio", "puoi", "deve", "delle", "nel", "nella",
        // EN
        "the", "and", "for", "with", "that", "this", "those", "these",
        "from", "into", "make", "put", "please", "want", "would", "can",
        "you", "are", "is", "to", "of", "on", "in", "a", "an", "it",
    };
    return sw;
}
}  // namespace

ConversationSummary summarize(const std::vector<TurnRecord>& turns) {
    ConversationSummary s;
    std::map<std::string, int> freq;
    for (std::size_t i = 0; i < turns.size(); ++i) {
        const auto& t = turns[i];
        if (t.role == Role::User) ++s.userTurns;
        if (t.role == Role::Assistant) ++s.assistantTurns;
        std::string f = foldText(t.text);
        for (const auto& w : words(f))
            if (w.size() >= 4 && !stopwords().count(w)) ++freq[w];

        if (t.role == Role::User && isQuestion(t.text)) {
            bool answered = false;
            for (std::size_t j = i + 1; j < turns.size(); ++j) {
                if (turns[j].role == Role::Assistant) {
                    answered = !isAbstention(foldText(turns[j].text));
                    break;
                }
                if (turns[j].role == Role::User) break;
            }
            if (!answered) pushUnique(s.openQuestions, t.text);
        }
        if (hasAny(f, {"deciso", "decidiamo", "confermato", "confermo",
                       "va bene cosi", "perfetto cosi", "decided",
                       "confirmed", "agreed", "let's go with",
                       "andiamo con"}))
            pushUnique(s.decisions, t.text);
        if (hasAny(f, {"assumo", "suppongo", "presumo", "ipotizzo",
                       "assuming", "i assume", "presumably",
                       "in mancanza", "default"}))
            pushUnique(s.assumptions, t.text);
        if (hasAny(f, {"da fare", "ricordati", "ricorda di", "todo",
                       "to do", "action:", "prepara", "verifica che",
                       "controlla che", "remember to", "make sure"}))
            pushUnique(s.actionItems, t.text);
    }
    std::vector<std::pair<std::string, int>> ranked(freq.begin(), freq.end());
    std::sort(ranked.begin(), ranked.end(),
              [](const auto& a, const auto& b) {
                  if (a.second != b.second) return a.second > b.second;
                  return a.first < b.first;
              });
    for (std::size_t i = 0; i < ranked.size() && i < 8; ++i)
        if (ranked[i].second >= 2) s.topics.push_back(ranked[i].first);
    return s;
}

std::string renderSummary(const ConversationSummary& s,
                          const std::string& lang) {
    bool it = lang != "en";
    std::string out;
    auto section = [&](const char* titleIt, const char* titleEn,
                       const std::vector<std::string>& items) {
        out += it ? titleIt : titleEn;
        out += ":\n";
        if (items.empty()) out += it ? "  (nessuno)\n" : "  (none)\n";
        for (const auto& x : items) out += "  - " + x + "\n";
    };
    section("Decisioni", "Decisions", s.decisions);
    section("Domande aperte", "Open questions", s.openQuestions);
    section("Assunzioni", "Assumptions", s.assumptions);
    section("Da fare", "Action items", s.actionItems);
    out += it ? "Temi: " : "Topics: ";
    for (std::size_t i = 0; i < s.topics.size(); ++i) {
        if (i) out += ", ";
        out += s.topics[i];
    }
    if (s.topics.empty()) out += it ? "(nessuno)" : "(none)";
    out += '\n';
    return out;
}

HealthReport analyzeHealth(const std::vector<TurnRecord>& turns) {
    HealthReport h;
    std::map<std::string, int> userCounts;
    int frustrationHits = 0, userTurns = 0;
    for (const auto& t : turns) {
        if (t.role != Role::User) continue;
        ++userTurns;
        std::string f = foldText(trim(t.text));
        if (!f.empty()) ++userCounts[f];
        if (hasAny(f, {"non funziona", "ancora", "di nuovo", "uffa",
                       "frustr", "inutile", "sbagliato", "hai capito male",
                       "not working", "again", "useless", "wrong",
                       "you misunderstood", "come on", "dai su"}))
            ++frustrationHits;
    }
    for (const auto& [_, c] : userCounts)
        if (c >= 2) h.repeatedTurns += c - 1;
    for (const auto& [_, c] : userCounts)
        if (c >= 3) h.loopDetected = true;
    if (userTurns > 0)
        h.frustrationScore =
            std::min(1.0, (double)frustrationHits / userTurns * 1.5 +
                              (h.loopDetected ? 0.3 : 0.0));
    h.escalateSuggested = h.loopDetected || h.frustrationScore >= 0.6;
    if (h.loopDetected) h.notes.push_back("repetition loop detected");
    if (h.frustrationScore >= 0.6)
        h.notes.push_back("high frustration signals");
    if (h.escalateSuggested)
        h.notes.push_back("suggest clarification or human handoff");

    for (std::size_t i = 0; i < turns.size(); ++i) {
        if (turns[i].role != Role::User || !isQuestion(turns[i].text))
            continue;
        bool answered = false;
        for (std::size_t j = i + 1; j < turns.size(); ++j) {
            if (turns[j].role == Role::Assistant) {
                answered = !isAbstention(foldText(turns[j].text));
                break;
            }
            if (turns[j].role == Role::User) break;
        }
        if (!answered) h.unansweredQuestions.push_back(trim(turns[i].text));
    }

    if (turns.size() >= 4) {
        std::set<std::string> a, b;
        std::size_t half = turns.size() / 2;
        for (std::size_t i = 0; i < turns.size(); ++i) {
            auto& dst = i < half ? a : b;
            for (const auto& w : words(foldText(turns[i].text)))
                if (w.size() >= 4 && !stopwords().count(w)) dst.insert(w);
        }
        std::size_t inter = 0;
        for (const auto& w : a)
            if (b.count(w)) ++inter;
        std::size_t uni = a.size() + b.size() - inter;
        h.topicDrift = uni ? 1.0 - (double)inter / (double)uni : 0.0;
        if (h.topicDrift > 0.85)
            h.notes.push_back("strong topic drift between halves");
    }
    return h;
}

RepairPlan detectRepair(const std::string& text) {
    RepairPlan p;
    std::string f = foldText(text);
    struct Pat { const char* phrase; bool italian; };
    static const Pat kPats[] = {
        {"no, intendevo", true}, {"no intendevo", true},
        {"intendevo dire", true}, {"non quello", true},
        {"non quella", true}, {"hai capito male", true},
        {"mi sono spiegato male", true}, {"volevo dire", true},
        {"no, i meant", false}, {"no i meant", false},
        {"i meant to say", false}, {"not that", false},
        {"you misunderstood", false}, {"that's not what i", false},
        {"that is not what i", false},
    };
    for (const auto& pat : kPats) {
        std::size_t pos = f.find(pat.phrase);
        if (pos == std::string::npos) continue;
        p.isCorrection = true;
        p.confidence = 0.9;
        // Corrected content: text after the pattern in the ORIGINAL
        // (folding is length-preserving for ASCII; accented chars may
        // shift offsets, so fall back to whole text if out of range).
        std::size_t after = pos + std::string(pat.phrase).size();
        std::string rest =
            after < text.size() ? trim(text.substr(after)) : "";
        while (!rest.empty() &&
               (rest[0] == ':' || rest[0] == ',' || rest[0] == ' '))
            rest.erase(rest.begin());
        p.correctedText = rest.empty() ? trim(text) : rest;
        if (pat.italian)
            p.suggestedReply =
                "Scusa, ho capito male. Allora: " + p.correctedText +
                " — giusto così?";
        else
            p.suggestedReply = "Sorry, I misunderstood. So: " +
                               p.correctedText + " — is that right?";
        return p;
    }
    return p;
}

}  // namespace lumen::converse4

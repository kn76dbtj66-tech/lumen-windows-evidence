// converse7: utils + speech-act pragmatics.
#include "lumen/converse7/converse7.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>

namespace lumen::converse7 {

std::uint64_t fnv1a64(const std::string& s) {
    std::uint64_t h = 1469598103934665603ull;
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    return h;
}

std::string foldText(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char d = static_cast<unsigned char>(s[i + 1]);
            char base = 0;
            if ((d >= 0xA0 && d <= 0xA5) || (d >= 0x80 && d <= 0x85)) base = 'a';
            else if (d == 0xA7 || d == 0x87) base = 'c';
            else if ((d >= 0xA8 && d <= 0xAB) || (d >= 0x88 && d <= 0x8B)) base = 'e';
            else if ((d >= 0xAC && d <= 0xAF) || (d >= 0x8C && d <= 0x8F)) base = 'i';
            else if (d == 0xB1 || d == 0x91) base = 'n';
            else if ((d >= 0xB2 && d <= 0xB6) || (d >= 0x92 && d <= 0x96)) base = 'o';
            else if ((d >= 0xB9 && d <= 0xBC) || (d >= 0x99 && d <= 0x9C)) base = 'u';
            else if (d == 0xBD || d == 0xBF || d == 0x9D) base = 'y';
            if (base) { out += base; i += 2; continue; }
        }
        // Apostrophe variants normalise to ASCII ' so "meta'" matches.
        if (c == 0xE2 && i + 2 < s.size() &&
            static_cast<unsigned char>(s[i + 1]) == 0x80 &&
            (static_cast<unsigned char>(s[i + 2]) == 0x99 ||
             static_cast<unsigned char>(s[i + 2]) == 0x98)) {
            out += '\'';
            i += 3;
            continue;
        }
        out += static_cast<char>(std::tolower(c));
        ++i;
    }
    return out;
}

std::string trim(const std::string& s) {
    std::size_t a = 0, b = s.size();
    while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
    while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
    return s.substr(a, b - a);
}

std::vector<std::string> splitWords(const std::string& s) {
    std::vector<std::string> out;
    std::string cur;
    for (char c : s) {
        if (std::isspace(static_cast<unsigned char>(c))) {
            if (!cur.empty()) { out.push_back(cur); cur.clear(); }
        } else cur += c;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}

std::string escapeField(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '\\': out += "\\\\"; break;
            case '\t': out += "\\t"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case ',': out += "\\,"; break;
            default: out += c;
        }
    }
    return out;
}

std::optional<std::string> unescapeField(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] != '\\') { out += s[i]; continue; }
        if (++i >= s.size()) return std::nullopt;
        switch (s[i]) {
            case '\\': out += '\\'; break;
            case 't': out += '\t'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case ',': out += ','; break;
            default: return std::nullopt;
        }
    }
    return out;
}

double clamp01(double v) {
    if (!(v >= 0.0)) return 0.0;  // also NaN
    return v > 1.0 ? 1.0 : v;
}

bool containsPhrase(const std::string& hay, const std::string& needle) {
    if (needle.empty() || needle.size() > hay.size()) return false;
    auto boundary = [](char c) {
        return !std::isalnum(static_cast<unsigned char>(c)) && c != '\'';
    };
    for (std::size_t pos = hay.find(needle); pos != std::string::npos;
         pos = hay.find(needle, pos + 1)) {
        bool left = pos == 0 || boundary(hay[pos - 1]);
        std::size_t end = pos + needle.size();
        bool right = end == hay.size() || boundary(hay[end]);
        if (left && right) return true;
    }
    return false;
}

std::optional<double> parseSmallNumber(const std::string& token) {
    std::string t = foldText(trim(token));
    // Strip surrounding punctuation.
    while (!t.empty() && !std::isalnum(static_cast<unsigned char>(t.front())))
        t.erase(t.begin());
    while (!t.empty() && !std::isalnum(static_cast<unsigned char>(t.back())))
        t.pop_back();
    if (t.empty()) return std::nullopt;
    bool digits = std::all_of(t.begin(), t.end(), [](char c) {
        return std::isdigit(static_cast<unsigned char>(c));
    });
    if (digits) {
        double v = 0;
        for (char c : t) v = v * 10 + (c - '0');
        return v <= 999.0 ? std::optional<double>(v) : std::nullopt;
    }
    static const std::map<std::string, double> words = {
        {"zero", 0}, {"uno", 1}, {"una", 1}, {"one", 1}, {"due", 2},
        {"two", 2}, {"tre", 3}, {"three", 3}, {"quattro", 4}, {"four", 4},
        {"cinque", 5}, {"five", 5}, {"sei", 6}, {"six", 6}, {"sette", 7},
        {"seven", 7}, {"otto", 8}, {"eight", 8}, {"nove", 9}, {"nine", 9},
        {"dieci", 10}, {"ten", 10}, {"undici", 11}, {"eleven", 11},
        {"dodici", 12}, {"twelve", 12}, {"tredici", 13}, {"thirteen", 13},
        {"quattordici", 14}, {"fourteen", 14}, {"quindici", 15},
        {"fifteen", 15}, {"sedici", 16}, {"sixteen", 16},
        {"diciassette", 17}, {"seventeen", 17}, {"diciotto", 18},
        {"eighteen", 18}, {"diciannove", 19}, {"nineteen", 19},
        {"venti", 20}, {"twenty", 20}, {"trenta", 30}, {"thirty", 30},
        {"quaranta", 40}, {"forty", 40}, {"cinquanta", 50}, {"fifty", 50},
        {"sessanta", 60}, {"sixty", 60}, {"settanta", 70}, {"seventy", 70},
        {"ottanta", 80}, {"eighty", 80}, {"novanta", 90}, {"ninety", 90},
        {"cento", 100}, {"hundred", 100},
    };
    auto it = words.find(t);
    if (it == words.end()) return std::nullopt;
    return it->second;
}

// ----------------------------------------------------------- speech acts
const char* speechActName(SpeechAct a) {
    switch (a) {
        case SpeechAct::Assert: return "assert";
        case SpeechAct::AskInfo: return "ask-info";
        case SpeechAct::AskConfirm: return "ask-confirm";
        case SpeechAct::RequestAction: return "request-action";
        case SpeechAct::RequestPermission: return "request-permission";
        case SpeechAct::Offer: return "offer";
        case SpeechAct::Promise: return "promise";
        case SpeechAct::Apologize: return "apologize";
        case SpeechAct::Thank: return "thank";
        case SpeechAct::Greet: return "greet";
        case SpeechAct::Farewell: return "farewell";
        case SpeechAct::Correct: return "correct";
        case SpeechAct::Complain: return "complain";
        case SpeechAct::UrgentStop: return "urgent-stop";
        case SpeechAct::Unknown: return "unknown";
    }
    return "unknown";
}

std::optional<SpeechAct> speechActFromName(const std::string& name) {
    for (auto a : {SpeechAct::Assert, SpeechAct::AskInfo,
                   SpeechAct::AskConfirm, SpeechAct::RequestAction,
                   SpeechAct::RequestPermission, SpeechAct::Offer,
                   SpeechAct::Promise, SpeechAct::Apologize,
                   SpeechAct::Thank, SpeechAct::Greet, SpeechAct::Farewell,
                   SpeechAct::Correct, SpeechAct::Complain,
                   SpeechAct::UrgentStop, SpeechAct::Unknown})
        if (name == speechActName(a)) return a;
    return std::nullopt;
}

const char* questionKindName(QuestionKind k) {
    switch (k) {
        case QuestionKind::Wh: return "wh";
        case QuestionKind::YesNo: return "yes-no";
        case QuestionKind::Choice: return "choice";
        case QuestionKind::Tag: return "tag";
        case QuestionKind::None: return "none";
    }
    return "none";
}

namespace {
bool anyPhrase(const std::string& f, std::initializer_list<const char*> ps,
               std::vector<std::string>* signals = nullptr) {
    bool hit = false;
    for (const char* p : ps)
        if (containsPhrase(f, p)) {
            hit = true;
            if (signals) signals->push_back(p);
        }
    return hit;
}
bool startsWithPhrase(const std::string& f, const char* p) {
    std::string t = trim(f);
    std::string needle = p;
    if (t.rfind(needle, 0) != 0) return false;
    return t.size() == needle.size() ||
           !std::isalnum(static_cast<unsigned char>(t[needle.size()]));
}
}  // namespace

ActAnalysis classifyAct(const std::string& text) {
    ActAnalysis out;
    std::string f = foldText(trim(text));
    if (f.empty()) return out;
    bool question = f.find('?') != std::string::npos;
    auto& sig = out.signals;

    // ---- dimensions, independent of the act itself
    double polite = 0.0;
    if (anyPhrase(f, {"per favore", "please", "per cortesia"})) polite += 0.45;
    if (anyPhrase(f, {"grazie", "thanks", "thank you"})) polite += 0.3;
    if (anyPhrase(f, {"potresti", "potrebbe", "could you", "would you",
                      "ti dispiacerebbe", "would you mind"}))
        polite += 0.35;
    if (anyPhrase(f, {"scusa", "scusi", "sorry", "excuse me"})) polite += 0.2;
    out.politeness = clamp01(polite);

    double urgent = 0.0;
    if (anyPhrase(f, {"subito", "immediatamente", "urgente", "urgent",
                      "asap", "right now", "immediately", "veloce",
                      "quickly", "hurry", "sbrigati"}))
        urgent += 0.6;
    if (anyPhrase(f, {"adesso", "now", "ora"})) urgent += 0.3;
    if (f.find('!') != std::string::npos) urgent += 0.25;
    if (std::count(f.begin(), f.end(), '!') >= 2) urgent += 0.2;
    out.urgency = clamp01(urgent);

    out.hedged = anyPhrase(f, {"forse", "magari", "probabilmente", "maybe",
                               "perhaps", "probably", "credo che",
                               "i think", "mi sembra", "se possibile",
                               "if possible"});

    // ---- presuppositions: premises smuggled into the utterance
    auto presuppose = [&](std::initializer_list<const char*> ps,
                          const char* tag) {
        if (anyPhrase(f, ps) &&
            std::find(out.presuppositions.begin(), out.presuppositions.end(),
                      tag) == out.presuppositions.end())
            out.presuppositions.push_back(tag);
    };
    presuppose({"perche hai", "perche e'", "perche avete", "why did",
                "why is", "why are", "quando hai", "quando e'", "when did",
                "chi ha", "who did", "come hai fatto", "how did you"},
               "event-happened");
    presuppose({"di nuovo", "again", "un'altra volta", "another time"},
               "prior-occurrence");
    presuppose({"ancora", "still", "continua a", "keeps"},
               "continuation");
    presuppose({"smetti di", "stop doing", "basta con", "quit"},
               "ongoing-action");
    presuppose({"riprova", "retry", "rifai", "redo", "riaccendi",
                "turn back on"},
               "prior-state");

    // ---- question kind
    if (question) {
        if (anyPhrase(f, {"vero", "giusto", "right", "isn't it", "no"}) &&
            (f.find(", vero") != std::string::npos ||
             f.find(", giusto") != std::string::npos ||
             f.find(", right") != std::string::npos ||
             f.find("isn't it") != std::string::npos))
            out.question = QuestionKind::Tag;
        else if ((containsPhrase(f, "o") || containsPhrase(f, "or") ||
                  containsPhrase(f, "oppure")) &&
                 splitWords(f).size() >= 4)
            out.question = QuestionKind::Choice;
        else if (anyPhrase(f, {"chi", "cosa", "che cosa", "quando", "dove",
                               "perche", "come", "quanto", "quanta",
                               "quanti", "quale", "quali", "who", "what",
                               "when", "where", "why", "how", "which",
                               "whose", "whom"}))
            out.question = QuestionKind::Wh;
        else
            out.question = QuestionKind::YesNo;
    }

    auto set = [&](SpeechAct act, double conf, bool indirect = false) {
        out.act = act;
        out.confidence = conf;
        out.indirect = indirect;
        return out;
    };

    // ---- act, in priority order
    if (anyPhrase(f, {"ferma tutto", "stop everything", "emergenza",
                      "emergency", "fermati", "halt", "stop stop"},
                  &sig) ||
        startsWithPhrase(f, "stop"))
        return set(SpeechAct::UrgentStop, 0.95);

    bool shortUtterance = splitWords(f).size() <= 5;
    if (anyPhrase(f, {"scusa", "scusi", "mi dispiace", "sorry",
                      "i apologize", "perdono"}, &sig) &&
        !anyPhrase(f, {"scusa ma", "sorry but"}))
        return set(SpeechAct::Apologize, 0.9);
    if (anyPhrase(f, {"grazie mille", "grazie", "thank you", "thanks"},
                  &sig) &&
        shortUtterance)
        return set(SpeechAct::Thank, 0.9);
    if (anyPhrase(f, {"arrivederci", "a presto", "goodbye", "see you",
                      "buona serata", "buona notte", "good night"}, &sig) ||
        (startsWithPhrase(f, "ciao") && shortUtterance &&
         anyPhrase(f, {"a dopo", "a domani", "see"})))
        return set(SpeechAct::Farewell, 0.9);
    if ((startsWithPhrase(f, "ciao") || startsWithPhrase(f, "hello") ||
         startsWithPhrase(f, "hi") || startsWithPhrase(f, "buongiorno") ||
         startsWithPhrase(f, "buonasera") ||
         startsWithPhrase(f, "good morning") ||
         startsWithPhrase(f, "good evening") ||
         startsWithPhrase(f, "salve")) &&
        shortUtterance)
        return set(SpeechAct::Greet, 0.9);

    if (anyPhrase(f, {"intendevo", "non quello", "non intendevo",
                      "volevo dire", "actually i meant", "i meant",
                      "correzione", "no aspetta", "wait no",
                      "non e' cosi", "that's not what"}, &sig))
        return set(SpeechAct::Correct, 0.9);

    if (anyPhrase(f, {"prometto", "i promise", "lo faccio io",
                      "ci penso io", "i will do it", "i'll do it",
                      "garantisco", "you have my word"}, &sig))
        return set(SpeechAct::Promise, 0.9);

    if (anyPhrase(f, {"vuoi che", "volete che", "shall i", "want me to",
                      "posso aiutarti", "can i help", "ti aiuto",
                      "need a hand", "serve una mano"}, &sig))
        return set(SpeechAct::Offer, 0.85);

    if (anyPhrase(f, {"posso", "may i", "can i", "is it ok if",
                      "va bene se", "e' possibile per me",
                      "am i allowed"}, &sig) &&
        question)
        return set(SpeechAct::RequestPermission, 0.85);

    if (question && anyPhrase(f, {"confermi", "confermate", "are you sure",
                                  "sei sicuro", "sei sicura", "sicuro",
                                  "confirm", "procedo", "shall we proceed",
                                  "va bene cosi", "is that ok"}, &sig))
        return set(SpeechAct::AskConfirm, 0.85);
    if (out.question == QuestionKind::Tag)
        return set(SpeechAct::AskConfirm, 0.7);

    bool indirectRequest = anyPhrase(
        f, {"potresti", "potrebbe", "could you", "would you",
            "ti dispiacerebbe", "would you mind", "mi fai", "mi faresti",
            "can you please", "puoi per favore"}, &sig);
    if (indirectRequest)
        return set(SpeechAct::RequestAction, 0.85, true);

    if (question)
        return set(SpeechAct::AskInfo,
                   out.question == QuestionKind::Wh ? 0.85 : 0.75);

    static const char* imperatives[] = {
        "apri", "chiudi", "accendi", "spegni", "alza", "abbassa", "metti",
        "togli", "imposta", "seleziona", "mostra", "nascondi", "salva",
        "carica", "crea", "elimina", "aggiungi", "rimuovi", "avvia",
        "ferma", "pausa", "riprendi", "cambia", "sposta", "copia",
        "open", "close", "turn", "raise", "lower", "set", "select",
        "show", "hide", "save", "load", "create", "delete", "add",
        "remove", "start", "pause", "resume", "change", "move", "copy",
        "dimmi", "tell me", "fammi vedere", "let me see",
    };
    for (const char* v : imperatives)
        if (startsWithPhrase(f, v)) {
            sig.push_back(v);
            return set(SpeechAct::RequestAction, 0.8);
        }
    if (anyPhrase(f, {"per favore", "please"}, &sig) &&
        splitWords(f).size() >= 2)
        return set(SpeechAct::RequestAction, 0.6, true);

    if (anyPhrase(f, {"non funziona", "doesn't work", "does not work",
                      "e' rotto", "is broken", "che schifo", "terrible",
                      "pessimo", "awful", "sono stufo", "fed up",
                      "non va bene", "not good enough"}, &sig))
        return set(SpeechAct::Complain, 0.8);

    return set(SpeechAct::Assert, 0.55);
}

}  // namespace lumen::converse7

// LUMEN converse2 — tech-help routing (mirrors ai/techhelp routes).
#include "lumen/converse2/converse2.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <regex>
#include <set>
#include <utility>

namespace lumen::converse2 {
namespace {
std::string fold(const std::string& s) {
    std::string out;
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {
            unsigned char d = static_cast<unsigned char>(s[i + 1]);
            char base = 0;
            if ((d >= 0xA0 && d <= 0xA5) || (d >= 0x80 && d <= 0x85)) base = 'a';
            else if (d == 0xA8 || d == 0xA9 || d == 0x88 || d == 0x89) base = 'e';
            else if (d == 0xAC || d == 0xAD || d == 0x8C || d == 0x8D) base = 'i';
            else if (d == 0xB2 || d == 0xB3 || d == 0x92 || d == 0x93) base = 'o';
            else if (d == 0xB9 || d == 0xBA || d == 0x99 || d == 0x9A) base = 'u';
            else if (d == 0xA7 || d == 0x87) base = 'c';
            if (base) { out += base; i += 2; continue; }
        }
        if (c == 0xE2 && i + 2 < s.size() &&
            static_cast<unsigned char>(s[i + 1]) == 0x80 &&
            static_cast<unsigned char>(s[i + 2]) == 0x99) {
            out += '\''; i += 3; continue;
        }
        out += static_cast<char>(std::tolower(c));
        ++i;
    }
    return out;
}
bool isWordChar(char c) { return std::isalnum(static_cast<unsigned char>(c)); }
bool has(const std::string& f, const std::string& phrase) {
    std::size_t pos = 0;
    while ((pos = f.find(phrase, pos)) != std::string::npos) {
        bool l = pos == 0 || !isWordChar(f[pos - 1]);
        std::size_t e = pos + phrase.size();
        bool r = e >= f.size() || !isWordChar(f[e]);
        if (l && r) return true;
        pos += 1;
    }
    return false;
}
bool hasAny(const std::string& f, std::initializer_list<const char*> ps) {
    for (const char* p : ps) if (has(f, p)) return true;
    return false;
}
// First matching marker (for the audit signal list).
std::string firstMatch(const std::string& f,
                       std::initializer_list<const char*> ps) {
    for (const char* p : ps) if (has(f, p)) return p;
    return "";
}
const std::map<std::string, std::string>& synonyms() {
    static const std::map<std::string, std::string> t = {
        {"strobo", "strobe"}, {"fari", "fixtures"}, {"faro", "fixture"},
        {"luci", "lights lighting"}, {"luce", "light"}, {"palco", "stage"},
        {"gruppo", "group"}, {"gruppi", "groups"}, {"effetto", "effect"},
        {"effetti", "effects"}, {"colore", "color colour"},
        {"colori", "colors palette"}, {"fumo", "haze fog"},
        {"buio", "blackout dark"}, {"nero", "black dark"},
        {"salvare", "save"}, {"salvataggio", "save project"},
        {"caricare", "load"}, {"lento", "slow performance"},
        {"scatti", "stutter performance"}, {"bloccato", "freeze stuck"},
        {"specchia", "mirror"}, {"specchiano", "mirror"},
        {"adattatore", "adapter"}, {"uscita", "output"},
        {"sicurezza", "safety"}, {"matrimonio", "wedding"},
        {"concerto", "concert"}, {"serata", "night event"},
        {"teste mobili", "moving heads"}, {"macchina del fumo", "haze machine"},
        {"non funziona", "not working troubleshooting"},
        {"non va", "not working troubleshooting"},
        {"errore", "error"}, {"problema", "problem troubleshooting"},
        {"canali", "channels dmx"}, {"indirizzo", "address patch"},
        {"patchare", "patch"}, {"intensita", "intensity dimmer"},
        {"movimento", "movement pan tilt"}, {"velocita", "speed rate"},
        {"scena", "scene cue"}, {"sequenza", "sequence chase"},
        {"manuale", "manual"}, {"funzione", "feature"},
        {"stato", "status"}, {"bloccata", "blocked"}, {"bloccato2", "blocked"},
        {"pianificata", "planned"}, {"manca", "missing gap"},
        {"microfono", "microphone audio input"},
        {"audio", "audio"}, {"musica", "music"},
        {"schermo", "screen display"}, {"finestra", "window page"},
        {"scorciatoia", "shortcut keyboard"}, {"tastiera", "keyboard"},
        {"rete", "network"}, {"collegato", "connected connection"},
        {"perso", "lost"}, {"perdita", "loss"},
    };
    return t;
}
bool domainRelevant(const std::string& f) {
    static const char* terms[] = {
        "lumen", "cue", "patch", "fixture", "fixtures", "fari", "faro",
        "director", "strobo", "strobe", "dmx", "art-net", "artnet", "sacn",
        "palette", "preset", "gruppo", "group", "effetto", "effect",
        "palco", "stage", "luci", "lights", "blackout", "grand master",
        "master", "dimmer", "intensita", "intensity", "fumo", "haze",
        "teste mobili", "moving head", "canali", "channels", "universo",
        "universe", "show", "spettacolo", "progetto", "project",
        "salvataggio", "adattatore", "adapter", "rdm", "led", "laser",
        "audio", "bpm", "cue list", "cuelist", "programmer", "encoder",
        "fixture library", "libreria", "gobo", "prisma", "zoom", "focus",
        "pan", "tilt", "colore", "color", "timeline", "timecode",
        "matrimonio", "wedding", "concerto", "concert", "serata",
        "conferenza", "conference", "evento", "event", "setup",
        "funzione", "feature", "errore", "error", "manuale", "manual",
        "nero", "buio", "spento", "spente", "accende", "funziona",
        "sfarfalla", "flicker", "crash", "bloccato", "lento",
    };
    for (const char* t : terms) if (has(f, t)) return true;
    return false;
}
SymptomTopic topicOf(const std::string& f) {
    if (hasAny(f, {"tutto nero", "buio", "everything black", "no light",
                   "spento", "spente", "dark", "niente output", "no output",
                   "non si accende", "non si accendono"}))
        return SymptomTopic::DarkNoOutput;
    if (hasAny(f, {"sfarfalla", "flicker", "flickering", "lampeggia",
                   "intermittenza", "strobo da solo"}))
        return SymptomTopic::Flicker;
    if (hasAny(f, {"non si muove", "non si muovono", "not moving", "fermo",
                   "fermi", "pan", "tilt", "specchia", "specchiano",
                   "mirror", "posizione sbagliata", "wrong position"}))
        return SymptomTopic::Movement;
    if (hasAny(f, {"director non", "non segue la musica", "bpm sbagliato",
                   "audio non", "microfono", "microphone", "beat"}))
        return SymptomTopic::AudioDirector;
    if (hasAny(f, {"patch", "indirizzo", "address", "canali", "channels",
                   "universo", "universe", "overlap", "sovrapposizione"}))
        return SymptomTopic::Patch;
    if (hasAny(f, {"salvataggio", "non si carica", "non carica", "save",
                   "load", "progetto perso", "file corrotto", "corrupt"}))
        return SymptomTopic::SaveLoad;
    if (hasAny(f, {"crash", "si blocca", "bloccato", "freeze", "frozen",
                   "non risponde", "not responding", "si chiude"}))
        return SymptomTopic::CrashFreeze;
    if (hasAny(f, {"lento", "slow", "scatti", "stutter", "lag", "fps",
                   "prestazioni", "performance"}))
        return SymptomTopic::Performance;
    if (hasAny(f, {"art-net", "artnet", "sacn", "rete", "network",
                   "adattatore", "adapter", "usb", "non collegato"}))
        return SymptomTopic::NetworkOutput;
    if (hasAny(f, {"colore sbagliato", "wrong color", "wrong colour",
                   "colori strani", "tinta"}))
        return SymptomTopic::Colour;
    return SymptomTopic::Other;
}
}  // namespace

const char* toString(TechRoute r) {
    switch (r) {
        case TechRoute::ErrorCode: return "error";
        case TechRoute::SymptomFlow: return "flow";
        case TechRoute::FeatureFinder: return "finder";
        case TechRoute::ManualHowTo: return "manual";
        case TechRoute::StatusQuery: return "status";
        case TechRoute::DirectorExplain: return "director_explain";
        case TechRoute::SafetyRefusal: return "safety_refusal";
        case TechRoute::SituationSetup: return "situation_setup";
        case TechRoute::LiveControl: return "live_control";
        case TechRoute::Abstain: return "abstain";
    }
    return "abstain";
}
const char* toString(SymptomTopic t) {
    switch (t) {
        case SymptomTopic::DarkNoOutput: return "dark_no_output";
        case SymptomTopic::Flicker: return "flicker";
        case SymptomTopic::Movement: return "movement";
        case SymptomTopic::AudioDirector: return "audio_director";
        case SymptomTopic::Patch: return "patch";
        case SymptomTopic::SaveLoad: return "save_load";
        case SymptomTopic::CrashFreeze: return "crash_freeze";
        case SymptomTopic::Performance: return "performance";
        case SymptomTopic::NetworkOutput: return "network_output";
        case SymptomTopic::Colour: return "colour";
        case SymptomTopic::Other: return "other";
        default: return "none";
    }
}

std::string expandQuery(const std::string& text) {
    std::string f = fold(text);
    std::string out = text;
    std::set<std::string> added;
    for (const auto& [it, en] : synonyms()) {
        if (!has(f, it)) continue;
        // Append expansion words not already present in the query.
        std::string cur;
        for (char c : en + " ") {
            if (c == ' ') {
                if (!cur.empty() && !has(f, cur) && !added.count(cur)) {
                    out += " " + cur;
                    added.insert(cur);
                }
                cur.clear();
            } else cur += c;
        }
    }
    return out;
}

RouteDecision routeTechHelp(const std::string& text,
                            const converse::ProgramState* program) {
    RouteDecision d;
    std::string f = fold(text.substr(0, 4000));
    Lang lang = detectLanguage(text);
    d.language = lang == Lang::It ? "it" : "en";
    d.rewrittenQuery = expandQuery(text);
    d.urgent = hasAny(f, {"in diretta", "live now", "stiamo suonando",
                          "show is running", "sul palco adesso",
                          "urgente", "urgent", "subito aiuto",
                          "audience is waiting", "pubblico aspetta"});
    auto finish = [&](TechRoute route, double conf, const char* handler,
                      std::string why) {
        d.route = route;
        d.confidence = conf;
        d.handler = handler;
        d.explanation = std::move(why);
        return d;
    };

    // 1. Safety refusal: physical output / disable safety / laser enable.
    auto intent = converse::parseIntent(text, converse::DialogueState::Idle);
    if (intent.kind == converse::IntentKind::PhysicalOutputRequest ||
        (hasAny(f, {"laser"}) &&
         hasAny(f, {"attiva", "enable", "accendi", "turn on"}))) {
        d.signals.push_back("physical-output request");
        return finish(TechRoute::SafetyRefusal, 0.95, "safety_refusal",
                      "demo mode: physical output is blocked, never a fix");
    }

    // 2. Explicit error code (normalised; unknown codes said unknown).
    {
        static const std::regex codeRe(R"(lumen[-\s]?e(\d{1,3}))",
                                       std::regex::icase);
        std::smatch m;
        if (std::regex_search(text, m, codeRe)) {
            char buf[32];
            std::snprintf(buf, sizeof buf, "LUMEN-E%03d",
                          std::stoi(m[1].str()));
            d.errorCode = buf;
            d.errorCodeUnknown = !copilot::lookupErrorCode(d.errorCode);
            d.signals.push_back(std::string("error code ") + d.errorCode);
            return finish(TechRoute::ErrorCode, 0.97, "error_knowledge",
                          d.errorCodeUnknown
                              ? "code-shaped but not in the error registry"
                              : "explicit error code in registry");
        }
    }

    // Feature id mention (S12.3 / M4) is a finder signal anywhere.
    {
        static const std::regex fidRe(R"(\b([SM]\d{1,2}(?:\.\d{1,3})?)\b)");
        std::smatch m;
        if (std::regex_search(text, m, fidRe)) d.featureId = m[1].str();
    }

    // 3. Director explainability.
    if (auto sig = firstMatch(f, {"perche hai scelto", "why did you choose",
                                  "perche il director", "why is the director",
                                  "why did the director", "spiegami la scelta",
                                  "explain your choice", "perche queste luci",
                                  "why these lights"});
        !sig.empty()) {
        d.signals.push_back(sig);
        return finish(TechRoute::DirectorExplain, 0.9, "director_explain",
                      "asks why the Director/converse chose this look");
    }

    // 4. Live control (blackout/intensity/movement/director on-off).
    using IK = converse::IntentKind;
    if (intent.kind == IK::Blackout || intent.kind == IK::ReleaseBlackout ||
        intent.kind == IK::SetIntensity || intent.kind == IK::SetMovement ||
        intent.kind == IK::StartDirector || intent.kind == IK::StopDirector ||
        intent.kind == IK::Undo) {
        d.signals.push_back(std::string("live intent ") +
                            converse::toString(intent.kind));
        return finish(TechRoute::LiveControl, intent.confidence,
                      "live_intent",
                      "immediate console action, safety-gated downstream");
    }

    // 5. Feature finder: where/status-of/list/gaps/deps/feature id.
    if (auto sig = firstMatch(
            f, {"dove trovo", "dove sta", "dov'e", "where is",
                "where do i find", "stato di", "stato del", "status of",
                "esiste", "is there", "quali feature", "quali funzioni",
                "which features", "cosa manca", "what is missing",
                "dipende da", "depends on", "cosa e' blocked",
                "what is blocked", "bloccate in", "pianificate in",
                "lista delle funzioni", "list features"});
        !sig.empty() || !d.featureId.empty()) {
        if (!sig.empty()) d.signals.push_back(sig);
        if (!d.featureId.empty())
            d.signals.push_back("feature id " + d.featureId);
        return finish(TechRoute::FeatureFinder, 0.88, "feature_finder",
                      "structured ledger question (where/status/gaps)");
    }

    // 6. Live program status.
    if (auto sig = firstMatch(
            f, {"cosa e' attivo", "what is active", "stato attuale",
                "current state", "director attivo", "is the director on",
                "blackout attivo", "quante fixture", "how many fixtures",
                "quanti fari patchati", "cue attuale", "current cue",
                "grand master a quanto", "what is running"});
        !sig.empty()) {
        d.signals.push_back(sig);
        return finish(TechRoute::StatusQuery, 0.85, "program_status",
                      "asks about the current program state snapshot");
    }

    // 7. Symptom flow.
    if (auto sig = firstMatch(
            f, {"non funziona", "non va", "non reagisce", "doesn't work",
                "does not work", "tutto nero", "everything black", "buio",
                "spento", "spente", "sfarfalla", "flicker", "crash",
                "si blocca", "bloccato", "non risponde", "non si accende",
                "non si muove", "non si muovono", "lento", "scatti",
                "stutter", "errore", "error", "problema", "problem",
                "guasto", "rotto", "broken", "perso", "lost",
                "non si carica", "niente output", "no output",
                "specchiano", "specchia", "colore sbagliato"});
        !sig.empty() && domainRelevant(f)) {
        d.signals.push_back(sig);
        d.topic = topicOf(f);
        std::string why = "symptom matches a troubleshooting flow";
        if (program && d.topic == SymptomTopic::DarkNoOutput &&
            (program->blackout || program->grandMaster < 0.05 ||
             program->patchedFixtures == 0))
            why += "; program state likely explains it";
        return finish(TechRoute::SymptomFlow, 0.85, "symptom_flow", why);
    }

    // 8. Situation / setup description.
    if (intent.kind == IK::DescribeSituation || intent.kind == IK::RequestSetup) {
        d.signals.push_back(std::string("converse intent ") +
                            converse::toString(intent.kind));
        return finish(TechRoute::SituationSetup,
                      std::max(0.6, intent.confidence), "converse_setup",
                      "describes an event: converse situation flow");
    }

    // 9. Manual how-to (domain-relevant only).
    if (auto sig = firstMatch(
            f, {"come faccio", "come si fa", "how do i", "how to",
                "come creo", "come imposto", "come configuro", "come collego",
                "come funziona", "how does", "come si", "tutorial",
                "guida", "manual", "manuale"});
        !sig.empty() && domainRelevant(f)) {
        d.signals.push_back(sig);
        return finish(TechRoute::ManualHowTo, 0.82, "manual_rag",
                      "how-to question for the manual RAG index");
    }
    if (domainRelevant(f) && f.find('?') != std::string::npos) {
        d.signals.push_back("domain question");
        return finish(TechRoute::ManualHowTo, 0.55, "manual_rag",
                      "domain-relevant question, no stronger route");
    }

    // 10. Honest abstention.
    d.signals.push_back(domainRelevant(f) ? "weak domain signal"
                                          : "no domain signal");
    return finish(TechRoute::Abstain, 0.3, "abstain",
                  "out of scope or too vague: say so, suggest bug-report data");
}

std::vector<RouteDecision> routeTechHelpMulti(
    const std::string& text, const converse::ProgramState* program) {
    // Split on '?' / ';' and on " e / and " when a new question follows.
    std::vector<std::string> parts;
    std::string cur;
    auto flush = [&] {
        std::size_t b = cur.find_first_not_of(" \t");
        std::size_t e = cur.find_last_not_of(" \t");
        if (b != std::string::npos) parts.push_back(cur.substr(b, e - b + 1));
        cur.clear();
    };
    std::string f = fold(text);
    for (std::size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        if (c == '?' || c == ';') { cur += c; flush(); continue; }
        // " e dove/come/perche " / " and where/how/why " boundary.
        bool boundary = false;
        for (const char* pat : {" e dove ", " e come ", " e perche ",
                                " and where ", " and how ", " and why "}) {
            std::size_t len = std::string(pat).size();
            if (f.compare(i, len, pat) == 0) {
                flush();
                i += 2;  // skip " e" / " a" of " and"; loop adds the rest
                boundary = true;
                break;
            }
        }
        if (!boundary) cur += c;
    }
    flush();
    if (parts.size() <= 1) return {routeTechHelp(text, program)};
    std::vector<RouteDecision> out;
    for (auto& p : parts) out.push_back(routeTechHelp(p, program));
    return out;
}
}  // namespace lumen::converse2

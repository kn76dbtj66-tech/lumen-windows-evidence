// converse17: acronyms & abbreviations (DMX/FOH clear;
// PA/AC/RF/CH/sec./min./vol. two live ways; unknown gates)
// + aggregate assessConverse17.
#include "lumen/converse17/converse17.hpp"

#include <algorithm>
#include <cctype>
#include <set>

namespace lumen::converse17 {
namespace {

struct AcronymDef {
    std::vector<const char*> expansions;
    // Parallel to expansions: cue phrases picking that expansion.
    std::vector<std::vector<const char*>> cues;
};

const std::map<std::string, AcronymDef>& acronymTable() {
    static const std::map<std::string, AcronymDef> kTable = {
        // Unique on a lighting desk: clear as stated.
        {"dmx", {{"DMX512 lighting control protocol"}, {{}}}},
        {"dmx512", {{"DMX512 lighting control protocol"}, {{}}}},
        {"ip65", {{"ingress protection rating IP65"}, {{}}}},
        {"ip20", {{"ingress protection rating IP20"}, {{}}}},
        {"led", {{"light-emitting diode"}, {{}}}},
        {"rgb", {{"red/green/blue colour mixing"}, {{}}}},
        {"rgbw", {{"red/green/blue/white colour mixing"}, {{}}}},
        {"foh", {{"front of house"}, {{}}}},
        {"dj", {{"disc jockey"}, {{}}}},
        {"usb", {{"Universal Serial Bus"}, {{}}}},
        {"hdmi", {{"High-Definition Multimedia Interface"}, {{}}}},
        {"midi", {{"Musical Instrument Digital Interface"}, {{}}}},
        {"osc", {{"Open Sound Control"}, {{}}}},
        {"rdm", {{"Remote Device Management"}, {{}}}},
        {"eq", {{"equaliser"}, {{}}}},
        {"fx", {{"effects"}, {{}}}},
        {"tv", {{"television"}, {{}}}},
        {"pc", {{"personal computer"}, {{}}}},
        {"max", {{"maximum"}, {{}}}},
        // Two live expansions in a venue: gate unless cued.
        {"pa", {{"public address (sound system)", "personal assistant"},
                {{"audio", "impianto", "speaker", "casse", "diffusori",
                  "sound", "amplificatore"},
                 {"assistente", "assistant", "agenda", "appuntamenti"}}}},
        {"ac", {{"alternating current", "air conditioning"},
                {{"corrente", "alimentazione", "230", "220", "rete",
                  "power", "voltage"},
                 {"aria", "condizionata", "clima", "freddo", "conditioning",
                  "caldo"}}}},
        {"dc", {{"direct current", "data centre"},
                {{"corrente", "alimentazione", "12v", "24v", "batteria",
                  "power"},
                 {"server", "dati", "data", "rete"}}}},
        {"rf", {{"radio frequency (wireless)", "rangefinder"},
                {{"microfono", "wireless", "frequenza", "radio", "antenna",
                  "ricevitore"},
                 {"distanza", "distance", "misura", "laser"}}}},
        {"ip", {{"Internet Protocol address", "ingress protection rating"},
                {{"indirizzo", "address", "rete", "network", "ethernet"},
                 {"polvere", "acqua", "protezione", "rating", "outdoor"}}}},
        {"ch", {{"channel", "Switzerland (CH)"},
                {{"canale", "channel", "universo", "universe", "dimmer"},
                 {"svizzera", "switzerland", "zurigo", "zurich"}}}},
        {"sec", {{"seconds", "dry (wine)"},
                 {{"fade", "tempo", "time", "durata", "wait"},
                  {"vino", "wine", "secco", "bottiglia"}}}},
        {"min", {{"minutes", "minimum"},
                 {{"fade", "tempo", "time", "durata", "wait", "pausa"},
                  {"valore", "value", "livello", "level", "soglia"}}}},
        {"vol", {{"volume (level)", "book volume"},
                 {{"audio", "livello", "level", "alza", "abbassa", "suono"},
                  {"pagina", "libro", "book", "page", "tomo"}}}},
        {"no", {{"number (n.)", "no (negation)"},
                {{"cue", "scena", "scene", "canale", "channel"},
                 {"grazie", "thanks", "non", "mai"}}}},
    };
    return kTable;
}

// Abbreviations recognised in lowercase/dotted form too; other
// entries need all-caps (or dotted capitals) to count as stated.
bool lowercaseFormOk(const std::string& normalized) {
    static const std::set<std::string> kSet = {
        "ch", "sec", "min", "vol", "max", "eq", "fx"};
    return kSet.count(normalized) > 0;
}

struct Token {
    std::string raw;         // as stated
    std::string normalized;  // folded, dots removed
    bool allCaps = false;
    bool dotted = false;
    std::size_t index = 0;   // word index in folded split
};

std::vector<Token> scanTokens(const std::string& text) {
    std::vector<Token> out;
    std::size_t i = 0, wordIndex = 0;
    while (i < text.size()) {
        if (!std::isalnum(static_cast<unsigned char>(text[i]))) {
            ++i;
            continue;
        }
        std::size_t b = i;
        while (i < text.size() &&
               (std::isalnum(static_cast<unsigned char>(text[i])) ||
                text[i] == '.'))
            ++i;
        std::string raw = text.substr(b, i - b);
        while (!raw.empty() && raw.back() == '.' &&
               raw.size() > 1 && raw[raw.size() - 2] != '.')
            break;  // keep a single trailing dot: "sec."
        Token t;
        t.raw = raw;
        t.index = wordIndex++;
        int letters = 0, upper = 0;
        for (char ch : raw) {
            if (std::isalpha(static_cast<unsigned char>(ch))) {
                ++letters;
                if (std::isupper(static_cast<unsigned char>(ch))) ++upper;
            }
            if (ch == '.') t.dotted = true;
        }
        t.allCaps = letters >= 2 && upper == letters;
        std::string norm;
        for (char ch : foldText(raw))
            if (ch != '.') norm += ch;
        t.normalized = norm;
        out.push_back(t);
    }
    return out;
}

bool isNumberToken(const std::string& w) {
    if (w.empty()) return false;
    std::string t = w;
    if (t.back() == '%') t.pop_back();
    if (std::isdigit(static_cast<unsigned char>(t[0]))) return true;
    auto n = parseWordNumber(t);
    return n && (*n > 1 || *n == 0);
}

}  // namespace

AcronymReport analyzeAcronyms(
    const std::string& text,
    const std::map<std::string, std::string>& extraRegistry) {
    AcronymReport out;
    const std::string folded = foldText(text);
    const auto words = splitWords(folded);
    if (words.empty()) {
        out.reason = "empty utterance";
        return out;
    }
    std::map<std::string, std::string> registry;
    for (const auto& [k, v] : extraRegistry) registry[foldText(k)] = v;

    std::set<std::string> reported;
    for (const Token& t : scanTokens(text)) {
        const std::string& norm = t.normalized;
        if (norm.size() < 2 || norm.size() > 6) continue;
        bool hasLetter = std::any_of(norm.begin(), norm.end(), [](char c) {
            return std::isalpha(static_cast<unsigned char>(c));
        });
        if (!hasLetter) continue;
        auto def = acronymTable().find(norm);
        auto reg = registry.find(norm);
        const bool known = def != acronymTable().end() || reg != registry.end();
        // A token counts as an acronym when it is all-caps, dotted
        // capitals, a known lowercase abbreviation, or registered.
        const bool stated = t.allCaps || (t.dotted && known) ||
                            lowercaseFormOk(norm) || reg != registry.end();
        if (!stated) continue;
        if (!reported.insert(norm).second) continue;  // once per token

        AcronymFinding f;
        f.token = t.raw;
        f.normalized = norm;
        if (reg != registry.end()) {
            f.expansions = {reg->second};
            f.resolved = reg->second;
            f.cue = "caller registry";
        } else if (def == acronymTable().end()) {
            f.unknown = true;
            f.ambiguous = true;  // never invent an expansion
            f.cue = "unknown acronym";
        } else {
            f.expansions.assign(def->second.expansions.begin(),
                                def->second.expansions.end());
            if (f.expansions.size() == 1) {
                f.resolved = f.expansions[0];
                f.cue = "unique on a desk";
            } else {
                // A neighbouring number settles the unit-like
                // abbreviations (sec/min/vol/ch + value).
                bool numberNear = false;
                for (std::size_t j = 0; j < words.size(); ++j) {
                    if (words[j] != norm && words[j] != norm + ".") continue;
                    if (j > 0 && isNumberToken(words[j - 1])) numberNear = true;
                    if (j + 1 < words.size() && isNumberToken(words[j + 1]))
                        numberNear = true;
                }
                static const std::set<std::string> kUnitLike = {
                    "sec", "min", "vol", "ch"};
                int hits = 0;  // distinct expansions cued, not cues
                std::string hitExpansion, hitCue;
                for (std::size_t e = 0; e < def->second.cues.size(); ++e) {
                    bool cued = false;
                    for (const char* c : def->second.cues[e])
                        if (containsPhrase(folded, c)) {
                            cued = true;
                            hitCue = c;
                        }
                    if (cued) {
                        ++hits;
                        hitExpansion = def->second.expansions[e];
                    }
                }
                if (hits == 1) {
                    f.resolved = hitExpansion;
                    f.cue = hitCue;
                } else if (hits == 0 && numberNear && kUnitLike.count(norm)) {
                    f.resolved = f.expansions[0];
                    f.cue = "adjacent number";
                } else {
                    f.ambiguous = true;
                    f.cue = hits > 1 ? "conflicting cues" : "no cue stated";
                }
            }
        }
        out.findings.push_back(f);
    }

    if (out.findings.empty()) {
        out.confidence = 0.9;
        out.reason = "no acronym or abbreviation stated";
        return out;
    }
    bool anyUnknown = false;
    out.ambiguous = false;
    for (const AcronymFinding& f : out.findings) {
        if (f.unknown) anyUnknown = true;
        if (f.ambiguous) out.ambiguous = true;
    }
    out.kind = anyUnknown ? AcronymKind::Unknown
               : out.ambiguous ? AcronymKind::Ambiguous
                               : AcronymKind::Resolved;
    out.needsClarification = out.ambiguous;
    out.confidence = out.ambiguous ? 0.45 : 0.9;
    out.reason = anyUnknown
        ? "unknown acronym: expansion must not be invented, clarify"
        : out.ambiguous
              ? "acronym expands two live ways with no cue: clarify"
              : "every acronym expands uniquely or by a stated cue";
    return out;
}

// -------------------------------------------------------------- aggregate
Converse17Report assessConverse17(const std::string& text,
                                  const Converse17Options& options) {
    Converse17Report out;
    out.idioms = analyzeIdioms(text);
    out.homophones = analyzeHomophones(text, options.fromSpeech);
    out.falseFriends = analyzeFalseFriends(text, options.language);
    out.acronyms = analyzeAcronyms(text, options.extraAcronyms);
    out.withhold = out.idioms.withhold;
    out.needsClarification = out.idioms.needsClarification ||
                             out.homophones.needsClarification ||
                             out.falseFriends.needsClarification ||
                             out.acronyms.needsClarification;
    if (out.idioms.needsClarification || out.idioms.withhold)
        out.reasons.push_back("idioms: " + out.idioms.reason);
    if (out.homophones.needsClarification)
        out.reasons.push_back("homophones: " + out.homophones.reason);
    if (out.falseFriends.needsClarification)
        out.reasons.push_back("falseFriends: " + out.falseFriends.reason);
    if (out.acronyms.needsClarification)
        out.reasons.push_back("acronyms: " + out.acronyms.reason);
    return out;
}

}  // namespace lumen::converse17

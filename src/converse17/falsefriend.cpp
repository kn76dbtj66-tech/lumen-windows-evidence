// converse17: IT/EN false friends ("camera" = room,
// "eventualmente" = possibly, "sensibile" = sensitive ...).
#include "lumen/converse17/converse17.hpp"

#include <algorithm>
#include <set>

namespace lumen::converse17 {
namespace {

struct FriendDef {
    std::vector<const char*> italianForms;   // folded
    std::vector<const char*> englishForms;   // folded lookalikes
    const char* italianMeaning;
    const char* englishMeaning;
    std::vector<const char*> italianCues;    // phrases picking IT sense
    std::vector<const char*> englishCues;    // phrases picking EN sense
};

const std::vector<FriendDef>& friendTable() {
    static const std::vector<FriendDef> kTable = {
        {{"camera"}, {"camera"},
         "room", "camera (device)",
         {"da letto", "stanza", "hotel", "d'albergo", "matrimoniale",
          "singola", "doppia"},
         {"video", "foto", "fotografica", "di sicurezza", "termica",
          "turn on", "switch on"}},
        {{"estate"}, {"estate"},
         "summer", "property / estate",
         {"in estate", "d'estate", "questa estate", "scorsa estate",
          "calda", "torrida"},
         {"real estate", "property", "agent", "inherited"}},
        {{"eventualmente", "eventuale"}, {"eventually", "eventual"},
         "possibly / possible", "eventually (in the end)",
         {"se serve", "se necessario", "in caso", "forse"},
         {"in the end", "finally", "at last"}},
        {{"attualmente", "attuale"}, {"actually", "actual"},
         "currently / current", "actually (in fact)",
         {"ora", "adesso", "in questo momento", "oggi"},
         {"in fact", "in reality", "really"}},
        {{"sensibile", "sensibili"}, {"sensible"},
         "sensitive", "sensible (reasonable)",
         {"alla luce", "al tatto", "sensore", "pelle", "microfono"},
         {"reasonable", "decision", "choice", "ragionevole"}},
        {{"pretendere", "pretende", "pretendo"}, {"pretend", "pretends"},
         "to demand / expect", "to pretend (feign)",
         {"che tu", "rispetto", "di avere ragione", "troppo"},
         {"to be", "that", "fingere", "finge"}},
        {{"libreria"}, {"library"},
         "bookcase / bookshop", "library (biblioteca)",
         {"scaffale", "libri in libreria", "comprare", "negozio"},
         {"borrow", "books", "biblioteca", "prestito"}},
        {{"parenti", "parente"}, {"parents", "parent"},
         "relatives", "parents (genitori)",
         {"cugini", "zii", "di famiglia", "lontani"},
         {"mother", "father", "genitori", "mom", "dad"}},
        {{"argomento", "argomenti"}, {"argument", "arguments"},
         "topic / subject", "argument (dispute)",
         {"di discussione", "del discorso", "interessante", "tema"},
         {"with", "heated", "dispute", "litigio"}},
        {{"educato", "educata"}, {"educated"},
         "polite / well-mannered", "educated (istruito)",
         {"molto educato", "gentile", "maniere", "ragazzo educato"},
         {"well educated", "degree", "university", "laurea"}},
        {{"morbido", "morbida"}, {"morbid"},
         "soft", "morbid (macabro)",
         {"al tatto", "cuscino", "tessuto", "letto"},
         {"curiosity", "fascination", "macabro"}},
        {{"fabbrica"}, {"fabric"},
         "factory", "fabric (tessuto)",
         {"operai", "produzione", "stabilimento", "in fabbrica"},
         {"cotton", "tessuto", "material", "cloth"}},
        {{"rumore"}, {"rumour", "rumor"},
         "noise", "rumour (voce / pettegolezzo)",
         {"forte rumore", "di fondo", "sento un rumore", "acustico"},
         {"spread", "heard a rumour", "pettegolezzo"}},
        {{"console"}, {"console"},
         "console (desk) / consolation", "console (desk)",
         {"luci", "audio", "banco", "di regia"},
         {"lighting", "desk", "mixing"}},
        {{"direttore"}, {"director"},
         "manager / conductor", "director (regista)",
         {"d'orchestra", "della scuola", "generale"},
         {"film", "movie", "regista", "theatre director"}},
    };
    return kTable;
}

bool isStopword(const std::set<std::string>& s, const std::string& w) {
    return s.count(w) > 0;
}

}  // namespace

FalseFriendReport analyzeFalseFriends(const std::string& text,
                                      LanguageHint hint) {
    FalseFriendReport out;
    const std::string folded = foldText(text);
    const auto words = splitWords(folded);
    if (words.empty()) {
        out.reason = "empty utterance";
        return out;
    }

    // Language evidence from stopwords, when no hint is given.
    static const std::set<std::string> kItalian = {
        "il", "lo", "la", "gli", "le", "di", "che", "e", "non", "per",
        "con", "una", "uno", "del", "della", "nel", "sono", "accendi",
        "spegni", "metti", "questo", "questa", "come", "anche", "ma"};
    static const std::set<std::string> kEnglish = {
        "the", "and", "to", "of", "is", "in", "on", "for", "with",
        "this", "that", "turn", "switch", "set", "please", "it", "at",
        "you", "we", "not", "are", "be", "from"};
    int itHits = 0, enHits = 0;
    for (const std::string& w : words) {
        if (isStopword(kItalian, w)) ++itHits;
        if (isStopword(kEnglish, w)) ++enHits;
    }
    LanguageHint evidence = LanguageHint::Unknown;
    if (itHits > 0 && enHits == 0) evidence = LanguageHint::Italian;
    if (enHits > 0 && itHits == 0) evidence = LanguageHint::English;
    if (itHits > 0 && enHits > 0) {
        out.mixedLanguage = true;
        evidence = itHits > enHits ? LanguageHint::Italian
                   : enHits > itHits ? LanguageHint::English
                                     : LanguageHint::Unknown;
    }
    const LanguageHint language = hint != LanguageHint::Unknown ? hint
                                                                 : evidence;
    out.language = language;

    for (const FriendDef& def : friendTable()) {
        // Which form was stated? Identical spellings (camera,
        // estate, console) belong to both lists: form is neutral.
        std::string stated;
        bool italianForm = false, englishForm = false;
        for (const char* f : def.italianForms)
            if (containsPhrase(folded, f)) { stated = f; italianForm = true; }
        for (const char* f : def.englishForms)
            if (containsPhrase(folded, f)) {
                if (stated.empty()) stated = f;
                englishForm = true;
            }
        if (stated.empty()) continue;
        const bool neutralForm = italianForm && englishForm;

        FalseFriendFinding f;
        f.word = stated;
        f.italianMeaning = def.italianMeaning;
        f.englishMeaning = def.englishMeaning;

        bool italianCue = false, englishCue = false;
        std::string cueText;
        for (const char* c : def.italianCues)
            if (containsPhrase(folded, c)) { italianCue = true; cueText = c; }
        for (const char* c : def.englishCues)
            if (containsPhrase(folded, c)) { englishCue = true; cueText = c; }

        if (italianCue && englishCue) {
            f.ambiguous = true;  // cues pull both ways
            f.cue = "conflicting cues";
        } else if (italianCue || englishCue) {
            // A stated cue settles the sense, unless the form
            // itself belongs to the other language ("actually,
            // ora ..." is exactly the false-friend trap).
            const bool cueItalian = italianCue;
            if (!neutralForm && cueItalian != italianForm) {
                f.ambiguous = true;
                f.cue = cueText;
            } else {
                f.resolved = cueItalian ? "italian" : "english";
                f.cue = cueText;
            }
        } else if (language == LanguageHint::Unknown) {
            f.ambiguous = true;  // no evidence either way: never guess
            f.cue = "no language evidence";
        } else if (out.mixedLanguage && hint == LanguageHint::Unknown) {
            f.ambiguous = true;  // code-switched: sense may switch too
            f.cue = "mixed-language utterance";
        } else {
            const bool utteranceItalian = language == LanguageHint::Italian;
            if (!neutralForm && utteranceItalian != italianForm) {
                // Italian form in an English utterance (or the
                // reverse): the speaker may mean the lookalike.
                f.ambiguous = true;
                f.cue = hint != LanguageHint::Unknown ? "language hint"
                                                      : "stopword evidence";
            } else {
                f.resolved = utteranceItalian ? "italian" : "english";
                f.cue = hint != LanguageHint::Unknown ? "language hint"
                                                      : "stopword evidence";
            }
        }
        out.findings.push_back(f);
    }

    if (out.findings.empty()) {
        out.confidence = 0.9;
        out.reason = "no IT/EN false friend stated";
        return out;
    }
    out.ambiguous = std::any_of(out.findings.begin(), out.findings.end(),
                                [](const FalseFriendFinding& f) {
                                    return f.ambiguous;
                                });
    out.kind = out.ambiguous ? FalseFriendKind::Ambiguous
                             : FalseFriendKind::Resolved;
    out.needsClarification = out.ambiguous;
    out.confidence = out.ambiguous ? 0.45 : 0.88;
    out.reason = out.ambiguous
        ? "false friend with no settling language evidence or cue: clarify"
        : "false friend sense follows the utterance language / cue";
    return out;
}

}  // namespace lumen::converse17

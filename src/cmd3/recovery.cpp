// cmd3 error recovery: IT/EN explanations, verified automatic fixes,
// iterative repair, salvage of valid commands, interactive repair session.
#include "internal.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>
#include <sstream>

namespace lumen::cmd3 {
using namespace detail;
namespace {

bool contains(const std::string& s, const std::string& needle) {
    return s.find(needle) != std::string::npos;
}
std::string quotedPart(const std::string& msg) {
    auto a = msg.find('\'');
    if (a == std::string::npos) return "";
    auto b = msg.find('\'', a + 1);
    return b == std::string::npos ? "" : msg.substr(a + 1, b - a - 1);
}
int parseScore(const std::string& source, const Catalog& catalog) {
    auto parsed = cmd2::parse(source, catalog);
    int score = 0;
    for (auto& d : parsed.diagnostics)
        score += d.severity == Diagnostic::Severity::Error ? 10 : 1;
    return score;
}
std::string applyEdit(const std::string& source, const TextEdit& edit) {
    std::size_t pos = std::min(edit.pos, source.size());
    std::size_t len = std::min(edit.length, source.size() - pos);
    return source.substr(0, pos) + edit.replacement + source.substr(pos + len);
}
bool isHex6(const std::string& s, std::size_t at) {
    if (at + 6 > s.size()) return false;
    for (std::size_t i = 0; i < 6; ++i)
        if (!std::isxdigit((unsigned char)s[at + i])) return false;
    return at + 6 >= s.size() ||
           !std::isalnum((unsigned char)s[at + 6]);
}

}  // namespace

std::vector<std::string> splitCommands(const std::string& source) {
    std::vector<std::string> out;
    std::string cur;
    bool inQuotes = false, inComment = false;
    int braceDepth = 0;
    for (std::size_t i = 0; i < source.size(); ++i) {
        char c = source[i];
        if (inComment) {
            if (c == '\n') inComment = false;
            else { cur += c; continue; }
        }
        if (inQuotes) {
            cur += c;
            if (c == '\\' && i + 1 < source.size()) cur += source[++i];
            else if (c == '"') inQuotes = false;
            continue;
        }
        if (c == '"') { inQuotes = true; cur += c; continue; }
        if (c == '#' && !isHex6(source, i + 1)) { inComment = true; cur += c; continue; }
        if (c == '{') ++braceDepth;
        if (c == '}') braceDepth = std::max(0, braceDepth - 1);
        if ((c == ';' || c == '\n') && braceDepth == 0) {
            if (!trim(cur).empty()) out.push_back(trim(cur));
            cur.clear();
            continue;
        }
        cur += c;
    }
    if (!trim(cur).empty()) out.push_back(trim(cur));
    return out;
}

std::string italianToPhoton(const std::string& word) {
    static const std::map<std::string, std::string> dict = {
        {"seleziona","sel"},{"selezionare","sel"},{"imposta","set"},
        {"impostare","set"},{"salva","store"},{"salvare","store"},
        {"memorizza","store"},{"aggiorna","update"},{"copia","copy"},
        {"sposta","move"},{"elimina","delete"},{"cancella","delete"},
        {"rimuovi","delete"},{"rinomina","label"},{"etichetta","label"},
        {"vai","go"},{"rilascia","release"},{"azzera","clear"},
        {"pulisci","clear"},{"pieno","full"},{"spento","off"},
        {"spegni","off"},{"variabile","var"},{"attendi","wait"},
        {"aspetta","wait"},{"annulla","undo"},{"ripeti","redo"},
        {"aiuto","help"},{"esegui","run"},{"lancia","run"},{"se","if"},
        {"altrimenti","else"},{"tutti","all"},{"tutte","all"},
        {"nessuno","none"},{"dispari","odd"},{"pari","even"},
        {"inverti","invert"},{"gruppo","group"},{"scena","cue"},
        {"intensita","dimmer"},{"colore","color"},{"velocita","speed"},
        {"dissolvenza","fade"},{"ritardo","delay"},{"aperto","open"},
        {"chiuso","closed"},{"passo","step"},{"centro","center"},
        {"rosso","red"},{"verde","green"},{"blu","blue"},
        {"bianco","white"},{"ambra","amber"},{"giallo","yellow"},
        {"ciano","cyan"},{"viola","purple"}};
    auto it = dict.find(fold(trim(word)));
    return it == dict.end() ? "" : it->second;
}

std::string errorKindName(ErrorKind k, Lang lang) {
    bool it = lang == Lang::It;
    switch (k) {
    case ErrorKind::UnknownVerb: return it ? "comando sconosciuto" : "unknown command";
    case ErrorKind::UnknownAttribute: return it ? "attributo sconosciuto" : "unknown attribute";
    case ErrorKind::UnknownValue: return it ? "valore sconosciuto" : "unknown value";
    case ErrorKind::UnknownObjectKind: return it ? "tipo di oggetto mancante" : "missing object kind";
    case ErrorKind::MissingValue: return it ? "valore mancante" : "missing value";
    case ErrorKind::MissingToken: return it ? "elemento mancante" : "missing element";
    case ErrorKind::UnexpectedToken: return it ? "elemento inatteso" : "unexpected element";
    case ErrorKind::UnterminatedString: return it ? "virgolette non chiuse" : "unterminated string";
    case ErrorKind::ReversedRange: return it ? "intervallo invertito" : "reversed range";
    case ErrorKind::CrossKind: return it ? "tipi diversi" : "mismatched kinds";
    case ErrorKind::OutOfRange: return it ? "fuori intervallo" : "out of range";
    case ErrorKind::UnknownCharacter: return it ? "carattere non valido" : "invalid character";
    case ErrorKind::Generic: return it ? "errore" : "error";
    }
    return "error";
}

ErrorKind classify(const Diagnostic& diag, const std::string& /*source*/) {
    const std::string& m = diag.message;
    if (diag.severity == Diagnostic::Severity::Warning &&
        (contains(m, "clamped") || contains(m, "beyond patched")))
        return ErrorKind::OutOfRange;
    if (contains(m, "unknown command")) return ErrorKind::UnknownVerb;
    if (contains(m, "unknown attribute")) return ErrorKind::UnknownAttribute;
    if (contains(m, "unknown") && contains(m, "value")) return ErrorKind::UnknownValue;
    if (contains(m, "unknown selection term")) return ErrorKind::UnknownValue;
    if (contains(m, "expected object kind")) return ErrorKind::UnknownObjectKind;
    if (contains(m, "unterminated string")) return ErrorKind::UnterminatedString;
    if (contains(m, "range end before start")) return ErrorKind::ReversedRange;
    if (contains(m, "across object kinds")) return ErrorKind::CrossKind;
    if (contains(m, "unexpected character")) return ErrorKind::UnknownCharacter;
    if (contains(m, "unexpected token")) return ErrorKind::UnexpectedToken;
    if (contains(m, "expected value") || contains(m, "expected wait time") ||
        (contains(m, "expected") && contains(m, "time")))
        return ErrorKind::MissingValue;
    if (contains(m, "must be") || contains(m, "will be clamped"))
        return ErrorKind::OutOfRange;
    if (contains(m, "expected")) return ErrorKind::MissingToken;
    return ErrorKind::Generic;
}

std::string localizeDiagnostic(const Diagnostic& diag, Lang lang) {
    if (lang == Lang::En) return diag.message;
    const std::string& m = diag.message;
    std::string q = quotedPart(m);
    if (contains(m, "unknown command")) return "comando sconosciuto '" + q + "'";
    if (contains(m, "unknown attribute")) return "attributo sconosciuto '" + q + "'";
    if (contains(m, "unknown") && contains(m, "value"))
        return "valore sconosciuto '" + q + "'";
    if (contains(m, "unknown selection term"))
        return "termine di selezione sconosciuto '" + q + "'";
    if (contains(m, "unterminated string")) return "virgolette non chiuse";
    if (contains(m, "range end before start"))
        return "la fine dell'intervallo è prima dell'inizio";
    if (contains(m, "across object kinds"))
        return "non si può copiare/spostare tra tipi di oggetto diversi";
    if (contains(m, "unexpected character"))
        return "carattere inatteso '" + q + "'";
    if (contains(m, "unexpected token")) return "elemento inatteso '" + q + "'";
    if (contains(m, "value above 100")) return "valore sopra 100: verrà limitato";
    if (contains(m, "beyond patched")) return "id proiettore oltre quelli patchati";
    if (contains(m, "fixture id must be an integer"))
        return "l'id del proiettore deve essere un intero";
    if (contains(m, "fixture id must be >= 1"))
        return "l'id del proiettore deve essere >= 1";
    if (contains(m, "step must be >= 1")) return "il passo deve essere >= 1";
    if (contains(m, "run expects a macro")) return "run richiede una macro";
    if (contains(m, "time must be >= 0")) return "il tempo deve essere >= 0";
    if (contains(m, "expected object kind"))
        return "atteso un tipo di oggetto (preset, group, cue o macro)";
    if (contains(m, "expected attribute assignment"))
        return "attesa un'assegnazione di attributo (es. dimmer=75)";
    if (contains(m, "expected value for"))
        return "atteso un valore per " + trim(m.substr(m.rfind(' ') + 1));
    if (contains(m, "expected value")) return "atteso un valore";
    if (contains(m, "expected wait time")) return "atteso il tempo di attesa";
    if ((contains(m, "expected") && contains(m, "time")))
        return "atteso un tempo in secondi";
    if (contains(m, "expected selection")) return "attesa una selezione";
    if (contains(m, "expected command")) return "atteso un comando";
    if (contains(m, "expected new label")) return "atteso il nuovo nome tra virgolette";
    if (contains(m, "expected variable name")) return "atteso il nome della variabile ($nome)";
    if (contains(m, "expected $variable")) return "attesa una $variabile nella condizione";
    if (contains(m, "expected comparison operator"))
        return "atteso un operatore di confronto (> < >= <= == !=)";
    if (contains(m, "expected comparison value")) return "atteso un valore di confronto";
    if (contains(m, "expected ->")) return "atteso -> tra sorgente e destinazione";
    if (contains(m, "expected end of range")) return "attesa la fine dell'intervallo";
    if (contains(m, "expected step size")) return "attesa la dimensione del passo";
    if (contains(m, "expected group")) return "atteso id o nome del gruppo";
    if (contains(m, "expected filter value")) return "atteso il valore del filtro";
    if (contains(m, "expected spread end")) return "attesa la fine dello spread";
    if (contains(m, "expected")) {
        std::string what = diag.expected.empty()
            ? trim(m.substr(std::string("expected").size())) : diag.expected;
        return "atteso: " + what;
    }
    return m;
}

std::string renderCaret(const std::string& source, const Diagnostic& diag) {
    std::size_t pos = std::min(diag.pos, source.size());
    std::size_t lineStart = source.rfind('\n', pos == 0 ? 0 : pos - 1);
    lineStart = lineStart == std::string::npos ? 0 : lineStart + 1;
    std::size_t lineEnd = source.find('\n', pos);
    if (lineEnd == std::string::npos) lineEnd = source.size();
    std::string line = source.substr(lineStart, lineEnd - lineStart);
    auto countCp = [](const std::string& s) {
        std::size_t n = 0;
        for (unsigned char c : s) if ((c & 0xC0) != 0x80) ++n;
        return n;
    };
    std::size_t before = countCp(source.substr(lineStart, pos - lineStart));
    std::size_t span = std::max<std::size_t>(
        1, countCp(source.substr(pos, std::min(diag.length, lineEnd - pos))));
    std::string shown = line;
    std::replace(shown.begin(), shown.end(), '\t', ' ');
    return shown + "\n" + std::string(before, ' ') + std::string(span, '^');
}

namespace {

Localized explain(ErrorKind kind, const Diagnostic& diag,
                  const std::string& span) {
    std::string sug = diag.suggestion;
    switch (kind) {
    case ErrorKind::UnknownVerb:
        return {"'" + span + "' is not a Photon command." +
                    (sug.empty() ? " Try help for the verb list."
                                 : " Did you mean '" + sug + "'?"),
                "'" + span + "' non è un comando Photon." +
                    (sug.empty() ? " Prova help per la lista dei verbi."
                                 : " Intendevi '" + sug + "'?")};
    case ErrorKind::UnknownAttribute:
        return {"'" + span + "' is not an attribute." +
                    (sug.empty() ? "" : " Did you mean '" + sug + "'?"),
                "'" + span + "' non è un attributo." +
                    (sug.empty() ? "" : " Intendevi '" + sug + "'?")};
    case ErrorKind::UnknownValue:
        return {"'" + span + "' is not a valid value here." +
                    (diag.expected.empty() ? "" : " Expected: " + diag.expected + "."),
                "'" + span + "' non è un valore valido qui." +
                    (diag.expected.empty() ? "" : " Atteso: " + diag.expected + ".")};
    case ErrorKind::MissingValue:
        return {"A value is missing here" +
                    (diag.expected.empty() ? "." : " (expected " + diag.expected + ")."),
                "Qui manca un valore" +
                    (diag.expected.empty() ? "." : " (atteso " + diag.expected + ").")};
    case ErrorKind::MissingToken:
    case ErrorKind::UnknownObjectKind:
        return {"Something is missing here" +
                    (diag.expected.empty() ? "." : ": expected " + diag.expected + "."),
                "Qui manca qualcosa" +
                    (diag.expected.empty() ? "." : ": atteso " + diag.expected + ".")};
    case ErrorKind::UnexpectedToken:
    case ErrorKind::UnknownCharacter:
        return {"'" + span + "' does not belong here; removing it may fix the command.",
                "'" + span + "' qui non ci va; rimuoverlo può correggere il comando."};
    case ErrorKind::UnterminatedString:
        return {"This quoted name is never closed; add a closing quote.",
                "Questo nome tra virgolette non viene mai chiuso; aggiungi la virgoletta finale."};
    case ErrorKind::ReversedRange:
        return {"The range ends before it starts; swap the two ends.",
                "L'intervallo finisce prima di iniziare; inverti i due estremi."};
    case ErrorKind::CrossKind:
        return {"Copy/move needs the same object kind on both sides.",
                "Copia/sposta richiede lo stesso tipo di oggetto da entrambi i lati."};
    case ErrorKind::OutOfRange:
        return {"This value is outside the allowed range and will be clamped.",
                "Questo valore è fuori dall'intervallo consentito e verrà limitato."};
    case ErrorKind::Generic:
        return {diag.message + ".", localizeDiagnostic(diag, Lang::It) + "."};
    }
    return {diag.message, localizeDiagnostic(diag, Lang::It)};
}

void addFix(std::vector<Fix>& fixes, Localized title, TextEdit edit,
            double confidence) {
    for (auto& f : fixes)
        if (f.edit.pos == edit.pos && f.edit.length == edit.length &&
            f.edit.replacement == edit.replacement) {
            f.confidence = std::max(f.confidence, confidence);
            return;
        }
    fixes.push_back({std::move(title), std::move(edit), confidence, false});
}

// Textual pattern repairs that diagnostics alone cannot express.
void patternFixes(const std::string& source, const Catalog& catalog,
                  std::vector<Fix>& fixes) {
    // Decimal comma after '=': dimmer=50,5 -> dimmer=50.5
    for (std::size_t i = 1; i + 1 < source.size(); ++i) {
        if (source[i] == ',' && std::isdigit((unsigned char)source[i - 1]) &&
            std::isdigit((unsigned char)source[i + 1])) {
            std::size_t j = i;
            while (j > 0 && (std::isdigit((unsigned char)source[j - 1]) ||
                             source[j - 1] == '.')) --j;
            if (j > 0 && source[j - 1] == '=')
                addFix(fixes,
                       {"Use a decimal point instead of a comma",
                        "Usa il punto decimale invece della virgola"},
                       {i, 1, "."}, 0.92);
        }
        // Double equals in an assignment: dimmer==50 -> dimmer=50
        if (source[i] == '=' && source[i - 1] == '=' && i >= 2 &&
            (std::isalnum((unsigned char)source[i - 2]) || source[i - 2] == '_'))
            addFix(fixes, {"Single = for assignment", "Un solo = per l'assegnazione"},
                   {i - 1, 2, "="}, 0.9);
        // Smart quotes.
        if ((unsigned char)source[i] == 0x80 && i >= 2 &&
            (unsigned char)source[i - 2] == 0xE2 &&
            ((unsigned char)source[i - 1] == 0x9C ||
             (unsigned char)source[i - 1] == 0x9D))
            addFix(fixes, {"Use straight quotes", "Usa le virgolette dritte"},
                   {i - 2, 3, "\""}, 0.9);
    }
    // Missing '=' / ':' instead of '=': set dimmer 50, set dimmer:50
    for (std::size_t i = 0; i < source.size();) {
        if (!isIdentStart(source[i])) { ++i; continue; }
        std::size_t j = i;
        while (j < source.size() &&
               (std::isalnum((unsigned char)source[j]) || source[j] == '_')) ++j;
        std::string word = lowerAscii(source.substr(i, j - i));
        if (catalog.hasAttribute(word) || !italianToPhoton(word).empty()) {
            std::size_t k = j;
            while (k < source.size() && source[k] == ' ') ++k;
            if (k < source.size() && source[k] == ':' && k + 1 < source.size() &&
                source[k + 1] != ':')
                addFix(fixes, {"Use = for assignment", "Usa = per l'assegnazione"},
                       {k, 1, "="}, 0.9);
            else if (k > j && k < source.size() &&
                     (std::isdigit((unsigned char)source[k]) || source[k] == '#')) {
                // Only when the attribute is in a set-like position: the
                // preceding word is set/a selection, not e.g. "preset 3".
                std::size_t p = i;
                while (p > 0 && source[p - 1] == ' ') --p;
                std::size_t q = p;
                while (q > 0 && (std::isalnum((unsigned char)source[q - 1]) ||
                                 source[q - 1] == '.' || source[q - 1] == ';'))
                    --q;
                std::string prev = lowerAscii(source.substr(q, p - q));
                if (prev == "set" || prev == "imposta" || q == p ||
                    (!prev.empty() && std::isdigit((unsigned char)prev[0])))
                    addFix(fixes,
                           {"Insert the missing =", "Inserisci l'= mancante"},
                           {j, k - j, "="}, 0.88);
            }
        }
        i = j;
    }
}

std::vector<Fix> fixesFor(const std::string& source, const Diagnostic& diag,
                          ErrorKind kind, const Catalog& catalog) {
    std::vector<Fix> fixes;
    std::size_t pos = std::min(diag.pos, source.size());
    std::size_t len = std::min(diag.length, source.size() - pos);
    std::string span = source.substr(pos, len);

    std::string italian = italianToPhoton(span);
    if (!italian.empty() && fold(span) != italian)
        addFix(fixes,
               {"'" + span + "' is Italian for '" + italian + "'",
                "'" + span + "' in Photon si dice '" + italian + "'"},
               {pos, len, italian}, 0.96);
    if (!diag.suggestion.empty() && diag.suggestion != span) {
        double conf = 0.92 - 0.08 * editDistance(span, diag.suggestion);
        addFix(fixes,
               {"Replace with '" + diag.suggestion + "'",
                "Sostituisci con '" + diag.suggestion + "'"},
               {pos, len, diag.suggestion}, std::max(0.55, conf));
    }

    switch (kind) {
    case ErrorKind::MissingValue: {
        std::string value = "100";
        if (contains(diag.message, "time")) value = "1";
        else if (contains(diag.message, "for color")) value = "#ffffff";
        else {
            for (auto& [attr, values] : catalog.namedValues)
                if (contains(diag.message, "for " + attr) && !values.empty())
                    value = values[0];
        }
        std::string insert = (pos > 0 && source[pos - 1] != '=' &&
                              source[pos - 1] != ' ') ? " " + value : value;
        addFix(fixes, {"Insert a value (" + value + ")",
                       "Inserisci un valore (" + value + ")"},
               {pos, 0, insert}, 0.7);
        break;
    }
    case ErrorKind::MissingToken:
    case ErrorKind::UnknownObjectKind: {
        const std::string& e = diag.expected;
        if (contains(e, "->") || contains(diag.message, "expected ->"))
            addFix(fixes, {"Insert ->", "Inserisci ->"}, {pos, 0, "-> "}, 0.85);
        else if (e == "}" || contains(diag.message, "expected }"))
            addFix(fixes, {"Close the block with }", "Chiudi il blocco con }"},
                   {source.size(), 0, " }"}, 0.85);
        else if (contains(e, "{"))
            addFix(fixes, {"Add an empty { } block", "Aggiungi un blocco { } vuoto"},
                   {source.size(), 0, " { }"}, 0.6);
        else if (e == "=" || contains(diag.message, "expected ="))
            addFix(fixes, {"Insert =", "Inserisci ="}, {pos, 0, "= "}, 0.85);
        else if (contains(e, "preset | group"))
            addFix(fixes, {"Insert the object kind 'preset'",
                           "Inserisci il tipo di oggetto 'preset'"},
                   {pos, 0, "preset "}, 0.65);
        else if (contains(diag.message, "expected selection"))
            addFix(fixes, {"Select all fixtures", "Seleziona tutti i proiettori"},
                   {pos, 0, "all "}, 0.6);
        else if (contains(diag.message, "expected new label"))
            addFix(fixes, {"Add a quoted name", "Aggiungi un nome tra virgolette"},
                   {source.size(), 0, " \"Name\""}, 0.65);
        else if (contains(diag.message, "variable name"))
            addFix(fixes, {"Insert $value", "Inserisci $value"},
                   {pos, 0, "$value "}, 0.6);
        else if (contains(diag.message, "comparison operator"))
            addFix(fixes, {"Insert >", "Inserisci >"}, {pos, 0, "> "}, 0.6);
        else if (contains(diag.message, "expected command") && len > 0)
            addFix(fixes, {"Remove '" + span + "'", "Rimuovi '" + span + "'"},
                   {pos, len, ""}, 0.55);
        break;
    }
    case ErrorKind::UnterminatedString:
        addFix(fixes, {"Close the quote", "Chiudi le virgolette"},
               {std::min(pos + len, source.size()), 0, "\""}, 0.92);
        break;
    case ErrorKind::UnexpectedToken:
    case ErrorKind::UnknownCharacter:
        if (len > 0)
            addFix(fixes, {"Remove '" + span + "'", "Rimuovi '" + span + "'"},
                   {pos, len, ""}, 0.62);
        break;
    case ErrorKind::ReversedRange: {
        // Find a..b around the diagnostic position and swap.
        std::size_t dots = source.rfind("..", pos);
        if (dots != std::string::npos) {
            std::size_t a = dots;
            while (a > 0 && std::isdigit((unsigned char)source[a - 1])) --a;
            std::size_t b = dots + 2;
            while (b < source.size() && std::isdigit((unsigned char)source[b])) ++b;
            if (a < dots && b > dots + 2)
                addFix(fixes,
                       {"Swap the range ends", "Inverti gli estremi dell'intervallo"},
                       {a, b - a,
                        source.substr(dots + 2, b - dots - 2) + ".." +
                            source.substr(a, dots - a)},
                       0.94);
        }
        break;
    }
    case ErrorKind::CrossKind: {
        static const std::vector<std::string> kinds = {
            "preset", "group", "cue", "macro"};
        std::vector<std::pair<std::size_t, std::string>> found;
        for (std::size_t i = 0; i < source.size();) {
            if (!isIdentStart(source[i])) { ++i; continue; }
            std::size_t j = i;
            while (j < source.size() &&
                   (std::isalnum((unsigned char)source[j]) || source[j] == '_'))
                ++j;
            std::string w = lowerAscii(source.substr(i, j - i));
            if (std::find(kinds.begin(), kinds.end(), w) != kinds.end())
                found.push_back({i, w});
            i = j;
        }
        if (found.size() >= 2 && found.front().second != found.back().second)
            addFix(fixes,
                   {"Make the destination a " + found.front().second + " too",
                    "Rendi anche la destinazione un " + found.front().second},
                   {found.back().first, found.back().second.size(),
                    found.front().second},
                   0.8);
        break;
    }
    case ErrorKind::OutOfRange: {
        double n;
        if (parseNumber(span, n) && n > 100)
            addFix(fixes, {"Clamp to 100", "Limita a 100"}, {pos, len, "100"}, 0.9);
        break;
    }
    default: break;
    }
    patternFixes(source, catalog, fixes);
    return fixes;
}

void verifyFixes(const std::string& source, const Catalog& catalog,
                 std::vector<Fix>& fixes) {
    int before = parseScore(source, catalog);
    for (auto& fix : fixes) {
        int after = parseScore(applyEdit(source, fix.edit), catalog);
        fix.verified = after < before;
        if (fix.verified)
            fix.confidence = std::min(0.99, fix.confidence + 0.04);
        else
            fix.confidence *= 0.6;
    }
    std::stable_sort(fixes.begin(), fixes.end(), [](const Fix& a, const Fix& b) {
        if (a.verified != b.verified) return a.verified > b.verified;
        return a.confidence > b.confidence;
    });
}

}  // namespace

RecoveryReport recover(const std::string& source, const Catalog& catalog) {
    RecoveryReport report;
    auto parsed = cmd2::parse(source, catalog);
    report.ok = parsed.ok();
    for (auto& seg : splitCommands(source)) {
        if (cmd2::parse(seg, catalog).ok()) report.validCommands.push_back(seg);
        else report.brokenCommands.push_back(seg);
    }
    std::set<std::string> seenDiag;
    for (auto& diag : parsed.diagnostics) {
        std::string key = std::to_string(diag.pos) + ":" + diag.message;
        if (!seenDiag.insert(key).second) continue;
        RecoveredError re;
        re.diag = diag;
        re.kind = classify(diag, source);
        std::size_t pos = std::min(diag.pos, source.size());
        std::string span = source.substr(
            pos, std::min(diag.length, source.size() - pos));
        re.explanation = explain(re.kind, diag, span);
        re.fixes = fixesFor(source, diag, re.kind, catalog);
        verifyFixes(source, catalog, re.fixes);
        report.errors.push_back(std::move(re));
    }

    // Iterative repair: repeatedly apply the best verified fix.
    std::string current = source;
    double confidence = 1.0;
    for (int round = 0; round < 8; ++round) {
        auto reparsed = cmd2::parse(current, catalog);
        bool clean = reparsed.ok() && reparsed.diagnostics.empty();
        if (clean) break;
        // Find the best verified fix across this round's diagnostics.
        std::optional<Fix> best;
        std::set<std::string> seen;
        for (auto& diag : reparsed.diagnostics) {
            if (!seen.insert(std::to_string(diag.pos) + diag.message).second)
                continue;
            auto fixes = fixesFor(current, diag, classify(diag, current),
                                  catalog);
            verifyFixes(current, catalog, fixes);
            for (auto& fix : fixes)
                if (fix.verified &&
                    (!best || fix.confidence > best->confidence))
                    best = fix;
        }
        if (!best) break;
        current = applyEdit(current, best->edit);
        confidence *= best->confidence;
    }
    report.correctedScript = current;
    auto finalParse = cmd2::parse(current, catalog);
    report.correctedParses = finalParse.ok();
    report.confidence = report.ok && current == source
        ? 1.0
        : (report.correctedParses ? std::max(0.3, confidence) : confidence * 0.5);
    return report;
}

std::string RecoveryReport::summary(Lang lang) const {
    std::ostringstream os;
    bool it = lang == Lang::It;
    if (ok && errors.empty()) {
        os << (it ? "Nessun errore: lo script è valido."
                  : "No errors: the script is valid.");
        return os.str();
    }
    int errorCount = 0, warningCount = 0;
    for (auto& e : errors)
        (e.diag.severity == Diagnostic::Severity::Error ? errorCount
                                                        : warningCount)++;
    os << (it ? "Trovati " : "Found ") << errorCount
       << (it ? " errori" : " error(s)");
    if (warningCount)
        os << (it ? " e " : " and ") << warningCount
           << (it ? " avvisi" : " warning(s)");
    os << ". ";
    if (correctedParses && !ok)
        os << (it ? "Correzione automatica disponibile: "
                  : "Automatic correction available: ")
           << correctedScript;
    else if (!brokenCommands.empty())
        os << (it ? "Comandi validi recuperabili: "
                  : "Salvageable valid commands: ")
           << validCommands.size() << "/" <<
              (validCommands.size() + brokenCommands.size());
    return os.str();
}

// ------------------------------------------------------------ repair session
RepairSession::RepairSession(std::string source, Catalog catalog)
    : catalog_(std::move(catalog)), current_(std::move(source)) {
    refresh();
}
void RepairSession::refresh() { report_ = recover(current_, catalog_); }
bool RepairSession::acceptFix(std::size_t errorIndex, std::size_t fixIndex) {
    if (errorIndex >= report_.errors.size()) return false;
    auto& fixes = report_.errors[errorIndex].fixes;
    if (fixIndex >= fixes.size()) return false;
    past_.push_back(current_);
    current_ = applyEdit(current_, fixes[fixIndex].edit);
    ++steps_;
    refresh();
    return true;
}
bool RepairSession::acceptBest() {
    for (std::size_t i = 0; i < report_.errors.size(); ++i)
        if (!report_.errors[i].fixes.empty() &&
            report_.errors[i].fixes[0].verified)
            return acceptFix(i, 0);
    return false;
}
bool RepairSession::acceptAll() {
    if (report_.correctedScript == current_) return false;
    past_.push_back(current_);
    current_ = report_.correctedScript;
    ++steps_;
    refresh();
    return true;
}
bool RepairSession::undo() {
    if (past_.empty()) return false;
    current_ = past_.back();
    past_.pop_back();
    if (steps_ > 0) --steps_;
    refresh();
    return true;
}

}  // namespace lumen::cmd3

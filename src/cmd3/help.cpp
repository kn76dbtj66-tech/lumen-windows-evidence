// cmd3 syntax help: IT/EN topic catalog, fuzzy search, contextual help,
// rendered pages and cheat sheet. Examples are validated against cmd2.
#include "internal.hpp"
#include <algorithm>
#include <sstream>

namespace lumen::cmd3 {
using namespace detail;
namespace {
HelpTopic topic(std::string id, std::vector<std::string> aliases,
                std::string category, std::string syntax,
                Localized title, Localized summary, Localized details,
                std::vector<std::string> examples,
                std::vector<std::string> seeAlso) {
    return {std::move(id), std::move(aliases), std::move(category),
            std::move(syntax), std::move(title), std::move(summary),
            std::move(details), std::move(examples), std::move(seeAlso)};
}
}  // namespace

const std::vector<HelpTopic>& helpTopics() {
    static const std::vector<HelpTopic> topics = {
    topic("overview", {"help","aiuto","commands","comandi","start","inizio"},
        "system", "help [topic]",
        {"Photon script overview", "Panoramica Photon script"},
        {"Type a verb, a selection, or help <topic>. Commands separated by ; or newline, # starts a comment.",
         "Scrivi un verbo, una selezione o help <argomento>. Comandi separati da ; o invio, # inizia un commento."},
        {"Everything is validated before it runs and each line is one undo step. Verbs are case-insensitive. Press Tab for autocomplete, F1 for help.",
         "Tutto viene validato prima dell'esecuzione e ogni riga è un passo di annullamento. I verbi non distinguono maiuscole. Tab per il completamento, F1 per l'aiuto."},
        {"help sel", "sel 1..4; set dimmer=80"},
        {"sel","set","macro","errors"}),
    topic("sel", {"sel","select","seleziona","selezione","fixtures","proiettori"},
        "select", "sel <selection>  |  <selection>",
        {"Select fixtures", "Selezionare i proiettori"},
        {"Build the current selection with ranges, steps, groups and filters.",
         "Costruisci la selezione corrente con intervalli, passi, gruppi e filtri."},
        {"Ranges use .. (or thru), + adds, - removes, step N takes every Nth. Filters: odd/even/invert/all/none, group:name, type:wash, name:back. A bare selection selects; a bare selection followed by assignments sets values.",
         "Gli intervalli usano .. (o thru), + aggiunge, - rimuove, step N prende uno ogni N. Filtri: odd/even/invert/all/none, group:nome, type:wash, name:back. Una selezione da sola seleziona; seguita da assegnazioni imposta valori."},
        {"sel 1..8 step 2", "sel 1..6 - 2,4", "1,3,5..9 odd", "sel type:wash"},
        {"set","selection","group"}),
    topic("selection", {"selection","algebra","range","intervallo","filtri","filters","odd","even","dispari","pari"},
        "select", "1..8 step 2 + group:front - 3",
        {"Selection algebra", "Algebra delle selezioni"},
        {"Combine ranges, groups and filters into one selection.",
         "Combina intervalli, gruppi e filtri in una selezione."},
        {"Terms apply left to right. odd/even filter the current result, invert flips it against the whole rig. Reversed ranges (8..2) are an error: write 2..8.",
         "I termini si applicano da sinistra a destra. odd/even filtrano il risultato, invert lo ribalta rispetto a tutto l'impianto. Intervalli invertiti (8..2) sono un errore: scrivi 2..8."},
        {"sel 1..10 odd", "sel 1..3 invert", "sel all - group:front"},
        {"sel","group"}),
    topic("set", {"set","imposta","valori","values","programmer"},
        "program", "set [selection] attr=value ... [fade <s>] [delay <s>]",
        {"Set attribute values", "Impostare valori attributo"},
        {"Write programmer values for the selection (or a given selection).",
         "Scrivi valori nel programmer per la selezione (o una selezione data)."},
        {"Values are 0..100 (percent), += and -= adjust relatively, spread 0..100 fans across the selection. Out-of-range values warn and clamp. fade/delay set timing in seconds.",
         "I valori sono 0..100 (percentuale), += e -= regolano in relativo, lo spread 0..100 distribuisce sulla selezione. Valori fuori intervallo avvisano e vengono limitati. fade/delay impostano i tempi in secondi."},
        {"set dimmer=75% pan+=5", "1..8 dimmer=50 fade 2s", "set dimmer=0..100"},
        {"attributes","spread","fade"}),
    topic("attributes", {"attributes","attributi","dimmer","pan","tilt","gobo","color","colore"},
        "program", "set dimmer=75 pan=center color=#ff8800 gobo=open",
        {"Attributes", "Attributi"},
        {"dimmer, pan, tilt, color, red/green/blue/white/amber, strobe, zoom, focus, iris, frost, gobo, prism, shutter, speed, rotation, cto, uv.",
         "dimmer, pan, tilt, color, red/green/blue/white/amber, strobe, zoom, focus, iris, frost, gobo, prism, shutter, speed, rotation, cto, uv."},
        {"Named values exist for gobo (open/dots/lines/stars/breakup), shutter (open/closed/strobe/pulse/random) and prism (off/3facet/5facet/linear). pan/tilt accept center. Unknown attributes suggest the closest known name.",
         "Valori nominali per gobo (open/dots/lines/stars/breakup), shutter (open/closed/strobe/pulse/random) e prism (off/3facet/5facet/linear). pan/tilt accettano center. Attributi sconosciuti suggeriscono il nome più vicino."},
        {"set color=#ff8800 gobo=open pan=center", "set strobe=50 shutter=strobe"},
        {"set","colors"}),
    topic("colors", {"colors","colori","hex","rgb","rosso","red"},
        "program", "set color=#rrggbb",
        {"Colors", "Colori"},
        {"Hex colors #rrggbb, or mix red/green/blue/white/amber channels.",
         "Colori esadecimali #rrggbb, oppure mixa i canali red/green/blue/white/amber."},
        {"A # followed by 6 hex digits is a color, not a comment. Macro color parameters also accept names in English and Italian (red/rosso, amber/ambra, ...).",
         "Un # seguito da 6 cifre esadecimali è un colore, non un commento. I parametri colore delle macro accettano anche nomi in inglese e italiano (red/rosso, amber/ambra, ...)."},
        {"set color=#ff8800", "set red=100 green=40 blue=0"},
        {"attributes","macro-params"}),
    topic("spread", {"spread","fan","ventaglio","distribuisci","gradient","gradiente"},
        "program", "set dimmer=0..100",
        {"Spread (fan)", "Spread (ventaglio)"},
        {"Distribute a value range evenly across the selection, in order.",
         "Distribuisci un intervallo di valori sulla selezione, in ordine."},
        {"The first fixture gets the start value, the last gets the end value. Works for pan/tilt fans and dimmer gradients.",
         "Il primo proiettore riceve il valore iniziale, l'ultimo quello finale. Utile per ventagli pan/tilt e gradienti dimmer."},
        {"sel 1..8; set pan=20..80", "set dimmer=100..0"},
        {"set","sel"}),
    topic("fade", {"fade","delay","dissolvenza","ritardo","timing","tempi","seconds","secondi"},
        "program", "set dimmer=100 fade 2s delay 0.5s",
        {"Fade and delay", "Dissolvenza e ritardo"},
        {"Timing modifiers in seconds, on set, store cue and go.",
         "Modificatori di tempo in secondi, su set, store cue e go."},
        {"The s suffix is optional. delay waits before the fade starts.",
         "Il suffisso s è facoltativo. delay attende prima che la dissolvenza inizi."},
        {"set dimmer=100 fade 2s delay 0.5s", "store cue 2 fade 3"},
        {"set","cue","wait"}),
    topic("store", {"store","salva","memorizza","preset","cue","group","gruppo"},
        "objects", "store preset|group|cue|macro [id] [\"name\"]",
        {"Store objects", "Salvare oggetti"},
        {"Store the programmer/selection as a preset, group, cue or macro.",
         "Salva programmer/selezione come preset, gruppo, cue o macro."},
        {"The id is optional (next free is used), cue ids may be fractional (1.5). Storing over an existing id overwrites it; use update to be explicit. Macros take a { ... } body.",
         "L'id è facoltativo (viene usato il primo libero), gli id cue possono essere frazionari (1.5). Salvare su un id esistente lo sovrascrive; update lo rende esplicito. Le macro hanno un corpo { ... }."},
        {"store preset 3 \"Warm\"", "store cue 1.5 fade 3",
         "store macro 1 \"Intro\" { sel all; set dimmer=100; wait 1 }"},
        {"update","preset","cue","macro"}),
    topic("update", {"update","aggiorna","overwrite","sovrascrivi"},
        "objects", "update preset|group|cue|macro <id|name>",
        {"Update objects", "Aggiornare oggetti"},
        {"Overwrite an existing object from the current programmer/selection.",
         "Sovrascrivi un oggetto esistente dal programmer/selezione correnti."},
        {"Unlike store, update fails if the object does not exist, so typos cannot silently create new objects.",
         "A differenza di store, update fallisce se l'oggetto non esiste: gli errori di battitura non creano oggetti in silenzio."},
        {"update preset 3"},
        {"store","preset"}),
    topic("copy", {"copy","move","copia","sposta","duplica"},
        "objects", "copy|move <kind> <id> -> <kind> <id>",
        {"Copy and move", "Copiare e spostare"},
        {"Copy or move presets, groups, cues and macros to a free destination.",
         "Copia o sposta preset, gruppi, cue e macro su una destinazione libera."},
        {"Source and destination must be the same kind; the destination kind may be omitted (copy preset 3 at 4). An occupied destination is rejected, never overwritten.",
         "Sorgente e destinazione devono essere dello stesso tipo; il tipo di destinazione può essere omesso (copy preset 3 at 4). Una destinazione occupata viene rifiutata, mai sovrascritta."},
        {"copy preset 3 -> preset 4", "move cue 2 -> cue 5"},
        {"store","delete"}),
    topic("delete", {"delete","del","remove","elimina","cancella","rimuovi"},
        "objects", "delete preset|group|cue|macro <id|name>",
        {"Delete objects", "Eliminare oggetti"},
        {"Remove a preset, group, cue or macro. Undoable like everything else.",
         "Rimuovi un preset, gruppo, cue o macro. Annullabile come tutto il resto."},
        {"Deleting is one undo transaction. Macros that delete are flagged by the safety audit before they run.",
         "L'eliminazione è una transazione annullabile. Le macro che eliminano vengono segnalate dall'audit di sicurezza prima dell'esecuzione."},
        {"delete preset 3"},
        {"copy","undo","macro"}),
    topic("label", {"label","rename","rinomina","etichetta","nome","name"},
        "objects", "label preset|group|cue|macro <id> \"<name>\"",
        {"Label objects", "Rinominare oggetti"},
        {"Give an object a name you can recall it by.",
         "Dai a un oggetto un nome con cui richiamarlo."},
        {"Names are quoted when they contain spaces. Recall by name is case-insensitive.",
         "I nomi con spazi vanno tra virgolette. Il richiamo per nome non distingue maiuscole."},
        {"label preset 3 \"Amber\""},
        {"preset","store"}),
    topic("preset", {"preset","recall","richiama","richiamo"},
        "objects", "preset <id|name> [fade <s>]",
        {"Recall presets", "Richiamare preset"},
        {"Apply a stored preset to the programmer, by id or by name.",
         "Applica un preset salvato al programmer, per id o per nome."},
        {"Recall merges into the programmer; clear first for a clean state. Add fade for a timed transition.",
         "Il richiamo si fonde nel programmer; usa clear prima per uno stato pulito. Aggiungi fade per una transizione temporizzata."},
        {"preset 3", "preset 3 fade 2"},
        {"store","clear","fade"}),
    topic("group", {"group","gruppo","gruppi","groups"},
        "objects", "group <id|name>   |   sel group:<name>",
        {"Groups", "Gruppi"},
        {"Named fixture selections: recall selects, group: composes in algebra.",
         "Selezioni nominate di proiettori: il richiamo seleziona, group: compone nell'algebra."},
        {"Store the current selection with store group \"Front\". In selection algebra, group:front adds and - group:front removes.",
         "Salva la selezione corrente con store group \"Front\". Nell'algebra, group:front aggiunge e - group:front rimuove."},
        {"group 1", "sel group:front + 9"},
        {"sel","store"}),
    topic("cue", {"cue","cues","scena","scene","go","vai"},
        "playback", "go [cue <id>] [fade <s>]   |   cue <id>",
        {"Cues and GO", "Cue e GO"},
        {"go advances to the next cue; go cue N jumps; cue N recalls values.",
         "go avanza alla cue successiva; go cue N salta; cue N richiama i valori."},
        {"Cue ids may be fractional so you can insert 1.5 between 1 and 2 without renumbering. release hands control back from the active cue.",
         "Gli id cue possono essere frazionari: inserisci 1.5 tra 1 e 2 senza rinumerare. release restituisce il controllo dalla cue attiva."},
        {"go", "go cue 2 fade 3", "cue 1.5"},
        {"store","release","fade"}),
    topic("release", {"release","rilascia","rilascio"},
        "playback", "release",
        {"Release", "Rilasciare"},
        {"Release the active cue and clear the programmer.",
         "Rilascia la cue attiva e azzera il programmer."},
        {"Use clear to only clear programmer values while a cue keeps playing.",
         "Usa clear per azzerare solo il programmer mentre una cue continua."},
        {"release"},
        {"cue","clear"}),
    topic("clear", {"clear","azzera","pulisci","reset"},
        "program", "clear [all | selection]",
        {"Clear programmer", "Azzerare il programmer"},
        {"clear empties programmer values; clear all also empties the selection.",
         "clear svuota i valori del programmer; clear all svuota anche la selezione."},
        {"Clearing is undoable. It never touches stored presets, groups or cues.",
         "L'azzeramento è annullabile. Non tocca mai preset, gruppi o cue salvati."},
        {"clear", "clear all"},
        {"release","undo"}),
    topic("blackout", {"blackout","buio","nero","emergenza"},
        "playback", "blackout [on|off]",
        {"Blackout", "Blackout"},
        {"Toggle the grand blackout. Bare blackout flips the state.",
         "Attiva/disattiva il blackout generale. blackout da solo inverte lo stato."},
        {"Blackout is a virtual/demo state in this build: no physical output is driven. Macros using blackout are flagged by the safety audit.",
         "In questa build il blackout è uno stato virtuale/demo: nessuna uscita fisica viene pilotata. Le macro con blackout sono segnalate dall'audit di sicurezza."},
        {"blackout on", "blackout off"},
        {"full","off","macro"}),
    topic("full", {"full","pieno","massimo"},
        "program", "full [selection]",
        {"Full", "Pieno"},
        {"Dimmer to 100 for the selection (or a given selection).",
         "Dimmer a 100 per la selezione (o una selezione data)."},
        {"Equivalent to set dimmer=100. Pair with fade for a timed bump.",
         "Equivale a set dimmer=100. Combinalo con fade per un bump temporizzato."},
        {"full", "full 1..4"},
        {"off","set"}),
    topic("off", {"off","spento","spegni","zero"},
        "program", "off [selection]",
        {"Off", "Spento"},
        {"Dimmer to 0 for the selection (or a given selection).",
         "Dimmer a 0 per la selezione (o una selezione data)."},
        {"Off writes a programmer value of 0; clear removes values entirely.",
         "Off scrive un valore programmer 0; clear rimuove del tutto i valori."},
        {"off", "off 1..4"},
        {"full","clear"}),
    topic("var", {"var","variable","variabile","variabili","let"},
        "system", "var $<name> = <expression>",
        {"Variables", "Variabili"},
        {"Named numbers you can use in expressions and conditions.",
         "Numeri nominati da usare in espressioni e condizioni."},
        {"Expressions support + - * / and parentheses. Variables live in the show and survive undo of later commands. Macro parameters use the same $name spelling.",
         "Le espressioni supportano + - * / e parentesi. Le variabili vivono nello show e sopravvivono all'annullamento dei comandi successivi. I parametri macro usano la stessa scrittura $nome."},
        {"var $speed = 1.5", "var $level = 80; set dimmer = $level"},
        {"if","macro-params"}),
    topic("if", {"if","se","condition","condizione","else","altrimenti"},
        "system", "if $<var> > <number> { ... } else { ... }",
        {"Conditionals", "Condizionali"},
        {"Branch on a variable comparison: > < >= <= == !=.",
         "Biforca in base a un confronto di variabile: > < >= <= == !=."},
        {"Branches are command blocks separated by ;. Inside macros, a bool parameter (1/0) drives if directly.",
         "I rami sono blocchi di comandi separati da ;. Nelle macro, un parametro bool (1/0) pilota direttamente if."},
        {"var $speed = 2; if $speed > 1 { set dimmer=80 } else { set dimmer=40 }"},
        {"var","macro"}),
    topic("wait", {"wait","attendi","aspetta","pausa","pause"},
        "system", "wait <seconds>",
        {"Wait", "Attesa"},
        {"Pause inside a macro or script; the host schedules the delay.",
         "Pausa dentro una macro o uno script; l'host pianifica il ritardo."},
        {"Waits accumulate into the macro plan, so the preview shows the exact timeline before anything runs.",
         "Le attese si accumulano nel piano macro: l'anteprima mostra la timeline esatta prima dell'esecuzione."},
        {"wait 1", "full; wait 0.5; off"},
        {"macro","fade"}),
    topic("undo", {"undo","redo","annulla","ripeti","history","cronologia"},
        "system", "undo   |   redo",
        {"Undo and redo", "Annullare e ripetere"},
        {"Every executed line (including whole macro runs) is one undo step.",
         "Ogni riga eseguita (incluse intere macro) è un passo di annullamento."},
        {"Undo depth is 200 transactions. Executing a new command after undo clears the redo branch.",
         "La profondità di annullamento è 200 transazioni. Eseguire un nuovo comando dopo undo cancella il ramo redo."},
        {"undo", "redo"},
        {"macro","errors"}),
    topic("macro", {"macro","macros","automazione","run","esegui","lancia"},
        "objects", "store macro [id] \"<name>\" { ... }   |   run macro <id|name>",
        {"Macros", "Macro"},
        {"Record command sequences and replay them as one undoable step.",
         "Registra sequenze di comandi e riproducile come un unico passo annullabile."},
        {"Macros can call other macros (nesting depth 8, cycles rejected), wait, branch on variables and take typed parameters. The library adds tags, categories, favorites, version history with rollback, a safety audit and a timed expansion preview before anything runs.",
         "Le macro possono chiamare altre macro (annidamento 8, cicli rifiutati), attendere, biforcare su variabili e ricevere parametri tipizzati. La libreria aggiunge tag, categorie, preferiti, cronologia versioni con rollback, audit di sicurezza e anteprima temporizzata prima dell'esecuzione."},
        {"store macro 1 \"Intro\" { sel all; set dimmer=100; wait 1 }",
         "run macro 1"},
        {"macro-params","wait","undo"}),
    topic("macro-params", {"macro-params","parameters","parametri","args","argomenti","typed","tipizzati"},
        "objects", "run macro intro level=80 target=1..8 color=rosso",
        {"Macro parameters", "Parametri macro"},
        {"Typed parameters (number, percent, text, selection, color, bool) with defaults and ranges, referenced as $name in the body.",
         "Parametri tipizzati (numero, percentuale, testo, selezione, colore, bool) con default e intervalli, riferiti come $nome nel corpo."},
        {"Arguments are validated and coerced before expansion: percent clamps to its range check, colors accept #rrggbb or EN/IT names, selections must parse, text is quoted/escaped safely. Unknown or missing required arguments abort the run with a localized explanation; nothing executes half-expanded.",
         "Gli argomenti sono validati e convertiti prima dell'espansione: le percentuali rispettano l'intervallo, i colori accettano #rrggbb o nomi EN/IT, le selezioni devono essere valide, il testo viene quotato in sicurezza. Argomenti sconosciuti o obbligatori mancanti annullano l'esecuzione con spiegazione localizzata; nulla viene eseguito a metà."},
        {"run macro 1"},
        {"macro","var","colors"}),
    topic("autocomplete", {"autocomplete","completamento","tab","suggestions","suggerimenti","ghost"},
        "system", "Tab / Shift+Tab, Esc closes",
        {"Autocomplete", "Completamento automatico"},
        {"Context-aware completion: verbs, attributes, values, object names, macro signatures and arguments, help topics, history and snippets.",
         "Completamento contestuale: verbi, attributi, valori, nomi oggetto, firme e argomenti macro, argomenti di aiuto, cronologia e snippet."},
        {"Matching is fuzzy and folds accents (intensita finds intensità). Ranking learns from what you accept and from history, favorites first; every suggestion can explain why it ranks there. Ghost text previews the best completion inline.",
         "La ricerca è fuzzy e ignora gli accenti (intensita trova intensità). L'ordinamento impara da ciò che accetti e dalla cronologia, preferiti prima; ogni suggerimento può spiegare il suo posto. Il testo ghost mostra in linea il miglior completamento."},
        {"help autocomplete"},
        {"keyboard","help-topic"}),
    topic("keyboard", {"keyboard","tastiera","shortcuts","scorciatoie","keys","tasti"},
        "system", "Enter execute, Tab complete, F1 help, Ctrl+Z/Y undo/redo",
        {"Keyboard", "Tastiera"},
        {"Enter runs, Tab cycles completions, Up/Down browse history, Esc closes or clears.",
         "Invio esegue, Tab cicla i completamenti, Su/Giù scorrono la cronologia, Esc chiude o pulisce."},
        {"Ctrl+A selects the line, Ctrl+U clears before the cursor, Ctrl+K clears after it. While browsing history your in-progress draft is preserved and restored.",
         "Ctrl+A seleziona la riga, Ctrl+U pulisce prima del cursore, Ctrl+K dopo. Mentre scorri la cronologia la bozza in corso viene conservata e ripristinata."},
        {"help keyboard"},
        {"autocomplete","undo"}),
    topic("errors", {"errors","errori","recovery","riparazione","fix","correggi","diagnostics","diagnostica"},
        "system", "recover: explain -> fix -> re-parse",
        {"Error recovery", "Recupero errori"},
        {"Errors are explained in plain Italian or English with the offending span underlined, plus ranked automatic fixes.",
         "Gli errori sono spiegati in italiano o inglese semplice, con il tratto incriminato sottolineato e correzioni automatiche ordinate."},
        {"Every proposed fix is verified by re-parsing before it is offered, so accepting fixes one by one always moves toward a valid script. Italian words (seleziona, imposta, colore), decimal commas (50,5) and missing = are repaired too. Valid commands can be salvaged from a broken script.",
         "Ogni correzione proposta è verificata ri-analizzando lo script prima di essere offerta: accettandole una a una si arriva sempre a uno script valido. Vengono riparate anche parole italiane (seleziona, imposta, colore), virgole decimali (50,5) e = mancanti. I comandi validi si possono salvare da uno script rotto."},
        {"help errors"},
        {"overview","autocomplete"}),
    topic("help-topic", {"help-topic","topics","argomenti","search","cerca"},
        "system", "help <topic>   |   search help in IT or EN",
        {"Finding help", "Trovare aiuto"},
        {"Search help by verb, concept or Italian word: 'dissolvenza', 'parametri macro', 'annulla'.",
         "Cerca aiuto per verbo, concetto o parola italiana: 'dissolvenza', 'parametri macro', 'annulla'."},
        {"Contextual help follows the cursor: after set it shows attributes, after store the object kinds, inside a macro call its parameters.",
         "L'aiuto contestuale segue il cursore: dopo set mostra gli attributi, dopo store i tipi di oggetto, dentro una chiamata macro i suoi parametri."},
        {"help fade", "help macro"},
        {"overview","autocomplete"}),
    };
    return topics;
}

namespace {
int topicScore(const HelpTopic& t, const std::string& query) {
    int best = fuzzyScore(query, t.id) * 3;
    for (auto& a : t.aliases) best = std::max(best, fuzzyScore(query, a) * 3);
    best = std::max(best, fuzzyScore(query, t.title.en) * 2);
    best = std::max(best, fuzzyScore(query, t.title.it) * 2);
    best = std::max(best, fuzzyScore(query, t.summary.en));
    best = std::max(best, fuzzyScore(query, t.summary.it));
    best = std::max(best, fuzzyScore(query, t.category));
    return best;
}
}  // namespace

std::vector<HelpHit> searchHelp(const std::string& query, std::size_t limit) {
    std::string q = trim(query);
    std::vector<HelpHit> hits;
    if (q.empty()) return hits;
    auto tokens = splitWords(q);
    for (auto& t : helpTopics()) {
        int score;
        if (tokens.size() <= 1) {
            score = topicScore(t, q);
        } else {
            score = 0;
            for (auto& tok : tokens) {
                int s = topicScore(t, tok);
                // Details/examples only count for multi-word concept search.
                s = std::max(s, fuzzyScore(tok, t.details.en) / 2);
                s = std::max(s, fuzzyScore(tok, t.details.it) / 2);
                if (s < 0) { score = -1; break; }
                score += s;
            }
        }
        if (score >= 0) hits.push_back({&t, score});
    }
    std::stable_sort(hits.begin(), hits.end(),
                     [](const HelpHit& a, const HelpHit& b) {
                         if (a.score != b.score) return a.score > b.score;
                         return a.topic->id < b.topic->id;
                     });
    if (hits.size() > limit) hits.resize(limit);
    return hits;
}

const HelpTopic* findHelp(const std::string& query) {
    std::string f = fold(trim(query));
    if (f.empty()) return nullptr;
    for (auto& t : helpTopics()) {
        if (fold(t.id) == f) return &t;
        for (auto& a : t.aliases) if (fold(a) == f) return &t;
    }
    auto hits = searchHelp(query, 1);
    return hits.empty() ? nullptr : hits[0].topic;
}

std::string renderHelp(const HelpTopic& topic, Lang lang) {
    std::ostringstream os;
    os << topic.title.get(lang) << "  [" << topic.id << "]\n";
    os << (lang == Lang::It ? "Sintassi: " : "Syntax:  ") << topic.syntax << "\n\n";
    os << topic.summary.get(lang) << "\n\n" << topic.details.get(lang) << "\n";
    if (!topic.examples.empty()) {
        os << "\n" << (lang == Lang::It ? "Esempi:\n" : "Examples:\n");
        for (auto& e : topic.examples) os << "  " << e << "\n";
    }
    if (!topic.seeAlso.empty()) {
        os << "\n" << (lang == Lang::It ? "Vedi anche: " : "See also: ");
        for (std::size_t i = 0; i < topic.seeAlso.size(); ++i) {
            if (i) os << ", ";
            os << "help " << topic.seeAlso[i];
        }
        os << "\n";
    }
    return os.str();
}

std::string cheatSheet(Lang lang) {
    std::ostringstream os;
    os << (lang == Lang::It ? "# Photon script — foglio rapido\n\n"
                            : "# Photon script — cheat sheet\n\n");
    std::string category;
    for (auto& t : helpTopics()) {
        if (t.category != category) {
            category = t.category;
            os << "## " << category << "\n\n";
        }
        os << "### " << t.title.get(lang) << " (`help " << t.id << "`)\n\n";
        os << "`" << t.syntax << "`\n\n" << t.summary.get(lang) << "\n\n";
        for (auto& e : t.examples) os << "- `" << e << "`\n";
        os << "\n";
    }
    return os.str();
}

const HelpTopic* contextualHelp(const std::string& input, std::size_t cursor) {
    std::string before = input.substr(0, std::min(cursor, input.size()));
    auto segPos = before.find_last_of(";\n{");
    std::string segment = trim(segPos == std::string::npos
                                   ? before : before.substr(segPos + 1));
    if (segment.empty()) return findHelp("overview");
    auto words = splitWords(segment);
    std::string first = fold(words[0]);
    if (first == "help")
        return words.size() > 1 ? findHelp(words[1]) : findHelp("help-topic");
    if (first == "run" || first == "macro") {
        // Inside a macro call with arguments, parameters are the topic.
        if (segment.find('=') != std::string::npos || words.size() > 2)
            return findHelp("macro-params");
        return findHelp("macro");
    }
    if (first == "set") {
        if (segment.find('=') != std::string::npos) return findHelp("attributes");
        return findHelp("set");
    }
    if (first == "sel" || first == "select") return findHelp("selection");
    if (first == "store" && words.size() > 1 && fold(words[1]) == "macro")
        return findHelp("macro");
    // Bare selection / assignment: digits or attr= at the start.
    if (std::isdigit((unsigned char)segment[0])) return findHelp("selection");
    const HelpTopic* byVerb = findHelp(first);
    if (byVerb) return byVerb;
    std::string photon = italianToPhoton(first);
    if (!photon.empty()) return findHelp(photon);
    return findHelp("overview");
}

std::vector<std::string> validateHelpExamples(const Catalog& catalog) {
    std::vector<std::string> failures;
    for (auto& t : helpTopics())
        for (auto& example : t.examples) {
            auto parsed = cmd2::parse(example, catalog);
            if (!parsed.ok()) failures.push_back(t.id + ": " + example);
        }
    return failures;
}

}  // namespace lumen::cmd3

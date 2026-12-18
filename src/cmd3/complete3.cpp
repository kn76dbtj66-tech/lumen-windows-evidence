// cmd3 autocomplete depth: context analysis, macro/help/history/snippet
// completions, learned ranking with reasons, ghost text, session machine.
#include "internal.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>

namespace lumen::cmd3 {
using namespace detail;
namespace {

bool isWordChar(char c) {
    return std::isalnum((unsigned char)c) || c == '_' || c == '$' ||
           c == '#' || c == ':' || c == '-';
}
std::string reasonText(const std::string& key, Lang lang) {
    bool it = lang == Lang::It;
    if (key == "prefix") return it ? "inizia così" : "prefix match";
    if (key == "fuzzy") return it ? "corrispondenza fuzzy" : "fuzzy match";
    if (key == "favorite") return it ? "preferito" : "favorite";
    if (key == "frequent") return it ? "usato spesso" : "frequently used";
    if (key == "recent") return it ? "recente" : "recent";
    if (key == "snippet") return "snippet";
    if (key == "history") return it ? "dalla cronologia" : "from history";
    return key;
}
std::string localizeDetail(const std::string& detail, Lang lang) {
    if (lang == Lang::En) return detail;
    static const std::map<std::string, std::string> map = {
        {"select fixtures","seleziona proiettori"},
        {"set attributes","imposta attributi"},
        {"store preset/group/cue/macro","salva preset/gruppo/cue/macro"},
        {"overwrite from programmer","sovrascrivi dal programmer"},
        {"copy object","copia oggetto"},{"move object","sposta oggetto"},
        {"delete object","elimina oggetto"},{"rename object","rinomina oggetto"},
        {"recall preset","richiama preset"},{"select group","seleziona gruppo"},
        {"recall cue","richiama cue"},{"run macro","esegui macro"},
        {"go next cue","cue successiva"},
        {"release programmer","rilascia programmer"},
        {"clear values","azzera valori"},{"toggle blackout","blackout on/off"},
        {"dimmer 100","dimmer 100"},{"dimmer 0","dimmer 0"},
        {"set $variable","imposta $variabile"},
        {"wait seconds","attendi secondi"},{"conditional","condizionale"},
        {"undo","annulla"},{"redo","ripeti"},{"help","aiuto"},
        {"all fixtures","tutti i proiettori"},{"odd fixtures","proiettori dispari"},
        {"even fixtures","proiettori pari"},{"odd","dispari"},{"even","pari"},
        {"invert selection","inverti selezione"},
        {"group by name","gruppo per nome"},{"filter by type","filtra per tipo"},
        {"filter by name","filtra per nome"},{"object","oggetto"},
        {"attribute","attributo"},{"fade seconds","dissolvenza (secondi)"},
        {"delay seconds","ritardo (secondi)"},{"variable","variabile"}};
    auto it = map.find(detail);
    return it == map.end() ? detail : it->second;
}
CompletionKind kindFromDetail(const std::string& detail,
                              const CompletionContext& ctx) {
    if (detail == "attribute") return CompletionKind::Attribute;
    if (detail == "variable") return CompletionKind::Variable;
    if (detail == "object") return CompletionKind::ObjectKind;
    if (detail.rfind("preset ", 0) == 0 || detail.rfind("group ", 0) == 0 ||
        detail.rfind("macro ", 0) == 0)
        return CompletionKind::ObjectName;
    if (ctx.kind == CompletionKind::AttrValue) return CompletionKind::AttrValue;
    if (ctx.kind == CompletionKind::Selection) return CompletionKind::Selection;
    return CompletionKind::Verb;
}

}  // namespace

std::string completionKindName(CompletionKind k, Lang lang) {
    bool it = lang == Lang::It;
    switch (k) {
    case CompletionKind::Verb: return it ? "comando" : "command";
    case CompletionKind::ObjectKind: return it ? "tipo oggetto" : "object kind";
    case CompletionKind::Attribute: return it ? "attributo" : "attribute";
    case CompletionKind::AttrValue: return it ? "valore" : "value";
    case CompletionKind::Macro: return "macro";
    case CompletionKind::MacroArg: return it ? "parametro macro" : "macro parameter";
    case CompletionKind::HelpTopic: return it ? "argomento aiuto" : "help topic";
    case CompletionKind::Variable: return it ? "variabile" : "variable";
    case CompletionKind::Selection: return it ? "selezione" : "selection";
    case CompletionKind::History: return it ? "cronologia" : "history";
    case CompletionKind::Snippet: return "snippet";
    case CompletionKind::ObjectName: return it ? "oggetto" : "object";
    }
    return "";
}

CompletionContext analyzeContext(const std::string& input, std::size_t cursor) {
    CompletionContext ctx;
    std::size_t cur = std::min(cursor, input.size());
    std::string before = input.substr(0, cur);
    std::size_t wordStart = before.size();
    while (wordStart > 0 && isWordChar(before[wordStart - 1])) --wordStart;
    // A trailing '=' means we complete a value: word is after it (maybe empty).
    ctx.word = before.substr(wordStart);
    ctx.wordStart = wordStart;
    std::size_t segStart = 0;
    auto segPos = before.find_last_of(";\n{");
    if (segPos != std::string::npos) segStart = segPos + 1;
    std::string segment = trim(before.substr(segStart, wordStart - segStart));
    ctx.segment = segment;
    auto words = splitWords(segment);
    std::string first = words.empty() ? "" : fold(words[0]);

    if (!ctx.word.empty() && ctx.word[0] == '$') {
        ctx.kind = CompletionKind::Variable;
        return ctx;
    }
    // attr=value completion (segment ends with attr= or attr=partial handled
    // because word stops at '=').
    if (!segment.empty() && segment.back() == '=') {
        std::size_t sp = segment.find_last_of(" \t");
        std::string lhs = trim(segment.substr(sp == std::string::npos ? 0 : sp + 1));
        lhs.pop_back();  // '='
        if (first == "run" || first == "macro") {
            ctx.kind = CompletionKind::MacroArg;
            ctx.attribute = lhs;
            if (words.size() >= 2)
                ctx.macroName = first == "run" && words.size() >= 3
                    ? words[2] : words[1];
        } else {
            ctx.kind = CompletionKind::AttrValue;
            ctx.attribute = lhs;
        }
        return ctx;
    }
    if (segment.empty()) { ctx.kind = CompletionKind::Verb; return ctx; }
    if (first == "help") { ctx.kind = CompletionKind::HelpTopic; return ctx; }
    if (first == "run") {
        if (words.size() < 2 || (words.size() == 2 && fold(words[1]) != "macro")) {
            ctx.kind = CompletionKind::ObjectKind; return ctx;
        }
        if (words.size() == 2) { ctx.kind = CompletionKind::Macro; return ctx; }
        ctx.kind = CompletionKind::MacroArg;
        ctx.macroName = words[2];
        return ctx;
    }
    if (first == "macro") {
        if (words.size() == 1) { ctx.kind = CompletionKind::Macro; return ctx; }
        ctx.kind = CompletionKind::MacroArg;
        ctx.macroName = words[1];
        return ctx;
    }
    if (first == "set") { ctx.kind = CompletionKind::Attribute; return ctx; }
    if (first == "sel" || first == "select") {
        ctx.kind = CompletionKind::Selection; return ctx;
    }
    if (first == "var" || first == "let") {
        ctx.kind = CompletionKind::Variable; return ctx;
    }
    static const std::set<std::string> objectVerbs = {
        "store", "update", "delete", "del", "label", "copy", "move", "go"};
    if (objectVerbs.count(first)) {
        ctx.kind = words.size() >= 2 ? CompletionKind::ObjectName
                                     : CompletionKind::ObjectKind;
        return ctx;
    }
    if (first == "preset" || first == "group" || first == "cue") {
        ctx.kind = CompletionKind::ObjectName; return ctx;
    }
    ctx.kind = CompletionKind::Verb;
    return ctx;
}

const std::vector<Snippet>& snippets() {
    static const std::vector<Snippet> list = {
        {"macro", "store macro ${1:1} \"${2:Name}\" { sel all; set dimmer=${3:100}; wait ${4:1} }",
         {"Store a macro block", "Salva un blocco macro"}},
        {"fadein", "sel ${1:all}; set dimmer=100 fade ${2:2}s",
         {"Fade the selection in", "Dissolvenza in entrata della selezione"}},
        {"dissolvenza", "sel ${1:all}; set dimmer=100 fade ${2:2}s",
         {"Fade the selection in", "Dissolvenza in entrata della selezione"}},
        {"fadeout", "sel ${1:all}; set dimmer=0 fade ${2:2}s",
         {"Fade the selection out", "Dissolvenza in uscita della selezione"}},
        {"storecue", "store cue ${1:1} fade ${2:3}",
         {"Store a cue with fade", "Salva una cue con dissolvenza"}},
        {"salvacue", "store cue ${1:1} fade ${2:3}",
         {"Store a cue with fade", "Salva una cue con dissolvenza"}},
        {"colorwash", "sel ${1:1..8}; set color=${2:#ff8800} dimmer=${3:80}",
         {"Color wash over a range", "Lavaggio colore su un intervallo"}},
        {"strobe", "set strobe=${1:50} shutter=strobe",
         {"Strobe burst setup", "Impostazione strobo"}},
        {"intro", "sel all; set dimmer=0; wait ${1:1}; set dimmer=100 fade ${2:3}s",
         {"Blackout-to-full intro", "Intro da buio a pieno"}},
    };
    return list;
}

std::pair<std::string, std::vector<std::size_t>> expandSnippet(
    const std::string& body) {
    std::string out;
    std::map<int, std::size_t> stops;
    for (std::size_t i = 0; i < body.size();) {
        if (body[i] == '$' && i + 1 < body.size() && body[i + 1] == '{') {
            std::size_t close = body.find('}', i + 2);
            if (close != std::string::npos) {
                std::string inner = body.substr(i + 2, close - i - 2);
                auto colon = inner.find(':');
                double n;
                int index = parseNumber(inner.substr(0, colon), n) ? int(n) : 0;
                std::string text = colon == std::string::npos
                    ? "" : inner.substr(colon + 1);
                if (!stops.count(index)) stops[index] = out.size();
                out += text;
                i = close + 1;
                continue;
            }
        }
        out += body[i++];
    }
    std::vector<std::size_t> ordered;
    for (auto& [index, offset] : stops) ordered.push_back(offset);
    return {out, ordered};
}

void CompletionEngine::recordHistory(const std::string& line) {
    std::string t = trim(line);
    if (t.empty()) return;
    if (!history.empty() && history.back() == t) return;
    history.push_back(t);
    if (history.size() > 200)
        history.erase(history.begin(), history.begin() + (history.size() - 200));
}
void CompletionEngine::recordAccepted(const std::string& insert) {
    ++freq_[fold(insert)];
}
int CompletionEngine::frequency(const std::string& insert) const {
    auto it = freq_.find(fold(insert));
    return it == freq_.end() ? 0 : it->second;
}

std::vector<CompletionItem> CompletionEngine::complete(
    const std::string& input, std::size_t cursor, Lang lang,
    std::size_t limit) const {
    CompletionContext ctx = analyzeContext(input, cursor);
    std::vector<CompletionItem> items;
    auto add = [&](CompletionItem item) {
        if (item.score < 0) return;
        item.reason = reasonText(
            fold(item.insert).rfind(fold(ctx.word), 0) == 0 && !ctx.word.empty()
                ? "prefix" : "fuzzy", lang);
        items.push_back(std::move(item));
    };

    // Base engine (cmd2): verbs, attributes, values, catalog names.
    for (auto& c : cmd2::complete(input, cursor, catalog, variables,
                                  limit * 3)) {
        CompletionItem item;
        item.insert = c.insert;
        item.display = c.display;
        item.detail = localizeDetail(c.detail, lang);
        item.kind = kindFromDetail(c.detail, ctx);
        item.score = c.score;
        add(std::move(item));
    }

    const std::string& word = ctx.word;
    if (ctx.kind == CompletionKind::Verb && ctx.segment.empty()) {
        // Italian verb aliases insert the Photon verb.
        static const std::vector<std::string> italian = {
            "seleziona","imposta","salva","aggiorna","copia","sposta",
            "elimina","rinomina","vai","rilascia","azzera","pieno",
            "spento","attendi","annulla","ripeti","aiuto","esegui"};
        for (auto& w : italian) {
            int s = fuzzyScore(word, w);
            if (s < 0) continue;
            std::string photon = italianToPhoton(w);
            CompletionItem item;
            item.insert = photon;
            item.display = photon + " (" + w + ")";
            item.detail = lang == Lang::It ? "comando" : "command";
            item.kind = CompletionKind::Verb;
            item.score = s;
            add(std::move(item));
        }
        // Snippets.
        for (auto& snip : snippets()) {
            int s = fuzzyScore(word, snip.trigger);
            if (s < 0) continue;
            auto [body, stops] = expandSnippet(snip.body);
            CompletionItem item;
            item.insert = body;
            item.display = snip.trigger + " …";
            item.detail = snip.detail.get(lang);
            item.kind = CompletionKind::Snippet;
            item.score = s - 5;
            item.tabStops = stops;
            add(std::move(item));
            items.back().reason = reasonText("snippet", lang);
        }
        // History lines (whole-line recall), most recent first.
        std::string typed = trim(input.substr(0, std::min(cursor, input.size())));
        if (typed.size() >= 2) {
            int recency = 0;
            for (auto it = history.rbegin(); it != history.rend(); ++it) {
                int s = fuzzyScore(typed, *it);
                if (fold(*it).rfind(fold(typed), 0) == 0)
                    s = std::max(s, 130);
                if (s < 0 || fold(*it) == fold(typed)) { ++recency; continue; }
                CompletionItem item;
                item.insert = *it;
                item.display = *it;
                item.detail = reasonText("history", lang);
                item.kind = CompletionKind::History;
                item.score = s - std::min(recency, 30);
                add(std::move(item));
                items.back().reason = reasonText("recent", lang);
                ++recency;
            }
        }
    }

    if (ctx.kind == CompletionKind::HelpTopic) {
        for (auto& t : helpTopics()) {
            int s = fuzzyScore(word, t.id);
            for (auto& a : t.aliases) s = std::max(s, fuzzyScore(word, a));
            if (s < 0) continue;
            CompletionItem item;
            item.insert = t.id;
            item.display = t.id;
            item.detail = t.title.get(lang);
            item.kind = CompletionKind::HelpTopic;
            item.score = s;
            add(std::move(item));
        }
    }

    if (ctx.kind == CompletionKind::Macro ||
        ctx.kind == CompletionKind::ObjectName) {
        for (auto& m : macros) {
            int s = fuzzyScore(word, m.name);
            if (s < 0) continue;
            CompletionItem item;
            item.insert = m.name.find(' ') == std::string::npos
                ? m.name : quote(m.name);
            item.display = m.signature();
            item.detail = (m.category.empty() ? std::string("macro")
                                              : m.category) +
                          (m.favorite ? " ★" : "");
            item.kind = CompletionKind::Macro;
            item.score = s + (m.favorite ? 30 : 0) +
                         int(std::min<std::int64_t>(m.runCount, 20));
            add(std::move(item));
            if (m.favorite) items.back().reason = reasonText("favorite", lang);
        }
    }

    if (ctx.kind == CompletionKind::MacroArg) {
        const MacroDef* macro = nullptr;
        double idNum;
        for (auto& m : macros)
            if (fold(m.name) == fold(ctx.macroName) ||
                (parseNumber(ctx.macroName, idNum) && m.id == int(idNum)))
                macro = &m;
        if (macro) {
            if (!ctx.attribute.empty()) {
                // Completing a parameter value.
                if (const MacroParam* p = macro->param(ctx.attribute)) {
                    std::vector<std::pair<std::string, std::string>> values;
                    switch (p->type) {
                    case ParamType::Bool:
                        values = {{"on", "1"}, {"off", "0"}}; break;
                    case ParamType::Percent:
                        values = {{"0","0%"},{"25","25%"},{"50","50%"},
                                  {"75","75%"},{"100","100%"}}; break;
                    case ParamType::Color:
                        values = {{"#ff0000","red/rosso"},
                                  {"#ff8800","amber/ambra"},
                                  {"#ffffff","white/bianco"},
                                  {"#0000ff","blue/blu"}}; break;
                    case ParamType::Selection:
                        values = {{"all","all"},{"1..8","1..8"}}; break;
                    default: break;
                    }
                    if (p->hasDefault())
                        values.push_back({p->defaultValue,
                                          lang == Lang::It ? "default" : "default"});
                    for (auto& [value, detail] : values) {
                        int s = fuzzyScore(word, value);
                        if (s < 0) continue;
                        CompletionItem item;
                        item.insert = value;
                        item.display = value;
                        item.detail = detail;
                        item.kind = CompletionKind::MacroArg;
                        item.score = s;
                        add(std::move(item));
                    }
                }
            } else {
                for (auto& p : macro->params) {
                    if (ctx.segment.find(p.name + "=") != std::string::npos)
                        continue;  // already given
                    int s = fuzzyScore(word, p.name);
                    if (s < 0) continue;
                    CompletionItem item;
                    item.insert = p.name + "=";
                    item.display = p.name + "=" +
                        (p.hasDefault() ? p.defaultValue : "");
                    item.detail = paramTypeName(p.type, lang) +
                        (p.required ? (lang == Lang::It ? " · obbligatorio"
                                                        : " · required") : "") +
                        (p.description.get(lang).empty()
                             ? "" : " · " + p.description.get(lang));
                    item.kind = CompletionKind::MacroArg;
                    item.score = s + (p.required ? 15 : 0);
                    add(std::move(item));
                }
            }
        }
    }

    if (ctx.kind == CompletionKind::Attribute) {
        static const std::vector<std::string> italianAttrs = {
            "intensita","colore","velocita","rosso","verde","blu",
            "bianco","ambra","giallo","ciano"};
        for (auto& w : italianAttrs) {
            int s = fuzzyScore(word, w);
            if (s < 0) continue;
            std::string photon = italianToPhoton(w);
            if (photon.empty() || !catalog.hasAttribute(photon)) continue;
            CompletionItem item;
            item.insert = photon + "=";
            item.display = photon + "= (" + w + ")";
            item.detail = lang == Lang::It ? "attributo" : "attribute";
            item.kind = CompletionKind::Attribute;
            item.score = s;
            add(std::move(item));
        }
    }

    if (ctx.kind == CompletionKind::AttrValue) {
        bool numeric = catalog.namedValues.count(ctx.attribute) == 0 &&
                       ctx.attribute != "color";
        if (numeric)
            for (auto& v : {"0", "25", "50", "75", "100"}) {
                int s = fuzzyScore(word, v);
                if (s < 0) continue;
                CompletionItem item;
                item.insert = v;
                item.display = std::string(v) + "%";
                item.detail = lang == Lang::It ? "valore" : "value";
                item.kind = CompletionKind::AttrValue;
                item.score = s - 10;
                add(std::move(item));
            }
        if (ctx.attribute == "color") {
            static const std::vector<std::pair<std::string, std::string>>
                named = {{"#ff0000","rosso"},{"#00ff00","verde"},
                         {"#0000ff","blu"},{"#ffffff","bianco"},
                         {"#ff8800","ambra"},{"#ffff00","giallo"}};
            for (auto& [hex, name] : named) {
                int s = std::max(fuzzyScore(word, hex), fuzzyScore(word, name));
                if (s < 0) continue;
                CompletionItem item;
                item.insert = hex;
                item.display = hex + " (" + name + ")";
                item.detail = lang == Lang::It ? "colore" : "color";
                item.kind = CompletionKind::AttrValue;
                item.score = s;
                add(std::move(item));
            }
        }
    }

    // Learned frequency boost + dedupe + rank.
    for (auto& item : items) {
        int freq = frequency(item.insert);
        if (freq > 0) {
            item.score += std::min(freq * 8, 40);
            item.reason = reasonText("frequent", lang);
        }
    }
    std::stable_sort(items.begin(), items.end(),
                     [](const CompletionItem& a, const CompletionItem& b) {
                         if (a.score != b.score) return a.score > b.score;
                         return fold(a.display) < fold(b.display);
                     });
    std::vector<CompletionItem> deduped;
    std::set<std::string> seen;
    for (auto& item : items) {
        std::string key = fold(item.insert) + "|" +
                          std::to_string(int(item.kind));
        if (seen.insert(key).second) deduped.push_back(item);
    }
    if (deduped.size() > limit) deduped.resize(limit);
    return deduped;
}

std::string CompletionEngine::ghostText(const std::string& input,
                                        std::size_t cursor, Lang lang) const {
    if (cursor != input.size()) return "";  // ghost only at end of line
    // Whole-line history recall wins: most recent line extending the input.
    if (trim(input).size() >= 3)
        for (auto it = history.rbegin(); it != history.rend(); ++it)
            if (it->size() > input.size() &&
                fold(*it).rfind(fold(input), 0) == 0)
                return it->substr(input.size());
    CompletionContext ctx = analyzeContext(input, cursor);
    if (ctx.word.empty()) return "";
    for (auto& item : complete(input, cursor, lang, 12)) {
        if (item.kind == CompletionKind::Snippet) continue;
        if (item.kind == CompletionKind::History) {
            if (fold(item.insert).rfind(fold(input), 0) == 0 &&
                item.insert.size() > input.size())
                return item.insert.substr(input.size());
            continue;
        }
        if (fold(item.insert).rfind(fold(ctx.word), 0) == 0 &&
            item.insert.size() > ctx.word.size())
            return item.insert.substr(ctx.word.size());
    }
    return "";
}

AppliedCompletion applyCompletion(const std::string& input, std::size_t cursor,
                                  const CompletionItem& item) {
    CompletionContext ctx = analyzeContext(input, cursor);
    std::size_t cur = std::min(cursor, input.size());
    std::size_t start = ctx.wordStart;
    if (item.kind == CompletionKind::History) {
        auto segPos = input.rfind(';', start == 0 ? 0 : start - 1);
        start = segPos == std::string::npos ? 0 : segPos + 1;
        while (start < cur && input[start] == ' ') ++start;
    }
    std::string text = input.substr(0, start) + item.insert + input.substr(cur);
    std::size_t newCursor = start + item.insert.size();
    if (!item.tabStops.empty()) {
        newCursor = start + std::min(item.tabStops[0], item.insert.size());
    } else if (item.kind != CompletionKind::History &&
               !item.insert.empty() &&
               item.insert.back() != '=' && item.insert.back() != ':' &&
               item.insert.back() != '{' && item.insert.back() != ' ' &&
               (newCursor >= text.size() || text[newCursor] != ' ')) {
        text.insert(newCursor, " ");
        ++newCursor;
    }
    return {text, newCursor};
}

void CompletionSession::show(std::vector<CompletionItem> list) {
    items = std::move(list);
    index = 0;
    open = !items.empty();
}
void CompletionSession::close() {
    open = false;
    items.clear();
    index = 0;
}
const CompletionItem* CompletionSession::current() const {
    return open && index < items.size() ? &items[index] : nullptr;
}
const CompletionItem* CompletionSession::next() {
    if (!open || items.empty()) return nullptr;
    index = (index + 1) % items.size();
    return current();
}
const CompletionItem* CompletionSession::previous() {
    if (!open || items.empty()) return nullptr;
    index = (index + items.size() - 1) % items.size();
    return current();
}
bool CompletionSession::accept(std::string& buffer, std::size_t& cursor) {
    const CompletionItem* item = current();
    if (!item) return false;
    CompletionItem copy = *item;
    auto applied = applyCompletion(buffer, cursor, copy);
    buffer = applied.text;
    cursor = applied.cursor;
    close();
    return true;
}

}  // namespace lumen::cmd3

// converse13: sequencing (prima... poi... infine, simultaneous,
// one-at-a-time, reverse order, waits). Order is part of the
// instruction: executing the same steps in another order is a
// different show, and simultaneous + one-at-a-time is a conflict.
#include "lumen/converse13/converse13.hpp"

#include <cctype>
#include <set>

namespace lumen::converse13 {
namespace {

bool anyPhrase(const std::string& f,
               std::initializer_list<const char*> ps,
               std::vector<std::string>& markers) {
    bool hit = false;
    for (const char* p : ps)
        if (containsPhrase(f, p)) { markers.emplace_back(p); hit = true; }
    return hit;
}

std::string stripPunct(std::string t) {
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.back())) &&
           t.back() != '\'')
        t.pop_back();
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.front())))
        t.erase(t.begin());
    return t;
}

// Remove a leading sequence marker from a step segment.
std::string stripMarker(std::string seg) {
    seg = trim(seg);
    static const char* kMarkers[] = {
        "e poi", "poi", "dopo di che", "dopo", "successivamente",
        "infine", "alla fine", "per ultimo", "prima", "per prima cosa",
        "anzitutto", "then", "after that", "afterwards", "finally",
        "lastly", "first", "firstly", "next", "e", "and"};
    for (const char* mk : kMarkers) {
        std::string p = mk;
        if (seg == p) return "";
        if (seg.rfind(p + " ", 0) == 0) return trim(seg.substr(p.size()));
        if (seg.rfind(p + ",", 0) == 0)
            return trim(seg.substr(p.size() + 1));
    }
    return seg;
}

}  // namespace

SequenceReport analyzeSequence(const std::string& text) {
    SequenceReport r;
    std::string f = foldText(text);
    auto& m = r.markers;

    bool firstMark = anyPhrase(
        f, {"prima", "per prima cosa", "anzitutto", "first",
            "firstly"}, m);
    // "il primo wash" is an ordinal (selection), not a sequence;
    // "prima" only counts when it is not "la prima <noun>".
    if (containsPhrase(f, "la prima") || containsPhrase(f, "il primo"))
        firstMark = containsPhrase(f, "per prima cosa") ||
                    containsPhrase(f, "anzitutto");
    bool thenMark = anyPhrase(
        f, {"poi", "dopo di che", "successivamente", "then",
            "after that", "afterwards", "next"}, m);
    // Bare "dopo" is a delay ("dopo 2 secondi") as often as a
    // sequence step; only "dopo di che / dopo aver" orders steps.
    if (containsPhrase(f, "dopo aver") || containsPhrase(f, "dopo avere"))
        thenMark = true;
    bool finalMark = anyPhrase(
        f, {"infine", "alla fine", "per ultimo", "finally",
            "lastly", "in the end"}, m);
    r.ordered = (firstMark && (thenMark || finalMark)) ||
                (thenMark && finalMark) ||
                (thenMark && f.find(',') != std::string::npos);
    r.incomplete = firstMark && !thenMark && !finalMark &&
                   !containsPhrase(f, "la prima");

    r.simultaneous = anyPhrase(
        f, {"contemporaneamente", "simultaneamente", "allo stesso tempo",
            "nello stesso momento", "simultaneously", "at the same time",
            "together with", "insieme a", "insieme"}, m);
    // "insieme" alone can mean collective grouping; with an
    // ordering marker it is the simultaneous reading that matters.
    r.oneAtATime = anyPhrase(
        f, {"uno alla volta", "una alla volta", "uno per volta",
            "in sequenza", "one at a time", "one by one",
            "sequentially", "in sequence"}, m);
    r.reverseOrder = anyPhrase(
        f, {"ordine inverso", "in ordine inverso", "al contrario",
            "reverse order", "in reverse", "backwards",
            "dall'ultimo al primo", "dall ultimo al primo",
            "from last to first"}, m);

    // Wait between steps: "aspetta 2 secondi", "pausa di un
    // minuto", "wait 3 seconds between".
    {
        auto w = splitWords(f);
        for (std::size_t i = 0; i < w.size(); ++i) {
            std::string t = stripPunct(w[i]);
            if (t != "aspetta" && t != "aspettare" && t != "pausa" &&
                t != "wait" && t != "attesa")
                continue;
            for (std::size_t j = i + 1; j < w.size() && j <= i + 4; ++j) {
                std::string n = stripPunct(w[j]);
                auto v = parseDecimal(n);
                std::optional<double> amount;
                if (v) amount = *v;
                else if (auto wn = parseWordNumber(n); wn && *wn > 0)
                    amount = static_cast<double>(*wn);
                if (!amount) continue;
                double mult = 1.0;
                if (j + 1 < w.size()) {
                    std::string u = stripPunct(w[j + 1]);
                    if (u == "minuti" || u == "minuto" || u == "minutes" ||
                        u == "minute" || u == "min")
                        mult = 60.0;
                    else if (u == "ms" || u == "millisecondi")
                        mult = 0.001;
                }
                r.waitSeconds = *amount * mult;
                m.push_back(t);
                break;
            }
            if (r.waitSeconds) break;
        }
    }

    // Step extraction: split on commas/semicolons, keep segments
    // that carry content once their marker is stripped. Only an
    // ordered/simultaneous reading yields a plan; a bare list is
    // coordination (converse12), not sequencing.
    if (r.ordered || r.simultaneous || r.oneAtATime) {
        std::vector<std::string> segs;
        std::string cur;
        for (char c : f) {
            if (c == ',' || c == ';') { segs.push_back(cur); cur.clear(); }
            else cur += c;
        }
        segs.push_back(cur);
        // A single segment with "poi/then" inside still splits.
        if (segs.size() == 1) {
            for (const char* sep : {" poi ", " then ", " infine ",
                                    " finally "}) {
                std::string s = segs[0];
                std::size_t pos = s.find(sep);
                if (pos != std::string::npos) {
                    segs = {s.substr(0, pos),
                            std::string(sep) + s.substr(pos + std::string(sep).size())};
                    break;
                }
            }
        }
        for (auto& seg : segs) {
            std::string step = stripMarker(seg);
            // Drop pure manner segments ("uno alla volta").
            if (step.empty() || step == "uno alla volta" ||
                step == "una alla volta" || step == "one at a time" ||
                step == "contemporaneamente" || step == "insieme")
                continue;
            SeqStep st;
            st.text = step;
            st.order = static_cast<int>(r.steps.size());
            st.simultaneousWithPrev = r.simultaneous && st.order > 0;
            r.steps.push_back(st);
        }
        if (r.ordered && r.steps.size() < 2) r.incomplete = true;
    }

    r.conflicting = r.simultaneous && r.oneAtATime;
    r.needsClarification = r.conflicting || r.incomplete;

    if (r.oneAtATime) r.kind = SeqKind::OneAtATime;
    else if (r.simultaneous && !r.ordered) r.kind = SeqKind::Simultaneous;
    else if (r.reverseOrder && !r.ordered) r.kind = SeqKind::Reverse;
    else if (r.ordered) r.kind = SeqKind::Ordered;
    else if (r.reverseOrder) r.kind = SeqKind::Reverse;
    return r;
}

}  // namespace lumen::converse13

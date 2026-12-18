// converse13: fade/timing semantics. Duration ("in 3 secondi"),
// delay ("dopo 3 secondi") and hold ("per 3 secondi") are three
// different numbers that share a unit; conflating them changes
// the cue. Strobe rate carries a photosensitivity flag.
#include "lumen/converse13/converse13.hpp"

#include <cctype>

namespace lumen::converse13 {
namespace {

std::string stripPunct(std::string t) {
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.back())) &&
           t.back() != '\'')
        t.pop_back();
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.front())))
        t.erase(t.begin());
    return t;
}
bool anyPhrase(const std::string& f,
               std::initializer_list<const char*> ps,
               std::vector<std::string>& markers) {
    bool hit = false;
    for (const char* p : ps)
        if (containsPhrase(f, p)) { markers.emplace_back(p); hit = true; }
    return hit;
}
// Seconds multiplier for a unit token, -1 if not a time unit.
double unitMult(const std::string& u) {
    if (u == "ms" || u == "millisecondi" || u == "millisecondo" ||
        u == "milliseconds" || u == "millisecond")
        return 0.001;
    if (u == "secondi" || u == "secondo" || u == "seconds" ||
        u == "second" || u == "sec" || u == "s")
        return 1.0;
    if (u == "minuti" || u == "minuto" || u == "minutes" ||
        u == "minute" || u == "min")
        return 60.0;
    if (u == "ore" || u == "ora" || u == "hours" || u == "hour" ||
        u == "h")
        return 3600.0;
    return -1.0;
}
// A duration stated at token i: "3", "tre", "500ms", "3s",
// optionally followed by a unit word. Returns seconds.
std::optional<double> durationAt(const std::vector<std::string>& w,
                                 std::size_t i) {
    if (i >= w.size()) return std::nullopt;
    std::string t = stripPunct(w[i]);
    // Attached unit: 500ms, 3s, 2min.
    for (const char* suf : {"ms", "min", "s", "h"}) {
        std::string s = suf;
        if (t.size() > s.size() &&
            t.rfind(s) == t.size() - s.size()) {
            if (auto v = parseDecimal(t.substr(0, t.size() - s.size())))
                return *v * unitMult(s);
        }
    }
    std::optional<double> amount;
    if (auto v = parseDecimal(t)) amount = *v;
    else if (auto wn = parseWordNumber(t); wn && *wn > 0 &&
                                           t != "un" && t != "una")
        amount = static_cast<double>(*wn);
    else if (t == "un" || t == "una" || t == "uno" || t == "a" ||
             t == "an" || t == "one")
        amount = 1.0;
    else if (t == "mezzo" || t == "mezza" || t == "half")
        amount = 0.5;
    if (!amount) return std::nullopt;
    if (i + 1 < w.size()) {
        double mult = unitMult(stripPunct(w[i + 1]));
        if (mult > 0) return *amount * mult;
    }
    return std::nullopt;  // bare number: no unit, not a duration
}

}  // namespace

TimingReport analyzeTiming(const std::string& text, double stakes) {
    TimingReport r;
    std::string f = foldText(text);
    auto raw = splitWords(f);
    std::vector<std::string> w;
    for (auto& t : raw) w.push_back(stripPunct(t));
    auto& m = r.markers;

    bool fadeIn = anyPhrase(
        f, {"dissolvenza in entrata", "fade in", "fade-in",
            "in dissolvenza", "salita in dissolvenza"}, m);
    bool fadeOut = anyPhrase(
        f, {"dissolvenza in uscita", "fade out", "fade-out",
            "uscita in dissolvenza"}, m);
    bool cross = anyPhrase(
        f, {"dissolvenza incrociata", "crossfade", "cross fade",
            "incrociata"}, m);
    bool dip = anyPhrase(
        f, {"dip to black", "a nero e risali", "nero e risali",
            "scendi a nero", "dip", "blackout momentaneo"}, m);
    bool strobe = anyPhrase(
        f, {"strobo", "strobe", "stroboscopico", "lampeggia",
            "lampeggio", "flashing"}, m);
    r.snap = anyPhrase(
        f, {"istantaneo", "istantaneamente", "snap", "di colpo",
            "a scatto", "immediato", "instant", "zero secondi",
            "senza dissolvenza", "no fade"}, m);
    bool genericFade = containsPhrase(f, "dissolvenza") ||
                       containsPhrase(f, "fade") ||
                       containsPhrase(f, "sfumatura");

    // Manner adverbs suggest a duration; they do not state one.
    struct Manner { const char* phrase; double suggested; };
    for (auto mn : {Manner{"lentamente", 5.0}, Manner{"lento", 5.0},
                    Manner{"slowly", 5.0}, Manner{"dolcemente", 3.0},
                    Manner{"morbidamente", 3.0}, Manner{"gently", 3.0},
                    Manner{"gradualmente", 4.0},
                    Manner{"gradually", 4.0},
                    Manner{"rapidamente", 0.5}, Manner{"velocemente", 0.5},
                    Manner{"quickly", 0.5}, Manner{"fast", 0.5}}) {
        if (containsPhrase(f, mn.phrase)) {
            r.vagueDuration = true;
            if (!r.suggestedDurationSec)
                r.suggestedDurationSec = mn.suggested;
            m.push_back(mn.phrase);
        }
    }

    // Role-tagged durations. The preposition before the number
    // decides the role; a fade noun before it means duration.
    for (std::size_t i = 0; i < w.size(); ++i) {
        const std::string& t = w[i];
        auto after = [&](std::size_t j) {
            return durationAt(w, j);
        };
        if (t == "in" || t == "over" || t == "entro") {
            // "in 3 secondi" duration; "in dissolvenza" is not.
            if (auto d = after(i + 1); d && !r.durationSec) {
                r.durationSec = *d; m.push_back(t + " (durata)");
            }
        } else if (t == "dopo" || t == "after" || t == "tra" ||
                   t == "fra") {
            if (auto d = after(i + 1); d && !r.delaySec) {
                r.delaySec = *d; m.push_back(t + " (ritardo)");
            }
        } else if (t == "per" || t == "for") {
            if (auto d = after(i + 1); d && !r.holdSec) {
                r.holdSec = *d; m.push_back(t + " (hold)");
            }
        } else if (t == "ritardo" || t == "delay" || t == "attesa") {
            std::size_t j = i + 1;
            if (j < w.size() && (w[j] == "di" || w[j] == "of")) ++j;
            if (auto d = after(j); d && !r.delaySec) {
                r.delaySec = *d; m.push_back(t);
            }
        } else if (t == "hold" || t == "mantieni" ||
                   t == "mantenere") {
            std::size_t j = i + 1;
            if (j < w.size() && (w[j] == "per" || w[j] == "for" ||
                                 w[j] == "di"))
                ++j;
            if (auto d = after(j); d && !r.holdSec) {
                r.holdSec = *d; m.push_back(t);
            }
        } else if (t == "dissolvenza" || t == "fade" ||
                   t == "sfumatura" || t == "durata" ||
                   t == "duration") {
            std::size_t j = i + 1;
            // Skip direction words: "dissolvenza in uscita di 2
            // minuti", "dissolvenza incrociata in 4 secondi".
            if (j + 1 < w.size() && w[j] == "in" &&
                (w[j + 1] == "entrata" || w[j + 1] == "uscita"))
                j += 2;
            else if (j < w.size() && w[j] == "incrociata")
                ++j;
            if (j < w.size() && (w[j] == "di" || w[j] == "da" ||
                                 w[j] == "of" || w[j] == "in"))
                ++j;
            if (auto d = after(j); d && !r.durationSec) {
                r.durationSec = *d; m.push_back(t);
            }
        } else if (t == "arco") {  // nell'arco di 2 minuti
            std::size_t j = i + 1;
            if (j < w.size() && w[j] == "di") ++j;
            if (auto d = after(j); d && !r.durationSec)
                r.durationSec = *d;
        }
    }

    // Rates: "10 hz", "10hz", "5 volte al secondo", "120 bpm".
    for (std::size_t i = 0; i < w.size(); ++i) {
        std::string t = w[i];
        auto attached = [&](const std::string& suf)
            -> std::optional<double> {
            if (t.size() > suf.size() &&
                t.rfind(suf) == t.size() - suf.size())
                return parseDecimal(t.substr(0, t.size() - suf.size()));
            return std::nullopt;
        };
        if (auto v = attached("hz"); v && !r.rateHz) {
            r.rateHz = *v; m.push_back("hz");
        } else if (auto v = attached("bpm"); v && !r.bpm) {
            r.bpm = *v; m.push_back("bpm");
        } else if ((t == "hz" || t == "hertz") && i > 0 && !r.rateHz) {
            if (auto v = parseDecimal(w[i - 1])) r.rateHz = *v;
            else if (auto wn = parseWordNumber(w[i - 1]))
                r.rateHz = static_cast<double>(*wn);
            if (r.rateHz) m.push_back("hz");
        } else if (t == "bpm" && i > 0 && !r.bpm) {
            if (auto v = parseDecimal(w[i - 1])) r.bpm = *v;
            else if (auto wn = parseWordNumber(w[i - 1]))
                r.bpm = static_cast<double>(*wn);
            if (r.bpm) m.push_back("bpm");
        } else if (t == "volte" && i > 0 && i + 2 < w.size() &&
                   (w[i + 1] == "al" || w[i + 1] == "per") &&
                   w[i + 2] == "secondo" && !r.rateHz) {
            if (auto v = parseDecimal(w[i - 1])) r.rateHz = *v;
            else if (auto wn = parseWordNumber(w[i - 1]))
                r.rateHz = static_cast<double>(*wn);
            if (r.rateHz) m.push_back("volte al secondo");
        } else if (t == "times" && i > 0 && i + 2 < w.size() &&
                   w[i + 1] == "per" && w[i + 2] == "second" &&
                   !r.rateHz) {
            if (auto v = parseDecimal(w[i - 1])) r.rateHz = *v;
            if (r.rateHz) m.push_back("times per second");
        }
    }
    if (r.rateHz && *r.rateHz > 0) r.periodSec = 1.0 / *r.rateHz;
    else if (r.bpm && *r.bpm > 0) r.periodSec = 60.0 / *r.bpm;
    // A stated rate in a strobe context, or any flash rate above
    // 3/s, is a photosensitivity risk that must be confirmed.
    if (r.rateHz && *r.rateHz > 3.0) r.flashRisk = true;

    if (r.snap) {
        if (r.durationSec && *r.durationSec > 0) r.conflicting = true;
        else r.durationSec = 0.0;
    }
    // Fade in + fade out in one breath is a crossfade/dip or a
    // sequence; without either marker it conflicts.
    bool sequenced = containsPhrase(f, "poi") ||
                     containsPhrase(f, "then");
    if (fadeIn && fadeOut && !cross && !dip && !sequenced)
        r.conflicting = true;
    if (r.vagueDuration && r.durationSec)
        r.vagueDuration = false;  // stated number wins over manner

    r.needsClarification =
        r.conflicting || r.flashRisk ||
        (r.vagueDuration && clamp01(stakes) >= 0.7);

    if (strobe || (r.rateHz && !genericFade && !fadeIn && !fadeOut))
        r.kind = FadeKind::Strobe;
    else if (cross) r.kind = FadeKind::Crossfade;
    else if (dip) r.kind = FadeKind::DipToBlack;
    else if (fadeIn) r.kind = FadeKind::FadeIn;
    else if (fadeOut) r.kind = FadeKind::FadeOut;
    else if (r.snap) r.kind = FadeKind::Snap;
    // A bare "dissolvenza di 3 secondi" states a duration with
    // no direction: kind stays None rather than inventing one.
    (void)genericFade;
    return r;
}

}  // namespace lumen::converse13

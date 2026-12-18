// converse13: approximation intervals (circa / quasi / almeno /
// al massimo / piu' di / esattamente / collectives). "Circa 50"
// stored as an exact 50 corrupts every later comparison; here
// it is an interval with stated tolerance and strictness.
#include "lumen/converse13/converse13.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>

namespace lumen::converse13 {
namespace {

std::string stripPunct(std::string t) {
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.back())) &&
           t.back() != '\'' && t.back() != '%')
        t.pop_back();
    while (!t.empty() && std::ispunct(static_cast<unsigned char>(t.front())))
        t.erase(t.begin());
    return t;
}

// First stated number at/after token i (skipping articles and
// "il 50%"), within a small window.
std::optional<double> numberNear(const std::vector<std::string>& w,
                                 std::size_t i, std::size_t window = 4) {
    for (std::size_t j = i; j < w.size() && j < i + window; ++j) {
        std::string t = stripPunct(w[j]);
        if (t == "il" || t == "la" || t == "lo" || t == "a" ||
            t == "di" || t == "the" || t == "of")
            continue;
        if (auto v = parseDecimal(t)) return *v;
        if (auto wn = parseWordNumber(t); wn && t != "un" && t != "una" &&
                                          t != "uno" && t != "a" &&
                                          t != "an")
            return static_cast<double>(*wn);
        // A non-number content word ends the search: the marker
        // was not quantifying a stated value.
        if (!t.empty()) return std::nullopt;
    }
    return std::nullopt;
}

}  // namespace

ApproxReport analyzeApproximation(const std::string& text) {
    ApproxReport r;
    std::string f = foldText(text);
    auto raw = splitWords(f);
    std::vector<std::string> w;
    for (auto& t : raw) w.push_back(stripPunct(t));
    auto& m = r.markers;

    struct Hit {
        ApproxKind kind;
        std::optional<double> value;
        std::string marker;
    };
    std::vector<Hit> hits;

    // Collectives first: "una cinquantina" is ~50, wide tolerance,
    // and must not also read as an exact stated number.
    static const std::map<std::string, double> kCollective = {
        {"decina",10},{"ventina",20},{"trentina",30},{"quarantina",40},
        {"cinquantina",50},{"sessantina",60},{"settantina",70},
        {"ottantina",80},{"novantina",90},{"centinaio",100}};
    for (auto& t : w) {
        auto it = kCollective.find(t);
        if (it != kCollective.end())
            hits.push_back({ApproxKind::Collective, it->second, t});
    }

    auto scan = [&](std::initializer_list<const char*> phrases,
                    ApproxKind kind, bool numberAfter = true) {
        for (const char* p : phrases) {
            std::string phrase = p;
            // Locate the phrase in token space.
            auto pw = splitWords(phrase);
            if (pw.empty() || pw.size() > w.size()) continue;
            for (std::size_t i = 0; i + pw.size() <= w.size(); ++i) {
                bool match = true;
                for (std::size_t k = 0; k < pw.size(); ++k)
                    if (w[i + k] != pw[k]) { match = false; break; }
                if (!match) continue;
                std::optional<double> v;
                if (numberAfter) v = numberNear(w, i + pw.size());
                else if (i > 0) {  // "50 circa": number before
                    if (auto d = parseDecimal(w[i - 1])) v = *d;
                    else if (auto wn = parseWordNumber(w[i - 1]))
                        v = static_cast<double>(*wn);
                }
                hits.push_back({kind, v, phrase});
                break;  // one hit per phrase spelling
            }
        }
    };

    // Longest/most specific first; consumed readings below prefer
    // bounds over the generic comparative inside them
    // ("poco piu' di" before "piu' di", "al massimo" before...).
    scan({"esattamente", "exactly", "precisamente",
          "al centesimo"}, ApproxKind::Exact);
    scan({"poco piu' di", "poco piu di", "un po' piu' di",
          "slightly more than", "just over"}, ApproxKind::SlightlyMore);
    scan({"poco meno di", "poco meno", "slightly less than",
          "just under"}, ApproxKind::SlightlyLess);
    scan({"almeno", "come minimo", "at least",
          "no less than"}, ApproxKind::AtLeast);
    scan({"al massimo", "come massimo", "at most",
          "no more than"}, ApproxKind::AtMost);
    // No bare "over": "fade over 3 seconds" is a duration.
    scan({"piu' di", "piu di", "oltre", "more than"},
         ApproxKind::MoreThan);
    scan({"meno di", "less than", "under"}, ApproxKind::LessThan);
    scan({"quasi", "almost", "nearly"}, ApproxKind::Almost);
    scan({"circa", "intorno a", "pressappoco", "about", "around",
          "roughly", "approssimativamente", "grossomodo"},
         ApproxKind::About);
    scan({"circa", "about", "around"}, ApproxKind::About,
         /*numberAfter=*/false);

    if (hits.empty()) return r;

    // Drop a generic MoreThan/LessThan hit whose value is the
    // same as a Slightly* hit ("poco piu' di 50" is one reading).
    std::vector<Hit> kept;
    for (auto& h : hits) {
        bool dup = false;
        if (h.kind == ApproxKind::MoreThan ||
            h.kind == ApproxKind::LessThan) {
            for (auto& o : hits)
                if ((o.kind == ApproxKind::SlightlyMore ||
                     o.kind == ApproxKind::SlightlyLess) &&
                    o.value && h.value && *o.value == *h.value)
                    dup = true;
        }
        // "50 circa" and "circa" (no number after) double-count.
        if (h.kind == ApproxKind::About && !h.value) {
            for (auto& o : hits)
                if (o.kind == ApproxKind::About && o.value) dup = true;
        }
        if (!dup) kept.push_back(h);
    }
    hits = kept;
    for (auto& h : hits) m.push_back(h.marker);

    // Combine: lower bounds raise lo, upper bounds lower hi;
    // about/almost/collective centre the interval. An exact
    // reading pins both ends.
    bool anyValue = false;
    for (auto& h : hits) {
        if (!h.value) { r.vague = true; continue; }
        anyValue = true;
        double v = *h.value;
        if (!r.value) r.value = v;
        auto raiseLo = [&](double lo, bool strict) {
            if (!r.lo || lo > *r.lo) { r.lo = lo; r.strictLo = strict; }
            else if (lo == *r.lo && strict) r.strictLo = true;
        };
        auto lowerHi = [&](double hi, bool strict) {
            if (!r.hi || hi < *r.hi) { r.hi = hi; r.strictHi = strict; }
            else if (hi == *r.hi && strict) r.strictHi = true;
        };
        switch (h.kind) {
            case ApproxKind::Exact:
                r.exact = true; raiseLo(v, false); lowerHi(v, false);
                break;
            case ApproxKind::About: {
                r.toleranceFraction = std::max(r.toleranceFraction, 0.10);
                double d = std::max(1.0, std::fabs(v) * 0.10);
                raiseLo(v - d, false); lowerHi(v + d, false);
                break;
            }
            case ApproxKind::Collective: {
                r.vague = true;
                r.toleranceFraction = std::max(r.toleranceFraction, 0.20);
                double d = std::max(2.0, std::fabs(v) * 0.20);
                raiseLo(v - d, false); lowerHi(v + d, false);
                break;
            }
            case ApproxKind::Almost: {
                r.toleranceFraction = std::max(r.toleranceFraction, 0.10);
                double d = std::max(1.0, std::fabs(v) * 0.10);
                raiseLo(v - d, false); lowerHi(v, true);
                break;
            }
            case ApproxKind::AtLeast: raiseLo(v, false); break;
            case ApproxKind::AtMost: lowerHi(v, false); break;
            case ApproxKind::MoreThan: raiseLo(v, true); break;
            case ApproxKind::LessThan: lowerHi(v, true); break;
            case ApproxKind::SlightlyMore: {
                r.toleranceFraction = std::max(r.toleranceFraction, 0.10);
                double d = std::max(1.0, std::fabs(v) * 0.10);
                raiseLo(v, true); lowerHi(v + d, false);
                break;
            }
            case ApproxKind::SlightlyLess: {
                r.toleranceFraction = std::max(r.toleranceFraction, 0.10);
                double d = std::max(1.0, std::fabs(v) * 0.10);
                raiseLo(v - d, false); lowerHi(v, true);
                break;
            }
            default: break;
        }
    }

    // Dominant kind: exact > bounds > slight > almost > about.
    auto has = [&](ApproxKind k) {
        for (auto& h : hits) if (h.kind == k) return true;
        return false;
    };
    if (has(ApproxKind::Exact)) r.kind = ApproxKind::Exact;
    else if (has(ApproxKind::AtLeast) && has(ApproxKind::AtMost))
        r.kind = ApproxKind::AtLeast;  // bounded both sides; see lo/hi
    else if (has(ApproxKind::AtLeast)) r.kind = ApproxKind::AtLeast;
    else if (has(ApproxKind::AtMost)) r.kind = ApproxKind::AtMost;
    else if (has(ApproxKind::SlightlyMore)) r.kind = ApproxKind::SlightlyMore;
    else if (has(ApproxKind::SlightlyLess)) r.kind = ApproxKind::SlightlyLess;
    else if (has(ApproxKind::MoreThan)) r.kind = ApproxKind::MoreThan;
    else if (has(ApproxKind::LessThan)) r.kind = ApproxKind::LessThan;
    else if (has(ApproxKind::Almost)) r.kind = ApproxKind::Almost;
    else if (has(ApproxKind::Collective)) r.kind = ApproxKind::Collective;
    else if (has(ApproxKind::About)) r.kind = ApproxKind::About;

    if (r.lo && r.hi) {
        if (*r.lo > *r.hi) r.emptyInterval = true;
        if (*r.lo == *r.hi && (r.strictLo || r.strictHi))
            r.emptyInterval = true;
    }
    if (!anyValue) r.vague = true;
    r.needsClarification = r.emptyInterval || !anyValue;
    return r;
}

}  // namespace lumen::converse13

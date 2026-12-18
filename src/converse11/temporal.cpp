// converse11: relative time -- points, durations, deadlines,
// recurrence, sequence -- resolved against a caller anchor.
// Vague markers are flagged, never silently turned into a time.
#include "lumen/converse11/converse11.hpp"

#include <algorithm>
#include <cctype>

namespace lumen::converse11 {
namespace {

std::string stripPunct(std::string w) {
    while (!w.empty() && std::ispunct(static_cast<unsigned char>(w.back())) &&
           w.back() != ':')
        w.pop_back();
    while (!w.empty() && std::ispunct(static_cast<unsigned char>(w.front())))
        w.erase(w.begin());
    return w;
}

// Seconds per unit word (IT/EN, singular/plural/abbrev), -1 unknown.
long long unitSeconds(const std::string& w) {
    if (w == "secondo" || w == "secondi" || w == "second" ||
        w == "seconds" || w == "sec" || w == "s") return 1;
    if (w == "minuto" || w == "minuti" || w == "minute" ||
        w == "minutes" || w == "min") return 60;
    if (w == "ora" || w == "ore" || w == "hour" || w == "hours" ||
        w == "h") return 3600;
    if (w == "giorno" || w == "giorni" || w == "day" || w == "days")
        return 86400;
    if (w == "settimana" || w == "settimane" || w == "week" ||
        w == "weeks") return 604800;
    return -1;
}

bool isNumberToken(const std::string& w, long long& out) {
    auto n = parseWordNumber(w);
    if (!n) return false;
    // "un/una/a/an" count as 1 only directly before a time unit;
    // callers check the unit, so accepting them here is safe.
    out = *n;
    return true;
}

}  // namespace

TemporalReport analyzeTemporal(const std::string& text,
                               long long anchorEpoch) {
    TemporalReport r;
    std::string f = foldText(trim(text));
    if (f.empty()) return r;
    auto rawWords = splitWords(f);
    std::vector<std::string> w;
    for (auto& x : rawWords) w.push_back(stripPunct(x));
    auto has = [&](const char* p) { return containsPhrase(f, p); };

    auto addPoint = [&](const std::string& t, long long off, bool vague) {
        TemporalExpr e;
        e.kind = TemporalKind::Point;
        e.text = t;
        e.offsetSeconds = off;
        e.direction = off < 0 ? -1 : (off > 0 ? 1 : 0);
        e.vague = vague;
        r.items.push_back(e);
    };

    // Fixed day-relative points (longest first via consumed check on
    // dopodomani before domani is unnecessary: phrase boundaries
    // already keep "domani" out of "dopodomani").
    if (has("dopodomani") || has("day after tomorrow"))
        addPoint("dopodomani", 2 * 86400, false);
    else if (has("domani") || has("tomorrow"))
        addPoint("domani", 86400, false);
    if (has("ieri") || has("yesterday")) addPoint("ieri", -86400, false);
    if (has("adesso") || has("now") || has("subito") ||
        has("immediately"))
        addPoint("adesso", 0, false);
    if (has("stanotte") || has("tonight")) {
        TemporalExpr e; e.kind = TemporalKind::Point; e.text = "stanotte";
        e.direction = 1; e.vague = true; r.items.push_back(e);
    }
    if (has("presto") || has("soon") || has("tra poco") ||
        has("piu tardi") || has("later") || has("prossimamente")) {
        TemporalExpr e; e.kind = TemporalKind::Point; e.text = "presto";
        e.direction = 1; e.vague = true; r.items.push_back(e);
    }

    // "tra/fra/in X unit", "X unit fa/ago", "per/for X unit",
    // "entro/within X unit", "ogni/every X unit".
    for (std::size_t i = 0; i < w.size(); ++i) {
        long long n = 0;
        if (!isNumberToken(w[i], n) || i + 1 >= w.size()) continue;
        long long unit = unitSeconds(w[i + 1]);
        if (unit < 0) continue;
        // "mezza ora" / "half an hour": parseWordNumber gives 0.
        long long total = (n == 0) ? unit / 2 : n * unit;
        std::string prev = i > 0 ? w[i - 1] : "";
        std::string prev2 = i > 1 ? w[i - 2] : "";
        std::string next = i + 2 < w.size() ? w[i + 2] : "";
        TemporalExpr e;
        e.text = w[i] + " " + w[i + 1];
        if (next == "fa" || next == "ago") {
            e.kind = TemporalKind::Point;
            e.offsetSeconds = -total;
            e.direction = -1;
        } else if (prev == "tra" || prev == "fra" || prev == "in" ||
                   prev == "dopo") {
            e.kind = TemporalKind::Point;
            e.offsetSeconds = total;
            e.direction = 1;
        } else if (prev == "entro" || prev == "within" ||
                   (prev == "di" && prev2 == "entro")) {
            e.kind = TemporalKind::Deadline;
            e.offsetSeconds = total;
            e.direction = 1;
        } else if (prev == "per" || prev == "for") {
            e.kind = TemporalKind::Duration;
            e.durationSeconds = total;
        } else if (prev == "ogni" || prev == "every") {
            e.kind = TemporalKind::Recurring;
            e.durationSeconds = total;
        } else {
            continue;  // bare "5 minuti" with no relation: not resolved
        }
        r.items.push_back(e);
        i += 1;  // skip unit
    }

    // Clock times: "alle 21:30", "alle 21", "at 9pm", "at 9:30 am",
    // mezzanotte / mezzogiorno / midnight / noon. UTC, next
    // occurrence strictly after the anchor.
    auto addClock = [&](const std::string& t, long long secsOfDay) {
        long long dayStart = anchorEpoch - ((anchorEpoch % 86400 + 86400) % 86400);
        long long target = dayStart + secsOfDay;
        if (target <= anchorEpoch) target += 86400;
        TemporalExpr e;
        e.kind = TemporalKind::Point;
        e.text = t;
        e.offsetSeconds = target - anchorEpoch;
        e.direction = 1;
        r.items.push_back(e);
    };
    if (has("mezzanotte") || has("midnight")) addClock("mezzanotte", 0);
    if (has("mezzogiorno") || has("noon")) addClock("mezzogiorno", 43200);
    for (std::size_t i = 0; i < w.size(); ++i) {
        if (w[i] != "alle" && w[i] != "at" && w[i] != "ore") continue;
        if (i + 1 >= w.size()) continue;
        std::string tok = w[i + 1];
        bool pm = false, am = false;
        auto stripSuffix = [&](const char* suf, bool& flag) {
            std::string s = suf;
            if (tok.size() > s.size() &&
                tok.compare(tok.size() - s.size(), s.size(), s) == 0) {
                flag = true;
                tok = tok.substr(0, tok.size() - s.size());
            }
        };
        stripSuffix("pm", pm);
        stripSuffix("am", am);
        std::string next = i + 2 < w.size() ? w[i + 2] : "";
        if (next == "pm") pm = true;
        if (next == "am") am = true;
        long long hh = -1, mm = 0;
        std::size_t colon = tok.find(':');
        if (colon != std::string::npos) {
            auto h = parseWordNumber(tok.substr(0, colon));
            auto m = parseWordNumber(tok.substr(colon + 1));
            if (!h || !m) continue;
            hh = *h; mm = *m;
        } else {
            auto h = parseWordNumber(tok);
            if (!h) continue;
            hh = *h;
        }
        if (hh < 0 || hh > 23 || mm < 0 || mm > 59) continue;
        if (pm && hh < 12) hh += 12;
        if (am && hh == 12) hh = 0;
        addClock(w[i] + " " + w[i + 1], hh * 3600 + mm * 60);
    }

    // Sequence markers without a resolvable offset.
    bool seqBefore = has("prima di") || has("prima della") ||
                     has("prima del") || has("prima dei") ||
                     has("prima delle") || has("prima che") ||
                     has("before");
    bool seqAfter = has("dopo di") || has("dopo la") || has("dopo il") ||
                    has("dopo lo") || has("dopo le") || has("dopo gli") ||
                    has("dopo che") || has("after") || has("poi") ||
                    has("then");
    if (seqBefore || seqAfter) {
        // Only when no numeric point already captures the relation.
        bool numeric = false;
        for (auto& e : r.items) if (e.offsetSeconds) numeric = true;
        if (!numeric) {
            TemporalExpr e;
            e.kind = TemporalKind::Sequence;
            e.text = seqBefore ? "prima" : "dopo";
            e.direction = seqBefore ? -1 : 1;
            e.vague = true;
            r.items.push_back(e);
        }
    }

    int resolvablePoints = 0;
    for (auto& e : r.items) {
        if (e.direction < 0) r.hasPast = true;
        if (e.direction > 0) r.hasFuture = true;
        if (e.vague) r.ambiguous = true;
        if ((e.kind == TemporalKind::Point ||
             e.kind == TemporalKind::Deadline) && e.offsetSeconds) {
            ++resolvablePoints;
            if (!r.resolvedEpoch)
                r.resolvedEpoch = anchorEpoch + *e.offsetSeconds;
        }
    }
    if (resolvablePoints > 1) {
        // Conflicting only when offsets actually differ.
        std::optional<long long> first;
        for (auto& e : r.items) {
            if (!e.offsetSeconds) continue;
            if (!first) first = e.offsetSeconds;
            else if (*first != *e.offsetSeconds) r.ambiguous = true;
        }
    }
    return r;
}

}  // namespace lumen::converse11

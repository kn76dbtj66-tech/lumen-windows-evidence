// converse6: trade-off negotiation + temporal references/reminders.
#include "lumen/converse6/converse6.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>

namespace lumen::converse6 {

namespace {
// Oriented score of an option on a criterion; missing counts 0.
double oriented(const NegOption& o, const Criterion& c, bool* missing) {
    auto it = o.scores.find(c.name);
    if (it == o.scores.end()) {
        if (missing) *missing = true;
        return 0.0;
    }
    if (missing) *missing = false;
    double v = clamp01(it->second);
    return c.higherBetter ? v : 1.0 - v;
}
std::vector<Criterion> usable(const std::vector<Criterion>& cs) {
    std::vector<Criterion> out;
    for (const auto& c : cs)
        if (c.weight > 0 && !c.name.empty()) out.push_back(c);
    return out;
}
double weightedTotal(const NegOption& o,
                     const std::vector<Criterion>& cs,
                     const std::map<std::string, double>* weights,
                     std::vector<std::string>* missing) {
    double num = 0.0, den = 0.0;
    for (const auto& c : cs) {
        double w = c.weight;
        if (weights) {
            auto it = weights->find(c.name);
            w = it == weights->end() ? 0.0 : std::max(0.0, it->second);
        }
        if (w <= 0) continue;
        bool miss = false;
        num += w * oriented(o, c, &miss);
        den += w;
        if (miss && missing) missing->push_back(c.name);
    }
    return den > 0 ? num / den : 0.0;
}
bool dominates(const NegOption& a, const NegOption& b,
               const std::vector<Criterion>& cs) {
    bool strictly = false;
    for (const auto& c : cs) {
        double x = oriented(a, c, nullptr), y = oriented(b, c, nullptr);
        if (x < y - 1e-9) return false;
        if (x > y + 1e-9) strictly = true;
    }
    return strictly;
}
}  // namespace

std::vector<std::string> paretoFrontier(
    const std::vector<NegOption>& options,
    const std::vector<Criterion>& criteria) {
    auto cs = usable(criteria);
    std::vector<std::string> out;
    for (const auto& o : options) {
        if (o.vetoed) continue;
        bool dominated = false;
        for (const auto& other : options) {
            if (other.vetoed || other.id == o.id) continue;
            if (dominates(other, o, cs)) { dominated = true; break; }
        }
        if (!dominated) out.push_back(o.id);
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<ScoredOption> evaluateOptions(
    const std::vector<NegOption>& options,
    const std::vector<Criterion>& criteria) {
    auto cs = usable(criteria);
    auto frontier = paretoFrontier(options, criteria);
    std::vector<ScoredOption> out;
    for (const auto& o : options) {
        ScoredOption s;
        s.id = o.id;
        s.vetoed = o.vetoed;
        s.pareto = std::find(frontier.begin(), frontier.end(), o.id) !=
                   frontier.end();
        if (!o.vetoed)
            s.total = weightedTotal(o, cs, nullptr, &s.missingCriteria);
        out.push_back(std::move(s));
    }
    std::vector<ScoredOption*> ranked;
    for (auto& s : out) if (!s.vetoed) ranked.push_back(&s);
    std::sort(ranked.begin(), ranked.end(),
              [](const ScoredOption* a, const ScoredOption* b) {
                  return a->total != b->total ? a->total > b->total
                                              : a->id < b->id;
              });
    for (std::size_t i = 0; i < ranked.size(); ++i)
        ranked[i]->rank = static_cast<int>(i) + 1;
    return out;
}

Compromise compromiseOption(const std::vector<NegOption>& options,
                            const std::vector<Criterion>& criteria,
                            const std::vector<Stakeholder>& stakeholders) {
    auto cs = usable(criteria);
    Compromise best;
    bool have = false;
    for (const auto& o : options) {
        if (o.vetoed) continue;
        std::map<std::string, double> per;
        double worst = 1.0, sum = 0.0;
        if (stakeholders.empty()) {
            worst = sum = weightedTotal(o, cs, nullptr, nullptr);
        } else {
            for (const auto& sh : stakeholders) {
                double v = weightedTotal(o, cs, &sh.weights, nullptr);
                per[sh.id] = v;
                worst = std::min(worst, v);
                sum += v;
            }
        }
        double mean = stakeholders.empty()
                          ? sum
                          : sum / double(stakeholders.size());
        bool better = !have || worst > best.worstStakeholder + 1e-9 ||
                      (std::fabs(worst - best.worstStakeholder) <= 1e-9 &&
                       (mean > best.meanStakeholder + 1e-9 ||
                        (std::fabs(mean - best.meanStakeholder) <= 1e-9 &&
                         o.id < best.optionId)));
        if (better) {
            have = true;
            best.optionId = o.id;
            best.worstStakeholder = worst;
            best.meanStakeholder = mean;
            best.perStakeholder = std::move(per);
        }
    }
    return best;
}

std::string explainChoice(const NegOption& winner,
                          const NegOption& runnerUp,
                          const std::vector<Criterion>& criteria,
                          bool italian) {
    std::vector<std::string> better, worse;
    for (const auto& c : usable(criteria)) {
        double d = oriented(winner, c, nullptr) -
                   oriented(runnerUp, c, nullptr);
        if (d >= 0.05) better.push_back(c.name);
        else if (d <= -0.05) worse.push_back(c.name);
    }
    auto join = [](const std::vector<std::string>& v) {
        std::string s;
        for (const auto& x : v) {
            if (!s.empty()) s += ", ";
            s += x;
        }
        return s;
    };
    std::string w = winner.label.empty() ? winner.id : winner.label;
    std::string r = runnerUp.label.empty() ? runnerUp.id : runnerUp.label;
    if (italian) {
        std::string s = "Scelgo " + w + " rispetto a " + r;
        if (!better.empty()) s += ": meglio su " + join(better);
        if (!worse.empty()) s += "; peggio su " + join(worse);
        if (better.empty() && worse.empty())
            s += ": sono quasi pari su tutti i criteri";
        return s + ".";
    }
    std::string s = "Choosing " + w + " over " + r;
    if (!better.empty()) s += ": better on " + join(better);
    if (!worse.empty()) s += "; worse on " + join(worse);
    if (better.empty() && worse.empty())
        s += ": they are nearly tied on every criterion";
    return s + ".";
}

// ------------------------------------------------------------ temporal
const char* timeRefKindName(TimeRefKind k) {
    switch (k) {
        case TimeRefKind::Unknown: return "unknown";
        case TimeRefKind::Immediate: return "immediate";
        case TimeRefKind::Relative: return "relative";
        case TimeRefKind::Clock: return "clock";
        case TimeRefKind::NextEvent: return "next-event";
    }
    return "unknown";
}

namespace {
const std::map<std::string, int>& smallNumbers() {
    static const std::map<std::string, int> m = {
        {"uno", 1}, {"una", 1}, {"due", 2}, {"tre", 3}, {"quattro", 4},
        {"cinque", 5}, {"sei", 6}, {"sette", 7}, {"otto", 8},
        {"nove", 9}, {"dieci", 10}, {"quindici", 15}, {"venti", 20},
        {"trenta", 30}, {"quarantacinque", 45}, {"sessanta", 60},
        {"one", 1}, {"two", 2}, {"three", 3}, {"four", 4}, {"five", 5},
        {"six", 6}, {"seven", 7}, {"eight", 8}, {"nine", 9},
        {"ten", 10}, {"fifteen", 15}, {"twenty", 20}, {"thirty", 30},
        {"fortyfive", 45}, {"sixty", 60}, {"a", 1}, {"an", 1},
    };
    return m;
}
bool parseUint(const std::string& w, int& v) {
    if (w.empty() || w.size() > 6) return false;
    for (char c : w)
        if (!std::isdigit((unsigned char)c)) return false;
    v = std::stoi(w);
    return true;
}
}  // namespace

TimeRef parseTimeReference(const std::string& text, int nowMinutesOfDay) {
    TimeRef r;
    nowMinutesOfDay = std::clamp(nowMinutesOfDay, 0, 1439);
    std::string f = foldText(text);
    auto words = splitWords(f);
    auto hasPhrase = [&](const std::string& ph) {
        return (" " + f + " ").find(" " + ph + " ") != std::string::npos ||
               (" " + f + " ").find(" " + ph + ".") != std::string::npos;
    };

    // Next-event references first (they contain no numbers).
    static const std::pair<const char*, const char*> kEvents[] = {
        {"prossimo ritornello", "chorus"}, {"next chorus", "chorus"},
        {"fine brano", "song-end"}, {"fine del brano", "song-end"},
        {"end of the song", "song-end"}, {"end of song", "song-end"},
        {"prossimo brano", "next-song"}, {"next song", "next-song"},
        {"inizio spettacolo", "show-start"}, {"show start", "show-start"},
        {"intervallo", "intermission"}, {"intermission", "intermission"},
    };
    for (const auto& [ph, ev] : kEvents) {
        if (hasPhrase(ph)) {
            r.kind = TimeRefKind::NextEvent;
            r.eventName = ev;
            r.confidence = 0.9;
            return r;
        }
    }
    for (const char* w : {"subito", "now", "immediatamente",
                          "immediately", "adesso"})
        if (hasPhrase(w)) {
            r.kind = TimeRefKind::Immediate;
            r.secondsFromNow = 0;
            r.confidence = 0.95;
            return r;
        }
    if (hasPhrase("mezz'ora") || hasPhrase("mezzora") ||
        hasPhrase("half an hour")) {
        r.kind = TimeRefKind::Relative;
        r.secondsFromNow = 1800;
        r.confidence = 0.9;
        return r;
    }

    // Clock: "21:30", "9pm", "9 pm", optionally after alle/at.
    for (std::size_t i = 0; i < words.size(); ++i) {
        std::string w = words[i];
        while (!w.empty() && (w.back() == '.' || w.back() == ','))
            w.pop_back();
        int hh = -1, mm = 0;
        bool pm = false, am = false, clockish = false;
        auto colon = w.find(':');
        if (colon != std::string::npos) {
            int h, m;
            if (parseUint(w.substr(0, colon), h) &&
                parseUint(w.substr(colon + 1), m) && h <= 23 && m <= 59) {
                hh = h; mm = m; clockish = true;
            }
        } else {
            std::string num = w;
            if (num.size() > 2 &&
                (num.substr(num.size() - 2) == "pm" ||
                 num.substr(num.size() - 2) == "am")) {
                pm = num.substr(num.size() - 2) == "pm";
                am = !pm;
                num = num.substr(0, num.size() - 2);
            } else if (i + 1 < words.size() &&
                       (words[i + 1] == "pm" || words[i + 1] == "am")) {
                pm = words[i + 1] == "pm";
                am = !pm;
            }
            int h;
            if ((pm || am) && parseUint(num, h) && h >= 1 && h <= 12) {
                hh = h; clockish = true;
            }
        }
        if (clockish) {
            if (pm && hh < 12) hh += 12;
            if (am && hh == 12) hh = 0;
            r.kind = TimeRefKind::Clock;
            r.clockMinutes = hh * 60 + mm;
            int diff = r.clockMinutes - nowMinutesOfDay;
            if (diff < 0) diff += 1440;  // rolls to tomorrow
            r.secondsFromNow = diff * 60;
            r.confidence = 0.95;
            return r;
        }
    }

    // Relative: [tra|fra|in|dopo|after] N unit | N unit
    static const std::map<std::string, std::int64_t> kUnits = {
        {"secondo", 1}, {"secondi", 1}, {"second", 1}, {"seconds", 1},
        {"minuto", 60}, {"minuti", 60}, {"minute", 60}, {"minutes", 60},
        {"min", 60}, {"ora", 3600}, {"ore", 3600}, {"hour", 3600},
        {"hours", 3600}, {"giorno", 86400}, {"giorni", 86400},
        {"day", 86400}, {"days", 86400},
    };
    for (std::size_t i = 0; i + 1 < words.size(); ++i) {
        auto unit = kUnits.find(words[i + 1]);
        if (unit == kUnits.end()) continue;
        int n;
        auto word = smallNumbers().find(words[i]);
        if (parseUint(words[i], n) || word != smallNumbers().end()) {
            if (!parseUint(words[i], n)) n = word->second;
            r.kind = TimeRefKind::Relative;
            r.secondsFromNow = n * unit->second;
            r.confidence = 0.9;
            return r;
        }
    }
    return r;  // Unknown, confidence 0
}

std::string formatCountdown(std::int64_t seconds) {
    if (seconds < 0) seconds = 0;
    std::int64_t h = seconds / 3600, m = (seconds % 3600) / 60,
                 s = seconds % 60;
    char buf[64];
    if (h > 0 && m > 0)
        std::snprintf(buf, sizeof buf, "%lld h %02lld min",
                      (long long)h, (long long)m);
    else if (h > 0)
        std::snprintf(buf, sizeof buf, "%lld h", (long long)h);
    else if (m > 0 && s > 0)
        std::snprintf(buf, sizeof buf, "%lld min %02lld s",
                      (long long)m, (long long)s);
    else if (m > 0)
        std::snprintf(buf, sizeof buf, "%lld min", (long long)m);
    else
        std::snprintf(buf, sizeof buf, "%lld s", (long long)s);
    return buf;
}

bool ReminderQueue::schedule(Reminder r) {
    if (r.id.empty()) return false;
    for (const auto& i : items_) if (i.id == r.id) return false;
    items_.push_back(std::move(r));
    return true;
}
bool ReminderQueue::cancel(const std::string& id) {
    auto it = std::remove_if(items_.begin(), items_.end(),
                             [&](const Reminder& r) { return r.id == id; });
    bool found = it != items_.end();
    items_.erase(it, items_.end());
    return found;
}
bool ReminderQueue::snooze(const std::string& id, std::int64_t deltaSec) {
    for (auto& r : items_)
        if (r.id == id) { r.atSec += deltaSec; return true; }
    return false;
}
std::vector<Reminder> ReminderQueue::due(std::int64_t now) {
    std::vector<Reminder> out, keep;
    for (const auto& r : items_)
        (r.atSec <= now ? out : keep).push_back(r);
    items_ = std::move(keep);
    std::sort(out.begin(), out.end(),
              [](const Reminder& a, const Reminder& b) {
                  return a.atSec != b.atSec ? a.atSec < b.atSec
                                            : a.id < b.id;
              });
    return out;
}
std::optional<Reminder> ReminderQueue::next() const {
    if (items_.empty()) return std::nullopt;
    return *std::min_element(
        items_.begin(), items_.end(),
        [](const Reminder& a, const Reminder& b) {
            return a.atSec != b.atSec ? a.atSec < b.atSec : a.id < b.id;
        });
}

}  // namespace lumen::converse6

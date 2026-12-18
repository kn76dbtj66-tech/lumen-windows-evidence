#include "lumen/media6/automation.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::media6 {
namespace {
bool dayOk(const DaypartRule& r, std::int64_t epochDay) {
    if (r.validFromDay && epochDay < *r.validFromDay) return false;
    if (r.validToDay && epochDay > *r.validToDay) return false;
    return true;
}
int wrapMinute(int m) { return ((m % 1440) + 1440) % 1440; }
} // namespace

int DaypartRule::durationMinutes() const {
    if (fullDay()) return 1440;
    return wrapMinute(endMinute - startMinute);
}
std::vector<std::string> DaypartRule::validate() const {
    std::vector<std::string> e;
    if (id.empty()) e.push_back("rule id empty");
    if (contentRef.empty()) e.push_back("contentRef empty");
    if (weekdayMask == 0 || (weekdayMask & ~0x7F)) e.push_back("weekdayMask invalid");
    if (startMinute < 0 || startMinute > 1439 || endMinute < 0 || endMinute > 1439)
        e.push_back("minutes out of range 0..1439");
    if (validFromDay && validToDay && *validToDay < *validFromDay)
        e.push_back("validity range inverted");
    if (id.find('|') != std::string::npos || name.find('|') != std::string::npos ||
        contentRef.find('|') != std::string::npos)
        e.push_back("'|' not allowed in id/name/contentRef");
    return e;
}
int DaypartRule::minutesSinceStart(int weekdayMon0, int minuteOfDay) const {
    if (!enabled || weekdayMon0 < 0 || weekdayMon0 > 6) return -1;
    int m = wrapMinute(minuteOfDay);
    if (fullDay())
        return (weekdayMask & (1 << weekdayMon0)) ? wrapMinute(m - startMinute) : -1;
    if (!overnight()) {
        if (!(weekdayMask & (1 << weekdayMon0))) return -1;
        return (m >= startMinute && m < endMinute) ? m - startMinute : -1;
    }
    // Overnight: evening part belongs to today, tail to yesterday's start.
    if (m >= startMinute && (weekdayMask & (1 << weekdayMon0)))
        return m - startMinute;
    int yesterday = (weekdayMon0 + 6) % 7;
    if (m < endMinute && (weekdayMask & (1 << yesterday)))
        return (1440 - startMinute) + m;
    return -1;
}
bool DaypartRule::covers(int weekdayMon0, int minuteOfDay) const {
    return minutesSinceStart(weekdayMon0, minuteOfDay) >= 0;
}
std::optional<ActiveRule> activeRuleAt(const std::vector<DaypartRule>& rules,
                                       std::int64_t epochDay, int weekdayMon0,
                                       int minuteOfDay) {
    std::optional<ActiveRule> best;
    for (auto& r : rules) {
        if (!r.validate().empty()) continue;
        // Validity applies to the day the window started.
        int since = r.minutesSinceStart(weekdayMon0, minuteOfDay);
        if (since < 0) continue;
        std::int64_t startDay = epochDay - (since > wrapMinute(minuteOfDay) ? 1 : 0);
        if (!dayOk(r, startDay)) continue;
        ActiveRule cand{r, since, r.durationMinutes() - since};
        if (!best || r.priority > best->rule.priority ||
            (r.priority == best->rule.priority &&
             since < best->minutesSinceStart))
            best = cand;
    }
    return best;
}
Transition nextTransition(const std::vector<DaypartRule>& rules,
                          std::int64_t epochDay, int weekdayMon0, int minuteOfDay,
                          int horizonDays) {
    Transition t;
    auto cur = activeRuleAt(rules, epochDay, weekdayMon0, minuteOfDay);
    t.fromId = cur ? cur->rule.id : "";
    int limit = std::max(0, horizonDays) * 1440;
    for (int step = 1; step <= limit; ++step) {
        int total = minuteOfDay + step;
        std::int64_t day = epochDay + total / 1440;
        int wd = int(((weekdayMon0 + total / 1440) % 7 + 7) % 7);
        auto a = activeRuleAt(rules, day, wd, total % 1440);
        std::string id = a ? a->rule.id : "";
        if (id != t.fromId) {
            t.inMinutes = step;
            t.toId = id;
            return t;
        }
    }
    return t;
}
std::vector<ScheduleConflict> scheduleConflicts(
    const std::vector<DaypartRule>& rules) {
    std::vector<ScheduleConflict> out;
    for (std::size_t i = 0; i < rules.size(); ++i)
        for (std::size_t j = i + 1; j < rules.size(); ++j) {
            auto& a = rules[i];
            auto& b = rules[j];
            if (!a.enabled || !b.enabled || a.priority != b.priority ||
                a.contentRef == b.contentRef)
                continue;
            for (int wd = 0; wd < 7; ++wd) {
                int overlap = 0;
                for (int m = 0; m < 1440; ++m)
                    if (a.covers(wd, m) && b.covers(wd, m)) ++overlap;
                if (overlap > 0)
                    out.push_back({a.id, b.id, wd, overlap});
            }
        }
    return out;
}
std::string serializeRules(const std::vector<DaypartRule>& rules) {
    std::ostringstream os;
    for (auto& r : rules) {
        os << "rule " << r.id << '|' << r.name << '|' << r.contentRef << '|'
           << r.weekdayMask << '|' << r.startMinute << '|' << r.endMinute << '|'
           << r.priority << '|' << (r.enabled ? 1 : 0) << '|'
           << (r.validFromDay ? std::to_string(*r.validFromDay) : "-") << '|'
           << (r.validToDay ? std::to_string(*r.validToDay) : "-") << "\n";
    }
    return os.str();
}
std::optional<std::vector<DaypartRule>> parseRules(const std::string& text) {
    std::vector<DaypartRule> out;
    std::istringstream is(text);
    std::string line;
    while (std::getline(is, line)) {
        if (line.empty() || line[0] == '#') continue;
        if (line.rfind("rule ", 0) != 0) return std::nullopt;
        std::vector<std::string> f;
        std::istringstream ls(line.substr(5));
        std::string tok;
        while (std::getline(ls, tok, '|')) f.push_back(tok);
        if (f.size() != 10) return std::nullopt;
        try {
            DaypartRule r;
            r.id = f[0]; r.name = f[1]; r.contentRef = f[2];
            r.weekdayMask = std::stoi(f[3]);
            r.startMinute = std::stoi(f[4]);
            r.endMinute = std::stoi(f[5]);
            r.priority = std::stoi(f[6]);
            r.enabled = std::stoi(f[7]) != 0;
            if (f[8] != "-") r.validFromDay = std::stoll(f[8]);
            if (f[9] != "-") r.validToDay = std::stoll(f[9]);
            if (!r.validate().empty()) return std::nullopt;
            out.push_back(r);
        } catch (...) {
            return std::nullopt;
        }
    }
    return out;
}

// ---- interrupt stack -------------------------------------------------------------
bool InterruptStack::post(Interrupt i) {
    if (i.id.empty()) return false;
    for (auto& x : items_) if (x.id == i.id) return false;
    items_.push_back(std::move(i));
    return true;
}
bool InterruptStack::acknowledge(const std::string& id) {
    for (auto& x : items_)
        if (x.id == id) { x.acknowledged = true; return true; }
    return false;
}
bool InterruptStack::clear(const std::string& id) {
    auto it = std::remove_if(items_.begin(), items_.end(),
                             [&](const Interrupt& x) { return x.id == id; });
    bool removed = it != items_.end();
    items_.erase(it, items_.end());
    return removed;
}
void InterruptStack::clearAll() { items_.clear(); }
std::optional<Interrupt> InterruptStack::active(double nowSec) const {
    std::optional<Interrupt> best;
    for (auto& x : items_) {
        if (x.acknowledged) continue;
        if (x.expiresAtSec >= 0 && nowSec >= x.expiresAtSec) continue;
        if (!best || x.priority > best->priority ||
            (x.priority == best->priority && x.postedAtSec > best->postedAtSec))
            best = x;
    }
    return best;
}
std::size_t InterruptStack::prune(double nowSec) {
    auto it = std::remove_if(items_.begin(), items_.end(), [&](const Interrupt& x) {
        return x.expiresAtSec >= 0 && nowSec >= x.expiresAtSec;
    });
    std::size_t n = std::size_t(items_.end() - it);
    items_.erase(it, items_.end());
    return n;
}

// ---- triggers ----------------------------------------------------------------------
std::string toString(TriggerCmp c) {
    switch (c) {
        case TriggerCmp::Above: return "above";
        case TriggerCmp::Below: return "below";
        case TriggerCmp::InsideBand: return "inside-band";
        case TriggerCmp::OutsideBand: return "outside-band";
    }
    return "above";
}
std::optional<TriggerCmp> triggerCmpFromString(const std::string& s) {
    if (s == "above") return TriggerCmp::Above;
    if (s == "below") return TriggerCmp::Below;
    if (s == "inside-band") return TriggerCmp::InsideBand;
    if (s == "outside-band") return TriggerCmp::OutsideBand;
    return std::nullopt;
}
std::vector<std::string> TriggerRule::validate() const {
    std::vector<std::string> e;
    if (id.empty() || source.empty() || action.empty())
        e.push_back("id/source/action must be non-empty");
    if ((cmp == TriggerCmp::InsideBand || cmp == TriggerCmp::OutsideBand) &&
        thresholdHigh < threshold)
        e.push_back("band high below low");
    if (hysteresis < 0 || debounceSec < 0 || cooldownSec < 0)
        e.push_back("hysteresis/debounce/cooldown must be >= 0");
    return e;
}
bool TriggerRule::conditionMet(double v) const {
    switch (cmp) {
        case TriggerCmp::Above: return v > threshold;
        case TriggerCmp::Below: return v < threshold;
        case TriggerCmp::InsideBand: return v >= threshold && v <= thresholdHigh;
        case TriggerCmp::OutsideBand: return v < threshold || v > thresholdHigh;
    }
    return false;
}
bool TriggerRule::rearmed(double v) const {
    switch (cmp) {
        case TriggerCmp::Above: return v <= threshold - hysteresis;
        case TriggerCmp::Below: return v >= threshold + hysteresis;
        case TriggerCmp::InsideBand:
            return v < threshold - hysteresis || v > thresholdHigh + hysteresis;
        case TriggerCmp::OutsideBand:
            return v >= threshold + hysteresis && v <= thresholdHigh - hysteresis;
    }
    return false;
}
bool TriggerEngine::addRule(TriggerRule r) {
    if (!r.validate().empty()) return false;
    for (auto& x : rules_) if (x.id == r.id) return false;
    rules_.push_back(std::move(r));
    states_.push_back(State{});
    return true;
}
bool TriggerEngine::removeRule(const std::string& id) {
    for (std::size_t i = 0; i < rules_.size(); ++i)
        if (rules_[i].id == id) {
            rules_.erase(rules_.begin() + long(i));
            states_.erase(states_.begin() + long(i));
            return true;
        }
    return false;
}
std::vector<FiredTrigger> TriggerEngine::update(const std::string& source,
                                                double value, double nowSec) {
    std::vector<FiredTrigger> fired;
    for (std::size_t i = 0; i < rules_.size(); ++i) {
        auto& r = rules_[i];
        auto& st = states_[i];
        if (!r.enabled || r.source != source) continue;
        if (!st.armed && r.rearmed(value)) {
            st.armed = true;
            st.sinceSec = -1;
        }
        if (!r.conditionMet(value)) {
            st.sinceSec = -1;
            continue;
        }
        if (!st.armed) continue;
        if (st.sinceSec < 0) st.sinceSec = nowSec;
        if (nowSec - st.sinceSec < r.debounceSec) continue;
        if (nowSec - st.lastFiredSec < r.cooldownSec) continue;
        st.armed = false;
        st.sinceSec = -1;
        st.lastFiredSec = nowSec;
        FiredTrigger f{r.id, r.action, nowSec, value};
        fired.push_back(f);
        history_.push_back(f);
    }
    return fired;
}
void TriggerEngine::reset() {
    states_.assign(rules_.size(), State{});
    history_.clear();
}
ThresholdSuggestion suggestThreshold(const std::vector<double>& samples,
                                     double percentile01) {
    ThresholdSuggestion out;
    if (samples.empty()) {
        out.rationale = "no samples supplied";
        return out;
    }
    std::vector<double> s = samples;
    std::sort(s.begin(), s.end());
    double p = std::clamp(percentile01, 0.0, 1.0);
    double idx = p * (s.size() - 1);
    std::size_t lo = std::size_t(idx);
    double frac = idx - lo;
    out.threshold = s[lo] + (s[std::min(lo + 1, s.size() - 1)] - s[lo]) * frac;
    double spread = s.back() - s.front();
    out.hysteresis = spread * 0.05;
    out.confidence = std::clamp(double(s.size()) / 200.0, 0.1, 1.0);
    char buf[160];
    std::snprintf(buf, sizeof buf,
                  "threshold %.4g at p%.0f of %zu samples, hysteresis %.4g "
                  "(5%% of spread); preview before applying",
                  out.threshold, p * 100, s.size(), out.hysteresis);
    out.rationale = buf;
    return out;
}

} // namespace lumen::media6

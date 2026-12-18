// LUMEN show-control automation implementation. See automation.hpp.
#include "lumen/show/automation.hpp"
#include <algorithm>

namespace lumen::show {

bool oscAddressMatches(const std::string& pattern, const std::string& address) {
    // Segment-wise match; '*' matches any run of non-'/' characters,
    // a trailing "/*" also matches deeper paths.
    std::size_t p = 0, a = 0;
    while (p < pattern.size()) {
        if (pattern[p] == '*') {
            const bool last = p + 1 == pattern.size();
            ++p;
            if (last) return address.find('/', a) == std::string::npos || p >= 2;
            // match up to next literal char
            std::size_t nextSlash = address.find('/', a);
            std::size_t limit = nextSlash == std::string::npos ? address.size() : nextSlash;
            // find shortest a' in [a,limit] such that rest matches: try all
            for (std::size_t k = a; k <= limit; ++k)
                if (oscAddressMatches(pattern.substr(p), address.substr(k))) return true;
            return false;
        }
        if (a >= address.size() || pattern[p] != address[a]) return false;
        ++p; ++a;
    }
    return a == address.size();
}

bool AutomationEngine::addRule(AutomationRule rule) {
    if (rule.id.empty()) return false;
    for (auto& r : rules_) if (r.rule.id == rule.id) return false;
    rules_.push_back(RuleState{std::move(rule)});
    return true;
}
bool AutomationEngine::removeRule(const std::string& id) {
    auto it = std::remove_if(rules_.begin(), rules_.end(),
                             [&](const RuleState& r) { return r.rule.id == id; });
    if (it == rules_.end()) return false;
    rules_.erase(it, rules_.end());
    return true;
}
bool AutomationEngine::setEnabled(const std::string& id, bool on) {
    for (auto& r : rules_)
        if (r.rule.id == id) { r.rule.enabled = on; return true; }
    return false;
}
std::uint64_t AutomationEngine::fireCount(const std::string& id) const {
    for (auto& r : rules_) if (r.rule.id == id) return r.fires;
    return 0;
}

std::vector<FiredAction> AutomationEngine::collect(std::vector<RuleState*>& hits,
                                                   const std::string& cause) {
    std::stable_sort(hits.begin(), hits.end(), [](const RuleState* x, const RuleState* y) {
        return x->rule.priority > y->rule.priority;
    });
    std::vector<FiredAction> out;
    for (auto* r : hits) {
        if (!r->rule.enabled) continue;
        if (nowSec_ - r->lastFiredSec < r->rule.cooldownSec) continue;
        r->lastFiredSec = nowSec_;
        ++r->fires;
        out.push_back(FiredAction{r->rule.id, r->rule.action, cause});
    }
    return out;
}

std::vector<FiredAction> AutomationEngine::feedTimecode(const Timecode& tc) {
    std::vector<RuleState*> hits;
    for (auto& r : rules_) {
        auto* t = std::get_if<TimecodeTrigger>(&r.rule.trigger);
        if (!t) continue;
        const bool crossed = prevTc_ && *prevTc_ < t->at && t->at <= tc;
        const bool landed = !prevTc_ && tc == t->at;
        const bool loopedBack = prevTc_ && tc < *prevTc_;
        if (loopedBack && t->rearmOnLoop) r.tcArmed = true;
        if ((crossed || landed) && r.tcArmed) {
            hits.push_back(&r);
            if (!t->rearmOnLoop) r.tcArmed = false;
        }
    }
    prevTc_ = tc;
    return collect(hits, "timecode " + tc.toString());
}

std::vector<FiredAction> AutomationEngine::feedBeat(std::int64_t beatIndex, double bpm) {
    std::vector<RuleState*> hits;
    for (auto& r : rules_) {
        auto* t = std::get_if<BeatTrigger>(&r.rule.trigger);
        if (!t || t->everyNBeats <= 0) continue;
        if (t->minBpm > 0 && bpm < t->minBpm) continue;
        if (t->maxBpm > 0 && bpm > t->maxBpm) continue;
        std::int64_t rel = beatIndex - t->beatOffset;
        if (rel >= 0 && rel % t->everyNBeats == 0) hits.push_back(&r);
    }
    return collect(hits, "beat " + std::to_string(beatIndex));
}

std::vector<FiredAction> AutomationEngine::feedSection(const std::string& section) {
    std::vector<RuleState*> hits;
    if (section != prevSection_) {          // only on section change
        for (auto& r : rules_) {
            auto* t = std::get_if<SectionTrigger>(&r.rule.trigger);
            if (t && t->section == section) hits.push_back(&r);
        }
    }
    prevSection_ = section;
    return collect(hits, "section " + section);
}

std::vector<FiredAction> AutomationEngine::feedSchedule(int weekday, int minutesOfDay) {
    std::vector<RuleState*> hits;
    if (weekday < 0 || weekday > 6 || minutesOfDay < 0 || minutesOfDay > 1439)
        return {};
    const int key = weekday * 1440 + minutesOfDay;
    for (auto& r : rules_) {
        auto* t = std::get_if<ScheduleTrigger>(&r.rule.trigger);
        if (!t) continue;
        if (!(t->weekdayMask & (1u << weekday))) continue;
        if (t->minutesOfDay == minutesOfDay && r.lastScheduleDayKey != key) {
            r.lastScheduleDayKey = key;
            hits.push_back(&r);
        }
    }
    return collect(hits, "schedule");
}

std::vector<FiredAction> AutomationEngine::feedOsc(const std::string& address) {
    std::vector<RuleState*> hits;
    for (auto& r : rules_) {
        auto* t = std::get_if<OscTrigger>(&r.rule.trigger);
        if (t && oscAddressMatches(t->addressPattern, address)) hits.push_back(&r);
    }
    return collect(hits, "osc " + address);
}

std::vector<FiredAction> AutomationEngine::feedMidi(const MidiEvent& ev) {
    std::vector<RuleState*> hits;
    for (auto& r : rules_) {
        auto* t = std::get_if<MidiTrigger>(&r.rule.trigger);
        if (!t || t->kind != ev.kind) continue;
        if (t->channel != 0 && t->channel != ev.channel) continue;
        if (t->number >= 0 && t->number != ev.number) continue;
        if (ev.value < t->minValue || ev.value > t->maxValue) continue;
        hits.push_back(&r);
    }
    return collect(hits, "midi");
}

}  // namespace lumen::show

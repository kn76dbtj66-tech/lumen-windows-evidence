#include "lumen/director8/plan.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>

namespace lumen::director8 {
namespace {
bool idOk(const std::string& id) {
    if (id.empty() || id.size() > 64) return false;
    for (char c : id) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '_' || c == '-';
        if (!ok) return false;
    }
    return true;
}
// Solo folds to Chorus, Applause to Outro (director3 boundary), so a
// plan using either spelling matches the other.
d3::Situation19 folded(d3::Situation19 k) {
    if (k == d3::Situation19::Solo) return d3::Situation19::Chorus;
    if (k == d3::Situation19::Applause) return d3::Situation19::Outro;
    return k;
}
void downgradeStrobe(d2::Intent& in) {
    if (in.strobeHz <= 0 && in.movement == d2::Movement::StrobeBurst)
        in.movement = d2::Movement::BeatPulse;
}
} // namespace

bool PlanCue::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (!idOk(id)) return fail("plan_cue_id");
    if (atMs < 0) return fail("plan_cue_time_negative");
    if (expected == d3::Situation19::Emergency)
        return fail("plan_cue_emergency_not_plannable");
    if (!d2::finite01(intensityCap)) return fail("plan_cue_intensity_cap");
    if (!std::isfinite(strobeCapHz) || strobeCapHz < -1 ||
        strobeCapHz > 30)
        return fail("plan_cue_strobe_cap");
    return true;
}

bool PlanConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    if (maxCues < 1 || maxCues > 100000) return fail("plan_max_cues");
    if (!d2::finite01(deviationFactor) || deviationFactor <= 0)
        return fail("plan_deviation_factor");
    if (!d2::finite01(speechFactorFloor) || speechFactorFloor <= 0)
        return fail("plan_speech_floor");
    if (longGapMs <= 0) return fail("plan_long_gap");
    return true;
}

std::vector<std::string> validatePlan(const std::vector<PlanCue>& cues,
                                      const PlanConfig& cfgIn) {
    const PlanConfig cfg = cfgIn.valid() ? cfgIn : PlanConfig{};
    std::vector<std::string> errors;
    auto add = [&](const char* e) {
        if (std::find(errors.begin(), errors.end(), e) == errors.end())
            errors.emplace_back(e);
    };
    if (cues.size() > cfg.maxCues) add("plan:too_many_cues");
    std::set<std::string> ids;
    for (std::size_t i = 0; i < cues.size(); ++i) {
        std::string err;
        if (!cues[i].valid(&err)) add(("plan:" + err).c_str());
        if (!ids.insert(cues[i].id).second) add("plan:duplicate_cue_id");
        if (i && cues[i].atMs < cues[i - 1].atMs) add("plan:cues_unsorted");
    }
    return errors;
}

std::vector<std::string> planWarnings(const std::vector<PlanCue>& cues,
                                      const PlanConfig& cfgIn) {
    const PlanConfig cfg = cfgIn.valid() ? cfgIn : PlanConfig{};
    std::vector<std::string> warnings;
    auto add = [&](const char* w) {
        if (std::find(warnings.begin(), warnings.end(), w) ==
            warnings.end())
            warnings.emplace_back(w);
    };
    int highRun = 0;
    for (std::size_t i = 0; i < cues.size(); ++i) {
        const PlanCue& c = cues[i];
        if (d3::isCalm19(c.expected) && !c.forbidStrobe &&
            c.strobeCapHz > 0)
            add("plan_warn:strobe_allowed_on_calm_cue");
        if (c.expected == d3::Situation19::Speech &&
            c.intensityCap > 0.85)
            add("plan_warn:bright_speech_cue");
        if (i && c.atMs - cues[i - 1].atMs > cfg.longGapMs)
            add("plan_warn:long_unplanned_gap");
        highRun = d3::isHighEnergy19(c.expected) ? highRun + 1 : 0;
        if (highRun >= 3) add("plan_warn:high_energy_run_no_calm");
    }
    return warnings;
}

bool ShowPlan::setCues(std::vector<PlanCue> cues,
                       std::vector<std::string>* errors) {
    std::vector<std::string> errs = validatePlan(cues, cfg_);
    if (!errs.empty()) {
        if (errors) *errors = errs;
        return false;  // old plan stays loaded
    }
    cues_ = std::move(cues);
    if (errors) errors->clear();
    return true;
}

PlanVerdict ShowPlan::verdict(std::int64_t nowMs,
                              d3::Situation19 actual) const {
    PlanVerdict v;
    v.hasPlan = !cues_.empty();
    if (!v.hasPlan) {
        v.codes.push_back("plan:no_plan");
        return v;
    }
    for (std::size_t i = 0; i < cues_.size(); ++i) {
        if (cues_[i].atMs <= nowMs) v.currentIndex = static_cast<int>(i);
        else { v.nextIndex = static_cast<int>(i); break; }
    }
    if (v.nextIndex >= 0)
        v.msToNext = cues_[static_cast<std::size_t>(v.nextIndex)].atMs -
                      nowMs;
    if (v.currentIndex < 0) {
        v.codes.push_back("plan:before_first_cue");
        return v;
    }
    v.hasCurrent = true;
    v.current = cues_[static_cast<std::size_t>(v.currentIndex)];
    if (actual == d3::Situation19::Emergency || d3::isHouse19(actual)) {
        v.codes.push_back("plan:actual_outranks_plan");
        return v;
    }
    v.deviation = folded(actual) != folded(v.current.expected);
    v.codes.push_back(v.deviation ? "plan:deviation" : "plan:on_plan");
    return v;
}

std::string ShowPlan::serialize() const {
    std::ostringstream os;
    os << "lumen-plan8 1 " << cues_.size() << "\n";
    char buf[256];
    for (const PlanCue& c : cues_) {
        std::snprintf(buf, sizeof buf, "cue %s %lld %s %.17g %.17g %d\n",
                      c.id.c_str(), static_cast<long long>(c.atMs),
                      d3::toString(c.expected), c.intensityCap,
                      c.strobeCapHz, c.forbidStrobe ? 1 : 0);
        os << buf;
    }
    return os.str();
}

std::optional<ShowPlan> ShowPlan::parse(const std::string& text,
                                        PlanConfig cfg, std::string* err) {
    auto fail = [&](const char* e) -> std::optional<ShowPlan> {
        if (err) *err = e;
        return std::nullopt;
    };
    std::istringstream is(text);
    std::string tag;
    int version = 0;
    std::size_t count = 0;
    if (!(is >> tag >> version >> count) || tag != "lumen-plan8" ||
        version != 1)
        return fail("plan_parse_header");
    std::vector<PlanCue> cues;
    for (std::size_t i = 0; i < count; ++i) {
        std::string kw, kindId;
        PlanCue c;
        long long at = 0;
        int forbid = -1;
        if (!(is >> kw >> c.id >> at >> kindId >> c.intensityCap >>
              c.strobeCapHz >> forbid) ||
            kw != "cue" || (forbid != 0 && forbid != 1))
            return fail("plan_parse_cue");
        auto kind = d3::parseSituation19(kindId);
        if (!kind) return fail("plan_parse_kind");
        c.atMs = at;
        c.expected = *kind;
        c.forbidStrobe = forbid == 1;
        cues.push_back(c);
    }
    std::string extra;
    if (is >> extra) return fail("plan_parse_trailing");
    ShowPlan plan(cfg);
    std::vector<std::string> errors;
    if (!plan.setCues(std::move(cues), &errors))
        return fail(errors.empty() ? "plan_parse_invalid"
                                   : errors.front().c_str());
    return plan;
}

GuardedPlan applyPlan(const d2::Intent& granted, d3::Situation19 kind,
                      const PlanVerdict& verdict,
                      const PlanConfig& cfgIn) {
    const PlanConfig cfg = cfgIn.valid() ? cfgIn : PlanConfig{};
    GuardedPlan out;
    out.intent = granted;
    for (auto& c : verdict.codes) out.codes.push_back(c);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("plan:emergency_passthrough");
        return out;
    }
    if (!verdict.hasCurrent) return out;
    const PlanCue& cue = verdict.current;
    // Plan strobe rules bind everywhere except emergency (above).
    if (cue.forbidStrobe && out.intent.strobeHz > 0) {
        out.intent.strobeHz = 0;
        out.codes.push_back("plan:strobe_forbidden_by_cue");
    }
    if (cue.strobeCapHz >= 0 && out.intent.strobeHz > cue.strobeCapHz) {
        out.intent.strobeHz = cue.strobeCapHz;
        out.codes.push_back("plan:strobe_capped_by_cue");
    }
    downgradeStrobe(out.intent);
    if (d3::isHouse19(kind)) {
        if (cue.intensityCap < out.intent.intensity)
            out.codes.push_back("plan:house_never_dimmed");
        out.intent.normalize();
        return out;
    }
    if (verdict.deviation) {
        double factor = cfg.deviationFactor;
        if (kind == d3::Situation19::Speech)
            factor = std::max(factor, cfg.speechFactorFloor);
        out.appliedFactor = factor;
        if (factor < 1.0) {
            out.intent.intensity *= factor;
            out.intent.movementSpeed *= factor;
            out.intent.movementAmplitude *= factor;
            out.codes.push_back("plan:deviation_tightened");
        }
    }
    if (out.intent.intensity > cue.intensityCap) {
        out.intent.intensity = cue.intensityCap;  // explicit cap wins
        out.codes.push_back("plan:intensity_capped_by_cue");
    }
    out.intent.normalize();
    return out;
}

} // namespace lumen::director8

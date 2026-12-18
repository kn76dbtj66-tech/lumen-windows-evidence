#include "lumen/director7/budget.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::director7 {
namespace {
bool finite(double v) { return std::isfinite(v); }
bool exempt(d3::Situation19 k) {
    return k == d3::Situation19::Emergency || d3::isHouse19(k);
}
struct Spend { double s = 0, h = 0, a = 0, m = 0; };
Spend spendOf(const d2::Intent& in, double dt, double highThreshold) {
    Spend sp;
    if (in.strobeHz > 0) sp.s = dt;
    if (in.intensity >= highThreshold) sp.h = dt;
    sp.a = dt * in.intensity * in.zoneWeight(d2::kZoneAudience, 0);
    sp.m = dt * in.movementSpeed * in.movementAmplitude * in.intensity;
    return sp;
}
} // namespace

bool BudgetConfig::valid(std::string* err) const {
    auto fail = [&](const char* e) { if (err) *err = e; return false; };
    for (double b : {strobeSecBudget, highIntensitySecBudget,
                     audienceExposureBudget, movementEnergyBudget})
        if (!finite(b) || b <= 0 || b > 1e9) return fail("budget_amount");
    if (!d2::finite01(highThreshold) || highThreshold <= 0)
        return fail("budget_high_threshold");
    if (!d2::finite01(softStart) || softStart >= 1)
        return fail("budget_soft_start");
    if (!d2::finite01(minFactor) || minFactor <= 0)
        return fail("budget_min_factor");
    if (!d2::finite01(speechFactorFloor) || speechFactorFloor <= 0)
        return fail("budget_speech_floor");
    if (!finite(maxDtSec) || maxDtSec <= 0 || maxDtSec > 3600)
        return fail("budget_max_dt");
    if (!finite(recoveryPerSec) || recoveryPerSec < 0 || recoveryPerSec > 1)
        return fail("budget_recovery");
    return true;
}

double ShowBudget::cleanDt(double dtSec,
                           std::vector<std::string>* codes) const {
    if (!finite(dtSec) || dtSec < 0) {
        if (codes) codes->push_back("budget:invalid_dt_zero");
        return 0;
    }
    if (dtSec > cfg_.maxDtSec) {
        if (codes) codes->push_back("budget:dt_clamped");
        return cfg_.maxDtSec;
    }
    return dtSec;
}

BudgetState ShowBudget::makeState(double s, double h, double a,
                                  double m) const {
    BudgetState st;
    st.strobeSec = s; st.highIntensitySec = h;
    st.audienceExposure = a; st.movementEnergy = m;
    st.worstRatio = std::max({s / cfg_.strobeSecBudget,
                              h / cfg_.highIntensitySecBudget,
                              a / cfg_.audienceExposureBudget,
                              m / cfg_.movementEnergyBudget});
    st.strobeExhausted = s >= cfg_.strobeSecBudget;
    st.exhausted = st.worstRatio >= 1.0;
    if (st.strobeExhausted) st.codes.push_back("budget:strobe_exhausted");
    if (st.exhausted) st.codes.push_back("budget:exhausted");
    else if (st.worstRatio >= cfg_.softStart)
        st.codes.push_back("budget:soft_ramp_zone");
    return st;
}

BudgetState ShowBudget::state() const {
    return makeState(strobeSec_, highSec_, audience_, movement_);
}

GuardedBudget ShowBudget::gate(const d2::Intent& granted,
                               d3::Situation19 kind, double dtSec) const {
    GuardedBudget out;
    out.intent = granted;
    const double dt = cleanDt(dtSec, &out.codes);
    const Spend sp = exempt(kind) ? Spend{}
                                  : spendOf(granted, dt, cfg_.highThreshold);
    out.projected = makeState(strobeSec_ + sp.s, highSec_ + sp.h,
                              audience_ + sp.a, movement_ + sp.m);
    if (kind == d3::Situation19::Emergency) {
        out.codes.push_back("budget:emergency_exempt");
        return out;
    }
    if (d3::isHouse19(kind)) {
        if (out.intent.strobeHz > 0) {
            out.intent.strobeHz = 0;
            if (out.intent.movement == d2::Movement::StrobeBurst)
                out.intent.movement = d2::Movement::BeatPulse;
            out.codes.push_back("budget:house_strobe_removed");
        }
        out.codes.push_back("budget:house_exempt");
        out.intent.normalize();
        return out;
    }
    // Soft ramp: factor 1 until softStart, linear to minFactor at 1.
    const double r = out.projected.worstRatio;
    double factor = 1.0;
    if (r > cfg_.softStart) {
        const double t = d2::clamp01((r - cfg_.softStart) /
                                     (1.0 - cfg_.softStart));
        factor = 1.0 - t * (1.0 - cfg_.minFactor);
    }
    if (kind == d3::Situation19::Speech)
        factor = std::max(factor, cfg_.speechFactorFloor);
    out.appliedFactor = factor;
    if (factor < 1.0) {
        out.intent.intensity *= factor;
        out.intent.movementSpeed *= factor;
        out.intent.movementAmplitude *= factor;
        out.codes.push_back("budget:soft_ramp_tightened");
    }
    if (out.projected.strobeExhausted && out.intent.strobeHz > 0) {
        out.intent.strobeHz = 0;
        if (out.intent.movement == d2::Movement::StrobeBurst)
            out.intent.movement = d2::Movement::BeatPulse;
        out.codes.push_back("budget:strobe_removed_spent");
    }
    out.intent.normalize();
    return out;
}

BudgetState ShowBudget::debit(const d2::Intent& shown,
                              d3::Situation19 kind, double dtSec) {
    std::vector<std::string> codes;
    const double dt = cleanDt(dtSec, &codes);
    if (exempt(kind)) {
        BudgetState st = state();
        st.codes.insert(st.codes.begin(), codes.begin(), codes.end());
        st.codes.push_back(kind == d3::Situation19::Emergency
                               ? "budget:emergency_exempt"
                               : "budget:house_exempt");
        return st;
    }
    if (cfg_.recoveryPerSec > 0 && dt > 0) {
        const double decay = 1.0 / (1.0 + cfg_.recoveryPerSec * dt);
        strobeSec_ *= decay; highSec_ *= decay;
        audience_ *= decay; movement_ *= decay;
        codes.push_back("budget:recovery_decay");
    }
    d2::Intent clean = shown;
    clean.normalize();  // NaN fields fail dim, never poison counters
    const Spend sp = spendOf(clean, dt, cfg_.highThreshold);
    strobeSec_ += sp.s; highSec_ += sp.h;
    audience_ += sp.a; movement_ += sp.m;
    BudgetState st = state();
    st.codes.insert(st.codes.begin(), codes.begin(), codes.end());
    return st;
}

void ShowBudget::reset() {
    strobeSec_ = highSec_ = audience_ = movement_ = 0;
}

std::string ShowBudget::summary() const {
    const BudgetState st = state();
    char buf[320];
    std::snprintf(buf, sizeof buf,
        "budget strobe %.2f/%.2fs high %.2f/%.2fs audience %.2f/%.2f "
        "movement %.2f/%.2f worst %.3f%s",
        st.strobeSec, cfg_.strobeSecBudget, st.highIntensitySec,
        cfg_.highIntensitySecBudget, st.audienceExposure,
        cfg_.audienceExposureBudget, st.movementEnergy,
        cfg_.movementEnergyBudget, st.worstRatio,
        st.exhausted ? " EXHAUSTED" : "");
    return buf;
}

std::string ShowBudget::serialize() const {
    char buf[256];
    std::snprintf(buf, sizeof buf,
                  "lumen-budget7 1 %.17g %.17g %.17g %.17g\n",
                  strobeSec_, highSec_, audience_, movement_);
    return buf;
}

std::optional<ShowBudget> ShowBudget::parse(const std::string& text,
                                            BudgetConfig cfg,
                                            std::string* err) {
    auto fail = [&](const char* e) -> std::optional<ShowBudget> {
        if (err) *err = e;
        return std::nullopt;
    };
    std::istringstream is(text);
    std::string magic; int version = 0;
    double s, h, a, m;
    if (!(is >> magic >> version >> s >> h >> a >> m) ||
        magic != "lumen-budget7" || version != 1)
        return fail("budget:parse_header");
    std::string extra;
    if (is >> extra) return fail("budget:parse_trailing");
    for (double v : {s, h, a, m})
        if (!finite(v) || v < 0 || v > 1e12)
            return fail("budget:parse_value");
    ShowBudget b(cfg);
    b.strobeSec_ = s; b.highSec_ = h; b.audience_ = a; b.movement_ = m;
    return b;
}

} // namespace lumen::director7

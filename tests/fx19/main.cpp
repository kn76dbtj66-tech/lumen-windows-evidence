// LUMEN fx19 tests: formal assurance (three-valued propositions,
// temporal evaluation + STL margins, diagnosis, classification,
// simplification equivalence, vacuity, templates/presets/audit,
// invariant + implication mining proven by re-checking, delta-debug
// counterexample minimisation proven 1-minimal, breaking scale,
// perturbation robustness, streaming monitor, text/AI, perf budgets).
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/fx19/fx19.cpp
//        tests/fx19/main.cpp build/liblumen_core.a -o /tmp/fx19_tests
//        && /tmp/fx19_tests
#include "lumen/fx19/fx19.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <functional>
#include <iostream>
#include <limits>

using namespace lumen::fx19;
namespace fx9 = lumen::fx9;
namespace fx2 = lumen::fx2;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))
static const double kNaN = std::numeric_limits<double>::quiet_NaN();
static const double kInf = std::numeric_limits<double>::infinity();
template <typename F> static double benchMs(F&& f, int batches = 5) {
    double best = 1e18;
    for (int b = 0; b < batches; ++b) {
        auto t0 = std::chrono::steady_clock::now();
        f();
        auto t1 = std::chrono::steady_clock::now();
        best = std::min(best, std::chrono::duration<double, std::milli>(
                                  t1 - t0).count());
    }
    return best;
}
static bool hasError(const std::vector<Issue>& v) {
    return std::any_of(v.begin(), v.end(),
                       [](const Issue& i) { return i.error; });
}
// Columns: Dimmer Pan Tilt Red Green Blue Strobe.
static const std::vector<AttributeId> kAttrs = {
    attr::Dimmer, attr::Pan, attr::Tilt, attr::Red,
    attr::Green, attr::Blue, attr::Strobe};
enum { C_DIM, C_PAN, C_TILT, C_R, C_G, C_B, C_STR };
static fx9::BakedShow9 makeBake19(
    int fixtures, int frames,
    const std::function<double(int, int, int)>& fn) {
    std::vector<double> cells(
        static_cast<std::size_t>(frames * fixtures * 7), 0.0);
    for (int fr = 0; fr < frames; ++fr)
        for (int fx = 0; fx < fixtures; ++fx)
            for (int col = 0; col < 7; ++col)
                cells[static_cast<std::size_t>((fr * fixtures + fx) * 7 + col)] =
                    fn(fr, fx, col);
    return fx9::makeBake(fixtures, kAttrs, 30.0, std::move(cells));
}
static Layout13 lineLayout(int n, double spacing = 1.0) {
    Layout13 layout;
    for (int i = 0; i < n; ++i) {
        fx13::FixturePos13 p;
        p.pos = {i * spacing, 3.0, 0.0};
        layout.push_back(p);
    }
    return layout;
}
static bool marginEq(double a, double b) {
    if (std::isnan(a) && std::isnan(b)) return true;
    if (std::isinf(a) || std::isinf(b)) return a == b;
    return std::abs(a - b) <= 1e-12;
}

int main() {
    Layout13 noLayout;
    // ---- propositions: aggregates, NaN, missing columns, margins
    {
        auto bake = makeBake19(4, 3, [](int, int fx, int col) {
            if (col == C_DIM) return fx == 3 ? kNaN : 0.25 + 0.25 * fx;
            if (col == C_PAN) return 0.5;
            return 0.0;
        });
        double value = 0;
        // Driven dimmers: 0.25, 0.5, 0.75 (fixture 3 undriven).
        auto v = evalProp(bake, noLayout,
                          attrProp(attr::Dimmer, Aggregate19::All, Cmp19::Le, 0.85),
                          0, &value);
        CHECK(v.isTrue());
        CHECK_NEAR(v.margin, 0.1, 1e-12);
        CHECK_NEAR(value, 0.75, 1e-12);
        v = evalProp(bake, noLayout,
                     attrProp(attr::Dimmer, Aggregate19::Any, Cmp19::Ge, 0.8), 0);
        CHECK(v.isFalse());
        CHECK_NEAR(v.margin, -0.05, 1e-12);
        v = evalProp(bake, noLayout,
                     attrProp(attr::Dimmer, Aggregate19::Mean, Cmp19::Le, 0.6),
                     0, &value);
        CHECK(v.isTrue());
        CHECK_NEAR(value, 0.5, 1e-12);
        v = evalProp(bake, noLayout,
                     attrProp(attr::Dimmer, Aggregate19::Min, Cmp19::Ge, 0.25), 0);
        CHECK(v.isTrue() && v.margin == 0.0);  // boundary
        v = evalProp(bake, noLayout,
                     attrProp(attr::Dimmer, Aggregate19::Max, Cmp19::Lt, 0.75), 0);
        CHECK(v.isFalse() && v.margin == 0.0);  // strict boundary
        // Missing column -> Unknown, never a silent pass.
        v = evalProp(bake, noLayout,
                     attrProp(attr::Zoom, Aggregate19::All, Cmp19::Le, 1.0), 0);
        CHECK(v.truth == Truth19::Unknown && std::isnan(v.margin));
        // Undriven fixture cell -> Unknown.
        v = evalProp(bake, noLayout, fixtureProp(3, attr::Dimmer, Cmp19::Le, 1.0), 0);
        CHECK(v.truth == Truth19::Unknown);
        v = evalProp(bake, noLayout, fixtureProp(2, attr::Dimmer, Cmp19::Eq, 0.75), 0);
        CHECK(v.isTrue());
        v = evalProp(bake, noLayout, fixtureProp(2, attr::Dimmer, Cmp19::Ne, 0.75), 0);
        CHECK(v.isFalse());
        // Flux / lit / driven.
        v = evalProp(bake, noLayout, fluxMeanProp(Cmp19::Le, 0.6), 0, &value);
        CHECK(v.isTrue());
        CHECK_NEAR(value, 0.5, 1e-12);
        v = evalProp(bake, noLayout, fluxTotalProp(Cmp19::Ge, 1.5), 0, &value);
        CHECK(v.isTrue());
        CHECK_NEAR(value, 1.5, 1e-12);
        v = evalProp(bake, noLayout, litProp(0.3, Cmp19::Ge, 0.5), 0, &value);
        CHECK(v.isTrue());
        CHECK_NEAR(value, 2.0 / 3.0, 1e-12);
        v = evalProp(bake, noLayout, drivenProp(attr::Dimmer, Cmp19::Ge, 0.75),
                     0, &value);
        CHECK(v.isTrue());
        CHECK_NEAR(value, 0.75, 1e-12);
        v = evalProp(bake, noLayout, drivenProp(attr::Zoom, Cmp19::Le, 0.0), 0,
                     &value);
        CHECK(v.isTrue() && value == 0.0);  // absent column: 0 driven
        // Out-of-range frame.
        v = evalProp(bake, noLayout, fluxMeanProp(Cmp19::Le, 1.0), 99);
        CHECK(v.truth == Truth19::Unknown);
        CHECK(describeProp(fluxMeanProp(Cmp19::Le, 0.5)).find("flux") !=
              std::string::npos);
    }
    // ---- frame step + centroid
    {
        auto bake = makeBake19(2, 4, [](int fr, int fx, int col) {
            if (col == C_DIM) return fr < 2 ? (fx == 0 ? 0.25 : 0.75)
                                            : (fx == 0 ? 0.85 : 0.75);
            return 0.0;
        });
        Layout13 layout = lineLayout(2, 2.0);  // x = 0, 2
        double value = 0;
        auto v = evalProp(bake, layout, stepProp(attr::Dimmer, Cmp19::Le, 0.1),
                          0, &value);
        CHECK(v.isTrue() && value == 0.0);
        v = evalProp(bake, layout, stepProp(attr::Dimmer, Cmp19::Le, 0.1), 2,
                     &value);
        CHECK(v.isFalse());
        CHECK_NEAR(value, 0.6, 1e-12);
        v = evalProp(bake, layout, centroidProp(0, Cmp19::Le, 2.0), 0, &value);
        CHECK(v.isTrue());
        CHECK_NEAR(value, 1.5, 1e-12);  // (0.25*0 + 0.75*2) / 1.0
        v = evalProp(bake, noLayout, centroidProp(0, Cmp19::Le, 2.0), 0);
        CHECK(v.truth == Truth19::Unknown);  // no layout
        auto dark = makeBake19(2, 1, [](int, int, int) { return 0.0; });
        v = evalProp(dark, layout, centroidProp(0, Cmp19::Le, 2.0), 0);
        CHECK(v.truth == Truth19::Unknown);  // no flux, no centroid
    }
    // ---- Kleene three-valued logic
    {
        auto bake = makeBake19(2, 1, [](int, int, int) { return 0.5; });
        Formula19 unknown = propF(attrProp(attr::Zoom, Aggregate19::All,
                                           Cmp19::Le, 1.0));
        auto verdict = [&](const Formula19& f) {
            return checkFormula(bake, noLayout, f).verdict.truth;
        };
        CHECK(verdict(andF({trueF(), unknown})) == Truth19::Unknown);
        CHECK(verdict(andF({falseF(), unknown})) == Truth19::False);
        CHECK(verdict(orF({trueF(), unknown})) == Truth19::True);
        CHECK(verdict(orF({falseF(), unknown})) == Truth19::Unknown);
        CHECK(verdict(notF(unknown)) == Truth19::Unknown);
        CHECK(verdict(impliesF(falseF(), unknown)) == Truth19::True);
        CHECK(verdict(impliesF(trueF(), unknown)) == Truth19::Unknown);
        CHECK(verdict(impliesF(unknown, trueF())) == Truth19::True);
        CHECK(verdict(impliesF(unknown, falseF())) == Truth19::Unknown);
        // Margins: And=min, Or=max, Not negates, vacuous implies=inf.
        auto r = checkFormula(bake, noLayout,
                              andF({propF(fluxMeanProp(Cmp19::Le, 0.9)),
                                    propF(fluxMeanProp(Cmp19::Ge, 0.4))}));
        CHECK(r.ok && r.verdict.isTrue());
        CHECK_NEAR(r.verdict.margin, 0.1, 1e-12);
        r = checkFormula(bake, noLayout, impliesF(falseF(), unknown));
        CHECK(r.verdict.isTrue() && r.verdict.margin == kInf);
    }
    // ---- Always / Eventually windows, margins, out-of-range
    {
        auto bake = makeBake19(2, 10, [](int fr, int, int col) {
            if (col == C_DIM) return fr == 7 ? 0.95 : 0.5;
            return 0.0;
        });
        auto r = checkFormula(bake, noLayout, fluxCeiling(0.9));
        CHECK(r.ok && r.verdict.isFalse());
        CHECK_NEAR(r.verdict.margin, -0.05, 1e-12);
        r = checkFormula(bake, noLayout,
                         alwaysF(propF(fluxMeanProp(Cmp19::Le, 0.9)), 0, 5));
        CHECK(r.verdict.isTrue());
        CHECK_NEAR(r.verdict.margin, 0.4, 1e-12);
        // Bounded window past the end: Unknown unless already decided.
        r = checkFormula(bake, noLayout,
                         alwaysF(propF(fluxMeanProp(Cmp19::Le, 0.9)), 8, 20));
        CHECK(r.verdict.truth == Truth19::Unknown);
        r = checkFormula(bake, noLayout,
                         alwaysF(propF(fluxMeanProp(Cmp19::Le, 0.4)), 8, 20));
        CHECK(r.verdict.isFalse());  // false inside decides it
        r = checkFormula(bake, noLayout,
                         eventuallyF(propF(fluxMeanProp(Cmp19::Ge, 0.9)), 0, 5));
        CHECK(r.verdict.isFalse());
        CHECK_NEAR(r.verdict.margin, -0.4, 1e-12);
        r = checkFormula(bake, noLayout,
                         eventuallyF(propF(fluxMeanProp(Cmp19::Ge, 0.9))));
        CHECK(r.verdict.isTrue());
        CHECK_NEAR(r.verdict.margin, 0.05, 1e-12);
        r = checkFormula(bake, noLayout,
                         eventuallyF(propF(fluxMeanProp(Cmp19::Ge, 0.99)), 0, 20));
        CHECK(r.verdict.truth == Truth19::Unknown);
        // Margin profile + evaluateAll agree frame by frame.
        auto profile = marginProfile(bake, noLayout,
                                     propF(fluxMeanProp(Cmp19::Le, 0.9)));
        CHECK(profile.size() == 10);
        CHECK_NEAR(profile[7], -0.05, 1e-12);
        CHECK_NEAR(profile[0], 0.4, 1e-12);
        auto all = evaluateAll(bake, noLayout, fluxCeiling(0.9));
        CHECK(all.size() == 10);
        CHECK(all[8].isTrue());   // spike is in the past from frame 8
        CHECK(all[7].isFalse());
        // Next: last frame unknown.
        all = evaluateAll(bake, noLayout,
                          nextF(propF(fluxMeanProp(Cmp19::Ge, 0.9))));
        CHECK(all[6].isTrue());
        CHECK(all[9].truth == Truth19::Unknown);
        // Invalid inputs.
        CHECK(!checkFormula(bake, noLayout, fluxCeiling(0.9), 99).ok);
        CHECK(evaluateAll(bake, noLayout,
                          alwaysF(trueF(), 5, 2)).empty());
        fx9::BakedShow9 empty;
        CHECK(!checkFormula(empty, noLayout, trueF()).ok);
    }
    // ---- Until
    {
        auto bake = makeBake19(2, 6, [](int fr, int, int col) {
            if (col == C_DIM) return fr < 3 ? 0.5 : 0.9;
            return 0.0;
        });
        Formula19 phi = propF(attrProp(attr::Dimmer, Aggregate19::All,
                                       Cmp19::Le, 0.6));
        Formula19 psi = propF(fluxMeanProp(Cmp19::Ge, 0.8));
        auto r = checkFormula(bake, noLayout, untilF(phi, psi));
        CHECK(r.verdict.isTrue());
        CHECK_NEAR(r.verdict.margin, 0.1, 1e-12);
        // Psi never arrives and phi breaks first: false.
        auto bake2 = makeBake19(2, 6, [](int fr, int, int col) {
            if (col == C_DIM) return fr < 3 ? 0.5 : 0.7;
            return 0.0;
        });
        r = checkFormula(bake2, noLayout, untilF(phi, psi));
        CHECK(r.verdict.isFalse());
        // Bounded until whose window runs past the end: unknown.
        r = checkFormula(bake2, noLayout, untilF(trueF(), psi, 0, 20));
        CHECK(r.verdict.truth == Truth19::Unknown);
        // Immediate psi: phi vacuous.
        r = checkFormula(bake, noLayout, untilF(falseF(), psi), 3);
        CHECK(r.verdict.isTrue());
    }
    // ---- Response (blackout deadline), vacuity, pending
    {
        auto makeShow = [](bool goesDark) {
            return makeBake19(4, 30, [goesDark](int fr, int, int col) {
                if (col == C_STR) return fr == 10 ? 1.0 : 0.0;
                if (col == C_DIM)
                    return (goesDark && fr >= 13) ? 0.0 : 0.5;
                return 0.0;
            });
        };
        Prop19 trigger = attrProp(attr::Strobe, Aggregate19::Any, Cmp19::Gt, 0.5);
        auto r = checkFormula(makeShow(true), noLayout, darkWithin(trigger, 5));
        CHECK(r.verdict.isTrue());
        CHECK_NEAR(r.verdict.margin, 0.02, 1e-12);
        r = checkFormula(makeShow(false), noLayout, darkWithin(trigger, 5));
        CHECK(r.verdict.isFalse());
        CHECK_NEAR(r.verdict.margin, -0.48, 1e-12);
        // Deadline tighter than the actual 3-frame response: violated.
        r = checkFormula(makeShow(true), noLayout, darkWithin(trigger, 2));
        CHECK(r.verdict.isFalse());
        // Trigger never fires: vacuously true, infinite margin.
        auto calm = makeBake19(4, 30, [](int, int, int col) {
            return col == C_DIM ? 0.5 : 0.0;
        });
        r = checkFormula(calm, noLayout, darkWithin(trigger, 5));
        CHECK(r.verdict.isTrue() && r.verdict.margin == kInf);
        auto vac = vacuityCheck(calm, noLayout, darkWithin(trigger, 5));
        CHECK(vac.ok && vac.vacuous && vac.implications == 1);
        CHECK_NEAR(vac.minCoverage, 0.0, 1e-12);
        vac = vacuityCheck(makeShow(true), noLayout, darkWithin(trigger, 5));
        CHECK(vac.ok && !vac.vacuous);
        CHECK_NEAR(vac.minCoverage, 1.0 / 30.0, 1e-12);
        // Trigger at the very end, deadline past trace: pending unknown.
        auto late = makeBake19(4, 30, [](int fr, int, int col) {
            if (col == C_STR) return fr == 28 ? 1.0 : 0.0;
            if (col == C_DIM) return 0.5;
            return 0.0;
        });
        r = checkFormula(late, noLayout, darkWithin(trigger, 5));
        CHECK(r.verdict.truth == Truth19::Unknown);
    }
    // ---- Watchdog + Sustained
    {
        auto bake = makeBake19(4, 60, [](int fr, int, int col) {
            if (col == C_DIM) return (fr >= 20 && fr < 36) ? 0.0 : 1.0;
            return 0.0;
        });
        auto r = checkFormula(bake, noLayout, watchdogLit(10, 0.5));
        CHECK(r.verdict.isFalse());  // 16 dark frames > period 10
        CHECK_NEAR(r.verdict.margin, -0.5, 1e-12);
        r = checkFormula(bake, noLayout, watchdogLit(20, 0.5));
        CHECK(r.verdict.isTrue());
        r = checkFormula(bake, noLayout, sustainedLit(10, 0.5));
        CHECK(r.verdict.isTrue());  // frames 36..59 lit
        CHECK_NEAR(r.verdict.margin, 0.5, 1e-12);
        r = checkFormula(bake, noLayout, sustainedLit(25, 0.5));
        CHECK(r.verdict.isFalse());  // longest lit run is 24
        // Trace shorter than the watchdog period: vacuous.
        auto shortBake = makeBake19(4, 5, [](int, int, int) { return 0.0; });
        r = checkFormula(shortBake, noLayout, watchdogLit(10, 0.5));
        CHECK(r.verdict.isTrue() && r.verdict.margin == kInf);
        // Unknown cells inside a watchdog window: unknown, not false.
        auto nanBake = makeBake19(4, 30, [](int, int, int col) {
            return col == C_DIM ? kNaN : 0.0;
        });
        r = checkFormula(nanBake, noLayout, watchdogLit(10, 0.5));
        CHECK(r.verdict.truth == Truth19::Unknown);
        r = checkFormula(nanBake, noLayout, sustainedLit(5, 0.5));
        CHECK(r.verdict.truth == Truth19::Unknown);
    }
    // ---- diagnosis: critical frame, leaf, witness, vacuity
    {
        auto bake = makeBake19(4, 30, [](int fr, int fx, int col) {
            if (col == C_STR) return (fr == 17 && fx == 2) ? 0.9 : 0.0;
            if (col == C_DIM) return fr == 25 ? 1.0 : 0.4;
            return 0.0;
        });
        Diagnosis19 d = diagnose(bake, noLayout, neverExceeds(attr::Strobe, 0.12));
        CHECK(d.ok && d.verdict.isFalse());
        CHECK(d.criticalFrame == 17);
        CHECK_NEAR(d.leafValue, 0.9, 1e-12);
        CHECK(d.leaf.find("strobe") != std::string::npos);
        CHECK(!d.path.empty());
        d = diagnose(bake, noLayout,
                     eventuallyF(propF(fluxMeanProp(Cmp19::Ge, 0.9))));
        CHECK(d.verdict.isTrue() && d.criticalFrame == 25);
        d = diagnose(bake, noLayout,
                     impliesF(propF(attrProp(attr::Zoom, Aggregate19::All,
                                             Cmp19::Gt, 0.5)),
                              falseF()));
        // Zoom column missing: antecedent unknown, not vacuous-false.
        CHECK(d.verdict.truth == Truth19::Unknown);
        d = diagnose(bake, noLayout,
                     impliesF(propF(fluxMeanProp(Cmp19::Gt, 2.0)), falseF()));
        CHECK(d.verdict.isTrue() && d.vacuous);
        auto check = checkFormula(bake, noLayout, neverExceeds(attr::Strobe, 0.12));
        d = diagnose(bake, noLayout, neverExceeds(attr::Strobe, 0.12));
        CHECK(explainCheck(check, d).find("VIOLATED") != std::string::npos);
    }
    // ---- stats / classification / horizon / validation
    {
        CHECK(formulaStats(fluxCeiling(0.9)).classification ==
              Classification19::Safety);
        CHECK(formulaStats(eventuallyF(trueF())).classification ==
              Classification19::Liveness);
        CHECK(formulaStats(andF({fluxCeiling(0.9), eventuallyF(trueF())}))
                  .classification == Classification19::Mixed);
        CHECK(formulaStats(trueF()).classification ==
              Classification19::Propositional);
        CHECK(formulaStats(notF(eventuallyF(trueF()))).classification ==
              Classification19::Safety);
        CHECK(formulaStats(alwaysF(eventuallyF(trueF(), 0, 5), 0, 10))
                  .horizonFrames == 15);
        CHECK(formulaStats(fluxCeiling(0.9)).horizonFrames == -1);
        CHECK(formulaStats(watchdogLit(10, 0.5)).horizonFrames == -1);
        auto stats = formulaStats(andF({fluxCeiling(0.9), litFloor(0.1)}));
        CHECK(stats.nodes == 5 && stats.temporalDepth == 1);
        CHECK(hasError(validateFormula(alwaysF(trueF(), 5, 2))));
        CHECK(hasError(validateFormula(watchdogF(trueF(), 0))));
        CHECK(hasError(validateFormula(responseF(trueF(), trueF(), -1))));
        CHECK(hasError(validateFormula(
            propF(fixtureProp(9, attr::Dimmer, Cmp19::Le, 1.0)), 4)));
        Formula19 deep = trueF();
        for (int i = 0; i < 40; ++i) deep = notF(deep);
        CHECK(hasError(validateFormula(deep)));
        CHECK(!hasError(validateFormula(fluxCeiling(0.9), 4)));
        // Name round trips.
        Truth19 truth;
        CHECK(truthFromName(truthName(Truth19::Unknown), truth) &&
              truth == Truth19::Unknown);
        Cmp19 cmp;
        CHECK(cmpFromName(cmpName(Cmp19::Ge), cmp) && cmp == Cmp19::Ge);
        Aggregate19 agg;
        CHECK(aggregateFromName(aggregateName(Aggregate19::Mean), agg) &&
              agg == Aggregate19::Mean);
        PropKind19 pk;
        CHECK(propKindFromName(propKindName(PropKind19::LitFraction), pk) &&
              pk == PropKind19::LitFraction);
        FormulaKind19 fk;
        CHECK(formulaKindFromName(formulaKindName(FormulaKind19::Until), fk) &&
              fk == FormulaKind19::Until);
        Severity19 sev;
        CHECK(severityFromName(severityName(Severity19::Critical), sev) &&
              sev == Severity19::Critical);
        CHECK(std::string(classificationName(Classification19::Safety)) ==
              "safety");
    }
    // ---- simplification: reductions + proven equivalence by evaluation
    {
        CHECK(simplifyFormula(notF(notF(fluxCeiling(0.9)))) == fluxCeiling(0.9));
        CHECK(simplifyFormula(andF({trueF(), fluxCeiling(0.9)})) ==
              fluxCeiling(0.9));
        CHECK(simplifyFormula(andF({falseF(), fluxCeiling(0.9)})) == falseF());
        CHECK(simplifyFormula(impliesF(falseF(), fluxCeiling(0.9))) == trueF());
        CHECK(simplifyFormula(notF(alwaysF(propF(fluxMeanProp(Cmp19::Le, 0.9)),
                                          0, 10))) ==
              eventuallyF(notF(propF(fluxMeanProp(Cmp19::Le, 0.9))), 0, 10));
        CHECK(simplifyFormula(alwaysF(alwaysF(trueF(), 2, 3), 1, 4)) ==
              alwaysF(trueF(), 3, 7));
        // Equivalence on a bake with NaNs and an unknown proposition.
        auto bake = makeBake19(6, 40, [](int fr, int fx, int col) {
            if (col == C_DIM)
                return (fx == 5 && fr > 30) ? kNaN
                                            : 0.3 + 0.01 * ((fr * 7 + fx) % 50);
            if (col == C_STR) return (fr % 13 == 0) ? 0.8 : 0.0;
            if (col == C_PAN) return 0.5 + 0.01 * ((fr + fx) % 20);
            return 0.2;
        });
        Formula19 unknown = propF(attrProp(attr::Zoom, Aggregate19::All,
                                           Cmp19::Le, 1.0));
        std::vector<Formula19> formulas = {
            notF(andF({fluxCeiling(0.9), litFloor(0.2)})),
            notF(orF({neverExceeds(attr::Strobe, 0.12), unknown})),
            alwaysF(andF({propF(fluxMeanProp(Cmp19::Le, 0.85)),
                          propF(litProp(0.05, Cmp19::Ge, 0.3))}), 0, 25),
            eventuallyF(orF({propF(fluxMeanProp(Cmp19::Ge, 0.7)),
                             propF(attrProp(attr::Strobe, Aggregate19::Any,
                                            Cmp19::Gt, 0.5))}), 0, 15),
            notF(eventuallyF(propF(fluxMeanProp(Cmp19::Ge, 0.95)), 0, 30)),
            alwaysF(alwaysF(propF(stepProp(attr::Pan, Cmp19::Le, 0.1)), 1, 5),
                    0, 20),
            impliesF(propF(fluxMeanProp(Cmp19::Gt, 0.6)),
                     eventuallyF(propF(fluxMeanProp(Cmp19::Le, 0.4)), 0, 10)),
            notF(impliesF(propF(fluxMeanProp(Cmp19::Gt, 0.6)),
                          propF(fluxMeanProp(Cmp19::Le, 0.4)))),
            andF({trueF(), orF({falseF(), watchdogLit(12, 0.2)}),
                  notF(notF(sustainedLit(4, 0.3)))}),
        };
        for (const auto& f : formulas) {
            Formula19 simplified = simplifyFormula(f);
            auto a = evaluateAll(bake, noLayout, f);
            auto b = evaluateAll(bake, noLayout, simplified);
            CHECK(a.size() == b.size() && !a.empty());
            bool same = a.size() == b.size();
            for (std::size_t i = 0; i < a.size() && same; ++i)
                same = a[i].truth == b[i].truth &&
                       marginEq(a[i].margin, b[i].margin);
            CHECK(same);
            CHECK(formulaStats(simplified).nodes <= formulaStats(f).nodes + 4);
        }
    }
    // ---- templates, presets, audit
    {
        auto presets = propertyPresets();
        CHECK(presets.size() == 5);
        for (const auto& set : presets) {
            CHECK(!set.properties.empty());
            for (const auto& p : set.properties)
                CHECK(!hasError(validateFormula(p.formula, 64)));
        }
        PropertySet19 set;
        CHECK(propertyPresetByName("Broadcast Safe", set));
        CHECK(!propertyPresetByName("No Such Set", set));
        // Calm broadcast-friendly show passes; strobe show fails critical.
        auto calm = makeBake19(16, 120, [](int, int, int col) {
            return col == C_DIM ? 0.6 : 0.0;
        });
        AuditReport19 audit = auditProperties(calm, noLayout, set);
        CHECK(audit.ok && audit.failed == 0 && audit.passed == 5);
        auto wild = makeBake19(16, 120, [](int fr, int, int col) {
            if (col == C_DIM) return fr % 2 ? 1.0 : 0.0;
            if (col == C_STR) return 1.0;
            return 0.0;
        });
        audit = auditProperties(wild, noLayout, set);
        CHECK(audit.ok && audit.failed >= 2 && audit.criticalFailed >= 1);
        CHECK(audit.worstMargin < 0);
        CHECK(explainAudit(audit).find("failed") != std::string::npos);
        // Templates behave as named.
        CHECK(checkFormula(calm, noLayout, litFloor(0.5)).verdict.isTrue());
        CHECK(checkFormula(calm, noLayout, drivenAlways(attr::Dimmer))
                  .verdict.isTrue());
        CHECK(checkFormula(calm, noLayout, eventuallyReaches(attr::Dimmer, 0.5))
                  .verdict.isTrue());
        CHECK(checkFormula(calm, noLayout, alwaysAtLeast(attr::Dimmer, 0.5))
                  .verdict.isTrue());
        CHECK(checkFormula(wild, noLayout, slewLimit(attr::Dimmer, 0.5))
                  .verdict.isFalse());
    }
    // ---- invariant mining, proven by re-checking mined properties
    {
        auto bake = makeBake19(8, 100, [](int fr, int fx, int col) {
            if (col == C_DIM)
                return (fr >= 40 && fr < 55) ? 0.0
                                             : 0.2 + 0.05 * ((fr + fx) % 10);
            if (col == C_PAN) return 0.3 + 0.001 * fr;
            return 0.1;
        });
        MiningReport19 mined = mineInvariants(bake, 0.01);
        CHECK(mined.ok);
        CHECK(mined.bounds.size() == 7);
        CHECK(mined.longestDarkRun == 15);
        CHECK(mined.fluxMax > mined.fluxMin);
        CHECK_NEAR(mined.fluxMin, 0.0, 1e-12);
        bool foundDimmer = false;
        for (const auto& b : mined.bounds) {
            if (b.attr == attr::Dimmer) {
                foundDimmer = true;
                CHECK_NEAR(b.hi, 0.65, 1e-12);
                CHECK_NEAR(b.lo, 0.0, 1e-12);
                CHECK_NEAR(b.drivenFraction, 1.0, 1e-12);
            }
        }
        CHECK(foundDimmer);
        CHECK(!mined.properties.empty());
        for (const auto& p : mined.properties) {
            auto r = checkFormula(bake, noLayout, p.formula);
            CHECK(r.ok && r.verdict.isTrue());
        }
        CHECK(explainMining(mined).find("Mined") != std::string::npos);
        fx9::BakedShow9 empty;
        CHECK(!mineInvariants(empty).ok);
    }
    // ---- implication mining
    {
        // Pan tracks dimmer exactly: high dimmer => high pan, exactly.
        auto bake = makeBake19(4, 100, [](int fr, int, int col) {
            double level = fr < 50 ? 0.2 : 0.9;
            if (col == C_DIM || col == C_PAN) return level;
            return 0.0;
        });
        auto implications = mineImplications(bake, 5, 0.95);
        CHECK(!implications.empty());
        bool foundExact = false;
        for (const auto& imp : implications) {
            CHECK(imp.confidence >= 0.95);
            CHECK(imp.support >= 5);
            if (imp.exact && imp.support >= 50) {
                foundExact = true;
                // Exact mined implications must re-check as true.
                auto r = checkFormula(bake, noLayout, imp.formula);
                CHECK(r.ok && r.verdict.isTrue());
            }
        }
        CHECK(foundExact);
        // Sorted by support descending.
        for (std::size_t i = 1; i < implications.size(); ++i)
            CHECK(implications[i - 1].support >= implications[i].support);
    }
    // ---- counterexample minimisation, proven 1-minimal
    {
        auto bake = makeBake19(8, 60, [](int fr, int fx, int col) {
            if (col == C_STR) return (fr == 37 && fx == 5) ? 0.9 : 0.0;
            if (col == C_DIM) return 0.5;
            return 0.2;
        });
        Formula19 property = neverExceeds(attr::Strobe, 0.12);
        Counterexample19 ce = minimizeCounterexample(bake, noLayout, property);
        CHECK(ce.ok && ce.stillViolates);
        CHECK(ce.originalFrames == 60);
        CHECK(ce.minimizedFrames == 38);  // spike at frame 37 + 1
        CHECK(ce.fixturesKept == std::vector<int>{5});
        CHECK(ce.attrsKept == std::vector<AttributeId>{attr::Strobe});
        CHECK(ce.evaluations > 0 && !ce.budgetExhausted);
        // Brute-force 1-minimality: removing the kept fixture or the
        // kept column must stop the violation.
        fx9::BakedShow9 noFixture = ce.minimized;
        for (int fr = 0; fr < noFixture.frameCount; ++fr)
            for (int col = 0; col < 7; ++col)
                noFixture.frames[static_cast<std::size_t>(
                    (fr * 8 + 5) * 7 + col)] = kNaN;
        CHECK(!checkFormula(noFixture, noLayout, property).verdict.isFalse());
        fx9::BakedShow9 noColumn = ce.minimized;
        for (std::size_t i = static_cast<std::size_t>(C_STR);
             i < noColumn.frames.size(); i += 7)
            noColumn.frames[i] = kNaN;
        CHECK(!checkFormula(noColumn, noLayout, property).verdict.isFalse());
        CHECK(explainCounterexample(ce).find("minimised") !=
              std::string::npos);
        // Non-violating bake: nothing to minimise.
        auto calm = makeBake19(8, 60, [](int, int, int col) {
            return col == C_DIM ? 0.5 : 0.0;
        });
        CHECK(!minimizeCounterexample(calm, noLayout, property).ok);
        // Liveness counterexample keeps the whole trace.
        Formula19 liveness = eventuallyF(propF(fluxMeanProp(Cmp19::Ge, 0.99)));
        Counterexample19 ce2 = minimizeCounterexample(calm, noLayout, liveness);
        CHECK(ce2.ok && ce2.stillViolates);
        CHECK(ce2.minimizedFrames == 60);
    }
    // ---- breaking scale + perturbation robustness
    {
        auto bake = makeBake19(4, 30, [](int, int, int col) {
            return col == C_DIM ? 0.5 : 0.0;
        });
        BreakingScale19 breaking =
            breakingDimmerScale(bake, noLayout, fluxCeiling(0.8), 0.5, 2.0);
        CHECK(breaking.found);
        CHECK(breaking.scaleLo <= 1.6 && breaking.scaleHi >= 1.6);
        CHECK(breaking.scaleHi - breaking.scaleLo <= 1e-3);
        CHECK(!breakingDimmerScale(bake, noLayout, fluxCeiling(0.8), 0.5, 1.2)
                   .found);
        PerturbationReport19 calm =
            perturbationRobustness(bake, noLayout, fluxCeiling(0.8), 0.0, 16, 7);
        CHECK(calm.ok && calm.passFraction == 1.0);
        PerturbationReport19 noisy =
            perturbationRobustness(bake, noLayout, fluxCeiling(0.55), 0.3, 32, 7);
        CHECK(noisy.ok);
        CHECK(noisy.passFraction < 1.0);
        CHECK_NEAR(noisy.passFraction + noisy.failFraction +
                       noisy.unknownFraction,
                   1.0, 1e-12);
        PerturbationReport19 again =
            perturbationRobustness(bake, noLayout, fluxCeiling(0.55), 0.3, 32, 7);
        CHECK(again.passFraction == noisy.passFraction);  // deterministic
        CHECK(!perturbationRobustness(bake, noLayout, fluxCeiling(0.8), 0.1, 0)
                   .ok);
        CHECK(!perturbationRobustness(bake, noLayout, fluxCeiling(0.8), -1, 4)
                   .ok);
    }
    // ---- streaming monitor
    {
        Monitor19 monitor(neverExceeds(attr::Strobe, 0.12), 2, kAttrs);
        CHECK(monitor.valid());
        std::vector<double> frame(2 * 7, 0.0);
        frame[C_DIM] = frame[7 + C_DIM] = 0.5;
        for (int i = 0; i < 3; ++i)
            CHECK(monitor.pushFrame(frame).isTrue());
        frame[C_STR] = 0.9;
        CHECK(monitor.pushFrame(frame).isFalse());
        CHECK(monitor.latched() && monitor.violationFrame() == 3);
        frame[C_STR] = 0.0;
        CHECK(monitor.pushFrame(frame).isFalse());  // stays latched
        monitor.reset();
        CHECK(!monitor.latched() && monitor.framesSeen() == 0);
        CHECK(monitor.pushFrame(frame).isTrue());
        // Wrong frame size is ignored.
        std::vector<double> tiny(3, 0.0);
        CHECK(monitor.pushFrame(tiny).isTrue());
        CHECK(monitor.framesSeen() == 1);
        // Bounded liveness: pending until the deadline passes, then latch.
        Monitor19 bounded(eventuallyF(propF(fluxMeanProp(Cmp19::Ge, 0.9)), 0, 5),
                          2, kAttrs);
        std::vector<double> dark(2 * 7, 0.0);
        for (int i = 0; i < 5; ++i)
            CHECK(bounded.pushFrame(dark).truth == Truth19::Unknown);
        CHECK(!bounded.latched());
        CHECK(bounded.pushFrame(dark).isFalse());
        CHECK(bounded.latched() && bounded.violationFrame() == 5);
        // Overflow cap.
        Monitor19 capped(trueF(), 2, kAttrs, 30.0, {}, 3);
        for (int i = 0; i < 3; ++i) (void)capped.pushFrame(dark);
        CHECK(capped.pushFrame(dark).truth == Truth19::Unknown);
        CHECK(capped.overflowed());
    }
    // ---- text interchange: exact round trip, atomic errors
    {
        Formula19 complex = andF({
            neverExceeds(attr::Strobe, 0.12),
            responseF(propF(attrProp(attr::Strobe, Aggregate19::Any,
                                     Cmp19::Gt, 0.5)),
                      propF(fluxMeanProp(Cmp19::Le, 0.02)), 5),
            watchdogLit(90, 0.1),
            sustainedLit(30, 0.5),
            untilF(propF(stepProp(attr::Pan, Cmp19::Le, 0.1)),
                   propF(litProp(0.05, Cmp19::Ge, 0.75)), 0, 300),
            propF(centroidProp(0, Cmp19::Le, 2.5)),
            propF(fixtureProp(3, attr::CustomBase + 7, Cmp19::Eq, 0.5)),
            nextF(notF(propF(drivenProp(attr::Dimmer, Cmp19::Lt, 0.5)))),
            propF(fluxTotalProp(Cmp19::Le, 100.0)),
        });
        // Eq tolerance non-default must round-trip too.
        Prop19 eqProp = fixtureProp(1, attr::Dimmer, Cmp19::Eq, 0.5);
        eqProp.tolerance = 0.01;
        complex.children.push_back(propF(eqProp));
        std::string text = formulaToText(complex);
        Formula19 parsed;
        std::vector<Issue> issues;
        CHECK(formulaFromText(text, parsed, &issues));
        CHECK(parsed == complex);
        CHECK(formulaToText(parsed) == text);
        // Atomic on error.
        Formula19 sentinel = fluxCeiling(0.5);
        Formula19 out = sentinel;
        CHECK(!formulaFromText("(always 0 -1 (attr dimmer all <= ))", out));
        CHECK(out == sentinel);
        CHECK(!formulaFromText("(bogus 1 2)", out));
        CHECK(out == sentinel);
        CHECK(!formulaFromText("(always 5 2 true)", out));  // invalid window
        CHECK(out == sentinel);
        CHECK(!formulaFromText("", out));
        // Property sets round-trip, including every preset.
        for (const auto& set : propertyPresets()) {
            PropertySet19 back;
            CHECK(propertySetFromText(propertySetToText(set), back));
            CHECK(back == set);
        }
        PropertySet19 sentinelSet;
        sentinelSet.name = "Keep Me";
        PropertySet19 outSet = sentinelSet;
        CHECK(!propertySetFromText("nonsense\n", outSet));
        CHECK(outSet == sentinelSet);
    }
    // ---- suggest / explain (EN + IT, teach bias)
    {
        CHECK(suggestProperties("broadcast tv camera show", 64).presetName ==
              "Broadcast Safe");
        CHECK(suggestProperties("teatro delicato", 32).presetName ==
              "Theatre Calm");
        CHECK(suggestProperties("discoteca energia", 64).presetName ==
              "Club Energy");
        CHECK(suggestProperties("sicurezza strobo", 64).presetName ==
              "Photosafety Guard");
        CHECK(suggestProperties("manutenzione rig", 128).presetName ==
              "Rig Health");
        auto plain = suggestProperties("qualcosa", 32);
        fx2::TeachLog teach;
        for (int i = 0; i < 10; ++i) teach.record(true);
        auto biased = suggestProperties("qualcosa", 32, &teach);
        CHECK(biased.confidence > plain.confidence);
        CHECK(biased.confidence <= 0.95);
        CHECK(!biased.set.properties.empty());
        VacuityReport19 vac;
        vac.ok = true;
        vac.implications = 2;
        vac.vacuousNodes = 1;
        vac.minCoverage = 0.0;
        vac.vacuous = true;
        CHECK(explainVacuity(vac).find("vacuous") != std::string::npos);
    }
    // ---- performance budgets (4x headroom for parallel VM load)
    {
        auto big = makeBake19(256, 1800, [](int fr, int fx, int col) {
            if (col == C_DIM) return 0.4 + 0.3 * std::sin(fr * 0.01 + fx);
            if (col == C_PAN) return 0.5 + 0.001 * ((fr + fx) % 100);
            if (col == C_STR) return (fr % 97 == 0) ? 0.1 : 0.0;
            return 0.3;
        });
        Formula19 property = andF({
            fluxCeiling(0.95),
            neverExceeds(attr::Strobe, 0.12),
            watchdogLit(90, 0.1),
            slewLimit(attr::Pan, 0.2),
            sustainedLit(30, 0.2),
            darkWithin(attrProp(attr::Strobe, Aggregate19::Any, Cmp19::Gt,
                                0.5),
                       5),
        });
        double checkMs = benchMs([&] {
            auto r = checkFormula(big, noLayout, property);
            CHECK(r.ok);
        });
        std::cout << "perf check " << checkMs << " ms (budget "
                  << kPerfBudgetCheckMs << ")\n";
        CHECK(checkMs < 4 * kPerfBudgetCheckMs);
        PropertySet19 set;
        CHECK(propertyPresetByName("Broadcast Safe", set));
        double auditMs = benchMs([&] {
            auto r = auditProperties(big, noLayout, set);
            CHECK(r.ok);
        }, 3);
        std::cout << "perf audit " << auditMs << " ms (budget "
                  << kPerfBudgetAuditMs << ")\n";
        CHECK(auditMs < 4 * kPerfBudgetAuditMs);
        double miningMs = benchMs([&] {
            auto m = mineInvariants(big, 0.01);
            auto imp = mineImplications(big, 5, 0.95);
            CHECK(m.ok);
            (void)imp;
        }, 3);
        std::cout << "perf mining " << miningMs << " ms (budget "
                  << kPerfBudgetMiningMs << ")\n";
        CHECK(miningMs < 4 * kPerfBudgetMiningMs);
        auto spike = makeBake19(64, 300, [](int fr, int fx, int col) {
            if (col == C_STR) return (fr == 200 && fx == 40) ? 0.9 : 0.0;
            if (col == C_DIM) return 0.5;
            return 0.2;
        });
        double minimiseMs = benchMs([&] {
            auto ce = minimizeCounterexample(
                spike, noLayout, neverExceeds(attr::Strobe, 0.12));
            CHECK(ce.ok && ce.stillViolates);
        }, 3);
        std::cout << "perf minimise " << minimiseMs << " ms (budget "
                  << kPerfBudgetMinimiseMs << ")\n";
        CHECK(minimiseMs < 4 * kPerfBudgetMinimiseMs);
        auto medium = makeBake19(128, 900, [](int, int, int col) {
            return col == C_DIM ? 0.5 : 0.0;
        });
        double perturbMs = benchMs([&] {
            auto r = perturbationRobustness(medium, noLayout,
                                            fluxCeiling(0.8), 0.05, 32, 19);
            CHECK(r.ok);
        }, 3);
        std::cout << "perf perturb " << perturbMs << " ms (budget "
                  << kPerfBudgetPerturbMs << ")\n";
        CHECK(perturbMs < 4 * kPerfBudgetPerturbMs);
    }

    std::cout << "fx19: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

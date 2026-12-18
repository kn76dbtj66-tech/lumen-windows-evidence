// LUMEN audio20 — causal inference from observational data: logistic
// propensity scores with overlap/balance diagnostics, IPW (Hajek) and
// nearest-neighbour matching ATE/ATT, doubly-robust AIPW with SE/CI,
// difference-in-differences (2x2 + pre-trend placebo), sharp regression
// discontinuity (local-linear either side), instrumental variables
// (Wald + 2SLS with first-stage F), and synthetic control (simplex
// weights by projected gradient, RMSPE ratio). Distinct from audio17
// Granger/transfer-entropy directionality and audio18/19 association
// tests/posteriors: these estimate an intervention effect under stated
// assumptions. Preview-only; no output is driven by any estimate.
#pragma once
#include <string>
#include <vector>

namespace lumen::audio20 {

using Covariates20 = std::vector<std::vector<double>>;  // n x p, no intercept

struct Propensity20 {
    bool valid = false;
    std::vector<double> scores;        // P(treat=1 | x)
    std::vector<double> coefficients;  // intercept first
    double auc = 0.0;                  // discrimination (0.5 = no confounding signal)
    double minTreated = 0.0, maxTreated = 0.0;
    double minControl = 0.0, maxControl = 0.0;
    double overlapFraction = 0.0;      // share inside common support
};
Propensity20 fitPropensity20(const Covariates20& X,
                             const std::vector<int>& treat);
// Standardised mean differences per covariate; weighted version uses
// IPW weights when scores are supplied.
std::vector<double> standardisedMeanDiffs20(
    const Covariates20& X, const std::vector<int>& treat,
    const std::vector<double>& scores = {});

struct Effect20 {
    bool valid = false;
    double estimate = 0.0;
    double standardError = 0.0;
    double ciLow = 0.0, ciHigh = 0.0;  // 95% Wald
    int nTreated = 0, nControl = 0;
    std::string method;
};

// Naive difference in means (biased under confounding; baseline).
Effect20 naiveEffect20(const std::vector<double>& y,
                       const std::vector<int>& treat);
// Hajek IPW ATE with propensity clipping to [clip, 1-clip].
Effect20 ipwAte20(const std::vector<double>& y, const std::vector<int>& treat,
                  const std::vector<double>& scores, double clip = 0.01);
// 1:1 nearest-neighbour matching on the propensity score (with
// replacement), optional caliper in score units (<=0 = none). ATT.
struct Matching20 {
    Effect20 effect;
    int matched = 0;        // treated units with a match
    double meanDistance = 0.0;
    double maxDistance = 0.0;
};
Matching20 matchingAtt20(const std::vector<double>& y,
                         const std::vector<int>& treat,
                         const std::vector<double>& scores,
                         double caliper = 0.0);
// Augmented IPW: per-arm OLS outcome models + IPW correction of residuals.
Effect20 aipwAte20(const std::vector<double>& y, const std::vector<int>& treat,
                   const Covariates20& X, const std::vector<double>& scores,
                   double clip = 0.01);

// Difference-in-differences from four cell samples.
Effect20 diffInDiff20(const std::vector<double>& treatPre,
                      const std::vector<double>& treatPost,
                      const std::vector<double>& controlPre,
                      const std::vector<double>& controlPost);
// Pre-trend placebo: slope difference between groups over pre periods
// (per-period group means); ~0 supports parallel trends.
double preTrendSlopeDiff20(const std::vector<double>& treatMeans,
                           const std::vector<double>& controlMeans);

// Sharp RDD: local-linear fit either side of the cutoff within bandwidth,
// jump at the cutoff with a heteroskedasticity-naive SE.
struct Rdd20 {
    Effect20 effect;
    double slopeLeft = 0.0, slopeRight = 0.0;
    int nLeft = 0, nRight = 0;
};
Rdd20 regressionDiscontinuity20(const std::vector<double>& running,
                                const std::vector<double>& y, double cutoff,
                                double bandwidth);

// Instrumental variables: single endogenous regressor, single instrument,
// optional exogenous covariates. Wald ratio when the instrument is binary
// is reported alongside 2SLS.
struct Iv20 {
    bool valid = false;
    double estimate = 0.0;       // 2SLS coefficient on the endogenous var
    double standardError = 0.0;
    double firstStageF = 0.0;    // weak-instrument diagnostic
    double firstStageCoef = 0.0;
    double reducedFormCoef = 0.0;
    double waldRatio = 0.0;      // NaN unless binary instrument
    bool weakInstrument = false; // F < 10
};
Iv20 instrumentalVariable20(const std::vector<double>& y,
                            const std::vector<double>& endogenous,
                            const std::vector<double>& instrument,
                            const Covariates20& covariates = {});

// Synthetic control: donor outcomes donors[d][t]; fit simplex weights on
// the pre period, report post-period mean gap and RMSPE ratio.
struct SyntheticControl20 {
    bool valid = false;
    std::vector<double> weights;  // per donor, >=0, sums to 1
    double preRmspe = 0.0, postRmspe = 0.0, rmspeRatio = 0.0;
    double meanPostGap = 0.0;     // treated - synthetic, post average
    std::vector<double> gap;      // per period
};
SyntheticControl20 syntheticControl20(
    const std::vector<double>& treated,
    const std::vector<std::vector<double>>& donors, int prePeriods);

std::string effectJson20(const Effect20& e);
std::string effectExplain20(const Effect20& e);
std::string propensityJson20(const Propensity20& p);
std::string propensityExplain20(const Propensity20& p);
std::string ivJson20(const Iv20& v);
std::string ivExplain20(const Iv20& v);
std::string syntheticControlJson20(const SyntheticControl20& s);
std::string syntheticControlExplain20(const SyntheticControl20& s);

}  // namespace lumen::audio20

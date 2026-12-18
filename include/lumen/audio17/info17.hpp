// LUMEN audio17 — information theory & causality: discrete entropy,
// mutual / conditional information, transfer entropy, KL/JS divergence,
// cross-entropy/perplexity, AIC/BIC model selection, Granger causality.
// Preview statistics on synthetic feature series only; no capture/output.
#pragma once
#include <span>
#include <string>
#include <vector>

namespace lumen::audio17 {

// Shannon entropy in bits of a probability vector (renormalised; entries
// <= 0 ignored). Returns -1 on invalid input.
double discreteEntropy17(std::span<const double> probs);
// KL(p||q) in bits; +inf if q has zero mass where p > 0; -1 invalid.
double klDivergence17(std::span<const double> p, std::span<const double> q);
// Jensen-Shannon divergence in bits, in [0,1]; -1 invalid.
double jsDivergence17(std::span<const double> p, std::span<const double> q);
// Cross-entropy H(p,q) in bits; perplexity = 2^H(p,q). -1 invalid.
double crossEntropy17(std::span<const double> p, std::span<const double> q);
double perplexity17(std::span<const double> p, std::span<const double> q);

struct MiResult17 {
    bool valid = false;
    double miBits = 0.0;
    double entropyXBits = 0.0;
    double entropyYBits = 0.0;
    double jointEntropyBits = 0.0;
    double normalizedMi = 0.0;  // MI / min(Hx,Hy), 0..1
    int bins = 0;
};

// Histogram mutual information (equal-width bins per series).
MiResult17 mutualInformation17(std::span<const double> x,
                               std::span<const double> y, int bins = 16);
std::string miJson17(const MiResult17& r);
std::string miExplain17(const MiResult17& r);

struct TransferEntropyResult17 {
    bool valid = false;
    double teBits = 0.0;  // I(target_t ; source_{t-lag} | target_{t-1})
    int lag = 0;
    int bins = 0;
    int samples = 0;
};

TransferEntropyResult17 transferEntropy17(std::span<const double> source,
                                          std::span<const double> target,
                                          int lag = 1, int bins = 8);
std::string transferEntropyJson17(const TransferEntropyResult17& r);
std::string transferEntropyExplain17(const TransferEntropyResult17& r);

struct ModelSelection17 {
    bool valid = false;
    double aic = 0.0;
    double aicc = 0.0;  // small-sample corrected AIC
    double bic = 0.0;
    int params = 0;
    int samples = 0;
};

// From a maximised log-likelihood, parameter count k and sample size n.
ModelSelection17 modelSelection17(double logLikelihood, int params, int samples);
std::string modelSelectionJson17(const ModelSelection17& r);
std::string modelSelectionExplain17(const ModelSelection17& r);

struct GrangerResult17 {
    bool valid = false;
    double fStatistic = 0.0;
    double rssRestricted = 0.0;    // effect ~ own lags
    double rssUnrestricted = 0.0;  // effect ~ own + cause lags
    double improvement01 = 0.0;    // 1 - rssU/rssR
    int lag = 0;
    int samples = 0;
};

// OLS Granger-causality F statistic (cause -> effect), intercept included.
GrangerResult17 grangerCausality17(std::span<const double> cause,
                                   std::span<const double> effect, int lag = 2);
std::string grangerJson17(const GrangerResult17& r);
std::string grangerExplain17(const GrangerResult17& r);

}  // namespace lumen::audio17

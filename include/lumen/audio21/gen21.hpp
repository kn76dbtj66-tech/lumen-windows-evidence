// LUMEN audio21 — generative models: variational autoencoder (trained by
// Adam on caller data, ELBO/KL), DDPM diffusion schedules + forward/reverse
// maths and exact-score Langevin sampling for a diagonal Gaussian mixture,
// affine-coupling normalizing flows (exact inverse/log-det, NLL training),
// and vector-quantised codebooks (usage/perplexity/commitment loss).
// Complements audio20's deterministic autoencoder: here the latent space is
// probabilistic / the density is exact / generation is by denoising.
// Synthetic/preview only: nothing captures audio, nothing is played out,
// no DMX/network/hardware output. Models train only on caller-supplied
// feature vectors; untrained inits are labelled as such by empty histories.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::audio21 {

using Vec21 = std::vector<double>;
using Matrix21 = std::vector<Vec21>;

// ---- Variational autoencoder ----------------------------------------------
struct VaeEncoding21 {
    Vec21 mu;
    Vec21 logVar;
    bool valid = false;
};

struct Vae21 {
    int inputDim = 0;
    int hidden = 0;
    int latent = 0;
    // Flat parameter vector (encoder W1/b1, mu head, logVar head, decoder
    // W3/b3, W4/b4). Exposed for inspection/serialisation by the caller.
    Vec21 params;
    std::vector<double> lossHistory;   // mean -ELBO per epoch (empty = untrained)
    std::vector<double> reconHistory;  // mean reconstruction MSE per epoch
    std::vector<double> klHistory;     // mean KL(q||p) per epoch
    bool valid = false;

    VaeEncoding21 encode(const Vec21& x) const;
    Vec21 decode(const Vec21& z) const;          // tanh hidden, linear out
    Vec21 reconstruct(const Vec21& x) const;     // decode(mu(x)), deterministic
    double reconMse(const Vec21& x) const;       // NaN on bad input
    double kl(const Vec21& x) const;             // KL(q(z|x)||N(0,I)), NaN bad
    Vec21 samplePrior(std::uint64_t seed) const; // decode(z), z ~ N(0,I)
    Vec21 samplePosterior(const Vec21& x, std::uint64_t seed) const;
};

// Closed-form KL(N(mu, diag(exp(logVar))) || N(0,I)). NaN on size mismatch.
double klGaussian21(const Vec21& mu, const Vec21& logVar);

// Train by full-batch Adam with the reparameterisation trick. Deterministic
// for a given seed. beta weights the KL term (beta-VAE); beta=1 is the ELBO.
Vae21 trainVae21(const Matrix21& data, int latent = 2, int hidden = 16,
                 int epochs = 300, double lr = 0.01, double beta = 1.0,
                 std::uint64_t seed = 21);
std::string vaeJson21(const Vae21& m);
std::string vaeExplain21(const Vae21& m);

// ---- Diffusion (DDPM maths + exact score) ----------------------------------
struct DiffusionSchedule21 {
    std::vector<double> betas;
    std::vector<double> alphas;     // 1 - beta
    std::vector<double> alphaBars;  // cumulative product of alphas
    bool valid = false;
    int steps() const { return static_cast<int>(betas.size()); }
};

DiffusionSchedule21 linearSchedule21(int steps, double betaStart = 1e-4,
                                     double betaEnd = 0.02);
DiffusionSchedule21 cosineSchedule21(int steps, double s = 0.008);
// log(alphaBar / (1 - alphaBar)) at step t; NaN out of range.
double logSnr21(const DiffusionSchedule21& sch, int t);
// Forward process q(x_t|x_0): sqrt(alphaBar) x0 + sqrt(1-alphaBar) eps.
Vec21 qSample21(const Vec21& x0, int t, const Vec21& eps,
                const DiffusionSchedule21& sch);
// x0 estimate implied by an epsilon prediction at step t.
Vec21 predictX0FromEps21(const Vec21& xt, int t, const Vec21& epsPred,
                         const DiffusionSchedule21& sch);
// Posterior q(x_{t-1}|x_t,x_0) mean/variance (t>=1; variance 0 at t=0 mean=x0).
Vec21 diffusionPosteriorMean21(const Vec21& xt, const Vec21& x0, int t,
                               const DiffusionSchedule21& sch);
double diffusionPosteriorVar21(int t, const DiffusionSchedule21& sch);
// Deterministic DDIM step from t to tPrev (< t) given an epsilon prediction.
// This is maths only: the epsilon model is the caller's; none is pretrained.
Vec21 ddimStep21(const Vec21& xt, int t, int tPrev, const Vec21& epsPred,
                 const DiffusionSchedule21& sch);

// Diagonal Gaussian mixture with exact log-density and score (gradient of
// log p(x)) — the analytic stand-in for a learned score network.
struct GaussianMixture21 {
    std::vector<double> weights;  // normalised internally
    Matrix21 means;
    Matrix21 vars;                // diagonal variances, same shape as means
    bool valid = false;
};
GaussianMixture21 makeMixture21(std::vector<double> weights, Matrix21 means,
                                Matrix21 vars);
double mixtureLogDensity21(const GaussianMixture21& mix, const Vec21& x);
Vec21 mixtureScore21(const GaussianMixture21& mix, const Vec21& x);
// Unadjusted Langevin sampling driven by the exact score. Deterministic
// for a given seed. Returns the final sample (empty on invalid input).
Vec21 langevinSample21(const GaussianMixture21& mix, Vec21 x, int steps,
                       double stepSize, std::uint64_t seed = 21);
std::string diffusionJson21(const DiffusionSchedule21& sch);
std::string diffusionExplain21(const DiffusionSchedule21& sch);

// ---- Affine-coupling normalizing flow --------------------------------------
struct FlowForward21 {
    Vec21 y;
    double logDet = 0.0;  // log |det dy/dx|
    bool valid = false;
};

struct AffineFlow21 {
    int dim = 0;
    int layers = 0;
    Vec21 params;  // per layer: s-head (out x (in+1)), t-head, alternating mask
    std::vector<double> nllHistory;  // empty = untrained deterministic init
    bool valid = false;

    FlowForward21 forward(const Vec21& x) const;   // data -> latent
    Vec21 inverse(const Vec21& y) const;           // latent -> data
    double logDensity(const Vec21& x) const;       // exact, NaN on bad input
    Vec21 sample(std::uint64_t seed) const;        // inverse(z), z ~ N(0,I)
};

// Small-scale init (near identity). Honest limit: untrained until
// trainFlow21 fits it; forward/inverse/log-det are exact regardless.
AffineFlow21 makeFlow21(int dim, int layers = 4, std::uint64_t seed = 21);
// Fit by Adam on exact NLL with central-difference gradients. Intended for
// small dims (<= 8) and preview feature clouds, not production density work.
AffineFlow21 trainFlow21(const Matrix21& data, int layers = 4,
                         int epochs = 200, double lr = 0.02,
                         std::uint64_t seed = 21);
std::string flowJson21(const AffineFlow21& f);
std::string flowExplain21(const AffineFlow21& f);

// ---- Vector quantisation ----------------------------------------------------
struct VqResult21 {
    Matrix21 codebook;
    std::vector<int> assignments;  // nearest code per input row
    Matrix21 quantized;            // codebook[assignment] per row
    std::vector<int> usage;        // rows per code
    double distortion = 0.0;       // mean squared distance to assigned code
    double perplexity = 0.0;       // exp(entropy of usage); <= k, =k if uniform
    double commitmentLoss = 0.0;   // mean ||x - sg[code]||^2 (beta=1 form)
    bool valid = false;
};

// Lloyd iterations from a deterministic k-means++-style seeding. This is a
// codebook fit on caller features (neural-codec-style tokenisation preview),
// not a trained VQ-VAE: no encoder/decoder is learned here.
VqResult21 vectorQuantize21(const Matrix21& data, int k, int iters = 100,
                            std::uint64_t seed = 21);
int vqEncode21(const Matrix21& codebook, const Vec21& x);  // -1 on bad input
std::string vqJson21(const VqResult21& r);
std::string vqExplain21(const VqResult21& r);

}  // namespace lumen::audio21

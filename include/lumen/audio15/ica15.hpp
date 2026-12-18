// LUMEN audio15 — PCA / whitening / FastICA, k-means and diagonal GMM over
// feature rows (e.g. per-frame spectral features). Analysis only; component
// renders are previews and cluster labels are suggestions, never output.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::audio15 {

using Matrix15 = std::vector<std::vector<double>>;  // rows = observations

struct PcaResult {
    bool valid = false;
    std::vector<double> mean;             // per-dimension
    std::vector<double> eigenvalues;      // descending, kept components
    std::vector<double> explainedRatio;   // of total variance
    Matrix15 components;                  // kept x dims, unit rows
    Matrix15 projected;                   // observations x kept
    std::string diagnosticsJson;
};

// PCA via covariance + cyclic Jacobi eigendecomposition (exact for the
// small feature dimensions used here). components<=0 keeps all dims.
PcaResult pca(const Matrix15& data, int components = 0);

// ZCA-style whitening in PCA space: projected / sqrt(eigenvalue + eps).
// Output covariance is ~identity. Returns empty on invalid input.
Matrix15 whiten(const Matrix15& data, double eps = 1e-10);

struct IcaResult {
    bool valid = false;
    Matrix15 sources;    // observations x components (unit variance)
    Matrix15 mixing;     // dims x components: data ~= mean + sources*mixing^T
    Matrix15 unmixing;   // components x dims (applied to centred data)
    std::vector<double> mean;
    int iterations = 0;
    double convergence = 0.0;  // max |diag(W W_old^T)| deviation from 1
    std::string diagnosticsJson;
};

// Symmetric FastICA (tanh contrast) on PCA-whitened data. Recovers
// non-Gaussian independent sources up to order/sign/scale. Deterministic
// for a given seed. components must be <= dims.
IcaResult fastIca(const Matrix15& data, int components, int maxIter = 200,
                  std::uint32_t seed = 0x1CA15u);

struct KMeansResult {
    bool valid = false;
    std::vector<int> labels;
    Matrix15 centroids;          // k x dims
    double inertia = 0.0;        // sum of squared distances to centroid
    double meanSilhouette = 0.0; // -1..1, sampled if many rows
    int iterations = 0;
    std::string diagnosticsJson;
};

// Lloyd's algorithm with deterministic k-means++ seeding; empty clusters
// are reseeded at the farthest point. Deterministic for a given seed.
KMeansResult kmeans(const Matrix15& data, int k, int maxIter = 100,
                    std::uint32_t seed = 0xC1057u);

struct GmmResult {
    bool valid = false;
    std::vector<double> weights;   // sum to 1
    Matrix15 means;                // k x dims
    Matrix15 variances;            // k x dims, diagonal, floored
    std::vector<int> labels;       // MAP component per row
    std::vector<double> logLikelihoodHistory;  // non-decreasing (EM)
    std::string diagnosticsJson;
};

// Diagonal-covariance Gaussian mixture by EM, initialised from k-means.
// Variance floor keeps degenerate (constant-feature) clusters finite.
GmmResult gmm(const Matrix15& data, int k, int maxIter = 100,
              std::uint32_t seed = 0x6A15u);

std::string explainPca(const PcaResult& r);
std::string explainIca(const IcaResult& r);
std::string explainKMeans(const KMeansResult& r);
std::string explainGmm(const GmmResult& r);

}  // namespace lumen::audio15

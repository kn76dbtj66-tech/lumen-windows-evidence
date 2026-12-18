// LUMEN audio14 — STFT + non-negative matrix factorisation (NMF).
// Dependency-free C++20; own radix-2 FFT. Separation renders are preview
// buffers (original phase reused); nothing is output anywhere.
#pragma once
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace lumen::audio14 {

struct Spectrogram {
    bool valid = false;
    int sampleRate = 0;
    int fftSize = 0;
    int hop = 0;
    std::size_t numSamples = 0;
    // [frame][bin], bins 0..fftSize/2. Magnitude is raw |FFT| of the
    // Hann-windowed frame (istft divides the window sum back out).
    std::vector<std::vector<double>> magnitude;
    std::vector<std::vector<double>> phase;
    std::size_t frames() const { return magnitude.size(); }
    std::size_t bins() const { return magnitude.empty() ? 0 : magnitude[0].size(); }
};

// Hann STFT, zero-padded tail frame. fftSize power of two [128,8192],
// hop clamped [1, fftSize].
Spectrogram stft(std::span<const float> x, int sampleRate,
                 int fftSize = 1024, int hop = 512);

// Overlap-add inverse using the supplied magnitude with `phase`
// ([frame][bin], same shape). Output length = spec.numSamples.
std::vector<float> istft(const Spectrogram& spec,
                         const std::vector<std::vector<double>>& magnitude);

struct NmfResult {
    bool valid = false;
    int components = 0;
    int iterations = 0;
    std::vector<std::vector<double>> W;  // [bin][k] spectral templates
    std::vector<std::vector<double>> H;  // [k][frame] activations
    std::vector<double> relativeError;   // ||V-WH||_F/||V||_F per iteration
    double finalRelativeError = 0.0;
};

// Frobenius NMF by Lee-Seung multiplicative updates on V[frame][bin]
// (non-negative; negatives clamped to 0). Deterministic seeded init;
// W columns normalised to unit L2 each iteration (scale folded into H).
// Error history is non-increasing up to float rounding.
NmfResult nmfDecompose(const std::vector<std::vector<double>>& V,
                       int components, int iterations = 100,
                       unsigned seed = 12345u);

// Reconstructed magnitude WH in [frame][bin] layout.
std::vector<std::vector<double>> nmfReconstruct(const NmfResult& r);

// Wiener-style soft mask for one component: V * (w_k h_k)/(WH+eps),
// returned as a masked magnitude in [frame][bin] layout.
std::vector<std::vector<double>> nmfComponentMagnitude(
    const std::vector<std::vector<double>>& V, const NmfResult& r,
    int component);

// Preview render of one NMF component (masked magnitude + original
// phase through istft). Empty on shape mismatch.
std::vector<float> nmfRenderComponent(const Spectrogram& spec,
                                      const NmfResult& r, int component);

// Energy share of each component: sum(w_k h_k)/sum(WH), sums to 1.
std::vector<double> nmfComponentShares(const NmfResult& r);

// Hoyer sparsity of a non-negative vector in [0,1] (1 = one-hot).
double hoyerSparsity(std::span<const double> v);

std::string nmfToJson(const NmfResult& r);
std::string explainNmf(const NmfResult& r);

}  // namespace lumen::audio14

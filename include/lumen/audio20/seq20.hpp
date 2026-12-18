// LUMEN audio20 — deep sequence models (forward inference + a small
// trainable autoencoder): scaled dot-product / multi-head self-attention
// with causal masking, sinusoidal positional encoding, a pre-norm
// transformer encoder block, GRU and LSTM cells, dilated 1-D convolution
// with pooling, attention pooling, and an MLP autoencoder trained by
// full-batch Adam. Distinct from audio19's one-hidden-layer MLP classifier
// and audio13/15 FIR/SOS filters (learned multi-channel conv here).
// Preview-only; nothing captures audio or drives output.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::audio20 {

using Matrix20 = std::vector<std::vector<double>>;  // rows x cols

Matrix20 matMul20(const Matrix20& A, const Matrix20& B);
Matrix20 transpose20(const Matrix20& A);
std::vector<double> softmax20(const std::vector<double>& z);
double gelu20(double x);
Matrix20 layerNorm20(const Matrix20& X, double eps = 1e-5);
Matrix20 positionalEncoding20(int length, int dim);
// Deterministic Xavier-uniform weight matrix (rows x cols).
Matrix20 xavier20(int rows, int cols, std::uint32_t seed);

struct Attention20 {
    bool valid = false;
    Matrix20 output;   // seqQ x dV
    Matrix20 weights;  // seqQ x seqK, rows sum to 1
};
// softmax(Q K^T / sqrt(dK)) V; causal masks key j > query i.
Attention20 scaledDotAttention20(const Matrix20& Q, const Matrix20& K,
                                 const Matrix20& V, bool causal = false);

struct MultiHeadAttention20 {
    bool valid = false;
    int dim = 0, heads = 0;
    Matrix20 Wq, Wk, Wv, Wo;  // dim x dim
    Attention20 forward(const Matrix20& X, bool causal = false) const;
};
MultiHeadAttention20 initMultiHead20(int dim, int heads, std::uint32_t seed = 1);

// Pre-norm transformer encoder block: x += Attn(LN(x)); x += FFN(LN(x)),
// FFN = GELU(x W1 + b1) W2 + b2.
struct TransformerBlock20 {
    bool valid = false;
    int dim = 0, hidden = 0;
    MultiHeadAttention20 attn;
    Matrix20 W1, W2;
    std::vector<double> b1, b2;
    Matrix20 forward(const Matrix20& X, bool causal = false) const;
};
TransformerBlock20 initTransformerBlock20(int dim, int heads, int hidden,
                                          std::uint32_t seed = 1);

// Attention pooling with a learned-style query vector.
struct AttentionPool20 {
    bool valid = false;
    std::vector<double> weights;  // per time step, sums to 1
    std::vector<double> pooled;
    double entropy = 0.0;         // nats; log T = uniform
    int focusIndex = -1;          // argmax weight
};
AttentionPool20 attentionPool20(const Matrix20& X,
                                const std::vector<double>& query);

// GRU: z=sigmoid(Wz x+Uz h), r=sigmoid(Wr x+Ur h),
// n=tanh(Wn x + r*(Un h)), h'=(1-z)n + z h. Biases included.
struct Gru20 {
    bool valid = false;
    int inputDim = 0, hiddenDim = 0;
    Matrix20 Wz, Wr, Wn, Uz, Ur, Un;
    std::vector<double> bz, br, bn;
    std::vector<double> step(const std::vector<double>& x,
                             const std::vector<double>& h) const;
    Matrix20 sequence(const Matrix20& X) const;  // hidden state per step
};
Gru20 initGru20(int inputDim, int hiddenDim, std::uint32_t seed = 1);

// LSTM: i/f/o sigmoid gates, g tanh candidate, c'=f c + i g, h'=o tanh(c').
// Forget bias initialised to 1.
struct Lstm20 {
    bool valid = false;
    int inputDim = 0, hiddenDim = 0;
    Matrix20 Wi, Wf, Wo, Wg, Ui, Uf, Uo, Ug;
    std::vector<double> bi, bf, bo, bg;
    struct State { std::vector<double> h, c; };
    State step(const std::vector<double>& x, const State& s) const;
    Matrix20 sequence(const Matrix20& X) const;  // h per step
};
Lstm20 initLstm20(int inputDim, int hiddenDim, std::uint32_t seed = 1);

// Multi-channel 1-D convolution over channels x time, optional dilation
// and zero "same" padding, optional ReLU.
struct Conv1d20 {
    bool valid = false;
    int inChannels = 0, outChannels = 0, kernel = 0, dilation = 1;
    // weights[out][in][tap]
    std::vector<std::vector<std::vector<double>>> weights;
    std::vector<double> bias;
    std::vector<std::vector<double>> forward(
        const std::vector<std::vector<double>>& x, bool samePadding = true,
        bool relu = true) const;
};
Conv1d20 initConv1d20(int inChannels, int outChannels, int kernel,
                      int dilation = 1, std::uint32_t seed = 1);
std::vector<std::vector<double>> maxPool1d20(
    const std::vector<std::vector<double>>& x, int pool, int stride = 0);
std::vector<double> globalAveragePool20(
    const std::vector<std::vector<double>>& x);
int receptiveField20(int kernel, int dilation, int layers);

// MLP autoencoder: tanh hidden encoder to a linear bottleneck, tanh hidden
// decoder to linear output. Trained by full-batch Adam on MSE.
struct Autoencoder20 {
    bool valid = false;
    int inputDim = 0, hiddenDim = 0, latentDim = 0;
    Matrix20 W1, W2, W3, W4;  // in->hid, hid->lat, lat->hid, hid->in
    std::vector<double> b1, b2, b3, b4;
    double initialMse = 0.0, finalMse = 0.0;
    std::vector<double> encode(const std::vector<double>& x) const;
    std::vector<double> decode(const std::vector<double>& z) const;
    std::vector<double> reconstruct(const std::vector<double>& x) const;
    double reconstructionMse(const Matrix20& X) const;
    std::vector<double> perSampleMse(const Matrix20& X) const;
};
Autoencoder20 trainAutoencoder20(const Matrix20& X, int hiddenDim,
                                 int latentDim, int epochs = 300,
                                 double lr = 0.01, std::uint32_t seed = 1);

std::string attentionJson20(const Attention20& a);
std::string attentionExplain20(const Attention20& a);
std::string autoencoderJson20(const Autoencoder20& a);
std::string autoencoderExplain20(const Autoencoder20& a);

}  // namespace lumen::audio20

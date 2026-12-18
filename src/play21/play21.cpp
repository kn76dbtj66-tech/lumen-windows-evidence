// LUMEN play21 implementation. Pure functions / value state, demo-mode safe.
#include "lumen/play21/play21.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numeric>
#include <queue>
#include <set>
#include <utility>

namespace lumen::play21 {
namespace {

bool finite(double v) { return std::isfinite(v); }
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kPi = 3.14159265358979323846264338327950288;

std::string fmt(double v, int prec = 3) {
    if (std::isinf(v)) return v > 0 ? "inf" : "-inf";
    if (std::isnan(v)) return "nan";
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", prec, v);
    return buf;
}
std::string cueFmt(double n) {
    if (std::abs(n - std::round(n)) < 1e-9)
        return std::to_string(static_cast<long long>(std::round(n)));
    return fmt(n, 2);
}
std::string joinWarnings(const std::vector<std::string>& w) {
    std::string s;
    for (auto& x : w) s += " warn[" + x + "]";
    return s;
}
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
char foldAscii(char c) {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

// splitmix64 finaliser / FNV-1a: deterministic across platforms/runs.
std::uint64_t splitmix64(std::uint64_t z) {
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}
std::uint64_t hashKey(const std::string& key) {
    std::uint64_t h = 1469598103934665603ULL;  // FNV offset basis
    for (unsigned char c : key) {
        h ^= c;
        h *= 1099511628211ULL;  // FNV prime
    }
    return splitmix64(h + 0x9e3779b97f4a7c15ULL);
}

std::string validateSeq(const Sequence& seq) {
    if (seq.cues.empty()) return "empty sequence";
    std::set<double> seen;
    for (const Cue& cue : seq.cues) {
        if (!finite(cue.number)) return "non-finite cue number";
        if (!seen.insert(cue.number).second)
            return "duplicate cue number " + cueFmt(cue.number);
        for (const auto& [p, v] : cue.values) {
            (void)p;
            if (!finite(v.value)) return "non-finite stored value";
        }
    }
    return {};
}

std::vector<ValueMap> settledStates(const Sequence& seq) {
    std::vector<ValueMap> out;
    out.reserve(seq.cues.size());
    for (std::size_t i = 0; i < seq.cues.size(); ++i)
        out.push_back(seq.trackedValues(i));
    return out;
}

// Mean settled intensity per cue; absent intensity counts as 0 over
// the union of intensity params, with an all-parameter fallback
// (warned) when the stack stores no intensity at all.
std::vector<double> meanIntensityTrace(const Sequence& seq,
                                       std::vector<std::string>& warnings) {
    auto states = settledStates(seq);
    std::set<ParamId> intensityParams, allParams;
    for (auto& st : states)
        for (auto& [p, v] : st) {
            allParams.insert(p);
            if (v.cls == AttrClass::Intensity) intensityParams.insert(p);
        }
    const std::set<ParamId>* params = &intensityParams;
    if (intensityParams.empty()) {
        params = &allParams;
        warnings.push_back("no intensity parameters; using all parameters");
    }
    std::vector<double> trace;
    trace.reserve(states.size());
    for (auto& st : states) {
        if (params->empty()) {
            trace.push_back(0.0);
            continue;
        }
        double sum = 0.0;
        for (ParamId p : *params) {
            auto it = st.find(p);
            if (it != st.end()) sum += clamp01(it->second.value);
        }
        trace.push_back(sum / static_cast<double>(params->size()));
    }
    return trace;
}

bool isPowerOfTwo(std::size_t v) { return v >= 2 && (v & (v - 1)) == 0; }

// In-place iterative radix-2 DFT. inverse=true flips the exponent
// sign and applies the 1/N scale. Size must be a power of two >= 2.
void fftInPlace(std::vector<double>& re, std::vector<double>& im,
                bool inverse) {
    const std::size_t n = re.size();
    for (std::size_t i = 1, j = 0; i < n; ++i) {
        std::size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            std::swap(re[i], re[j]);
            std::swap(im[i], im[j]);
        }
    }
    for (std::size_t len = 2; len <= n; len <<= 1) {
        double ang = 2.0 * kPi / static_cast<double>(len);
        if (!inverse) ang = -ang;
        double wlenRe = std::cos(ang), wlenIm = std::sin(ang);
        for (std::size_t i = 0; i < n; i += len) {
            double wRe = 1.0, wIm = 0.0;
            for (std::size_t k = 0; k < len / 2; ++k) {
                std::size_t u = i + k, v = i + k + len / 2;
                double vRe = re[v] * wRe - im[v] * wIm;
                double vIm = re[v] * wIm + im[v] * wRe;
                re[v] = re[u] - vRe;
                im[v] = im[u] - vIm;
                re[u] += vRe;
                im[u] += vIm;
                double nextRe = wRe * wlenRe - wIm * wlenIm;
                wIm = wRe * wlenIm + wIm * wlenRe;
                wRe = nextRe;
            }
        }
    }
    if (inverse) {
        double scale = 1.0 / static_cast<double>(n);
        for (std::size_t i = 0; i < n; ++i) {
            re[i] *= scale;
            im[i] *= scale;
        }
    }
}

}  // namespace

// --------------------------------------------------------------------- FFT
std::string FftReport::describe() const {
    if (!valid) return "fft invalid: " + error;
    return "fft n=" + std::to_string(n) + " size=" +
           std::to_string(fftSize) + (padded ? " padded" : "") +
           " dominant=" +
           (dominantFrequency < 0 ? std::string("none")
                                  : fmt(dominantFrequency) + "Hz") +
           " centroid=" +
           (spectralCentroid < 0 ? std::string("none")
                                 : fmt(spectralCentroid) + "Hz") +
           " dc=" + fmt(dcMagnitude) + joinWarnings(warnings);
}

FftReport analyzeFft(const std::vector<double>& series,
                     const FftOptions& opts) {
    FftReport r;
    auto fail = [&](std::string e) {
        r.error = std::move(e);
        return r;
    };
    if (series.size() < 2) return fail("need at least 2 samples");
    if (series.size() > (std::size_t{1} << 20))
        return fail("series longer than 2^20 samples");
    if (!finite(opts.sampleRate) || opts.sampleRate <= 0.0)
        return fail("sampleRate must be positive and finite");
    if (opts.topBins < 0 || opts.topBins > 1024)
        return fail("topBins must be in [0,1024]");
    for (double v : series)
        if (!finite(v)) return fail("non-finite sample");

    r.n = static_cast<int>(series.size());
    std::size_t size = 2;
    while (size < series.size()) size <<= 1;
    if (size != series.size() && !opts.zeroPadToPowerOfTwo)
        return fail("length is not a power of two and zero-padding is off");
    r.fftSize = static_cast<int>(size);
    r.padded = size != series.size();
    r.sampleRate = opts.sampleRate;
    if (r.padded)
        r.warnings.push_back(
            "zero-padded to " + std::to_string(size) +
            "; padding interpolates bins, it adds no resolution");

    double mean = 0.0;
    for (double v : series) mean += v;
    mean /= static_cast<double>(r.n);
    r.mean = mean;

    std::vector<double> re(size, 0.0), im(size, 0.0);
    double timePower = 0.0;
    for (std::size_t i = 0; i < series.size(); ++i) {
        double v = series[i] - (opts.removeMean ? mean : 0.0);
        re[i] = v;
        timePower += v * v;
    }
    r.timePower = timePower / static_cast<double>(r.n);
    fftInPlace(re, im, false);
    r.spectrumReal = re;
    r.spectrumImag = im;

    double parseval = 0.0;
    for (std::size_t k = 0; k < size; ++k)
        parseval += re[k] * re[k] + im[k] * im[k];
    r.parsevalPower =
        parseval / (static_cast<double>(size) * static_cast<double>(r.n));
    r.dcMagnitude = std::hypot(re[0], im[0]) / static_cast<double>(r.n);

    double centroidNum = 0.0, centroidDen = 0.0;
    for (std::size_t k = 0; k <= size / 2; ++k) {
        SpectralBin b;
        b.bin = static_cast<int>(k);
        b.frequency = static_cast<double>(k) * opts.sampleRate /
                      static_cast<double>(size);
        b.magnitude =
            std::hypot(re[k], im[k]) / static_cast<double>(r.n);
        b.power = b.magnitude * b.magnitude;
        b.phase = std::atan2(im[k], re[k]);
        r.bins.push_back(b);
        if (k > 0) {
            centroidNum += b.frequency * b.power;
            centroidDen += b.power;
            if (b.magnitude > r.dominantMagnitude) {
                r.dominantMagnitude = b.magnitude;
                r.dominantFrequency = b.frequency;
            }
        }
    }
    if (centroidDen > 0.0) {
        r.spectralCentroid = centroidNum / centroidDen;
    } else {
        r.dominantFrequency = -1.0;
        r.warnings.push_back("no non-DC power; dominant/centroid undefined");
    }
    std::vector<SpectralBin> nonDc(r.bins.begin() + 1, r.bins.end());
    std::sort(nonDc.begin(), nonDc.end(),
              [](const SpectralBin& a, const SpectralBin& b) {
                  if (a.magnitude != b.magnitude)
                      return a.magnitude > b.magnitude;
                  return a.bin < b.bin;
              });
    if (static_cast<int>(nonDc.size()) > opts.topBins)
        nonDc.resize(static_cast<std::size_t>(opts.topBins));
    r.topNonDc = std::move(nonDc);
    r.valid = true;
    return r;
}

std::string InverseFftReport::describe() const {
    if (!valid) return "inverse-fft invalid: " + error;
    return "inverse-fft n=" + std::to_string(values.size()) +
           " maxImagResidual=" + fmt(maxImagResidual, 6) +
           joinWarnings(warnings);
}

InverseFftReport inverseFft(const std::vector<double>& real,
                            const std::vector<double>& imag) {
    InverseFftReport r;
    auto fail = [&](std::string e) {
        r.error = std::move(e);
        return r;
    };
    if (real.size() != imag.size()) return fail("real/imag size mismatch");
    if (!isPowerOfTwo(real.size()))
        return fail("length must be a power of two >= 2");
    if (real.size() > (std::size_t{1} << 20))
        return fail("length longer than 2^20");
    for (std::size_t i = 0; i < real.size(); ++i)
        if (!finite(real[i]) || !finite(imag[i]))
            return fail("non-finite spectrum value");
    std::vector<double> re = real, im = imag;
    fftInPlace(re, im, true);
    r.values = re;
    for (double v : im) r.maxImagResidual = std::max(r.maxImagResidual,
                                                      std::abs(v));
    if (r.maxImagResidual > 1e-9)
        r.warnings.push_back(
            "spectrum is not Hermitian; imaginary residual kept in "
            "maxImagResidual, values hold the real part only");
    r.valid = true;
    return r;
}

std::string CueSpectrumReport::describe() const {
    if (!valid) return "cue-spectrum invalid: " + error;
    return "cue-spectrum cues=" + std::to_string(trace.size()) + " " +
           model.describe() + joinWarnings(warnings);
}

CueSpectrumReport analyzeCueSpectrum(const Sequence& seq,
                                     const FftOptions& opts) {
    CueSpectrumReport r;
    if (std::string e = validateSeq(seq); !e.empty()) {
        r.error = e;
        return r;
    }
    for (const Cue& c : seq.cues) r.cueNumbers.push_back(c.number);
    r.trace = meanIntensityTrace(seq, r.warnings);
    FftOptions o = opts;
    o.sampleRate = 1.0;  // cycles per cue, by definition of the wrapper
    r.model = analyzeFft(r.trace, o);
    if (!r.model.valid) {
        r.error = r.model.error;
        return r;
    }
    r.valid = true;
    return r;
}

// ------------------------------------------------------------ decision tree
namespace {

double impurityOf(int positives, int samples, SplitCriterion crit) {
    if (samples <= 0) return 0.0;
    double p = static_cast<double>(positives) / samples;
    if (crit == SplitCriterion::Gini) return 2.0 * p * (1.0 - p);
    if (p <= 0.0 || p >= 1.0) return 0.0;
    return -p * std::log2(p) - (1.0 - p) * std::log2(1.0 - p);
}

struct TreeBuilder {
    const std::vector<std::vector<double>>& x;
    const std::vector<int>& y;
    const DecisionTreeOptions& opts;
    DecisionTreeReport& report;
    std::vector<double> importanceRaw;

    int build(std::vector<int> idx, int depth) {
        int id = static_cast<int>(report.nodes.size());
        report.nodes.push_back(TreeNode{});
        int positives = 0;
        for (int i : idx) positives += y[static_cast<std::size_t>(i)];
        TreeNode node;
        node.id = id;
        node.depth = depth;
        node.samples = static_cast<int>(idx.size());
        node.positives = positives;
        node.probability =
            idx.empty() ? 0.0
                        : static_cast<double>(positives) /
                              static_cast<double>(idx.size());
        node.impurity = impurityOf(positives, node.samples, opts.criterion);
        report.depth = std::max(report.depth, depth);

        bool pure = positives == 0 || positives == node.samples;
        if (!pure && depth < opts.maxDepth &&
            node.samples >= opts.minSamplesSplit &&
            node.samples >= 2 * opts.minSamplesLeaf) {
            double bestGain = -1.0;
            int bestFeature = -1;
            double bestThreshold = 0.0;
            const int d = report.featureCount;
            std::vector<std::pair<double, int>> sorted;
            sorted.reserve(idx.size());
            for (int f = 0; f < d; ++f) {
                sorted.clear();
                for (int i : idx)
                    sorted.emplace_back(
                        x[static_cast<std::size_t>(i)]
                         [static_cast<std::size_t>(f)],
                        y[static_cast<std::size_t>(i)]);
                std::sort(sorted.begin(), sorted.end(),
                          [](const auto& a, const auto& b) {
                              return a.first < b.first;
                          });
                int leftPos = 0;
                for (std::size_t s = 0; s + 1 < sorted.size(); ++s) {
                    leftPos += sorted[s].second;
                    if (sorted[s].first == sorted[s + 1].first) continue;
                    int leftN = static_cast<int>(s) + 1;
                    int rightN = node.samples - leftN;
                    if (leftN < opts.minSamplesLeaf ||
                        rightN < opts.minSamplesLeaf)
                        continue;
                    double childImp =
                        (leftN * impurityOf(leftPos, leftN, opts.criterion) +
                         rightN * impurityOf(positives - leftPos, rightN,
                                             opts.criterion)) /
                        node.samples;
                    double gain = node.impurity - childImp;
                    if (gain > bestGain + 1e-12) {
                        bestGain = gain;
                        bestFeature = f;
                        bestThreshold =
                            0.5 * (sorted[s].first + sorted[s + 1].first);
                    }
                }
            }
            if (bestFeature >= 0 &&
                bestGain > opts.minImpurityDecrease &&
                bestGain > 1e-12) {
                std::vector<int> leftIdx, rightIdx;
                for (int i : idx) {
                    double v = x[static_cast<std::size_t>(i)]
                                [static_cast<std::size_t>(bestFeature)];
                    (v <= bestThreshold ? leftIdx : rightIdx).push_back(i);
                }
                if (!leftIdx.empty() && !rightIdx.empty()) {
                    node.leaf = false;
                    node.feature = bestFeature;
                    node.threshold = bestThreshold;
                    node.gain = bestGain;
                    importanceRaw[static_cast<std::size_t>(bestFeature)] +=
                        static_cast<double>(node.samples) /
                        static_cast<double>(report.n) * bestGain;
                    report.nodes[static_cast<std::size_t>(id)] = node;
                    int left = build(std::move(leftIdx), depth + 1);
                    int right = build(std::move(rightIdx), depth + 1);
                    report.nodes[static_cast<std::size_t>(id)].left = left;
                    report.nodes[static_cast<std::size_t>(id)].right = right;
                    return id;
                }
            }
        }
        report.nodes[static_cast<std::size_t>(id)] = node;
        ++report.leafCount;
        return id;
    }
};

}  // namespace

std::string DecisionTreeReport::describe() const {
    if (!valid) return "decision-tree invalid: " + error;
    return "decision-tree n=" + std::to_string(n) + " d=" +
           std::to_string(featureCount) + " leaves=" +
           std::to_string(leafCount) + " depth=" + std::to_string(depth) +
           " accuracy=" + fmt(accuracy) + joinWarnings(warnings);
}

std::string DecisionTreeReport::rules(
    const std::vector<std::string>& featureNames) const {
    if (!valid) return "decision-tree invalid: " + error;
    if (!featureNames.empty() &&
        static_cast<int>(featureNames.size()) != featureCount)
        return "decision-tree rules: featureNames size mismatch";
    auto name = [&](int f) {
        return featureNames.empty()
                   ? "x" + std::to_string(f)
                   : featureNames[static_cast<std::size_t>(f)];
    };
    std::string out;
    // Iterative pre-order walk (depth is capped, but stay iterative).
    struct Frame {
        int id;
        std::string prefix;
    };
    std::vector<Frame> stack{{0, ""}};
    while (!stack.empty()) {
        Frame fr = std::move(stack.back());
        stack.pop_back();
        const TreeNode& node = nodes[static_cast<std::size_t>(fr.id)];
        std::string indent(static_cast<std::size_t>(node.depth) * 2, ' ');
        if (node.leaf) {
            out += indent + fr.prefix + "p=" + fmt(node.probability) +
                   " (n=" + std::to_string(node.samples) + ", pos=" +
                   std::to_string(node.positives) + ")\n";
        } else {
            out += indent + fr.prefix + name(node.feature) + " <= " +
                   fmt(node.threshold, 4) + " ?\n";
            stack.push_back({node.right, "else: "});
            stack.push_back({node.left, "if: "});
        }
    }
    return out;
}

DecisionTreeReport fitDecisionTree(
    const std::vector<std::vector<double>>& features,
    const std::vector<int>& labels, const DecisionTreeOptions& opts) {
    DecisionTreeReport r;
    auto fail = [&](std::string e) {
        r.error = std::move(e);
        return r;
    };
    if (features.empty()) return fail("no training rows");
    if (features.size() != labels.size())
        return fail("features/labels size mismatch");
    if (features.size() > 200000) return fail("more than 200000 rows");
    std::size_t d = features.front().size();
    if (d == 0 || d > 64) return fail("feature count must be in [1,64]");
    if (features.size() * d > 4000000) return fail("n*d exceeds 4e6");
    if (opts.maxDepth < 0 || opts.maxDepth > 32)
        return fail("maxDepth must be in [0,32]");
    if (opts.minSamplesSplit < 2) return fail("minSamplesSplit must be >= 2");
    if (opts.minSamplesLeaf < 1) return fail("minSamplesLeaf must be >= 1");
    if (!finite(opts.minImpurityDecrease) || opts.minImpurityDecrease < 0.0)
        return fail("minImpurityDecrease must be finite and >= 0");
    int positives = 0;
    for (std::size_t i = 0; i < features.size(); ++i) {
        if (features[i].size() != d) return fail("ragged feature rows");
        for (double v : features[i])
            if (!finite(v)) return fail("non-finite feature value");
        if (labels[i] != 0 && labels[i] != 1)
            return fail("labels must be 0 or 1");
        positives += labels[i];
    }
    r.n = static_cast<int>(features.size());
    r.featureCount = static_cast<int>(d);
    r.positives = positives;
    if (positives == 0 || positives == r.n)
        r.warnings.push_back(
            "single-class training set; tree is one leaf");

    TreeBuilder builder{features, labels, opts, r,
                        std::vector<double>(d, 0.0)};
    std::vector<int> all(static_cast<std::size_t>(r.n));
    std::iota(all.begin(), all.end(), 0);
    builder.build(std::move(all), 0);

    double impSum = 0.0;
    for (double v : builder.importanceRaw) impSum += v;
    r.featureImportance.assign(d, 0.0);
    if (impSum > 0.0)
        for (std::size_t f = 0; f < d; ++f)
            r.featureImportance[f] = builder.importanceRaw[f] / impSum;

    r.probabilities.reserve(features.size());
    r.predicted.reserve(features.size());
    int correct = 0;
    for (std::size_t i = 0; i < features.size(); ++i) {
        double p = predictDecisionTreeProbability(r, features[i]);
        int pred = p >= 0.5 ? 1 : 0;
        r.probabilities.push_back(p);
        r.predicted.push_back(pred);
        if (pred == labels[i]) ++correct;
        if (pred == 1 && labels[i] == 1) ++r.truePositives;
        if (pred == 1 && labels[i] == 0) ++r.falsePositives;
        if (pred == 0 && labels[i] == 0) ++r.trueNegatives;
        if (pred == 0 && labels[i] == 1) ++r.falseNegatives;
    }
    r.accuracy = static_cast<double>(correct) / static_cast<double>(r.n);
    r.valid = true;
    return r;
}

double predictDecisionTreeProbability(
    const DecisionTreeReport& model, const std::vector<double>& features) {
    if (model.nodes.empty() ||
        static_cast<int>(features.size()) != model.featureCount)
        return kNaN;
    const TreeNode* node = &model.nodes.front();
    while (!node->leaf) {
        double v = features[static_cast<std::size_t>(node->feature)];
        if (!finite(v)) return kNaN;
        int next = v <= node->threshold ? node->left : node->right;
        if (next < 0 ||
            next >= static_cast<int>(model.nodes.size()))
            return kNaN;
        node = &model.nodes[static_cast<std::size_t>(next)];
    }
    return node->probability;
}

// ------------------------------------------------------------ Aho-Corasick
namespace {

struct AcNode {
    std::map<char, int> next;
    int fail = 0;
    std::vector<int> out;  // pattern indices ending here or via fail chain
};

struct AcAutomaton {
    std::vector<AcNode> nodes{AcNode{}};
    std::vector<std::size_t> patternLengths;
};

std::string foldStr(const std::string& s, bool caseSensitive) {
    if (caseSensitive) return s;
    std::string out = s;
    for (char& c : out) c = foldAscii(c);
    return out;
}

// Caller validated patterns (non-empty, caps). Builds trie + failure
// links; output lists are merged through failure links so scanning
// never walks the suffix chain per position.
AcAutomaton buildAutomaton(const std::vector<std::string>& patterns,
                           bool caseSensitive) {
    AcAutomaton ac;
    for (std::size_t p = 0; p < patterns.size(); ++p) {
        std::string pat = foldStr(patterns[p], caseSensitive);
        ac.patternLengths.push_back(pat.size());
        int state = 0;
        for (char c : pat) {
            auto it = ac.nodes[static_cast<std::size_t>(state)].next.find(c);
            if (it == ac.nodes[static_cast<std::size_t>(state)].next.end()) {
                int created = static_cast<int>(ac.nodes.size());
                ac.nodes[static_cast<std::size_t>(state)].next[c] = created;
                ac.nodes.push_back(AcNode{});
                state = created;
            } else {
                state = it->second;
            }
        }
        ac.nodes[static_cast<std::size_t>(state)].out.push_back(
            static_cast<int>(p));
    }
    std::queue<int> q;
    for (auto& [c, child] : ac.nodes[0].next) {
        (void)c;
        ac.nodes[static_cast<std::size_t>(child)].fail = 0;
        q.push(child);
    }
    while (!q.empty()) {
        int state = q.front();
        q.pop();
        // Inherit outputs of the failure state (already merged: BFS
        // visits shallower states first).
        int f = ac.nodes[static_cast<std::size_t>(state)].fail;
        if (f != state) {
            auto& out = ac.nodes[static_cast<std::size_t>(state)].out;
            const auto& inherited = ac.nodes[static_cast<std::size_t>(f)].out;
            out.insert(out.end(), inherited.begin(), inherited.end());
        }
        for (auto& [c, child] :
             ac.nodes[static_cast<std::size_t>(state)].next) {
            int s = ac.nodes[static_cast<std::size_t>(state)].fail;
            while (s != 0 &&
                   ac.nodes[static_cast<std::size_t>(s)].next.count(c) == 0)
                s = ac.nodes[static_cast<std::size_t>(s)].fail;
            auto it = ac.nodes[static_cast<std::size_t>(s)].next.find(c);
            ac.nodes[static_cast<std::size_t>(child)].fail =
                (it != ac.nodes[static_cast<std::size_t>(s)].next.end() &&
                 it->second != child)
                    ? it->second
                    : 0;
            q.push(child);
        }
    }
    return ac;
}

std::string validatePatterns(const std::vector<std::string>& patterns,
                             long long& totalBytes,
                             std::vector<std::string>& warnings) {
    if (patterns.empty()) return "no patterns";
    if (patterns.size() > 100000) return "more than 100000 patterns";
    totalBytes = 0;
    std::set<std::string> seen;
    bool duplicate = false;
    for (const std::string& p : patterns) {
        if (p.empty()) return "empty pattern";
        totalBytes += static_cast<long long>(p.size());
        if (!seen.insert(p).second) duplicate = true;
    }
    if (totalBytes > 1000000) return "total pattern bytes exceed 1e6";
    if (duplicate)
        warnings.push_back(
            "duplicate patterns kept; each copy is reported");
    return {};
}

// Scan one text; appends matches (respecting the recording cap) and
// always updates exact counts. Returns matches found in this text.
long long scanAutomaton(const AcAutomaton& ac, const std::string& text,
                        bool caseSensitive, long long maxRecord,
                        std::vector<PatternMatch>& recorded,
                        std::vector<long long>& counts, bool& truncated) {
    long long found = 0;
    int state = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        char c = caseSensitive ? text[i] : foldAscii(text[i]);
        while (state != 0 &&
               ac.nodes[static_cast<std::size_t>(state)].next.count(c) == 0)
            state = ac.nodes[static_cast<std::size_t>(state)].fail;
        auto it = ac.nodes[static_cast<std::size_t>(state)].next.find(c);
        state = it != ac.nodes[static_cast<std::size_t>(state)].next.end()
                    ? it->second
                    : 0;
        // out is ordered by decreasing pattern length only if patterns
        // were inserted longest-first; sort the (usually tiny) batch
        // to honour the documented scan order.
        const std::vector<int>& out =
            ac.nodes[static_cast<std::size_t>(state)].out;
        if (out.empty()) continue;
        std::vector<int> batch = out;
        std::sort(batch.begin(), batch.end(), [&](int a, int b) {
            std::size_t la = ac.patternLengths[static_cast<std::size_t>(a)];
            std::size_t lb = ac.patternLengths[static_cast<std::size_t>(b)];
            if (la != lb) return la > lb;  // start ascending
            return a < b;
        });
        for (int p : batch) {
            ++found;
            counts[static_cast<std::size_t>(p)] += 1;
            if (static_cast<long long>(recorded.size()) < maxRecord) {
                PatternMatch m;
                m.patternIndex = p;
                m.endExclusive = i + 1;
                m.start = i + 1 -
                          ac.patternLengths[static_cast<std::size_t>(p)];
                recorded.push_back(m);
            } else {
                truncated = true;
            }
        }
    }
    return found;
}

}  // namespace

std::string AhoCorasickReport::describe() const {
    if (!valid) return "aho-corasick invalid: " + error;
    return "aho-corasick patterns=" + std::to_string(patternCount) +
           " nodes=" + std::to_string(nodeCount) + " matches=" +
           std::to_string(totalMatches) +
           (truncated ? " truncated" : "") + joinWarnings(warnings);
}

AhoCorasickReport searchAhoCorasick(
    const std::string& text, const std::vector<std::string>& patterns,
    const AhoCorasickOptions& opts) {
    AhoCorasickReport r;
    if (opts.maxMatches < 0) {
        r.error = "maxMatches must be >= 0";
        return r;
    }
    if (text.size() > 10000000) {
        r.error = "text longer than 1e7 bytes";
        return r;
    }
    long long totalBytes = 0;
    if (std::string e = validatePatterns(patterns, totalBytes, r.warnings);
        !e.empty()) {
        r.error = e;
        return r;
    }
    AcAutomaton ac = buildAutomaton(patterns, opts.caseSensitive);
    r.patternCount = static_cast<int>(patterns.size());
    r.totalPatternBytes = totalBytes;
    r.nodeCount = static_cast<int>(ac.nodes.size());
    r.textBytes = text.size();
    r.countsPerPattern.assign(patterns.size(), 0);
    r.totalMatches = scanAutomaton(ac, text, opts.caseSensitive,
                                   opts.maxMatches, r.matches,
                                   r.countsPerPattern, r.truncated);
    if (r.truncated)
        r.warnings.push_back(
            "match recording capped; countsPerPattern stays exact");
    r.valid = true;
    return r;
}

std::string CueNameSearchReport::describe() const {
    if (!valid) return "cue-name-search invalid: " + error;
    return "cue-name-search matches=" + std::to_string(totalMatches) +
           (truncated ? " truncated" : "") + joinWarnings(warnings);
}

CueNameSearchReport searchCueNames(
    const Sequence& seq, const std::vector<std::string>& patterns,
    const AhoCorasickOptions& opts) {
    CueNameSearchReport r;
    if (opts.maxMatches < 0) {
        r.error = "maxMatches must be >= 0";
        return r;
    }
    if (std::string e = validateSeq(seq); !e.empty()) {
        r.error = e;
        return r;
    }
    long long totalBytes = 0;
    if (std::string e = validatePatterns(patterns, totalBytes, r.warnings);
        !e.empty()) {
        r.error = e;
        return r;
    }
    AcAutomaton ac = buildAutomaton(patterns, opts.caseSensitive);
    r.countsPerPattern.assign(patterns.size(), 0);
    for (std::size_t i = 0; i < seq.cues.size(); ++i) {
        std::vector<PatternMatch> recorded;
        long long remaining =
            opts.maxMatches - static_cast<long long>(r.matches.size());
        bool truncHere = false;
        long long found = scanAutomaton(
            ac, seq.cues[i].name, opts.caseSensitive,
            std::max<long long>(remaining, 0), recorded,
            r.countsPerPattern, truncHere);
        r.totalMatches += found;
        if (truncHere) r.truncated = true;
        for (const PatternMatch& m : recorded) {
            CueNameMatch cm;
            cm.cueIndex = i;
            cm.cueNumber = seq.cues[i].number;
            cm.patternIndex = m.patternIndex;
            cm.start = m.start;
            cm.endExclusive = m.endExclusive;
            r.matches.push_back(cm);
        }
    }
    if (r.truncated)
        r.warnings.push_back(
            "match recording capped; countsPerPattern stays exact");
    r.valid = true;
    return r;
}

// ------------------------------------------------------------------ Huffman
namespace {

struct HuffTreeNode {
    long long freq = 0;
    int minSymbol = 0;
    int symbol = -1;  // >= 0 on leaves
    int left = -1, right = -1;
};

void huffmanLengths(const std::vector<HuffTreeNode>& tree, int node,
                    int depth, std::map<int, int>& lengths) {
    const HuffTreeNode& n = tree[static_cast<std::size_t>(node)];
    if (n.symbol >= 0) {
        lengths[n.symbol] = std::max(depth, 1);
        return;
    }
    huffmanLengths(tree, n.left, depth + 1, lengths);
    huffmanLengths(tree, n.right, depth + 1, lengths);
}

std::map<int, std::string> codeMap(const HuffmanReport& model) {
    std::map<int, std::string> out;
    for (const HuffmanCode& c : model.codes) out[c.symbol] = c.code;
    return out;
}

}  // namespace

std::string HuffmanReport::describe() const {
    if (!valid) return "huffman invalid: " + error;
    return "huffman bytes=" + std::to_string(inputBytes) + " symbols=" +
           std::to_string(distinctSymbols) + " entropy=" +
           fmt(entropyBitsPerSymbol) + " avgLen=" +
           fmt(averageCodeLength) + " ratio=" + fmt(compressionRatio) +
           joinWarnings(warnings);
}

HuffmanReport buildHuffman(const std::string& data) {
    HuffmanReport r;
    if (data.empty()) {
        r.error = "empty input";
        return r;
    }
    if (data.size() > 10000000) {
        r.error = "input longer than 1e7 bytes";
        return r;
    }
    std::map<int, long long> freq;
    for (unsigned char c : data) freq[static_cast<int>(c)] += 1;
    r.inputBytes = static_cast<long long>(data.size());
    r.distinctSymbols = static_cast<int>(freq.size());
    for (auto& [sym, f] : freq) {
        (void)sym;
        double p = static_cast<double>(f) /
                   static_cast<double>(r.inputBytes);
        r.entropyBitsPerSymbol -= p * std::log2(p);
    }

    std::map<int, int> lengths;
    if (freq.size() == 1) {
        lengths[freq.begin()->first] = 1;
        r.warnings.push_back(
            "single distinct symbol; code \"0\" (Kraft sum 0.5)");
    } else {
        std::vector<HuffTreeNode> tree;
        // Min-heap by (freq, minSymbol, serial): deterministic merges.
        using Item = std::tuple<long long, int, long long, int>;
        std::priority_queue<Item, std::vector<Item>, std::greater<Item>> pq;
        long long serial = 0;
        for (auto& [sym, f] : freq) {
            HuffTreeNode leaf;
            leaf.freq = f;
            leaf.minSymbol = sym;
            leaf.symbol = sym;
            int id = static_cast<int>(tree.size());
            tree.push_back(leaf);
            pq.emplace(f, sym, serial++, id);
        }
        while (pq.size() > 1) {
            auto [f1, m1, s1, a] = pq.top();
            pq.pop();
            auto [f2, m2, s2, b] = pq.top();
            pq.pop();
            (void)s1;
            (void)s2;
            HuffTreeNode parent;
            parent.freq = f1 + f2;
            parent.minSymbol = std::min(m1, m2);
            parent.left = a;
            parent.right = b;
            int id = static_cast<int>(tree.size());
            tree.push_back(parent);
            pq.emplace(parent.freq, parent.minSymbol, serial++, id);
        }
        int root = std::get<3>(pq.top());
        huffmanLengths(tree, root, 0, lengths);
    }

    // Canonical recoding: sort by (length, symbol), assign increasing
    // binary codes, shifting left when the length grows.
    std::vector<std::pair<int, int>> byLength;  // (length, symbol)
    for (auto& [sym, len] : lengths) byLength.emplace_back(len, sym);
    std::sort(byLength.begin(), byLength.end());
    std::map<int, std::string> codes;
    std::uint64_t code = 0;
    int prevLen = 0;
    for (auto& [len, sym] : byLength) {
        code <<= (len - prevLen);
        std::string bits;
        for (int i = len - 1; i >= 0; --i)
            bits.push_back(((code >> i) & 1ULL) ? '1' : '0');
        codes[sym] = bits;
        ++code;
        prevLen = len;
    }
    for (auto& [sym, f] : freq) {
        HuffmanCode c;
        c.symbol = sym;
        c.frequency = f;
        c.code = codes[sym];
        c.length = lengths[sym];
        r.codes.push_back(c);
        r.averageCodeLength +=
            static_cast<double>(f) * c.length /
            static_cast<double>(r.inputBytes);
        r.kraftSum += std::ldexp(1.0, -c.length);
    }

    HuffmanEncodeReport enc = encodeHuffman(r, data);
    if (!enc.valid) {  // cannot happen: codebook built from this data
        r.error = enc.error;
        r.codes.clear();
        return r;
    }
    r.encoded = std::move(enc.encoded);
    r.encodedBitCount = enc.encodedBitCount;
    r.compressionRatio =
        static_cast<double>(r.encodedBitCount) /
        (8.0 * static_cast<double>(r.inputBytes));
    if (r.compressionRatio >= 1.0)
        r.warnings.push_back(
            "encoded payload is not smaller than the raw input");
    r.valid = true;
    return r;
}

std::string HuffmanEncodeReport::describe() const {
    if (!valid) return "huffman-encode invalid: " + error;
    return "huffman-encode bits=" + std::to_string(encodedBitCount) +
           " bytes=" + std::to_string(encoded.size());
}

HuffmanEncodeReport encodeHuffman(const HuffmanReport& model,
                                  const std::string& data) {
    HuffmanEncodeReport r;
    if (model.codes.empty()) {
        r.error = "model has no codebook";
        return r;
    }
    if (data.size() > 10000000) {
        r.error = "input longer than 1e7 bytes";
        return r;
    }
    std::map<int, std::string> codes = codeMap(model);
    std::uint8_t current = 0;
    int filled = 0;
    for (unsigned char c : data) {
        auto it = codes.find(static_cast<int>(c));
        if (it == codes.end()) {
            r.error = "symbol " + std::to_string(static_cast<int>(c)) +
                      " not in codebook";
            r.encoded.clear();
            r.encodedBitCount = 0;
            return r;
        }
        for (char bit : it->second) {
            current = static_cast<std::uint8_t>(
                (current << 1) | (bit == '1' ? 1 : 0));
            ++filled;
            ++r.encodedBitCount;
            if (filled == 8) {
                r.encoded.push_back(current);
                current = 0;
                filled = 0;
            }
        }
    }
    if (filled > 0)
        r.encoded.push_back(
            static_cast<std::uint8_t>(current << (8 - filled)));
    r.valid = true;
    return r;
}

std::string HuffmanDecodeReport::describe() const {
    if (!valid) return "huffman-decode invalid: " + error;
    return "huffman-decode symbols=" + std::to_string(symbolsDecoded) +
           " bytes=" + std::to_string(data.size());
}

HuffmanDecodeReport decodeHuffman(const HuffmanReport& model,
                                  const std::vector<std::uint8_t>& encoded,
                                  long long bitCount) {
    HuffmanDecodeReport r;
    if (model.codes.empty()) {
        r.error = "model has no codebook";
        return r;
    }
    if (bitCount < 0 ||
        bitCount > static_cast<long long>(encoded.size()) * 8) {
        r.error = "bitCount outside the encoded payload";
        return r;
    }
    // Decode trie: child[bit], symbol at terminal nodes.
    struct DecodeNode {
        int child[2] = {-1, -1};
        int symbol = -1;
    };
    std::vector<DecodeNode> trie{DecodeNode{}};
    for (const HuffmanCode& c : model.codes) {
        int state = 0;
        for (char bit : c.code) {
            int b = bit == '1' ? 1 : 0;
            if (trie[static_cast<std::size_t>(state)].child[b] < 0) {
                trie[static_cast<std::size_t>(state)].child[b] =
                    static_cast<int>(trie.size());
                trie.push_back(DecodeNode{});
            }
            state = trie[static_cast<std::size_t>(state)].child[b];
        }
        trie[static_cast<std::size_t>(state)].symbol = c.symbol;
    }
    int state = 0;
    for (long long i = 0; i < bitCount; ++i) {
        int byte = encoded[static_cast<std::size_t>(i / 8)];
        int b = (byte >> (7 - (i % 8))) & 1;
        state = trie[static_cast<std::size_t>(state)].child[b];
        if (state < 0) {
            r.error = "bit pattern walks off the code tree at bit " +
                      std::to_string(i);
            return r;
        }
        int sym = trie[static_cast<std::size_t>(state)].symbol;
        if (sym >= 0) {
            r.data.push_back(static_cast<char>(sym));
            ++r.symbolsDecoded;
            state = 0;
        }
    }
    if (state != 0) {
        r.error = "payload ends mid-symbol";
        r.data.clear();
        r.symbolsDecoded = 0;
        return r;
    }
    r.valid = true;
    return r;
}

// ---------------------------------------------------------------------- NMF
namespace {

double frobeniusError(const std::vector<std::vector<double>>& v,
                      const std::vector<std::vector<double>>& w,
                      const std::vector<std::vector<double>>& h) {
    const std::size_t rows = v.size(), cols = v.front().size();
    const std::size_t rank = h.size();
    double sum = 0.0;
    for (std::size_t i = 0; i < rows; ++i)
        for (std::size_t j = 0; j < cols; ++j) {
            double approx = 0.0;
            for (std::size_t k = 0; k < rank; ++k)
                approx += w[i][k] * h[k][j];
            double d = v[i][j] - approx;
            sum += d * d;
        }
    return std::sqrt(sum);
}

}  // namespace

std::string NmfReport::describe() const {
    if (!valid) return "nmf invalid: " + error;
    return "nmf " + std::to_string(rows) + "x" + std::to_string(cols) +
           " rank=" + std::to_string(rank) + " iters=" +
           std::to_string(iterations) +
           (converged ? " converged" : "") + " relErr=" +
           fmt(relativeError, 4) + joinWarnings(warnings);
}

NmfReport factorizeNmf(const std::vector<std::vector<double>>& matrix,
                       const NmfOptions& opts) {
    NmfReport r;
    auto fail = [&](std::string e) {
        r.error = std::move(e);
        return r;
    };
    if (matrix.empty() || matrix.front().empty())
        return fail("empty matrix");
    const std::size_t rows = matrix.size(), cols = matrix.front().size();
    if (rows * cols > 4000000) return fail("rows*cols exceeds 4e6");
    if (opts.rank < 1 || opts.rank > 64 ||
        static_cast<std::size_t>(opts.rank) > std::min(rows, cols))
        return fail("rank must be in [1, min(rows,cols)] and <= 64");
    if (opts.maxIterations < 1 || opts.maxIterations > 10000)
        return fail("maxIterations must be in [1,10000]");
    if (!finite(opts.tolerance) || opts.tolerance < 0.0)
        return fail("tolerance must be finite and >= 0");
    double normSq = 0.0, entrySum = 0.0;
    for (const auto& row : matrix) {
        if (row.size() != cols) return fail("ragged matrix rows");
        for (double v : row) {
            if (!finite(v)) return fail("non-finite matrix entry");
            if (v < 0.0) return fail("negative matrix entry");
            normSq += v * v;
            entrySum += v;
        }
    }
    const std::size_t rank = static_cast<std::size_t>(opts.rank);
    r.rows = static_cast<int>(rows);
    r.cols = static_cast<int>(cols);
    r.rank = opts.rank;
    r.w.assign(rows, std::vector<double>(rank, 0.0));
    r.h.assign(rank, std::vector<double>(cols, 0.0));
    double vNorm = std::sqrt(normSq);
    if (vNorm == 0.0) {
        r.converged = true;
        r.warnings.push_back("zero matrix; factors are zero");
        r.valid = true;
        return r;
    }

    // Deterministic seeded init scaled so E[W H] ~= mean(V).
    double mean = entrySum / static_cast<double>(rows * cols);
    double scale = std::sqrt(mean / static_cast<double>(rank));
    std::uint64_t state = opts.seed + 0x9e3779b97f4a7c15ULL;
    auto nextUnit = [&]() {
        state = splitmix64(state);
        return static_cast<double>(state >> 11) /
               static_cast<double>(1ULL << 53);
    };
    for (auto& row : r.w)
        for (double& v : row) v = scale * (0.5 + nextUnit());
    for (auto& row : r.h)
        for (double& v : row) v = scale * (0.5 + nextUnit());

    r.initialError = frobeniusError(matrix, r.w, r.h);
    double prevError = r.initialError;
    constexpr double kEps = 1e-12;
    std::vector<std::vector<double>> wtv(rank, std::vector<double>(cols));
    std::vector<std::vector<double>> wtw(rank, std::vector<double>(rank));
    std::vector<std::vector<double>> vht(rows, std::vector<double>(rank));
    std::vector<std::vector<double>> hht(rank, std::vector<double>(rank));
    for (int iter = 1; iter <= opts.maxIterations; ++iter) {
        // H *= (W^T V) / (W^T W H + eps)
        for (std::size_t k = 0; k < rank; ++k) {
            for (std::size_t j = 0; j < cols; ++j) {
                double s = 0.0;
                for (std::size_t i = 0; i < rows; ++i)
                    s += r.w[i][k] * matrix[i][j];
                wtv[k][j] = s;
            }
            for (std::size_t k2 = 0; k2 < rank; ++k2) {
                double s = 0.0;
                for (std::size_t i = 0; i < rows; ++i)
                    s += r.w[i][k] * r.w[i][k2];
                wtw[k][k2] = s;
            }
        }
        for (std::size_t k = 0; k < rank; ++k)
            for (std::size_t j = 0; j < cols; ++j) {
                double denom = kEps;
                for (std::size_t k2 = 0; k2 < rank; ++k2)
                    denom += wtw[k][k2] * r.h[k2][j];
                r.h[k][j] *= wtv[k][j] / denom;
            }
        // W *= (V H^T) / (W H H^T + eps)
        for (std::size_t i = 0; i < rows; ++i)
            for (std::size_t k = 0; k < rank; ++k) {
                double s = 0.0;
                for (std::size_t j = 0; j < cols; ++j)
                    s += matrix[i][j] * r.h[k][j];
                vht[i][k] = s;
            }
        for (std::size_t k = 0; k < rank; ++k)
            for (std::size_t k2 = 0; k2 < rank; ++k2) {
                double s = 0.0;
                for (std::size_t j = 0; j < cols; ++j)
                    s += r.h[k][j] * r.h[k2][j];
                hht[k][k2] = s;
            }
        for (std::size_t i = 0; i < rows; ++i)
            for (std::size_t k = 0; k < rank; ++k) {
                double denom = kEps;
                for (std::size_t k2 = 0; k2 < rank; ++k2)
                    denom += r.w[i][k2] * hht[k2][k];
                r.w[i][k] *= vht[i][k] / denom;
            }
        double err = frobeniusError(matrix, r.w, r.h);
        r.errorHistory.push_back(err);
        r.iterations = iter;
        double relDecrease =
            prevError > 0.0 ? (prevError - err) / prevError : 0.0;
        prevError = err;
        if (err == 0.0 || relDecrease < opts.tolerance) {
            r.converged = true;
            break;
        }
    }
    if (!r.converged)
        r.warnings.push_back(
            "iteration cap reached before tolerance; local optimum "
            "quality is seed/rank dependent");

    // Normalise H rows to unit L2, folding scale into W columns
    // (product W H unchanged, so the error figures stay honest).
    for (std::size_t k = 0; k < rank; ++k) {
        double n = 0.0;
        for (double v : r.h[k]) n += v * v;
        n = std::sqrt(n);
        if (n > 0.0) {
            for (double& v : r.h[k]) v /= n;
            for (std::size_t i = 0; i < rows; ++i) r.w[i][k] *= n;
        }
    }
    r.finalError = r.errorHistory.empty() ? r.initialError
                                          : r.errorHistory.back();
    r.relativeError = r.finalError / vNorm;
    r.valid = true;
    return r;
}

std::string CueBasisReport::describe() const {
    if (!valid) return "cue-basis invalid: " + error;
    return "cue-basis cues=" + std::to_string(cueNumbers.size()) +
           " params=" + std::to_string(paramIds.size()) + " " +
           model.describe() + joinWarnings(warnings);
}

CueBasisReport factorizeCueLooks(const Sequence& seq,
                                 const NmfOptions& opts) {
    CueBasisReport r;
    if (std::string e = validateSeq(seq); !e.empty()) {
        r.error = e;
        return r;
    }
    auto states = settledStates(seq);
    std::set<ParamId> params;
    for (auto& st : states)
        for (auto& [p, v] : st) {
            (void)v;
            params.insert(p);
        }
    if (params.empty()) {
        r.error = "sequence stores no parameters";
        return r;
    }
    for (const Cue& c : seq.cues) r.cueNumbers.push_back(c.number);
    r.paramIds.assign(params.begin(), params.end());
    bool clamped = false;
    std::vector<std::vector<double>> matrix(
        states.size(), std::vector<double>(params.size(), 0.0));
    for (std::size_t i = 0; i < states.size(); ++i)
        for (std::size_t j = 0; j < r.paramIds.size(); ++j) {
            auto it = states[i].find(r.paramIds[j]);
            if (it != states[i].end()) {
                double v = it->second.value;
                if (v < 0.0 || v > 1.0) clamped = true;
                matrix[i][j] = clamp01(v);
            }
        }
    if (clamped)
        r.warnings.push_back("settled values clamped to [0,1]");
    NmfOptions o = opts;
    int maxRank = static_cast<int>(
        std::min(states.size(), params.size()));
    if (o.rank > maxRank) {
        r.warnings.push_back("rank clamped to min(cues, params) = " +
                             std::to_string(maxRank));
        o.rank = maxRank;
    }
    r.model = factorizeNmf(matrix, o);
    if (!r.model.valid) {
        r.error = r.model.error;
        return r;
    }
    r.valid = true;
    return r;
}

// ----------------------------------------------------------- graph colouring
namespace {

using Adjacency = std::vector<std::vector<int>>;

// Greedy DSATUR colouring: repeatedly colour the uncoloured node
// with the most distinct neighbour colours (ties: degree, index)
// with the smallest available colour. Saturation/forbidden state is
// maintained incrementally: O(n^2 + E) overall.
std::vector<int> greedyDsatur(const Adjacency& adj, int& colorCount) {
    const int n = static_cast<int>(adj.size());
    std::vector<int> colors(static_cast<std::size_t>(n), -1);
    std::vector<int> saturation(static_cast<std::size_t>(n), 0);
    // forbidden[v][c]: a neighbour of v already uses colour c.
    std::vector<std::vector<char>> forbidden(
        static_cast<std::size_t>(n),
        std::vector<char>(static_cast<std::size_t>(n), 0));
    colorCount = 0;
    for (int step = 0; step < n; ++step) {
        int best = -1, bestSat = -1;
        std::size_t bestDeg = 0;
        for (int v = 0; v < n; ++v) {
            if (colors[static_cast<std::size_t>(v)] >= 0) continue;
            int sat = saturation[static_cast<std::size_t>(v)];
            std::size_t deg = adj[static_cast<std::size_t>(v)].size();
            if (sat > bestSat || (sat == bestSat && deg > bestDeg)) {
                best = v;
                bestSat = sat;
                bestDeg = deg;
            }
        }
        int c = 0;
        while (c < n && forbidden[static_cast<std::size_t>(best)]
                                  [static_cast<std::size_t>(c)])
            ++c;
        colors[static_cast<std::size_t>(best)] = c;
        colorCount = std::max(colorCount, c + 1);
        for (int u : adj[static_cast<std::size_t>(best)]) {
            auto& forb = forbidden[static_cast<std::size_t>(u)];
            if (!forb[static_cast<std::size_t>(c)]) {
                forb[static_cast<std::size_t>(c)] = 1;
                ++saturation[static_cast<std::size_t>(u)];
            }
        }
    }
    return colors;
}

// Greedy clique from every start node (degree-descending candidate
// expansion); returns the largest clique found.
std::vector<int> greedyClique(const Adjacency& adj) {
    const int n = static_cast<int>(adj.size());
    std::vector<std::set<int>> adjSet(static_cast<std::size_t>(n));
    for (int v = 0; v < n; ++v)
        adjSet[static_cast<std::size_t>(v)].insert(
            adj[static_cast<std::size_t>(v)].begin(),
            adj[static_cast<std::size_t>(v)].end());
    std::vector<int> best;
    std::vector<int> order(static_cast<std::size_t>(n));
    std::iota(order.begin(), order.end(), 0);
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        if (adj[static_cast<std::size_t>(a)].size() !=
            adj[static_cast<std::size_t>(b)].size())
            return adj[static_cast<std::size_t>(a)].size() >
                   adj[static_cast<std::size_t>(b)].size();
        return a < b;
    });
    int startsTried = 0;
    for (int start : order) {
        if (++startsTried > 64) break;
        std::vector<int> clique{start};
        std::vector<int> candidates;
        for (int v : order)
            if (v != start &&
                adjSet[static_cast<std::size_t>(start)].count(v))
                candidates.push_back(v);
        while (!candidates.empty()) {
            int v = candidates.front();
            clique.push_back(v);
            std::vector<int> next;
            for (int u : candidates)
                if (u != v && adjSet[static_cast<std::size_t>(v)].count(u))
                    next.push_back(u);
            candidates = std::move(next);
        }
        if (clique.size() > best.size()) best = clique;
        // Remaining starts cannot beat the incumbent by degree bound.
        if (static_cast<int>(best.size()) >=
            static_cast<int>(adj[static_cast<std::size_t>(start)].size()) + 1)
            break;
    }
    std::sort(best.begin(), best.end());
    return best;
}

struct KColorSearch {
    const Adjacency& adj;
    int k;  // <= 64 (caller skips the exact search above that)
    long long limit;
    long long nodes = 0;
    bool exhausted = false;
    std::vector<int> colors;
    // Incremental saturation: satMask[v] = colours used by v's
    // neighbours; colorCounts[v*k+c] = neighbours of v coloured c.
    std::vector<std::uint64_t> satMask;
    std::vector<int> colorCounts;

    void init() {
        satMask.assign(adj.size(), 0);
        colorCounts.assign(adj.size() * static_cast<std::size_t>(k), 0);
    }
    void assign(int v, int c) {
        colors[static_cast<std::size_t>(v)] = c;
        for (int u : adj[static_cast<std::size_t>(v)]) {
            int& count = colorCounts[static_cast<std::size_t>(u) *
                                         static_cast<std::size_t>(k) +
                                     static_cast<std::size_t>(c)];
            if (++count == 1)
                satMask[static_cast<std::size_t>(u)] |=
                    std::uint64_t{1} << c;
        }
    }
    void unassign(int v, int c) {
        colors[static_cast<std::size_t>(v)] = -1;
        for (int u : adj[static_cast<std::size_t>(v)]) {
            int& count = colorCounts[static_cast<std::size_t>(u) *
                                         static_cast<std::size_t>(k) +
                                     static_cast<std::size_t>(c)];
            if (--count == 0)
                satMask[static_cast<std::size_t>(u)] &=
                    ~(std::uint64_t{1} << c);
        }
    }

    bool search(int colored, int colorsUsed) {
        if (colored == static_cast<int>(adj.size())) return true;
        if (++nodes > limit) {
            exhausted = true;
            return false;
        }
        // DSATUR vertex choice: max saturation, tie degree, tie index.
        int best = -1, bestSat = -1;
        std::size_t bestDeg = 0;
        for (int v = 0; v < static_cast<int>(adj.size()); ++v) {
            if (colors[static_cast<std::size_t>(v)] >= 0) continue;
            int sat = std::popcount(
                satMask[static_cast<std::size_t>(v)]);
            std::size_t deg = adj[static_cast<std::size_t>(v)].size();
            if (sat > bestSat || (sat == bestSat && deg > bestDeg)) {
                best = v;
                bestSat = sat;
                bestDeg = deg;
            }
        }
        std::uint64_t forbidden = satMask[static_cast<std::size_t>(best)];
        // Candidate colours: allowed existing colours plus (symmetry
        // breaking) only the smallest unused colour.
        for (int c = 0; c < std::min(k, colorsUsed + 1); ++c) {
            if (forbidden & (std::uint64_t{1} << c)) continue;
            assign(best, c);
            if (search(colored + 1, std::max(colorsUsed, c + 1)))
                return true;
            unassign(best, c);
            if (exhausted) return false;
        }
        return false;
    }
};

}  // namespace

std::string ColoringReport::describe() const {
    if (!valid) return "coloring invalid: " + error;
    if (!colorable) return "coloring uncolorable (self-loop)" +
                           joinWarnings(warnings);
    return "coloring n=" + std::to_string(nodeCount) + " colors=" +
           std::to_string(colorCount) + " chromatic=" +
           (chromaticNumber < 0 ? std::string("?")
                                : std::to_string(chromaticNumber)) +
           " bounds=[" + std::to_string(lowerBound) + "," +
           std::to_string(upperBound) + "]" +
           (exact ? " exact" : "") + joinWarnings(warnings);
}

ColoringReport colorGraph(
    int nodeCount, const std::vector<std::pair<int, int>>& edges,
    const ColoringOptions& opts) {
    ColoringReport r;
    auto fail = [&](std::string e) {
        r.error = std::move(e);
        return r;
    };
    if (nodeCount < 0 || nodeCount > 2000)
        return fail("nodeCount must be in [0,2000]");
    if (edges.size() > 2000000) return fail("more than 2e6 edges");
    if (opts.searchNodeLimit < 0)
        return fail("searchNodeLimit must be >= 0");
    r.nodeCount = nodeCount;
    r.edgeCount = static_cast<long long>(edges.size());
    std::set<std::pair<int, int>> unique;
    bool selfLoop = false;
    for (auto [a, b] : edges) {
        if (a < 0 || a >= nodeCount || b < 0 || b >= nodeCount)
            return fail("edge endpoint out of range");
        if (a == b) {
            selfLoop = true;
            continue;
        }
        unique.emplace(std::min(a, b), std::max(a, b));
    }
    r.uniqueEdgeCount = static_cast<long long>(unique.size());
    if (selfLoop) {
        r.colorable = false;
        r.warnings.push_back(
            "self-loop present; no proper colouring exists");
        r.valid = true;
        return r;
    }
    if (nodeCount == 0) {
        r.chromaticNumber = 0;
        r.exact = true;
        r.valid = true;
        return r;
    }
    Adjacency adj(static_cast<std::size_t>(nodeCount));
    for (auto& [a, b] : unique) {
        adj[static_cast<std::size_t>(a)].push_back(b);
        adj[static_cast<std::size_t>(b)].push_back(a);
    }
    int greedyCount = 0;
    r.colors = greedyDsatur(adj, greedyCount);
    r.colorCount = greedyCount;
    r.upperBound = greedyCount;
    r.cliqueWitness = greedyClique(adj);
    r.lowerBound = static_cast<int>(r.cliqueWitness.size());

    if (r.lowerBound == r.upperBound) {
        r.exact = true;
        r.chromaticNumber = r.upperBound;
        r.valid = true;
        return r;
    }
    if (nodeCount > 256 || r.upperBound > 64) {
        r.warnings.push_back(
            "exact search skipped (nodes > 256 or colours > 64); "
            "bounds reported");
        r.valid = true;
        return r;
    }
    long long budget = opts.searchNodeLimit;
    for (int k = r.upperBound - 1; k >= r.lowerBound; --k) {
        KColorSearch search{adj, k, budget, 0, false,
                            std::vector<int>(
                                static_cast<std::size_t>(nodeCount), -1),
                            {}, {}};
        search.init();
        bool ok = search.search(0, 0);
        r.searchNodes += search.nodes;
        budget -= search.nodes;
        if (search.exhausted) {
            r.warnings.push_back(
                "search node limit exhausted; chromatic number "
                "unproven, best colouring kept");
            break;
        }
        if (ok) {
            r.colors = search.colors;
            r.colorCount = k;
            r.upperBound = k;
            if (k == r.lowerBound) {
                r.exact = true;
                r.chromaticNumber = k;
            }
        } else {
            // k colours impossible, k+1 achieved: proven optimum.
            r.exact = true;
            r.chromaticNumber = k + 1;
            break;
        }
        if (budget <= 0 && !r.exact) {
            r.warnings.push_back(
                "search node limit exhausted; chromatic number "
                "unproven, best colouring kept");
            break;
        }
    }
    r.valid = true;
    return r;
}

// -------------------------------------------------------- consistent hashing
namespace {

constexpr std::size_t kMaxRingPoints = 4000000;

std::uint64_t ringPosition(const std::string& node, int vnode) {
    return hashKey(node + "#" + std::to_string(vnode));
}

}  // namespace

ConsistentHashRing::ConsistentHashRing(
    const std::vector<std::string>& nodes,
    const ConsistentHashOptions& opts) {
    if (opts.virtualNodesPerNode < 1 || opts.virtualNodesPerNode > 4096)
        return;
    if (nodes.size() > 10000) return;
    if (nodes.size() * static_cast<std::size_t>(opts.virtualNodesPerNode) >
        kMaxRingPoints)
        return;
    std::set<std::string> unique;
    for (const std::string& n : nodes) {
        if (n.empty() || !unique.insert(n).second) return;
    }
    virtualNodes_ = opts.virtualNodesPerNode;
    nodes_ = std::move(unique);
    valid_ = true;
    rebuild();
}

void ConsistentHashRing::rebuild() {
    ring_.clear();
    ring_.reserve(nodes_.size() * static_cast<std::size_t>(virtualNodes_));
    for (const std::string& n : nodes_)
        for (int v = 0; v < virtualNodes_; ++v)
            ring_.emplace_back(ringPosition(n, v), n, v);
    std::sort(ring_.begin(), ring_.end());
}

std::vector<std::string> ConsistentHashRing::nodes() const {
    return {nodes_.begin(), nodes_.end()};
}

bool ConsistentHashRing::addNode(const std::string& node) {
    if (!valid_ || node.empty() || nodes_.count(node)) return false;
    if (nodes_.size() >= 10000) return false;
    if ((nodes_.size() + 1) *
            static_cast<std::size_t>(virtualNodes_) >
        kMaxRingPoints)
        return false;
    nodes_.insert(node);
    rebuild();
    return true;
}

bool ConsistentHashRing::removeNode(const std::string& node) {
    if (!valid_ || nodes_.erase(node) == 0) return false;
    rebuild();
    return true;
}

bool ConsistentHashRing::containsNode(const std::string& node) const {
    return valid_ && nodes_.count(node) > 0;
}

std::string ConsistentHashRing::owner(const std::string& key) const {
    if (!valid_ || ring_.empty()) return {};
    std::uint64_t pos = hashKey(key);
    auto it = std::lower_bound(
        ring_.begin(), ring_.end(), pos,
        [](const std::tuple<std::uint64_t, std::string, int>& entry,
           std::uint64_t value) { return std::get<0>(entry) < value; });
    if (it == ring_.end()) it = ring_.begin();  // wrap around the ring
    return std::get<1>(*it);
}

std::vector<std::string> ConsistentHashRing::owners(
    const std::vector<std::string>& keys) const {
    std::vector<std::string> out;
    out.reserve(keys.size());
    for (const std::string& k : keys) out.push_back(owner(k));
    return out;
}

std::map<std::string, long long> ConsistentHashRing::distribution(
    const std::vector<std::string>& keys) const {
    std::map<std::string, long long> out;
    if (!valid_) return out;
    for (const std::string& n : nodes_) out[n] = 0;
    for (const std::string& k : keys) {
        std::string o = owner(k);
        if (!o.empty()) out[o] += 1;
    }
    return out;
}

std::string ConsistentHashRing::describe() const {
    if (!valid_) return "consistent-hash invalid";
    return "consistent-hash nodes=" + std::to_string(nodes_.size()) +
           " vnodes=" + std::to_string(virtualNodes_) + " ring=" +
           std::to_string(ring_.size());
}

std::string HashRemapReport::describe() const {
    if (!valid) return "hash-remap invalid: " + error;
    return "hash-remap keys=" + std::to_string(totalKeys) + " moved=" +
           std::to_string(movedKeys) + " (" + fmt(movedFraction, 4) +
           ")" + joinWarnings(warnings);
}

HashRemapReport analyzeHashRemap(const std::vector<std::string>& beforeNodes,
                                 const std::vector<std::string>& afterNodes,
                                 const std::vector<std::string>& keys,
                                 const ConsistentHashOptions& opts) {
    HashRemapReport r;
    if (keys.size() > 1000000) {
        r.error = "more than 1e6 keys";
        return r;
    }
    ConsistentHashRing before(beforeNodes, opts);
    ConsistentHashRing after(afterNodes, opts);
    if (!before.valid()) {
        r.error = "invalid before-node set";
        return r;
    }
    if (!after.valid()) {
        r.error = "invalid after-node set";
        return r;
    }
    if (before.nodeCount() == 0 || after.nodeCount() == 0)
        r.warnings.push_back(
            "empty ring on one side; every key counts as moved");
    r.totalKeys = static_cast<long long>(keys.size());
    for (const std::string& k : keys)
        if (before.owner(k) != after.owner(k)) ++r.movedKeys;
    r.movedFraction =
        r.totalKeys > 0
            ? static_cast<double>(r.movedKeys) /
                  static_cast<double>(r.totalKeys)
            : 0.0;
    r.beforeDistribution = before.distribution(keys);
    r.afterDistribution = after.distribution(keys);
    r.valid = true;
    return r;
}

// ------------------------------------------------------------------ OR-Set
OrSet::OrSet(std::string actorId) : actor_(std::move(actorId)) {}

bool OrSet::add(const std::string& element) {
    if (!valid() || element.empty()) return false;
    if (dotCount() >= 1000000) return false;
    Dot dot{actor_, ++counter_};
    if (adds_[element].insert(dot).second) ++dotTotal_;
    return true;
}

bool OrSet::remove(const std::string& element) {
    if (!valid() || element.empty()) return false;
    auto it = adds_.find(element);
    if (it == adds_.end()) return false;
    bool present = false;
    for (const Dot& d : it->second)
        if (!tombstones_.count(d)) present = true;
    if (!present) return false;
    // Tombstone exactly the observed dots: a concurrent add this
    // replica has not seen carries a different dot and survives.
    for (const Dot& d : it->second) tombstones_.insert(d);
    return true;
}

bool OrSet::contains(const std::string& element) const {
    auto it = adds_.find(element);
    if (it == adds_.end()) return false;
    for (const Dot& d : it->second)
        if (!tombstones_.count(d)) return true;
    return false;
}

std::vector<std::string> OrSet::elements() const {
    std::vector<std::string> out;
    for (const auto& [element, dots] : adds_) {
        for (const Dot& d : dots)
            if (!tombstones_.count(d)) {
                out.push_back(element);
                break;
            }
    }
    return out;  // map order: sorted
}

long long OrSet::dotCount() const { return dotTotal_; }

long long OrSet::tombstoneCount() const {
    return static_cast<long long>(tombstones_.size());
}

bool OrSet::merge(const OrSet& other) {
    if (!valid() || !other.valid()) return false;
    for (const auto& [element, dots] : other.adds_) {
        auto& mine = adds_[element];
        std::size_t before = mine.size();
        mine.insert(dots.begin(), dots.end());
        dotTotal_ += static_cast<long long>(mine.size() - before);
        for (const Dot& d : dots)
            if (d.actor == actor_)
                counter_ = std::max(counter_, d.counter);
    }
    for (const Dot& d : other.tombstones_) {
        tombstones_.insert(d);
        if (d.actor == actor_) counter_ = std::max(counter_, d.counter);
    }
    return true;
}

std::map<std::string, std::uint64_t> OrSet::versionVector() const {
    std::map<std::string, std::uint64_t> vv;
    auto observe = [&](const Dot& d) {
        auto& slot = vv[d.actor];
        slot = std::max(slot, d.counter);
    };
    for (const auto& [element, dots] : adds_) {
        (void)element;
        for (const Dot& d : dots) observe(d);
    }
    for (const Dot& d : tombstones_) observe(d);
    return vv;
}

long long OrSet::pruneTombstones(
    const std::map<std::string, std::uint64_t>& acknowledged) {
    auto acked = [&](const Dot& d) {
        auto it = acknowledged.find(d.actor);
        return it != acknowledged.end() && d.counter <= it->second;
    };
    long long pruned = 0;
    for (auto it = adds_.begin(); it != adds_.end();) {
        auto& dots = it->second;
        for (auto dit = dots.begin(); dit != dots.end();) {
            if (tombstones_.count(*dit) && acked(*dit)) {
                tombstones_.erase(*dit);
                dit = dots.erase(dit);
                ++pruned;
                --dotTotal_;
            } else {
                ++dit;
            }
        }
        if (dots.empty())
            it = adds_.erase(it);
        else
            ++it;
    }
    // Tombstones whose add was never held (or already pruned) can
    // also go once acknowledged.
    for (auto it = tombstones_.begin(); it != tombstones_.end();) {
        if (acked(*it))
            it = tombstones_.erase(it);
        else
            ++it;
    }
    return pruned;
}

bool OrSet::sameState(const OrSet& other) const {
    return adds_ == other.adds_ && tombstones_ == other.tombstones_;
}

OrSetState OrSet::exportState() const {
    OrSetState state;
    for (const auto& [element, dots] : adds_)
        for (const Dot& d : dots) state.adds.emplace_back(element, d);
    state.tombstones.assign(tombstones_.begin(), tombstones_.end());
    return state;
}

OrSet OrSet::fromState(std::string actorId, const OrSetState& state) {
    OrSet set(std::move(actorId));
    if (!set.valid()) return set;
    for (const auto& [element, dot] : state.adds) {
        if (element.empty() || dot.actor.empty() || dot.counter == 0)
            return OrSet{};
        if (set.adds_[element].insert(dot).second) ++set.dotTotal_;
        if (dot.actor == set.actor_)
            set.counter_ = std::max(set.counter_, dot.counter);
    }
    for (const Dot& dot : state.tombstones) {
        if (dot.actor.empty() || dot.counter == 0) return OrSet{};
        set.tombstones_.insert(dot);
        if (dot.actor == set.actor_)
            set.counter_ = std::max(set.counter_, dot.counter);
    }
    return set;
}

std::string OrSet::describe() const {
    if (!valid()) return "or-set invalid";
    return "or-set actor=" + actor_ + " elements=" +
           std::to_string(size()) + " dots=" + std::to_string(dotCount()) +
           " tombstones=" + std::to_string(tombstoneCount());
}

}  // namespace lumen::play21

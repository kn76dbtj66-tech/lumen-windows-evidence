#pragma once
// LUMEN play21: playback depth, twenty-first layer.
//
// Above playback2 (runtime) and play2..play20 (editing; pages/follow;
// mark/timecode/guard; timeline/blind/limiter; audit/trajectory;
// chase/surgery/search/energy; renumber/morph/cluster; merge3/trigger-
// graph/quantize/load/preset-mining; remap/dedup/workload/thinning;
// operator-error/flash/rehearsal/compression/reorder/CPM; jump-matrix/
// block/Monte-Carlo/PCA/paging/Merkle/motifs; sections/information/
// MST/alignment/layout/curves/choreography/intervals; periodicity/
// Markov/thermal/clock/Kalman/HMM/Fiedler/prep; wavelet/changepoints/
// cross-correlation/centrality/knapsack/assignment/survival/AR;
// isotonic/GMM/Lomb-Scargle/min-cost-flow/set-cover/beta/PID/LP;
// DTW/NNLS/GP/MDP/Erlang-C/Wasserstein/permutation-entropy/CUSUM;
// lasso/Pareto/particle-filter/Hawkes/Lempel-Ziv/recurrence/KLL/
// Reed-Solomon; conformal/UCB/Shapley/Huber/GARCH/Bloom/reservoir/
// stable-matching; Holt-Winters/logistic/HyperLogLog/Count-Min/
// Fenwick/SCC/Levenshtein/Nelder-Mead). play21 adds the spectral /
// interpretable-classifier / multi-pattern-search / entropy-coding /
// nonnegative-factorisation / conflict-colouring / key-placement /
// replicated-state depth those layers leave out, without duplicating
// their models and without any DMX/physical output (demo-mode safe).
// Everything is a pure function of its inputs (the hash ring and the
// OR-Set are copyable value state) -- plans and reports for the
// caller / AI read+preview hooks, never a direct mutation of a live
// engine:
//
//   * Radix-2 FFT spectrum: which periodicities drive a trace sampled
//     evenly in time (or per cue)? play14 periodicity / play16
//     Lomb-Scargle target uneven sampling and play15 wavelet is
//     time-localised; none exposes the plain DFT, its inverse, or
//     Parseval/centroid bookkeeping. Includes a cue wrapper over the
//     settled mean-intensity trace (cycles per cue).
//   * CART decision tree: an interpretable rule set ("GO faults when
//     fader travel > x AND dwell < y") with Gini/entropy splits,
//     leaf probabilities, feature importance and printable rules.
//     play20 logistic is a linear score, play16 GMM unsupervised;
//     neither yields auditable axis-aligned rules.
//   * Aho-Corasick multi-pattern search: find every occurrence of
//     many keywords in cue names/notes in one pass, overlaps
//     included. play20 Levenshtein forgives one typo'd name at a
//     time; it does not scan for a whole watch-list.
//   * Canonical Huffman coding: optimal prefix code for a byte
//     stream (show-file / log payload) with entropy, Kraft sum and
//     packed encode/decode round-trip. play11 cue compression is
//     semantic delta/keyframe coding and play18 Lempel-Ziv is
//     dictionary coding; neither is entropy coding.
//   * Nonnegative matrix factorisation (Lee-Seung): decompose the
//     cue x parameter settled matrix into additive basis looks
//     (weights x basis), all entries >= 0 so parts stay physically
//     meaningful. play12 PCA components are signed, play17 NNLS
//     fits one vector against a fixed dictionary.
//   * Exact graph colouring (DSATUR branch-and-bound with a clique
//     lower bound): minimum number of mutually-exclusive groups /
//     slots for a conflict graph (executors that must never share a
//     strip, fixtures that must never share a circuit phase...).
//     play11 contention and play13 layout order executors; neither
//     proves a chromatic number.
//   * Consistent hashing: place keys (sequences, presets, backup
//     shards) on a ring of console/backup nodes so a node joining or
//     leaving remaps only ~1/N of keys. play19 stable matching is a
//     one-shot assignment with preferences, not incremental
//     placement under membership change.
//   * OR-Set CRDT (add-wins observed-remove set with dots): the set
//     of active executors / selected fixtures edited concurrently on
//     main and backup consoles converges under merge in any order,
//     with tombstone pruning once stability is acknowledged. No
//     earlier layer models replicated state at all.
#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "lumen/playback2/playback2.hpp"

namespace lumen::play21 {

namespace pb = playback2;
using pb::AttrClass;
using pb::Cue;
using pb::ParamId;
using pb::ParamValue;
using pb::Sequence;
using pb::ValueMap;

// --------------------------------------------------------------------- FFT
struct FftOptions {
    double sampleRate = 1.0;  // samples per second (or per cue), > 0
    bool removeMean = false;  // subtract the mean before transforming
    // Zero-pad up to the next power of two. When false, a non-power-
    // of-two length is an error instead of being silently padded.
    bool zeroPadToPowerOfTwo = true;
    int topBins = 5;  // strongest non-DC bins reported, 0..1024
};

struct SpectralBin {
    int bin = 0;
    double frequency = 0.0;  // bin * sampleRate / fftSize
    // |X_bin| / n (original length): a pure sinusoid of amplitude A
    // sitting exactly on a bin (unpadded) reads magnitude A/2.
    double magnitude = 0.0;
    double power = 0.0;  // magnitude^2
    double phase = 0.0;  // radians, atan2(imag, real)
};

struct FftReport {
    bool valid = false;
    std::string error;
    int n = 0;         // original sample count
    int fftSize = 0;   // transform length (>= n)
    bool padded = false;
    double sampleRate = 0.0;
    double mean = 0.0;         // sample mean (before any removal)
    double dcMagnitude = 0.0;  // |X_0| / n
    // Mean-square power, time domain vs Parseval sum |X|^2/(fftSize*n):
    // equal up to rounding; both are reported so callers can audit.
    double timePower = 0.0;
    double parsevalPower = 0.0;
    // Power-weighted mean frequency over non-DC half-spectrum bins;
    // -1 when there is no non-DC power.
    double spectralCentroid = -1.0;
    double dominantFrequency = -1.0;  // strongest non-DC bin; -1 if none
    double dominantMagnitude = 0.0;
    std::vector<SpectralBin> bins;     // half spectrum, bins 0..fftSize/2
    std::vector<SpectralBin> topNonDc; // magnitude desc, ties by bin
    std::vector<double> spectrumReal;  // full DFT, fftSize entries
    std::vector<double> spectrumImag;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Iterative radix-2 Cooley-Tukey DFT (forward, exp(-2*pi*i*k*t/N)).
// n in [2, 2^20]; zero-padding interpolates the spectrum, it does not
// add resolution (warned when applied).
FftReport analyzeFft(const std::vector<double>& series,
                     const FftOptions& opts = {});

struct InverseFftReport {
    bool valid = false;
    std::string error;
    std::vector<double> values;     // real part of the inverse DFT
    double maxImagResidual = 0.0;   // max |imag| (0 for Hermitian input)
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Inverse DFT (1/N scaling). Length must be a power of two >= 2.
InverseFftReport inverseFft(const std::vector<double>& real,
                            const std::vector<double>& imag);

struct CueSpectrumReport {
    bool valid = false;
    std::string error;
    std::vector<double> trace;  // settled mean intensity per cue
    std::vector<double> cueNumbers;
    FftReport model;  // sampleRate = 1: frequencies are cycles per cue
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Spectrum of the settled mean-intensity trace (tracking/block
// applied, absent intensity = 0, all-parameter fallback warned):
// a dominant 0.25 cycles/cue means the look breathes every 4 cues.
CueSpectrumReport analyzeCueSpectrum(const Sequence& seq,
                                     const FftOptions& opts = {});

// ------------------------------------------------------------ decision tree
enum class SplitCriterion { Gini, Entropy };

struct DecisionTreeOptions {
    int maxDepth = 6;         // root is depth 0; 0 = single leaf, <= 32
    int minSamplesSplit = 2;  // node needs at least this many to split
    int minSamplesLeaf = 1;   // each child needs at least this many
    // Minimum impurity decrease (parent impurity minus sample-
    // weighted child impurity) required to accept a split.
    double minImpurityDecrease = 0.0;
    SplitCriterion criterion = SplitCriterion::Gini;
};

struct TreeNode {
    int id = 0;
    int depth = 0;
    int samples = 0;
    int positives = 0;
    double probability = 0.0;  // positives / samples
    double impurity = 0.0;
    bool leaf = true;
    int feature = -1;          // split feature (internal nodes)
    double threshold = 0.0;    // left: x <= threshold, right: x > it
    double gain = 0.0;         // impurity decrease of the split
    int left = -1, right = -1; // child node ids
};

struct DecisionTreeReport {
    bool valid = false;
    std::string error;
    int n = 0;
    int featureCount = 0;
    int positives = 0;
    std::vector<TreeNode> nodes;  // node 0 is the root
    int leafCount = 0;
    int depth = 0;  // deepest leaf depth
    // Sample-weighted gain per feature, normalised to sum 1
    // (all zero when the tree never splits).
    std::vector<double> featureImportance;
    std::vector<double> probabilities;  // training-set leaf probability
    std::vector<int> predicted;         // probability >= 0.5
    double accuracy = 0.0;
    int truePositives = 0, falsePositives = 0;
    int trueNegatives = 0, falseNegatives = 0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
    // Indented rule listing; featureNames may be empty (x0, x1, ...)
    // or must match featureCount exactly.
    [[nodiscard]] std::string rules(
        const std::vector<std::string>& featureNames = {}) const;
};

// CART binary classifier: exhaustive axis-aligned split search over
// midpoints of sorted distinct values, deterministic tie-breaking
// (lowest feature, then lowest threshold). Labels in {0,1}; a
// single-class training set yields a valid one-leaf tree (warned).
// Caps: n <= 200000, d <= 64, n*d <= 4e6.
DecisionTreeReport fitDecisionTree(
    const std::vector<std::vector<double>>& features,
    const std::vector<int>& labels, const DecisionTreeOptions& opts = {});

// Leaf probability for one raw feature row; NaN when the report is
// invalid, the row width mismatches, or a value on the path is
// non-finite.
double predictDecisionTreeProbability(
    const DecisionTreeReport& model, const std::vector<double>& features);

// ------------------------------------------------------------ Aho-Corasick
struct AhoCorasickOptions {
    bool caseSensitive = true;  // folding is ASCII-only when false
    // Stop recording after this many matches (report.truncated);
    // counting continues so countsPerPattern stays exact.
    long long maxMatches = 100000;
};

struct PatternMatch {
    int patternIndex = 0;
    std::size_t start = 0;         // byte offset in the text
    std::size_t endExclusive = 0;  // start + pattern byte length
};

struct AhoCorasickReport {
    bool valid = false;
    std::string error;
    int patternCount = 0;
    long long totalPatternBytes = 0;
    int nodeCount = 0;  // automaton states (<= totalPatternBytes + 1)
    std::size_t textBytes = 0;
    // Scan order: endExclusive ascending, then start ascending
    // (longest match first at a shared end), then patternIndex.
    std::vector<PatternMatch> matches;
    std::vector<long long> countsPerPattern;  // exact even if truncated
    long long totalMatches = 0;
    bool truncated = false;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// One-pass multi-pattern byte search, overlapping matches included.
// Duplicate patterns are kept (warned) and each is reported. Empty
// patterns are an error. Caps: 100000 patterns, 1e6 total pattern
// bytes, 1e7 text bytes.
AhoCorasickReport searchAhoCorasick(
    const std::string& text, const std::vector<std::string>& patterns,
    const AhoCorasickOptions& opts = {});

struct CueNameMatch {
    std::size_t cueIndex = 0;
    double cueNumber = 0.0;
    int patternIndex = 0;
    std::size_t start = 0;
    std::size_t endExclusive = 0;
};

struct CueNameSearchReport {
    bool valid = false;
    std::string error;
    std::vector<CueNameMatch> matches;  // cue order, then scan order
    std::vector<long long> countsPerPattern;
    long long totalMatches = 0;
    bool truncated = false;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Watch-list search over cue names (e.g. every cue mentioning
// "strobe", "blackout", "pyro" before a safety review).
CueNameSearchReport searchCueNames(
    const Sequence& seq, const std::vector<std::string>& patterns,
    const AhoCorasickOptions& opts = {});

// ------------------------------------------------------------------ Huffman
struct HuffmanCode {
    int symbol = 0;  // byte value 0..255
    long long frequency = 0;
    std::string code;  // canonical prefix code, '0'/'1'
    int length = 0;
};

struct HuffmanReport {
    bool valid = false;
    std::string error;
    long long inputBytes = 0;
    int distinctSymbols = 0;
    double entropyBitsPerSymbol = 0.0;  // Shannon entropy of the source
    double averageCodeLength = 0.0;     // bits per symbol, this code
    double kraftSum = 0.0;              // sum 2^-length (<= 1)
    std::vector<HuffmanCode> codes;     // sorted by symbol
    std::vector<std::uint8_t> encoded;  // packed MSB-first
    long long encodedBitCount = 0;
    // encodedBitCount / (8 * inputBytes); > 1 is possible on tiny or
    // single-symbol inputs and is reported, not hidden.
    double compressionRatio = 0.0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Optimal prefix code for the byte distribution of `data`, recoded
// canonically (by length, then symbol) so the codebook is fully
// described by code lengths. A single distinct symbol gets code "0".
// Empty input is an error. Cap: 1e7 bytes.
HuffmanReport buildHuffman(const std::string& data);

struct HuffmanEncodeReport {
    bool valid = false;
    std::string error;
    std::vector<std::uint8_t> encoded;
    long long encodedBitCount = 0;
    [[nodiscard]] std::string describe() const;
};

// Encode new data with an existing codebook; an unseen symbol is an
// error (the codebook does not cover it), never silently dropped.
HuffmanEncodeReport encodeHuffman(const HuffmanReport& model,
                                  const std::string& data);

struct HuffmanDecodeReport {
    bool valid = false;
    std::string error;
    std::string data;
    long long symbolsDecoded = 0;
    [[nodiscard]] std::string describe() const;
};

// Decode exactly bitCount bits; a bit pattern that walks off the
// code tree or ends mid-symbol is an error.
HuffmanDecodeReport decodeHuffman(const HuffmanReport& model,
                                  const std::vector<std::uint8_t>& encoded,
                                  long long bitCount);

// ---------------------------------------------------------------------- NMF
struct NmfOptions {
    int rank = 2;              // basis looks, 1..min(rows, cols), <= 64
    int maxIterations = 500;   // 1..10000
    // Converged when the relative Frobenius-error decrease of one
    // full W+H sweep falls below this.
    double tolerance = 1e-9;
    std::uint64_t seed = 1;    // deterministic initialisation
};

struct NmfReport {
    bool valid = false;
    std::string error;
    int rows = 0, cols = 0, rank = 0;
    int iterations = 0;
    bool converged = false;
    double initialError = 0.0;  // ||V - W H||_F before iterating
    double finalError = 0.0;
    double relativeError = 0.0;  // finalError / ||V||_F (0 if V is zero)
    std::vector<double> errorHistory;  // after each sweep, non-increasing
    // V ~= W * H, all entries >= 0. H rows are normalised to unit L2
    // norm at the end (scale folded into W columns), so basis looks
    // are comparable and W entries carry the intensity.
    std::vector<std::vector<double>> w;  // rows x rank
    std::vector<std::vector<double>> h;  // rank x cols
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Lee-Seung multiplicative updates (Frobenius objective), seeded
// deterministic init. Entries must be finite and >= 0. Caps:
// rows*cols <= 4e6. Local optimum: rank/seed policy is the caller's.
NmfReport factorizeNmf(const std::vector<std::vector<double>>& matrix,
                       const NmfOptions& opts = {});

struct CueBasisReport {
    bool valid = false;
    std::string error;
    std::vector<double> cueNumbers;
    std::vector<ParamId> paramIds;  // columns of the settled matrix
    NmfReport model;                // rows = cues, cols = paramIds
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Basis-look decomposition of the settled cue x parameter matrix
// (tracking/block applied, absent = 0, values clamped to [0,1] with
// a warning). Rank is clamped to min(cues, params) with a warning.
CueBasisReport factorizeCueLooks(const Sequence& seq,
                                 const NmfOptions& opts = {});

// ----------------------------------------------------------- graph colouring
struct ColoringOptions {
    // Branch-and-bound node budget for the exact proof; on exhaustion
    // the best colouring found is returned with exact = false.
    long long searchNodeLimit = 2000000;
};

struct ColoringReport {
    bool valid = false;
    std::string error;
    int nodeCount = 0;
    long long edgeCount = 0;        // input edges (with duplicates)
    long long uniqueEdgeCount = 0;  // after dedup, self-loops excluded
    bool colorable = true;          // false iff a self-loop exists
    std::vector<int> colors;        // per node, 0-based; empty if not
    int colorCount = 0;             // colours used by `colors`
    int chromaticNumber = -1;       // proven minimum; -1 if unproven
    int lowerBound = 0;             // largest clique found
    std::vector<int> cliqueWitness; // one clique of size lowerBound
    int upperBound = 0;             // best colouring found (= colorCount)
    bool exact = false;             // lowerBound == upperBound proven
    long long searchNodes = 0;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// Minimum colouring of an undirected conflict graph: greedy DSATUR
// upper bound, greedy clique lower bound, then DSATUR k-colourability
// branch-and-bound descending from the upper bound. Caps: 2000
// nodes, 2e6 edges; exact search is skipped (warned) above 256
// nodes or 64 colours.
ColoringReport colorGraph(
    int nodeCount, const std::vector<std::pair<int, int>>& edges,
    const ColoringOptions& opts = {});

// -------------------------------------------------------- consistent hashing
struct ConsistentHashOptions {
    int virtualNodesPerNode = 128;  // ring points per node, 1..4096
};

// Key placement ring (FNV-1a + splitmix64, deterministic). Copyable
// value state; membership changes remap only the keys whose ring
// successor changed. Caps: 10000 nodes, 4e6 ring points.
class ConsistentHashRing {
public:
    ConsistentHashRing() = default;
    explicit ConsistentHashRing(
        const std::vector<std::string>& nodes,
        const ConsistentHashOptions& opts = {});

    [[nodiscard]] bool valid() const { return valid_; }
    [[nodiscard]] std::size_t nodeCount() const { return nodes_.size(); }
    [[nodiscard]] std::size_t ringSize() const { return ring_.size(); }
    [[nodiscard]] int virtualNodes() const { return virtualNodes_; }
    [[nodiscard]] std::vector<std::string> nodes() const;

    // False (no state change) on invalid ring, empty/duplicate name,
    // or when the ring-point cap would be exceeded.
    bool addNode(const std::string& node);
    bool removeNode(const std::string& node);  // false if absent
    [[nodiscard]] bool containsNode(const std::string& node) const;

    // Owning node for a key; empty when invalid or the ring is empty.
    [[nodiscard]] std::string owner(const std::string& key) const;
    [[nodiscard]] std::vector<std::string> owners(
        const std::vector<std::string>& keys) const;
    // Keys per node, every node present (zero counts included).
    [[nodiscard]] std::map<std::string, long long> distribution(
        const std::vector<std::string>& keys) const;
    [[nodiscard]] std::string describe() const;

private:
    bool valid_ = false;
    int virtualNodes_ = 0;
    std::set<std::string> nodes_;
    // (ring position, node, virtual index), sorted.
    std::vector<std::tuple<std::uint64_t, std::string, int>> ring_;
    void rebuild();
};

struct HashRemapReport {
    bool valid = false;
    std::string error;
    long long totalKeys = 0;
    long long movedKeys = 0;  // owner differs between the two rings
    double movedFraction = 0.0;
    std::map<std::string, long long> beforeDistribution;
    std::map<std::string, long long> afterDistribution;
    std::vector<std::string> warnings;
    [[nodiscard]] std::string describe() const;
};

// What a membership change costs: build both rings and count keys
// whose owner moves. Cap: 1e6 keys.
HashRemapReport analyzeHashRemap(const std::vector<std::string>& beforeNodes,
                                 const std::vector<std::string>& afterNodes,
                                 const std::vector<std::string>& keys,
                                 const ConsistentHashOptions& opts = {});

// ------------------------------------------------------------------ OR-Set
// A dot uniquely names one add operation: (actor, per-actor counter).
struct Dot {
    std::string actor;
    std::uint64_t counter = 0;
    bool operator==(const Dot&) const = default;
    auto operator<=>(const Dot&) const = default;
};

// Transport form of an OrSet (for sync payloads / persistence).
struct OrSetState {
    std::vector<std::pair<std::string, Dot>> adds;  // (element, dot)
    std::vector<Dot> tombstones;                    // removed dots
};

// Add-wins observed-remove set: remove() tombstones only the add
// dots this replica has observed, so a concurrent add on another
// console survives the merge. Merge is commutative, associative and
// idempotent; replicas that have merged the same states hold the
// same elements. Copyable value state.
class OrSet {
public:
    OrSet() = default;
    explicit OrSet(std::string actorId);

    [[nodiscard]] bool valid() const { return !actor_.empty(); }
    [[nodiscard]] const std::string& actor() const { return actor_; }

    // False on invalid set, empty element, or dot cap (1e6) reached.
    bool add(const std::string& element);
    // False when the element is not currently present (nothing
    // observed to remove) or the input is invalid.
    bool remove(const std::string& element);
    [[nodiscard]] bool contains(const std::string& element) const;
    [[nodiscard]] std::vector<std::string> elements() const;  // sorted
    [[nodiscard]] std::size_t size() const { return elements().size(); }
    [[nodiscard]] long long dotCount() const;        // add dots held
    [[nodiscard]] long long tombstoneCount() const;

    // Union of adds and tombstones. False only when either side is
    // invalid. Merging a state that contains this actor's own dots
    // (e.g. after a restart) advances the local counter past them,
    // so dots are never reused.
    bool merge(const OrSet& other);
    // Highest counter observed per actor (adds and tombstones).
    [[nodiscard]] std::map<std::string, std::uint64_t> versionVector()
        const;
    // Drop tombstoned add dots (and their tombstones) at or below
    // the acknowledged version vector. CALLER GUARANTEE: every
    // replica has merged past `acknowledged`; pruning earlier can
    // resurrect removed elements. Returns dots pruned.
    long long pruneTombstones(
        const std::map<std::string, std::uint64_t>& acknowledged);
    // Same adds and tombstones (actor identity ignored).
    [[nodiscard]] bool sameState(const OrSet& other) const;

    [[nodiscard]] OrSetState exportState() const;
    // Rebuild a replica from a transported state; invalid actor or a
    // malformed dot (empty actor / zero counter) yields an invalid
    // set. Duplicate entries collapse.
    static OrSet fromState(std::string actorId, const OrSetState& state);
    [[nodiscard]] std::string describe() const;

private:
    std::string actor_;
    std::uint64_t counter_ = 0;  // last dot counter issued/observed
    long long dotTotal_ = 0;     // cached sum of adds_ set sizes
    std::map<std::string, std::set<Dot>> adds_;
    std::set<Dot> tombstones_;
};

}  // namespace lumen::play21

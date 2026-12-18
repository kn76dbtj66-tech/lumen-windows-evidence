// LUMEN play21 tests: FFT, decision tree, Aho-Corasick, Huffman, NMF,
// graph colouring, consistent hashing, OR-Set CRDT.
// Build: g++ -std=c++20 -O2 -Wall -Wextra -Iinclude
//        src/playback2/playback2.cpp src/play21/play21.cpp
//        tests/play21/main.cpp -o /tmp/play21_tests
#include "lumen/play21/play21.hpp"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <map>
#include <numeric>
#include <set>

using namespace lumen::play21;
static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::cerr << "FAIL line " << __LINE__ << ": " #cond "\n"; } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::abs((a) - (b)) <= (eps))

static Cue cue(double n, ValueMap v) {
    Cue c; c.number = n; c.values = std::move(v); return c;
}
static ParamValue dim(double v) { return {v, AttrClass::Intensity}; }
static Sequence dimStack(std::vector<double> vals) {
    Sequence s; s.tracking = false;
    for (std::size_t i = 0; i < vals.size(); ++i)
        s.cues.push_back(cue(static_cast<double>(i + 1), {{100, dim(vals[i])}}));
    return s;
}
constexpr double kPi = 3.14159265358979323846;

static void testFft() {
    // Pure sinusoid exactly on bin 4 of 64, amplitude 0.8, offset 0.5.
    std::vector<double> x;
    for (int i = 0; i < 64; ++i)
        x.push_back(0.5 + 0.8 * std::sin(2 * kPi * 4 * i / 64.0));
    FftOptions o; o.sampleRate = 64.0;
    auto r = analyzeFft(x, o);
    CHECK(r.valid && r.n == 64 && r.fftSize == 64 && !r.padded);
    CHECK(r.bins.size() == 33);
    CHECK_NEAR(r.mean, 0.5, 1e-12);
    CHECK_NEAR(r.dcMagnitude, 0.5, 1e-12);
    CHECK_NEAR(r.dominantFrequency, 4.0, 1e-12);
    CHECK_NEAR(r.dominantMagnitude, 0.4, 1e-9);  // amplitude / 2
    CHECK_NEAR(r.spectralCentroid, 4.0, 1e-9);
    CHECK_NEAR(r.timePower, r.parsevalPower, 1e-12);  // Parseval
    CHECK_NEAR(r.timePower, 0.25 + 0.32, 1e-9);       // dc^2 + A^2/2
    CHECK(!r.topNonDc.empty() && r.topNonDc[0].bin == 4);
    CHECK(r.describe().find("fft") != std::string::npos);
    // Remove-mean kills DC, keeps the tone.
    FftOptions om = o; om.removeMean = true;
    auto rm = analyzeFft(x, om);
    CHECK(rm.valid);
    CHECK_NEAR(rm.dcMagnitude, 0.0, 1e-12);
    CHECK_NEAR(rm.dominantFrequency, 4.0, 1e-12);
    // Two tones: top bins ordered by magnitude.
    std::vector<double> two;
    for (int i = 0; i < 128; ++i)
        two.push_back(std::sin(2 * kPi * 3 * i / 128.0) +
                      0.5 * std::sin(2 * kPi * 10 * i / 128.0));
    FftOptions o2; o2.sampleRate = 128.0; o2.topBins = 2;
    auto r2 = analyzeFft(two, o2);
    CHECK(r2.valid && r2.topNonDc.size() == 2);
    CHECK(r2.topNonDc[0].bin == 3 && r2.topNonDc[1].bin == 10);
    CHECK_NEAR(r2.topNonDc[1].magnitude, 0.25, 1e-9);
    // Zero-padding: 100 samples -> 128, warned; refused when off.
    std::vector<double> hundred(100, 0.25);
    auto rp = analyzeFft(hundred, FftOptions{});
    CHECK(rp.valid && rp.padded && rp.fftSize == 128);
    CHECK(!rp.warnings.empty());
    FftOptions noPad; noPad.zeroPadToPowerOfTwo = false;
    CHECK(!analyzeFft(hundred, noPad).valid);
    CHECK(analyzeFft(std::vector<double>(64, 0.25), noPad).valid);
    // Constant series: no non-DC power, dominant undefined.
    auto rc = analyzeFft(std::vector<double>(32, 0.7), FftOptions{});
    CHECK(rc.valid && rc.dominantFrequency == -1.0);
    CHECK(rc.spectralCentroid == -1.0);
    CHECK_NEAR(rc.dcMagnitude, 0.7, 1e-12);
    // Inverse round-trip restores the input.
    auto inv = inverseFft(r.spectrumReal, r.spectrumImag);
    CHECK(inv.valid && inv.values.size() == 64);
    for (int i = 0; i < 64; ++i)
        CHECK_NEAR(inv.values[static_cast<std::size_t>(i)],
                   x[static_cast<std::size_t>(i)], 1e-9);
    CHECK(inv.maxImagResidual < 1e-9);
    // Non-Hermitian spectrum: residual reported, not hidden.
    auto invBad = inverseFft({0, 1, 0, 0}, {0, 0, 0, 0});
    CHECK(invBad.valid && invBad.maxImagResidual > 0.1);
    CHECK(!invBad.warnings.empty());
    // Invalid inputs.
    CHECK(!analyzeFft({1.0}, FftOptions{}).valid);
    FftOptions bad; bad.sampleRate = 0.0;
    CHECK(!analyzeFft(x, bad).valid);
    bad = FftOptions{}; bad.topBins = -1;
    CHECK(!analyzeFft(x, bad).valid);
    double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(!analyzeFft({1.0, nan, 2.0, 3.0}, FftOptions{}).valid);
    CHECK(!inverseFft({1, 2, 3}, {0, 0, 0}).valid);   // not power of 2
    CHECK(!inverseFft({1, 2}, {0}).valid);            // size mismatch
}

static void testCueSpectrum() {
    // Intensity pattern with period 4 cues over 32 cues.
    std::vector<double> vals;
    const double pat[4] = {0.5, 0.9, 0.5, 0.1};  // 0.5+0.4*sin(pi*i/2)
    for (int i = 0; i < 32; ++i) vals.push_back(pat[i % 4]);
    auto r = analyzeCueSpectrum(dimStack(vals));
    CHECK(r.valid && r.trace.size() == 32);
    CHECK_NEAR(r.model.dominantFrequency, 0.25, 1e-12);  // cycles/cue
    CHECK(r.describe().find("cue-spectrum") != std::string::npos);
    Sequence empty;
    CHECK(!analyzeCueSpectrum(empty).valid);
    CHECK(!analyzeCueSpectrum(dimStack({0.5})).valid);  // 1 cue < 2
}

static void testDecisionTree() {
    // XOR-free rule: y = 1 iff x0 > 0.5 (x1 is noise).
    std::vector<std::vector<double>> x;
    std::vector<int> y;
    for (int i = 0; i < 200; ++i) {
        double x0 = (i % 20) / 19.0;
        double x1 = ((i * 37) % 100) / 100.0;
        x.push_back({x0, x1});
        y.push_back(x0 > 0.5 ? 1 : 0);
    }
    auto r = fitDecisionTree(x, y);
    CHECK(r.valid && r.n == 200 && r.featureCount == 2);
    CHECK(r.accuracy == 1.0);
    CHECK(r.leafCount == 2 && r.depth == 1);
    CHECK(r.nodes[0].feature == 0);
    CHECK_NEAR(r.featureImportance[0], 1.0, 1e-12);
    CHECK_NEAR(r.featureImportance[1], 0.0, 1e-12);
    CHECK(r.truePositives + r.trueNegatives == 200);
    CHECK(r.falsePositives == 0 && r.falseNegatives == 0);
    CHECK_NEAR(predictDecisionTreeProbability(r, {0.9, 0.0}), 1.0, 1e-12);
    CHECK_NEAR(predictDecisionTreeProbability(r, {0.1, 0.9}), 0.0, 1e-12);
    CHECK(std::isnan(predictDecisionTreeProbability(r, {0.9})));
    double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(std::isnan(predictDecisionTreeProbability(r, {nan, 0.0})));
    std::string rules = r.rules({"travel", "dwell"});
    CHECK(rules.find("travel <=") != std::string::npos);
    CHECK(r.rules().find("x0 <=") != std::string::npos);
    CHECK(r.rules({"only"}).find("mismatch") != std::string::npos);
    CHECK(r.describe().find("decision-tree") != std::string::npos);
    // Two-level rule needs depth 2; depth cap 1 cannot fit it fully.
    std::vector<std::vector<double>> x2;
    std::vector<int> y2;
    for (int i = 0; i < 400; ++i) {
        double a = (i % 20) / 19.0, b = ((i / 20) % 20) / 19.0;
        x2.push_back({a, b});
        y2.push_back((a > 0.5 && b > 0.5) ? 1 : 0);
    }
    auto deep = fitDecisionTree(x2, y2);
    CHECK(deep.valid && deep.accuracy == 1.0 && deep.depth == 2);
    DecisionTreeOptions shallow; shallow.maxDepth = 1;
    auto sh = fitDecisionTree(x2, y2, shallow);
    CHECK(sh.valid && sh.depth == 1 && sh.accuracy < 1.0);
    // Entropy criterion also fits the simple rule.
    DecisionTreeOptions ent; ent.criterion = SplitCriterion::Entropy;
    auto re = fitDecisionTree(x, y, ent);
    CHECK(re.valid && re.accuracy == 1.0);
    // minSamplesLeaf blocks a split isolating one outlier.
    std::vector<std::vector<double>> xo = {{0}, {0}, {0}, {0}, {10}};
    std::vector<int> yo = {0, 0, 0, 0, 1};
    DecisionTreeOptions leaf; leaf.minSamplesLeaf = 2;
    auto ro = fitDecisionTree(xo, yo, leaf);
    CHECK(ro.valid && ro.leafCount == 1);
    CHECK_NEAR(ro.probabilities[0], 0.2, 1e-12);
    auto ro1 = fitDecisionTree(xo, yo);
    CHECK(ro1.valid && ro1.leafCount == 2 && ro1.accuracy == 1.0);
    // Single class: valid one-leaf tree, warned.
    auto rs = fitDecisionTree({{1}, {2}, {3}}, {1, 1, 1});
    CHECK(rs.valid && rs.leafCount == 1 && !rs.warnings.empty());
    CHECK_NEAR(predictDecisionTreeProbability(rs, {99}), 1.0, 1e-12);
    // maxDepth 0 = stump leaf with base rate.
    DecisionTreeOptions zero; zero.maxDepth = 0;
    auto rz = fitDecisionTree(x, y, zero);
    CHECK(rz.valid && rz.leafCount == 1);
    CHECK_NEAR(rz.probabilities[0],
               static_cast<double>(rz.positives) / rz.n, 1e-12);
    // Invalid inputs.
    CHECK(!fitDecisionTree({}, {}).valid);
    CHECK(!fitDecisionTree({{1}, {2}}, {0}).valid);
    CHECK(!fitDecisionTree({{1}, {2, 3}}, {0, 1}).valid);   // ragged
    CHECK(!fitDecisionTree({{1}, {2}}, {0, 2}).valid);      // label
    CHECK(!fitDecisionTree({{1}, {nan}}, {0, 1}).valid);
    DecisionTreeOptions bad; bad.maxDepth = 33;
    CHECK(!fitDecisionTree(x, y, bad).valid);
    bad = DecisionTreeOptions{}; bad.minSamplesLeaf = 0;
    CHECK(!fitDecisionTree(x, y, bad).valid);
}

static void testAhoCorasick() {
    // Classic overlapping example.
    auto r = searchAhoCorasick("ushers", {"he", "she", "his", "hers"});
    CHECK(r.valid && r.patternCount == 4);
    CHECK(r.totalMatches == 3);  // she, he, hers
    CHECK(r.countsPerPattern[0] == 1);  // he
    CHECK(r.countsPerPattern[1] == 1);  // she
    CHECK(r.countsPerPattern[2] == 0);  // his
    CHECK(r.countsPerPattern[3] == 1);  // hers
    // Scan order: she (end 4, start 1) before he (end 4, start 2).
    CHECK(r.matches[0].patternIndex == 1 && r.matches[0].start == 1);
    CHECK(r.matches[1].patternIndex == 0 && r.matches[1].start == 2);
    CHECK(r.matches[2].patternIndex == 3 && r.matches[2].start == 2);
    CHECK(r.nodeCount <= 2 + 3 + 3 + 4 + 1);
    CHECK(r.describe().find("aho-corasick") != std::string::npos);
    // Self-overlapping pattern: "aa" in "aaaa" = 3.
    auto ro = searchAhoCorasick("aaaa", {"aa"});
    CHECK(ro.valid && ro.totalMatches == 3);
    CHECK(ro.matches[0].start == 0 && ro.matches[2].start == 2);
    // Suffix chain: a, aa, aaa in aaa = 3+2+1 = 6.
    auto rs = searchAhoCorasick("aaa", {"a", "aa", "aaa"});
    CHECK(rs.valid && rs.totalMatches == 6);
    CHECK(rs.countsPerPattern[0] == 3 && rs.countsPerPattern[2] == 1);
    // Case-insensitive ASCII folding.
    AhoCorasickOptions ci; ci.caseSensitive = false;
    auto rc = searchAhoCorasick("Blackout BLACKOUT blackout",
                                {"blackout"}, ci);
    CHECK(rc.valid && rc.totalMatches == 3);
    auto rcs = searchAhoCorasick("Blackout blackout", {"blackout"});
    CHECK(rcs.valid && rcs.totalMatches == 1);
    // Duplicate patterns: kept, warned, both reported.
    auto rd = searchAhoCorasick("go go", {"go", "go"});
    CHECK(rd.valid && rd.totalMatches == 4 && !rd.warnings.empty());
    CHECK(rd.countsPerPattern[0] == 2 && rd.countsPerPattern[1] == 2);
    // Truncation: recording capped, counts exact.
    AhoCorasickOptions cap; cap.maxMatches = 2;
    auto rt = searchAhoCorasick("aaaa", {"aa"}, cap);
    CHECK(rt.valid && rt.truncated && rt.matches.size() == 2);
    CHECK(rt.totalMatches == 3 && rt.countsPerPattern[0] == 3);
    // No match / empty text are valid.
    CHECK(searchAhoCorasick("abc", {"xyz"}).totalMatches == 0);
    CHECK(searchAhoCorasick("", {"a"}).valid);
    // Invalid inputs.
    CHECK(!searchAhoCorasick("abc", {}).valid);
    CHECK(!searchAhoCorasick("abc", {""}).valid);
    CHECK(!searchAhoCorasick("abc", {"a", ""}).valid);
    AhoCorasickOptions bad; bad.maxMatches = -1;
    CHECK(!searchAhoCorasick("abc", {"a"}, bad).valid);
    // Cue-name watch-list.
    Sequence seq; seq.tracking = false;
    Cue c1 = cue(1, {}); c1.name = "Intro strobe build";
    Cue c2 = cue(2, {}); c2.name = "Verse";
    Cue c3 = cue(3.5, {}); c3.name = "STROBE blackout hit";
    seq.cues = {c1, c2, c3};
    AhoCorasickOptions cio; cio.caseSensitive = false;
    auto rn = searchCueNames(seq, {"strobe", "blackout"}, cio);
    CHECK(rn.valid && rn.totalMatches == 3);
    CHECK(rn.countsPerPattern[0] == 2 && rn.countsPerPattern[1] == 1);
    CHECK(rn.matches[0].cueIndex == 0 && rn.matches[0].cueNumber == 1);
    CHECK(rn.matches[2].cueNumber == 3.5);
    CHECK(rn.describe().find("cue-name-search") != std::string::npos);
    Sequence empty;
    CHECK(!searchCueNames(empty, {"x"}).valid);
    CHECK(!searchCueNames(seq, {""}).valid);
}

static void testHuffman() {
    std::string data = "the quick brown fox jumps over the lazy dog "
                       "the the the cue cue go go go blackout";
    auto r = buildHuffman(data);
    CHECK(r.valid && r.inputBytes == static_cast<long long>(data.size()));
    CHECK(r.distinctSymbols > 10);
    // Huffman optimality bounds: H <= avgLen < H + 1.
    CHECK(r.averageCodeLength >= r.entropyBitsPerSymbol - 1e-9);
    CHECK(r.averageCodeLength < r.entropyBitsPerSymbol + 1.0);
    CHECK(r.kraftSum <= 1.0 + 1e-12);
    CHECK(r.compressionRatio < 1.0);
    // Prefix-free: no code is a prefix of another.
    for (std::size_t i = 0; i < r.codes.size(); ++i)
        for (std::size_t j = 0; j < r.codes.size(); ++j)
            if (i != j)
                CHECK(r.codes[j].code.rfind(r.codes[i].code, 0) != 0);
    // Round-trip.
    auto dec = decodeHuffman(r, r.encoded, r.encodedBitCount);
    CHECK(dec.valid && dec.data == data);
    CHECK(dec.symbolsDecoded == r.inputBytes);
    CHECK(r.describe().find("huffman") != std::string::npos);
    // Most frequent symbol gets a shortest code.
    int maxFreq = 0, minLen = 100;
    for (auto& c : r.codes) {
        maxFreq = std::max(maxFreq, static_cast<int>(c.frequency));
        minLen = std::min(minLen, c.length);
    }
    for (auto& c : r.codes)
        if (static_cast<int>(c.frequency) == maxFreq)
            CHECK(c.length == minLen);
    // Known small case: frequencies a:4 b:2 c:1 d:1 -> lengths
    // a=1, b=2, c=3, d=3; avg = (4+4+3+3)/8 = 1.75.
    auto rk = buildHuffman("aaaabbcd");
    CHECK(rk.valid && rk.distinctSymbols == 4);
    CHECK_NEAR(rk.averageCodeLength, 1.75, 1e-12);
    CHECK_NEAR(rk.kraftSum, 1.0, 1e-12);
    std::map<int, int> lenOf;
    for (auto& c : rk.codes) lenOf[c.symbol] = c.length;
    CHECK(lenOf['a'] == 1 && lenOf['b'] == 2);
    CHECK(lenOf['c'] == 3 && lenOf['d'] == 3);
    auto deck = decodeHuffman(rk, rk.encoded, rk.encodedBitCount);
    CHECK(deck.valid && deck.data == "aaaabbcd");
    // Uniform 4 symbols: all lengths 2, entropy 2.
    auto ru = buildHuffman("abcdabcd");
    CHECK(ru.valid);
    CHECK_NEAR(ru.entropyBitsPerSymbol, 2.0, 1e-12);
    CHECK_NEAR(ru.averageCodeLength, 2.0, 1e-12);
    // Single symbol.
    auto r1 = buildHuffman("aaaaa");
    CHECK(r1.valid && r1.distinctSymbols == 1);
    CHECK(r1.codes[0].code == "0" && r1.encodedBitCount == 5);
    CHECK_NEAR(r1.entropyBitsPerSymbol, 0.0, 1e-12);
    auto dec1 = decodeHuffman(r1, r1.encoded, r1.encodedBitCount);
    CHECK(dec1.valid && dec1.data == "aaaaa");
    // Encode new data with the codebook; unseen symbol errors.
    auto enc = encodeHuffman(rk, "abcd");
    CHECK(enc.valid);
    auto dec2 = decodeHuffman(rk, enc.encoded, enc.encodedBitCount);
    CHECK(dec2.valid && dec2.data == "abcd");
    CHECK(!encodeHuffman(rk, "abz").valid);
    // Decode errors: mid-symbol end, bitCount out of range, off-tree.
    CHECK(!decodeHuffman(rk, rk.encoded, rk.encodedBitCount - 1).valid);
    CHECK(!decodeHuffman(rk, rk.encoded, rk.encodedBitCount + 100).valid);
    CHECK(!decodeHuffman(r1, std::vector<std::uint8_t>{0xFF}, 1).valid);
    // Binary bytes incl. NUL and 0xFF round-trip.
    std::string bin;
    for (int i = 0; i < 256; ++i) bin.push_back(static_cast<char>(i));
    bin += bin;
    auto rb = buildHuffman(bin);
    CHECK(rb.valid && rb.distinctSymbols == 256);
    auto decb = decodeHuffman(rb, rb.encoded, rb.encodedBitCount);
    CHECK(decb.valid && decb.data == bin);
    // Invalid inputs.
    CHECK(!buildHuffman("").valid);
    HuffmanReport emptyModel;
    CHECK(!encodeHuffman(emptyModel, "a").valid);
    CHECK(!decodeHuffman(emptyModel, {}, 0).valid);
}

static void testNmf() {
    // Exact rank-2 nonnegative matrix: W0 (6x2) * H0 (2x5).
    std::vector<std::vector<double>> w0 = {
        {1, 0}, {0.5, 0.5}, {0, 1}, {0.8, 0.2}, {0.2, 0.9}, {1, 1}};
    std::vector<std::vector<double>> h0 = {
        {1, 0.2, 0, 0.5, 0.1}, {0, 0.3, 1, 0.5, 0.9}};
    std::vector<std::vector<double>> v(6, std::vector<double>(5, 0.0));
    for (int i = 0; i < 6; ++i)
        for (int j = 0; j < 5; ++j)
            v[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] =
                w0[static_cast<std::size_t>(i)][0] *
                    h0[0][static_cast<std::size_t>(j)] +
                w0[static_cast<std::size_t>(i)][1] *
                    h0[1][static_cast<std::size_t>(j)];
    NmfOptions o; o.rank = 2; o.maxIterations = 2000; o.tolerance = 1e-12;
    auto r = factorizeNmf(v, o);
    CHECK(r.valid && r.rows == 6 && r.cols == 5 && r.rank == 2);
    CHECK(r.relativeError < 0.01);
    CHECK(r.finalError < r.initialError);
    // Error history non-increasing (Lee-Seung monotonicity).
    for (std::size_t i = 1; i < r.errorHistory.size(); ++i)
        CHECK(r.errorHistory[i] <= r.errorHistory[i - 1] + 1e-9);
    // Factors nonnegative; H rows unit L2; reconstruction matches.
    for (auto& row : r.w) for (double val : row) CHECK(val >= 0.0);
    for (auto& row : r.h) {
        double n = 0.0;
        for (double val : row) { CHECK(val >= 0.0); n += val * val; }
        CHECK_NEAR(std::sqrt(n), 1.0, 1e-9);
    }
    double reconErr = 0.0;
    for (int i = 0; i < 6; ++i)
        for (int j = 0; j < 5; ++j) {
            double approx = r.w[static_cast<std::size_t>(i)][0] *
                                r.h[0][static_cast<std::size_t>(j)] +
                            r.w[static_cast<std::size_t>(i)][1] *
                                r.h[1][static_cast<std::size_t>(j)];
            double d = v[static_cast<std::size_t>(i)]
                        [static_cast<std::size_t>(j)] - approx;
            reconErr += d * d;
        }
    CHECK_NEAR(std::sqrt(reconErr), r.finalError, 1e-6);
    CHECK(r.describe().find("nmf") != std::string::npos);
    // Deterministic: same seed, same factors.
    auto rAgain = factorizeNmf(v, o);
    CHECK(rAgain.w == r.w && rAgain.h == r.h);
    // Rank 1 cannot fit rank-2 data as well.
    NmfOptions o1 = o; o1.rank = 1;
    auto r1 = factorizeNmf(v, o1);
    CHECK(r1.valid && r1.relativeError > r.relativeError);
    // Zero matrix.
    auto rz = factorizeNmf({{0, 0}, {0, 0}}, NmfOptions{});
    CHECK(rz.valid && rz.finalError == 0.0 && rz.converged);
    // Invalid inputs.
    CHECK(!factorizeNmf({}, NmfOptions{}).valid);
    CHECK(!factorizeNmf({{1, -0.5}, {0, 1}}, NmfOptions{}).valid);
    CHECK(!factorizeNmf({{1, 2}, {3}}, NmfOptions{}).valid);  // ragged
    NmfOptions bad; bad.rank = 3;  // > min(2,2)
    CHECK(!factorizeNmf({{1, 0}, {0, 1}}, bad).valid);
    bad = NmfOptions{}; bad.maxIterations = 0;
    CHECK(!factorizeNmf({{1, 0}, {0, 1}}, bad).valid);
    double nan = std::numeric_limits<double>::quiet_NaN();
    CHECK(!factorizeNmf({{1, nan}, {0, 1}}, NmfOptions{}).valid);
    // Cue basis looks: two fixture groups alternating.
    Sequence seq; seq.tracking = false;
    for (int i = 0; i < 12; ++i) {
        double a = (i % 2 == 0) ? 0.9 : 0.1;
        double b = (i % 2 == 0) ? 0.1 : 0.9;
        seq.cues.push_back(cue(i + 1, {{100, dim(a)}, {101, dim(a)},
                                       {200, dim(b)}, {201, dim(b)}}));
    }
    NmfOptions oc; oc.rank = 2; oc.maxIterations = 1000;
    auto rc = factorizeCueLooks(seq, oc);
    CHECK(rc.valid && rc.paramIds.size() == 4);
    CHECK(rc.model.relativeError < 0.05);
    CHECK(rc.describe().find("cue-basis") != std::string::npos);
    // Rank clamped with warning.
    NmfOptions big; big.rank = 10;
    auto rClamp = factorizeCueLooks(seq, big);
    CHECK(rClamp.valid && rClamp.model.rank == 4);
    CHECK(!rClamp.warnings.empty());
    Sequence empty;
    CHECK(!factorizeCueLooks(empty, oc).valid);
    Sequence noParams; noParams.cues = {cue(1, {}), cue(2, {})};
    CHECK(!factorizeCueLooks(noParams, oc).valid);
}

static bool properColoring(int n,
                           const std::vector<std::pair<int, int>>& edges,
                           const std::vector<int>& colors) {
    if (static_cast<int>(colors.size()) != n) return false;
    for (int c : colors) if (c < 0) return false;
    for (auto [a, b] : edges)
        if (a != b && colors[static_cast<std::size_t>(a)] ==
                          colors[static_cast<std::size_t>(b)])
            return false;
    return true;
}

static void testColoring() {
    // Empty graph and edgeless graph.
    auto r0 = colorGraph(0, {});
    CHECK(r0.valid && r0.chromaticNumber == 0 && r0.exact);
    auto rE = colorGraph(5, {});
    CHECK(rE.valid && rE.chromaticNumber == 1 && rE.colorCount == 1);
    // Path: bipartite, 2 colours.
    std::vector<std::pair<int, int>> path = {{0,1},{1,2},{2,3},{3,4}};
    auto rp = colorGraph(5, path);
    CHECK(rp.valid && rp.exact && rp.chromaticNumber == 2);
    CHECK(properColoring(5, path, rp.colors));
    // Odd cycle C5: chromatic 3, clique bound only 2 (search proves).
    std::vector<std::pair<int, int>> c5 = {{0,1},{1,2},{2,3},{3,4},{4,0}};
    auto rc5 = colorGraph(5, c5);
    CHECK(rc5.valid && rc5.exact && rc5.chromaticNumber == 3);
    CHECK(rc5.lowerBound == 2 && rc5.upperBound == 3);
    CHECK(properColoring(5, c5, rc5.colors));
    CHECK(rc5.describe().find("coloring") != std::string::npos);
    // Complete graph K6: chromatic 6 from the clique bound alone.
    std::vector<std::pair<int, int>> k6;
    for (int i = 0; i < 6; ++i)
        for (int j = i + 1; j < 6; ++j) k6.emplace_back(i, j);
    auto rk = colorGraph(6, k6);
    CHECK(rk.valid && rk.exact && rk.chromaticNumber == 6);
    CHECK(rk.cliqueWitness.size() == 6);
    CHECK(properColoring(6, k6, rk.colors));
    // Petersen graph: chromatic number 3 (classic).
    std::vector<std::pair<int, int>> petersen = {
        {0,1},{1,2},{2,3},{3,4},{4,0},          // outer pentagon
        {5,7},{7,9},{9,6},{6,8},{8,5},          // inner star
        {0,5},{1,6},{2,7},{3,8},{4,9}};         // spokes
    auto rpet = colorGraph(10, petersen);
    CHECK(rpet.valid && rpet.exact && rpet.chromaticNumber == 3);
    CHECK(properColoring(10, petersen, rpet.colors));
    // Crown graph (bipartite, greedy-unfriendly ordering): 2.
    std::vector<std::pair<int, int>> crown;
    for (int i = 0; i < 6; ++i)
        for (int j = 0; j < 6; ++j)
            if (i != j) crown.emplace_back(i, 6 + j);
    auto rcr = colorGraph(12, crown);
    CHECK(rcr.valid && rcr.exact && rcr.chromaticNumber == 2);
    CHECK(properColoring(12, crown, rcr.colors));
    // Duplicate / reversed edges deduped.
    auto rd = colorGraph(3, {{0,1},{1,0},{0,1},{1,2}});
    CHECK(rd.valid && rd.edgeCount == 4 && rd.uniqueEdgeCount == 2);
    // Self-loop: valid report, uncolorable.
    auto rsl = colorGraph(3, {{0,1},{2,2}});
    CHECK(rsl.valid && !rsl.colorable && rsl.colors.empty());
    // Node limit exhaustion: best colouring kept, exact = false.
    // (Mycielski-style hard instance would be ideal; a zero budget on
    // C5 exercises the same path deterministically.)
    ColoringOptions zero; zero.searchNodeLimit = 0;
    auto rz = colorGraph(5, c5, zero);
    CHECK(rz.valid && !rz.exact && rz.chromaticNumber == -1);
    CHECK(properColoring(5, c5, rz.colors));
    CHECK(!rz.warnings.empty());
    // Invalid inputs.
    CHECK(!colorGraph(-1, {}).valid);
    CHECK(!colorGraph(3, {{0, 3}}).valid);
    CHECK(!colorGraph(3, {{-1, 2}}).valid);
    ColoringOptions bad; bad.searchNodeLimit = -1;
    CHECK(!colorGraph(3, {}, bad).valid);
}

static void testConsistentHash() {
    std::vector<std::string> nodes = {"main", "backup", "spare"};
    ConsistentHashRing ring(nodes);
    CHECK(ring.valid() && ring.nodeCount() == 3);
    CHECK(ring.ringSize() == 3 * 128);
    CHECK(ring.containsNode("main") && !ring.containsNode("ghost"));
    CHECK(ring.describe().find("consistent-hash") != std::string::npos);
    // Deterministic ownership; every key lands on a real node.
    std::vector<std::string> keys;
    for (int i = 0; i < 3000; ++i) keys.push_back("seq-" + std::to_string(i));
    auto owners = ring.owners(keys);
    CHECK(owners.size() == keys.size());
    for (std::size_t i = 0; i < keys.size(); ++i) {
        CHECK(ring.containsNode(owners[i]));
        CHECK(ring.owner(keys[i]) == owners[i]);
    }
    // Distribution covers all nodes and sums to the key count, and is
    // roughly balanced with 128 vnodes (each within 20%..47%).
    auto dist = ring.distribution(keys);
    long long sum = 0;
    for (auto& [node, count] : dist) {
        sum += count;
        double frac = static_cast<double>(count) / keys.size();
        CHECK(frac > 0.20 && frac < 0.47);
    }
    CHECK(sum == 3000 && dist.size() == 3);
    // Adding a 4th node remaps ~1/4 of keys, and every moved key
    // moves TO the new node (the consistent-hashing property).
    std::vector<std::string> four = {"main", "backup", "spare", "tour"};
    auto remap = analyzeHashRemap(nodes, four, keys);
    CHECK(remap.valid && remap.totalKeys == 3000);
    CHECK(remap.movedFraction > 0.10 && remap.movedFraction < 0.45);
    ConsistentHashRing ring4(four);
    for (const std::string& k : keys)
        if (ring.owner(k) != ring4.owner(k))
            CHECK(ring4.owner(k) == "tour");
    CHECK(remap.describe().find("hash-remap") != std::string::npos);
    // Removing a node: only its keys move, none move to it.
    auto remapDown = analyzeHashRemap(four, nodes, keys);
    CHECK(remapDown.valid && remapDown.movedKeys == remap.movedKeys);
    // Identical membership moves nothing.
    auto remapSame = analyzeHashRemap(nodes, nodes, keys);
    CHECK(remapSame.valid && remapSame.movedKeys == 0);
    // Incremental add/remove matches a freshly built ring.
    ConsistentHashRing inc(nodes);
    CHECK(inc.addNode("tour"));
    CHECK(!inc.addNode("tour"));       // duplicate
    CHECK(!inc.addNode(""));           // empty
    for (const std::string& k : keys) CHECK(inc.owner(k) == ring4.owner(k));
    CHECK(inc.removeNode("tour"));
    CHECK(!inc.removeNode("tour"));    // already gone
    for (const std::string& k : keys) CHECK(inc.owner(k) == ring.owner(k));
    // Single node owns everything; empty ring owns nothing.
    ConsistentHashRing solo({"only"});
    CHECK(solo.valid() && solo.owner("anything") == "only");
    ConsistentHashRing emptyRing(std::vector<std::string>{});
    CHECK(emptyRing.valid() && emptyRing.owner("x").empty());
    auto remapEmpty = analyzeHashRemap({}, nodes, keys);
    CHECK(remapEmpty.valid && remapEmpty.movedKeys == 3000);
    CHECK(!remapEmpty.warnings.empty());
    // Invalid constructions.
    CHECK(!ConsistentHashRing({"a", "a"}).valid());
    CHECK(!ConsistentHashRing({""}).valid());
    ConsistentHashOptions bad; bad.virtualNodesPerNode = 0;
    CHECK(!ConsistentHashRing(nodes, bad).valid());
    CHECK(!analyzeHashRemap({"a", "a"}, nodes, keys).valid);
    // More vnodes -> tighter balance (deterministic, loose bound).
    ConsistentHashOptions many; many.virtualNodesPerNode = 1024;
    ConsistentHashRing tight(nodes, many);
    auto distTight = tight.distribution(keys);
    for (auto& [node, count] : distTight) {
        double frac = static_cast<double>(count) / keys.size();
        CHECK(frac > 0.27 && frac < 0.40);
    }
}

static void testOrSet() {
    OrSet main("main"), backup("backup");
    CHECK(main.valid() && main.size() == 0);
    CHECK(main.add("exec-1"));
    CHECK(main.add("exec-2"));
    CHECK(!main.add(""));  // empty element
    CHECK(main.contains("exec-1") && main.size() == 2);
    CHECK(backup.merge(main));
    CHECK(backup.elements() == main.elements());
    // Concurrent add vs remove: add wins (observed-remove semantics).
    CHECK(backup.remove("exec-1"));       // backup observed main's add
    CHECK(main.add("exec-1"));            // main re-adds concurrently
    CHECK(main.merge(backup));
    CHECK(backup.merge(main));
    CHECK(main.contains("exec-1") && backup.contains("exec-1"));
    CHECK(main.sameState(backup));
    // Observed remove sticks when there is no concurrent add.
    CHECK(main.remove("exec-2"));
    CHECK(backup.merge(main));
    CHECK(!backup.contains("exec-2"));
    CHECK(!main.remove("exec-2"));        // already absent
    CHECK(!main.remove("never-added"));
    CHECK(main.describe().find("or-set") != std::string::npos);
    // Convergence under merge order: three replicas, shuffled merges.
    OrSet a("a"), b("b"), c("c");
    a.add("x"); a.add("y");
    b.add("y"); b.add("z");
    c.add("w");
    b.merge(c);            // b sees w
    CHECK(b.remove("w"));  // ... and removes it
    OrSet ab = a; ab.merge(b); ab.merge(c);
    OrSet ba = b; ba.merge(a); ba.merge(c);
    OrSet ca = c; ca.merge(a); ca.merge(b);
    CHECK(ab.elements() == ba.elements());
    CHECK(ab.elements() == ca.elements());
    CHECK(ab.sameState(ba) && ab.sameState(ca));
    CHECK(ab.contains("x") && ab.contains("y") && ab.contains("z"));
    CHECK(!ab.contains("w"));
    // Idempotent merge.
    OrSet before = ab;
    CHECK(ab.merge(ab) && ab.sameState(before));
    CHECK(ab.merge(ba) && ab.sameState(before));
    // Version vector tracks highest counter per actor.
    auto vv = ab.versionVector();
    CHECK(vv["a"] == 2 && vv["b"] == 2 && vv["c"] == 1);
    // Export / import round-trip; imported replica keeps converging.
    OrSet restored = OrSet::fromState("backup", ab.exportState());
    CHECK(restored.valid() && restored.sameState(ab));
    CHECK(restored.elements() == ab.elements());
    // Malformed states are rejected.
    OrSetState badState;
    badState.adds.emplace_back("x", Dot{"", 1});
    CHECK(!OrSet::fromState("main", badState).valid());
    badState.adds.clear();
    badState.tombstones.push_back(Dot{"a", 0});
    CHECK(!OrSet::fromState("main", badState).valid());
    CHECK(!OrSet::fromState("", ab.exportState()).valid());
    CHECK(!OrSet("").valid());
    OrSet invalid;
    CHECK(!invalid.add("x") && !main.merge(invalid));
    // Counter never reused after importing own dots (restart case):
    // main issued counters 1..3 above; a restored "main" must issue 4.
    OrSet restarted = OrSet::fromState("main", main.exportState());
    auto vvMain = main.versionVector();
    CHECK(restarted.add("exec-9"));
    auto vvRestarted = restarted.versionVector();
    CHECK(vvRestarted["main"] == vvMain["main"] + 1);
    // Tombstone pruning after acknowledgement: elements unchanged,
    // state shrinks, and merging a fully-pruned peer still converges
    // for present elements.
    OrSet p("p"), q("q");
    p.add("keep"); p.add("drop");
    q.merge(p);
    CHECK(q.remove("drop"));
    p.merge(q);
    CHECK(p.tombstoneCount() == 1 && !p.contains("drop"));
    auto ack = p.versionVector();
    long long pruned = p.pruneTombstones(ack);
    CHECK(pruned == 1 && p.tombstoneCount() == 0);
    CHECK(p.contains("keep") && !p.contains("drop"));
    CHECK(p.elements() == q.elements());
    // Pruning with an empty ack removes nothing.
    OrSet p2("p2"), q2("q2");
    p2.add("drop");
    q2.merge(p2);
    q2.remove("drop");
    p2.merge(q2);
    CHECK(p2.pruneTombstones({}) == 0);
    CHECK(p2.tombstoneCount() == 1);
}

static void testPerf() {
    using Clock = std::chrono::steady_clock;
    auto t0 = Clock::now();
    std::clock_t cpu0 = std::clock();
    // FFT 65536.
    std::vector<double> x(65536);
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = std::sin(2 * kPi * 440 * static_cast<double>(i) / 65536.0);
    FftOptions fo; fo.sampleRate = 65536.0;
    auto fr = analyzeFft(x, fo);
    CHECK(fr.valid && fr.dominantFrequency == 440.0);
    // Decision tree n=20000 d=8.
    std::vector<std::vector<double>> tx;
    std::vector<int> ty;
    for (int i = 0; i < 20000; ++i) {
        std::vector<double> row;
        for (int f = 0; f < 8; ++f)
            row.push_back(((i * (f + 3) * 2654435761u) >> 8) % 1000 / 1000.0);
        tx.push_back(row);
        ty.push_back((row[0] + row[1] > 1.0) ? 1 : 0);
    }
    auto tr = fitDecisionTree(tx, ty);
    CHECK(tr.valid && tr.accuracy > 0.9);
    // Aho-Corasick: 1 MB text, 1000 patterns.
    std::string text;
    text.reserve(1000000);
    while (text.size() < 1000000)
        text += "cue go blackout strobe verse chorus bridge ";
    std::vector<std::string> patterns;
    for (int i = 0; i < 1000; ++i)
        patterns.push_back("pattern-" + std::to_string(i));
    patterns.push_back("blackout");
    patterns.push_back("strobe");
    auto ac = searchAhoCorasick(text, patterns);
    CHECK(ac.valid && ac.countsPerPattern.back() > 10000);
    // Huffman 1 MB.
    auto hf = buildHuffman(text);
    CHECK(hf.valid);
    auto dec = decodeHuffman(hf, hf.encoded, hf.encodedBitCount);
    CHECK(dec.valid && dec.data == text);
    // NMF 200x100 rank 8.
    std::vector<std::vector<double>> m(200, std::vector<double>(100));
    for (int i = 0; i < 200; ++i)
        for (int j = 0; j < 100; ++j)
            m[static_cast<std::size_t>(i)][static_cast<std::size_t>(j)] =
                ((i * 31 + j * 17) % 97) / 97.0;
    NmfOptions no; no.rank = 8; no.maxIterations = 100;
    auto nm = factorizeNmf(m, no);
    CHECK(nm.valid && nm.finalError < nm.initialError);
    // Colouring: random-ish 80-node graph, average degree ~8.
    std::vector<std::pair<int, int>> edges;
    std::uint64_t state = 42;
    auto rnd = [&]() {
        state = state * 6364136223846793005ULL + 1442695040888963407ULL;
        return state >> 33;
    };
    for (int i = 0; i < 80; ++i)
        for (int j = i + 1; j < 80; ++j)
            if (rnd() % 10 == 0) edges.emplace_back(i, j);
    auto col = colorGraph(80, edges);
    CHECK(col.valid && properColoring(80, edges, col.colors));
    // Consistent hashing 200k keys.
    std::vector<std::string> keys;
    for (int i = 0; i < 200000; ++i) keys.push_back("k" + std::to_string(i));
    auto remap = analyzeHashRemap({"a", "b", "c"}, {"a", "b", "c", "d"}, keys);
    CHECK(remap.valid && remap.movedFraction > 0.15 &&
          remap.movedFraction < 0.40);
    // OR-Set 50k adds + merge.
    OrSet big1("big1"), big2("big2");
    for (int i = 0; i < 50000; ++i) big1.add("el-" + std::to_string(i));
    CHECK(big2.merge(big1) && big2.size() == 50000);
    auto wallMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                      Clock::now() - t0)
                      .count();
    // Budget is on process CPU time: wall time on a shared CI box
    // measures the scheduler, not this code.
    long long cpuMs = static_cast<long long>(
        1000.0 * static_cast<double>(std::clock() - cpu0) /
        static_cast<double>(CLOCKS_PER_SEC));
    std::cout << "perf: " << cpuMs << " ms cpu (" << wallMs
              << " ms wall)\n";
    CHECK(cpuMs < 5000);
}

int main() {
    testFft();
    testCueSpectrum();
    testDecisionTree();
    testAhoCorasick();
    testHuffman();
    testNmf();
    testColoring();
    testConsistentHash();
    testOrSet();
    testPerf();
    std::cout << "play21: " << g_checks << " checks, " << g_failures
              << " failures\n";
    return g_failures == 0 ? 0 : 1;
}

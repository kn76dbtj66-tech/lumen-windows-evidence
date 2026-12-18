#include "lumen/audio22/code22.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <sstream>

namespace lumen::audio22 {
namespace {
// GF(256) tables, generator 2, polynomial 0x11d.
struct GfTables {
    std::array<std::uint8_t, 512> exp{};
    std::array<std::uint8_t, 256> log{};
    GfTables() {
        int x = 1;
        for (int i = 0; i < 255; ++i) {
            exp[i] = std::uint8_t(x);
            log[x] = std::uint8_t(i);
            x <<= 1;
            if (x & 0x100) x ^= 0x11d;
        }
        for (int i = 255; i < 512; ++i) exp[i] = exp[i - 255];
        log[0] = 0;
    }
};
const GfTables& gf() { static const GfTables t; return t; }

// Evaluate at x the degree<k polynomial taking values data[i] at points
// 2^i (i<k), by Lagrange interpolation over GF(256).
std::uint8_t rsEvalAt(const Bytes22& data, std::uint8_t x) {
    int k = int(data.size());
    for (int i = 0; i < k; ++i)
        if (x == gfPow22(2, i)) return data[i];
    std::uint8_t sum = 0;
    for (int i = 0; i < k; ++i) {
        std::uint8_t xi = gfPow22(2, i);
        std::uint8_t num = 1, den = 1;
        for (int j = 0; j < k; ++j) {
            if (j == i) continue;
            std::uint8_t xj = gfPow22(2, j);
            num = gfMul22(num, std::uint8_t(x ^ xj));
            den = gfMul22(den, std::uint8_t(xi ^ xj));
        }
        sum ^= gfMul22(data[i], gfDiv22(num, den));
    }
    return sum;
}

// Solve A z = b over GF(256) (rectangular). Free variables set to 0.
// Returns false if inconsistent.
bool gfSolve(std::vector<Bytes22> a, Bytes22 b, Bytes22& z) {
    int rows = int(a.size());
    int cols = rows ? int(a[0].size()) : 0;
    z.assign(cols, 0);
    std::vector<int> pivotColOfRow;
    int r = 0;
    for (int c = 0; c < cols && r < rows; ++c) {
        int piv = -1;
        for (int i = r; i < rows; ++i) if (a[i][c] != 0) { piv = i; break; }
        if (piv < 0) continue;
        std::swap(a[piv], a[r]); std::swap(b[piv], b[r]);
        std::uint8_t inv = gfInv22(a[r][c]);
        for (int j = c; j < cols; ++j) a[r][j] = gfMul22(a[r][j], inv);
        b[r] = gfMul22(b[r], inv);
        for (int i = 0; i < rows; ++i) {
            if (i == r || a[i][c] == 0) continue;
            std::uint8_t factor = a[i][c];
            for (int j = c; j < cols; ++j)
                a[i][j] ^= gfMul22(factor, a[r][j]);
            b[i] ^= gfMul22(factor, b[r]);
        }
        pivotColOfRow.push_back(c);
        ++r;
    }
    for (int i = 0; i < rows; ++i) {
        bool allZero = true;
        for (int j = 0; j < cols; ++j) if (a[i][j] != 0) allZero = false;
        if (allZero && b[i] != 0) return false;
    }
    for (int i = 0; i < int(pivotColOfRow.size()); ++i)
        z[pivotColOfRow[i]] = b[i];
    return true;
}
}  // namespace

std::uint8_t gfMul22(std::uint8_t a, std::uint8_t b) {
    if (a == 0 || b == 0) return 0;
    return gf().exp[gf().log[a] + gf().log[b]];
}
std::uint8_t gfDiv22(std::uint8_t a, std::uint8_t b) {
    if (a == 0 || b == 0) return 0;
    return gf().exp[gf().log[a] + 255 - gf().log[b]];
}
std::uint8_t gfInv22(std::uint8_t a) {
    if (a == 0) return 0;
    return gf().exp[255 - gf().log[a]];
}
std::uint8_t gfPow22(std::uint8_t a, int e) {
    if (a == 0) return e == 0 ? 1 : 0;
    int v = (gf().log[a] * (e % 255)) % 255;
    if (v < 0) v += 255;
    return gf().exp[v];
}

Bytes22 rsEncode22(const Bytes22& data, int nsym) {
    int k = int(data.size());
    if (k < 1 || nsym < 1 || k + nsym > 255) return {};
    Bytes22 out = data;
    for (int i = 0; i < nsym; ++i)
        out.push_back(rsEvalAt(data, gfPow22(2, k + i)));
    return out;
}
bool rsCheck22(const Bytes22& codeword, int nsym) {
    int n = int(codeword.size());
    if (nsym < 1 || n <= nsym || n > 255) return false;
    Bytes22 data(codeword.begin(), codeword.begin() + (n - nsym));
    return rsEncode22(data, nsym) == codeword;
}

RsDecode22 rsDecode22(const Bytes22& codeword, int nsym,
                      const std::vector<int>& erasurePos) {
    RsDecode22 res;
    int n = int(codeword.size());
    if (nsym < 1 || n <= nsym || n > 255) return res;
    int k = n - nsym;
    std::vector<bool> erased(n, false);
    for (int p : erasurePos) {
        if (p < 0 || p >= n) return res;
        if (!erased[p]) { erased[p] = true; ++res.erasures; }
    }
    if (res.erasures > nsym) return res;
    std::vector<int> keep;
    for (int i = 0; i < n; ++i) if (!erased[i]) keep.push_back(i);
    int eMax = (nsym - res.erasures) / 2;

    // Berlekamp-Welch for e = eMax .. 0; accept the first candidate whose
    // re-encoding lies within e of the received word (bounded distance).
    for (int e = eMax; e >= 0; --e) {
        int qDeg = k + e;        // Q coefficients q_0..q_{k+e-1}
        int cols = qDeg + e;     // plus E coefficients e_0..e_{e-1} (E_e = 1)
        std::vector<Bytes22> a;
        Bytes22 b;
        for (int idx : keep) {
            std::uint8_t x = gfPow22(2, idx);
            std::uint8_t y = codeword[idx];
            Bytes22 row(cols, 0);
            std::uint8_t xp = 1;
            for (int j = 0; j < qDeg; ++j) { row[j] = xp; xp = gfMul22(xp, x); }
            xp = 1;
            for (int j = 0; j < e; ++j) {
                row[qDeg + j] = gfMul22(y, xp);  // Q(x) + y*E_low(x) = y*x^e
                xp = gfMul22(xp, x);
            }
            a.push_back(row);
            b.push_back(gfMul22(y, gfPow22(x, e)));
        }
        Bytes22 z;
        if (!gfSolve(a, b, z)) continue;
        // Divide Q by E (coefficients low->high); remainder must vanish.
        Bytes22 q(z.begin(), z.begin() + qDeg);
        Bytes22 ecoef(z.begin() + qDeg, z.end());
        ecoef.push_back(1);  // monic degree e
        Bytes22 quot(std::max(0, qDeg - e), 0);
        Bytes22 rem = q;
        for (int deg = qDeg - 1; deg >= e; --deg) {
            std::uint8_t coef = rem[deg];  // E monic
            if (deg - e < int(quot.size())) quot[deg - e] = coef;
            if (coef == 0) continue;
            for (int j = 0; j <= e; ++j)
                rem[deg - e + j] ^= gfMul22(coef, ecoef[j]);
        }
        bool remZero = true;
        for (int j = 0; j < e && j < int(rem.size()); ++j)
            if (rem[j] != 0) remZero = false;
        if (!remZero) continue;
        // P = quotient, degree < k; data = P at points 2^0..2^(k-1).
        Bytes22 data(k, 0);
        for (int i = 0; i < k; ++i) {
            std::uint8_t x = gfPow22(2, i), xp = 1, sum = 0;
            for (std::uint8_t coef : quot) { sum ^= gfMul22(coef, xp); xp = gfMul22(xp, x); }
            data[i] = sum;
        }
        Bytes22 reenc = rsEncode22(data, nsym);
        int diff = 0;
        for (int i = 0; i < n; ++i)
            if (!erased[i] && reenc[i] != codeword[i]) ++diff;
        if (diff <= e) {
            res.data = data;
            res.ok = true;
            res.errorsCorrected = diff;
            return res;
        }
    }
    return res;
}

std::uint8_t hammingEncode22(int nibble) {
    int d[4] = {nibble & 1, (nibble >> 1) & 1, (nibble >> 2) & 1, (nibble >> 3) & 1};
    // positions 1..7 (index 0..6): p1 p2 d1 p4 d2 d3 d4
    int pos[8] = {0, 0, d[0], 0, d[1], d[2], d[3], 0};
    pos[0] = pos[2] ^ pos[4] ^ pos[6];
    pos[1] = pos[2] ^ pos[5] ^ pos[6];
    pos[3] = pos[4] ^ pos[5] ^ pos[6];
    int overall = 0;
    for (int i = 0; i < 7; ++i) overall ^= pos[i];
    pos[7] = overall;
    std::uint8_t code = 0;
    for (int i = 0; i < 8; ++i) if (pos[i]) code |= std::uint8_t(1u << i);
    return code;
}
HammingDecode22 hammingDecode22(std::uint8_t code) {
    HammingDecode22 r;
    int pos[8];
    for (int i = 0; i < 8; ++i) pos[i] = (code >> i) & 1;
    int s1 = pos[0] ^ pos[2] ^ pos[4] ^ pos[6];
    int s2 = pos[1] ^ pos[2] ^ pos[5] ^ pos[6];
    int s4 = pos[3] ^ pos[4] ^ pos[5] ^ pos[6];
    int syndrome = s1 + 2 * s2 + 4 * s4;
    int overall = 0;
    for (int i = 0; i < 8; ++i) overall ^= pos[i];
    if (syndrome == 0 && overall == 0) {
        r.status = HammingStatus22::Clean;
    } else if (overall == 1) {
        r.status = HammingStatus22::Corrected;
        r.errorPos = syndrome == 0 ? 8 : syndrome;
        pos[r.errorPos - 1] ^= 1;
    } else {
        r.status = HammingStatus22::DoubleError;
        return r;
    }
    r.data = pos[2] | (pos[4] << 1) | (pos[5] << 2) | (pos[6] << 3);
    return r;
}

std::vector<int> convEncode22(const std::vector<int>& bits) {
    std::vector<int> out;
    int s1 = 0, s2 = 0;  // previous inputs
    auto step = [&](int in) {
        out.push_back(in ^ s1 ^ s2);  // 111
        out.push_back(in ^ s2);       // 101
        s2 = s1; s1 = in;
    };
    for (int b : bits) step(b ? 1 : 0);
    step(0); step(0);  // flush
    return out;
}
ConvDecode22 convDecode22(const std::vector<int>& received) {
    ConvDecode22 r;
    if (received.empty() || received.size() % 2 != 0) return r;
    int steps = int(received.size()) / 2;
    const int INF = 1 << 28;
    // State = (s1,s2) packed s1*2+s2, the register before this input.
    std::array<int, 4> metric{0, INF, INF, INF};
    struct Back { int prev; int in; };
    std::vector<std::array<Back, 4>> back(steps);
    for (int t = 0; t < steps; ++t) {
        std::array<int, 4> next{INF, INF, INF, INF};
        for (int state = 0; state < 4; ++state) {
            if (metric[state] >= INF) continue;
            int s1 = state / 2, s2 = state % 2;
            for (int in = 0; in <= 1; ++in) {
                int o1 = in ^ s1 ^ s2, o2 = in ^ s2;
                int cost = (o1 != (received[2 * t] ? 1 : 0)) +
                           (o2 != (received[2 * t + 1] ? 1 : 0));
                int ns = in * 2 + s1;
                if (metric[state] + cost < next[ns]) {
                    next[ns] = metric[state] + cost;
                    back[t][ns] = {state, in};
                }
            }
        }
        metric = next;
    }
    // Terminated in state 0 by the two tail bits.
    if (metric[0] >= INF) return r;
    r.metric = metric[0];
    std::vector<int> inputs(steps, 0);
    int state = 0;
    for (int t = steps - 1; t >= 0; --t) {
        inputs[t] = back[t][state].in;
        state = back[t][state].prev;
    }
    if (steps >= 2) inputs.resize(steps - 2);
    r.bits = inputs;
    r.valid = true;
    return r;
}

int hammingDistance22(const Bytes22& a, const Bytes22& b) {
    if (a.size() != b.size()) return -1;
    int d = 0;
    for (std::size_t i = 0; i < a.size(); ++i) {
        unsigned v = unsigned(a[i] ^ b[i]);
        while (v) { d += int(v & 1u); v >>= 1; }
    }
    return d;
}
int bitDistance22(const std::vector<int>& a, const std::vector<int>& b) {
    if (a.size() != b.size()) return -1;
    int d = 0;
    for (std::size_t i = 0; i < a.size(); ++i)
        if ((a[i] ? 1 : 0) != (b[i] ? 1 : 0)) ++d;
    return d;
}
double binaryEntropy22(double p) {
    if (!(p >= 0.0 && p <= 1.0)) return std::numeric_limits<double>::quiet_NaN();
    if (p == 0.0 || p == 1.0) return 0.0;
    return -p * std::log2(p) - (1 - p) * std::log2(1 - p);
}
double bscCapacity22(double p) {
    double h = binaryEntropy22(p);
    return std::isnan(h) ? h : 1.0 - h;
}
double codeRate22(int k, int n) {
    if (k < 0 || n <= 0 || k > n) return std::numeric_limits<double>::quiet_NaN();
    return double(k) / double(n);
}

std::string codeJson22(const RsDecode22& r, int nsym) {
    std::ostringstream os;
    os << "{\"nsym\":" << nsym << ",\"ok\":" << (r.ok ? "true" : "false")
       << ",\"errorsCorrected\":" << r.errorsCorrected
       << ",\"erasures\":" << r.erasures
       << ",\"dataBytes\":" << r.data.size() << "}";
    return os.str();
}
std::string codeExplain22() {
    return "Algebraic coding preview: evaluation-form Reed-Solomon "
           "(Berlekamp-Welch, 2*errors+erasures<=nsym; layout not "
           "interoperable with conventional QR/CD RS), SECDED(8,4) "
           "single-error-correct/double-error-detect, and rate-1/2 K=3 "
           "convolutional code with hard-decision trellis decoding. "
           "In-process maths only; nothing is transmitted.";
}

}  // namespace lumen::audio22

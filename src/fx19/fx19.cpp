// LUMEN fx19 — formal assurance (depth 19). See fx19.hpp for semantics.
#include "lumen/fx19/fx19.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <utility>

namespace lumen::fx19 {
namespace {

constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();

bool finite(double v) noexcept { return std::isfinite(v); }
double clamp01(double v) noexcept { return std::clamp(v, 0.0, 1.0); }

struct Rng19 {
    std::uint64_t state;
    double spare = 0;
    bool hasSpare = false;
    explicit Rng19(std::uint64_t seed) noexcept : state(seed) {}
    std::uint64_t next() noexcept {
        std::uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return z ^ (z >> 31);
    }
    double uniform01() noexcept {
        return static_cast<double>(next() >> 11) *
               (1.0 / 9007199254740992.0);
    }
    double gaussian() noexcept {
        if (hasSpare) { hasSpare = false; return spare; }
        double u = 0, v = 0, s = 0;
        do {
            u = uniform01() * 2 - 1;
            v = uniform01() * 2 - 1;
            s = u * u + v * v;
        } while (s >= 1 || s == 0);
        double m = std::sqrt(-2 * std::log(s) / s);
        spare = v * m;
        hasSpare = true;
        return u * m;
    }
};

Verdict19 cmpVerdict(double value, Cmp19 cmp, double thr, double tol) noexcept {
    bool t = false;
    double margin = 0;
    switch (cmp) {
    case Cmp19::Lt: t = value < thr; margin = thr - value; break;
    case Cmp19::Le: t = value <= thr; margin = thr - value; break;
    case Cmp19::Gt: t = value > thr; margin = value - thr; break;
    case Cmp19::Ge: t = value >= thr; margin = value - thr; break;
    case Cmp19::Eq:
        t = std::abs(value - thr) <= tol;
        margin = tol - std::abs(value - thr);
        break;
    case Cmp19::Ne:
        t = std::abs(value - thr) > tol;
        margin = std::abs(value - thr) - tol;
        break;
    }
    return {t ? Truth19::True : Truth19::False, margin};
}

Verdict19 notVerdict(Verdict19 v) noexcept {
    if (v.truth == Truth19::Unknown) return {Truth19::Unknown, kNaN};
    return {v.truth == Truth19::True ? Truth19::False : Truth19::True,
            -v.margin};
}
Verdict19 andVerdicts(std::span<const Verdict19> vs) noexcept {
    bool anyFalse = false, anyUnknown = false;
    double margin = kInf;
    for (auto v : vs) {
        if (v.truth == Truth19::False) anyFalse = true;
        else if (v.truth == Truth19::Unknown) anyUnknown = true;
        if (finite(v.margin) || v.margin == kInf)
            margin = std::min(margin, v.margin);
        else if (v.margin == -kInf)
            margin = -kInf;
    }
    if (anyFalse) return {Truth19::False, margin};
    if (anyUnknown) return {Truth19::Unknown, kNaN};
    return {Truth19::True, margin};
}
Verdict19 orVerdicts(std::span<const Verdict19> vs) noexcept {
    bool anyTrue = false, anyUnknown = false;
    double margin = -kInf;
    for (auto v : vs) {
        if (v.truth == Truth19::True) anyTrue = true;
        else if (v.truth == Truth19::Unknown) anyUnknown = true;
        if (!std::isnan(v.margin)) margin = std::max(margin, v.margin);
    }
    if (anyTrue) return {Truth19::True, margin};
    if (anyUnknown) return {Truth19::Unknown, kNaN};
    return {Truth19::False, margin};
}

bool bakeShapeOk(const fx9::BakedShow9& b) noexcept {
    if (b.fixtureCount <= 0 || b.fixtureCount > kMaxFixtures19) return false;
    if (b.frameCount <= 0 || b.frameCount > kMaxFrames19) return false;
    if (b.attributes.empty()) return false;
    std::size_t expect = static_cast<std::size_t>(b.frameCount) * b.cells();
    return b.frames.size() == expect;
}

struct Ctx {
    const fx9::BakedShow9& bake;
    const Layout13& layout;
    int frames;
    int fixtures;
    int cols;
    double cell(int frame, int fixture, int col) const noexcept {
        return bake.frames[(static_cast<std::size_t>(frame) * fixtures +
                            fixture) * cols + col];
    }
};

Verdict19 propFrame(const Ctx& ctx, const Prop19& p, int frame,
                    double* valueOut) noexcept {
    if (valueOut) *valueOut = kNaN;
    if (frame < 0 || frame >= ctx.frames) return {Truth19::Unknown, kNaN};
    auto done = [&](double value) noexcept {
        if (valueOut) *valueOut = value;
        return cmpVerdict(value, p.cmp, p.threshold, p.tolerance);
    };
    switch (p.kind) {
    case PropKind19::True:
        if (valueOut) *valueOut = 1.0;
        return {Truth19::True, kInf};
    case PropKind19::False:
        if (valueOut) *valueOut = 0.0;
        return {Truth19::False, -kInf};
    case PropKind19::Attr: {
        int col = ctx.bake.attrColumn(p.attr);
        if (col < 0) return {Truth19::Unknown, kNaN};
        int driven = 0;
        double sum = 0, mn = kInf, mx = -kInf;
        double minMargin = kInf, maxMargin = -kInf;
        bool anyTrue = false, anyFalse = false;
        for (int fx = 0; fx < ctx.fixtures; ++fx) {
            double v = ctx.cell(frame, fx, col);
            if (!finite(v)) continue;
            ++driven;
            sum += v;
            mn = std::min(mn, v);
            mx = std::max(mx, v);
            Verdict19 cv = cmpVerdict(v, p.cmp, p.threshold, p.tolerance);
            minMargin = std::min(minMargin, cv.margin);
            maxMargin = std::max(maxMargin, cv.margin);
            if (cv.isTrue()) anyTrue = true; else anyFalse = true;
        }
        if (driven == 0) return {Truth19::Unknown, kNaN};
        switch (p.aggregate) {
        case Aggregate19::All:
            if (valueOut) *valueOut = (p.cmp == Cmp19::Gt || p.cmp == Cmp19::Ge)
                                          ? mn : mx;
            return {anyFalse ? Truth19::False : Truth19::True, minMargin};
        case Aggregate19::Any:
            if (valueOut) *valueOut = (p.cmp == Cmp19::Gt || p.cmp == Cmp19::Ge)
                                          ? mx : mn;
            return {anyTrue ? Truth19::True : Truth19::False, maxMargin};
        case Aggregate19::Mean: return done(sum / driven);
        case Aggregate19::Min: return done(mn);
        case Aggregate19::Max: return done(mx);
        }
        return {Truth19::Unknown, kNaN};
    }
    case PropKind19::FixtureAttr: {
        int col = ctx.bake.attrColumn(p.attr);
        if (col < 0 || p.fixture < 0 || p.fixture >= ctx.fixtures)
            return {Truth19::Unknown, kNaN};
        double v = ctx.cell(frame, p.fixture, col);
        if (!finite(v)) return {Truth19::Unknown, kNaN};
        return done(v);
    }
    case PropKind19::FluxMean:
    case PropKind19::FluxTotal:
    case PropKind19::LitFraction: {
        int col = ctx.bake.attrColumn(attr::Dimmer);
        if (col < 0) return {Truth19::Unknown, kNaN};
        int driven = 0, lit = 0;
        double sum = 0;
        for (int fx = 0; fx < ctx.fixtures; ++fx) {
            double v = ctx.cell(frame, fx, col);
            if (!finite(v)) continue;
            ++driven;
            sum += v;
            if (v > p.threshold2) ++lit;
        }
        if (driven == 0) return {Truth19::Unknown, kNaN};
        if (p.kind == PropKind19::FluxMean) return done(sum / driven);
        if (p.kind == PropKind19::FluxTotal) return done(sum);
        return done(static_cast<double>(lit) / driven);
    }
    case PropKind19::DrivenFraction: {
        int col = ctx.bake.attrColumn(p.attr);
        if (col < 0) return done(0.0);  // no column: nothing driven
        int driven = 0;
        for (int fx = 0; fx < ctx.fixtures; ++fx)
            if (finite(ctx.cell(frame, fx, col))) ++driven;
        return done(static_cast<double>(driven) / ctx.fixtures);
    }
    case PropKind19::FrameStep: {
        int col = ctx.bake.attrColumn(p.attr);
        if (col < 0) return {Truth19::Unknown, kNaN};
        if (frame == 0) return done(0.0);
        double mx = -1;
        for (int fx = 0; fx < ctx.fixtures; ++fx) {
            double a = ctx.cell(frame - 1, fx, col);
            double b = ctx.cell(frame, fx, col);
            if (finite(a) && finite(b)) mx = std::max(mx, std::abs(b - a));
        }
        if (mx < 0) return {Truth19::Unknown, kNaN};
        return done(mx);
    }
    case PropKind19::CentroidAxis: {
        int col = ctx.bake.attrColumn(attr::Dimmer);
        if (col < 0 ||
            static_cast<int>(ctx.layout.size()) != ctx.fixtures ||
            p.axis < 0 || p.axis > 2)
            return {Truth19::Unknown, kNaN};
        double wsum = 0, acc = 0;
        for (int fx = 0; fx < ctx.fixtures; ++fx) {
            double v = ctx.cell(frame, fx, col);
            if (!finite(v)) continue;
            double w = std::max(v, 0.0);
            const Vec3& pos = ctx.layout[static_cast<std::size_t>(fx)].pos;
            double coord = p.axis == 0 ? pos.x : (p.axis == 1 ? pos.y : pos.z);
            wsum += w;
            acc += w * coord;
        }
        if (wsum <= 1e-12) return {Truth19::Unknown, kNaN};
        return done(acc / wsum);
    }
    }
    return {Truth19::Unknown, kNaN};
}

// Sliding-window Always/Eventually over child verdicts. O(frames).
std::vector<Verdict19> windowEval(const std::vector<Verdict19>& child, int lo,
                                  int hi, bool isAlways) {
    int F = static_cast<int>(child.size());
    std::vector<Verdict19> out(static_cast<std::size_t>(F));
    std::deque<int> minDq, maxDq;
    int cntTrue = 0, cntFalse = 0, cntUnknown = 0;
    int curL = 0, curR = -1;  // inclusive range currently in the window
    auto add = [&](int i) {
        const Verdict19& v = child[static_cast<std::size_t>(i)];
        if (v.truth == Truth19::True) ++cntTrue;
        else if (v.truth == Truth19::False) ++cntFalse;
        else ++cntUnknown;
        if (!std::isnan(v.margin)) {
            while (!minDq.empty() &&
                   child[static_cast<std::size_t>(minDq.back())].margin >= v.margin)
                minDq.pop_back();
            minDq.push_back(i);
            while (!maxDq.empty() &&
                   child[static_cast<std::size_t>(maxDq.back())].margin <= v.margin)
                maxDq.pop_back();
            maxDq.push_back(i);
        }
    };
    auto remove = [&](int i) {
        const Verdict19& v = child[static_cast<std::size_t>(i)];
        if (v.truth == Truth19::True) --cntTrue;
        else if (v.truth == Truth19::False) --cntFalse;
        else --cntUnknown;
        if (!minDq.empty() && minDq.front() == i) minDq.pop_front();
        if (!maxDq.empty() && maxDq.front() == i) maxDq.pop_front();
    };
    for (int t = 0; t < F; ++t) {
        int L = t + lo;
        int R = (hi == -1) ? F - 1 : std::min(t + hi, F - 1);
        bool oor = (hi != -1 && t + hi >= F) || L >= F;
        if (L > R) {  // empty window inside the trace
            out[static_cast<std::size_t>(t)] = {Truth19::Unknown, kNaN};
            // keep the sliding state consistent for later t
            while (curR >= curL && curL <= R) { remove(curL); ++curL; }
            curL = L;
            curR = R;
            continue;
        }
        while (curR < R) { ++curR; add(curR); }
        while (curL < L) { remove(curL); ++curL; }
        double minMargin = minDq.empty() ? kNaN
            : child[static_cast<std::size_t>(minDq.front())].margin;
        double maxMargin = maxDq.empty() ? kNaN
            : child[static_cast<std::size_t>(maxDq.front())].margin;
        Verdict19 v;
        if (isAlways) {
            if (cntFalse > 0) v = {Truth19::False, minMargin};
            else if (cntUnknown > 0 || oor) v = {Truth19::Unknown, kNaN};
            else v = {Truth19::True, minMargin};
        } else {
            if (cntTrue > 0) v = {Truth19::True, maxMargin};
            else if (cntUnknown > 0 || oor) v = {Truth19::Unknown, kNaN};
            else v = {Truth19::False, maxMargin};
        }
        out[static_cast<std::size_t>(t)] = v;
    }
    return out;
}

// Iterative segment tree for range-max queries over margins (NaN = -inf).
struct RangeMax {
    int n = 1;
    std::vector<double> tree;
    explicit RangeMax(const std::vector<double>& values) {
        while (n < static_cast<int>(values.size())) n <<= 1;
        tree.assign(static_cast<std::size_t>(2 * n), -kInf);
        for (std::size_t i = 0; i < values.size(); ++i)
            tree[static_cast<std::size_t>(n) + i] =
                std::isnan(values[i]) ? -kInf : values[i];
        for (int i = n - 1; i > 0; --i)
            tree[static_cast<std::size_t>(i)] =
                std::max(tree[static_cast<std::size_t>(2 * i)],
                         tree[static_cast<std::size_t>(2 * i + 1)]);
    }
    double query(int l, int r) const noexcept {  // inclusive
        if (l > r) return -kInf;
        l += n; r += n;
        double best = -kInf;
        while (l <= r) {
            if (l % 2 == 1) best = std::max(best, tree[static_cast<std::size_t>(l++)]);
            if (r % 2 == 0) best = std::max(best, tree[static_cast<std::size_t>(r--)]);
            l >>= 1; r >>= 1;
        }
        return best;
    }
};

std::vector<Verdict19> evalNode(const Ctx& ctx, const Formula19& f) {
    int F = ctx.frames;
    std::vector<Verdict19> out(static_cast<std::size_t>(F));
    switch (f.kind) {
    case FormulaKind19::Prop:
        for (int t = 0; t < F; ++t)
            out[static_cast<std::size_t>(t)] = propFrame(ctx, f.prop, t, nullptr);
        return out;
    case FormulaKind19::Not: {
        auto child = evalNode(ctx, f.children[0]);
        for (int t = 0; t < F; ++t)
            out[static_cast<std::size_t>(t)] =
                notVerdict(child[static_cast<std::size_t>(t)]);
        return out;
    }
    case FormulaKind19::And:
    case FormulaKind19::Or: {
        std::vector<std::vector<Verdict19>> kids;
        for (const auto& c : f.children) kids.push_back(evalNode(ctx, c));
        std::vector<Verdict19> slice(kids.size());
        for (int t = 0; t < F; ++t) {
            for (std::size_t i = 0; i < kids.size(); ++i)
                slice[i] = kids[i][static_cast<std::size_t>(t)];
            out[static_cast<std::size_t>(t)] =
                f.kind == FormulaKind19::And ? andVerdicts(slice)
                                             : orVerdicts(slice);
        }
        return out;
    }
    case FormulaKind19::Implies: {
        auto a = evalNode(ctx, f.children[0]);
        auto b = evalNode(ctx, f.children[1]);
        for (int t = 0; t < F; ++t) {
            Verdict19 pair[2] = {notVerdict(a[static_cast<std::size_t>(t)]),
                                 b[static_cast<std::size_t>(t)]};
            out[static_cast<std::size_t>(t)] = orVerdicts(pair);
        }
        return out;
    }
    case FormulaKind19::Always:
        return windowEval(evalNode(ctx, f.children[0]), f.lo, f.hi, true);
    case FormulaKind19::Eventually:
        return windowEval(evalNode(ctx, f.children[0]), f.lo, f.hi, false);
    case FormulaKind19::Next: {
        auto child = evalNode(ctx, f.children[0]);
        for (int t = 0; t < F; ++t)
            out[static_cast<std::size_t>(t)] =
                t + 1 < F ? child[static_cast<std::size_t>(t + 1)]
                          : Verdict19{Truth19::Unknown, kNaN};
        return out;
    }
    case FormulaKind19::Until: {
        auto phi = evalNode(ctx, f.children[0]);
        auto psi = evalNode(ctx, f.children[1]);
        for (int t = 0; t < F; ++t) {
            int L = t + f.lo;
            int R = (f.hi == -1) ? F - 1 : std::min(t + f.hi, F - 1);
            bool oor = (f.hi != -1 && t + f.hi >= F) || L >= F;
            bool phiFalse = false, phiUnknown = false;
            double phiMin = kInf;
            for (int j = t; j < std::min(L, F); ++j) {
                const Verdict19& v = phi[static_cast<std::size_t>(j)];
                if (v.truth == Truth19::False) phiFalse = true;
                else if (v.truth == Truth19::Unknown) phiUnknown = true;
                if (!std::isnan(v.margin)) phiMin = std::min(phiMin, v.margin);
            }
            bool witness = false, possible = false;
            double bestMargin = -kInf;
            for (int k = L; k <= R; ++k) {
                const Verdict19& ps = psi[static_cast<std::size_t>(k)];
                if (!std::isnan(ps.margin) && phiMin != kInf)
                    bestMargin = std::max(bestMargin, std::min(ps.margin, phiMin));
                else if (!std::isnan(ps.margin) && k == t)
                    bestMargin = std::max(bestMargin, ps.margin);
                if (ps.truth == Truth19::True && !phiFalse && !phiUnknown)
                    witness = true;
                if (ps.truth != Truth19::False && !phiFalse)
                    possible = true;
                const Verdict19& ph = phi[static_cast<std::size_t>(k)];
                if (ph.truth == Truth19::False) phiFalse = true;
                else if (ph.truth == Truth19::Unknown) phiUnknown = true;
                if (!std::isnan(ph.margin)) phiMin = std::min(phiMin, ph.margin);
            }
            if (oor && !phiFalse) possible = true;  // witness may lie ahead
            Verdict19 v;
            if (witness) v = {Truth19::True, bestMargin};
            else if (possible) v = {Truth19::Unknown, kNaN};
            else v = {Truth19::False, bestMargin == -kInf ? -kInf : bestMargin};
            out[static_cast<std::size_t>(t)] = v;
        }
        return out;
    }
    case FormulaKind19::Response: {
        auto trig = evalNode(ctx, f.children[0]);
        auto resp = evalNode(ctx, f.children[1]);
        int K = f.hi;
        // Per start frame s: response window [s, s+K] status.
        std::vector<char> satisfied(static_cast<std::size_t>(F), 0);
        std::vector<char> violated(static_cast<std::size_t>(F), 0);
        std::vector<double> windowMax(static_cast<std::size_t>(F), -kInf);
        std::deque<int> dq;
        int cntTrue = 0, cntUnknown = 0, curR = -1;
        for (int s = 0; s < F; ++s) {
            int R = std::min(s + K, F - 1);
            while (curR < R) {
                ++curR;
                const Verdict19& v = resp[static_cast<std::size_t>(curR)];
                if (v.truth == Truth19::True) ++cntTrue;
                else if (v.truth == Truth19::Unknown) ++cntUnknown;
                if (!std::isnan(v.margin)) {
                    while (!dq.empty() &&
                           resp[static_cast<std::size_t>(dq.back())].margin <= v.margin)
                        dq.pop_back();
                    dq.push_back(curR);
                }
            }
            if (s > 0) {  // drop frame s-1 from the window
                const Verdict19& v = resp[static_cast<std::size_t>(s - 1)];
                if (v.truth == Truth19::True) --cntTrue;
                else if (v.truth == Truth19::Unknown) --cntUnknown;
                if (!dq.empty() && dq.front() == s - 1) dq.pop_front();
            }
            bool oor = s + K >= F;
            satisfied[static_cast<std::size_t>(s)] = cntTrue > 0;
            violated[static_cast<std::size_t>(s)] =
                cntTrue == 0 && cntUnknown == 0 && !oor;
            windowMax[static_cast<std::size_t>(s)] =
                dq.empty() ? -kInf
                           : resp[static_cast<std::size_t>(dq.front())].margin;
        }
        // Suffix aggregate over trigger frames s >= t.
        bool suffixViolated = false, suffixPending = false;
        double suffixMargin = kInf;
        for (int t = F - 1; t >= 0; --t) {
            const Verdict19& tr = trig[static_cast<std::size_t>(t)];
            if (tr.truth == Truth19::True) {
                if (violated[static_cast<std::size_t>(t)]) suffixViolated = true;
                else if (!satisfied[static_cast<std::size_t>(t)])
                    suffixPending = true;
                suffixMargin = std::min(suffixMargin,
                                        windowMax[static_cast<std::size_t>(t)]);
            } else if (tr.truth == Truth19::Unknown &&
                       !satisfied[static_cast<std::size_t>(t)]) {
                suffixPending = true;
            }
            Verdict19 v;
            if (suffixViolated) v = {Truth19::False, suffixMargin};
            else if (suffixPending) v = {Truth19::Unknown, kNaN};
            else v = {Truth19::True, suffixMargin};
            out[static_cast<std::size_t>(t)] = v;
        }
        return out;
    }
    case FormulaKind19::Watchdog: {
        auto child = evalNode(ctx, f.children[0]);
        int K = std::max(f.param, 1);
        int lastStart = F - K;  // windows [s, s+K-1] fully inside
        std::vector<char> winBad(static_cast<std::size_t>(std::max(F, 1)), 0);
        std::vector<char> winUnknown(static_cast<std::size_t>(std::max(F, 1)), 0);
        std::vector<double> winMax(static_cast<std::size_t>(std::max(F, 1)), -kInf);
        if (lastStart >= 0) {
            std::deque<int> dq;
            int cntTrue = 0, cntUnknown = 0;
            for (int i = 0; i < F; ++i) {
                const Verdict19& v = child[static_cast<std::size_t>(i)];
                if (v.truth == Truth19::True) ++cntTrue;
                else if (v.truth == Truth19::Unknown) ++cntUnknown;
                if (!std::isnan(v.margin)) {
                    while (!dq.empty() &&
                           child[static_cast<std::size_t>(dq.back())].margin <= v.margin)
                        dq.pop_back();
                    dq.push_back(i);
                }
                if (i >= K) {
                    const Verdict19& old = child[static_cast<std::size_t>(i - K)];
                    if (old.truth == Truth19::True) --cntTrue;
                    else if (old.truth == Truth19::Unknown) --cntUnknown;
                    if (!dq.empty() && dq.front() == i - K) dq.pop_front();
                }
                if (i >= K - 1) {
                    int s = i - K + 1;
                    winBad[static_cast<std::size_t>(s)] =
                        cntTrue == 0 && cntUnknown == 0;
                    winUnknown[static_cast<std::size_t>(s)] =
                        cntTrue == 0 && cntUnknown > 0;
                    winMax[static_cast<std::size_t>(s)] =
                        dq.empty() ? -kInf
                                   : child[static_cast<std::size_t>(dq.front())].margin;
                }
            }
        }
        bool suffixBad = false, suffixUnknown = false;
        double suffixMargin = kInf;
        for (int t = F - 1; t >= 0; --t) {
            if (t <= lastStart) {
                if (winBad[static_cast<std::size_t>(t)]) suffixBad = true;
                if (winUnknown[static_cast<std::size_t>(t)]) suffixUnknown = true;
                suffixMargin = std::min(suffixMargin,
                                        winMax[static_cast<std::size_t>(t)]);
            }
            Verdict19 v;
            if (suffixBad) v = {Truth19::False, suffixMargin};
            else if (suffixUnknown) v = {Truth19::Unknown, kNaN};
            else v = {Truth19::True, suffixMargin};
            out[static_cast<std::size_t>(t)] = v;
        }
        return out;
    }
    case FormulaKind19::Sustained: {
        auto child = evalNode(ctx, f.children[0]);
        int D = std::max(f.param, 1);
        std::vector<int> runTrue(static_cast<std::size_t>(F), 0);
        std::vector<int> runNotFalse(static_cast<std::size_t>(F), 0);
        std::vector<double> runMin(static_cast<std::size_t>(F), kNaN);
        std::deque<int> dq;
        int cntUnknownInRun = 0;
        for (int i = 0; i < F; ++i) {
            const Verdict19& v = child[static_cast<std::size_t>(i)];
            runTrue[static_cast<std::size_t>(i)] =
                v.truth == Truth19::True
                    ? (i > 0 ? runTrue[static_cast<std::size_t>(i - 1)] : 0) + 1
                    : 0;
            runNotFalse[static_cast<std::size_t>(i)] =
                v.truth != Truth19::False
                    ? (i > 0 ? runNotFalse[static_cast<std::size_t>(i - 1)] : 0) + 1
                    : 0;
            if (v.truth == Truth19::Unknown) ++cntUnknownInRun;
            if (i >= D && child[static_cast<std::size_t>(i - D)].truth ==
                              Truth19::Unknown)
                --cntUnknownInRun;
            if (!std::isnan(v.margin)) {
                while (!dq.empty() &&
                       child[static_cast<std::size_t>(dq.back())].margin >= v.margin)
                    dq.pop_back();
                dq.push_back(i);
            }
            if (!dq.empty() && dq.front() <= i - D) dq.pop_front();
            if (i >= D - 1 && cntUnknownInRun == 0 && !dq.empty())
                runMin[static_cast<std::size_t>(i)] =
                    child[static_cast<std::size_t>(dq.front())].margin;
        }
        std::vector<int> prefTrue(static_cast<std::size_t>(F) + 1, 0);
        std::vector<int> prefNotFalse(static_cast<std::size_t>(F) + 1, 0);
        for (int i = 0; i < F; ++i) {
            prefTrue[static_cast<std::size_t>(i) + 1] =
                prefTrue[static_cast<std::size_t>(i)] +
                (runTrue[static_cast<std::size_t>(i)] >= D ? 1 : 0);
            prefNotFalse[static_cast<std::size_t>(i) + 1] =
                prefNotFalse[static_cast<std::size_t>(i)] +
                (runNotFalse[static_cast<std::size_t>(i)] >= D ? 1 : 0);
        }
        RangeMax rmq(runMin);
        for (int t = 0; t < F; ++t) {
            int L = t + f.lo;
            int R = (f.hi == -1) ? F - 1 : std::min(t + f.hi, F - 1);
            bool oor = (f.hi != -1 && t + f.hi >= F) || L >= F;
            int firstEnd = L + D - 1;
            bool hasTrueRun = false, hasPossibleRun = false;
            if (firstEnd <= R) {
                hasTrueRun = prefTrue[static_cast<std::size_t>(R) + 1] -
                                 prefTrue[static_cast<std::size_t>(firstEnd)] > 0;
                hasPossibleRun =
                    prefNotFalse[static_cast<std::size_t>(R) + 1] -
                        prefNotFalse[static_cast<std::size_t>(firstEnd)] > 0;
            }
            double margin = (firstEnd <= R) ? rmq.query(firstEnd, R) : -kInf;
            Verdict19 v;
            if (hasTrueRun) v = {Truth19::True, margin};
            else if (hasPossibleRun || oor) v = {Truth19::Unknown, kNaN};
            else v = {Truth19::False, margin};
            out[static_cast<std::size_t>(t)] = v;
        }
        return out;
    }
    }
    return out;
}

std::string fmtNum(double v) {
    if (std::isnan(v)) return "nan";
    if (std::isinf(v)) return v > 0 ? "inf" : "-inf";
    char buf[64];
    auto res = std::to_chars(buf, buf + sizeof buf, v);
    if (res.ec == std::errc()) return std::string(buf, res.ptr);
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
std::string fmtFixed(double v, int digits = 3) {
    if (std::isnan(v)) return "nan";
    if (std::isinf(v)) return v > 0 ? "inf" : "-inf";
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", digits, v);
    return buf;
}

const char* attrTextName(AttributeId a, std::string& storage) {
    switch (a) {
    case attr::Dimmer: return "dimmer";
    case attr::Pan: return "pan";
    case attr::Tilt: return "tilt";
    case attr::Red: return "red";
    case attr::Green: return "green";
    case attr::Blue: return "blue";
    case attr::White: return "white";
    case attr::Amber: return "amber";
    case attr::Uv: return "uv";
    case attr::Zoom: return "zoom";
    case attr::Focus: return "focus";
    case attr::Iris: return "iris";
    case attr::Frost: return "frost";
    case attr::Strobe: return "strobe";
    case attr::Gobo: return "gobo";
    case attr::ColorWheel: return "colorwheel";
    case attr::Cto: return "cto";
    default:
        storage = "custom" + std::to_string(a);
        return storage.c_str();
    }
}
bool attrFromTextName(std::string_view name, AttributeId& out) noexcept {
    struct Entry { const char* name; AttributeId id; };
    static const Entry kEntries[] = {
        {"dimmer", attr::Dimmer}, {"pan", attr::Pan}, {"tilt", attr::Tilt},
        {"red", attr::Red}, {"green", attr::Green}, {"blue", attr::Blue},
        {"white", attr::White}, {"amber", attr::Amber}, {"uv", attr::Uv},
        {"zoom", attr::Zoom}, {"focus", attr::Focus}, {"iris", attr::Iris},
        {"frost", attr::Frost}, {"strobe", attr::Strobe},
        {"gobo", attr::Gobo}, {"colorwheel", attr::ColorWheel},
        {"cto", attr::Cto},
    };
    for (const auto& e : kEntries)
        if (name == e.name) { out = e.id; return true; }
    if (name.size() > 6 && name.substr(0, 6) == "custom") {
        long v = 0;
        auto res = std::from_chars(name.data() + 6, name.data() + name.size(), v);
        if (res.ec == std::errc() && res.ptr == name.data() + name.size() &&
            v >= attr::CustomBase && v <= 1000000) {
            out = static_cast<AttributeId>(v);
            return true;
        }
    }
    return false;
}

std::string lowerOf(std::string_view s) {
    std::string out(s);
    for (char& ch : out)
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

} // namespace

// --------------------------------------------------------------- names
std::string_view truthName(Truth19 t) noexcept {
    switch (t) {
    case Truth19::False: return "false";
    case Truth19::Unknown: return "unknown";
    case Truth19::True: return "true";
    }
    return "unknown";
}
bool truthFromName(std::string_view name, Truth19& out) noexcept {
    if (name == "false") { out = Truth19::False; return true; }
    if (name == "unknown") { out = Truth19::Unknown; return true; }
    if (name == "true") { out = Truth19::True; return true; }
    return false;
}
std::string_view cmpName(Cmp19 c) noexcept {
    switch (c) {
    case Cmp19::Lt: return "<";
    case Cmp19::Le: return "<=";
    case Cmp19::Gt: return ">";
    case Cmp19::Ge: return ">=";
    case Cmp19::Eq: return "==";
    case Cmp19::Ne: return "!=";
    }
    return "<=";
}
bool cmpFromName(std::string_view name, Cmp19& out) noexcept {
    if (name == "<") { out = Cmp19::Lt; return true; }
    if (name == "<=") { out = Cmp19::Le; return true; }
    if (name == ">") { out = Cmp19::Gt; return true; }
    if (name == ">=") { out = Cmp19::Ge; return true; }
    if (name == "==") { out = Cmp19::Eq; return true; }
    if (name == "!=") { out = Cmp19::Ne; return true; }
    return false;
}
std::string_view aggregateName(Aggregate19 a) noexcept {
    switch (a) {
    case Aggregate19::All: return "all";
    case Aggregate19::Any: return "any";
    case Aggregate19::Mean: return "mean";
    case Aggregate19::Min: return "min";
    case Aggregate19::Max: return "max";
    }
    return "all";
}
bool aggregateFromName(std::string_view name, Aggregate19& out) noexcept {
    if (name == "all") { out = Aggregate19::All; return true; }
    if (name == "any") { out = Aggregate19::Any; return true; }
    if (name == "mean") { out = Aggregate19::Mean; return true; }
    if (name == "min") { out = Aggregate19::Min; return true; }
    if (name == "max") { out = Aggregate19::Max; return true; }
    return false;
}
std::string_view propKindName(PropKind19 k) noexcept {
    switch (k) {
    case PropKind19::True: return "true";
    case PropKind19::False: return "false";
    case PropKind19::Attr: return "attr";
    case PropKind19::FixtureAttr: return "fixture";
    case PropKind19::FluxMean: return "flux-mean";
    case PropKind19::FluxTotal: return "flux-total";
    case PropKind19::LitFraction: return "lit";
    case PropKind19::DrivenFraction: return "driven";
    case PropKind19::FrameStep: return "step";
    case PropKind19::CentroidAxis: return "centroid";
    }
    return "true";
}
bool propKindFromName(std::string_view name, PropKind19& out) noexcept {
    for (int i = 0; i <= static_cast<int>(PropKind19::CentroidAxis); ++i) {
        auto k = static_cast<PropKind19>(i);
        if (propKindName(k) == name) { out = k; return true; }
    }
    return false;
}
std::string_view formulaKindName(FormulaKind19 k) noexcept {
    switch (k) {
    case FormulaKind19::Prop: return "prop";
    case FormulaKind19::Not: return "not";
    case FormulaKind19::And: return "and";
    case FormulaKind19::Or: return "or";
    case FormulaKind19::Implies: return "implies";
    case FormulaKind19::Always: return "always";
    case FormulaKind19::Eventually: return "eventually";
    case FormulaKind19::Until: return "until";
    case FormulaKind19::Next: return "next";
    case FormulaKind19::Response: return "response";
    case FormulaKind19::Watchdog: return "watchdog";
    case FormulaKind19::Sustained: return "sustained";
    }
    return "prop";
}
bool formulaKindFromName(std::string_view name, FormulaKind19& out) noexcept {
    for (int i = 0; i <= static_cast<int>(FormulaKind19::Sustained); ++i) {
        auto k = static_cast<FormulaKind19>(i);
        if (formulaKindName(k) == name) { out = k; return true; }
    }
    return false;
}
std::string_view severityName(Severity19 s) noexcept {
    switch (s) {
    case Severity19::Info: return "info";
    case Severity19::Warning: return "warning";
    case Severity19::Critical: return "critical";
    }
    return "warning";
}
bool severityFromName(std::string_view name, Severity19& out) noexcept {
    if (name == "info") { out = Severity19::Info; return true; }
    if (name == "warning") { out = Severity19::Warning; return true; }
    if (name == "critical") { out = Severity19::Critical; return true; }
    return false;
}
std::string_view classificationName(Classification19 c) noexcept {
    switch (c) {
    case Classification19::Propositional: return "propositional";
    case Classification19::Safety: return "safety";
    case Classification19::Liveness: return "liveness";
    case Classification19::Mixed: return "mixed";
    }
    return "propositional";
}

// ------------------------------------------------------------ validation
std::vector<Issue> validateProp(const Prop19& p, int fixtureCount) {
    std::vector<Issue> issues;
    auto err = [&](const char* m) { issues.push_back({true, m}); };
    if (!finite(p.threshold)) err("proposition threshold must be finite");
    if (!finite(p.threshold2)) err("proposition threshold2 must be finite");
    if (!finite(p.tolerance) || p.tolerance < 0)
        err("proposition tolerance must be finite and >= 0");
    if (p.kind == PropKind19::FixtureAttr) {
        if (p.fixture < 0) err("fixture index must be >= 0");
        if (fixtureCount >= 0 && p.fixture >= fixtureCount)
            err("fixture index out of range");
    }
    if (p.kind == PropKind19::CentroidAxis && (p.axis < 0 || p.axis > 2))
        err("centroid axis must be 0, 1 or 2");
    return issues;
}

namespace {
void validateFormulaRec(const Formula19& f, int fixtureCount, int depth,
                        int& nodes, std::vector<Issue>& issues) {
    ++nodes;
    if (depth > kMaxFormulaDepth19) {
        issues.push_back({true, "formula depth exceeds cap"});
        return;
    }
    if (nodes > kMaxFormulaNodes19) {
        if (nodes == kMaxFormulaNodes19 + 1)
            issues.push_back({true, "formula node count exceeds cap"});
        return;
    }
    auto need = [&](std::size_t n, const char* what) {
        if (f.children.size() != n)
            issues.push_back({true, std::string(what) + " child count"});
    };
    switch (f.kind) {
    case FormulaKind19::Prop: {
        need(0, "prop");
        auto sub = validateProp(f.prop, fixtureCount);
        issues.insert(issues.end(), sub.begin(), sub.end());
        break;
    }
    case FormulaKind19::Not:
    case FormulaKind19::Next:
        need(1, "unary");
        break;
    case FormulaKind19::And:
    case FormulaKind19::Or:
        if (f.children.empty())
            issues.push_back({true, "and/or need at least one child"});
        break;
    case FormulaKind19::Implies:
        need(2, "implies");
        break;
    case FormulaKind19::Always:
    case FormulaKind19::Eventually:
    case FormulaKind19::Until:
    case FormulaKind19::Sustained: {
        need(f.kind == FormulaKind19::Until ? 2 : 1, "temporal");
        if (f.lo < 0) issues.push_back({true, "window lo must be >= 0"});
        if (f.hi != -1 && f.hi < f.lo)
            issues.push_back({true, "window hi must be -1 or >= lo"});
        if (f.kind == FormulaKind19::Sustained && f.param < 1)
            issues.push_back({true, "sustained run must be >= 1"});
        break;
    }
    case FormulaKind19::Response:
        need(2, "response");
        if (f.hi < 0)
            issues.push_back({true, "response deadline must be >= 0"});
        break;
    case FormulaKind19::Watchdog:
        need(1, "watchdog");
        if (f.param < 1)
            issues.push_back({true, "watchdog period must be >= 1"});
        break;
    }
    for (const auto& c : f.children)
        validateFormulaRec(c, fixtureCount, depth + 1, nodes, issues);
}
bool hasError(const std::vector<Issue>& v) {
    return std::any_of(v.begin(), v.end(),
                       [](const Issue& i) { return i.error; });
}
} // namespace

std::vector<Issue> validateFormula(const Formula19& f, int fixtureCount) {
    std::vector<Issue> issues;
    int nodes = 0;
    validateFormulaRec(f, fixtureCount, 1, nodes, issues);
    return issues;
}

// -------------------------------------------------------------- builders
Formula19 propF(Prop19 p) {
    Formula19 f;
    f.kind = FormulaKind19::Prop;
    f.prop = p;
    return f;
}
Formula19 trueF() { Prop19 p; p.kind = PropKind19::True; return propF(p); }
Formula19 falseF() { Prop19 p; p.kind = PropKind19::False; return propF(p); }
Formula19 notF(Formula19 a) {
    Formula19 f; f.kind = FormulaKind19::Not;
    f.children = {std::move(a)}; return f;
}
Formula19 andF(std::vector<Formula19> cs) {
    Formula19 f; f.kind = FormulaKind19::And;
    f.children = std::move(cs); return f;
}
Formula19 orF(std::vector<Formula19> cs) {
    Formula19 f; f.kind = FormulaKind19::Or;
    f.children = std::move(cs); return f;
}
Formula19 impliesF(Formula19 a, Formula19 b) {
    Formula19 f; f.kind = FormulaKind19::Implies;
    f.children = {std::move(a), std::move(b)}; return f;
}
Formula19 alwaysF(Formula19 a, int lo, int hi) {
    Formula19 f; f.kind = FormulaKind19::Always; f.lo = lo; f.hi = hi;
    f.children = {std::move(a)}; return f;
}
Formula19 eventuallyF(Formula19 a, int lo, int hi) {
    Formula19 f; f.kind = FormulaKind19::Eventually; f.lo = lo; f.hi = hi;
    f.children = {std::move(a)}; return f;
}
Formula19 untilF(Formula19 phi, Formula19 psi, int lo, int hi) {
    Formula19 f; f.kind = FormulaKind19::Until; f.lo = lo; f.hi = hi;
    f.children = {std::move(phi), std::move(psi)}; return f;
}
Formula19 nextF(Formula19 a) {
    Formula19 f; f.kind = FormulaKind19::Next;
    f.children = {std::move(a)}; return f;
}
Formula19 responseF(Formula19 trigger, Formula19 response, int deadlineFrames) {
    Formula19 f; f.kind = FormulaKind19::Response; f.hi = deadlineFrames;
    f.children = {std::move(trigger), std::move(response)}; return f;
}
Formula19 watchdogF(Formula19 a, int periodFrames) {
    Formula19 f; f.kind = FormulaKind19::Watchdog; f.param = periodFrames;
    f.children = {std::move(a)}; return f;
}
Formula19 sustainedF(Formula19 a, int runFrames, int lo, int hi) {
    Formula19 f; f.kind = FormulaKind19::Sustained;
    f.param = runFrames; f.lo = lo; f.hi = hi;
    f.children = {std::move(a)}; return f;
}
Prop19 attrProp(AttributeId a, Aggregate19 agg, Cmp19 cmp, double threshold) {
    Prop19 p; p.kind = PropKind19::Attr; p.attr = a; p.aggregate = agg;
    p.cmp = cmp; p.threshold = threshold; return p;
}
Prop19 fixtureProp(int fixture, AttributeId a, Cmp19 cmp, double threshold) {
    Prop19 p; p.kind = PropKind19::FixtureAttr; p.fixture = fixture;
    p.attr = a; p.cmp = cmp; p.threshold = threshold; return p;
}
Prop19 fluxMeanProp(Cmp19 cmp, double threshold) {
    Prop19 p; p.kind = PropKind19::FluxMean; p.cmp = cmp;
    p.threshold = threshold; return p;
}
Prop19 fluxTotalProp(Cmp19 cmp, double threshold) {
    Prop19 p; p.kind = PropKind19::FluxTotal; p.cmp = cmp;
    p.threshold = threshold; return p;
}
Prop19 litProp(double litLevel, Cmp19 cmp, double threshold) {
    Prop19 p; p.kind = PropKind19::LitFraction; p.threshold2 = litLevel;
    p.cmp = cmp; p.threshold = threshold; return p;
}
Prop19 drivenProp(AttributeId a, Cmp19 cmp, double threshold) {
    Prop19 p; p.kind = PropKind19::DrivenFraction; p.attr = a; p.cmp = cmp;
    p.threshold = threshold; return p;
}
Prop19 stepProp(AttributeId a, Cmp19 cmp, double threshold) {
    Prop19 p; p.kind = PropKind19::FrameStep; p.attr = a; p.cmp = cmp;
    p.threshold = threshold; return p;
}
Prop19 centroidProp(int axis, Cmp19 cmp, double threshold) {
    Prop19 p; p.kind = PropKind19::CentroidAxis; p.axis = axis; p.cmp = cmp;
    p.threshold = threshold; return p;
}

std::string describeProp(const Prop19& p) {
    std::string storage;
    std::string a = attrTextName(p.attr, storage);
    std::string cmp(cmpName(p.cmp));
    std::string thr = fmtNum(p.threshold);
    switch (p.kind) {
    case PropKind19::True: return "true";
    case PropKind19::False: return "false";
    case PropKind19::Attr:
        return std::string(aggregateName(p.aggregate)) + " " + a + " " + cmp +
               " " + thr;
    case PropKind19::FixtureAttr:
        return "fixture " + std::to_string(p.fixture) + " " + a + " " + cmp +
               " " + thr;
    case PropKind19::FluxMean: return "mean flux " + cmp + " " + thr;
    case PropKind19::FluxTotal: return "total flux " + cmp + " " + thr;
    case PropKind19::LitFraction:
        return "lit fraction (>" + fmtNum(p.threshold2) + ") " + cmp + " " + thr;
    case PropKind19::DrivenFraction:
        return "driven fraction of " + a + " " + cmp + " " + thr;
    case PropKind19::FrameStep:
        return "max " + a + " step " + cmp + " " + thr;
    case PropKind19::CentroidAxis:
        return std::string("centroid ") + "xyz"[std::clamp(p.axis, 0, 2)] +
               " " + cmp + " " + thr;
    }
    return "true";
}

Verdict19 evalProp(const fx9::BakedShow9& baked, const Layout13& layout,
                   const Prop19& p, int frame, double* valueOut) noexcept {
    if (!bakeShapeOk(baked)) {
        if (valueOut) *valueOut = kNaN;
        return {Truth19::Unknown, kNaN};
    }
    Ctx ctx{baked, layout, baked.frameCount, baked.fixtureCount,
            static_cast<int>(baked.attributes.size())};
    return propFrame(ctx, p, frame, valueOut);
}

// ------------------------------------------------------------ evaluation
std::vector<Verdict19> evaluateAll(const fx9::BakedShow9& baked,
                                   const Layout13& layout,
                                   const Formula19& f) {
    if (!bakeShapeOk(baked)) return {};
    if (hasError(validateFormula(f, baked.fixtureCount))) return {};
    Ctx ctx{baked, layout, baked.frameCount, baked.fixtureCount,
            static_cast<int>(baked.attributes.size())};
    return evalNode(ctx, f);
}

CheckResult19 checkFormula(const fx9::BakedShow9& baked,
                           const Layout13& layout, const Formula19& f,
                           int startFrame) {
    CheckResult19 r;
    r.startFrame = startFrame;
    if (!bakeShapeOk(baked)) {
        r.issues.push_back({true, "bake shape invalid or over caps"});
        return r;
    }
    r.issues = validateFormula(f, baked.fixtureCount);
    if (hasError(r.issues)) return r;
    if (startFrame < 0 || startFrame >= baked.frameCount) {
        r.issues.push_back({true, "start frame out of range"});
        return r;
    }
    auto all = evaluateAll(baked, layout, f);
    r.ok = true;
    r.verdict = all[static_cast<std::size_t>(startFrame)];
    return r;
}

std::vector<double> marginProfile(const fx9::BakedShow9& baked,
                                  const Layout13& layout,
                                  const Formula19& f) {
    auto all = evaluateAll(baked, layout, f);
    std::vector<double> out;
    out.reserve(all.size());
    for (auto v : all) out.push_back(v.margin);
    return out;
}

// -------------------------------------------------------------- diagnose
namespace {
Diagnosis19 diagRec(const fx9::BakedShow9& baked, const Layout13& layout,
                    const Formula19& f, int t) {
    Diagnosis19 d;
    d.ok = true;
    int F = baked.frameCount;
    auto all = evaluateAll(baked, layout, f);
    d.verdict = all[static_cast<std::size_t>(t)];
    d.criticalFrame = t;
    auto childDiag = [&](int idx, int frame) {
        Diagnosis19 sub = diagRec(baked, layout, f.children[static_cast<std::size_t>(idx)], frame);
        sub.path.insert(sub.path.begin(), idx);
        sub.verdict = d.verdict;  // report the root-of-this-call verdict
        return sub;
    };
    switch (f.kind) {
    case FormulaKind19::Prop: {
        double value = kNaN;
        (void)evalProp(baked, layout, f.prop, t, &value);
        d.leaf = describeProp(f.prop);
        d.leafValue = value;
        d.explanation = d.leaf + " is " + fmtFixed(value) + " at frame " +
                        std::to_string(t) + " (" +
                        std::string(truthName(d.verdict.truth)) + ", margin " +
                        fmtFixed(d.verdict.margin) + ")";
        return d;
    }
    case FormulaKind19::Not: {
        Diagnosis19 sub = childDiag(0, t);
        sub.explanation = "negation of: " + sub.explanation;
        return sub;
    }
    case FormulaKind19::Next: {
        if (t + 1 >= F) {
            d.leaf = "next frame past end of trace";
            d.leafValue = kNaN;
            d.explanation = "next-frame property is unknown at the last frame";
            return d;
        }
        return childDiag(0, t + 1);
    }
    case FormulaKind19::And:
    case FormulaKind19::Or: {
        int best = 0;
        double bestKey = f.kind == FormulaKind19::And ? kInf : -kInf;
        for (std::size_t i = 0; i < f.children.size(); ++i) {
            auto cv = evaluateAll(baked, layout, f.children[i]);
            Verdict19 v = cv[static_cast<std::size_t>(t)];
            double key = std::isnan(v.margin)
                             ? (f.kind == FormulaKind19::And ? -1e18 : 1e18)
                             : v.margin;
            // A deciding truth value wins over margin ordering.
            if (f.kind == FormulaKind19::And && v.isFalse()) key = -1e19;
            if (f.kind == FormulaKind19::Or && v.isTrue()) key = 1e19;
            if ((f.kind == FormulaKind19::And && key < bestKey) ||
                (f.kind == FormulaKind19::Or && key > bestKey)) {
                bestKey = key;
                best = static_cast<int>(i);
            }
        }
        return childDiag(best, t);
    }
    case FormulaKind19::Implies: {
        auto av = evaluateAll(baked, layout, f.children[0]);
        if (av[static_cast<std::size_t>(t)].isFalse()) {
            Diagnosis19 sub = childDiag(0, t);
            sub.vacuous = true;
            sub.explanation =
                "implication holds vacuously: antecedent is false (" +
                sub.explanation + ")";
            return sub;
        }
        return childDiag(1, t);
    }
    case FormulaKind19::Always:
    case FormulaKind19::Eventually: {
        auto cv = evaluateAll(baked, layout, f.children[0]);
        int L = std::min(t + f.lo, F - 1);
        int R = (f.hi == -1) ? F - 1 : std::min(t + f.hi, F - 1);
        int best = L;
        double bestKey = f.kind == FormulaKind19::Always ? kInf : -kInf;
        for (int i = L; i <= R; ++i) {
            Verdict19 v = cv[static_cast<std::size_t>(i)];
            double key = std::isnan(v.margin)
                             ? (f.kind == FormulaKind19::Always ? -1e18 : 1e18)
                             : v.margin;
            if (f.kind == FormulaKind19::Always && v.isFalse()) {
                best = i;  // first violation
                break;
            }
            if ((f.kind == FormulaKind19::Always && key < bestKey) ||
                (f.kind == FormulaKind19::Eventually && key > bestKey)) {
                bestKey = key;
                best = i;
            }
        }
        return childDiag(0, best);
    }
    case FormulaKind19::Until: {
        auto phi = evaluateAll(baked, layout, f.children[0]);
        auto psi = evaluateAll(baked, layout, f.children[1]);
        int L = t + f.lo;
        int R = (f.hi == -1) ? F - 1 : std::min(t + f.hi, F - 1);
        double phiMin = kInf;
        int phiArgmin = t;
        for (int j = t; j < std::min(L, F); ++j) {
            double m = phi[static_cast<std::size_t>(j)].margin;
            if (!std::isnan(m) && m < phiMin) { phiMin = m; phiArgmin = j; }
        }
        int bestK = std::clamp(L, 0, F - 1);
        double bestScore = -kInf, bestPhiMin = kInf;
        int bestPhiArgmin = phiArgmin;
        for (int k = L; k <= R; ++k) {
            double ps = psi[static_cast<std::size_t>(k)].margin;
            double score = std::isnan(ps) ? -1e18
                           : (k == t ? ps : std::min(ps, phiMin));
            if (score > bestScore) {
                bestScore = score;
                bestK = k;
                bestPhiMin = phiMin;
                bestPhiArgmin = phiArgmin;
            }
            double m = phi[static_cast<std::size_t>(k)].margin;
            if (!std::isnan(m) && m < phiMin) { phiMin = m; phiArgmin = k; }
        }
        double psMargin = psi[static_cast<std::size_t>(bestK)].margin;
        if (bestK > t && !std::isnan(psMargin) && bestPhiMin < psMargin)
            return childDiag(0, bestPhiArgmin);
        return childDiag(1, bestK);
    }
    case FormulaKind19::Response: {
        auto trig = evaluateAll(baked, layout, f.children[0]);
        auto resp = evaluateAll(baked, layout, f.children[1]);
        int worstTrigger = -1;
        double worstKey = kInf;
        for (int s = t; s < F; ++s) {
            if (!trig[static_cast<std::size_t>(s)].isTrue()) continue;
            int R = std::min(s + f.hi, F - 1);
            double best = -kInf;
            bool anyTrue = false, anyUnknown = false;
            for (int i = s; i <= R; ++i) {
                Verdict19 v = resp[static_cast<std::size_t>(i)];
                if (v.isTrue()) anyTrue = true;
                if (v.truth == Truth19::Unknown) anyUnknown = true;
                if (!std::isnan(v.margin)) best = std::max(best, v.margin);
            }
            double key = (!anyTrue && !anyUnknown && s + f.hi < F) ? -1e19 : best;
            if (key < worstKey) { worstKey = key; worstTrigger = s; }
        }
        if (worstTrigger < 0) {
            d.vacuous = true;
            d.leaf = "response (trigger never fired)";
            d.leafValue = kNaN;
            d.explanation =
                "response property holds vacuously: the trigger never "
                "fired from frame " + std::to_string(t);
            return d;
        }
        int R = std::min(worstTrigger + f.hi, F - 1);
        int bestFrame = worstTrigger;
        double bestMargin = -kInf;
        for (int i = worstTrigger; i <= R; ++i) {
            double m = resp[static_cast<std::size_t>(i)].margin;
            if (!std::isnan(m) && m > bestMargin) {
                bestMargin = m;
                bestFrame = i;
            }
        }
        Diagnosis19 sub = childDiag(1, bestFrame);
        sub.explanation = "worst trigger at frame " +
                          std::to_string(worstTrigger) + "; best response: " +
                          sub.explanation;
        return sub;
    }
    case FormulaKind19::Watchdog: {
        auto cv = evaluateAll(baked, layout, f.children[0]);
        int K = std::max(f.param, 1);
        int lastStart = F - K;
        if (lastStart < t) {
            d.vacuous = true;
            d.leaf = "watchdog (trace shorter than period)";
            d.leafValue = kNaN;
            d.explanation = "watchdog holds vacuously: no full period "
                            "window inside the trace";
            return d;
        }
        int worstStart = t;
        double worstKey = kInf;
        for (int s = t; s <= lastStart; ++s) {
            double best = -kInf;
            bool anyTrue = false, anyUnknown = false;
            for (int i = s; i < s + K; ++i) {
                Verdict19 v = cv[static_cast<std::size_t>(i)];
                if (v.isTrue()) anyTrue = true;
                if (v.truth == Truth19::Unknown) anyUnknown = true;
                if (!std::isnan(v.margin)) best = std::max(best, v.margin);
            }
            double key = (!anyTrue && !anyUnknown) ? -1e19 : best;
            if (key < worstKey) { worstKey = key; worstStart = s; }
        }
        int bestFrame = worstStart;
        double bestMargin = -kInf;
        for (int i = worstStart; i < worstStart + K; ++i) {
            double m = cv[static_cast<std::size_t>(i)].margin;
            if (!std::isnan(m) && m > bestMargin) {
                bestMargin = m;
                bestFrame = i;
            }
        }
        Diagnosis19 sub = childDiag(0, bestFrame);
        sub.explanation = "worst watchdog window starts at frame " +
                          std::to_string(worstStart) + "; best inside: " +
                          sub.explanation;
        return sub;
    }
    case FormulaKind19::Sustained: {
        auto cv = evaluateAll(baked, layout, f.children[0]);
        int D = std::max(f.param, 1);
        int L = t + f.lo;
        int R = (f.hi == -1) ? F - 1 : std::min(t + f.hi, F - 1);
        int bestEnd = std::clamp(L + D - 1, 0, F - 1);
        double bestRunMin = -kInf;
        for (int end = L + D - 1; end <= R; ++end) {
            double runMin = kInf;
            for (int i = end - D + 1; i <= end; ++i) {
                double m = cv[static_cast<std::size_t>(i)].margin;
                runMin = std::isnan(m) ? -1e18 : std::min(runMin, m);
            }
            if (runMin > bestRunMin) { bestRunMin = runMin; bestEnd = end; }
        }
        int worstFrame = bestEnd;
        double worstMargin = kInf;
        for (int i = std::max(bestEnd - D + 1, 0); i <= bestEnd; ++i) {
            double m = cv[static_cast<std::size_t>(i)].margin;
            if (!std::isnan(m) && m < worstMargin) {
                worstMargin = m;
                worstFrame = i;
            }
        }
        Diagnosis19 sub = childDiag(0, worstFrame);
        sub.explanation = "best sustained run ends at frame " +
                          std::to_string(bestEnd) + "; weakest inside: " +
                          sub.explanation;
        return sub;
    }
    }
    return d;
}
} // namespace

Diagnosis19 diagnose(const fx9::BakedShow9& baked, const Layout13& layout,
                     const Formula19& f, int startFrame) {
    Diagnosis19 d;
    CheckResult19 check = checkFormula(baked, layout, f, startFrame);
    if (!check.ok) {
        d.verdict = {Truth19::Unknown, kNaN};
        d.explanation = "diagnosis unavailable: invalid bake or formula";
        return d;
    }
    return diagRec(baked, layout, f, startFrame);
}

// ------------------------------------------------- classification / shape
namespace {
struct ClassFlags { bool safety = false, liveness = false; };
ClassFlags classifyRec(const Formula19& f, bool positive) {
    ClassFlags out;
    auto merge = [&](ClassFlags sub) {
        out.safety = out.safety || sub.safety;
        out.liveness = out.liveness || sub.liveness;
    };
    switch (f.kind) {
    case FormulaKind19::Prop:
        break;
    case FormulaKind19::Not:
        merge(classifyRec(f.children[0], !positive));
        break;
    case FormulaKind19::And:
    case FormulaKind19::Or:
        for (const auto& c : f.children) merge(classifyRec(c, positive));
        break;
    case FormulaKind19::Implies:
        merge(classifyRec(f.children[0], !positive));
        merge(classifyRec(f.children[1], positive));
        break;
    case FormulaKind19::Always:
    case FormulaKind19::Response:
    case FormulaKind19::Watchdog:
        if (positive) out.safety = true; else out.liveness = true;
        for (const auto& c : f.children) merge(classifyRec(c, positive));
        break;
    case FormulaKind19::Eventually:
    case FormulaKind19::Until:
    case FormulaKind19::Sustained:
        if (positive) out.liveness = true; else out.safety = true;
        for (const auto& c : f.children) merge(classifyRec(c, positive));
        break;
    case FormulaKind19::Next:
        merge(classifyRec(f.children[0], positive));
        break;
    }
    return out;
}
void statsRec(const Formula19& f, int depth, int temporalDepth,
              FormulaStats19& s) {
    ++s.nodes;
    s.depth = std::max(s.depth, depth);
    bool temporal = f.kind == FormulaKind19::Always ||
                    f.kind == FormulaKind19::Eventually ||
                    f.kind == FormulaKind19::Until ||
                    f.kind == FormulaKind19::Next ||
                    f.kind == FormulaKind19::Response ||
                    f.kind == FormulaKind19::Watchdog ||
                    f.kind == FormulaKind19::Sustained;
    if (temporal) {
        ++temporalDepth;
        s.temporalDepth = std::max(s.temporalDepth, temporalDepth);
    }
    for (const auto& c : f.children) statsRec(c, depth + 1, temporalDepth, s);
}
int horizonRec(const Formula19& f) {
    auto childMax = [&]() {
        int best = 0;
        for (const auto& c : f.children) {
            int h = horizonRec(c);
            if (h < 0) return -1;
            best = std::max(best, h);
        }
        return best;
    };
    switch (f.kind) {
    case FormulaKind19::Prop: return 0;
    case FormulaKind19::Not:
    case FormulaKind19::And:
    case FormulaKind19::Or:
    case FormulaKind19::Implies: return childMax();
    case FormulaKind19::Next: {
        int h = horizonRec(f.children[0]);
        return h < 0 ? -1 : h + 1;
    }
    case FormulaKind19::Always:
    case FormulaKind19::Eventually:
    case FormulaKind19::Until:
    case FormulaKind19::Sustained: {
        if (f.hi == -1) return -1;
        int h = childMax();
        return h < 0 ? -1 : f.hi + h;
    }
    case FormulaKind19::Response:
    case FormulaKind19::Watchdog:
        return -1;  // scans triggers/windows to the end of the trace
    }
    return -1;
}
} // namespace

FormulaStats19 formulaStats(const Formula19& f) {
    FormulaStats19 s;
    statsRec(f, 1, 0, s);
    s.horizonFrames = horizonRec(f);
    ClassFlags flags = classifyRec(f, true);
    if (flags.safety && flags.liveness)
        s.classification = Classification19::Mixed;
    else if (flags.safety)
        s.classification = Classification19::Safety;
    else if (flags.liveness)
        s.classification = Classification19::Liveness;
    else
        s.classification = Classification19::Propositional;
    return s;
}

namespace {
bool isPropKind(const Formula19& f, PropKind19 k) {
    return f.kind == FormulaKind19::Prop && f.prop.kind == k;
}
Formula19 simplifyPass(const Formula19& f) {
    Formula19 g = f;
    for (auto& c : g.children) c = simplifyPass(c);
    switch (g.kind) {
    case FormulaKind19::Not: {
        const Formula19& c = g.children[0];
        if (c.kind == FormulaKind19::Not) return c.children[0];
        if (isPropKind(c, PropKind19::True)) return falseF();
        if (isPropKind(c, PropKind19::False)) return trueF();
        if (c.kind == FormulaKind19::Always)
            return eventuallyF(notF(c.children[0]), c.lo, c.hi);
        if (c.kind == FormulaKind19::Eventually)
            return alwaysF(notF(c.children[0]), c.lo, c.hi);
        if (c.kind == FormulaKind19::And) {
            std::vector<Formula19> cs;
            for (const auto& x : c.children) cs.push_back(notF(x));
            return orF(std::move(cs));
        }
        if (c.kind == FormulaKind19::Or) {
            std::vector<Formula19> cs;
            for (const auto& x : c.children) cs.push_back(notF(x));
            return andF(std::move(cs));
        }
        if (c.kind == FormulaKind19::Implies)
            return andF({c.children[0], notF(c.children[1])});
        return g;
    }
    case FormulaKind19::And:
    case FormulaKind19::Or: {
        bool isAnd = g.kind == FormulaKind19::And;
        std::vector<Formula19> flat;
        for (auto& c : g.children) {
            if (c.kind == g.kind) {
                for (auto& x : c.children) flat.push_back(std::move(x));
            } else {
                flat.push_back(std::move(c));
            }
        }
        std::vector<Formula19> kept;
        for (auto& c : flat) {
            if (isAnd && isPropKind(c, PropKind19::False)) return falseF();
            if (!isAnd && isPropKind(c, PropKind19::True)) return trueF();
            if (isAnd && isPropKind(c, PropKind19::True)) continue;
            if (!isAnd && isPropKind(c, PropKind19::False)) continue;
            kept.push_back(std::move(c));
        }
        if (kept.empty()) return isAnd ? trueF() : falseF();
        if (kept.size() == 1) return kept[0];
        g.children = std::move(kept);
        return g;
    }
    case FormulaKind19::Implies: {
        const Formula19& a = g.children[0];
        const Formula19& b = g.children[1];
        if (isPropKind(a, PropKind19::False)) return trueF();
        if (isPropKind(b, PropKind19::True)) return trueF();
        if (isPropKind(a, PropKind19::True)) return b;
        if (isPropKind(b, PropKind19::False)) return notF(a);
        return g;
    }
    case FormulaKind19::Always: {
        const Formula19& c = g.children[0];
        if (isPropKind(c, PropKind19::True) && g.hi == -1) return trueF();
        if (isPropKind(c, PropKind19::False) && g.lo == 0) return falseF();
        if (c.kind == FormulaKind19::Always) {
            int hi = (g.hi == -1 || c.hi == -1) ? -1 : g.hi + c.hi;
            return alwaysF(c.children[0], g.lo + c.lo, hi);
        }
        if (c.kind == FormulaKind19::And) {
            std::vector<Formula19> cs;
            for (const auto& x : c.children) cs.push_back(alwaysF(x, g.lo, g.hi));
            return andF(std::move(cs));
        }
        return g;
    }
    case FormulaKind19::Eventually: {
        const Formula19& c = g.children[0];
        if (isPropKind(c, PropKind19::True) && g.lo == 0) return trueF();
        if (isPropKind(c, PropKind19::False) && g.hi == -1) return falseF();
        if (c.kind == FormulaKind19::Eventually) {
            int hi = (g.hi == -1 || c.hi == -1) ? -1 : g.hi + c.hi;
            return eventuallyF(c.children[0], g.lo + c.lo, hi);
        }
        if (c.kind == FormulaKind19::Or) {
            std::vector<Formula19> cs;
            for (const auto& x : c.children)
                cs.push_back(eventuallyF(x, g.lo, g.hi));
            return orF(std::move(cs));
        }
        return g;
    }
    default:
        return g;
    }
}
} // namespace

Formula19 simplifyFormula(const Formula19& f) {
    Formula19 cur = f;
    for (int i = 0; i < 16; ++i) {
        Formula19 next = simplifyPass(cur);
        if (next == cur) break;
        cur = std::move(next);
    }
    return cur;
}

// -------------------------------------------------------- vacuity check
namespace {
void vacuityRec(const fx9::BakedShow9& baked, const Layout13& layout,
                const Formula19& f, VacuityReport19& r) {
    if (f.kind == FormulaKind19::Implies ||
        f.kind == FormulaKind19::Response) {
        auto antecedent = evaluateAll(baked, layout, f.children[0]);
        int trueFrames = 0;
        for (auto v : antecedent) if (v.isTrue()) ++trueFrames;
        ++r.implications;
        double coverage = antecedent.empty()
                              ? 0.0
                              : static_cast<double>(trueFrames) /
                                    static_cast<double>(antecedent.size());
        r.minCoverage = std::min(r.minCoverage, coverage);
        if (trueFrames == 0) ++r.vacuousNodes;
    }
    for (const auto& c : f.children) vacuityRec(baked, layout, c, r);
}
} // namespace

VacuityReport19 vacuityCheck(const fx9::BakedShow9& baked,
                             const Layout13& layout, const Formula19& f) {
    VacuityReport19 r;
    if (!bakeShapeOk(baked) ||
        hasError(validateFormula(f, baked.fixtureCount)))
        return r;
    r.ok = true;
    vacuityRec(baked, layout, f, r);
    r.vacuous = r.vacuousNodes > 0;
    if (r.implications == 0) r.minCoverage = 1.0;
    return r;
}

// ------------------------------------------------------------ templates
Formula19 neverExceeds(AttributeId a, double threshold) {
    return alwaysF(propF(attrProp(a, Aggregate19::All, Cmp19::Le, threshold)));
}
Formula19 alwaysAtLeast(AttributeId a, double threshold) {
    return alwaysF(propF(attrProp(a, Aggregate19::All, Cmp19::Ge, threshold)));
}
Formula19 eventuallyReaches(AttributeId a, double threshold, int withinFrames) {
    return eventuallyF(
        propF(attrProp(a, Aggregate19::Any, Cmp19::Ge, threshold)), 0,
        withinFrames);
}
Formula19 fluxCeiling(double meanThreshold) {
    return alwaysF(propF(fluxMeanProp(Cmp19::Le, meanThreshold)));
}
Formula19 litFloor(double fraction, double litLevel) {
    return alwaysF(propF(litProp(litLevel, Cmp19::Ge, fraction)));
}
Formula19 slewLimit(AttributeId a, double maxStepPerFrame) {
    return alwaysF(propF(stepProp(a, Cmp19::Le, maxStepPerFrame)));
}
Formula19 drivenAlways(AttributeId a, double minFraction) {
    return alwaysF(propF(drivenProp(a, Cmp19::Ge, minFraction)));
}
Formula19 watchdogLit(int periodFrames, double minLitFraction,
                      double litLevel) {
    return watchdogF(propF(litProp(litLevel, Cmp19::Ge, minLitFraction)),
                     periodFrames);
}
Formula19 sustainedLit(int runFrames, double minLitFraction, double litLevel) {
    return sustainedF(propF(litProp(litLevel, Cmp19::Ge, minLitFraction)),
                      runFrames);
}
Formula19 darkWithin(Prop19 trigger, int deadlineFrames, double darkThreshold) {
    return responseF(propF(trigger),
                     propF(fluxMeanProp(Cmp19::Le, darkThreshold)),
                     deadlineFrames);
}

namespace {
NamedProperty19 named(const char* name, const char* desc, Severity19 sev,
                      Formula19 f) {
    NamedProperty19 p;
    p.name = name;
    p.description = desc;
    p.severity = sev;
    p.formula = std::move(f);
    return p;
}
} // namespace

std::vector<PropertySet19> propertyPresets() {
    std::vector<PropertySet19> out;
    {
        PropertySet19 s;
        s.name = "Broadcast Safe";
        s.properties = {
            named("Flux ceiling", "Mean flux stays camera-friendly",
                  Severity19::Critical, fluxCeiling(0.85)),
            named("Strobe limit", "Strobe never above ~3 Hz canonical",
                  Severity19::Critical, neverExceeds(attr::Strobe, 0.12)),
            named("Dimmer step", "No visible dimmer pops",
                  Severity19::Warning, slewLimit(attr::Dimmer, 0.35)),
            named("Driven coverage", "Dimmer driven on >=95% of fixtures",
                  Severity19::Warning, drivenAlways(attr::Dimmer, 0.95)),
            named("Some light", "At least 10% of fixtures lit throughout",
                  Severity19::Info, litFloor(0.10)),
        };
        out.push_back(std::move(s));
    }
    {
        PropertySet19 s;
        s.name = "Theatre Calm";
        s.properties = {
            named("Gentle dimmer", "Slow, invisible dimmer movement",
                  Severity19::Critical, slewLimit(attr::Dimmer, 0.08)),
            named("Gentle pan", "Slow pan movement", Severity19::Warning,
                  slewLimit(attr::Pan, 0.05)),
            named("Flux ceiling", "Restraint for spoken scenes",
                  Severity19::Warning, fluxCeiling(0.80)),
            named("Near-no strobe", "Strobe essentially off",
                  Severity19::Critical, neverExceeds(attr::Strobe, 0.04)),
            named("Eventually lit", "The stage does light up",
                  Severity19::Info,
                  eventuallyF(propF(litProp(0.05, Cmp19::Ge, 0.25)))),
        };
        out.push_back(std::move(s));
    }
    {
        PropertySet19 s;
        s.name = "Club Energy";
        s.properties = {
            named("Peak reached", "Full energy within 30 s at 30 fps",
                  Severity19::Warning,
                  eventuallyF(propF(fluxMeanProp(Cmp19::Ge, 0.70)), 0, 900)),
            named("Sustained crowd light", "Half the rig lit for 2 s",
                  Severity19::Info, sustainedLit(60, 0.50)),
            named("Flux ceiling", "Headroom below full-on",
                  Severity19::Warning, fluxCeiling(0.98)),
            named("No long darkness", "Light returns at least every 5 s",
                  Severity19::Warning, watchdogLit(150, 0.10)),
        };
        out.push_back(std::move(s));
    }
    {
        PropertySet19 s;
        s.name = "Photosafety Guard";
        s.properties = {
            named("Strobe limit", "Strobe never above ~3 Hz canonical "
                  "(model guidance, not a certification)",
                  Severity19::Critical, neverExceeds(attr::Strobe, 0.12)),
            named("Dimmer step", "Limits full-field flash amplitude rate",
                  Severity19::Critical, slewLimit(attr::Dimmer, 0.50)),
            named("Flux ceiling", "Mean flux headroom", Severity19::Warning,
                  fluxCeiling(0.90)),
        };
        out.push_back(std::move(s));
    }
    {
        PropertySet19 s;
        s.name = "Rig Health";
        s.properties = {
            named("Driven coverage", "Every fixture driven on dimmer",
                  Severity19::Critical, drivenAlways(attr::Dimmer, 1.0)),
            named("Pan slew", "Pan never jumps implausibly",
                  Severity19::Warning, slewLimit(attr::Pan, 0.25)),
            named("Tilt slew", "Tilt never jumps implausibly",
                  Severity19::Warning, slewLimit(attr::Tilt, 0.25)),
            named("Light returns", "Some light at least every 10 s",
                  Severity19::Info, watchdogLit(300, 0.05)),
            named("Eventually lit", "Rig proves it can light",
                  Severity19::Info,
                  eventuallyF(propF(litProp(0.05, Cmp19::Ge, 0.10)))),
        };
        out.push_back(std::move(s));
    }
    return out;
}

bool propertyPresetByName(std::string_view name, PropertySet19& out) {
    for (auto& s : propertyPresets()) {
        if (s.name == name) {
            out = std::move(s);
            return true;
        }
    }
    return false;
}

AuditReport19 auditProperties(const fx9::BakedShow9& baked,
                              const Layout13& layout,
                              const PropertySet19& set) {
    AuditReport19 r;
    if (!bakeShapeOk(baked)) return r;
    r.ok = true;
    r.worstMargin = kInf;
    for (const auto& p : set.properties) {
        PropertyResult19 res;
        res.name = p.name;
        res.severity = p.severity;
        CheckResult19 check = checkFormula(baked, layout, p.formula, 0);
        if (!check.ok) {
            res.verdict = {Truth19::Unknown, kNaN};
            ++r.unknown;
        } else {
            res.verdict = check.verdict;
            Diagnosis19 d = diagnose(baked, layout, p.formula, 0);
            res.criticalFrame = d.criticalFrame;
            if (check.verdict.isTrue()) ++r.passed;
            else if (check.verdict.isFalse()) {
                ++r.failed;
                if (p.severity == Severity19::Critical) ++r.criticalFailed;
            } else {
                ++r.unknown;
            }
            if (!std::isnan(check.verdict.margin))
                r.worstMargin = std::min(r.worstMargin, check.verdict.margin);
        }
        r.results.push_back(std::move(res));
    }
    if (r.worstMargin == kInf) r.worstMargin = 0.0;
    return r;
}

// --------------------------------------------------------------- mining
MiningReport19 mineInvariants(const fx9::BakedShow9& baked, double slack) {
    MiningReport19 r;
    if (!bakeShapeOk(baked)) return r;
    slack = std::max(slack, 0.0);
    r.ok = true;
    int F = baked.frameCount, fixtures = baked.fixtureCount;
    int cols = static_cast<int>(baked.attributes.size());
    auto cell = [&](int frame, int fx, int col) {
        return baked.frames[(static_cast<std::size_t>(frame) * fixtures + fx) *
                                cols + col];
    };
    for (int col = 0; col < cols; ++col) {
        MinedBound19 b;
        b.attr = baked.attributes[static_cast<std::size_t>(col)];
        b.lo = kInf;
        b.hi = -kInf;
        long long driven = 0;
        for (int frame = 0; frame < F; ++frame) {
            for (int fx = 0; fx < fixtures; ++fx) {
                double v = cell(frame, fx, col);
                if (!finite(v)) continue;
                ++driven;
                b.lo = std::min(b.lo, v);
                b.hi = std::max(b.hi, v);
                if (frame > 0) {
                    double prev = cell(frame - 1, fx, col);
                    if (finite(prev))
                        b.maxStep = std::max(b.maxStep, std::abs(v - prev));
                }
            }
        }
        if (driven == 0) continue;
        b.drivenFraction = static_cast<double>(driven) /
                           (static_cast<double>(F) * fixtures);
        r.bounds.push_back(b);
        std::string storage;
        std::string name = attrTextName(b.attr, storage);
        r.properties.push_back(named(
            ("Mined " + name + " ceiling").c_str(),
            "Observed maximum, widened by slack", Severity19::Info,
            alwaysF(propF(attrProp(b.attr, Aggregate19::All, Cmp19::Le,
                                   b.hi + slack)))));
        r.properties.push_back(named(
            ("Mined " + name + " floor").c_str(),
            "Observed minimum, widened by slack", Severity19::Info,
            alwaysF(propF(attrProp(b.attr, Aggregate19::All, Cmp19::Ge,
                                   b.lo - slack)))));
    }
    int dimmerCol = baked.attrColumn(attr::Dimmer);
    if (dimmerCol >= 0) {
        r.fluxMin = kInf;
        r.fluxMax = -kInf;
        r.litMin = kInf;
        r.litMax = -kInf;
        int darkRun = 0;
        for (int frame = 0; frame < F; ++frame) {
            int driven = 0, lit = 0;
            double sum = 0;
            for (int fx = 0; fx < fixtures; ++fx) {
                double v = cell(frame, fx, dimmerCol);
                if (!finite(v)) continue;
                ++driven;
                sum += v;
                if (v > 0.05) ++lit;
            }
            if (driven == 0) {
                ++darkRun;
                r.longestDarkRun = std::max(r.longestDarkRun, darkRun);
                continue;
            }
            double flux = sum / driven;
            double litFrac = static_cast<double>(lit) / driven;
            r.fluxMin = std::min(r.fluxMin, flux);
            r.fluxMax = std::max(r.fluxMax, flux);
            r.litMin = std::min(r.litMin, litFrac);
            r.litMax = std::max(r.litMax, litFrac);
            if (flux < 0.02) {
                ++darkRun;
                r.longestDarkRun = std::max(r.longestDarkRun, darkRun);
            } else {
                darkRun = 0;
            }
        }
        if (r.fluxMax != -kInf) {
            r.properties.push_back(named(
                "Mined flux ceiling", "Observed mean-flux maximum + slack",
                Severity19::Info, fluxCeiling(r.fluxMax + slack)));
            r.properties.push_back(named(
                "Mined flux floor", "Observed mean-flux minimum - slack",
                Severity19::Info,
                alwaysF(propF(fluxMeanProp(Cmp19::Ge, r.fluxMin - slack)))));
            r.properties.push_back(named(
                "Mined lit floor", "Observed lit-fraction minimum - slack",
                Severity19::Info,
                alwaysF(propF(litProp(0.05, Cmp19::Ge,
                                      std::max(r.litMin - slack, 0.0))))));
            for (const auto& b : r.bounds) {
                if (b.attr == attr::Dimmer) {
                    r.properties.push_back(named(
                        "Mined dimmer slew", "Observed max dimmer step + slack",
                        Severity19::Info,
                        slewLimit(attr::Dimmer, b.maxStep + slack)));
                }
            }
        } else {
            r.fluxMin = r.fluxMax = r.litMin = r.litMax = 0;
        }
    }
    return r;
}

std::vector<Implication19> mineImplications(const fx9::BakedShow9& baked,
                                            int minSupport,
                                            double minConfidence) {
    std::vector<Implication19> out;
    if (!bakeShapeOk(baked)) return out;
    minSupport = std::max(minSupport, 1);
    minConfidence = clamp01(minConfidence);
    int F = baked.frameCount;
    struct Candidate {
        std::string desc;
        Prop19 prop;
        std::vector<char> truth;  // 1 true, 0 false, -1 unknown
        int trueCount = 0;
    };
    std::vector<Candidate> candidates;
    std::set<std::string> seenTruth;
    auto addCandidate = [&](Prop19 p, const std::vector<double>& series) {
        Candidate c;
        c.prop = p;
        c.desc = describeProp(p);
        c.truth.assign(static_cast<std::size_t>(F), -1);
        for (int frame = 0; frame < F; ++frame) {
            double value = series[static_cast<std::size_t>(frame)];
            if (!finite(value)) continue;
            Verdict19 v = cmpVerdict(value, p.cmp, p.threshold, p.tolerance);
            c.truth[static_cast<std::size_t>(frame)] = v.isTrue() ? 1 : 0;
            if (v.isTrue()) ++c.trueCount;
        }
        std::string key;
        key.push_back(static_cast<char>(p.kind));
        key.push_back(static_cast<char>(p.attr & 0xff));
        key.push_back(static_cast<char>((p.attr >> 8) & 0xff));
        key.append(c.truth.begin(), c.truth.end());
        if (!seenTruth.insert(key).second) return;  // duplicate behaviour
        candidates.push_back(std::move(c));
    };
    int fixtures = baked.fixtureCount;
    int cols = static_cast<int>(baked.attributes.size());
    for (int col = 0; col < cols; ++col) {
        AttributeId a = baked.attributes[static_cast<std::size_t>(col)];
        std::vector<double> frameSeries(static_cast<std::size_t>(F), kNaN);
        std::vector<double> drivenSeries(static_cast<std::size_t>(F), 0.0);
        std::vector<double> series;
        series.reserve(static_cast<std::size_t>(F));
        for (int frame = 0; frame < F; ++frame) {
            int driven = 0;
            double sum = 0;
            for (int fx = 0; fx < fixtures; ++fx) {
                double v = baked.frames[(static_cast<std::size_t>(frame) *
                                             fixtures + fx) * cols + col];
                if (finite(v)) { ++driven; sum += v; }
            }
            drivenSeries[static_cast<std::size_t>(frame)] =
                static_cast<double>(driven) / fixtures;
            if (driven > 0) {
                frameSeries[static_cast<std::size_t>(frame)] = sum / driven;
                series.push_back(sum / driven);
            }
        }
        if (series.size() < 4) continue;
        std::vector<double> sorted = series;
        std::sort(sorted.begin(), sorted.end());
        auto quantile = [&](double q) {
            double pos = q * static_cast<double>(sorted.size() - 1);
            std::size_t lo = static_cast<std::size_t>(std::floor(pos));
            std::size_t hi = std::min(lo + 1, sorted.size() - 1);
            double frac = pos - static_cast<double>(lo);
            return sorted[lo] * (1 - frac) + sorted[hi] * frac;
        };
        std::set<double> thresholds;
        for (double q : {0.25, 0.5, 0.75}) thresholds.insert(quantile(q));
        for (double thr : thresholds) {
            addCandidate(attrProp(a, Aggregate19::Mean, Cmp19::Gt, thr),
                         frameSeries);
            addCandidate(attrProp(a, Aggregate19::Mean, Cmp19::Lt, thr),
                         frameSeries);
        }
        addCandidate(drivenProp(a, Cmp19::Ge, 0.99), drivenSeries);
    }
    int dimmerCol = baked.attrColumn(attr::Dimmer);
    if (dimmerCol >= 0) {
        std::vector<double> litSeries(static_cast<std::size_t>(F), kNaN);
        for (int frame = 0; frame < F; ++frame) {
            int driven = 0, lit = 0;
            for (int fx = 0; fx < fixtures; ++fx) {
                double v = baked.frames[(static_cast<std::size_t>(frame) *
                                             fixtures + fx) * cols + dimmerCol];
                if (finite(v)) { ++driven; if (v > 0.05) ++lit; }
            }
            if (driven > 0)
                litSeries[static_cast<std::size_t>(frame)] =
                    static_cast<double>(lit) / driven;
        }
        for (double thr : {0.25, 0.5, 0.75}) {
            addCandidate(litProp(0.05, Cmp19::Ge, thr), litSeries);
            addCandidate(litProp(0.05, Cmp19::Le, thr), litSeries);
        }
    }
    for (std::size_t i = 0; i < candidates.size(); ++i) {
        const Candidate& a = candidates[i];
        if (a.trueCount < minSupport || a.trueCount >= F) continue;
        for (std::size_t j = 0; j < candidates.size(); ++j) {
            if (i == j) continue;
            const Candidate& b = candidates[j];
            if (b.trueCount >= F) continue;  // always-true consequent
            int support = 0;
            for (int frame = 0; frame < F; ++frame)
                if (a.truth[static_cast<std::size_t>(frame)] == 1 &&
                    b.truth[static_cast<std::size_t>(frame)] == 1)
                    ++support;
            if (support < minSupport) continue;
            double confidence =
                static_cast<double>(support) / a.trueCount;
            if (confidence < minConfidence) continue;
            Implication19 imp;
            imp.antecedent = a.desc;
            imp.consequent = b.desc;
            imp.support = support;
            imp.antecedentFrames = a.trueCount;
            imp.confidence = confidence;
            imp.exact = confidence >= 1.0;
            imp.formula = alwaysF(impliesF(propF(a.prop), propF(b.prop)));
            out.push_back(std::move(imp));
        }
    }
    std::sort(out.begin(), out.end(),
              [](const Implication19& x, const Implication19& y) {
                  if (x.support != y.support) return x.support > y.support;
                  if (x.confidence != y.confidence)
                      return x.confidence > y.confidence;
                  if (x.antecedent != y.antecedent)
                      return x.antecedent < y.antecedent;
                  return x.consequent < y.consequent;
              });
    if (out.size() > 50) out.resize(50);
    return out;
}

// ---------------------------------------------- counterexample minimising
namespace {
fx9::BakedShow9 sliceFrames(const fx9::BakedShow9& baked, int frames) {
    std::size_t cellsPerFrame = baked.cells();
    std::vector<double> cells(baked.frames.begin(),
                              baked.frames.begin() +
                                  static_cast<std::ptrdiff_t>(
                                      cellsPerFrame *
                                      static_cast<std::size_t>(frames)));
    return fx9::makeBake(baked.fixtureCount, baked.attributes, baked.fps,
                         std::move(cells));
}
// Classic ddmin: shrink `kept` while test(kept) stays true. On normal
// completion the result is 1-minimal.
template <typename Test>
void ddmin(std::vector<int>& kept, Test&& test) {
    if (kept.size() < 2) {
        if (kept.size() == 1 && test(std::vector<int>{})) kept.clear();
        return;
    }
    std::size_t n = 2;
    while (kept.size() >= 2) {
        std::size_t chunk = (kept.size() + n - 1) / n;
        bool reduced = false;
        for (std::size_t start = 0; start < kept.size(); start += chunk) {
            std::vector<int> candidate;
            for (std::size_t i = 0; i < kept.size(); ++i)
                if (i < start || i >= start + chunk)
                    candidate.push_back(kept[i]);
            if (candidate.size() == kept.size()) continue;
            if (test(candidate)) {
                kept = std::move(candidate);
                n = std::max<std::size_t>(n - 1, 2);
                reduced = true;
                break;
            }
        }
        if (reduced) continue;
        if (n >= kept.size()) break;
        n = std::min(kept.size(), n * 2);
    }
    if (kept.size() == 1 && test(std::vector<int>{})) kept.clear();
}
} // namespace

Counterexample19 minimizeCounterexample(const fx9::BakedShow9& baked,
                                        const Layout13& layout,
                                        const Formula19& f,
                                        int maxEvaluations) {
    Counterexample19 r;
    r.originalFrames = baked.frameCount;
    r.minimizedFrames = baked.frameCount;
    if (!bakeShapeOk(baked) ||
        hasError(validateFormula(f, baked.fixtureCount)))
        return r;
    maxEvaluations = std::max(maxEvaluations, 1);
    int evaluations = 0;
    auto verdictOf = [&](const fx9::BakedShow9& b) {
        ++evaluations;
        CheckResult19 c = checkFormula(b, layout, f, 0);
        return c.ok ? c.verdict : Verdict19{Truth19::Unknown, kNaN};
    };
    if (!verdictOf(baked).isFalse()) return r;  // nothing to minimise
    r.ok = true;

    // 1) Shortest violating prefix (safety / finite horizon only).
    int frames = baked.frameCount;
    FormulaStats19 stats = formulaStats(f);
    bool canTruncate = stats.classification == Classification19::Safety ||
                       stats.horizonFrames >= 0;
    if (canTruncate && frames > 1) {
        int lo = 1, hi = frames;  // hi violates
        while (lo < hi && evaluations < maxEvaluations) {
            int mid = lo + (hi - lo) / 2;
            if (verdictOf(sliceFrames(baked, mid)).isFalse())
                hi = mid;
            else
                lo = mid + 1;
        }
        frames = hi;
        while (frames > 1 && evaluations < maxEvaluations &&
               verdictOf(sliceFrames(baked, frames - 1)).isFalse())
            --frames;
    }
    r.minimizedFrames = frames;
    fx9::BakedShow9 base = sliceFrames(baked, frames);
    int fixtures = baked.fixtureCount;
    int cols = static_cast<int>(baked.attributes.size());

    std::vector<int> keptFixtures(static_cast<std::size_t>(fixtures));
    std::iota(keptFixtures.begin(), keptFixtures.end(), 0);
    std::vector<int> keptCols(static_cast<std::size_t>(cols));
    std::iota(keptCols.begin(), keptCols.end(), 0);

    auto buildCandidate = [&](const std::vector<int>& kf,
                              const std::vector<int>& kc,
                              bool updateHash = false) {
        std::vector<char> fxKept(static_cast<std::size_t>(fixtures), 0);
        std::vector<char> colKept(static_cast<std::size_t>(cols), 0);
        for (int i : kf) fxKept[static_cast<std::size_t>(i)] = 1;
        for (int i : kc) colKept[static_cast<std::size_t>(i)] = 1;
        fx9::BakedShow9 candidate = base;
        for (int frame = 0; frame < frames; ++frame)
            for (int fx = 0; fx < fixtures; ++fx)
                for (int col = 0; col < cols; ++col)
                    if (!fxKept[static_cast<std::size_t>(fx)] ||
                        !colKept[static_cast<std::size_t>(col)])
                        candidate.frames[(static_cast<std::size_t>(frame) *
                                              fixtures + fx) * cols + col] =
                            kNaN;
        if (updateHash) candidate.hash = fx9::hashFrames(candidate.frames);
        return candidate;
    };
    auto stillFalse = [&](const std::vector<int>& kf,
                          const std::vector<int>& kc) {
        if (evaluations >= maxEvaluations) return false;
        return verdictOf(buildCandidate(kf, kc)).isFalse();
    };

    for (int round = 0; round < 3; ++round) {
        std::size_t beforeFx = keptFixtures.size();
        std::size_t beforeCols = keptCols.size();
        ddmin(keptFixtures, [&](const std::vector<int>& candidate) {
            return stillFalse(candidate, keptCols);
        });
        ddmin(keptCols, [&](const std::vector<int>& candidate) {
            return stillFalse(keptFixtures, candidate);
        });
        if (keptFixtures.size() == beforeFx &&
            keptCols.size() == beforeCols)
            break;
        if (evaluations >= maxEvaluations) break;
    }

    r.fixturesKept = keptFixtures;
    for (int col : keptCols)
        r.attrsKept.push_back(baked.attributes[static_cast<std::size_t>(col)]);
    r.minimized = buildCandidate(keptFixtures, keptCols, true);
    r.evaluations = evaluations;
    r.budgetExhausted = evaluations >= maxEvaluations;
    // Final verification counts as an evaluation too.
    r.stillViolates = verdictOf(r.minimized).isFalse();
    r.evaluations = evaluations;
    return r;
}

// ------------------------------------------- breaking point & perturbation
namespace {
fx9::BakedShow9 scaledDimmer(const fx9::BakedShow9& baked, double scale) {
    fx9::BakedShow9 out = baked;
    int col = baked.attrColumn(attr::Dimmer);
    if (col < 0) return out;
    int cols = static_cast<int>(baked.attributes.size());
    for (std::size_t i = static_cast<std::size_t>(col); i < out.frames.size();
         i += static_cast<std::size_t>(cols))
        if (finite(out.frames[i])) out.frames[i] *= scale;
    return out;  // internal candidate; hash intentionally stale
}
} // namespace

BreakingScale19 breakingDimmerScale(const fx9::BakedShow9& baked,
                                    const Layout13& layout,
                                    const Formula19& f, double lo, double hi) {
    BreakingScale19 r;
    r.scaleLo = lo;
    r.scaleHi = hi;
    if (!bakeShapeOk(baked) || baked.attrColumn(attr::Dimmer) < 0 ||
        !finite(lo) || !finite(hi) || lo < 0 || hi <= lo ||
        hasError(validateFormula(f, baked.fixtureCount)))
        return r;
    auto verdictAt = [&](double scale) {
        ++r.evaluations;
        CheckResult19 c =
            checkFormula(scaledDimmer(baked, scale), layout, f, 0);
        return c.ok ? c.verdict : Verdict19{Truth19::Unknown, kNaN};
    };
    if (!verdictAt(lo).isTrue()) return r;
    if (!verdictAt(hi).isFalse()) return r;
    double a = lo, b = hi;
    for (int i = 0; i < 48 && b - a > 1e-4; ++i) {
        double mid = 0.5 * (a + b);
        if (verdictAt(mid).isFalse())
            b = mid;
        else
            a = mid;
    }
    r.found = true;
    r.scaleLo = a;
    r.scaleHi = b;
    return r;
}

PerturbationReport19 perturbationRobustness(const fx9::BakedShow9& baked,
                                            const Layout13& layout,
                                            const Formula19& f, double sigma,
                                            int trials, std::uint64_t seed) {
    PerturbationReport19 r;
    if (!bakeShapeOk(baked) || baked.attrColumn(attr::Dimmer) < 0 ||
        !finite(sigma) || sigma < 0 || trials <= 0 || trials > 512 ||
        hasError(validateFormula(f, baked.fixtureCount)))
        return r;
    r.ok = true;
    r.trials = trials;
    int col = baked.attrColumn(attr::Dimmer);
    int cols = static_cast<int>(baked.attributes.size());
    Rng19 rng(seed);
    int pass = 0, fail = 0, unknown = 0, decided = 0;
    double marginSum = 0;
    fx9::BakedShow9 noisy = baked;
    std::vector<double> originalDimmer;
    originalDimmer.reserve(noisy.frames.size() / static_cast<std::size_t>(cols));
    for (std::size_t i = static_cast<std::size_t>(col);
         i < baked.frames.size(); i += static_cast<std::size_t>(cols))
        originalDimmer.push_back(baked.frames[i]);
    for (int trial = 0; trial < trials; ++trial) {
        std::size_t k = 0;
        for (std::size_t i = static_cast<std::size_t>(col);
             i < noisy.frames.size(); i += static_cast<std::size_t>(cols), ++k) {
            if (finite(originalDimmer[k]))
                noisy.frames[i] =
                    clamp01(originalDimmer[k] + sigma * rng.gaussian());
        }
        CheckResult19 c = checkFormula(noisy, layout, f, 0);
        if (!c.ok || c.verdict.truth == Truth19::Unknown) {
            ++unknown;
        } else if (c.verdict.isTrue()) {
            ++pass;
            ++decided;
            if (finite(c.verdict.margin)) marginSum += c.verdict.margin;
        } else {
            ++fail;
            ++decided;
            if (finite(c.verdict.margin)) marginSum += c.verdict.margin;
        }
    }
    r.passFraction = static_cast<double>(pass) / trials;
    r.failFraction = static_cast<double>(fail) / trials;
    r.unknownFraction = static_cast<double>(unknown) / trials;
    r.meanMargin = decided > 0 ? marginSum / decided : 0.0;
    return r;
}

// ------------------------------------------------------- streaming monitor
Monitor19::Monitor19(Formula19 formula, int fixtureCount,
                     std::vector<AttributeId> attributes, double fps,
                     Layout13 layout, int maxFrames)
    : formula_(std::move(formula)),
      fixtureCount_(fixtureCount),
      attributes_(std::move(attributes)),
      fps_(fps),
      layout_(std::move(layout)),
      maxFrames_(std::max(maxFrames, 1)) {
    verdict_ = {Truth19::Unknown, kNaN};
    stats_ = formulaStats(formula_);
    valid_ = fixtureCount_ > 0 && fixtureCount_ <= kMaxFixtures19 &&
             !attributes_.empty() && finite(fps_) && fps_ > 0 &&
             !hasError(validateFormula(formula_, fixtureCount_));
}

Verdict19 Monitor19::pushFrame(std::span<const double> cells) {
    if (!valid_) return {Truth19::Unknown, kNaN};
    std::size_t expect = static_cast<std::size_t>(fixtureCount_) *
                         attributes_.size();
    if (cells.size() != expect) return verdict_;
    if (violationFrame_ >= 0) {
        ++framesSeen_;
        return verdict_;
    }
    if (framesSeen_ >= maxFrames_) {
        overflowed_ = true;
        return {Truth19::Unknown, kNaN};
    }
    cells_.insert(cells_.end(), cells.begin(), cells.end());
    ++framesSeen_;
    fx9::BakedShow9 prefix =
        fx9::makeBake(fixtureCount_, attributes_, fps_, cells_);
    CheckResult19 check = checkFormula(prefix, layout_, formula_, 0);
    verdict_ = check.ok ? check.verdict : Verdict19{Truth19::Unknown, kNaN};
    bool definitive =
        stats_.classification == Classification19::Safety ||
        (stats_.horizonFrames >= 0 && framesSeen_ > stats_.horizonFrames);
    if (verdict_.isFalse() && definitive)
        violationFrame_ = framesSeen_ - 1;
    return verdict_;
}

void Monitor19::reset() noexcept {
    cells_.clear();
    framesSeen_ = 0;
    violationFrame_ = -1;
    overflowed_ = false;
    verdict_ = {Truth19::Unknown, kNaN};
}

// ------------------------------------------------------------ text / AI
namespace {
std::string propToText(const Prop19& p) {
    std::string storage;
    std::string a = attrTextName(p.attr, storage);
    std::string cmp(cmpName(p.cmp));
    std::string thr = fmtNum(p.threshold);
    std::string tol = p.tolerance != 1e-6 ? " " + fmtNum(p.tolerance) : "";
    switch (p.kind) {
    case PropKind19::True: return "true";
    case PropKind19::False: return "false";
    case PropKind19::Attr:
        return "(attr " + a + " " + std::string(aggregateName(p.aggregate)) +
               " " + cmp + " " + thr + tol + ")";
    case PropKind19::FixtureAttr:
        return "(fixture " + std::to_string(p.fixture) + " " + a + " " + cmp +
               " " + thr + tol + ")";
    case PropKind19::FluxMean: return "(flux-mean " + cmp + " " + thr + tol + ")";
    case PropKind19::FluxTotal:
        return "(flux-total " + cmp + " " + thr + tol + ")";
    case PropKind19::LitFraction:
        return "(lit " + fmtNum(p.threshold2) + " " + cmp + " " + thr + tol + ")";
    case PropKind19::DrivenFraction:
        return "(driven " + a + " " + cmp + " " + thr + tol + ")";
    case PropKind19::FrameStep:
        return "(step " + a + " " + cmp + " " + thr + tol + ")";
    case PropKind19::CentroidAxis:
        return std::string("(centroid ") + "xyz"[std::clamp(p.axis, 0, 2)] +
               " " + cmp + " " + thr + tol + ")";
    }
    return "true";
}

struct Parser19 {
    std::vector<std::string> toks;
    std::size_t pos = 0;
    bool error = false;
    std::string message;

    bool fail(const char* m) {
        if (!error) { error = true; message = m; }
        return false;
    }
    std::string peek() const {
        return pos < toks.size() ? toks[pos] : std::string();
    }
    std::string take() { return pos < toks.size() ? toks[pos++] : std::string(); }
    bool expect(const char* tok) {
        if (peek() != tok) return fail("unexpected token in formula text");
        ++pos;
        return true;
    }
    bool parseInt(int& out) {
        std::string tok = take();
        if (tok.empty()) return fail("expected integer");
        long v = 0;
        auto res = std::from_chars(tok.data(), tok.data() + tok.size(), v);
        if (res.ec != std::errc() || res.ptr != tok.data() + tok.size() ||
            v < -100000000L || v > 100000000L)
            return fail("bad integer in formula text");
        out = static_cast<int>(v);
        return true;
    }
    bool parseDouble(double& out) {
        std::string tok = take();
        if (tok.empty()) return fail("expected number");
        char* end = nullptr;
        out = std::strtod(tok.c_str(), &end);
        if (end != tok.c_str() + tok.size() || !finite(out))
            return fail("bad number in formula text");
        return true;
    }
    bool parseCmpTol(Prop19& p) {
        if (!cmpFromName(take(), p.cmp)) return fail("bad comparison");
        if (!parseDouble(p.threshold)) return false;
        if (peek() != ")") {  // optional tolerance
            if (!parseDouble(p.tolerance)) return false;
        }
        return expect(")");
    }
    bool parsePropHead(const std::string& head, Prop19& p) {
        if (head == "attr") {
            p.kind = PropKind19::Attr;
            if (!attrFromTextName(take(), p.attr)) return fail("bad attribute");
            if (!aggregateFromName(take(), p.aggregate))
                return fail("bad aggregate");
            return parseCmpTol(p);
        }
        if (head == "fixture") {
            p.kind = PropKind19::FixtureAttr;
            if (!parseInt(p.fixture)) return false;
            if (!attrFromTextName(take(), p.attr)) return fail("bad attribute");
            return parseCmpTol(p);
        }
        if (head == "flux-mean" || head == "flux-total") {
            p.kind = head == "flux-mean" ? PropKind19::FluxMean
                                         : PropKind19::FluxTotal;
            return parseCmpTol(p);
        }
        if (head == "lit") {
            p.kind = PropKind19::LitFraction;
            if (!parseDouble(p.threshold2)) return false;
            return parseCmpTol(p);
        }
        if (head == "driven" || head == "step") {
            p.kind = head == "driven" ? PropKind19::DrivenFraction
                                      : PropKind19::FrameStep;
            if (!attrFromTextName(take(), p.attr)) return fail("bad attribute");
            return parseCmpTol(p);
        }
        if (head == "centroid") {
            p.kind = PropKind19::CentroidAxis;
            std::string axis = take();
            if (axis == "x") p.axis = 0;
            else if (axis == "y") p.axis = 1;
            else if (axis == "z") p.axis = 2;
            else return fail("bad centroid axis");
            return parseCmpTol(p);
        }
        return fail("unknown proposition in formula text");
    }
    bool parseFormula(Formula19& out, int depth) {
        if (depth > kMaxFormulaDepth19) return fail("formula text too deep");
        std::string tok = peek();
        if (tok == "true" || tok == "false") {
            take();
            out = tok == "true" ? trueF() : falseF();
            return true;
        }
        if (!expect("(")) return false;
        std::string head = take();
        PropKind19 pk;
        if (propKindFromName(head, pk) && pk != PropKind19::True &&
            pk != PropKind19::False) {
            Prop19 p;
            if (!parsePropHead(head, p)) return false;
            out = propF(p);
            return true;
        }
        Formula19 f;
        if (head == "not" || head == "next") {
            f.kind = head == "not" ? FormulaKind19::Not : FormulaKind19::Next;
            Formula19 child;
            if (!parseFormula(child, depth + 1)) return false;
            f.children = {std::move(child)};
        } else if (head == "and" || head == "or") {
            f.kind = head == "and" ? FormulaKind19::And : FormulaKind19::Or;
            while (peek() != ")") {
                if (peek().empty()) return fail("unterminated and/or");
                Formula19 child;
                if (!parseFormula(child, depth + 1)) return false;
                f.children.push_back(std::move(child));
            }
            if (f.children.empty()) return fail("empty and/or");
        } else if (head == "implies") {
            f.kind = FormulaKind19::Implies;
            Formula19 a, b;
            if (!parseFormula(a, depth + 1) || !parseFormula(b, depth + 1))
                return false;
            f.children = {std::move(a), std::move(b)};
        } else if (head == "always" || head == "eventually") {
            f.kind = head == "always" ? FormulaKind19::Always
                                      : FormulaKind19::Eventually;
            Formula19 child;
            if (!parseInt(f.lo) || !parseInt(f.hi) ||
                !parseFormula(child, depth + 1))
                return false;
            f.children = {std::move(child)};
        } else if (head == "until") {
            f.kind = FormulaKind19::Until;
            Formula19 a, b;
            if (!parseInt(f.lo) || !parseInt(f.hi) ||
                !parseFormula(a, depth + 1) || !parseFormula(b, depth + 1))
                return false;
            f.children = {std::move(a), std::move(b)};
        } else if (head == "response") {
            f.kind = FormulaKind19::Response;
            Formula19 a, b;
            if (!parseInt(f.hi) || !parseFormula(a, depth + 1) ||
                !parseFormula(b, depth + 1))
                return false;
            f.children = {std::move(a), std::move(b)};
        } else if (head == "watchdog") {
            f.kind = FormulaKind19::Watchdog;
            Formula19 child;
            if (!parseInt(f.param) || !parseFormula(child, depth + 1))
                return false;
            f.children = {std::move(child)};
        } else if (head == "sustained") {
            f.kind = FormulaKind19::Sustained;
            Formula19 child;
            if (!parseInt(f.lo) || !parseInt(f.hi) || !parseInt(f.param) ||
                !parseFormula(child, depth + 1))
                return false;
            f.children = {std::move(child)};
        } else {
            return fail("unknown formula head in text");
        }
        if (!expect(")")) return false;
        out = std::move(f);
        return true;
    }
};

std::vector<std::string> tokenize19(std::string_view text) {
    std::vector<std::string> toks;
    std::size_t i = 0;
    while (i < text.size()) {
        char ch = text[i];
        if (ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r') {
            ++i;
        } else if (ch == '(' || ch == ')') {
            toks.emplace_back(1, ch);
            ++i;
        } else {
            std::size_t start = i;
            while (i < text.size() && text[i] != ' ' && text[i] != '\t' &&
                   text[i] != '\n' && text[i] != '\r' && text[i] != '(' &&
                   text[i] != ')')
                ++i;
            toks.emplace_back(text.substr(start, i - start));
        }
    }
    return toks;
}

std::string oneLine(std::string s) {
    for (char& ch : s)
        if (ch == '\n' || ch == '\r') ch = ' ';
    return s;
}
std::string trimLine(std::string_view s) {
    std::size_t b = 0, e = s.size();
    while (b < e && (s[b] == ' ' || s[b] == '\t' || s[b] == '\r')) ++b;
    while (e > b && (s[e - 1] == ' ' || s[e - 1] == '\t' || s[e - 1] == '\r'))
        --e;
    return std::string(s.substr(b, e - b));
}
} // namespace

std::string formulaToText(const Formula19& f) {
    switch (f.kind) {
    case FormulaKind19::Prop: return propToText(f.prop);
    case FormulaKind19::Not:
        return "(not " + formulaToText(f.children[0]) + ")";
    case FormulaKind19::Next:
        return "(next " + formulaToText(f.children[0]) + ")";
    case FormulaKind19::And:
    case FormulaKind19::Or: {
        std::string out = f.kind == FormulaKind19::And ? "(and" : "(or";
        for (const auto& c : f.children) out += " " + formulaToText(c);
        return out + ")";
    }
    case FormulaKind19::Implies:
        return "(implies " + formulaToText(f.children[0]) + " " +
               formulaToText(f.children[1]) + ")";
    case FormulaKind19::Always:
    case FormulaKind19::Eventually:
        return "(" + std::string(formulaKindName(f.kind)) + " " +
               std::to_string(f.lo) + " " + std::to_string(f.hi) + " " +
               formulaToText(f.children[0]) + ")";
    case FormulaKind19::Until:
        return "(until " + std::to_string(f.lo) + " " + std::to_string(f.hi) +
               " " + formulaToText(f.children[0]) + " " +
               formulaToText(f.children[1]) + ")";
    case FormulaKind19::Response:
        return "(response " + std::to_string(f.hi) + " " +
               formulaToText(f.children[0]) + " " +
               formulaToText(f.children[1]) + ")";
    case FormulaKind19::Watchdog:
        return "(watchdog " + std::to_string(f.param) + " " +
               formulaToText(f.children[0]) + ")";
    case FormulaKind19::Sustained:
        return "(sustained " + std::to_string(f.lo) + " " +
               std::to_string(f.hi) + " " + std::to_string(f.param) + " " +
               formulaToText(f.children[0]) + ")";
    }
    return "true";
}

bool formulaFromText(std::string_view text, Formula19& out,
                     std::vector<Issue>* issues) {
    Parser19 parser;
    parser.toks = tokenize19(text);
    Formula19 parsed;
    bool ok = parser.parseFormula(parsed, 1) && !parser.error &&
              parser.pos == parser.toks.size();
    if (ok && hasError(validateFormula(parsed))) {
        ok = false;
        parser.message = "parsed formula fails validation";
    }
    if (!ok) {
        if (issues)
            issues->push_back({true, parser.message.empty()
                                         ? "formula text parse error"
                                         : parser.message});
        return false;
    }
    out = std::move(parsed);
    return true;
}

std::string propertySetToText(const PropertySet19& set) {
    std::string out = "lumen-fx19 1\n";
    out += "set " + oneLine(set.name) + "\n";
    for (const auto& p : set.properties) {
        out += "property " + std::string(severityName(p.severity)) + " " +
               oneLine(p.name) + "\n";
        if (!p.description.empty())
            out += "description " + oneLine(p.description) + "\n";
        out += "formula " + formulaToText(p.formula) + "\n";
    }
    out += "end\n";
    return out;
}

bool propertySetFromText(std::string_view text, PropertySet19& out,
                         std::vector<Issue>* issues) {
    auto fail = [&](const char* m) {
        if (issues) issues->push_back({true, m});
        return false;
    };
    std::vector<std::string> lines;
    std::size_t start = 0;
    while (start <= text.size()) {
        std::size_t nl = text.find('\n', start);
        if (nl == std::string_view::npos) {
            lines.push_back(trimLine(text.substr(start)));
            break;
        }
        lines.push_back(trimLine(text.substr(start, nl - start)));
        start = nl + 1;
    }
    std::size_t i = 0;
    auto nextNonEmpty = [&]() -> std::string {
        while (i < lines.size() && lines[i].empty()) ++i;
        return i < lines.size() ? lines[i++] : std::string();
    };
    if (nextNonEmpty() != "lumen-fx19 1")
        return fail("missing lumen-fx19 header");
    std::string setLine = nextNonEmpty();
    if (setLine.rfind("set ", 0) != 0) return fail("missing set line");
    PropertySet19 parsed;
    parsed.name = setLine.substr(4);
    while (true) {
        std::string line = nextNonEmpty();
        if (line == "end") break;
        if (line.empty()) return fail("missing end line");
        if (line.rfind("property ", 0) != 0)
            return fail("expected property line");
        std::string rest = line.substr(9);
        std::size_t sp = rest.find(' ');
        if (sp == std::string::npos) return fail("property needs a name");
        NamedProperty19 p;
        if (!severityFromName(rest.substr(0, sp), p.severity))
            return fail("bad property severity");
        p.name = rest.substr(sp + 1);
        std::string next = nextNonEmpty();
        if (next.rfind("description ", 0) == 0) {
            p.description = next.substr(12);
            next = nextNonEmpty();
        }
        if (next.rfind("formula ", 0) != 0)
            return fail("expected formula line");
        if (!formulaFromText(next.substr(8), p.formula, issues))
            return false;
        parsed.properties.push_back(std::move(p));
    }
    out = std::move(parsed);
    return true;
}

PropertySuggestion19 suggestProperties(std::string_view intent,
                                       int fixtureCount,
                                       const fx2::TeachLog* teach) {
    std::string text = lowerOf(intent);
    auto has = [&](std::string_view word) {
        return text.find(word) != std::string::npos;
    };
    PropertySuggestion19 s;
    double base = 0.55;
    if (has("broadcast") || has("tv") || has("televis") || has("diretta") ||
        has("camera")) {
        s.presetName = "Broadcast Safe";
        s.rationale = "broadcast/camera intent: flux ceiling, strobe limit "
                      "and driven-coverage properties";
        base = 0.8;
    } else if (has("teatro") || has("theatre") || has("theater") ||
               has("museo") || has("museum") || has("delicato") ||
               has("gentle")) {
        s.presetName = "Theatre Calm";
        s.rationale = "theatre intent: gentle slew limits and near-no strobe";
        base = 0.8;
    } else if (has("club") || has("discoteca") || has("dj") ||
               has("festival") || has("energia") || has("energy")) {
        s.presetName = "Club Energy";
        s.rationale = "club intent: peak/sustained-energy liveness with a "
                      "darkness watchdog";
        base = 0.8;
    } else if (has("sicurezza") || has("safety") || has("strobo") ||
               has("strobe") || has("foto") || has("photo") ||
               has("epilessia") || has("epilepsy")) {
        s.presetName = "Photosafety Guard";
        s.rationale = "safety intent: strobe and flash-step limits "
                      "(model guidance, not a certification)";
        base = 0.8;
    } else if (has("rig") || has("health") || has("salute") ||
               has("diagnostica") || has("maintenance") ||
               has("manutenzione")) {
        s.presetName = "Rig Health";
        s.rationale = "rig-health intent: driven coverage, slew sanity and "
                      "light-returns watchdog";
        base = 0.8;
    } else if (fixtureCount >= 256) {
        s.presetName = "Rig Health";
        s.rationale = "large rig: default to coverage/slew health properties";
    } else {
        s.presetName = "Broadcast Safe";
        s.rationale = "no specific intent: default broadcast-safe property set";
    }
    (void)propertyPresetByName(s.presetName, s.set);
    if (fixtureCount > 0 && fixtureCount < 16)
        s.rationale += "; small rig, per-fixture properties are affordable";
    double bias = teach ? teach->bias() : 0.0;
    s.confidence = std::clamp(base + bias, 0.05, 0.95);
    return s;
}

std::string explainCheck(const CheckResult19& r, const Diagnosis19& d) {
    if (!r.ok) return "Property check did not run (invalid bake or formula).";
    std::string out = "Property ";
    out += r.verdict.isTrue() ? "holds"
           : r.verdict.isFalse() ? "is VIOLATED" : "is undecided (unknown)";
    out += " from frame " + std::to_string(r.startFrame) + ", margin " +
           fmtFixed(r.verdict.margin) + ".";
    if (!d.explanation.empty()) out += " Deciding factor: " + d.explanation + ".";
    if (d.vacuous)
        out += " Warning: the verdict is vacuous (antecedent never fired).";
    return out;
}
std::string explainAudit(const AuditReport19& r) {
    if (!r.ok) return "Property audit did not run (invalid bake).";
    std::string out = "Property audit: " + std::to_string(r.passed) +
                      " passed, " + std::to_string(r.failed) + " failed (" +
                      std::to_string(r.criticalFailed) + " critical), " +
                      std::to_string(r.unknown) + " unknown; worst margin " +
                      fmtFixed(r.worstMargin) + ".";
    for (const auto& res : r.results)
        if (res.verdict.isFalse())
            out += " Failed: " + res.name + " at frame " +
                   std::to_string(res.criticalFrame) + " (margin " +
                   fmtFixed(res.verdict.margin) + ").";
    return out;
}
std::string explainMining(const MiningReport19& r) {
    if (!r.ok) return "Invariant mining did not run (invalid bake).";
    return "Mined " + std::to_string(r.bounds.size()) +
           " attribute bounds and " + std::to_string(r.properties.size()) +
           " always-properties; mean flux in [" + fmtFixed(r.fluxMin) + ", " +
           fmtFixed(r.fluxMax) + "], lit fraction in [" +
           fmtFixed(r.litMin) + ", " + fmtFixed(r.litMax) +
           "], longest dark run " + std::to_string(r.longestDarkRun) +
           " frames.";
}
std::string explainCounterexample(const Counterexample19& c) {
    if (!c.ok)
        return "No counterexample: the bake does not violate the property.";
    return "Counterexample minimised from " +
           std::to_string(c.originalFrames) + " to " +
           std::to_string(c.minimizedFrames) + " frames, keeping " +
           std::to_string(c.fixturesKept.size()) + " fixtures and " +
           std::to_string(c.attrsKept.size()) + " attribute columns (" +
           std::to_string(c.evaluations) + " evaluations" +
           (c.budgetExhausted ? ", budget exhausted" : "") +
           "); still violates: " + (c.stillViolates ? "yes" : "no") + ".";
}
std::string explainVacuity(const VacuityReport19& r) {
    if (!r.ok) return "Vacuity check did not run (invalid input).";
    if (r.implications == 0)
        return "No implications or response properties to check for vacuity.";
    return "Vacuity: " + std::to_string(r.vacuousNodes) + " of " +
           std::to_string(r.implications) +
           " implication/response nodes are vacuous; minimum antecedent "
           "coverage " + fmtFixed(r.minCoverage * 100.0, 1) + "%.";
}

} // namespace lumen::fx19

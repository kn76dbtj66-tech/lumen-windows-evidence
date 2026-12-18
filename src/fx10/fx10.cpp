// LUMEN fx10 implementation — see include/lumen/fx10/fx10.hpp.
#include "lumen/fx10/fx10.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <cstdlib>
#include <cctype>
#include <set>
#include <sstream>

namespace lumen::fx10 {
namespace {
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
bool finite(double v) noexcept { return std::isfinite(v); }
double clamp01(double v) noexcept {
    return finite(v) ? std::clamp(v, 0.0, 1.0) : v;
}
std::string lower(std::string_view s) {
    std::string o(s);
    for (char& c : o) c = static_cast<char>(std::tolower((unsigned char)c));
    return o;
}
bool containsCi(std::string_view hay, std::string_view needle) {
    return !needle.empty() &&
           lower(hay).find(lower(needle)) != std::string::npos;
}
std::string fmt(double v) {
    std::ostringstream o;
    o << std::setprecision(17) << v;
    return o.str();
}
std::string quote(const std::string& s) {
    std::string o = "\"";
    for (char c : s) {
        if (c == '"' || c == '\\') o += '\\';
        o += c;
    }
    return o + '"';
}
// Split a line into whitespace tokens, honouring "quoted strings".
std::vector<std::string> tokens(std::string_view line, bool& ok) {
    std::vector<std::string> out;
    ok = true;
    std::size_t i = 0;
    while (i < line.size()) {
        while (i < line.size() && std::isspace((unsigned char)line[i])) ++i;
        if (i >= line.size()) break;
        if (line[i] == '#') break;
        std::string tok;
        if (line[i] == '"') {
            ++i;
            bool closed = false;
            while (i < line.size()) {
                if (line[i] == '\\' && i + 1 < line.size()) {
                    tok += line[i + 1];
                    i += 2;
                } else if (line[i] == '"') {
                    closed = true;
                    ++i;
                    break;
                } else tok += line[i++];
            }
            if (!closed) { ok = false; return out; }
        } else {
            while (i < line.size() && !std::isspace((unsigned char)line[i]))
                tok += line[i++];
        }
        out.push_back(std::move(tok));
    }
    return out;
}
bool parseNum(const std::string& s, double& out) {
    if (s.empty()) return false;
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return end != s.c_str() && *end == '\0' && finite(out);
}
bool parseInt(const std::string& s, long long& out) {
    double d;
    if (!parseNum(s, d) || std::floor(d) != d ||
        d < -4e18 || d > 4e18) return false;
    out = static_cast<long long>(d);
    return true;
}
struct Kv {
    std::map<std::string, std::string> m;
    bool ok = true;
    explicit Kv(const std::vector<std::string>& toks, std::size_t from = 1) {
        for (std::size_t i = from; i < toks.size(); ++i) {
            auto eq = toks[i].find('=');
            if (eq == std::string::npos) { ok = false; return; }
            m[toks[i].substr(0, eq)] = toks[i].substr(eq + 1);
        }
    }
    double num(const char* k, double dflt) const {
        auto it = m.find(k);
        double v;
        return it != m.end() && parseNum(it->second, v) ? v : dflt;
    }
    long long integer(const char* k, long long dflt) const {
        auto it = m.find(k);
        long long v;
        return it != m.end() && parseInt(it->second, v) ? v : dflt;
    }
    bool boolean(const char* k, bool dflt) const {
        auto it = m.find(k);
        if (it == m.end()) return dflt;
        return it->second == "1" || it->second == "true";
    }
};
std::vector<std::string> linesOf(std::string_view text) {
    std::vector<std::string> out;
    std::size_t pos = 0;
    while (pos <= text.size()) {
        auto nl = text.find('\n', pos);
        out.emplace_back(text.substr(
            pos, nl == std::string_view::npos ? std::string_view::npos
                                              : nl - pos));
        if (nl == std::string_view::npos) break;
        pos = nl + 1;
    }
    return out;
}
std::uint64_t splitmix64(std::uint64_t& state) noexcept {
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
} // namespace

// ------------------------------------------------------------- layouts
double distance10(const FixturePos10& a, const FixturePos10& b) noexcept {
    const double dx = a.x - b.x, dy = a.y - b.y, dz = a.z - b.z;
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}
std::vector<Issue> Layout10::validate() const {
    std::vector<Issue> out;
    if (fixtures.empty()) out.push_back({true, "layout has no fixtures"});
    if (fixtures.size() > kMaxLayoutFixtures)
        out.push_back({true, "layout exceeds fixture cap"});
    for (std::size_t i = 0; i < fixtures.size(); ++i) {
        const auto& f = fixtures[i];
        if (!finite(f.x) || !finite(f.y) || !finite(f.z))
            out.push_back({true, "fixture " + std::to_string(i) +
                                     " has a non-finite position"});
        if (std::abs(f.x) > 500 || std::abs(f.y) > 500 || std::abs(f.z) > 500)
            out.push_back({false, "fixture " + std::to_string(i) +
                                      " is implausibly far from origin"});
    }
    // Duplicate positions are legal (stacked fixtures) but worth a warning.
    for (std::size_t i = 0; i < fixtures.size(); ++i)
        for (std::size_t j = i + 1; j < fixtures.size(); ++j)
            if (distance10(fixtures[i], fixtures[j]) < 1e-9) {
                out.push_back({false, "fixtures " + std::to_string(i) +
                                          " and " + std::to_string(j) +
                                          " share a position"});
                return out;
            }
    return out;
}
std::vector<double> Layout10::bounds() const {
    if (fixtures.empty()) return {0, 0, 0, 0, 0, 0};
    std::vector<double> b{fixtures[0].x, fixtures[0].x, fixtures[0].y,
                          fixtures[0].y, fixtures[0].z, fixtures[0].z};
    for (const auto& f : fixtures) {
        b[0] = std::min(b[0], f.x); b[1] = std::max(b[1], f.x);
        b[2] = std::min(b[2], f.y); b[3] = std::max(b[3], f.y);
        b[4] = std::min(b[4], f.z); b[5] = std::max(b[5], f.z);
    }
    return b;
}
FixturePos10 Layout10::centroid() const noexcept {
    FixturePos10 c;
    if (fixtures.empty()) return c;
    for (const auto& f : fixtures) { c.x += f.x; c.y += f.y; c.z += f.z; }
    const double n = static_cast<double>(fixtures.size());
    c.x /= n; c.y /= n; c.z /= n;
    return c;
}
Layout10 makeLineLayout(int count, double spacingM, int group) {
    Layout10 l;
    l.name = "Line " + std::to_string(std::max(0, count));
    for (int i = 0; i < count; ++i) {
        FixturePos10 f;
        f.x = (i - (count - 1) / 2.0) * spacingM;
        f.group = group;
        f.label = "L" + std::to_string(i + 1);
        l.fixtures.push_back(f);
    }
    return l;
}
Layout10 makeGridLayout(int cols, int rows, double spacingXM,
                        double spacingYM) {
    Layout10 l;
    l.name = "Grid " + std::to_string(std::max(0, cols)) + "x" +
             std::to_string(std::max(0, rows));
    for (int r = 0; r < rows; ++r)
        for (int c = 0; c < cols; ++c) {
            FixturePos10 f;
            f.x = (c - (cols - 1) / 2.0) * spacingXM;
            f.y = (r - (rows - 1) / 2.0) * spacingYM;
            f.group = r;
            f.label = "G" + std::to_string(r + 1) + "." +
                      std::to_string(c + 1);
            l.fixtures.push_back(f);
        }
    return l;
}
Layout10 makeArcLayout(int count, double radiusM, double spanDeg, int group) {
    Layout10 l;
    l.name = "Arc " + std::to_string(std::max(0, count));
    const double span = spanDeg * 3.141592653589793 / 180.0;
    for (int i = 0; i < count; ++i) {
        const double t = count > 1 ? i / double(count - 1) - 0.5 : 0.0;
        const double a = t * span;
        FixturePos10 f;
        f.x = std::sin(a) * radiusM;
        f.y = (std::cos(a) - 1.0) * radiusM;  // centre fixture at y=0
        f.group = group;
        f.label = "A" + std::to_string(i + 1);
        l.fixtures.push_back(f);
    }
    return l;
}
std::vector<Layout10> factoryLayouts() {
    std::vector<Layout10> out;
    out.push_back(makeLineLayout(8, 1.0, 0));
    out.back().name = "Front Truss 8";
    out.push_back(makeLineLayout(16, 0.75, 0));
    out.back().name = "Front Truss 16";
    out.push_back(makeGridLayout(6, 4, 1.0, 1.0));
    out.back().name = "Back Wall 6x4";
    out.push_back(makeArcLayout(12, 7.0, 140.0, 1));
    out.back().name = "Arc 12";
    Layout10 sides;
    sides.name = "Side Towers 2x4";
    for (int side = 0; side < 2; ++side)
        for (int i = 0; i < 4; ++i) {
            FixturePos10 f;
            f.x = side == 0 ? -6.0 : 6.0;
            f.z = 1.0 + i * 1.2;
            f.group = side;
            f.label = (side == 0 ? "SL" : "SR") + std::to_string(i + 1);
            sides.fixtures.push_back(f);
        }
    out.push_back(sides);
    return out;
}

// ------------------------------------------------------------- mapping
std::string_view mapStrategyName(MapStrategy10 s) noexcept {
    switch (s) {
        case MapStrategy10::Nearest: return "nearest";
        case MapStrategy10::Proportional: return "proportional";
        case MapStrategy10::MirrorNearest: return "mirror-nearest";
        case MapStrategy10::SameGroupNearest: return "same-group-nearest";
        case MapStrategy10::Manual: return "manual";
    }
    return "nearest";
}
bool mapStrategyFromName(std::string_view name, MapStrategy10& out) noexcept {
    for (auto s : {MapStrategy10::Nearest, MapStrategy10::Proportional,
                   MapStrategy10::MirrorNearest,
                   MapStrategy10::SameGroupNearest, MapStrategy10::Manual})
        if (mapStrategyName(s) == name) { out = s; return true; }
    return false;
}
FixtureMap10 buildFixtureMap(const Layout10& src, const Layout10& dst,
                             MapStrategy10 strategy,
                             const MapOptions10& opts) {
    FixtureMap10 map;
    map.srcCount = static_cast<int>(src.size());
    map.dstCount = static_cast<int>(dst.size());
    map.srcForDst.assign(dst.size(), -1);
    map.distanceM.assign(dst.size(), -1.0);
    if (src.fixtures.empty() || dst.fixtures.empty()) return map;
    auto setDst = [&](std::size_t d, int s, double dist) {
        map.srcForDst[d] = s;
        map.distanceM[d] = dist;
    };
    if (strategy == MapStrategy10::Manual) {
        for (std::size_t d = 0; d < dst.size() && d < opts.manual.size(); ++d) {
            const int s = opts.manual[d];
            if (s >= 0 && s < map.srcCount)
                setDst(d, s, distance10(src.fixtures[s], dst.fixtures[d]));
        }
        return map;
    }
    if (strategy == MapStrategy10::Proportional) {
        for (std::size_t d = 0; d < dst.size(); ++d) {
            const double t = dst.size() > 1
                                 ? double(d) / double(dst.size() - 1) : 0.0;
            const int s = static_cast<int>(std::lround(
                t * double(src.size() - 1)));
            const double dist = distance10(src.fixtures[s], dst.fixtures[d]);
            if (opts.maxDistanceM < 0 || dist <= opts.maxDistanceM)
                setDst(d, s, dist);
        }
        return map;
    }
    // Distance-based strategies. Mirror samples src at (-x, y, z).
    auto dist = [&](std::size_t s, std::size_t d) {
        FixturePos10 p = src.fixtures[s];
        if (strategy == MapStrategy10::MirrorNearest) p.x = -p.x;
        return distance10(p, dst.fixtures[d]);
    };
    auto eligible = [&](std::size_t s, std::size_t d) {
        return strategy != MapStrategy10::SameGroupNearest ||
               src.fixtures[s].group == dst.fixtures[d].group;
    };
    if (!opts.unique) {
        for (std::size_t d = 0; d < dst.size(); ++d) {
            int best = -1;
            double bd = 0;
            for (std::size_t s = 0; s < src.size(); ++s) {
                if (!eligible(s, d)) continue;
                const double dd = dist(s, d);
                if (best < 0 || dd < bd) { best = int(s); bd = dd; }
            }
            if (best >= 0 &&
                (opts.maxDistanceM < 0 || bd <= opts.maxDistanceM))
                setDst(d, best, bd);
        }
        return map;
    }
    // Greedy closest-pair assignment (deterministic tie-break dst, src).
    struct Pair { double d; int dst, src; };
    std::vector<Pair> pairs;
    pairs.reserve(src.size() * dst.size());
    for (std::size_t d = 0; d < dst.size(); ++d)
        for (std::size_t s = 0; s < src.size(); ++s)
            if (eligible(s, d)) pairs.push_back({dist(s, d), int(d), int(s)});
    std::sort(pairs.begin(), pairs.end(), [](const Pair& a, const Pair& b) {
        if (a.d != b.d) return a.d < b.d;
        if (a.dst != b.dst) return a.dst < b.dst;
        return a.src < b.src;
    });
    std::vector<char> srcUsed(src.size(), 0), dstDone(dst.size(), 0);
    for (const auto& p : pairs) {
        if (dstDone[p.dst] || srcUsed[p.src]) continue;
        if (opts.maxDistanceM >= 0 && p.d > opts.maxDistanceM) continue;
        dstDone[p.dst] = 1;
        srcUsed[p.src] = 1;
        setDst(p.dst, p.src, p.d);
    }
    return map;
}
MapReport10 mapReport(const FixtureMap10& map) {
    MapReport10 r;
    std::vector<int> use(std::max(0, map.srcCount), 0);
    double sum = 0;
    for (std::size_t d = 0; d < map.srcForDst.size(); ++d) {
        const int s = map.srcForDst[d];
        if (s < 0 || s >= map.srcCount) {
            r.unmapped.push_back(int(d));
            continue;
        }
        ++r.mapped;
        if (++use[s] > 1) ++r.duplicatedSrc;
        if (d < map.distanceM.size() && map.distanceM[d] >= 0) {
            sum += map.distanceM[d];
            r.maxDistanceM = std::max(r.maxDistanceM, map.distanceM[d]);
        }
    }
    r.unmappedDst = static_cast<int>(r.unmapped.size());
    for (int s = 0; s < map.srcCount; ++s)
        if (use[s] == 0) r.unused.push_back(s);
    r.unusedSrc = static_cast<int>(r.unused.size());
    r.coverage01 = map.dstCount > 0 ? double(r.mapped) / map.dstCount : 0;
    r.meanDistanceM = r.mapped > 0 ? sum / r.mapped : 0;
    return r;
}
std::string MapReport10::summary() const {
    std::ostringstream o;
    o << mapped << " mapped, " << unmappedDst << " unmapped, " << unusedSrc
      << " source unused, coverage " << fmt(coverage01 * 100) << "%, mean "
      << fmt(meanDistanceM) << " m, max " << fmt(maxDistanceM) << " m";
    return o.str();
}
void remapFrame(const FixtureMap10& map, int attrCount,
                std::span<const double> in, std::span<double> out,
                double fill) noexcept {
    if (attrCount <= 0) return;
    for (int d = 0; d < map.dstCount; ++d) {
        const std::size_t base = std::size_t(d) * attrCount;
        if (base + attrCount > out.size()) break;
        const int s = d < int(map.srcForDst.size()) ? map.srcForDst[d] : -1;
        const std::size_t sbase = s >= 0 ? std::size_t(s) * attrCount : 0;
        const bool ok = s >= 0 && sbase + attrCount <= in.size();
        for (int c = 0; c < attrCount; ++c)
            out[base + c] = ok ? in[sbase + c] : fill;
    }
}
fx9::BakedShow9 remapBake(const fx9::BakedShow9& baked,
                          const FixtureMap10& map) {
    const int cols = static_cast<int>(baked.attributes.size());
    std::vector<double> frames(
        std::size_t(std::max(0, baked.frameCount)) *
            std::max(0, map.dstCount) * cols,
        kNaN);
    for (int f = 0; f < baked.frameCount; ++f)
        remapFrame(map, cols, baked.frame(f),
                   std::span<double>(frames).subspan(
                       std::size_t(f) * map.dstCount * cols,
                       std::size_t(map.dstCount) * cols));
    return fx9::makeBake(map.dstCount, baked.attributes, baked.fps,
                         std::move(frames));
}
FixtureMap10 invertMap(const FixtureMap10& map) {
    FixtureMap10 inv;
    inv.srcCount = map.dstCount;
    inv.dstCount = map.srcCount;
    inv.srcForDst.assign(std::max(0, map.srcCount), -1);
    inv.distanceM.assign(std::max(0, map.srcCount), -1.0);
    for (std::size_t d = 0; d < map.srcForDst.size(); ++d) {
        const int s = map.srcForDst[d];
        if (s >= 0 && s < map.srcCount && inv.srcForDst[s] < 0) {
            inv.srcForDst[s] = int(d);
            if (d < map.distanceM.size()) inv.distanceM[s] = map.distanceM[d];
        }
    }
    return inv;
}
bool isDiscreteAttr10(AttributeId a) noexcept {
    return a == attr::Gobo || a == attr::ColorWheel || a == attr::Strobe;
}
InterpolatorResult10 cookInterpolator(const Layout10& src, const Layout10& dst,
                                      std::span<const AttributeId> attributes,
                                      const InterpOptions10& opts) {
    InterpolatorResult10 res;
    if (src.fixtures.empty()) res.issues.push_back({true, "empty source layout"});
    if (dst.fixtures.empty()) res.issues.push_back({true, "empty destination layout"});
    if (attributes.empty()) res.issues.push_back({true, "no attributes"});
    if (opts.neighbours < 1 || opts.neighbours > 16)
        res.issues.push_back({true, "neighbours must be 1..16"});
    if (!finite(opts.power) || opts.power <= 0)
        res.issues.push_back({true, "power must be positive"});
    if (fx2::hasErrors(res.issues)) return res;
    auto& it = res.interpolator;
    it.srcCount_ = static_cast<int>(src.size());
    it.dstCount_ = static_cast<int>(dst.size());
    it.k_ = std::min(opts.neighbours, it.srcCount_);
    it.attrs_.assign(attributes.begin(), attributes.end());
    for (auto a : it.attrs_) it.discrete_.push_back(isDiscreteAttr10(a) ? 1 : 0);
    it.nbr_.assign(std::size_t(it.dstCount_) * it.k_, -1);
    it.weight_.assign(std::size_t(it.dstCount_) * it.k_, 0.0);
    for (int d = 0; d < it.dstCount_; ++d) {
        std::vector<std::pair<double, int>> cand;
        for (int s = 0; s < it.srcCount_; ++s) {
            FixturePos10 p = src.fixtures[s];
            if (opts.mirrorX) p.x = -p.x;
            const double dd = distance10(p, dst.fixtures[d]);
            if (opts.maxDistanceM >= 0 && dd > opts.maxDistanceM) continue;
            cand.push_back({dd, s});
        }
        std::sort(cand.begin(), cand.end());
        double sum = 0;
        const int take = std::min(it.k_, int(cand.size()));
        for (int i = 0; i < take; ++i) {
            it.nbr_[std::size_t(d) * it.k_ + i] = cand[i].second;
            // Exact hit dominates: give it all the weight.
            double w = cand[i].first < 1e-9
                           ? 1e12
                           : 1.0 / std::pow(cand[i].first, opts.power);
            it.weight_[std::size_t(d) * it.k_ + i] = w;
            sum += w;
        }
        if (sum > 0)
            for (int i = 0; i < take; ++i)
                it.weight_[std::size_t(d) * it.k_ + i] /= sum;
    }
    res.ok = true;
    return res;
}
void Interpolator10::apply(std::span<const double> in,
                           std::span<double> out) const noexcept {
    const int cols = static_cast<int>(attrs_.size());
    if (cols == 0) return;
    for (int d = 0; d < dstCount_; ++d) {
        const std::size_t obase = std::size_t(d) * cols;
        if (obase + cols > out.size()) break;
        for (int c = 0; c < cols; ++c) {
            double value = kNaN;
            if (discrete_[c]) {
                for (int i = 0; i < k_; ++i) {
                    const int s = nbr_[std::size_t(d) * k_ + i];
                    if (s < 0) continue;
                    const std::size_t idx = std::size_t(s) * cols + c;
                    if (idx < in.size() && finite(in[idx])) {
                        value = in[idx];
                        break;
                    }
                }
            } else {
                double acc = 0, wsum = 0;
                for (int i = 0; i < k_; ++i) {
                    const int s = nbr_[std::size_t(d) * k_ + i];
                    if (s < 0) continue;
                    const std::size_t idx = std::size_t(s) * cols + c;
                    if (idx >= in.size() || !finite(in[idx])) continue;
                    const double w = weight_[std::size_t(d) * k_ + i];
                    acc += w * in[idx];
                    wsum += w;
                }
                if (wsum > 0) value = acc / wsum;
            }
            out[obase + c] = value;
        }
    }
}
fx9::BakedShow9 interpolateBake(const fx9::BakedShow9& baked,
                                const Layout10& src, const Layout10& dst,
                                const InterpOptions10& opts) {
    auto cooked = cookInterpolator(src, dst, baked.attributes, opts);
    if (!cooked.ok)
        return fx9::makeBake(0, baked.attributes, baked.fps, {});
    const int cols = static_cast<int>(baked.attributes.size());
    std::vector<double> frames(std::size_t(std::max(0, baked.frameCount)) *
                                   dst.size() * cols,
                               kNaN);
    for (int f = 0; f < baked.frameCount; ++f)
        cooked.interpolator.apply(
            baked.frame(f),
            std::span<double>(frames).subspan(
                std::size_t(f) * dst.size() * cols, dst.size() * cols));
    return fx9::makeBake(static_cast<int>(dst.size()), baked.attributes,
                         baked.fps, std::move(frames));
}

// ------------------------------------------------------------- repair

// Bit-exact equivalent of fx9::hashFrames, faster: quantised cells are
// < 2^20, so the top five FNV bytes are zero and collapse into one
// multiplication by P^6; llround(x) for x>=0 is floor(x+0.5).
std::uint64_t fastHash10(std::span<const double> frames) noexcept {
    constexpr std::uint64_t kP = 1099511628211ull;
    constexpr std::uint64_t kP2 = kP * kP;
    constexpr std::uint64_t kP6 = kP2 * kP2 * kP2;
    std::uint64_t h = 1469598103934665603ull;
    for (double v : frames) {
        if (std::isnan(v)) {  // sentinel 0x7ff8deadbeef0001, LE bytes
            h = (h ^ 0x01ull) * kP2;
            h = (h ^ 0xefull) * kP;
            h = (h ^ 0xbeull) * kP;
            h = (h ^ 0xadull) * kP;
            h = (h ^ 0xdeull) * kP;
            h = (h ^ 0xf8ull) * kP;
            h = (h ^ 0x7full) * kP;
        } else {
            const double c = std::clamp(v, 0.0, 1.0);
            const auto q = static_cast<std::uint64_t>(c * 1e6 + 0.5);
            h = (h ^ (q & 0xffull)) * kP;
            h = (h ^ ((q >> 8) & 0xffull)) * kP;
            h = (h ^ ((q >> 16) & 0xffull)) * kP6;
        }
    }
    return h;
}
std::vector<std::pair<std::string, RepairConfig10>> factoryRepairPresets() {
    std::vector<std::pair<std::string, RepairConfig10>> out;
    for (auto& [name, audit] : fx9::factoryAuditProfiles()) {
        RepairConfig10 c;
        c.audit = audit;
        out.push_back({name, c});
    }
    return out;
}
bool repairPresetByName(std::string_view name, RepairConfig10& out) {
    for (auto& [n, c] : factoryRepairPresets())
        if (containsCi(n, name) || containsCi(name, n)) { out = c; return true; }
    return false;
}
RepairResult10 repairBake(const fx9::BakedShow9& baked,
                          const RepairConfig10& cfg,
                          const fx9::Translator9* translator) {
    RepairResult10 r;
    r.before = fx9::auditBake(baked, cfg.audit, translator);
    r.repaired = baked;
    const int fixtures = baked.fixtureCount;
    const int cols = static_cast<int>(baked.attributes.size());
    const int frames = baked.frameCount;
    const double margin = std::clamp(cfg.margin, 0.5, 1.0);
    if (fixtures <= 0 || cols == 0 || frames <= 0) {
        r.after = r.before;
        r.issues.push_back({true, "empty bake cannot be repaired"});
        return r;
    }
    if (cfg.fixPower && cfg.audit.maxPowerW >= 0 && !translator)
        r.issues.push_back({false, "power limit set but no translator: "
                                   "power repair skipped"});
    auto& fr = r.repaired.frames;
    auto cell = [&](int f, int fx, int c) -> double& {
        return fr[(std::size_t(f) * fixtures + fx) * cols + c];
    };
    const int cDim = baked.attrColumn(attr::Dimmer);
    const int cPan = baked.attrColumn(attr::Pan);
    const int cTilt = baked.attrColumn(attr::Tilt);
    const int cStrobe = baked.attrColumn(attr::Strobe);
    std::vector<int> intensityCols;
    for (int c = 0; c < cols; ++c) {
        auto a = baked.attributes[c];
        if (a == attr::Dimmer || a == attr::Red || a == attr::Green ||
            a == attr::Blue || a == attr::White || a == attr::Amber ||
            a == attr::Uv)
            intensityCols.push_back(c);
    }
    auto fixableRemaining = [&](const fx9::AuditReport9& rep) {
        // Fail findings are always fixable targets; slew/mean are warns
        // we also chase when their fix is enabled.
        if (rep.failCount > 0) return true;
        for (const auto& f : rep.findings) {
            if (f.code == "slew" && cfg.fixSlew &&
                cfg.audit.maxSlewPerSec >= 0) return true;
            if (f.code == "mean-dimmer" && cfg.fixMeanDimmer &&
                cfg.audit.maxMeanDimmer >= 0) return true;
        }
        return false;
    };
    if (!fixableRemaining(r.before)) {
        r.after = r.before;
        r.converged = r.before.passed();
        return r;
    }
    for (int pass = 0; pass < std::max(1, cfg.maxPasses); ++pass) {
        bool changed = false;
        auto note = [&](const char* what) {
            for (const auto& a : r.actions)
                if (a == what) return;
            r.actions.emplace_back(what);
        };
        // Slew limiting: forward pass clamping pan/tilt steps.
        if (cfg.fixSlew && cfg.audit.maxSlewPerSec >= 0 && baked.fps > 0) {
            const double maxStep =
                cfg.audit.maxSlewPerSec * margin / baked.fps;
            for (int c : {cPan, cTilt}) {
                if (c < 0) continue;
                for (int fx = 0; fx < fixtures; ++fx) {
                    double prev = kNaN;
                    for (int f = 0; f < frames; ++f) {
                        double& v = cell(f, fx, c);
                        if (!finite(v)) { prev = kNaN; continue; }
                        if (finite(prev) && std::abs(v - prev) > maxStep) {
                            v = prev + std::copysign(maxStep, v - prev);
                            changed = true;
                            note("slew-limited pan/tilt steps");
                        }
                        prev = v;
                    }
                }
            }
        }
        // Flash-rate capping: cap dimmer below the crossing threshold
        // while the rolling 1 s window already holds the allowed count.
        if (cfg.fixFlash && cDim >= 0 && cfg.audit.maxFlashesPerSec >= 0 &&
            baked.fps > 0) {
            const int allowed =
                static_cast<int>(std::floor(cfg.audit.maxFlashesPerSec));
            const double thr = cfg.audit.flashThreshold;
            const double cap = thr * 0.95;
            // Frame-major with per-fixture state (cache-friendly).
            std::vector<std::vector<double>> crossings(fixtures);
            std::vector<std::size_t> heads(fixtures, 0);
            std::vector<double> prevDim(fixtures, 0.0);
            bool notedFlash = false;
            for (int f = 0; f < frames; ++f) {
                const double t = f / baked.fps;
                double* row = fr.data() + std::size_t(f) * fixtures * cols;
                for (int fx = 0; fx < fixtures; ++fx) {
                    double& v = row[std::size_t(fx) * cols + cDim];
                    if (!finite(v)) { prevDim[fx] = 0; continue; }
                    if (prevDim[fx] < thr && v >= thr) {
                        auto& cr = crossings[fx];
                        std::size_t& head = heads[fx];
                        // Expire only strictly beyond 1 s: fx9's audit
                        // window (fr*dt arithmetic) can still count a
                        // crossing exactly 1 s old, so repair is stricter.
                        while (head < cr.size() &&
                               t - cr[head] > 1.0 + 1e-9)
                            ++head;
                        if (static_cast<int>(cr.size() - head) >= allowed) {
                            v = cap;
                            changed = true;
                            if (!notedFlash) {
                                notedFlash = true;
                                note("capped dimmer to respect flash rate");
                            }
                        } else {
                            cr.push_back(t);
                        }
                    }
                    prevDim[fx] = v;
                }
            }
        }
        // Strobe-count thinning: keep the brightest fixtures strobing.
        if (cfg.fixStrobeCount && cStrobe >= 0 &&
            cfg.audit.maxStrobeFixtures >= 0) {
            const int keep = cfg.audit.maxStrobeFixtures;
            for (int f = 0; f < frames; ++f) {
                std::vector<int> on;
                for (int fx = 0; fx < fixtures; ++fx) {
                    const double v = cell(f, fx, cStrobe);
                    if (finite(v) && v > cfg.audit.strobeAttrThreshold)
                        on.push_back(fx);
                }
                if (static_cast<int>(on.size()) <= keep) continue;
                std::sort(on.begin(), on.end(), [&](int a, int b) {
                    const double da = cDim >= 0 && finite(cell(f, a, cDim))
                                          ? cell(f, a, cDim) : 0;
                    const double db = cDim >= 0 && finite(cell(f, b, cDim))
                                          ? cell(f, b, cDim) : 0;
                    return da != db ? da > db : a < b;
                });
                for (std::size_t i = std::size_t(keep); i < on.size(); ++i) {
                    cell(f, on[i], cStrobe) = 0.0;
                    changed = true;
                }
                note("thinned simultaneous strobe fixtures");
            }
        }
        // Power-cap scaling per frame (intensity columns only).
        if (cfg.fixPower && translator && cfg.audit.maxPowerW >= 0) {
            const double limit = cfg.audit.maxPowerW * margin;
            for (int f = 0; f < frames; ++f) {
                std::span<double> frame(fr.data() +
                                            std::size_t(f) * fixtures * cols,
                                        std::size_t(fixtures) * cols);
                for (int iter = 0; iter < 10; ++iter) {
                    const double watts = translator->powerEstimate(frame);
                    if (watts <= limit || watts <= 0) break;
                    // Scale toward the limit; idle draw sets a floor the
                    // loop detects when scaling stops helping.
                    const double factor = std::clamp(limit / watts, 0.0, 0.999);
                    bool any = false;
                    for (int fx = 0; fx < fixtures; ++fx)
                        for (int c : intensityCols) {
                            double& v = cell(f, fx, c);
                            if (finite(v) && v > 0) {
                                v *= factor;
                                any = true;
                            }
                        }
                    if (!any) break;
                    changed = true;
                    note("scaled intensity to respect power cap");
                }
            }
        }
        // Mean-dimmer scaling over the whole bake.
        if (cfg.fixMeanDimmer && cDim >= 0 &&
            cfg.audit.maxMeanDimmer >= 0) {
            double sum = 0;
            long long n = 0;
            for (int f = 0; f < frames; ++f)
                for (int fx = 0; fx < fixtures; ++fx) {
                    const double v = cell(f, fx, cDim);
                    if (finite(v)) { sum += v; ++n; }
                }
            const double mean = n ? sum / n : 0;
            const double limit = cfg.audit.maxMeanDimmer * margin;
            if (mean > limit && mean > 0) {
                const double factor = limit / mean;
                for (int f = 0; f < frames; ++f)
                    for (int fx = 0; fx < fixtures; ++fx) {
                        double& v = cell(f, fx, cDim);
                        if (finite(v)) v *= factor;
                    }
                changed = true;
                note("scaled dimmer to respect mean ceiling");
            }
        }
        r.passes = pass + 1;
        r.repaired.hash = fastHash10(r.repaired.frames);
        r.after = fx9::auditBake(r.repaired, cfg.audit, translator);
        if (!fixableRemaining(r.after)) break;
        if (!changed) break;
    }
    r.converged = r.after.passed() && !fixableRemaining(r.after);
    if (!r.converged)
        r.issues.push_back({false, "repair did not fully converge: " +
                                       r.after.summary()});
    double changeSum = 0;
    for (std::size_t i = 0; i < fr.size() && i < baked.frames.size(); ++i) {
        const double a = baked.frames[i], b = fr[i];
        if (finite(a) && finite(b) && std::abs(a - b) > 1e-12) {
            ++r.cellsChanged;
            changeSum += std::abs(a - b);
            r.maxChange = std::max(r.maxChange, std::abs(a - b));
        }
    }
    r.meanAbsChange = r.cellsChanged ? changeSum / r.cellsChanged : 0;
    return r;
}

// ------------------------------------------------------------- cue tools
OptimizeResult10 optimizeCueList(const fx9::CueList9& list,
                                 const OptimizeOptions10& opts) {
    OptimizeResult10 r;
    r.list.name = list.name;
    std::optional<fx9::TrackedState9> prevState;
    for (std::size_t i = 0; i < list.cues.size(); ++i) {
        const auto& cue = list.cues[i];
        auto state = fx9::trackedStateAt(list, i);
        const bool empty = cue.actions.empty();
        const bool redundant =
            prevState && state.levels == prevState->levels &&
            state.running == prevState->running;
        bool drop = false;
        std::string why;
        if (opts.removeEmpty && empty && !cue.block && !cue.mib) {
            drop = true;
            why = "empty";
        } else if (opts.removeRedundant && redundant && !cue.block &&
                   !cue.mib && cue.trigger == fx9::CueTrigger9::Manual) {
            drop = true;
            why = "redundant (tracked state unchanged)";
        }
        if (drop) {
            r.removedNumbers.push_back(cue.number);
            r.notes.push_back("removed cue " + fmt(cue.number) + " (" + why +
                              ")");
        } else {
            r.list.cues.push_back(cue);
            prevState = state;
        }
    }
    if (opts.renumberAfter && !r.removedNumbers.empty()) {
        r.list.renumber(1.0, 1.0);
        r.notes.push_back("renumbered remaining cues from 1");
    }
    return r;
}
std::string_view mergeStrategyName(MergeStrategy10 s) noexcept {
    switch (s) {
        case MergeStrategy10::Append: return "append";
        case MergeStrategy10::Interleave: return "interleave";
        case MergeStrategy10::ReplaceDuplicates: return "replace-duplicates";
    }
    return "append";
}
bool mergeStrategyFromName(std::string_view name,
                           MergeStrategy10& out) noexcept {
    for (auto s : {MergeStrategy10::Append, MergeStrategy10::Interleave,
                   MergeStrategy10::ReplaceDuplicates})
        if (mergeStrategyName(s) == name) { out = s; return true; }
    return false;
}
MergeResult10 mergeCueLists(const fx9::CueList9& a, const fx9::CueList9& b,
                            MergeStrategy10 strategy) {
    MergeResult10 r;
    r.list = a;
    r.list.name = a.name + " + " + b.name;
    auto taken = [&](double n) { return r.list.indexOfNumber(n) >= 0; };
    if (strategy == MergeStrategy10::Append) {
        double offset = 0;
        if (!a.cues.empty() && !b.cues.empty()) {
            const double aMax = a.cues.back().number;
            const double bMin = b.cues.front().number;
            // Preserve b's internal spacing; start one step after a.
            const double step = b.cues.size() > 1
                                    ? std::max(0.5, b.cues[1].number - bMin)
                                    : 1.0;
            offset = aMax + step - bMin;
            if (offset < 0) offset = 0;
        }
        for (auto cue : b.cues) {
            if (offset != 0) {
                cue.number += offset;
                ++r.renumbered;
            }
            while (taken(cue.number)) cue.number += 0.001;
            if (r.list.insert(cue) >= 0) ++r.added;
        }
        if (r.renumbered)
            r.notes.push_back("shifted appended cues by " + fmt(offset));
        return r;
    }
    for (auto cue : b.cues) {
        if (taken(cue.number)) {
            r.conflicts.push_back(cue.number);
            if (strategy == MergeStrategy10::ReplaceDuplicates) {
                r.list.removeByNumber(cue.number);
                if (r.list.insert(cue) >= 0) ++r.replaced;
                continue;
            }
            // Interleave: nudge until free.
            double n = cue.number;
            do { n += 0.001; } while (taken(n));
            cue.number = n;
            ++r.renumbered;
        }
        if (r.list.insert(cue) >= 0) ++r.added;
    }
    if (!r.conflicts.empty())
        r.notes.push_back(std::to_string(r.conflicts.size()) +
                          " cue number conflict(s)");
    return r;
}
TransformResult10 transformCueList(const fx9::CueList9& list,
                                   const CueTransform10& xf) {
    TransformResult10 r;
    r.list.name = list.name;
    if (!finite(xf.timeScale) || xf.timeScale <= 0)
        r.issues.push_back({true, "timeScale must be positive"});
    const double scale = finite(xf.timeScale) && xf.timeScale > 0
                             ? xf.timeScale : 1.0;
    for (auto cue : list.cues) {
        cue.fadeSec *= scale;
        cue.delaySec *= scale;
        cue.followSec *= scale;
        cue.number += xf.numberOffset;
        if (!xf.namePrefix.empty()) cue.name = xf.namePrefix + cue.name;
        std::vector<fx9::CueAction9> kept;
        for (auto action : cue.actions) {
            if (!xf.instanceMap.empty() && action.instance >= 0) {
                if (action.instance < int(xf.instanceMap.size())) {
                    const int mapped = xf.instanceMap[action.instance];
                    if (mapped < 0) {
                        if (xf.dropUnmapped) {
                            ++r.actionsDropped;
                            continue;
                        }
                    } else {
                        if (mapped != action.instance) ++r.actionsRemapped;
                        action.instance = mapped;
                    }
                } else if (xf.dropUnmapped) {
                    ++r.actionsDropped;
                    continue;
                }
            }
            action.delaySec *= scale;
            kept.push_back(action);
        }
        cue.actions = std::move(kept);
        if (r.list.insert(cue) < 0)
            r.issues.push_back({false, "cue " + fmt(cue.number) +
                                           " dropped (duplicate/full)"});
    }
    return r;
}
CueHealth10 cueListHealth(const fx9::CueList9& list, int instanceCount) {
    CueHealth10 h;
    h.cues = static_cast<int>(list.cues.size());
    std::set<int> used;
    int chain = 0;
    double chainSec = 0;
    for (std::size_t i = 0; i < list.cues.size(); ++i) {
        const auto& cue = list.cues[i];
        if (cue.actions.empty()) ++h.emptyCues;
        for (const auto& a : cue.actions) {
            if (a.instance >= 0) used.insert(a.instance);
            if (instanceCount >= 0 &&
                (a.instance < 0 || a.instance >= instanceCount))
                ++h.outOfRangeActions;
        }
        const bool autoFire = i > 0 &&
                              cue.trigger != fx9::CueTrigger9::Manual;
        if (autoFire) {
            ++chain;
            chainSec += cue.trigger == fx9::CueTrigger9::Follow
                            ? list.cues[i - 1].fadeSec + cue.followSec
                            : cue.followSec;
        } else {
            chain = 1;
            chainSec = 0;
        }
        h.followChainCues = std::max(h.followChainCues, chain);
        h.autoChainSec = std::max(h.autoChainSec, chainSec);
    }
    h.instancesUsed.assign(used.begin(), used.end());
    if (h.emptyCues)
        h.warnings.push_back(std::to_string(h.emptyCues) + " empty cue(s)");
    if (h.outOfRangeActions)
        h.warnings.push_back(std::to_string(h.outOfRangeActions) +
                             " action(s) reference missing instances");
    if (h.followChainCues > 16)
        h.warnings.push_back("auto-fire chain of " +
                             std::to_string(h.followChainCues) +
                             " cues: check follow/hang intent");
    for (const auto& issue : list.validate())
        if (issue.error) h.warnings.push_back(issue.message);
    return h;
}

// ------------------------------------------------------------- variations
std::string_view variationKindName(VariationKind10 k) noexcept {
    switch (k) {
        case VariationKind10::HueRotate: return "hue-rotate";
        case VariationKind10::IntensityScale: return "intensity-scale";
        case VariationKind10::TimeStretch: return "time-stretch";
        case VariationKind10::Reverse: return "reverse";
        case VariationKind10::PingPong: return "ping-pong";
        case VariationKind10::SpatialShift: return "spatial-shift";
        case VariationKind10::SpatialMirror: return "spatial-mirror";
        case VariationKind10::StrobeTame: return "strobe-tame";
        case VariationKind10::ColorSwap: return "color-swap";
    }
    return "hue-rotate";
}
bool variationKindFromName(std::string_view name,
                           VariationKind10& out) noexcept {
    for (auto k : {VariationKind10::HueRotate, VariationKind10::IntensityScale,
                   VariationKind10::TimeStretch, VariationKind10::Reverse,
                   VariationKind10::PingPong, VariationKind10::SpatialShift,
                   VariationKind10::SpatialMirror, VariationKind10::StrobeTame,
                   VariationKind10::ColorSwap})
        if (variationKindName(k) == name) { out = k; return true; }
    return false;
}
namespace {
void rgbToHsv(double r, double g, double b, double& h, double& s,
              double& v) noexcept {
    const double mx = std::max({r, g, b}), mn = std::min({r, g, b});
    v = mx;
    s = mx > 0 ? (mx - mn) / mx : 0;
    if (mx == mn) { h = 0; return; }
    const double d = mx - mn;
    if (mx == r) h = std::fmod((g - b) / d, 6.0);
    else if (mx == g) h = (b - r) / d + 2;
    else h = (r - g) / d + 4;
    h /= 6.0;
    if (h < 0) h += 1;
}
void hsvToRgb(double h, double s, double v, double& r, double& g,
              double& b) noexcept {
    h = h - std::floor(h);
    const double i = std::floor(h * 6), f = h * 6 - i;
    const double p = v * (1 - s), q = v * (1 - f * s), t = v * (1 - (1 - f) * s);
    switch (static_cast<int>(i) % 6) {
        case 0: r = v; g = t; b = p; break;
        case 1: r = q; g = v; b = p; break;
        case 2: r = p; g = v; b = t; break;
        case 3: r = p; g = q; b = v; break;
        case 4: r = t; g = p; b = v; break;
        default: r = v; g = p; b = q; break;
    }
}
} // namespace
fx9::BakedShow9 applyVariation(const fx9::BakedShow9& baked,
                               const VariationSpec10& spec) {
    const int fixtures = baked.fixtureCount;
    const int cols = static_cast<int>(baked.attributes.size());
    const int frames = baked.frameCount;
    if (fixtures <= 0 || cols == 0 || frames <= 0) return baked;
    auto rebuild = [&](std::vector<double> fr, int frameCount) {
        (void)frameCount;
        return fx9::makeBake(fixtures, baked.attributes, baked.fps,
                             std::move(fr));
    };
    switch (spec.kind) {
        case VariationKind10::Reverse: {
            std::vector<double> fr(baked.frames.size());
            const std::size_t row = std::size_t(fixtures) * cols;
            for (int f = 0; f < frames; ++f)
                std::copy_n(baked.frames.begin() + std::size_t(frames - 1 - f) * row,
                            row, fr.begin() + std::size_t(f) * row);
            return rebuild(std::move(fr), frames);
        }
        case VariationKind10::PingPong: {
            const std::size_t row = std::size_t(fixtures) * cols;
            const int total = frames > 1 ? frames * 2 - 2 : frames;
            std::vector<double> fr(std::size_t(total) * row);
            for (int f = 0; f < total; ++f) {
                const int src = f < frames ? f : total - f;
                std::copy_n(baked.frames.begin() + std::size_t(src) * row, row,
                            fr.begin() + std::size_t(f) * row);
            }
            return rebuild(std::move(fr), total);
        }
        case VariationKind10::TimeStretch: {
            const double factor = finite(spec.amount) && spec.amount > 0
                                      ? std::clamp(spec.amount, 0.1, 10.0)
                                      : 1.0;
            const int total = std::max(1, int(std::lround(frames * factor)));
            const std::size_t row = std::size_t(fixtures) * cols;
            std::vector<double> fr(std::size_t(total) * row, kNaN);
            for (int f = 0; f < total; ++f) {
                const double pos = total > 1
                                       ? double(f) * (frames - 1) / (total - 1)
                                       : 0;
                const int a = int(std::floor(pos));
                const int b = std::min(frames - 1, a + 1);
                const double t = pos - a;
                for (std::size_t i = 0; i < row; ++i) {
                    const double va = baked.frames[std::size_t(a) * row + i];
                    const double vb = baked.frames[std::size_t(b) * row + i];
                    double& out = fr[std::size_t(f) * row + i];
                    if (finite(va) && finite(vb)) out = va + (vb - va) * t;
                    else out = finite(va) ? va : vb;
                }
            }
            return rebuild(std::move(fr), total);
        }
        case VariationKind10::SpatialShift:
        case VariationKind10::SpatialMirror: {
            std::vector<double> fr(baked.frames.size(), kNaN);
            const int shift = spec.kind == VariationKind10::SpatialShift
                                  ? int(std::lround(spec.amount)) : 0;
            for (int f = 0; f < frames; ++f)
                for (int fx = 0; fx < fixtures; ++fx) {
                    int src;
                    if (spec.kind == VariationKind10::SpatialMirror)
                        src = fixtures - 1 - fx;
                    else {
                        src = ((fx - shift) % fixtures + fixtures) % fixtures;
                    }
                    for (int c = 0; c < cols; ++c)
                        fr[(std::size_t(f) * fixtures + fx) * cols + c] =
                            baked.frames[(std::size_t(f) * fixtures + src) *
                                             cols + c];
                }
            return rebuild(std::move(fr), frames);
        }
        default: break;
    }
    // Per-cell kinds.
    std::vector<double> fr = baked.frames;
    const int cR = baked.attrColumn(attr::Red);
    const int cG = baked.attrColumn(attr::Green);
    const int cB = baked.attrColumn(attr::Blue);
    auto cell = [&](int f, int fx, int c) -> double& {
        return fr[(std::size_t(f) * fixtures + fx) * cols + c];
    };
    if (spec.kind == VariationKind10::HueRotate && cR >= 0 && cG >= 0 &&
        cB >= 0) {
        for (int f = 0; f < frames; ++f)
            for (int fx = 0; fx < fixtures; ++fx) {
                double& r = cell(f, fx, cR);
                double& g = cell(f, fx, cG);
                double& b = cell(f, fx, cB);
                if (!finite(r) || !finite(g) || !finite(b)) continue;
                double h, s, v;
                rgbToHsv(clamp01(r), clamp01(g), clamp01(b), h, s, v);
                hsvToRgb(h + spec.amount, s, v, r, g, b);
            }
    } else if (spec.kind == VariationKind10::ColorSwap && cR >= 0 &&
               cG >= 0 && cB >= 0) {
        static constexpr int kPerm[6][3] = {{0, 1, 2}, {0, 2, 1}, {1, 0, 2},
                                            {1, 2, 0}, {2, 0, 1}, {2, 1, 0}};
        const int p = ((int(std::lround(spec.amount)) % 6) + 6) % 6;
        const int colOf[3] = {cR, cG, cB};
        for (int f = 0; f < frames; ++f)
            for (int fx = 0; fx < fixtures; ++fx) {
                const double v[3] = {cell(f, fx, cR), cell(f, fx, cG),
                                     cell(f, fx, cB)};
                for (int i = 0; i < 3; ++i)
                    cell(f, fx, colOf[i]) = v[kPerm[p][i]];
            }
    } else if (spec.kind == VariationKind10::IntensityScale ||
               spec.kind == VariationKind10::StrobeTame) {
        const double factor = finite(spec.amount)
                                  ? std::clamp(spec.amount, 0.0, 4.0) : 1.0;
        for (int c = 0; c < cols; ++c) {
            const auto a = baked.attributes[c];
            const bool hit = spec.kind == VariationKind10::StrobeTame
                                 ? a == attr::Strobe
                                 : (a == attr::Dimmer || a == attr::Red ||
                                    a == attr::Green || a == attr::Blue ||
                                    a == attr::White || a == attr::Amber ||
                                    a == attr::Uv);
            if (!hit) continue;
            for (int f = 0; f < frames; ++f)
                for (int fx = 0; fx < fixtures; ++fx) {
                    double& v = cell(f, fx, c);
                    if (finite(v)) v = clamp01(v * factor);
                }
        }
    }
    return rebuild(std::move(fr), frames);
}
std::vector<VariationSpec10> randomVariationSpecs(std::uint64_t seed,
                                                  int count) {
    std::vector<VariationSpec10> out;
    std::uint64_t state = seed ? seed : 0x123456789ull;
    const int n = std::clamp(count, 0, int(kMaxVariations));
    for (int i = 0; i < n; ++i) {
        VariationSpec10 s;
        s.seed = splitmix64(state);
        s.kind = static_cast<VariationKind10>(splitmix64(state) % 9);
        const double u = (splitmix64(state) >> 11) / double(1ull << 53);
        switch (s.kind) {
            case VariationKind10::HueRotate: s.amount = u - 0.5; break;
            case VariationKind10::IntensityScale: s.amount = 0.6 + u * 0.6; break;
            case VariationKind10::TimeStretch: s.amount = 0.75 + u * 0.75; break;
            case VariationKind10::SpatialShift:
                s.amount = double(int(splitmix64(state) % 9) - 4); break;
            case VariationKind10::StrobeTame: s.amount = u * 0.8; break;
            case VariationKind10::ColorSwap:
                s.amount = double(1 + splitmix64(state) % 5); break;
            default: s.amount = 0; break;
        }
        out.push_back(s);
    }
    return out;
}
std::vector<VariationSpec10> factoryVariationSpecs() {
    return {{VariationKind10::HueRotate, 1.0 / 3, 1},
            {VariationKind10::HueRotate, -1.0 / 6, 2},
            {VariationKind10::IntensityScale, 0.8, 3},
            {VariationKind10::TimeStretch, 1.25, 4},
            {VariationKind10::Reverse, 0, 5},
            {VariationKind10::PingPong, 0, 6},
            {VariationKind10::SpatialMirror, 0, 7},
            {VariationKind10::StrobeTame, 0.5, 8}};
}
double bakeDelta(const fx9::BakedShow9& a, const fx9::BakedShow9& b) noexcept {
    if (a.fixtureCount != b.fixtureCount || a.attributes != b.attributes ||
        a.frameCount != b.frameCount || a.frames.size() != b.frames.size())
        return -1;
    if (a.frames.empty()) return 0;
    double sum = 0;
    for (std::size_t i = 0; i < a.frames.size(); ++i) {
        const double x = a.frames[i], y = b.frames[i];
        if (finite(x) && finite(y)) sum += std::abs(x - y);
        else if (finite(x) != finite(y)) sum += 1.0;
    }
    return sum / double(a.frames.size());
}
std::vector<ScoredVariation10> generateVariations(
    const fx9::BakedShow9& baked, std::span<const VariationSpec10> specs,
    const fx9::AuditConfig9& audit, const fx9::Translator9* translator) {
    std::vector<ScoredVariation10> out;
    const std::size_t n = std::min(specs.size(), kMaxVariations);
    for (std::size_t i = 0; i < n; ++i) {
        ScoredVariation10 v;
        v.spec = specs[i];
        v.baked = applyVariation(baked, specs[i]);
        v.audit = fx9::auditBake(v.baked, audit, translator);
        v.passed = v.audit.passed();
        const double d = bakeDelta(baked, v.baked);
        // Different frame counts (stretch/ping-pong) have no direct delta;
        // charge a neutral 0.1 so they neither win nor lose by default.
        v.deltaFromOriginal = d >= 0 ? d : 0.1;
        v.score = std::clamp(100.0 - 25.0 * v.audit.failCount -
                                 5.0 * v.audit.warnCount -
                                 40.0 * v.deltaFromOriginal,
                             -100.0, 100.0);
        out.push_back(std::move(v));
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const ScoredVariation10& a, const ScoredVariation10& b) {
                         return a.score > b.score;
                     });
    return out;
}

// ------------------------------------------------------------ text / AI
std::string layoutToText(const Layout10& layout) {
    std::ostringstream o;
    o << "lumen-layout10 1\nname " << quote(layout.name) << "\n";
    for (const auto& f : layout.fixtures)
        o << "fixture x=" << fmt(f.x) << " y=" << fmt(f.y) << " z=" << fmt(f.z)
          << " group=" << f.group << " label " << quote(f.label) << "\n";
    return o.str();
}
bool layoutFromText(std::string_view text, Layout10& out,
                    std::string* error) {
    Layout10 tmp;
    bool header = false;
    for (const auto& line : linesOf(text)) {
        bool ok = true;
        auto toks = tokens(line, ok);
        if (!ok) { if (error) *error = "unterminated quote"; return false; }
        if (toks.empty()) continue;
        if (!header) {
            if (toks[0] != "lumen-layout10") {
                if (error) *error = "missing lumen-layout10 header";
                return false;
            }
            header = true;
            continue;
        }
        if (toks[0] == "name" && toks.size() >= 2) tmp.name = toks[1];
        else if (toks[0] == "fixture") {
            // label="..." may contain spaces: tokens() keeps it whole only
            // when quoted as one token, so re-join a split label= token.
            FixturePos10 f;
            for (std::size_t i = 1; i < toks.size(); ++i) {
                if (toks[i] == "label" && i + 1 < toks.size()) {
                    f.label = toks[++i];
                    continue;
                }
                auto eq = toks[i].find('=');
                if (eq == std::string::npos) {
                    if (error) *error = "bad fixture field: " + toks[i];
                    return false;
                }
                const std::string k = toks[i].substr(0, eq);
                const std::string v = toks[i].substr(eq + 1);
                double d;
                long long iv;
                if (k == "label") f.label = v;
                else if (k == "group" && parseInt(v, iv)) f.group = int(iv);
                else if ((k == "x" || k == "y" || k == "z") &&
                         parseNum(v, d)) {
                    if (k == "x") f.x = d;
                    else if (k == "y") f.y = d;
                    else f.z = d;
                } else {
                    if (error) *error = "bad fixture field: " + toks[i];
                    return false;
                }
            }
            tmp.fixtures.push_back(f);
            if (tmp.fixtures.size() > kMaxLayoutFixtures) {
                if (error) *error = "too many fixtures";
                return false;
            }
        } else {
            if (error) *error = "unknown line: " + toks[0];
            return false;
        }
    }
    if (!header) { if (error) *error = "empty layout text"; return false; }
    out = std::move(tmp);
    return true;
}
std::string fixtureMapToText(const FixtureMap10& map) {
    std::ostringstream o;
    o << "lumen-fixturemap10 1\nsrc=" << map.srcCount
      << " dst=" << map.dstCount << "\nmap";
    for (int s : map.srcForDst) o << ' ' << s;
    o << "\ndist";
    for (double d : map.distanceM) o << ' ' << fmt(d);
    o << "\n";
    return o.str();
}
bool fixtureMapFromText(std::string_view text, FixtureMap10& out,
                        std::string* error) {
    FixtureMap10 tmp;
    bool header = false, haveMap = false;
    for (const auto& line : linesOf(text)) {
        bool ok = true;
        auto toks = tokens(line, ok);
        if (!ok || toks.empty()) continue;
        if (!header) {
            if (toks[0] != "lumen-fixturemap10") {
                if (error) *error = "missing lumen-fixturemap10 header";
                return false;
            }
            header = true;
            continue;
        }
        if (toks[0].rfind("src=", 0) == 0) {
            Kv kv(toks, 0);
            tmp.srcCount = int(kv.integer("src", -1));
            tmp.dstCount = int(kv.integer("dst", -1));
        } else if (toks[0] == "map") {
            for (std::size_t i = 1; i < toks.size(); ++i) {
                long long v;
                if (!parseInt(toks[i], v)) {
                    if (error) *error = "bad map entry: " + toks[i];
                    return false;
                }
                tmp.srcForDst.push_back(int(v));
            }
            haveMap = true;
        } else if (toks[0] == "dist") {
            for (std::size_t i = 1; i < toks.size(); ++i) {
                double v;
                if (!parseNum(toks[i], v)) {
                    if (error) *error = "bad dist entry: " + toks[i];
                    return false;
                }
                tmp.distanceM.push_back(v);
            }
        } else {
            if (error) *error = "unknown line: " + toks[0];
            return false;
        }
    }
    if (!header || !haveMap || tmp.dstCount < 0 ||
        int(tmp.srcForDst.size()) != tmp.dstCount) {
        if (error) *error = "incomplete fixture map";
        return false;
    }
    if (tmp.distanceM.size() != tmp.srcForDst.size())
        tmp.distanceM.assign(tmp.srcForDst.size(), -1.0);
    out = std::move(tmp);
    return true;
}
std::string repairConfigToText(const RepairConfig10& cfg) {
    std::ostringstream o;
    o << "lumen-repair10 1\n";
    o << fx9::auditConfigToText(cfg.audit);
    o << "repair fixFlash=" << cfg.fixFlash
      << " fixStrobeCount=" << cfg.fixStrobeCount
      << " fixPower=" << cfg.fixPower << " fixSlew=" << cfg.fixSlew
      << " fixMeanDimmer=" << cfg.fixMeanDimmer
      << " maxPasses=" << cfg.maxPasses << " margin=" << fmt(cfg.margin)
      << "\n";
    return o.str();
}
bool repairConfigFromText(std::string_view text, RepairConfig10& out,
                          std::string* error) {
    // Split off the repair line; the rest is an fx9 audit config document.
    std::string auditText;
    RepairConfig10 tmp;
    bool header = false, haveRepair = false;
    for (const auto& line : linesOf(text)) {
        bool ok = true;
        auto toks = tokens(line, ok);
        if (!ok) { if (error) *error = "unterminated quote"; return false; }
        if (!toks.empty() && toks[0] == "lumen-repair10") {
            header = true;
            continue;
        }
        if (!toks.empty() && toks[0] == "repair") {
            Kv kv(toks);
            if (!kv.ok) { if (error) *error = "bad repair line"; return false; }
            tmp.fixFlash = kv.boolean("fixFlash", tmp.fixFlash);
            tmp.fixStrobeCount = kv.boolean("fixStrobeCount", tmp.fixStrobeCount);
            tmp.fixPower = kv.boolean("fixPower", tmp.fixPower);
            tmp.fixSlew = kv.boolean("fixSlew", tmp.fixSlew);
            tmp.fixMeanDimmer = kv.boolean("fixMeanDimmer", tmp.fixMeanDimmer);
            tmp.maxPasses = int(kv.integer("maxPasses", tmp.maxPasses));
            tmp.margin = kv.num("margin", tmp.margin);
            haveRepair = true;
            continue;
        }
        auditText += line + "\n";
    }
    if (!header || !haveRepair) {
        if (error) *error = "incomplete repair config";
        return false;
    }
    std::string auditError;
    if (!fx9::auditConfigFromText(auditText, tmp.audit, &auditError)) {
        if (error) *error = "audit section: " + auditError;
        return false;
    }
    out = tmp;
    return true;
}
std::string variationSpecsToText(std::span<const VariationSpec10> specs) {
    std::ostringstream o;
    o << "lumen-variations10 1\n";
    for (const auto& s : specs)
        o << "variation kind=" << variationKindName(s.kind)
          << " amount=" << fmt(s.amount) << " seed=" << s.seed << "\n";
    return o.str();
}
bool variationSpecsFromText(std::string_view text,
                            std::vector<VariationSpec10>& out,
                            std::string* error) {
    std::vector<VariationSpec10> tmp;
    bool header = false;
    for (const auto& line : linesOf(text)) {
        bool ok = true;
        auto toks = tokens(line, ok);
        if (!ok || toks.empty()) continue;
        if (!header) {
            if (toks[0] != "lumen-variations10") {
                if (error) *error = "missing lumen-variations10 header";
                return false;
            }
            header = true;
            continue;
        }
        if (toks[0] != "variation") {
            if (error) *error = "unknown line: " + toks[0];
            return false;
        }
        Kv kv(toks);
        VariationSpec10 s;
        auto it = kv.m.find("kind");
        if (!kv.ok || it == kv.m.end() ||
            !variationKindFromName(it->second, s.kind)) {
            if (error) *error = "bad variation kind";
            return false;
        }
        s.amount = kv.num("amount", 0);
        s.seed = static_cast<std::uint64_t>(kv.integer("seed", 0));
        tmp.push_back(s);
        if (tmp.size() > kMaxVariations) {
            if (error) *error = "too many variations";
            return false;
        }
    }
    if (!header) { if (error) *error = "empty variations text"; return false; }
    out = std::move(tmp);
    return true;
}
RepairSuggestion10 suggestRepair(std::string_view intent, double bpm,
                                 double energy, const fx2::TeachLog* teach) {
    (void)teach;  // Teach bias arrives via fx9::suggestAudit upstream
    RepairSuggestion10 s;
    auto audit = fx9::suggestAudit(intent, bpm, energy, teach);
    s.config.audit = audit.config;
    s.presetName = audit.profileName;
    s.confidence = audit.confidence;
    s.rationale = audit.rationale;
    if (containsCi(intent, "power") || containsCi(intent, "generator") ||
        containsCi(intent, "distro")) {
        if (s.config.audit.maxPowerW < 0) s.config.audit.maxPowerW = 8000;
        s.config.fixPower = true;
        s.rationale += "; power cap repair enabled for venue supply";
        s.confidence = std::min(0.95, s.confidence + 0.1);
    }
    if (containsCi(intent, "gentle") || containsCi(intent, "minimal") ||
        containsCi(intent, "subtle")) {
        s.config.margin = 0.995;  // change as little as possible
        s.rationale += "; minimal-change margin";
    }
    if (energy > 0.8 && bpm > 140) {
        s.config.maxPasses = 12;
        s.rationale += "; high energy: extra repair passes";
    }
    return s;
}
std::string explainRepair(const RepairResult10& r) {
    std::ostringstream o;
    o << "Repair " << (r.converged ? "converged" : "did not fully converge")
      << " in " << r.passes << " pass(es); " << r.cellsChanged
      << " cells changed (max " << fmt(r.maxChange) << ", mean "
      << fmt(r.meanAbsChange) << "). Before: " << r.before.summary()
      << " After: " << r.after.summary();
    if (!r.actions.empty()) {
        o << " Actions:";
        for (const auto& a : r.actions) o << ' ' << a << ';';
    }
    return o.str();
}
std::string explainMap(const FixtureMap10& map, const Layout10& src,
                       const Layout10& dst) {
    std::ostringstream o;
    o << "Map " << src.name << " (" << map.srcCount << ") -> " << dst.name
      << " (" << map.dstCount << "): " << mapReport(map).summary() << '.';
    return o.str();
}
std::string explainVariation(const ScoredVariation10& v) {
    std::ostringstream o;
    o << variationKindName(v.spec.kind) << " amount " << fmt(v.spec.amount)
      << ": score " << fmt(v.score) << ", "
      << (v.passed ? "passes audit" : "fails audit") << ", delta "
      << fmt(v.deltaFromOriginal) << " from original.";
    return o.str();
}

} // namespace lumen::fx10

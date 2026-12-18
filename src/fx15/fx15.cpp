// LUMEN fx15 — temporal intelligence & living systems (depth 15).
#include "lumen/fx15/fx15.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <numeric>

namespace lumen::fx15 {
namespace {
constexpr double kPi = 3.14159265358979323846;
constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
constexpr double kInf = std::numeric_limits<double>::infinity();
double clamp01(double v) noexcept { return std::clamp(v, 0.0, 1.0); }
bool finite(double v) noexcept { return std::isfinite(v); }
bool finite3(Vec3 v) noexcept { return finite(v.x) && finite(v.y) && finite(v.z); }
void err(std::vector<Issue>& v, const char* m) { v.push_back({true, m}); }
double smoothstep(double t) noexcept {
    t = clamp01(t);
    return t * t * (3 - 2 * t);
}
std::uint64_t splitmix(std::uint64_t& s) noexcept {
    std::uint64_t z = (s += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
}
double rand01(std::uint64_t& s) noexcept {
    return double(splitmix(s) >> 11) * (1.0 / 9007199254740992.0);
}
bool containsCi(std::string_view hay, std::string_view needle) {
    if (needle.empty() || needle.size() > hay.size()) return false;
    for (std::size_t i = 0; i + needle.size() <= hay.size(); ++i) {
        bool ok = true;
        for (std::size_t j = 0; j < needle.size(); ++j)
            if (std::tolower((unsigned char)hay[i + j]) !=
                std::tolower((unsigned char)needle[j])) { ok = false; break; }
        if (ok) return true;
    }
    return false;
}
std::string fmt(const char* f, double a) {
    char buf[256];
    std::snprintf(buf, sizeof buf, f, a);
    return buf;
}
std::string fmt2(const char* f, double a, double b) {
    char buf[320];
    std::snprintf(buf, sizeof buf, f, a, b);
    return buf;
}
double dot(Vec3 a, Vec3 b) noexcept { return a.x * b.x + a.y * b.y + a.z * b.z; }
bool framesOk(int frames, double fps, std::vector<Issue>& issues) {
    if (frames <= 0 || frames > kMaxFrames15) { err(issues, "frames out of range"); return false; }
    if (!finite(fps) || fps <= 0 || fps > 240) { err(issues, "fps out of range"); return false; }
    return true;
}
Palette13 paletteOr(const Palette13& p, const char* fallback) {
    if (!p.empty()) return p;
    Palette13 out;
    if (!fx13::paletteByName(fallback, out)) out.clear();
    return out;
}
struct BakeBuilder {
    int fixtures = 0, frames = 0;
    double fps = 30;
    std::vector<AttributeId> attrs;
    std::vector<double> cells;
    BakeBuilder(int fx, int fr, double f, std::vector<AttributeId> a)
        : fixtures(fx), frames(fr), fps(f) {
        for (auto id : a)
            if (std::find(attrs.begin(), attrs.end(), id) == attrs.end())
                attrs.push_back(id);
        cells.assign(std::size_t(frames) * fixtures * attrs.size(), kNaN);
    }
    int col(AttributeId a) const {
        for (int i = 0; i < int(attrs.size()); ++i)
            if (attrs[i] == a) return i;
        return -1;
    }
    void set(int frame, int fixture, AttributeId a, double v) {
        int c = col(a);
        if (c >= 0)
            cells[(std::size_t(frame) * fixtures + fixture) * attrs.size() + c] = v;
    }
    fx9::BakedShow9 finish() {
        return fx9::makeBake(fixtures, attrs, fps, std::move(cells));
    }
};
struct Bounds { Vec3 mn, mx; };
Bounds layoutBounds(const Layout13& layout) {
    Bounds b{layout[0].pos, layout[0].pos};
    for (auto& f : layout) {
        b.mn.x = std::min(b.mn.x, f.pos.x); b.mx.x = std::max(b.mx.x, f.pos.x);
        b.mn.y = std::min(b.mn.y, f.pos.y); b.mx.y = std::max(b.mx.y, f.pos.y);
        b.mn.z = std::min(b.mn.z, f.pos.z); b.mx.z = std::max(b.mx.z, f.pos.z);
    }
    return b;
}
double norm01(double v, double lo, double hi) noexcept {
    return hi > lo ? clamp01((v - lo) / (hi - lo)) : 0.5;
}
void colorizeCell(BakeBuilder& bb, int frame, int fixture,
                  const Palette13& pal, double t) {
    auto rgb = fx13::samplePalette(pal, clamp01(t));
    bb.set(frame, fixture, attr::Red, rgb[0]);
    bb.set(frame, fixture, attr::Green, rgb[1]);
    bb.set(frame, fixture, attr::Blue, rgb[2]);
}
} // namespace

// ------------------------------------------------------------------- tempo
std::vector<Issue> validateTempoMap(std::span<const TempoPoint15> map) {
    std::vector<Issue> issues;
    if (map.empty()) err(issues, "tempo map is empty");
    if (map.size() > 1024) err(issues, "tempo map too large");
    for (std::size_t i = 0; i < map.size(); ++i) {
        if (!finite(map[i].beat) || !finite(map[i].bpm))
            err(issues, "tempo point not finite");
        else if (map[i].bpm < 10 || map[i].bpm > 400)
            err(issues, "bpm out of range 10..400");
        if (i && !(map[i].beat > map[i - 1].beat))
            err(issues, "tempo beats must strictly increase");
    }
    return issues;
}
namespace {
bool tempoUsable(std::span<const TempoPoint15> map) noexcept {
    if (map.empty()) return false;
    for (std::size_t i = 0; i < map.size(); ++i) {
        if (!finite(map[i].beat) || !finite(map[i].bpm) || map[i].bpm <= 0)
            return false;
        if (i && !(map[i].beat > map[i - 1].beat)) return false;
    }
    return true;
}
} // namespace
double bpmAtBeat(std::span<const TempoPoint15> map, double beat) noexcept {
    if (!tempoUsable(map) || !finite(beat)) return kNaN;
    if (beat <= map.front().beat) return map.front().bpm;
    if (beat >= map.back().beat) return map.back().bpm;
    for (std::size_t i = 1; i < map.size(); ++i) {
        if (beat <= map[i].beat) {
            double t = (beat - map[i - 1].beat) / (map[i].beat - map[i - 1].beat);
            return map[i - 1].bpm + t * (map[i].bpm - map[i - 1].bpm);
        }
    }
    return map.back().bpm;
}
namespace {
// Integral of 60/bpm over [a,b], a<b, splitting at map breakpoints.
double tempoIntegral(std::span<const TempoPoint15> map, double a, double b) noexcept {
    double total = 0, x = a;
    while (x < b) {
        double next = b;
        for (auto& p : map)
            if (p.beat > x && p.beat < next) next = p.beat;
        double b0 = bpmAtBeat(map, x), b1 = bpmAtBeat(map, next);
        double slope = (b1 - b0) / (next - x);
        if (std::abs(slope) < 1e-12) total += 60.0 * (next - x) / b0;
        else total += 60.0 / slope * std::log(b1 / b0);
        x = next;
    }
    return total;
}
} // namespace
double beatToSeconds(std::span<const TempoPoint15> map, double beat) noexcept {
    if (!tempoUsable(map) || !finite(beat)) return kNaN;
    if (beat >= 0) return tempoIntegral(map, 0, beat);
    return -tempoIntegral(map, beat, 0);
}
double secondsToBeat(std::span<const TempoPoint15> map, double seconds) noexcept {
    if (!tempoUsable(map) || !finite(seconds)) return kNaN;
    // Invert the (strictly increasing) analytic integral by bisection to
    // machine precision; bracket from the extreme BPMs in the map.
    double loBpm = kInf, hiBpm = 0;
    for (auto& p : map) { loBpm = std::min(loBpm, p.bpm); hiBpm = std::max(hiBpm, p.bpm); }
    double span = std::abs(seconds) * hiBpm / 60.0 + 1.0;
    double lo = seconds >= 0 ? 0.0 : -span;
    double hi = seconds >= 0 ? span : 0.0;
    (void)loBpm;
    for (int i = 0; i < 100; ++i) {
        double mid = 0.5 * (lo + hi);
        if (beatToSeconds(map, mid) < seconds) lo = mid; else hi = mid;
    }
    return 0.5 * (lo + hi);
}
double swingOffsetBeats(long long slot, int subdivision, double swing01) noexcept {
    if (subdivision <= 0 || !finite(swing01)) return 0;
    long long odd = ((slot % 2) + 2) % 2;
    if (!odd) return 0;
    return clamp01(swing01) * (1.0 / subdivision) / 3.0;
}
double swingQuantize(double beat, int subdivision, double swing01) noexcept {
    if (subdivision <= 0 || !finite(beat)) return beat;
    long long slot = std::llround(beat * subdivision);
    return double(slot) / subdivision + swingOffsetBeats(slot, subdivision, swing01);
}
TapTempo15 tapTempo(std::span<const double> taps) {
    TapTempo15 out;
    if (taps.size() < 3) return out;
    std::vector<double> intervals;
    for (std::size_t i = 1; i < taps.size(); ++i) {
        double d = taps[i] - taps[i - 1];
        if (!finite(d) || d <= 0) return out;
        intervals.push_back(d);
    }
    std::vector<double> sorted = intervals;
    std::sort(sorted.begin(), sorted.end());
    double median = sorted.size() % 2 ? sorted[sorted.size() / 2]
                                      : 0.5 * (sorted[sorted.size() / 2 - 1] +
                                               sorted[sorted.size() / 2]);
    std::vector<double> kept;
    for (double d : intervals)
        if (std::abs(d - median) <= 0.25 * median) kept.push_back(d);
    if (kept.size() < 2) return out;
    double mean = std::accumulate(kept.begin(), kept.end(), 0.0) / kept.size();
    double var = 0;
    for (double d : kept) var += (d - mean) * (d - mean);
    double cv = std::sqrt(var / kept.size()) / mean;
    out.bpm = 60.0 / mean;
    if (out.bpm < 20 || out.bpm > 400) return TapTempo15{};
    out.ok = true;
    out.usedTaps = int(kept.size());
    out.confidence = clamp01(double(kept.size()) / intervals.size() *
                             (1.0 - std::min(1.0, cv * 4)));
    return out;
}

BeatTracker15::BeatTracker15(const BeatTrackerConfig15& cfg) : cfg_(cfg) {
    cfg_.minBpm = std::clamp(finite(cfg.minBpm) ? cfg.minBpm : 30.0, 10.0, 400.0);
    cfg_.maxBpm = std::clamp(finite(cfg.maxBpm) ? cfg.maxBpm : 300.0,
                             cfg_.minBpm + 1, 600.0);
    double bpm = std::clamp(finite(cfg.initialBpm) ? cfg.initialBpm : 120.0,
                            cfg_.minBpm, cfg_.maxBpm);
    period_ = 60.0 / bpm;
    cfg_.phaseGain = clamp01(finite(cfg.phaseGain) ? cfg.phaseGain : 0.35);
    cfg_.periodGain = clamp01(finite(cfg.periodGain) ? cfg.periodGain : 0.12);
}
void BeatTracker15::reset() noexcept {
    period_ = 60.0 / std::clamp(cfg_.initialBpm, cfg_.minBpm, cfg_.maxBpm);
    anchor_ = 0; confidence_ = 0; onsets_ = 0; outliers_ = 0; anchored_ = false;
    lastBeatIndex_ = 0;
}
BeatUpdate15 BeatTracker15::update(double onsetSec) {
    BeatUpdate15 u;
    u.bpm = bpm(); u.confidence = confidence_;
    if (!finite(onsetSec)) { ++outliers_; return u; }
    if (!anchored_) {
        anchored_ = true; anchor_ = onsetSec; onsets_ = 1;
        lastBeatIndex_ = 0;
        u.accepted = true; u.bpm = bpm();
        return u;
    }
    // anchor_ is the (smoothed) time of beat lastBeatIndex_.
    long long beats = std::llround((onsetSec - anchor_) / period_);
    if (beats < 1) { ++outliers_; return u; }
    double predicted = anchor_ + double(beats) * period_;
    double errSec = onsetSec - predicted;
    double phaseErr = errSec / period_;
    u.phaseErrorBeats = phaseErr;
    if (std::abs(phaseErr) > 0.35) { ++outliers_; return u; }
    // Period from the measured interval (stable), phase from the error.
    double measuredPeriod = (onsetSec - anchor_) / double(beats);
    period_ += cfg_.periodGain * (measuredPeriod - period_);
    period_ = std::clamp(period_, 60.0 / cfg_.maxBpm, 60.0 / cfg_.minBpm);
    anchor_ = predicted + cfg_.phaseGain * errSec;
    lastBeatIndex_ += beats;
    double agree = clamp01(1.0 - std::abs(phaseErr) / 0.5);
    confidence_ += 0.25 * (agree - confidence_);
    ++onsets_;
    u.accepted = true; u.bpm = bpm(); u.confidence = confidence_;
    u.locked = confidence_ > 0.75 && onsets_ >= 8;
    return u;
}
double BeatTracker15::beatAt(double sec) const noexcept {
    if (!anchored_ || !finite(sec)) return kNaN;
    return double(lastBeatIndex_) + (sec - anchor_) / period_;
}
double BeatTracker15::nextBeatSec(double sec) const noexcept {
    double b = beatAt(sec);
    if (!finite(b)) return kNaN;
    long long next = (long long)std::floor(b) + 1;
    return anchor_ + double(next - lastBeatIndex_) * period_;
}

std::vector<Issue> validateBeatPulseConfig(const BeatPulseConfig15& cfg) {
    auto issues = validateTempoMap(cfg.tempo);
    if (!finite(cfg.decayBeats) || cfg.decayBeats <= 0.01 || cfg.decayBeats > 8)
        err(issues, "decayBeats out of range");
    if (!finite(cfg.spreadBeats) || std::abs(cfg.spreadBeats) > 64)
        err(issues, "spreadBeats out of range");
    if (cfg.subdivision < 1 || cfg.subdivision > 16)
        err(issues, "subdivision out of range 1..16");
    if (!finite(cfg.swing01) || cfg.swing01 < 0 || cfg.swing01 > 1)
        err(issues, "swing01 out of range");
    return issues;
}
BakeResult15 renderBeatPulseBake(int fixtureCount, int frames, double fps,
                                 const BeatPulseConfig15& cfg) {
    BakeResult15 r;
    r.issues = validateBeatPulseConfig(cfg);
    if (fixtureCount <= 0) err(r.issues, "fixtureCount must be positive");
    framesOk(frames, fps, r.issues);
    for (auto& i : r.issues) if (i.error) return r;
    std::vector<AttributeId> attrs{cfg.attribute};
    if (cfg.colorize) { attrs.push_back(attr::Red); attrs.push_back(attr::Green); attrs.push_back(attr::Blue); }
    BakeBuilder bb(fixtureCount, frames, fps, attrs);
    Palette13 pal = paletteOr(cfg.palette, "Sunset");
    for (int f = 0; f < frames; ++f) {
        double beat = secondsToBeat(cfg.tempo, f / fps);
        for (int i = 0; i < fixtureCount; ++i) {
            double spread = fixtureCount > 1
                ? cfg.spreadBeats * double(i) / (fixtureCount - 1) : 0;
            double pos = beat + spread;
            long long slot = (long long)std::floor(pos * cfg.subdivision);
            double bestStart = -kInf;
            for (long long s = slot - 1; s <= slot + 1; ++s) {
                double start = double(s) / cfg.subdivision +
                               swingOffsetBeats(s, cfg.subdivision, cfg.swing01);
                if (start <= pos && start > bestStart) bestStart = start;
            }
            double since = pos - bestStart;
            double v = std::exp(-since / cfg.decayBeats);
            bb.set(f, i, cfg.attribute, clamp01(v));
            if (cfg.colorize) colorizeCell(bb, f, i, pal, v);
        }
    }
    r.ok = true;
    r.baked = bb.finish();
    return r;
}
std::vector<std::pair<std::string, BeatPulseConfig15>> factoryBeatPulsePresets() {
    std::vector<std::pair<std::string, BeatPulseConfig15>> out;
    BeatPulseConfig15 c;
    c.tempo = {{0, 124}}; c.decayBeats = 0.4;
    out.emplace_back("Four Floor", c);
    c = BeatPulseConfig15{}; c.tempo = {{0, 100}}; c.subdivision = 2;
    c.swing01 = 0.7; c.decayBeats = 0.3; c.spreadBeats = 0.5; c.colorize = true;
    out.emplace_back("Swung Groove", c);
    c = BeatPulseConfig15{}; c.tempo = {{0, 140}}; c.subdivision = 2;
    c.decayBeats = 0.22;
    out.emplace_back("Double Time", c);
    c = BeatPulseConfig15{}; c.tempo = {{0, 80}, {32, 96}};
    c.decayBeats = 0.9; c.spreadBeats = 2.0; c.colorize = true;
    out.emplace_back("Slow Wave Spread", c);
    c = BeatPulseConfig15{}; c.tempo = {{0, 132}}; c.subdivision = 4;
    c.decayBeats = 0.16;
    out.emplace_back("Techno Drive", c);
    return out;
}
bool beatPulsePresetByName(std::string_view name, BeatPulseConfig15& out) {
    for (auto& [n, c] : factoryBeatPulsePresets())
        if (n == name) { out = c; return true; }
    return false;
}

// -------------------------------------------------------- cellular automata
std::string_view caKindName(CaKind15 k) noexcept {
    switch (k) {
        case CaKind15::Elementary: return "elementary";
        case CaKind15::Life: return "life";
        case CaKind15::BriansBrain: return "brians-brain";
    }
    return "life";
}
bool caKindFromName(std::string_view name, CaKind15& out) noexcept {
    if (name == "elementary") { out = CaKind15::Elementary; return true; }
    if (name == "life") { out = CaKind15::Life; return true; }
    if (name == "brians-brain") { out = CaKind15::BriansBrain; return true; }
    return false;
}
std::string_view caSeedName(CaSeed15 s) noexcept {
    switch (s) {
        case CaSeed15::Random: return "random";
        case CaSeed15::Single: return "single";
        case CaSeed15::Glider: return "glider";
        case CaSeed15::Symmetric: return "symmetric";
    }
    return "random";
}
bool caSeedFromName(std::string_view name, CaSeed15& out) noexcept {
    if (name == "random") { out = CaSeed15::Random; return true; }
    if (name == "single") { out = CaSeed15::Single; return true; }
    if (name == "glider") { out = CaSeed15::Glider; return true; }
    if (name == "symmetric") { out = CaSeed15::Symmetric; return true; }
    return false;
}
std::vector<Issue> validateCaConfig(const CaConfig15& cfg) {
    std::vector<Issue> issues;
    if (cfg.width < 1 || cfg.width > kMaxCaWidth15) err(issues, "width out of range");
    if (cfg.kind != CaKind15::Elementary &&
        (cfg.height < 1 || cfg.height > kMaxGridSide15 ||
         cfg.width > kMaxGridSide15))
        err(issues, "2D grid side out of range");
    if (cfg.rule < 0 || cfg.rule > 255) err(issues, "rule out of range 0..255");
    if (!finite(cfg.density) || cfg.density < 0 || cfg.density > 1)
        err(issues, "density out of range");
    if (!finite(cfg.ghostDecay) || cfg.ghostDecay < 0 || cfg.ghostDecay >= 1)
        err(issues, "ghostDecay out of range [0,1)");
    if (cfg.stepsPerFrame < 1 || cfg.stepsPerFrame > 240)
        err(issues, "stepsPerFrame out of range");
    return issues;
}
namespace {
void seedCa(Cellular15& ca, const CaConfig15& cfg);
} // namespace
int Cellular15::population() const noexcept {
    int n = 0;
    for (auto s : cur_) if (s == 1) ++n;
    return n;
}
int Cellular15::cell(int x, int y) const noexcept {
    if (!valid()) return 0;
    if (cfg_.kind == CaKind15::Elementary) y = 0;
    if (x < 0 || x >= w_ || y < 0 || y >= h_) return 0;
    return cur_[std::size_t(y) * w_ + x];
}
double Cellular15::glow(int x, int y) const noexcept {
    if (!valid()) return 0;
    if (cfg_.kind == CaKind15::Elementary) y = 0;
    if (x < 0 || x >= w_ || y < 0 || y >= h_) return 0;
    return glow_[std::size_t(y) * w_ + x];
}
void Cellular15::setCell(int x, int y, int state) noexcept {
    if (!valid()) return;
    if (cfg_.kind == CaKind15::Elementary) y = 0;
    if (x < 0 || x >= w_ || y < 0 || y >= h_) return;
    std::size_t i = std::size_t(y) * w_ + x;
    cur_[i] = std::uint8_t(std::clamp(state, 0, 2));
    glow_[i] = state == 1 ? 1.0f : (state == 2 ? 0.45f : 0.0f);
}
void Cellular15::clear() noexcept {
    std::fill(cur_.begin(), cur_.end(), 0);
    std::fill(glow_.begin(), glow_.end(), 0.0f);
    gen_ = 0;
}
void Cellular15::reseed(const CaConfig15& cfg) {
    cfg_ = cfg;
    seedCa(*this, cfg);
    gen_ = 0;
}
namespace {
void seedCa(Cellular15& ca, const CaConfig15& cfg) {
    ca.clear();
    std::uint64_t rng = cfg.seed * 0x9e3779b97f4a7c15ull + 0x1234567ull;
    int w = ca.width(), h = ca.height();
    switch (cfg.seedMode) {
        case CaSeed15::Random:
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                    if (rand01(rng) < cfg.density) ca.setCell(x, y, 1);
            break;
        case CaSeed15::Symmetric:
            for (int y = 0; y < h; ++y)
                for (int x = 0; x <= w / 2; ++x)
                    if (rand01(rng) < cfg.density) {
                        ca.setCell(x, y, 1);
                        ca.setCell(w - 1 - x, y, 1);
                    }
            break;
        case CaSeed15::Single:
            ca.setCell(w / 2, h / 2, 1);
            break;
        case CaSeed15::Glider: {
            if (cfg.kind == CaKind15::Elementary) { ca.setCell(w / 2, 0, 1); break; }
            const int gx = 2, gy = 2;
            const int cells[5][2] = {{1,0},{2,1},{0,2},{1,2},{2,2}};
            for (auto& c : cells)
                if (gx + c[0] < w && gy + c[1] < h) ca.setCell(gx + c[0], gy + c[1], 1);
            break;
        }
    }
}
} // namespace
void Cellular15::step() noexcept {
    if (!valid()) return;
    auto at = [&](int x, int y) -> int {
        if (cfg_.wrap) {
            x = ((x % w_) + w_) % w_;
            y = ((y % h_) + h_) % h_;
        } else if (x < 0 || x >= w_ || y < 0 || y >= h_) return 0;
        return cur_[std::size_t(y) * w_ + x];
    };
    if (cfg_.kind == CaKind15::Elementary) {
        for (int x = 0; x < w_; ++x) {
            int idx = (at(x - 1, 0) << 2) | (at(x, 0) << 1) | at(x + 1, 0);
            nxt_[x] = std::uint8_t((cfg_.rule >> idx) & 1);
        }
    } else {
        // Row-pointer fast path: no per-cell modulo. Wrap only affects
        // which rows/columns the border cells read.
        for (int y = 0; y < h_; ++y) {
            int ym = cfg_.wrap ? (y + h_ - 1) % h_ : y - 1;
            int yp = cfg_.wrap ? (y + 1) % h_ : y + 1;
            const std::uint8_t* rowM = ym >= 0 ? &cur_[std::size_t(ym) * w_] : nullptr;
            const std::uint8_t* rowC = &cur_[std::size_t(y) * w_];
            const std::uint8_t* rowP = yp < h_ ? &cur_[std::size_t(yp) * w_] : nullptr;
            std::uint8_t* out = &nxt_[std::size_t(y) * w_];
            for (int x = 0; x < w_; ++x) {
                int xm = cfg_.wrap ? (x + w_ - 1) % w_ : x - 1;
                int xp = cfg_.wrap ? (x + 1) % w_ : x + 1;
                int firing = 0;
                if (rowM) {
                    if (xm >= 0) firing += rowM[xm] == 1;
                    firing += rowM[x] == 1;
                    if (xp < w_) firing += rowM[xp] == 1;
                }
                if (xm >= 0) firing += rowC[xm] == 1;
                if (xp < w_) firing += rowC[xp] == 1;
                if (rowP) {
                    if (xm >= 0) firing += rowP[xm] == 1;
                    firing += rowP[x] == 1;
                    if (xp < w_) firing += rowP[xp] == 1;
                }
                int s = rowC[x];
                int next = 0;
                if (cfg_.kind == CaKind15::Life)
                    next = (s == 1) ? (firing == 2 || firing == 3)
                                    : (firing == 3);
                else
                    next = (s == 1) ? 2 : (s == 2) ? 0 : (firing == 2 ? 1 : 0);
                out[x] = std::uint8_t(next);
            }
        }
    }
    cur_.swap(nxt_);
    float decay = float(cfg_.ghostDecay);
    for (std::size_t i = 0; i < cur_.size(); ++i) {
        if (cur_[i] == 1) glow_[i] = 1.0f;
        else if (cur_[i] == 2) glow_[i] = std::max(glow_[i] * decay, 0.45f);
        else glow_[i] *= decay;
    }
    ++gen_;
}
CaResult15 cookCa(const CaConfig15& cfg) {
    CaResult15 r;
    r.issues = validateCaConfig(cfg);
    for (auto& i : r.issues) if (i.error) return r;
    r.ca.cfg_ = cfg;
    r.ca.w_ = cfg.width;
    r.ca.h_ = cfg.kind == CaKind15::Elementary ? 1 : cfg.height;
    std::size_t n = std::size_t(r.ca.w_) * r.ca.h_;
    r.ca.cur_.assign(n, 0);
    r.ca.nxt_.assign(n, 0);
    r.ca.glow_.assign(n, 0.0f);
    seedCa(r.ca, cfg);
    r.ok = true;
    return r;
}
BakeResult15 renderCaBake(const Layout13& layout, int frames, double fps,
                          const CaConfig15& cfg) {
    BakeResult15 r;
    auto cooked = cookCa(cfg);
    r.issues = cooked.issues;
    if (layout.empty()) err(r.issues, "layout is empty");
    framesOk(frames, fps, r.issues);
    for (auto& i : r.issues) if (i.error) return r;
    Cellular15 ca = std::move(cooked.ca);
    std::vector<AttributeId> attrs{cfg.attribute};
    if (cfg.colorize) { attrs.push_back(attr::Red); attrs.push_back(attr::Green); attrs.push_back(attr::Blue); }
    BakeBuilder bb(int(layout.size()), frames, fps, attrs);
    Palette13 pal = paletteOr(cfg.palette, "Neon");
    Bounds b = layoutBounds(layout);
    for (int f = 0; f < frames; ++f) {
        for (int i = 0; i < int(layout.size()); ++i) {
            double v;
            if (cfg.kind == CaKind15::Elementary) {
                v = ca.glow(i % ca.width(), 0);
            } else {
                double u = norm01(layout[i].pos.x, b.mn.x, b.mx.x);
                double vv = norm01(layout[i].pos.y, b.mn.y, b.mx.y);
                int cx = std::min(ca.width() - 1, int(u * ca.width()));
                int cy = ca.height() - 1 -
                         std::min(ca.height() - 1, int(vv * ca.height()));
                v = ca.glow(cx, cy);
            }
            bb.set(f, i, cfg.attribute, clamp01(v));
            if (cfg.colorize) colorizeCell(bb, f, i, pal, v);
        }
        for (int s = 0; s < cfg.stepsPerFrame; ++s) ca.step();
    }
    r.ok = true;
    r.baked = bb.finish();
    return r;
}
std::vector<std::pair<std::string, CaConfig15>> factoryCaPresets() {
    std::vector<std::pair<std::string, CaConfig15>> out;
    CaConfig15 c;
    c.kind = CaKind15::Elementary; c.rule = 30; c.width = 128;
    c.seedMode = CaSeed15::Single; c.ghostDecay = 0.7;
    out.emplace_back("Rule 30 Chaos", c);
    c.rule = 90; out.emplace_back("Sierpinski 90", c);
    c.rule = 110; c.seedMode = CaSeed15::Random; c.density = 0.4;
    out.emplace_back("Rule 110", c);
    c = CaConfig15{}; c.kind = CaKind15::Life; c.width = 72; c.height = 40;
    c.density = 0.22; c.colorize = true;
    out.emplace_back("Life Sea", c);
    c.seedMode = CaSeed15::Glider; c.width = 48; c.height = 32; c.wrap = true;
    out.emplace_back("Glider", c);
    c = CaConfig15{}; c.kind = CaKind15::BriansBrain; c.width = 72;
    c.height = 40; c.density = 0.3; c.colorize = true; c.stepsPerFrame = 2;
    out.emplace_back("Brian's Brain Sparks", c);
    return out;
}
bool caPresetByName(std::string_view name, CaConfig15& out) {
    for (auto& [n, c] : factoryCaPresets())
        if (n == name) { out = c; return true; }
    return false;
}

// ------------------------------------------------------- reaction-diffusion
std::vector<Issue> validateGrayScottConfig(const GrayScottConfig15& cfg) {
    std::vector<Issue> issues;
    if (cfg.width < 4 || cfg.width > kMaxGridSide15 ||
        cfg.height < 4 || cfg.height > kMaxGridSide15)
        err(issues, "grid side out of range");
    if (!finite(cfg.feed) || cfg.feed < 0 || cfg.feed > 0.1)
        err(issues, "feed out of range");
    if (!finite(cfg.kill) || cfg.kill < 0 || cfg.kill > 0.1)
        err(issues, "kill out of range");
    if (!finite(cfg.du) || !finite(cfg.dv) || !finite(cfg.dt) ||
        cfg.du <= 0 || cfg.dv <= 0 || cfg.dt <= 0)
        err(issues, "diffusion/dt must be positive");
    else if (cfg.dt * std::max(cfg.du, cfg.dv) > 0.25)
        err(issues, "unstable: dt*max(du,dv) must be <= 0.25");
    if (cfg.spots < 0 || cfg.spots > 4096) err(issues, "spots out of range");
    if (!finite(cfg.spotRadius) || cfg.spotRadius <= 0 || cfg.spotRadius > 64)
        err(issues, "spotRadius out of range");
    if (cfg.stepsPerFrame < 1 || cfg.stepsPerFrame > 2000)
        err(issues, "stepsPerFrame out of range");
    if (!finite(cfg.gain) || cfg.gain <= 0) err(issues, "gain must be positive");
    return issues;
}
double GrayScott15::meanB() const noexcept {
    if (v_.empty()) return 0;
    double s = 0;
    for (float v : v_) s += v;
    return s / double(v_.size());
}
double GrayScott15::maxB() const noexcept {
    double m = 0;
    for (float v : v_) m = std::max(m, double(v));
    return m;
}
double GrayScott15::sampleB(double u, double v) const noexcept {
    if (!valid() || !finite(u) || !finite(v)) return 0;
    double x = clamp01(u) * (w_ - 1), y = clamp01(v) * (h_ - 1);
    int x0 = int(x), y0 = int(y);
    int x1 = std::min(w_ - 1, x0 + 1), y1 = std::min(h_ - 1, y0 + 1);
    double fx = x - x0, fy = y - y0;
    auto at = [&](int cx, int cy) { return double(v_[std::size_t(cy) * w_ + cx]); };
    return (at(x0, y0) * (1 - fx) + at(x1, y0) * fx) * (1 - fy) +
           (at(x0, y1) * (1 - fx) + at(x1, y1) * fx) * fy;
}
void GrayScott15::step() noexcept {
    if (!valid()) return;
    const float du = float(cfg_.du), dv = float(cfg_.dv), dt = float(cfg_.dt);
    const float feed = float(cfg_.feed), fk = float(cfg_.feed + cfg_.kill);
    auto idx = [&](int x, int y) {
        if (cfg_.wrap) {
            x = ((x % w_) + w_) % w_;
            y = ((y % h_) + h_) % h_;
        } else {
            x = std::clamp(x, 0, w_ - 1);
            y = std::clamp(y, 0, h_ - 1);
        }
        return std::size_t(y) * w_ + x;
    };
    for (int y = 0; y < h_; ++y)
        for (int x = 0; x < w_; ++x) {
            std::size_t i = std::size_t(y) * w_ + x;
            float u = u_[i], v = v_[i];
            float lapU = u_[idx(x-1,y)] + u_[idx(x+1,y)] + u_[idx(x,y-1)] +
                         u_[idx(x,y+1)] - 4 * u;
            float lapV = v_[idx(x-1,y)] + v_[idx(x+1,y)] + v_[idx(x,y-1)] +
                         v_[idx(x,y+1)] - 4 * v;
            float react = u * v * v;
            un_[i] = std::clamp(u + dt * (du * lapU - react + feed * (1 - u)),
                                0.0f, 1.0f);
            vn_[i] = std::clamp(v + dt * (dv * lapV + react - fk * v),
                                0.0f, 1.0f);
        }
    u_.swap(un_);
    v_.swap(vn_);
    ++steps_;
}
void GrayScott15::stepN(int n) noexcept {
    for (int i = 0; i < n; ++i) step();
}
GrayScottResult15 cookGrayScott(const GrayScottConfig15& cfg) {
    GrayScottResult15 r;
    r.issues = validateGrayScottConfig(cfg);
    for (auto& i : r.issues) if (i.error) return r;
    r.sim.cfg_ = cfg;
    r.sim.w_ = cfg.width;
    r.sim.h_ = cfg.height;
    std::size_t n = std::size_t(cfg.width) * cfg.height;
    r.sim.u_.assign(n, 1.0f);
    r.sim.v_.assign(n, 0.0f);
    r.sim.un_.assign(n, 0.0f);
    r.sim.vn_.assign(n, 0.0f);
    std::uint64_t rng = cfg.seed * 0x9e3779b97f4a7c15ull + 0xabcdefull;
    for (int s = 0; s < cfg.spots; ++s) {
        double cx = rand01(rng) * cfg.width, cy = rand01(rng) * cfg.height;
        int rad = int(std::ceil(cfg.spotRadius));
        for (int y = int(cy) - rad; y <= int(cy) + rad; ++y)
            for (int x = int(cx) - rad; x <= int(cx) + rad; ++x) {
                double d = std::hypot(x - cx, y - cy);
                if (d > cfg.spotRadius) continue;
                int wx = cfg.wrap ? ((x % cfg.width) + cfg.width) % cfg.width : x;
                int wy = cfg.wrap ? ((y % cfg.height) + cfg.height) % cfg.height : y;
                if (wx < 0 || wx >= cfg.width || wy < 0 || wy >= cfg.height) continue;
                std::size_t i = std::size_t(wy) * cfg.width + wx;
                r.sim.u_[i] = 0.5f;
                r.sim.v_[i] = 0.25f;
            }
    }
    r.ok = true;
    return r;
}
BakeResult15 renderGrayScottBake(const Layout13& layout, int frames, double fps,
                                 const GrayScottConfig15& cfg) {
    BakeResult15 r;
    auto cooked = cookGrayScott(cfg);
    r.issues = cooked.issues;
    if (layout.empty()) err(r.issues, "layout is empty");
    framesOk(frames, fps, r.issues);
    for (auto& i : r.issues) if (i.error) return r;
    GrayScott15 sim = std::move(cooked.sim);
    sim.stepN(cfg.stepsPerFrame * 4);  // warm-up: pattern exists at frame 0
    std::vector<AttributeId> attrs{cfg.attribute};
    if (cfg.colorize) { attrs.push_back(attr::Red); attrs.push_back(attr::Green); attrs.push_back(attr::Blue); }
    BakeBuilder bb(int(layout.size()), frames, fps, attrs);
    Palette13 pal = paletteOr(cfg.palette, "Ultraviolet");
    Bounds b = layoutBounds(layout);
    for (int f = 0; f < frames; ++f) {
        for (int i = 0; i < int(layout.size()); ++i) {
            double u = norm01(layout[i].pos.x, b.mn.x, b.mx.x);
            double v = norm01(layout[i].pos.y, b.mn.y, b.mx.y);
            double value = clamp01(sim.sampleB(u, v) * cfg.gain);
            bb.set(f, i, cfg.attribute, value);
            if (cfg.colorize) colorizeCell(bb, f, i, pal, value);
        }
        sim.stepN(cfg.stepsPerFrame);
    }
    r.ok = true;
    r.baked = bb.finish();
    return r;
}
std::vector<std::pair<std::string, GrayScottConfig15>> factoryGrayScottPresets() {
    std::vector<std::pair<std::string, GrayScottConfig15>> out;
    GrayScottConfig15 c;
    out.emplace_back("Coral Growth", c);  // F .0545 k .062
    c.feed = 0.0367; c.kill = 0.0649; c.spots = 6;
    out.emplace_back("Mitosis", c);
    c.feed = 0.029; c.kill = 0.057; c.spots = 16;
    out.emplace_back("Maze", c);
    c.feed = 0.058; c.kill = 0.065; c.spots = 8;
    out.emplace_back("Worms", c);
    c.feed = 0.03; c.kill = 0.062; c.spots = 20; c.spotRadius = 2.0;
    out.emplace_back("Spots", c);
    c.feed = 0.039; c.kill = 0.058; c.spots = 10;
    out.emplace_back("Holes", c);
    return out;
}
bool grayScottPresetByName(std::string_view name, GrayScottConfig15& out) {
    for (auto& [n, c] : factoryGrayScottPresets())
        if (n == name) { out = c; return true; }
    return false;
}

// ------------------------------------------------------------------- boids
std::vector<Issue> validateBoidsConfig(const BoidsConfig15& cfg) {
    std::vector<Issue> issues;
    if (cfg.count < 1 || cfg.count > kMaxBoids15) err(issues, "count out of range");
    if (!finite3(cfg.boundsMin) || !finite3(cfg.boundsMax) ||
        cfg.boundsMax.x <= cfg.boundsMin.x || cfg.boundsMax.y <= cfg.boundsMin.y ||
        cfg.boundsMax.z <= cfg.boundsMin.z)
        err(issues, "bounds invalid");
    if (!finite(cfg.separationRadius) || cfg.separationRadius <= 0 ||
        !finite(cfg.neighbourRadius) || cfg.neighbourRadius < cfg.separationRadius)
        err(issues, "radii invalid");
    for (double w : {cfg.wSeparation, cfg.wAlignment, cfg.wCohesion,
                     cfg.wAttractor, cfg.wFlow, cfg.boundsWeight})
        if (!finite(w) || w < 0) err(issues, "weights must be finite and >= 0");
    if (!finite(cfg.maxSpeed) || cfg.maxSpeed <= 0 ||
        !finite(cfg.minSpeed) || cfg.minSpeed < 0 ||
        cfg.minSpeed > cfg.maxSpeed)
        err(issues, "speeds invalid");
    if (!finite(cfg.maxForce) || cfg.maxForce <= 0) err(issues, "maxForce invalid");
    if (!finite3(cfg.attractor) || !finite3(cfg.flow)) err(issues, "vectors not finite");
    if (!finite(cfg.orbitRadius) || cfg.orbitRadius < 0 ||
        !finite(cfg.orbitHz) || cfg.orbitHz < 0)
        err(issues, "orbit invalid");
    return issues;
}
Vec3 Boids15::centroid() const noexcept {
    if (pos_.empty()) return {};
    Vec3 s{};
    for (auto& p : pos_) s = s + p;
    return s * (1.0 / double(pos_.size()));
}
double Boids15::meanSpeed() const noexcept {
    if (vel_.empty()) return 0;
    double s = 0;
    for (auto& v : vel_) s += fx13::length13(v);
    return s / double(vel_.size());
}
double Boids15::polarization() const noexcept {
    if (vel_.empty()) return 0;
    Vec3 s{};
    for (auto& v : vel_) s = s + fx13::normalize13(v);
    return fx13::length13(s) / double(vel_.size());
}
void Boids15::step(double dt) noexcept {
    if (!valid() || !finite(dt) || dt <= 0) return;
    int sub = std::max(1, int(std::ceil(dt / 0.033)));
    double h = dt / sub;
    const BoidsConfig15& c = cfg_;
    for (int s = 0; s < sub; ++s) {
        Vec3 att = c.attractor;
        if (c.orbitRadius > 0) {
            double a = 2 * kPi * c.orbitHz * t_;
            att.x += std::cos(a) * c.orbitRadius;
            att.z += std::sin(a) * c.orbitRadius;
        }
        int n = count();
        for (int i = 0; i < n; ++i) {
            Vec3 sep{}, ali{}, coh{};
            int neighbours = 0;
            for (int j = 0; j < n; ++j) {
                if (j == i) continue;
                Vec3 d = pos_[i] - pos_[j];
                double d2 = dot(d, d);
                if (d2 > c.neighbourRadius * c.neighbourRadius) continue;
                ++neighbours;
                ali = ali + vel_[j];
                coh = coh + pos_[j];
                if (d2 < c.separationRadius * c.separationRadius && d2 > 1e-12)
                    sep = sep + d * (1.0 / d2);
            }
            Vec3 acc{};
            auto steer = [&](Vec3 desiredDir, double w) {
                Vec3 desired = fx13::normalize13(desiredDir) * c.maxSpeed;
                acc = acc + (desired - vel_[i]) * w;
            };
            if (fx13::length13(sep) > 1e-9) steer(sep, c.wSeparation);
            if (neighbours > 0) {
                steer(ali, c.wAlignment);
                Vec3 centre = coh * (1.0 / neighbours);
                if (fx13::length13(centre - pos_[i]) > 1e-9)
                    steer(centre - pos_[i], c.wCohesion);
            }
            if (c.wAttractor > 0) {
                Vec3 to = att - pos_[i];
                double dist = fx13::length13(to);
                if (dist > 0.4) steer(to, c.wAttractor * std::min(1.0, dist / 3.0));
            }
            if (c.wFlow > 0) acc = acc + (c.flow - vel_[i]) * c.wFlow;
            const double margin = 0.6;
            if (pos_[i].x < c.boundsMin.x + margin)
                acc.x += c.boundsWeight * (c.boundsMin.x + margin - pos_[i].x);
            if (pos_[i].x > c.boundsMax.x - margin)
                acc.x -= c.boundsWeight * (pos_[i].x - (c.boundsMax.x - margin));
            if (pos_[i].y < c.boundsMin.y + margin)
                acc.y += c.boundsWeight * (c.boundsMin.y + margin - pos_[i].y);
            if (pos_[i].y > c.boundsMax.y - margin)
                acc.y -= c.boundsWeight * (pos_[i].y - (c.boundsMax.y - margin));
            if (pos_[i].z < c.boundsMin.z + margin)
                acc.z += c.boundsWeight * (c.boundsMin.z + margin - pos_[i].z);
            if (pos_[i].z > c.boundsMax.z - margin)
                acc.z -= c.boundsWeight * (pos_[i].z - (c.boundsMax.z - margin));
            double aLen = fx13::length13(acc);
            if (aLen > c.maxForce) acc = acc * (c.maxForce / aLen);
            acc_[i] = acc;
        }
        for (int i = 0; i < n; ++i) {
            vel_[i] = vel_[i] + acc_[i] * h;
            double speed = fx13::length13(vel_[i]);
            if (speed > c.maxSpeed) vel_[i] = vel_[i] * (c.maxSpeed / speed);
            else if (speed < c.minSpeed) {
                if (speed > 1e-9) vel_[i] = vel_[i] * (c.minSpeed / speed);
                else vel_[i] = {c.minSpeed, 0, 0};
            }
            pos_[i] = pos_[i] + vel_[i] * h;
            // Hard clamp: the flock never leaves the stage volume.
            if (pos_[i].x < c.boundsMin.x) { pos_[i].x = c.boundsMin.x; vel_[i].x = std::abs(vel_[i].x) * 0.5; }
            if (pos_[i].x > c.boundsMax.x) { pos_[i].x = c.boundsMax.x; vel_[i].x = -std::abs(vel_[i].x) * 0.5; }
            if (pos_[i].y < c.boundsMin.y) { pos_[i].y = c.boundsMin.y; vel_[i].y = std::abs(vel_[i].y) * 0.5; }
            if (pos_[i].y > c.boundsMax.y) { pos_[i].y = c.boundsMax.y; vel_[i].y = -std::abs(vel_[i].y) * 0.5; }
            if (pos_[i].z < c.boundsMin.z) { pos_[i].z = c.boundsMin.z; vel_[i].z = std::abs(vel_[i].z) * 0.5; }
            if (pos_[i].z > c.boundsMax.z) { pos_[i].z = c.boundsMax.z; vel_[i].z = -std::abs(vel_[i].z) * 0.5; }
        }
        t_ += h;
    }
}
BoidsResult15 cookBoids(const BoidsConfig15& cfg) {
    BoidsResult15 r;
    r.issues = validateBoidsConfig(cfg);
    for (auto& i : r.issues) if (i.error) return r;
    r.flock.cfg_ = cfg;
    r.flock.pos_.resize(cfg.count);
    r.flock.vel_.resize(cfg.count);
    r.flock.acc_.assign(cfg.count, {});
    std::uint64_t rng = cfg.seed * 0x9e3779b97f4a7c15ull + 0x777ull;
    double speed = 0.5 * (cfg.minSpeed + cfg.maxSpeed);
    for (int i = 0; i < cfg.count; ++i) {
        r.flock.pos_[i] = {
            cfg.boundsMin.x + rand01(rng) * (cfg.boundsMax.x - cfg.boundsMin.x),
            cfg.boundsMin.y + rand01(rng) * (cfg.boundsMax.y - cfg.boundsMin.y),
            cfg.boundsMin.z + rand01(rng) * (cfg.boundsMax.z - cfg.boundsMin.z)};
        Vec3 dir{rand01(rng) * 2 - 1, (rand01(rng) * 2 - 1) * 0.4,
                 rand01(rng) * 2 - 1};
        if (fx13::length13(dir) < 1e-6) dir = {1, 0, 0};
        r.flock.vel_[i] = fx13::normalize13(dir) * speed;
    }
    r.ok = true;
    return r;
}
BakeResult15 renderBoidAimBake(const Layout13& layout, int frames, double fps,
                               const BoidAimConfig15& cfg) {
    BakeResult15 r;
    auto cooked = cookBoids(cfg.flock);
    r.issues = cooked.issues;
    if (layout.empty()) err(r.issues, "layout is empty");
    if (!finite(cfg.falloffNearM) || !finite(cfg.falloffFarM) ||
        cfg.falloffNearM < 0 || cfg.falloffFarM <= cfg.falloffNearM)
        err(r.issues, "falloff distances invalid");
    framesOk(frames, fps, r.issues);
    for (auto& i : r.issues) if (i.error) return r;
    Boids15 flock = std::move(cooked.flock);
    BakeBuilder bb(int(layout.size()), frames, fps,
                   {attr::Dimmer, attr::Pan, attr::Tilt});
    for (int f = 0; f < frames; ++f) {
        auto positions = flock.positions();
        for (int i = 0; i < int(layout.size()); ++i) {
            int best = 0;
            double bestD = kInf;
            for (int j = 0; j < flock.count(); ++j) {
                double d = fx13::distance13(layout[i].pos, positions[j]);
                if (d < bestD) { bestD = d; best = j; }
            }
            auto aim = fx13::aimAt(layout[i], positions[best]);
            double t = (bestD - cfg.falloffNearM) /
                       (cfg.falloffFarM - cfg.falloffNearM);
            bb.set(f, i, attr::Dimmer, 1.0 - smoothstep(t));
            bb.set(f, i, attr::Pan, aim.pan);
            bb.set(f, i, attr::Tilt, aim.tilt);
        }
        flock.step(1.0 / fps);
    }
    r.ok = true;
    r.baked = bb.finish();
    return r;
}
std::vector<std::pair<std::string, BoidsConfig15>> factoryBoidsPresets() {
    std::vector<std::pair<std::string, BoidsConfig15>> out;
    BoidsConfig15 c;
    out.emplace_back("Murmuration", c);
    c = BoidsConfig15{}; c.count = 64; c.wCohesion = 0.9; c.wAttractor = 0.6;
    c.orbitRadius = 2.5; c.orbitHz = 0.06;
    out.emplace_back("Swarm Orb", c);
    c = BoidsConfig15{}; c.boundsMin = {-10, 1, -2}; c.boundsMax = {10, 6, 2};
    c.flow = {2.2, 0, 0}; c.wFlow = 0.8; c.wAttractor = 0.05;
    out.emplace_back("River", c);
    c = BoidsConfig15{}; c.count = 128; c.wAlignment = 1.4; c.wCohesion = 0.8;
    c.orbitRadius = 4.0; c.orbitHz = 0.09; c.wAttractor = 0.5; c.maxSpeed = 4.2;
    out.emplace_back("Vortex", c);
    c = BoidsConfig15{}; c.wAlignment = 0.1; c.wCohesion = 0.1;
    c.wSeparation = 2.6; c.maxSpeed = 4.5; c.wAttractor = 0.15;
    out.emplace_back("Chaos Flock", c);
    return out;
}
bool boidsPresetByName(std::string_view name, BoidsConfig15& out) {
    for (auto& [n, c] : factoryBoidsPresets())
        if (n == name) { out = c; return true; }
    return false;
}

// ------------------------------------------------------------------ kalman
std::vector<Issue> validateKalmanConfig(const KalmanConfig15& cfg) {
    std::vector<Issue> issues;
    if (!finite(cfg.processNoise) || cfg.processNoise < 0)
        err(issues, "processNoise invalid");
    if (!finite(cfg.measurementNoise) || cfg.measurementNoise <= 0)
        err(issues, "measurementNoise must be positive");
    if (!finite(cfg.initialVariance) || cfg.initialVariance <= 0)
        err(issues, "initialVariance must be positive");
    return issues;
}
KalmanTracker15::KalmanTracker15(const KalmanConfig15& cfg) : cfg_(cfg) {
    if (!finite(cfg_.processNoise) || cfg_.processNoise < 0) cfg_.processNoise = 1.2;
    if (!finite(cfg_.measurementNoise) || cfg_.measurementNoise <= 0)
        cfg_.measurementNoise = 0.04;
    if (!finite(cfg_.initialVariance) || cfg_.initialVariance <= 0)
        cfg_.initialVariance = 4.0;
}
void KalmanTracker15::init(Vec3 pos, Vec3 vel) noexcept {
    const double p[3] = {pos.x, pos.y, pos.z};
    const double v[3] = {vel.x, vel.y, vel.z};
    for (int i = 0; i < 3; ++i)
        a_[i] = {finite(p[i]) ? p[i] : 0, finite(v[i]) ? v[i] : 0,
                  cfg_.initialVariance, 0, cfg_.initialVariance};
    init_ = true;
}
void KalmanTracker15::predict(double dt) noexcept {
    if (!init_ || !finite(dt) || dt <= 0) return;
    double q = cfg_.processNoise;
    for (auto& ax : a_) {
        ax.x += ax.v * dt;
        double p00 = ax.p00 + 2 * dt * ax.p01 + dt * dt * ax.p11 +
                     q * dt * dt * dt * dt / 4;
        double p01 = ax.p01 + dt * ax.p11 + q * dt * dt * dt / 2;
        double p11 = ax.p11 + q * dt * dt;
        ax.p00 = p00; ax.p01 = p01; ax.p11 = p11;
    }
}
double KalmanTracker15::update(Vec3 measurement) noexcept {
    if (!init_) return kNaN;
    const double m[3] = {measurement.x, measurement.y, measurement.z};
    double innov2 = 0;
    int measured = 0;
    for (int i = 0; i < 3; ++i) {
        if (!finite(m[i])) continue;
        auto& ax = a_[i];
        double y = m[i] - ax.x;
        double s = ax.p00 + cfg_.measurementNoise;
        double k0 = ax.p00 / s, k1 = ax.p01 / s;
        ax.x += k0 * y;
        ax.v += k1 * y;
        double p00 = (1 - k0) * ax.p00;
        double p01 = (1 - k0) * ax.p01;
        double p11 = std::max(0.0, ax.p11 - k1 * ax.p01);
        ax.p00 = p00; ax.p01 = p01; ax.p11 = p11;
        innov2 += y * y;
        ++measured;
    }
    return measured ? std::sqrt(innov2) : kNaN;
}
Vec3 KalmanTracker15::position() const noexcept {
    return {a_[0].x, a_[1].x, a_[2].x};
}
Vec3 KalmanTracker15::velocity() const noexcept {
    return {a_[0].v, a_[1].v, a_[2].v};
}
double KalmanTracker15::positionVariance() const noexcept {
    return (a_[0].p00 + a_[1].p00 + a_[2].p00) / 3.0;
}
Vec3 KalmanTracker15::predictAhead(double aheadSec) const noexcept {
    double t = finite(aheadSec) ? aheadSec : 0;
    Vec3 p = position(), v = velocity();
    return p + v * t;
}
namespace {
struct AxisState { double x = 0, v = 0, p00 = 1, p01 = 0, p11 = 1; };
void axisPredict(AxisState& ax, double dt, double q) noexcept {
    ax.x += ax.v * dt;
    double p00 = ax.p00 + 2 * dt * ax.p01 + dt * dt * ax.p11 +
                 q * dt * dt * dt * dt / 4;
    double p01 = ax.p01 + dt * ax.p11 + q * dt * dt * dt / 2;
    double p11 = ax.p11 + q * dt * dt;
    ax.p00 = p00; ax.p01 = p01; ax.p11 = p11;
}
void axisUpdate(AxisState& ax, double m, double r) noexcept {
    double y = m - ax.x;
    double s = ax.p00 + r;
    double k0 = ax.p00 / s, k1 = ax.p01 / s;
    ax.x += k0 * y;
    ax.v += k1 * y;
    double p00 = (1 - k0) * ax.p00;
    double p01 = (1 - k0) * ax.p01;
    double p11 = std::max(0.0, ax.p11 - k1 * ax.p01);
    ax.p00 = p00; ax.p01 = p01; ax.p11 = p11;
}
} // namespace
std::vector<Vec3> smoothTrack(std::span<const Vec3> observations, double dt,
                              const KalmanConfig15& cfg) {
    if (observations.empty() || !finite(dt) || dt <= 0 ||
        !validateKalmanConfig(cfg).empty())
        return {};
    int n = int(observations.size());
    int first = -1;
    for (int i = 0; i < n; ++i)
        if (finite3(observations[i])) { first = i; break; }
    if (first < 0) return {};
    // Per-axis forward filter storing predicted/filtered moments.
    std::array<std::vector<AxisState>, 3> pred, filt;
    for (int a = 0; a < 3; ++a) { pred[a].resize(n); filt[a].resize(n); }
    auto comp = [](Vec3 v, int a) { return a == 0 ? v.x : a == 1 ? v.y : v.z; };
    for (int a = 0; a < 3; ++a) {
        AxisState ax{comp(observations[first], a), 0,
                     cfg.initialVariance, 0, cfg.initialVariance};
        for (int i = first; i < n; ++i) {
            if (i > first) axisPredict(ax, dt, cfg.processNoise);
            pred[a][i] = ax;
            double m = comp(observations[i], a);
            if (finite(m)) axisUpdate(ax, m, cfg.measurementNoise);
            filt[a][i] = ax;
        }
    }
    std::vector<Vec3> out(n, observations[first]);
    std::array<AxisState, 3> smooth;
    for (int a = 0; a < 3; ++a) smooth[a] = filt[a][n - 1];
    auto store = [&](int i) {
        out[i] = {smooth[0].x, smooth[1].x, smooth[2].x};
    };
    store(n - 1);
    for (int i = n - 2; i >= first; --i) {
        for (int a = 0; a < 3; ++a) {
            const AxisState& f = filt[a][i];
            const AxisState& p = pred[a][i + 1];
            // G = P_f F^T P_p^{-1}, F = [[1,dt],[0,1]]
            double a00 = f.p00 + dt * f.p01, a01 = f.p01;
            double a10 = f.p01 + dt * f.p11, a11 = f.p11;
            double det = p.p00 * p.p11 - p.p01 * p.p01;
            if (std::abs(det) < 1e-18) { smooth[a] = f; continue; }
            double g00 = (a00 * p.p11 - a01 * p.p01) / det;
            double g01 = (a01 * p.p00 - a00 * p.p01) / det;
            double g10 = (a10 * p.p11 - a11 * p.p01) / det;
            double g11 = (a11 * p.p00 - a10 * p.p01) / det;
            double dx = smooth[a].x - p.x, dv = smooth[a].v - p.v;
            smooth[a].x = f.x + g00 * dx + g01 * dv;
            smooth[a].v = f.v + g10 * dx + g11 * dv;
        }
        store(i);
    }
    for (int i = 0; i < first; ++i) out[i] = out[first];
    return out;
}
FollowResult15 renderFollowBake(const Layout13& layout, int frames, double fps,
                                std::span<const Vec3> observations,
                                const FollowConfig15& cfg) {
    FollowResult15 r;
    r.issues = validateKalmanConfig(cfg.kalman);
    if (layout.empty()) err(r.issues, "layout is empty");
    if (int(observations.size()) != frames)
        err(r.issues, "observations must have one entry per frame");
    if (!finite(cfg.leadSec) || cfg.leadSec < 0 || cfg.leadSec > 2)
        err(r.issues, "leadSec out of range");
    if (!finite(cfg.referenceDistance) || cfg.referenceDistance <= 0)
        err(r.issues, "referenceDistance invalid");
    framesOk(frames, fps, r.issues);
    int first = -1;
    if (int(observations.size()) == frames)
        for (int i = 0; i < frames; ++i)
            if (finite3(observations[i])) { first = i; break; }
    if (first < 0) err(r.issues, "no finite observation");
    for (auto& i : r.issues) if (i.error) return r;
    KalmanTracker15 tracker(cfg.kalman);
    tracker.init(observations[first]);
    r.track.assign(frames, observations[first]);
    r.innovations.assign(frames, kNaN);
    BakeBuilder bb(int(layout.size()), frames, fps,
                   {attr::Dimmer, attr::Pan, attr::Tilt});
    for (int f = 0; f < frames; ++f) {
        if (f > first) {
            tracker.predict(1.0 / fps);
            double innov = tracker.update(observations[f]);
            r.innovations[f] = innov;
            if (!finite(innov)) ++r.dropouts;
        }
        r.track[f] = tracker.position();
        Vec3 aimPoint = tracker.predictAhead(cfg.leadSec);
        for (int i = 0; i < int(layout.size()); ++i) {
            auto aim = fx13::aimAt(layout[i], aimPoint);
            bb.set(f, i, attr::Dimmer,
                   clamp01(fx13::inverseSquareGain(aim.distance,
                                                   cfg.referenceDistance)));
            bb.set(f, i, attr::Pan, aim.pan);
            bb.set(f, i, attr::Tilt, aim.tilt);
        }
    }
    r.ok = true;
    r.baked = bb.finish();
    return r;
}

// --------------------------------------------------------------- sequencing
SequenceResult15 planSequence(std::span<const LookState15> looks,
                              std::span<const double> targetEnergy,
                              const SequenceConfig15& cfg) {
    SequenceResult15 r;
    if (looks.empty() || looks.size() > std::size_t(kMaxLooks15))
        err(r.issues, "looks out of range");
    if (targetEnergy.empty() || targetEnergy.size() > std::size_t(kMaxBars15))
        err(r.issues, "bars out of range");
    if (!finite(cfg.energyWeight) || cfg.energyWeight < 0 ||
        !finite(cfg.switchPenalty) || cfg.switchPenalty < 0 ||
        !finite(cfg.featureWeight) || cfg.featureWeight < 0)
        err(r.issues, "weights must be finite and >= 0");
    if (cfg.maxRepeats < 0 || cfg.maxRepeats > 64)
        err(r.issues, "maxRepeats out of range 0..64 (0 = unlimited)");
    for (auto& l : looks)
        if (!finite(l.energy) || !finite(l.intensity) ||
            !finite(l.movement) || !finite(l.colour))
            err(r.issues, "look features not finite");
    for (double t : targetEnergy)
        if (!finite(t)) err(r.issues, "target energy not finite");
    for (auto& i : r.issues) if (i.error) return r;
    int states = int(looks.size()), bars = int(targetEnergy.size());
    int runCap = cfg.maxRepeats > 0 ? std::min(cfg.maxRepeats, bars) : 1;
    int width = states * runCap;
    auto barCost = [&](int bar, int s) {
        double e = looks[s].energy - clamp01(targetEnergy[bar]);
        return cfg.energyWeight * e * e;
    };
    auto transCost = [&](int from, int to) {
        if (from == to) return 0.0;
        double dm = looks[to].movement - looks[from].movement;
        double dc = looks[to].colour - looks[from].colour;
        return cfg.switchPenalty + cfg.featureWeight * std::hypot(dm, dc);
    };
    std::vector<double> dp(width, kInf), ndp(width, kInf);
    // back[bar][state] = previous width-index (-1 at bar 0)
    std::vector<int> back(std::size_t(bars) * width, -1);
    for (int s = 0; s < states; ++s) dp[s * runCap + 0] = barCost(0, s);
    for (int bar = 1; bar < bars; ++bar) {
        std::fill(ndp.begin(), ndp.end(), kInf);
        for (int s = 0; s < states; ++s) {
            for (int run = 1; run <= runCap; ++run) {
                double best = kInf;
                int bestPrev = -1;
                if (run == 1) {
                    // Arrive by switching (or bar-1 same look with runCap==1
                    // meaning unlimited repeats, handled below too).
                    for (int p = 0; p < states; ++p) {
                        if (p == s && cfg.maxRepeats > 0) continue;
                        for (int pr = 1; pr <= runCap; ++pr) {
                            double c = dp[p * runCap + pr - 1] + transCost(p, s);
                            if (c < best) { best = c; bestPrev = p * runCap + pr - 1; }
                        }
                    }
                } else {
                    double c = dp[s * runCap + run - 2];
                    if (c < best) { best = c; bestPrev = s * runCap + run - 2; }
                }
                if (best < kInf) {
                    ndp[s * runCap + run - 1] = best + barCost(bar, s);
                    back[std::size_t(bar) * width + s * runCap + run - 1] = bestPrev;
                }
            }
        }
        dp.swap(ndp);
    }
    int bestIdx = int(std::min_element(dp.begin(), dp.end()) - dp.begin());
    if (!finite(dp[bestIdx])) {
        err(r.issues, "no feasible sequence (maxRepeats too strict?)");
        return r;
    }
    r.totalCost = dp[bestIdx];
    r.sequence.assign(bars, 0);
    int idx = bestIdx;
    for (int bar = bars - 1; bar >= 0; --bar) {
        r.sequence[bar] = idx / runCap;
        idx = back[std::size_t(bar) * width + idx];
        if (bar > 0 && idx < 0) {  // should not happen on a feasible DP
            err(r.issues, "internal backtrack failure");
            r.sequence.clear();
            return r;
        }
    }
    double errSum = 0;
    for (int bar = 0; bar < bars; ++bar) {
        errSum += std::abs(looks[r.sequence[bar]].energy -
                           clamp01(targetEnergy[bar]));
        if (bar && r.sequence[bar] != r.sequence[bar - 1]) ++r.switches;
    }
    r.meanEnergyError = errSum / bars;
    r.ok = true;
    return r;
}
std::string_view arcKindName(ArcKind15 k) noexcept {
    switch (k) {
        case ArcKind15::Build: return "build";
        case ArcKind15::PeakDrop: return "peak-drop";
        case ArcKind15::Wave: return "wave";
        case ArcKind15::Plateau: return "plateau";
        case ArcKind15::Finale: return "finale";
    }
    return "build";
}
bool arcKindFromName(std::string_view name, ArcKind15& out) noexcept {
    if (name == "build") { out = ArcKind15::Build; return true; }
    if (name == "peak-drop") { out = ArcKind15::PeakDrop; return true; }
    if (name == "wave") { out = ArcKind15::Wave; return true; }
    if (name == "plateau") { out = ArcKind15::Plateau; return true; }
    if (name == "finale") { out = ArcKind15::Finale; return true; }
    return false;
}
std::vector<double> makeEnergyArc(ArcKind15 kind, int bars,
                                  double floor01, double peak01) {
    if (bars <= 0) return {};
    double lo = clamp01(finite(floor01) ? floor01 : 0.15);
    double hi = clamp01(finite(peak01) ? peak01 : 1.0);
    if (hi < lo) std::swap(lo, hi);
    std::vector<double> out(bars);
    for (int i = 0; i < bars; ++i) {
        double t = bars > 1 ? double(i) / (bars - 1) : 0.5;
        double v = 0;
        switch (kind) {
            case ArcKind15::Build: v = smoothstep(t); break;
            case ArcKind15::PeakDrop:
                v = t < 0.35 ? smoothstep(t / 0.35)
                             : 1.0 - 0.75 * smoothstep((t - 0.35) / 0.65);
                break;
            case ArcKind15::Wave: v = 0.5 - 0.5 * std::cos(4 * kPi * t); break;
            case ArcKind15::Plateau:
                v = t < 0.2 ? smoothstep(t / 0.2)
                            : (t > 0.9 ? 1.0 - 0.4 * smoothstep((t - 0.9) / 0.1) : 1.0);
                break;
            case ArcKind15::Finale:
                v = t < 0.7 ? 0.25 + 0.15 * t
                            : 0.355 + 0.645 * smoothstep((t - 0.7) / 0.3);
                break;
        }
        out[i] = lo + (hi - lo) * clamp01(v);
    }
    return out;
}
fx9::BakedShow9 applySequenceIntensity(const fx9::BakedShow9& baked,
                                       std::span<const LookState15> looks,
                                       std::span<const int> sequence,
                                       int framesPerBar, int crossfadeFrames) {
    int col = baked.attrColumn(attr::Dimmer);
    if (col < 0 || framesPerBar <= 0 || sequence.empty() || looks.empty())
        return baked;
    std::vector<double> cells = baked.frames;
    std::size_t stride = baked.attributes.size();
    auto intensityAt = [&](int frame) {
        int bar = std::min(int(sequence.size()) - 1, frame / framesPerBar);
        int look = std::clamp(sequence[bar], 0, int(looks.size()) - 1);
        double cur = clamp01(looks[look].intensity);
        int into = frame - bar * framesPerBar;
        if (bar > 0 && crossfadeFrames > 0 && into < crossfadeFrames) {
            int prevLook = std::clamp(sequence[bar - 1], 0, int(looks.size()) - 1);
            double prev = clamp01(looks[prevLook].intensity);
            double t = smoothstep(double(into + 1) / (crossfadeFrames + 1));
            return prev + (cur - prev) * t;
        }
        return cur;
    };
    for (int f = 0; f < baked.frameCount; ++f) {
        double scale = intensityAt(f);
        for (int i = 0; i < baked.fixtureCount; ++i) {
            double& cell = cells[(std::size_t(f) * baked.fixtureCount + i) *
                                 stride + col];
            if (finite(cell)) cell = clamp01(cell * scale);
        }
    }
    return fx9::makeBake(baked.fixtureCount, baked.attributes, baked.fps,
                         std::move(cells));
}

// ---------------------------------------------------------------- evolution
GaResult15 evolveGa(const GaConfig15& cfg,
                    std::span<const std::pair<double, double>> bounds,
                    const std::function<double(std::span<const double>)>& objective) {
    GaResult15 r;
    if (bounds.empty() || bounds.size() > 64) err(r.issues, "dimensions out of range");
    for (auto& b : bounds)
        if (!finite(b.first) || !finite(b.second) || !(b.second > b.first))
            err(r.issues, "gene bounds invalid");
    if (cfg.population < 4 || cfg.population > 512)
        err(r.issues, "population out of range");
    if (cfg.generations < 1 || cfg.generations > 1000)
        err(r.issues, "generations out of range");
    if (!finite(cfg.mutationRate) || cfg.mutationRate < 0 || cfg.mutationRate > 1 ||
        !finite(cfg.crossoverRate) || cfg.crossoverRate < 0 || cfg.crossoverRate > 1 ||
        !finite(cfg.mutationScale) || cfg.mutationScale < 0)
        err(r.issues, "rates invalid");
    if (cfg.eliteCount < 0 || cfg.eliteCount >= cfg.population)
        err(r.issues, "eliteCount invalid");
    if (cfg.tournamentSize < 1 || cfg.tournamentSize > cfg.population)
        err(r.issues, "tournamentSize invalid");
    if (!objective) err(r.issues, "objective is empty");
    for (auto& i : r.issues) if (i.error) return r;
    int dims = int(bounds.size()), pop = cfg.population;
    std::uint64_t rng = cfg.seed * 0x9e3779b97f4a7c15ull + 0x5eedull;
    std::vector<std::vector<double>> genes(pop, std::vector<double>(dims));
    for (auto& g : genes)
        for (int d = 0; d < dims; ++d)
            g[d] = bounds[d].first + rand01(rng) * (bounds[d].second - bounds[d].first);
    std::vector<double> fitness(pop, -kInf);
    auto evaluate = [&]() {
        for (int i = 0; i < pop; ++i) {
            double f = objective(genes[i]);
            fitness[i] = finite(f) ? f : -kInf;
            ++r.evaluations;
        }
    };
    auto tournament = [&]() {
        int best = int(rand01(rng) * pop) % pop;
        for (int k = 1; k < cfg.tournamentSize; ++k) {
            int cand = int(rand01(rng) * pop) % pop;
            if (fitness[cand] > fitness[best]) best = cand;
        }
        return best;
    };
    for (int gen = 0; gen < cfg.generations; ++gen) {
        evaluate();
        int best = int(std::max_element(fitness.begin(), fitness.end()) -
                       fitness.begin());
        r.history.push_back(fitness[best]);
        r.bestGenes = genes[best];
        r.bestFitness = fitness[best];
        if (gen + 1 == cfg.generations) break;
        std::vector<int> order(pop);
        std::iota(order.begin(), order.end(), 0);
        std::sort(order.begin(), order.end(),
                  [&](int a, int b) { return fitness[a] > fitness[b]; });
        std::vector<std::vector<double>> next(pop, std::vector<double>(dims));
        for (int e = 0; e < cfg.eliteCount; ++e) next[e] = genes[order[e]];
        for (int i = cfg.eliteCount; i < pop; ++i) {
            const auto& p1 = genes[tournament()];
            const auto& p2 = genes[tournament()];
            bool cross = rand01(rng) < cfg.crossoverRate;
            for (int d = 0; d < dims; ++d) {
                double g = (cross && rand01(rng) < 0.5) ? p2[d] : p1[d];
                if (rand01(rng) < cfg.mutationRate) {
                    double gauss = (rand01(rng) + rand01(rng) + rand01(rng) - 1.5) / 1.5;
                    g += gauss * cfg.mutationScale *
                         (bounds[d].second - bounds[d].first);
                }
                next[i][d] = std::clamp(g, bounds[d].first, bounds[d].second);
            }
        }
        genes.swap(next);
    }
    r.ok = true;
    return r;
}

// ---------------------------------------------------------------- occlusion
std::vector<Issue> validateOccluders(std::span<const Occluder15> occ) {
    std::vector<Issue> issues;
    if (occ.size() > 1024) err(issues, "too many occluders");
    for (auto& o : occ) {
        if (!finite3(o.centre) || !finite3(o.velocity))
            err(issues, "occluder vectors not finite");
        if (!finite(o.opacity) || o.opacity < 0 || o.opacity > 1)
            err(issues, "opacity out of range");
        if (o.kind == OccluderKind15::Sphere &&
            (!finite(o.radius) || o.radius <= 0))
            err(issues, "sphere radius invalid");
        if (o.kind == OccluderKind15::Box &&
            (!finite3(o.halfExtents) || o.halfExtents.x <= 0 ||
             o.halfExtents.y <= 0 || o.halfExtents.z <= 0))
            err(issues, "box halfExtents invalid");
    }
    return issues;
}
double segmentTransmittance(Vec3 origin, Vec3 target,
                            std::span<const Occluder15> occ,
                            double timeSec) noexcept {
    if (!finite3(origin) || !finite3(target) || !finite(timeSec)) return 1.0;
    Vec3 dir = target - origin;
    double len = fx13::length13(dir);
    if (len < 1e-12) return 1.0;
    Vec3 unit = dir * (1.0 / len);
    double transmittance = 1.0;
    for (auto& o : occ) {
        double opacity = clamp01(finite(o.opacity) ? o.opacity : 0);
        if (opacity <= 0) continue;
        Vec3 centre = o.centre + o.velocity * timeSec;
        if (o.kind == OccluderKind15::Sphere) {
            if (!finite(o.radius) || o.radius <= 0) continue;
            Vec3 toC = centre - origin;
            if (fx13::length13(toC) < o.radius) continue;  // origin inside
            double s = dot(toC, unit);
            if (s <= 0 || s >= len) continue;
            double d2 = dot(toC, toC) - s * s;
            if (d2 >= o.radius * o.radius) continue;
            double coverage = std::sqrt(1.0 - d2 / (o.radius * o.radius));
            transmittance *= 1.0 - opacity * coverage;
        } else {
            // Slab test of segment origin + u*dir, u in [0,1].
            const double org[3] = {origin.x, origin.y, origin.z};
            const double d[3] = {dir.x, dir.y, dir.z};
            const double c[3] = {centre.x, centre.y, centre.z};
            const double h[3] = {o.halfExtents.x, o.halfExtents.y, o.halfExtents.z};
            bool originInside = true;
            for (int a = 0; a < 3; ++a)
                if (std::abs(org[a] - c[a]) > h[a]) originInside = false;
            if (originInside) continue;
            double u0 = 0, u1 = 1;
            bool hit = true;
            for (int a = 0; a < 3; ++a) {
                if (std::abs(d[a]) < 1e-15) {
                    if (org[a] < c[a] - h[a] || org[a] > c[a] + h[a]) hit = false;
                } else {
                    double ta = (c[a] - h[a] - org[a]) / d[a];
                    double tb = (c[a] + h[a] - org[a]) / d[a];
                    u0 = std::max(u0, std::min(ta, tb));
                    u1 = std::min(u1, std::max(ta, tb));
                    if (u0 > u1) hit = false;
                }
            }
            if (hit && u1 > 0 && u0 < 1) transmittance *= 1.0 - opacity;
        }
    }
    return clamp01(transmittance);
}
fx9::BakedShow9 applyOcclusion(const fx9::BakedShow9& baked,
                               const Layout13& layout, Vec3 target,
                               std::span<const Occluder15> occ) {
    int col = baked.attrColumn(attr::Dimmer);
    if (col < 0 || int(layout.size()) != baked.fixtureCount) return baked;
    std::vector<double> cells = baked.frames;
    std::size_t stride = baked.attributes.size();
    for (int f = 0; f < baked.frameCount; ++f) {
        double t = baked.fps > 0 ? f / baked.fps : 0;
        for (int i = 0; i < baked.fixtureCount; ++i) {
            double& cell = cells[(std::size_t(f) * baked.fixtureCount + i) *
                                 stride + col];
            if (finite(cell))
                cell = clamp01(cell * segmentTransmittance(
                                          layout[i].pos, target, occ, t));
        }
    }
    return fx9::makeBake(baked.fixtureCount, baked.attributes, baked.fps,
                         std::move(cells));
}
Footprint15 beamFootprint(const fx14::OrientedFixture14& fixture,
                          double pan01, double tilt01, double zoom01,
                          double floorY) noexcept {
    Footprint15 out;
    if (!finite(pan01) || !finite(tilt01) || !finite(zoom01) || !finite(floorY))
        return out;
    Vec3 dir = fx14::beamDirection14(fixture, pan01, tilt01);
    if (dir.y >= -1e-9) return out;  // beam not heading down
    double t = (floorY - fixture.base.pos.y) / dir.y;
    if (t <= 0) return out;
    out.ok = true;
    out.centre = fixture.base.pos + dir * t;
    out.distance = t;  // dir is unit
    out.radiusMinor = fx13::beamRadius(t, clamp01(zoom01));
    out.radiusMajor = out.radiusMinor / std::max(std::abs(dir.y), 0.05);
    out.angleDeg = std::atan2(dir.x, dir.z) * 180.0 / kPi;
    return out;
}

// --------------------------------------------------------------------- text
namespace {
bool parseDouble(std::string_view s, double& out) {
    if (s.empty()) return false;
    std::string tmp(s);
    char* end = nullptr;
    out = std::strtod(tmp.c_str(), &end);
    return end && *end == '\0' && finite(out);
}
bool parseInt(std::string_view s, long long& out) {
    double d;
    if (!parseDouble(s, d) || std::floor(d) != d) return false;
    out = (long long)d;
    return true;
}
std::vector<std::string_view> splitLines(std::string_view text) {
    std::vector<std::string_view> lines;
    while (!text.empty()) {
        auto pos = text.find('\n');
        auto line = text.substr(0, pos == std::string_view::npos ? text.size() : pos);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' ||
                                 line.back() == '\t'))
            line.remove_suffix(1);
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
            line.remove_prefix(1);
        if (!line.empty() && line.front() != '#') lines.push_back(line);
        if (pos == std::string_view::npos) break;
        text.remove_prefix(pos + 1);
    }
    return lines;
}
std::string num(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.17g", v);
    return buf;
}
bool kvDouble(std::string_view line, std::string_view key, double& dst,
              bool& matched) {
    matched = false;
    if (line.size() <= key.size() || line.substr(0, key.size()) != key ||
        line[key.size()] != '=')
        return true;
    matched = true;
    return parseDouble(line.substr(key.size() + 1), dst);
}
bool kvInt(std::string_view line, std::string_view key, int& dst, bool& matched) {
    matched = false;
    if (line.size() <= key.size() || line.substr(0, key.size()) != key ||
        line[key.size()] != '=')
        return true;
    matched = true;
    long long v;
    if (!parseInt(line.substr(key.size() + 1), v)) return false;
    dst = int(v);
    return true;
}
bool kvBool(std::string_view line, std::string_view key, bool& dst, bool& matched) {
    int v = 0;
    if (!kvInt(line, key, v, matched)) return false;
    if (matched) {
        if (v != 0 && v != 1) return false;
        dst = v == 1;
    }
    return true;
}
bool kvWord(std::string_view line, std::string_view key, std::string_view& dst,
            bool& matched) {
    matched = false;
    if (line.size() <= key.size() || line.substr(0, key.size()) != key ||
        line[key.size()] != '=')
        return true;
    matched = true;
    dst = line.substr(key.size() + 1);
    return !dst.empty();
}
void setError(std::string* error, const std::string& msg) {
    if (error) *error = msg;
}
} // namespace
std::string tempoMapToText(std::span<const TempoPoint15> map) {
    std::string out = "tempo15 1\n";
    for (auto& p : map)
        out += "point " + num(p.beat) + " " + num(p.bpm) + "\n";
    return out;
}
bool tempoMapFromText(std::string_view text, TempoMap15& out,
                      std::string* error) {
    auto lines = splitLines(text);
    if (lines.empty() || lines[0] != "tempo15 1") {
        setError(error, "missing 'tempo15 1' header");
        return false;
    }
    TempoMap15 tmp;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        auto line = lines[i];
        if (line.substr(0, 6) != "point ") {
            setError(error, "unknown line: " + std::string(line));
            return false;
        }
        auto rest = line.substr(6);
        auto sp = rest.find(' ');
        double beat, bpm;
        if (sp == std::string_view::npos ||
            !parseDouble(rest.substr(0, sp), beat) ||
            !parseDouble(rest.substr(sp + 1), bpm)) {
            setError(error, "bad point line: " + std::string(line));
            return false;
        }
        tmp.push_back({beat, bpm});
    }
    auto issues = validateTempoMap(tmp);
    if (!issues.empty()) { setError(error, issues[0].message); return false; }
    out = std::move(tmp);
    return true;
}
std::string caConfigToText(const CaConfig15& cfg) {
    std::string out = "ca15 1\n";
    out += "kind=" + std::string(caKindName(cfg.kind)) + "\n";
    out += "width=" + std::to_string(cfg.width) + "\n";
    out += "height=" + std::to_string(cfg.height) + "\n";
    out += "rule=" + std::to_string(cfg.rule) + "\n";
    out += "density=" + num(cfg.density) + "\n";
    out += "seed=" + std::to_string(cfg.seed) + "\n";
    out += "seedMode=" + std::string(caSeedName(cfg.seedMode)) + "\n";
    out += "wrap=" + std::to_string(cfg.wrap ? 1 : 0) + "\n";
    out += "ghostDecay=" + num(cfg.ghostDecay) + "\n";
    out += "stepsPerFrame=" + std::to_string(cfg.stepsPerFrame) + "\n";
    out += "attribute=" + std::to_string(cfg.attribute) + "\n";
    out += "colorize=" + std::to_string(cfg.colorize ? 1 : 0) + "\n";
    return out;
}
bool caConfigFromText(std::string_view text, CaConfig15& out,
                      std::string* error) {
    auto lines = splitLines(text);
    if (lines.empty() || lines[0] != "ca15 1") {
        setError(error, "missing 'ca15 1' header");
        return false;
    }
    CaConfig15 tmp;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        auto line = lines[i];
        bool m = false, ok = true;
        std::string_view word;
        int attrInt = tmp.attribute;
        long long seed = 0;
        if ((ok = kvWord(line, "kind", word, m)) && m) {
            if (!caKindFromName(word, tmp.kind)) ok = false;
        } else if (ok && (ok = kvInt(line, "width", tmp.width, m)) && m) {}
        else if (ok && (ok = kvInt(line, "height", tmp.height, m)) && m) {}
        else if (ok && (ok = kvInt(line, "rule", tmp.rule, m)) && m) {}
        else if (ok && (ok = kvDouble(line, "density", tmp.density, m)) && m) {}
        else if (ok && (ok = kvWord(line, "seedMode", word, m)) && m) {
            if (!caSeedFromName(word, tmp.seedMode)) ok = false;
        } else if (ok && (ok = kvBool(line, "wrap", tmp.wrap, m)) && m) {}
        else if (ok && (ok = kvDouble(line, "ghostDecay", tmp.ghostDecay, m)) && m) {}
        else if (ok && (ok = kvInt(line, "stepsPerFrame", tmp.stepsPerFrame, m)) && m) {}
        else if (ok && (ok = kvInt(line, "attribute", attrInt, m)) && m) {
            if (attrInt < 0 || attrInt > 65535) ok = false;
            else tmp.attribute = AttributeId(attrInt);
        } else if (ok && (ok = kvBool(line, "colorize", tmp.colorize, m)) && m) {}
        else if (ok && line.substr(0, 5) == "seed=") {
            m = true;
            ok = parseInt(line.substr(5), seed) && seed >= 0;
            if (ok) tmp.seed = std::uint64_t(seed);
        }
        if (!ok || !m) {
            setError(error, "bad line: " + std::string(line));
            return false;
        }
    }
    auto issues = validateCaConfig(tmp);
    if (!issues.empty()) { setError(error, issues[0].message); return false; }
    out = tmp;
    return true;
}
std::string grayScottConfigToText(const GrayScottConfig15& cfg) {
    std::string out = "grayscott15 1\n";
    out += "width=" + std::to_string(cfg.width) + "\n";
    out += "height=" + std::to_string(cfg.height) + "\n";
    out += "feed=" + num(cfg.feed) + "\n";
    out += "kill=" + num(cfg.kill) + "\n";
    out += "du=" + num(cfg.du) + "\n";
    out += "dv=" + num(cfg.dv) + "\n";
    out += "dt=" + num(cfg.dt) + "\n";
    out += "spots=" + std::to_string(cfg.spots) + "\n";
    out += "spotRadius=" + num(cfg.spotRadius) + "\n";
    out += "seed=" + std::to_string(cfg.seed) + "\n";
    out += "wrap=" + std::to_string(cfg.wrap ? 1 : 0) + "\n";
    out += "stepsPerFrame=" + std::to_string(cfg.stepsPerFrame) + "\n";
    out += "gain=" + num(cfg.gain) + "\n";
    out += "attribute=" + std::to_string(cfg.attribute) + "\n";
    out += "colorize=" + std::to_string(cfg.colorize ? 1 : 0) + "\n";
    return out;
}
bool grayScottConfigFromText(std::string_view text, GrayScottConfig15& out,
                             std::string* error) {
    auto lines = splitLines(text);
    if (lines.empty() || lines[0] != "grayscott15 1") {
        setError(error, "missing 'grayscott15 1' header");
        return false;
    }
    GrayScottConfig15 tmp;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        auto line = lines[i];
        bool m = false, ok = true;
        int attrInt = tmp.attribute;
        long long seed = 0;
        if ((ok = kvInt(line, "width", tmp.width, m)) && m) {}
        else if (ok && (ok = kvInt(line, "height", tmp.height, m)) && m) {}
        else if (ok && (ok = kvDouble(line, "feed", tmp.feed, m)) && m) {}
        else if (ok && (ok = kvDouble(line, "kill", tmp.kill, m)) && m) {}
        else if (ok && (ok = kvDouble(line, "du", tmp.du, m)) && m) {}
        else if (ok && (ok = kvDouble(line, "dv", tmp.dv, m)) && m) {}
        else if (ok && (ok = kvDouble(line, "dt", tmp.dt, m)) && m) {}
        else if (ok && (ok = kvInt(line, "spots", tmp.spots, m)) && m) {}
        else if (ok && (ok = kvDouble(line, "spotRadius", tmp.spotRadius, m)) && m) {}
        else if (ok && (ok = kvBool(line, "wrap", tmp.wrap, m)) && m) {}
        else if (ok && (ok = kvInt(line, "stepsPerFrame", tmp.stepsPerFrame, m)) && m) {}
        else if (ok && (ok = kvDouble(line, "gain", tmp.gain, m)) && m) {}
        else if (ok && (ok = kvInt(line, "attribute", attrInt, m)) && m) {
            if (attrInt < 0 || attrInt > 65535) ok = false;
            else tmp.attribute = AttributeId(attrInt);
        } else if (ok && (ok = kvBool(line, "colorize", tmp.colorize, m)) && m) {}
        else if (ok && line.substr(0, 5) == "seed=") {
            m = true;
            ok = parseInt(line.substr(5), seed) && seed >= 0;
            if (ok) tmp.seed = std::uint64_t(seed);
        }
        if (!ok || !m) {
            setError(error, "bad line: " + std::string(line));
            return false;
        }
    }
    auto issues = validateGrayScottConfig(tmp);
    if (!issues.empty()) { setError(error, issues[0].message); return false; }
    out = tmp;
    return true;
}

// ----------------------------------------------------------------------- AI
std::string_view livingKindName(LivingKind15 k) noexcept {
    switch (k) {
        case LivingKind15::BeatPulse: return "beat-pulse";
        case LivingKind15::Cellular: return "cellular";
        case LivingKind15::GrayScott: return "gray-scott";
        case LivingKind15::Boids: return "boids";
    }
    return "beat-pulse";
}
LivingSuggestion15 suggestLiving(std::string_view intent, double energy,
                                 const fx2::TeachLog* teach) {
    LivingSuggestion15 s;
    double e = clamp01(finite(energy) ? energy : 0.5);
    auto has = [&](std::string_view w) { return containsCi(intent, w); };
    if (has("coral") || has("reef") || has("organic") || has("grow") ||
        has("reaction") || has("maze") || has("mitosis") || has("spots")) {
        s.kind = LivingKind15::GrayScott;
        s.presetName = has("maze") ? "Maze" : has("mitosis") ? "Mitosis"
                       : has("spots") ? "Spots" : "Coral Growth";
        s.confidence = 0.82;
        s.rationale = "reaction-diffusion grows organic coral/maze patterns";
    } else if (has("flock") || has("bird") || has("swarm") ||
               has("murmuration") || has("fly") || has("vortex")) {
        s.kind = LivingKind15::Boids;
        s.presetName = has("vortex") ? "Vortex"
                       : has("swarm") ? "Swarm Orb" : "Murmuration";
        s.confidence = 0.85;
        s.rationale = "boids flocking gives murmuration movement fixtures can chase";
    } else if (has("life") || has("cellular") || has("pixel") ||
               has("glider") || has("brain") || has("sierpinski") ||
               has("rule")) {
        s.kind = LivingKind15::Cellular;
        s.presetName = has("brain") ? "Brian's Brain Sparks"
                       : has("sierpinski") ? "Sierpinski 90"
                       : has("glider") ? "Glider" : "Life Sea";
        s.confidence = 0.8;
        s.rationale = "cellular automaton: crisp pixel-life evolution";
    } else if (has("beat") || has("pulse") || has("tempo") || has("groove") ||
               has("swing") || has("techno") || has("four")) {
        s.kind = LivingKind15::BeatPulse;
        s.presetName = has("swing") || has("groove") ? "Swung Groove"
                       : has("techno") ? "Techno Drive" : "Four Floor";
        s.confidence = 0.84;
        s.rationale = "tempo-map beat pulses lock the rig to the grid";
    } else {
        s.kind = LivingKind15::BeatPulse;
        s.presetName = e > 0.7 ? "Techno Drive" : "Slow Wave Spread";
        s.confidence = 0.45;
        s.rationale = "no living-system keyword matched; beat pulse is the safe default";
    }
    if (teach) s.confidence += teach->bias();
    s.confidence = std::clamp(s.confidence, 0.05, 0.97);
    return s;
}
std::string explainTempo(std::span<const TempoPoint15> map) {
    if (map.empty()) return "empty tempo map";
    std::string out = fmt("tempo map: %.0f point(s), ", double(map.size()));
    out += fmt2("%.1f BPM at beat %.1f", map.front().bpm, map.front().beat);
    if (map.size() > 1)
        out += fmt2(" ramping to %.1f BPM at beat %.1f", map.back().bpm,
                    map.back().beat);
    out += fmt("; 32 beats take %.2f s", beatToSeconds(map, map.front().beat + 32) -
                                         beatToSeconds(map, map.front().beat));
    return out;
}
std::string explainCa(const CaConfig15& cfg) {
    std::string out = "cellular ";
    out += caKindName(cfg.kind);
    out += fmt2(" %.0fx%.0f", cfg.width,
                cfg.kind == CaKind15::Elementary ? 1 : cfg.height);
    if (cfg.kind == CaKind15::Elementary) out += fmt(" rule %.0f", cfg.rule);
    out += cfg.wrap ? ", toroidal wrap" : ", dead borders";
    out += fmt(", ghost decay %.2f", cfg.ghostDecay);
    return out;
}
std::string explainGrayScott(const GrayScottConfig15& cfg) {
    return fmt2("Gray-Scott reaction-diffusion: feed %.4f, kill %.4f", cfg.feed,
                cfg.kill) +
           fmt2(" on a %.0fx%.0f grid", cfg.width, cfg.height) +
           fmt(", %.0f solver steps per frame", cfg.stepsPerFrame);
}
std::string explainBoids(const BoidsConfig15& cfg) {
    return fmt("boids flock of %.0f", cfg.count) +
           fmt2(": separation %.1f, alignment %.1f", cfg.wSeparation,
                cfg.wAlignment) +
           fmt2(", cohesion %.1f, max speed %.1f m/s", cfg.wCohesion,
                cfg.maxSpeed);
}
std::string explainSequence(const SequenceResult15& r,
                            std::span<const LookState15> looks) {
    if (!r.ok) return "no feasible sequence";
    std::string out = fmt("sequence of %.0f bars", double(r.sequence.size()));
    out += fmt2(", %.0f switches, mean energy error %.3f", r.switches,
                r.meanEnergyError);
    out += fmt(", total cost %.3f", r.totalCost);
    if (!r.sequence.empty() && r.sequence[0] >= 0 &&
        r.sequence[0] < int(looks.size()))
        out += "; opens with '" + looks[r.sequence[0]].name + "'";
    return out;
}
std::string explainOcclusion(std::span<const Occluder15> occ) {
    int spheres = 0, boxes = 0, moving = 0;
    for (auto& o : occ) {
        if (o.kind == OccluderKind15::Sphere) ++spheres; else ++boxes;
        if (fx13::length13(o.velocity) > 0) ++moving;
    }
    return fmt("occlusion: %.0f occluder(s)", double(occ.size())) +
           fmt2(" (%.0f sphere, %.0f box)", spheres, boxes) +
           fmt(", %.0f moving; dimmer is scaled by beam transmittance", moving);
}

} // namespace lumen::fx15

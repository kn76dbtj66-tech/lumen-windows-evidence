// LUMEN lightpool — S18.05 CPU floor/wall pools + AABB occlusion.
// See include/lumen/lightpool/lightpool.hpp for method + honest limits.
#include "lumen/lightpool/lightpool.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace lumen::lightpool {
namespace {

constexpr double kPi = 3.14159265358979323846;
bool fin(double v) { return std::isfinite(v); }
bool fin(Vec3 v) { return fin(v.x) && fin(v.y) && fin(v.z); }
Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
double len(Vec3 a) { return std::sqrt(dot(a, a)); }
Vec3 norm(Vec3 a) { double l = len(a); return l > 0 ? Vec3{a.x / l, a.y / l, a.z / l} : Vec3{}; }
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
// Soft-edge beam profile: 1 on axis, 0 at cone edge, smooth shoulders.
double profile(double u) {  // u in [0,1]: 0 axis, 1 edge
    if (u >= 1) return 0;
    double s = 1 - u * u * (3 - 2 * u);  // smoothstep complement
    return s * s * (3 - 2 * s) * 0.5 + s * 0.5;  // keep centre near 1
}
std::string fmt(const char* f, double v) {
    char b[64]; std::snprintf(b, sizeof b, f, v); return b;
}
}  // namespace

const char* errorName(Error e) {
    switch (e) {
        case Error::Ok: return "ok";
        case Error::InvalidVenue: return "invalid venue";
        case Error::InvalidGrid: return "invalid grid";
        case Error::InvalidFixture: return "invalid fixture";
        case Error::InvalidOccluder: return "invalid occluder";
        case Error::InvalidMaster: return "invalid master";
        case Error::TooManyFixtures: return "too many fixtures";
        case Error::TooManyOccluders: return "too many occluders";
        case Error::NotFound: return "not found";
        case Error::InvalidJson: return "invalid json";
        case Error::InvalidParameter: return "invalid parameter";
    }
    return "unknown";
}

Engine::Engine() { buildDemo(); }

std::string Engine::lastErrorText() const {
    return lastError_ == Error::Ok ? "" : errorName(lastError_);
}

Error Engine::setVenue(double w, double d, double h) {
    if (!fin(w) || !fin(d) || !fin(h) || w <= 0 || d <= 0 || h <= 0 ||
        w > 200 || d > 200 || h > 200)
        return fail(Error::InvalidVenue);
    venueW_ = w; venueD_ = d; venueH_ = h; dirty_ = true;
    return fail(Error::Ok);
}

Error Engine::setGrid(int fc, int fr, int wc, int wr, int sc, int sr) {
    for (int v : {fc, fr, wc, wr, sc, sr})
        if (v < 4 || v > 256) return fail(Error::InvalidGrid);
    floorCols_ = fc; floorRows_ = fr; wallCols_ = wc; wallRows_ = wr;
    sideCols_ = sc; sideRows_ = sr; dirty_ = true;
    return fail(Error::Ok);
}

Error Engine::validateFixture(const Fixture& f) const {
    if (!fin(f.pos) || !fin(f.aim) || !fin(f.beamAngleDeg) ||
        !fin(f.intensity))
        return Error::InvalidFixture;
    for (double c : f.color)
        if (!fin(c) || c < 0 || c > 1) return Error::InvalidFixture;
    if (f.beamAngleDeg <= 0 || f.beamAngleDeg > 120) return Error::InvalidFixture;
    if (f.intensity < 0 || f.intensity > 4) return Error::InvalidFixture;
    if (len(sub(f.aim, f.pos)) < 1e-6) return Error::InvalidFixture;
    // Fixture must sit in/near the venue volume (truss may overhang a bit).
    if (std::abs(f.pos.x) > venueW_ || std::abs(f.pos.z) > venueD_ ||
        f.pos.y < -1 || f.pos.y > venueH_ + 4)
        return Error::InvalidFixture;
    return Error::Ok;
}

Error Engine::validateOccluder(const Occluder& o) const {
    if (!fin(o.mn) || !fin(o.mx) || !fin(o.opacity))
        return Error::InvalidOccluder;
    if (o.mn.x >= o.mx.x || o.mn.y >= o.mx.y || o.mn.z >= o.mx.z)
        return Error::InvalidOccluder;
    if (o.opacity < 0 || o.opacity > 1) return Error::InvalidOccluder;
    if (o.kind.empty() || o.kind.size() > 32) return Error::InvalidOccluder;
    return Error::Ok;
}

Error Engine::addFixture(const Fixture& f) {
    if (fixtures_.size() >= kMaxFixtures) return fail(Error::TooManyFixtures);
    Error e = validateFixture(f);
    if (e != Error::Ok) return fail(e);
    fixtures_.push_back(f); dirty_ = true;
    return fail(Error::Ok);
}
Error Engine::removeFixture(size_t i) {
    if (i >= fixtures_.size()) return fail(Error::NotFound);
    fixtures_.erase(fixtures_.begin() + (long)i); dirty_ = true;
    return fail(Error::Ok);
}
Error Engine::clearFixtures() {
    fixtures_.clear(); dirty_ = true; return fail(Error::Ok);
}
Error Engine::addOccluder(const Occluder& o) {
    if (occluders_.size() >= kMaxOccluders) return fail(Error::TooManyOccluders);
    Error e = validateOccluder(o);
    if (e != Error::Ok) return fail(e);
    occluders_.push_back(o); dirty_ = true;
    return fail(Error::Ok);
}
Error Engine::removeOccluder(size_t i) {
    if (i >= occluders_.size()) return fail(Error::NotFound);
    occluders_.erase(occluders_.begin() + (long)i); dirty_ = true;
    return fail(Error::Ok);
}
Error Engine::clearOccluders() {
    occluders_.clear(); dirty_ = true; return fail(Error::Ok);
}
Error Engine::setMaster(double m) {
    if (!fin(m) || m < 0 || m > 1) return fail(Error::InvalidMaster);
    master_ = m; dirty_ = true; return fail(Error::Ok);
}
void Engine::setBlackout(bool on) { blackout_ = on; dirty_ = true; }
void Engine::setOccludersEnabled(bool on) { occludersOn_ = on; dirty_ = true; }

void Engine::buildDemo() {
    fixtures_.clear(); occluders_.clear();
    static const double kPal[6][3] = {{0.38, 0.40, 1.0}, {0.13, 0.83, 0.93},
        {1.0, 0.45, 0.75}, {1.0, 0.72, 0.30}, {0.45, 1.0, 0.65},
        {0.75, 0.55, 1.0}};
    for (int i = 0; i < demoCount_; i++) {
        double t = demoCount_ == 1 ? 0.5 : (double)i / (demoCount_ - 1);
        Fixture f;
        f.pos = {-6 + 12 * t, 6.0, 2.0};
        // Every 4th fixture washes the back wall; outer fixtures wash
        // the side walls (count>=6); the rest pool on the floor.
        if (demoCount_ >= 6 && i == 0)  // cross-wash opposite side wall
            f.aim = {venueW_ / 2, 2.6, -1 + demoAimShift_};
        else if (demoCount_ >= 6 && i == demoCount_ - 1)
            f.aim = {-venueW_ / 2, 2.6, -1 - demoAimShift_};
        else if (i % 4 == 3)
            f.aim = {-5 + 10 * t + demoAimShift_, 2.6, -venueD_ / 2};
        else
            f.aim = {-5 + 10 * t + demoAimShift_, 0, -1.6 - (i % 3)};
        f.beamAngleDeg = demoAngle_;
        f.intensity = demoIntensity_;
        f.color = {kPal[i % 6][0], kPal[i % 6][1], kPal[i % 6][2]};
        fixtures_.push_back(f);
    }
    occluders_ = {
        {{-2.2, 0, -3.2}, {2.2, 0.8, -1.2}, 1.0, "deck"},
        {{-6.2, 0, -5.4}, {-4.2, 1.7, -4.2}, 1.0, "backline"},
        {{4.4, 0, -5.0}, {6.4, 2.3, -3.6}, 1.0, "backline"},
        {{-0.3, 0, -5.6}, {0.3, 3.2, -5.0}, 0.85, "truss"},
    };
    dirty_ = true;
}
Error Engine::setDemoFixtureCount(int n) {
    if (n < 1 || n > 24) return fail(Error::InvalidParameter);
    demoCount_ = n; buildDemo(); return fail(Error::Ok);
}
Error Engine::setDemoBeamAngle(double deg) {
    if (!fin(deg) || deg <= 0 || deg > 120) return fail(Error::InvalidParameter);
    demoAngle_ = deg; buildDemo(); return fail(Error::Ok);
}
Error Engine::setDemoIntensity(double v) {
    if (!fin(v) || v < 0 || v > 4) return fail(Error::InvalidParameter);
    demoIntensity_ = v; buildDemo(); return fail(Error::Ok);
}
Error Engine::setDemoAimShift(double dx) {
    if (!fin(dx) || dx < -6 || dx > 6) return fail(Error::InvalidParameter);
    demoAimShift_ = dx; buildDemo(); return fail(Error::Ok);
}

void Engine::surfaceDims(Surface s, int& cols, int& rows,
                         double& wM, double& hM) const {
    switch (s) {
        case Surface::Floor: cols = floorCols_; rows = floorRows_;
            wM = venueW_; hM = venueD_; break;
        case Surface::BackWall: cols = wallCols_; rows = wallRows_;
            wM = venueW_; hM = venueH_; break;
        default: cols = sideCols_; rows = sideRows_;
            wM = venueD_; hM = venueH_; break;
    }
}
Vec3 Engine::surfaceNormal(Surface s) const {
    switch (s) {
        case Surface::Floor: return {0, 1, 0};
        case Surface::BackWall: return {0, 0, 1};
        case Surface::LeftWall: return {1, 0, 0};
        default: return {-1, 0, 0};
    }
}
// u01/v01 in [0,1]; v01=0 is back edge (floor) / top (walls).
Vec3 Engine::surfacePoint(Surface s, double u, double v) const {
    switch (s) {
        case Surface::Floor:
            return {-venueW_ / 2 + u * venueW_, 0, -venueD_ / 2 + v * venueD_};
        case Surface::BackWall:
            return {-venueW_ / 2 + u * venueW_, venueH_ * (1 - v), -venueD_ / 2};
        case Surface::LeftWall:
            return {-venueW_ / 2, venueH_ * (1 - v), -venueD_ / 2 + u * venueD_};
        default:
            return {venueW_ / 2, venueH_ * (1 - v), venueD_ / 2 - u * venueD_};
    }
}

bool Engine::poolFor(const Fixture& f, int idx, Surface s, Pool& out) const {
    Vec3 a = norm(sub(f.aim, f.pos));
    Vec3 n = surfaceNormal(s);
    double denom = dot(a, n);
    if (denom > -1e-6) return false;  // axis not heading at this plane
    Vec3 q0 = surfacePoint(s, 0, 0);
    double t = dot(sub(q0, f.pos), n) / denom;
    if (t <= 0) return false;
    Vec3 c{f.pos.x + a.x * t, f.pos.y + a.y * t, f.pos.z + a.z * t};
    int cols, rows; double wM, hM;
    surfaceDims(s, cols, rows, wM, hM);
    // Surface uv axes (metres, origin at u01=v01=0 corner).
    Vec3 uAxis = norm(sub(surfacePoint(s, 1, 0), q0));
    Vec3 vAxis = norm(sub(surfacePoint(s, 0, 1), q0));
    out.fixture = idx; out.surface = s;
    out.centerU = dot(sub(c, q0), uAxis);
    out.centerV = dot(sub(c, q0), vAxis);
    double half = f.beamAngleDeg * 0.5 * kPi / 180;
    double r = std::tan(half) * t;
    double elong = std::min(1.0 / std::max(-denom, 0.25), 4.0);
    out.radiusMinor = r;
    out.radiusMajor = r * elong;
    Vec3 p = sub(a, Vec3{n.x * denom, n.y * denom, n.z * denom});
    out.rotationDeg = len(p) < 1e-9 ? 0
        : std::atan2(dot(p, vAxis), dot(p, uAxis)) * 180 / kPi;
    out.throwM = t;
    double distF = std::min(1.0, (6.0 / std::max(t, 0.5)) *
                                     (6.0 / std::max(t, 0.5)));
    out.peak = f.intensity * (blackout_ ? 0 : master_) * (-denom) * distF;
    (void)cols; (void)rows; (void)wM; (void)hM;
    return true;
}

// Segment vs AABB slab test; returns transmission 0..1 over all occluders.
double Engine::transmission(Vec3 from, Vec3 to) const {
    if (!occludersOn_ || occluders_.empty()) return 1;
    Vec3 d = sub(to, from);
    double tr = 1;
    for (const auto& o : occluders_) {
        // Fixture mounted inside this box: it does not shadow itself.
        if (from.x > o.mn.x && from.x < o.mx.x && from.y > o.mn.y &&
            from.y < o.mx.y && from.z > o.mn.z && from.z < o.mx.z)
            continue;
        double tmin = 0, tmax = 1;
        const double f3[3] = {from.x, from.y, from.z};
        const double d3[3] = {d.x, d.y, d.z};
        const double lo[3] = {o.mn.x, o.mn.y, o.mn.z};
        const double hi[3] = {o.mx.x, o.mx.y, o.mx.z};
        bool hit = true;
        for (int k = 0; k < 3; k++) {
            if (std::abs(d3[k]) < 1e-12) {
                if (f3[k] < lo[k] || f3[k] > hi[k]) { hit = false; break; }
            } else {
                double t1 = (lo[k] - f3[k]) / d3[k];
                double t2 = (hi[k] - f3[k]) / d3[k];
                tmin = std::max(tmin, std::min(t1, t2));
                tmax = std::min(tmax, std::max(t1, t2));
                if (tmin > tmax) { hit = false; break; }
            }
        }
        // Ignore contact only at the surface endpoint itself.
        if (hit && tmax > 0.02 && tmin < 0.985) tr *= (1 - o.opacity);
        if (tr <= 0) return 0;
    }
    return tr;
}

const Frame& Engine::render() {
    if (!dirty_) return frame_;
    auto t0 = std::chrono::steady_clock::now();
    frame_ = Frame{};
    double scale = blackout_ ? 0 : master_;
    for (int si = 0; si < kSurfaceCount; si++) {
        Surface s = (Surface)si;
        auto& ras = frame_.surfaces[si];
        ras.surface = s;
        double wM, hM;
        surfaceDims(s, ras.cols, ras.rows, wM, hM);
        ras.rgb.assign((size_t)ras.cols * ras.rows, {0, 0, 0});
        frame_.totalCells += ras.cols * ras.rows;
        Vec3 n = surfaceNormal(s);
        std::vector<char> shadowed(ras.rgb.size(), 0);
        for (size_t fi = 0; fi < fixtures_.size(); fi++) {
            const Fixture& f = fixtures_[fi];
            Pool pool;
            bool hasPool = poolFor(f, (int)fi, s, pool);
            if (hasPool) frame_.pools.push_back(pool);
            if (scale <= 0 || f.intensity <= 0) continue;
            Vec3 axis = norm(sub(f.aim, f.pos));
            double half = f.beamAngleDeg * 0.5 * kPi / 180;
            double cosHalf = std::cos(half);
            // Conservative cell bbox from analytic ellipse; full surface
            // when the axis misses the plane (cone edge may still hit).
            int c0 = 0, c1 = ras.cols - 1, r0 = 0, r1 = ras.rows - 1;
            if (hasPool) {
                double rad = pool.radiusMajor * 1.2 + 0.3;
                c0 = std::max(0, (int)std::floor((pool.centerU - rad) / wM * ras.cols));
                c1 = std::min(ras.cols - 1, (int)std::ceil((pool.centerU + rad) / wM * ras.cols));
                r0 = std::max(0, (int)std::floor((pool.centerV - rad) / hM * ras.rows));
                r1 = std::min(ras.rows - 1, (int)std::ceil((pool.centerV + rad) / hM * ras.rows));
                if (c0 > c1 || r0 > r1) continue;
            }
            for (int row = r0; row <= r1; row++)
                for (int col = c0; col <= c1; col++) {
                    Vec3 p = surfacePoint(s, (col + 0.5) / ras.cols,
                                          (row + 0.5) / ras.rows);
                    Vec3 v = sub(p, f.pos);
                    double dist = len(v);
                    if (dist < 1e-9) continue;
                    double cosA = dot(v, axis) / dist;
                    if (cosA <= cosHalf) continue;
                    double u = (1 - cosA) / std::max(1 - cosHalf, 1e-12);
                    double prof = profile(std::sqrt(clamp01(u)));
                    if (prof <= 0) continue;
                    double incidence = clamp01(-dot(v, n) / dist);
                    if (incidence <= 0) continue;
                    double distF = std::min(1.0, (6.0 / std::max(dist, 0.5)) *
                                                     (6.0 / std::max(dist, 0.5)));
                    double base = f.intensity * scale * prof * incidence * distF;
                    // 2x2 deterministic occlusion sub-samples per cell.
                    double tr = 1;
                    if (occludersOn_ && !occluders_.empty()) {
                        tr = 0;
                        for (double dv : {-0.25, 0.25})
                            for (double du : {-0.25, 0.25}) {
                                Vec3 q = surfacePoint(
                                    s, (col + 0.5 + du) / ras.cols,
                                    (row + 0.5 + dv) / ras.rows);
                                tr += transmission(f.pos, q);
                            }
                        tr /= 4;
                        if (tr < 0.999 && base > 0.01)
                            shadowed[(size_t)row * ras.cols + col] = 1;
                    }
                    double v3 = base * tr;
                    auto& px = ras.rgb[(size_t)row * ras.cols + col];
                    for (int ch = 0; ch < 3; ch++)
                        px[ch] = (float)std::min(1.0, px[ch] + v3 * f.color[ch]);
                }
        }
        for (size_t i = 0; i < ras.rgb.size(); i++) {
            auto& px = ras.rgb[i];
            double lum = 0.2126 * px[0] + 0.7152 * px[1] + 0.0722 * px[2];
            frame_.peak = std::max({frame_.peak, (double)px[0],
                                    (double)px[1], (double)px[2]});
            frame_.totalEnergy += lum;
            if (lum > 0.02) frame_.litCells++;
            if (shadowed[i]) frame_.shadowedCells++;
        }
    }
    if (frame_.totalCells > 0) {
        frame_.meanLuminance = frame_.totalEnergy / frame_.totalCells;
        frame_.totalEnergy = frame_.meanLuminance;
    }
    uint64_t hash = 1469598103934665603ULL;
    for (auto& ras : frame_.surfaces)
        for (auto& px : ras.rgb)
            for (int ch = 0; ch < 3; ch++) {
                uint64_t q = (uint64_t)std::lround(clamp01(px[ch]) * 255);
                hash ^= q + 0x9e3779b97f4a7c15ULL + (hash << 6) + (hash >> 2);
            }
    char hb[32];
    std::snprintf(hb, sizeof hb, "%016llx", (unsigned long long)hash);
    frame_.checksum = hb;
    frame_.renderMs = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - t0).count();
    dirty_ = false;
    return frame_;
}

namespace {
void appendPixels(std::string& out, const SurfaceRaster& ras) {
    out += "[";
    char b[16];
    for (size_t i = 0; i < ras.rgb.size(); i++) {
        if (i) out += ",";
        auto& px = ras.rgb[i];
        auto g = [](float v) {
            return (int)std::lround(std::pow(clamp01(v), 0.55) * 255);
        };
        std::snprintf(b, sizeof b, "\"#%02x%02x%02x\"", g(px[0]), g(px[1]), g(px[2]));
        out += b;
    }
    out += "]";
}
const char* surfaceName(Surface s) {
    switch (s) {
        case Surface::Floor: return "floor";
        case Surface::BackWall: return "backWall";
        case Surface::LeftWall: return "leftWall";
        default: return "rightWall";
    }
}
}  // namespace

std::string Engine::stateJson() {
    const Frame& fr = render();
    std::string o = "{";
    o += "\"fixtureCount\":" + std::to_string(fixtures_.size());
    o += ",\"occluderCount\":" + std::to_string(occluders_.size());
    o += ",\"occludersOn\":" + std::string(occludersOn_ ? "true" : "false");
    o += ",\"master\":" + fmt("%.4f", master_);
    o += ",\"blackout\":" + std::string(blackout_ ? "true" : "false");
    o += ",\"beamAngleDeg\":" + fmt("%.2f", demoAngle_);
    o += ",\"intensity\":" + fmt("%.4f", demoIntensity_);
    o += ",\"aimShift\":" + fmt("%.3f", demoAimShift_);
    o += ",\"peak\":" + fmt("%.4f", fr.peak);
    o += ",\"meanLuminance\":" + fmt("%.5f", fr.meanLuminance);
    o += ",\"litCells\":" + std::to_string(fr.litCells);
    o += ",\"shadowedCells\":" + std::to_string(fr.shadowedCells);
    o += ",\"totalCells\":" + std::to_string(fr.totalCells);
    o += ",\"poolCount\":" + std::to_string(fr.pools.size());
    o += ",\"renderMs\":" + fmt("%.3f", fr.renderMs);
    o += ",\"checksum\":\"" + fr.checksum + "\"";
    o += ",\"method\":\"cone-plane ellipse, 2x2 ray-sampled AABB shadows, "
         "additive clamp; floor 96x64 back 96x32 sides 48x32 (declared)\"";
    o += ",\"disclaimer\":\"" + std::string(kDisclaimer) + "\"";
    o += ",\"pools\":[";
    for (size_t i = 0; i < fr.pools.size(); i++) {
        auto& p = fr.pools[i];
        if (i) o += ",";
        o += "{\"fixture\":" + std::to_string(p.fixture) +
             ",\"surface\":\"" + surfaceName(p.surface) + "\"" +
             ",\"centerU\":" + fmt("%.3f", p.centerU) +
             ",\"centerV\":" + fmt("%.3f", p.centerV) +
             ",\"radiusMinor\":" + fmt("%.3f", p.radiusMinor) +
             ",\"radiusMajor\":" + fmt("%.3f", p.radiusMajor) +
             ",\"rotationDeg\":" + fmt("%.2f", p.rotationDeg) +
             ",\"throwM\":" + fmt("%.3f", p.throwM) +
             ",\"peak\":" + fmt("%.4f", p.peak) + "}";
    }
    o += "]";
    const char* keys[4] = {"floor", "backWall", "leftWall", "rightWall"};
    for (int si = 0; si < kSurfaceCount; si++) {
        auto& ras = fr.surfaces[si];
        o += ",\"" + std::string(keys[si]) + "\":{\"cols\":" +
             std::to_string(ras.cols) + ",\"rows\":" + std::to_string(ras.rows) +
             ",\"pixels\":";
        appendPixels(o, ras);
        o += "}";
    }
    o += "}";
    stateCache_ = o;
    return o;
}

std::string Engine::saveJson() const {
    std::string o = "{\"venue\":[" + fmt("%.6f", venueW_) + "," +
        fmt("%.6f", venueD_) + "," + fmt("%.6f", venueH_) + "]" +
        ",\"master\":" + fmt("%.6f", master_) +
        ",\"blackout\":" + (blackout_ ? "true" : "false") +
        ",\"occludersOn\":" + (occludersOn_ ? "true" : "false") +
        ",\"fixtures\":[";
    for (size_t i = 0; i < fixtures_.size(); i++) {
        auto& f = fixtures_[i];
        if (i) o += ",";
        o += "{\"pos\":[" + fmt("%.6f", f.pos.x) + "," + fmt("%.6f", f.pos.y) +
             "," + fmt("%.6f", f.pos.z) + "],\"aim\":[" + fmt("%.6f", f.aim.x) +
             "," + fmt("%.6f", f.aim.y) + "," + fmt("%.6f", f.aim.z) +
             "],\"angle\":" + fmt("%.6f", f.beamAngleDeg) +
             ",\"intensity\":" + fmt("%.6f", f.intensity) + ",\"color\":[" +
             fmt("%.6f", f.color[0]) + "," + fmt("%.6f", f.color[1]) + "," +
             fmt("%.6f", f.color[2]) + "]}";
    }
    o += "],\"occluders\":[";
    for (size_t i = 0; i < occluders_.size(); i++) {
        auto& b = occluders_[i];
        if (i) o += ",";
        o += "{\"min\":[" + fmt("%.6f", b.mn.x) + "," + fmt("%.6f", b.mn.y) +
             "," + fmt("%.6f", b.mn.z) + "],\"max\":[" + fmt("%.6f", b.mx.x) +
             "," + fmt("%.6f", b.mx.y) + "," + fmt("%.6f", b.mx.z) +
             "],\"opacity\":" + fmt("%.6f", b.opacity) + ",\"kind\":\"" +
             b.kind + "\"}";
    }
    o += "]}";
    return o;
}

namespace {
// Minimal reader for saveJson's own fixed-shape format (atomic load).
bool numbersAfter(const std::string& s, size_t from, const char* key,
                  std::vector<double>& out, size_t count, size_t& next) {
    size_t k = s.find(key, from);
    if (k == std::string::npos) return false;
    size_t p = k + std::strlen(key);
    out.clear();
    for (size_t i = 0; i < count; i++) {
        while (p < s.size() && !(std::isdigit((unsigned char)s[p]) ||
               s[p] == '-' || s[p] == '.')) {
            if (s[p] == '}' || s[p] == ']') return false;
            p++;
        }
        char* end = nullptr;
        double v = std::strtod(s.c_str() + p, &end);
        if (end == s.c_str() + p || !std::isfinite(v)) return false;
        out.push_back(v);
        p = (size_t)(end - s.c_str());
    }
    next = p;
    return true;
}
size_t countKey(const std::string& s, const char* key) {
    size_t n = 0, p = 0;
    while ((p = s.find(key, p)) != std::string::npos) { n++; p += std::strlen(key); }
    return n;
}
}  // namespace

Error Engine::loadJson(const std::string& json) {
    if (json.size() < 2 || json.front() != '{' || json.back() != '}')
        return fail(Error::InvalidJson);
    Engine tmp;
    tmp.fixtures_.clear(); tmp.occluders_.clear();
    std::vector<double> v; size_t next = 0;
    if (!numbersAfter(json, 0, "\"venue\":", v, 3, next) ||
        tmp.setVenue(v[0], v[1], v[2]) != Error::Ok)
        return fail(Error::InvalidJson);
    if (!numbersAfter(json, 0, "\"master\":", v, 1, next) ||
        tmp.setMaster(v[0]) != Error::Ok)
        return fail(Error::InvalidJson);
    tmp.blackout_ = json.find("\"blackout\":true") != std::string::npos;
    tmp.occludersOn_ = json.find("\"occludersOn\":false") == std::string::npos;
    size_t nf = countKey(json, "\"pos\":");
    if (nf > kMaxFixtures) return fail(Error::InvalidJson);
    size_t p = 0;
    for (size_t i = 0; i < nf; i++) {
        Fixture f; std::vector<double> a;
        if (!numbersAfter(json, p, "\"pos\":", a, 3, p)) return fail(Error::InvalidJson);
        f.pos = {a[0], a[1], a[2]};
        if (!numbersAfter(json, p, "\"aim\":", a, 3, p)) return fail(Error::InvalidJson);
        f.aim = {a[0], a[1], a[2]};
        if (!numbersAfter(json, p, "\"angle\":", a, 1, p)) return fail(Error::InvalidJson);
        f.beamAngleDeg = a[0];
        if (!numbersAfter(json, p, "\"intensity\":", a, 1, p)) return fail(Error::InvalidJson);
        f.intensity = a[0];
        if (!numbersAfter(json, p, "\"color\":", a, 3, p)) return fail(Error::InvalidJson);
        f.color = {a[0], a[1], a[2]};
        if (tmp.addFixture(f) != Error::Ok) return fail(Error::InvalidJson);
    }
    size_t no = countKey(json, "\"min\":");
    if (no > kMaxOccluders) return fail(Error::InvalidJson);
    p = 0;
    for (size_t i = 0; i < no; i++) {
        Occluder b; std::vector<double> a;
        if (!numbersAfter(json, p, "\"min\":", a, 3, p)) return fail(Error::InvalidJson);
        b.mn = {a[0], a[1], a[2]};
        if (!numbersAfter(json, p, "\"max\":", a, 3, p)) return fail(Error::InvalidJson);
        b.mx = {a[0], a[1], a[2]};
        if (!numbersAfter(json, p, "\"opacity\":", a, 1, p)) return fail(Error::InvalidJson);
        b.opacity = a[0];
        size_t k = json.find("\"kind\":\"", p);
        if (k != std::string::npos) {
            size_t e = json.find('"', k + 8);
            if (e != std::string::npos && e - (k + 8) <= 32)
                b.kind = json.substr(k + 8, e - (k + 8));
            p = e == std::string::npos ? p : e;
        }
        if (tmp.addOccluder(b) != Error::Ok) return fail(Error::InvalidJson);
    }
    // Preserve demo-control params + grid of the live engine.
    tmp.demoCount_ = demoCount_; tmp.demoAngle_ = demoAngle_;
    tmp.demoIntensity_ = demoIntensity_; tmp.demoAimShift_ = demoAimShift_;
    tmp.floorCols_ = floorCols_; tmp.floorRows_ = floorRows_;
    tmp.wallCols_ = wallCols_; tmp.wallRows_ = wallRows_;
    tmp.sideCols_ = sideCols_; tmp.sideRows_ = sideRows_;
    tmp.dirty_ = true;
    *this = tmp;
    return fail(Error::Ok);
}

}  // namespace lumen::lightpool

using lumen::lightpool::Engine;
using lumen::lightpool::Error;
static Engine* eng(void* p) { return static_cast<Engine*>(p); }
static thread_local std::string g_buf, g_err, g_save;

extern "C" {
void* lumen_lightpool_create_demo() { return new Engine(); }
void lumen_lightpool_destroy(void* e) { delete eng(e); }
const char* lumen_lightpool_state_json(void* e) {
    if (!e) return "{}";
    g_buf = eng(e)->stateJson();
    return g_buf.c_str();
}
const char* lumen_lightpool_last_error(void* e) {
    g_err = e ? eng(e)->lastErrorText() : "null engine";
    return g_err.c_str();
}
const char* lumen_lightpool_save(void* e) {
    g_save = e ? eng(e)->saveJson() : "";
    return g_save.c_str();
}
int lumen_lightpool_load(void* e, const char* j) {
    return e && j && eng(e)->loadJson(j) == Error::Ok;
}
int lumen_lightpool_set_fixture_count(void* e, int n) {
    return e && eng(e)->setDemoFixtureCount(n) == Error::Ok;
}
int lumen_lightpool_set_beam_angle(void* e, double d) {
    return e && eng(e)->setDemoBeamAngle(d) == Error::Ok;
}
int lumen_lightpool_set_intensity(void* e, double v) {
    return e && eng(e)->setDemoIntensity(v) == Error::Ok;
}
int lumen_lightpool_set_aim_shift(void* e, double dx) {
    return e && eng(e)->setDemoAimShift(dx) == Error::Ok;
}
int lumen_lightpool_set_master(void* e, double m) {
    return e && eng(e)->setMaster(m) == Error::Ok;
}
int lumen_lightpool_set_blackout(void* e, int on) {
    if (!e) return 0;
    eng(e)->setBlackout(on != 0);
    return 1;
}
int lumen_lightpool_set_occluders(void* e, int on) {
    if (!e) return 0;
    eng(e)->setOccludersEnabled(on != 0);
    return 1;
}
}

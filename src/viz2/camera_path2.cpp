// LUMEN viz2 — camera paths depth. See header. Demo mode only.
#include "lumen/viz2/camera_path2.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::viz2 {
namespace {
using modules::clamp01;
using modules::clampd;
using modules::deg2rad;
using modules::lerp;
using modules::rad2deg;
bool finite(double v) { return std::isfinite(v); }
double sane(double v, double fallback) { return finite(v) ? v : fallback; }
Vec3 lerpVec(Vec3 a, Vec3 b, double t) {
    return {lerp(a.x, b.x, t), lerp(a.y, b.y, t), lerp(a.z, b.z, t)};
}
Vec3 cross(Vec3 a, Vec3 b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z,
            a.x * b.y - a.y * b.x};
}
// Same time mapping as render2 (Clamp/Loop/PingPong over key timebase).
double mapTime(const CameraPath& p, double timeSec) {
    if (p.keys.empty()) return 0;
    const double start = p.keys.front().timeSec, dur = p.duration();
    if (dur <= 0) return start;
    double t = sane(timeSec, start) - start;
    switch (p.loop) {
        case LoopMode::Clamp: t = clampd(t, 0, dur); break;
        case LoopMode::Loop:
            t = std::fmod(t, dur);
            if (t < 0) t += dur;
            break;
        case LoopMode::PingPong: {
            const double period = 2 * dur;
            t = std::fmod(t, period);
            if (t < 0) t += period;
            if (t > dur) t = period - t;
            break;
        }
    }
    return start + t;
}
// Critically-damped spring (frame-rate independent), tau = time constant.
double smoothDamp(double cur, double target, double& vel, double tau,
                  double dt) {
    if (tau <= 1e-6 || dt <= 0) { vel = 0; return target; }
    const double omega = 2.0 / tau;
    const double x = omega * dt;
    const double expf = 1.0 / (1.0 + x + 0.48 * x * x + 0.235 * x * x * x);
    const double change = cur - target;
    const double temp = (vel + omega * change) * dt;
    vel = (vel - omega * temp) * expf;
    double out = target + (change + temp) * expf;
    if ((target - cur > 0) == (out > target)) { out = target; vel = 0; }
    return out;
}
Vec3 smoothDampVec(Vec3 cur, Vec3 target, Vec3& vel, double tau, double dt) {
    return {smoothDamp(cur.x, target.x, vel.x, tau, dt),
            smoothDamp(cur.y, target.y, vel.y, tau, dt),
            smoothDamp(cur.z, target.z, vel.z, tau, dt)};
}
std::string encodeField(const std::string& s) {
    if (s.empty()) return "-";
    std::string out;
    char buf[8];
    for (unsigned char c : s) {
        if (std::isalnum(c) || c == '-' || c == '.' || c == '_')
            out += static_cast<char>(c);
        else {
            std::snprintf(buf, sizeof buf, "%%%02X", c);
            out += buf;
        }
    }
    return out;
}
std::optional<std::string> decodeField(const std::string& s) {
    if (s == "-") return std::string{};
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%') {
            if (i + 2 >= s.size()) return std::nullopt;
            unsigned v = 0;
            if (std::sscanf(s.c_str() + i + 1, "%2x", &v) != 1)
                return std::nullopt;
            out += static_cast<char>(v);
            i += 2;
        } else out += s[i];
    }
    return out;
}
} // namespace

// ---------------------------------------------------------- ArcLengthTable
ArcLengthTable::ArcLengthTable(const CameraPath& path, int samples) {
    rebuild(path, samples);
}
void ArcLengthTable::rebuild(const CameraPath& path, int samples) {
    path_ = render2::sanitizePath(path);
    times_.clear();
    cum_.clear();
    if (path_.keys.size() < 2 || path_.duration() <= 0) return;
    samples = std::clamp(samples, 8, 65536);
    times_.reserve(samples + 1);
    cum_.reserve(samples + 1);
    const double t0 = path_.keys.front().timeSec, dur = path_.duration();
    Vec3 prev = path_.sample(t0).position;
    double acc = 0;
    for (int i = 0; i <= samples; ++i) {
        const double t = t0 + dur * i / samples;
        const Vec3 pos = path_.sample(t).position;
        if (i > 0) acc += (pos - prev).length();
        times_.push_back(t);
        cum_.push_back(acc);
        prev = pos;
    }
}
double ArcLengthTable::timeAtDistance(double distM) const {
    if (empty()) return path_.keys.empty() ? 0.0 : path_.keys.front().timeSec;
    const double want = clampd(sane(distM, 0), 0, totalLengthM());
    const auto it = std::lower_bound(cum_.begin(), cum_.end(), want);
    if (it == cum_.begin()) return times_.front();
    if (it == cum_.end()) return times_.back();
    const std::size_t i = static_cast<std::size_t>(it - cum_.begin());
    const double seg = cum_[i] - cum_[i - 1];
    const double frac = seg > 1e-12 ? (want - cum_[i - 1]) / seg : 0.0;
    return lerp(times_[i - 1], times_[i], frac);
}
double ArcLengthTable::distanceAtTime(double timeSec) const {
    if (empty()) return 0;
    const double t = clampd(sane(timeSec, times_.front()), times_.front(),
                            times_.back());
    const auto it = std::lower_bound(times_.begin(), times_.end(), t);
    if (it == times_.begin()) return 0;
    if (it == times_.end()) return totalLengthM();
    const std::size_t i = static_cast<std::size_t>(it - times_.begin());
    const double span = times_[i] - times_[i - 1];
    const double frac = span > 1e-12 ? (t - times_[i - 1]) / span : 0.0;
    return lerp(cum_[i - 1], cum_[i], frac);
}
Camera ArcLengthTable::sampleByDistance(double distM) const {
    if (empty()) return path_.sample(0);
    return path_.sample(timeAtDistance(distM));
}
Camera ArcLengthTable::sampleConstantSpeed(double timeSec) const {
    if (empty()) return path_.sample(timeSec);
    const double t = mapTime(path_, timeSec);
    const double frac = (t - times_.front()) / path_.duration();
    return sampleByDistance(frac * totalLengthM());
}
double ArcLengthTable::speedAt(double timeSec) const {
    if (empty()) return 0;
    const double t = mapTime(path_, timeSec);
    const double eps = std::min(0.05, path_.duration() * 0.01);
    const double a = distanceAtTime(std::max(times_.front(), t - eps));
    const double b = distanceAtTime(std::min(times_.back(), t + eps));
    const double span = std::min(times_.back(), t + eps) -
                        std::max(times_.front(), t - eps);
    return span > 1e-9 ? (b - a) / span : 0.0;
}

// ------------------------------------------------------------------ player
const char* toString(PlayState s) {
    switch (s) {
        case PlayState::Stopped: return "stopped";
        case PlayState::Playing: return "playing";
        case PlayState::Paused: return "paused";
        case PlayState::Finished: return "finished";
    }
    return "stopped";
}
PathPlayer::PathPlayer(CameraPath path, std::vector<PathMarker> markers) {
    setPath(std::move(path), std::move(markers));
}
void PathPlayer::setPath(CameraPath path, std::vector<PathMarker> markers) {
    path_ = render2::sanitizePath(std::move(path));
    markers_ = std::move(markers);
    std::stable_sort(markers_.begin(), markers_.end(),
                     [](const PathMarker& a, const PathMarker& b) {
                         return a.timeSec < b.timeSec;
                     });
    table_.rebuild(path_);
    state_ = PlayState::Stopped;
    pingDir_ = +1;
    time_ = path_.keys.empty() ? 0.0 : path_.keys.front().timeSec;
}
double PathPlayer::progress01() const {
    if (path_.duration() <= 0) return 0;
    return clamp01((time_ - path_.keys.front().timeSec) / path_.duration());
}
void PathPlayer::play() {
    if (state_ == PlayState::Finished)
        time_ = rate_ < 0 && !path_.keys.empty() ? path_.keys.back().timeSec
                : path_.keys.empty() ? 0.0 : path_.keys.front().timeSec;
    if (path_.duration() <= 0) { state_ = PlayState::Finished; return; }
    state_ = PlayState::Playing;
}
void PathPlayer::pause() {
    if (state_ == PlayState::Playing) state_ = PlayState::Paused;
}
void PathPlayer::stop() {
    state_ = PlayState::Stopped;
    pingDir_ = +1;
    time_ = path_.keys.empty() ? 0.0 : path_.keys.front().timeSec;
}
void PathPlayer::seek(double timeSec) {
    if (path_.keys.empty()) return;
    time_ = clampd(sane(timeSec, time_), path_.keys.front().timeSec,
                   path_.keys.back().timeSec);
    if (state_ == PlayState::Finished &&
        time_ < path_.keys.back().timeSec)
        state_ = PlayState::Paused;
}
void PathPlayer::setRate(double rate) { rate_ = clampd(sane(rate, 1.0), -8, 8); }
std::optional<PathMarker> PathPlayer::nextMarker() const {
    for (const auto& m : markers_)
        if (m.timeSec > time_ + 1e-9) return m;
    return std::nullopt;
}
std::vector<PathMarker> PathPlayer::advance(double dtSec) {
    std::vector<PathMarker> fired;
    if (state_ != PlayState::Playing || path_.duration() <= 0) return fired;
    double remaining = std::max(0.0, sane(dtSec, 0)) * rate_; // signed seconds
    const double start = path_.keys.front().timeSec;
    const double end = path_.keys.back().timeSec;
    int guard = 0;
    while (std::abs(remaining) > 1e-12 && guard++ < 10000) {
        const int dir = (remaining > 0 ? +1 : -1) * pingDir_;
        const double boundary = dir > 0 ? end : start;
        const double toBoundary = std::abs(boundary - time_);
        const double step = std::min(std::abs(remaining), toBoundary);
        if (step > 1e-12) {
            const double from = time_, to = time_ + dir * step;
            // Collect crossed markers in travel order.
            std::vector<PathMarker> crossed;
            for (const auto& m : markers_) {
                const bool hit = dir > 0
                    ? (m.timeSec > from + 1e-9 && m.timeSec <= to + 1e-9)
                    : (m.timeSec < from - 1e-9 && m.timeSec >= to - 1e-9);
                if (hit) crossed.push_back(m);
            }
            if (dir < 0) std::reverse(crossed.begin(), crossed.end());
            fired.insert(fired.end(), crossed.begin(), crossed.end());
            time_ = to;
            remaining -= (remaining > 0 ? step : -step);
        }
        if (std::abs(time_ - boundary) <= 1e-9) {
            if (std::abs(remaining) <= 1e-12) {
                if (path_.loop == LoopMode::Clamp)
                    state_ = PlayState::Finished;
                break;
            }
            switch (path_.loop) {
                case LoopMode::Clamp:
                    state_ = PlayState::Finished;
                    remaining = 0;
                    break;
                case LoopMode::Loop: {
                    time_ = dir > 0 ? start : end;
                    // Marker sitting exactly on the wrap point fires now.
                    for (const auto& m : markers_)
                        if (std::abs(m.timeSec - time_) <= 1e-9)
                            fired.push_back(m);
                    break;
                }
                case LoopMode::PingPong:
                    pingDir_ = -pingDir_;
                    break;
            }
        }
    }
    return fired;
}

// -------------------------------------------------------------------- rig
const char* toString(LookMode m) {
    switch (m) {
        case LookMode::Keyframed: return "keyframed";
        case LookMode::FixedTarget: return "fixed-target";
        case LookMode::TrackPoint: return "track-point";
        case LookMode::LookAhead: return "look-ahead";
    }
    return "keyframed";
}
Vec3 pathTangent(const CameraPath& path, double timeSec, double epsSec) {
    const double eps = std::max(1e-4, sane(epsSec, 0.05));
    const Vec3 d = path.sample(timeSec + eps).position -
                   path.sample(timeSec - eps).position;
    return d.length() > 1e-9 ? d.normalized() : Vec3{};
}
Vec3 resolveKeepOut(Vec3 p, const std::vector<Aabb>& boxes, double minHeightM,
                    double* correctionM) {
    const Vec3 orig = p;
    for (int iter = 0; iter < 4; ++iter) {
        bool moved = false;
        for (const Aabb& b : boxes) {
            if (!b.valid) continue;
            if (p.x < b.min.x || p.x > b.max.x || p.y < b.min.y ||
                p.y > b.max.y || p.z < b.min.z || p.z > b.max.z)
                continue;
            // Push out through the nearest face.
            const double dxl = p.x - b.min.x, dxr = b.max.x - p.x;
            const double dyl = p.y - b.min.y, dyr = b.max.y - p.y;
            const double dzl = p.z - b.min.z, dzr = b.max.z - p.z;
            const double m = std::min({dxl, dxr, dyl, dyr, dzl, dzr});
            if (m == dxl) p.x = b.min.x - 1e-4;
            else if (m == dxr) p.x = b.max.x + 1e-4;
            else if (m == dyl) p.y = b.min.y - 1e-4;
            else if (m == dyr) p.y = b.max.y + 1e-4;
            else if (m == dzl) p.z = b.min.z - 1e-4;
            else p.z = b.max.z + 1e-4;
            moved = true;
        }
        if (!moved) break;
    }
    if (finite(minHeightM)) p.y = std::max(p.y, minHeightM);
    if (correctionM) *correctionM = (p - orig).length();
    return p;
}
RigResult CameraRig2::update(const Camera& raw, double dtSec, Vec3 trackPoint,
                             Vec3 tangent) {
    RigResult out;
    const double dt = clampd(sane(dtSec, 0), 0, 1.0);
    Vec3 wantTarget = raw.target;
    switch (cfg_.mode) {
        case LookMode::Keyframed: break;
        case LookMode::FixedTarget: wantTarget = cfg_.fixedTarget; break;
        case LookMode::TrackPoint: wantTarget = trackPoint; break;
        case LookMode::LookAhead:
            if (tangent.length() > 1e-9)
                wantTarget = raw.position +
                             tangent.normalized() *
                                 std::max(0.1, sane(cfg_.lookAheadM, 4.0));
            break;
    }
    if (!primed_) {
        pos_ = raw.position; tgt_ = wantTarget; fov_ = raw.fovDeg;
        posVel_ = tgtVel_ = {}; fovVel_ = 0;
        primed_ = true;
    } else if (dt > 0) {
        pos_ = smoothDampVec(pos_, raw.position, posVel_, cfg_.posSmoothSec, dt);
        tgt_ = smoothDampVec(tgt_, wantTarget, tgtVel_, cfg_.targetSmoothSec, dt);
        fov_ = smoothDamp(fov_, raw.fovDeg, fovVel_, cfg_.fovSmoothSec, dt);
    }
    double correction = 0;
    Vec3 pos = resolveKeepOut(pos_, cfg_.keepOut, cfg_.minHeightM, &correction);
    out.correctionM = correction;
    out.pushedOut = correction > 1e-9;
    // Direction with angular-rate limit.
    Vec3 toTgt = tgt_ - pos;
    double dist = toTgt.length();
    Vec3 dir = dist > 1e-9 ? toTgt.normalized() : prevDir_;
    if (dist <= 1e-9) dist = 1.0;
    if (cfg_.maxAngularDegPerSec > 0 && dt > 0) {
        const double cosA = clampd(prevDir_.dot(dir), -1, 1);
        const double angle = std::acos(cosA);
        const double maxStep = deg2rad(cfg_.maxAngularDegPerSec) * dt;
        if (angle > maxStep && angle > 1e-9) {
            Vec3 axis = cross(prevDir_, dir);
            if (axis.length() < 1e-9) axis = {0, 1, 0};
            axis = axis.normalized();
            // Rodrigues rotation of prevDir toward dir by maxStep.
            const double c = std::cos(maxStep), s = std::sin(maxStep);
            dir = (prevDir_ * c + cross(axis, prevDir_) * s +
                   axis * (axis.dot(prevDir_) * (1 - c)))
                      .normalized();
            out.angularClamped = true;
        }
    }
    prevDir_ = dir;
    out.camera = raw;
    out.camera.position = pos;
    out.camera.target = pos + dir * dist;
    out.camera.fovDeg = clampd(fov_, 5, 170);
    return out;
}

// --------------------------------------------------------------- analysis
PathAnalysis analyzePath(const CameraPath& path,
                         const std::vector<Aabb>& keepOut, int samples) {
    PathAnalysis a;
    CameraPath p = render2::sanitizePath(path);
    a.durationSec = p.duration();
    if (p.keys.empty()) { a.warnings.push_back("path has no keyframes"); return a; }
    a.fovMinDeg = a.fovMaxDeg = p.keys.front().fovDeg;
    for (const auto& k : p.keys) {
        a.fovMinDeg = std::min(a.fovMinDeg, k.fovDeg);
        a.fovMaxDeg = std::max(a.fovMaxDeg, k.fovDeg);
    }
    if (p.keys.size() < 2 || a.durationSec <= 0) {
        a.warnings.push_back("path has fewer than 2 keyframes / zero duration");
        const Vec3 pos = p.sample(0).position;
        a.minHeightM = a.maxHeightM = pos.y;
        return a;
    }
    samples = std::clamp(samples, 16, 20000);
    const double t0 = p.keys.front().timeSec, dt = a.durationSec / samples;
    std::vector<Vec3> pos(samples + 1), dir(samples + 1);
    a.minHeightM = 1e30; a.maxHeightM = -1e30;
    if (!keepOut.empty()) a.minClearanceM = 1e30;
    for (int i = 0; i <= samples; ++i) {
        const Camera c = p.sample(t0 + dt * i);
        pos[i] = c.position;
        const Vec3 d = c.target - c.position;
        dir[i] = d.length() > 1e-9 ? d.normalized() : Vec3{0, 0, -1};
        a.minHeightM = std::min(a.minHeightM, pos[i].y);
        a.maxHeightM = std::max(a.maxHeightM, pos[i].y);
        for (const Aabb& b : keepOut) {
            if (!b.valid) continue;
            const Vec3 q{clampd(pos[i].x, b.min.x, b.max.x),
                         clampd(pos[i].y, b.min.y, b.max.y),
                         clampd(pos[i].z, b.min.z, b.max.z)};
            a.minClearanceM = std::min(a.minClearanceM, (pos[i] - q).length());
        }
        if (i > 0) a.lengthM += (pos[i] - pos[i - 1]).length();
    }
    a.meanSpeedMps = a.lengthM / a.durationSec;
    std::vector<Vec3> vel(samples), acc(samples > 1 ? samples - 1 : 0);
    for (int i = 0; i < samples; ++i) {
        vel[i] = (pos[i + 1] - pos[i]) * (1.0 / dt);
        a.maxSpeedMps = std::max(a.maxSpeedMps, vel[i].length());
        const double cosA = clampd(dir[i].dot(dir[i + 1]), -1, 1);
        a.maxAngularDegPerSec = std::max(
            a.maxAngularDegPerSec, rad2deg(std::acos(cosA)) / dt);
    }
    for (std::size_t i = 0; i < acc.size(); ++i) {
        acc[i] = (vel[i + 1] - vel[i]) * (1.0 / dt);
        a.maxAccelMps2 = std::max(a.maxAccelMps2, acc[i].length());
        if (i > 0)
            a.maxJerkMps3 = std::max(
                a.maxJerkMps3, ((acc[i] - acc[i - 1]) * (1.0 / dt)).length());
    }
    if (a.maxSpeedMps > 3.0) a.warnings.push_back("camera speed exceeds 3 m/s");
    if (a.maxAccelMps2 > 5.0) a.warnings.push_back("camera acceleration exceeds 5 m/s^2");
    if (a.maxAngularDegPerSec > 60.0) a.warnings.push_back("pan/tilt rate exceeds 60 deg/s");
    if (a.minHeightM < 0.3) a.warnings.push_back("camera goes below 0.3 m height");
    if (a.minClearanceM >= 0 && a.minClearanceM < 0.5)
        a.warnings.push_back("camera passes within 0.5 m of a keep-out volume");
    if (a.fovMaxDeg - a.fovMinDeg > 40.0)
        a.warnings.push_back("FOV swing exceeds 40 deg (dolly-zoom?)");
    return a;
}

// ------------------------------------------------------------- generators
namespace {
render2::CameraKeyframe key(double t, Vec3 pos, Vec3 tgt, double fov = 50) {
    render2::CameraKeyframe k;
    k.timeSec = t; k.position = pos; k.target = tgt; k.fovDeg = fov;
    k.easeToNext = render2::Ease::Linear;
    return k;
}
} // namespace
CameraPath presetFigureEight(Vec3 center, double widthM, double depthM,
                             double heightM, double durationSec) {
    CameraPath p;
    p.name = "figure-eight";
    p.loop = LoopMode::Loop;
    const double dur = std::max(1.0, sane(durationSec, 24));
    const int n = 32;
    for (int i = 0; i <= n; ++i) {
        const double t = modules::kPi * 2 * (i % n) / n;
        Vec3 pos{center.x + widthM * std::sin(t),
                 heightM + 0.4 * std::sin(2 * t),
                 center.z + depthM * std::sin(t) * std::cos(t)};
        p.keys.push_back(key(dur * i / n, pos, center));
    }
    return p;
}
CameraPath presetDollyZoom(Vec3 from, Vec3 to, Vec3 subject,
                           double fovAtFromDeg, double durationSec) {
    CameraPath p;
    p.name = "dolly-zoom";
    p.loop = LoopMode::Clamp;
    const double dur = std::max(0.5, sane(durationSec, 8));
    const double fov0 = clampd(sane(fovAtFromDeg, 35), 8, 120);
    const double dist0 = std::max(0.5, (subject - from).length());
    const double k = std::tan(deg2rad(fov0) / 2) * dist0; // const framing
    const int n = 8;
    for (int i = 0; i <= n; ++i) {
        const double f = static_cast<double>(i) / n;
        const Vec3 pos = lerpVec(from, to, f);
        const double dist = std::max(0.5, (subject - pos).length());
        const double fov = clampd(rad2deg(2 * std::atan(k / dist)), 8, 140);
        auto kf = key(dur * f, pos, subject, fov);
        kf.easeToNext = render2::Ease::SmoothStep;
        p.keys.push_back(kf);
    }
    return p;
}
CameraPath presetFlythrough(const std::vector<Vec3>& waypoints,
                            Vec3 stageCenter, double durationSec,
                            double fovDeg) {
    CameraPath p;
    p.name = "flythrough";
    p.loop = LoopMode::Clamp;
    if (waypoints.empty()) return p;
    const double dur = std::max(1.0, sane(durationSec, 16));
    const std::size_t n = waypoints.size();
    for (std::size_t i = 0; i < n; ++i) {
        const double t = n == 1 ? 0.0 : dur * static_cast<double>(i) / (n - 1);
        const Vec3 next = i + 1 < n ? waypoints[i + 1] : stageCenter;
        const Vec3 tgt = lerpVec(next, stageCenter, 0.5);
        auto kf = key(t, waypoints[i], tgt, clampd(sane(fovDeg, 50), 10, 120));
        kf.easeToNext = render2::Ease::SmoothStep;
        p.keys.push_back(kf);
    }
    return p;
}

// ---------------------------------------------------------- serialization
std::string serializePath(const CameraPath& path,
                          const std::vector<PathMarker>& markers) {
    std::ostringstream os;
    os.setf(std::ios::fixed); os.precision(6);
    os << "LUMEN-CAMPATH2\n";
    os << "name " << encodeField(path.name) << "\n";
    os << "loop " << (path.loop == LoopMode::Loop ? "loop"
                      : path.loop == LoopMode::PingPong ? "pingpong" : "clamp")
       << "\n";
    os << "aspect " << path.aspect << "\n";
    for (const auto& k : path.keys)
        os << "key " << k.timeSec << ' ' << k.position.x << ' ' << k.position.y
           << ' ' << k.position.z << ' ' << k.target.x << ' ' << k.target.y
           << ' ' << k.target.z << ' ' << k.fovDeg << ' ' << k.rollDeg << ' '
           << static_cast<int>(k.easeToNext) << "\n";
    for (const auto& m : markers)
        os << "marker " << m.timeSec << ' ' << encodeField(m.name) << ' '
           << encodeField(m.payload) << "\n";
    os << "end\n";
    return os.str();
}
std::optional<ParsedPath> parsePath(const std::string& text,
                                    std::string* error) {
    auto fail = [&](const std::string& e) -> std::optional<ParsedPath> {
        if (error) *error = e;
        return std::nullopt;
    };
    std::istringstream is(text);
    std::string line;
    if (!std::getline(is, line) || line.rfind("LUMEN-CAMPATH2", 0) != 0)
        return fail("missing LUMEN-CAMPATH2 header");
    ParsedPath out;
    bool sawEnd = false;
    while (std::getline(is, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line);
        std::string tag;
        ls >> tag;
        if (tag == "end") { sawEnd = true; break; }
        if (tag == "name") {
            std::string v; ls >> v;
            auto d = decodeField(v);
            if (!d) return fail("bad name field");
            out.path.name = *d;
        } else if (tag == "loop") {
            std::string v; ls >> v;
            if (v == "loop") out.path.loop = LoopMode::Loop;
            else if (v == "pingpong") out.path.loop = LoopMode::PingPong;
            else if (v == "clamp") out.path.loop = LoopMode::Clamp;
            else return fail("unknown loop mode: " + v);
        } else if (tag == "aspect") {
            if (!(ls >> out.path.aspect) || !finite(out.path.aspect) ||
                out.path.aspect <= 0)
                return fail("bad aspect");
        } else if (tag == "key") {
            render2::CameraKeyframe k;
            int ease = 0;
            if (!(ls >> k.timeSec >> k.position.x >> k.position.y >>
                  k.position.z >> k.target.x >> k.target.y >> k.target.z >>
                  k.fovDeg >> k.rollDeg >> ease))
                return fail("malformed key line");
            if (!finite(k.timeSec) || !finite(k.position.x) ||
                !finite(k.fovDeg))
                return fail("non-finite key value");
            if (ease < 0 || ease > 4) return fail("ease out of range");
            k.easeToNext = static_cast<render2::Ease>(ease);
            out.path.keys.push_back(k);
        } else if (tag == "marker") {
            PathMarker m;
            std::string n, pl;
            if (!(ls >> m.timeSec >> n >> pl) || !finite(m.timeSec))
                return fail("malformed marker line");
            auto dn = decodeField(n), dp = decodeField(pl);
            if (!dn || !dp) return fail("bad marker field encoding");
            m.name = *dn; m.payload = *dp;
            out.markers.push_back(m);
        } else return fail("unknown tag: " + tag);
    }
    if (!sawEnd) return fail("missing end line");
    out.path = render2::sanitizePath(out.path);
    std::stable_sort(out.markers.begin(), out.markers.end(),
                     [](const PathMarker& a, const PathMarker& b) {
                         return a.timeSec < b.timeSec;
                     });
    return out;
}

} // namespace lumen::viz2

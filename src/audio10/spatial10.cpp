// LUMEN audio10 spatial depth. See spatial10.hpp for conventions.
#include "lumen/audio10/spatial10.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>

namespace lumen::audio10 {
namespace {
const double PI = 3.14159265358979323846;
double rad(double deg) { return deg * PI / 180.0; }
double deg(double r) { return r * 180.0 / PI; }
double clampd(double v, double lo, double hi) {
    return std::isfinite(v) ? std::min(hi, std::max(lo, v)) : lo;
}
double wrap180(double a) {
    while (a > 180.0) a -= 360.0;
    while (a <= -180.0) a += 360.0;
    return a;
}
std::array<double, 3> dirVec(double azDeg, double elDeg) {
    double az = rad(azDeg), el = rad(clampd(elDeg, -90, 90));
    return {std::cos(el) * std::cos(az), std::cos(el) * std::sin(az),
            std::sin(el)};
}
} // namespace

std::vector<Speaker> layoutStereo() { return {{"L", 30, 0}, {"R", -30, 0}}; }
std::vector<Speaker> layout51() {
    return {{"L", 30, 0}, {"R", -30, 0}, {"C", 0, 0},
            {"Ls", 110, 0}, {"Rs", -110, 0}};
}
std::vector<Speaker> layout71() {
    return {{"L", 30, 0}, {"R", -30, 0}, {"C", 0, 0}, {"Lss", 90, 0},
            {"Rss", -90, 0}, {"Lrs", 150, 0}, {"Rrs", -150, 0}};
}
std::vector<Speaker> layoutRing(int count) {
    count = std::min(64, std::max(1, count));
    std::vector<Speaker> out;
    for (int i = 0; i < count; ++i)
        out.push_back({"S" + std::to_string(i), wrap180(360.0 * i / count), 0});
    return out;
}

std::vector<double> vbapGains(const std::vector<Speaker>& layout,
                              double azimuthDeg, double spread01) {
    std::vector<double> gains(layout.size(), 0.0);
    if (layout.empty()) return gains;
    spread01 = clampd(spread01, 0.0, 1.0);
    if (layout.size() == 1) { gains[0] = 1.0; return gains; }
    double az = wrap180(azimuthDeg);
    // Find bracketing pair: speakers sorted by azimuth, source between
    // consecutive pair (wrapping). Solve 2x2 VBAP system, keep positives.
    std::vector<int> order(layout.size());
    for (std::size_t i = 0; i < order.size(); ++i) order[i] = int(i);
    std::sort(order.begin(), order.end(), [&](int a, int b) {
        return wrap180(layout[a].azimuthDeg) < wrap180(layout[b].azimuthDeg);
    });
    int i1 = order.back(), i2 = order.front();
    for (std::size_t k = 0; k < order.size(); ++k) {
        double a1 = wrap180(layout[order[k]].azimuthDeg);
        double a2 = wrap180(layout[order[(k + 1) % order.size()]].azimuthDeg);
        double span = wrap180(a2 - a1); if (span < 0) span += 360.0;
        double rel = wrap180(az - a1); if (rel < 0) rel += 360.0;
        if (rel <= span) { i1 = order[k]; i2 = order[(k + 1) % order.size()]; break; }
    }
    auto d1 = dirVec(layout[i1].azimuthDeg, 0);
    auto d2 = dirVec(layout[i2].azimuthDeg, 0);
    auto p = dirVec(az, 0);
    double det = d1[0] * d2[1] - d1[1] * d2[0];
    double g1 = 1.0, g2 = 0.0;
    if (std::abs(det) > 1e-9) {
        g1 = (p[0] * d2[1] - p[1] * d2[0]) / det;
        g2 = (d1[0] * p[1] - d1[1] * p[0]) / det;
    }
    gains[std::size_t(i1)] = std::max(0.0, g1);
    gains[std::size_t(i2)] = std::max(0.0, g2);
    if (spread01 > 0) {
        double uni = 1.0 / std::sqrt(double(layout.size()));
        for (double& g : gains) g = (1.0 - spread01) * g + spread01 * uni;
    }
    double power = 0;
    for (double g : gains) power += g * g;
    if (power > 0) for (double& g : gains) g /= std::sqrt(power);
    return gains;
}

FoaSample foaEncodeSample(double s, double az, double el) {
    auto d = dirVec(az, el);
    return {s, s * d[0], s * d[1], s * d[2]};
}
FoaBuffer foaEncode(std::span<const float> mono, double az, double el) {
    FoaBuffer f;
    if (mono.empty()) return f;
    f.w.assign(mono.size(), 0); f.x.assign(mono.size(), 0);
    f.y.assign(mono.size(), 0); f.z.assign(mono.size(), 0);
    foaAdd(f, mono, az, el);
    f.valid = true;
    return f;
}
void foaAdd(FoaBuffer& f, std::span<const float> mono, double az, double el) {
    if (f.w.size() < mono.size()) {
        f.w.resize(mono.size(), 0); f.x.resize(mono.size(), 0);
        f.y.resize(mono.size(), 0); f.z.resize(mono.size(), 0);
    }
    auto d = dirVec(az, el);
    for (std::size_t i = 0; i < mono.size(); ++i) {
        double s = std::isfinite(mono[i]) ? mono[i] : 0.0;
        f.w[i] += float(s);
        f.x[i] += float(s * d[0]);
        f.y[i] += float(s * d[1]);
        f.z[i] += float(s * d[2]);
    }
    f.valid = true;
}
FoaSample sn3dToN3d(FoaSample s) {
    const double k = std::sqrt(3.0);
    return {s.w, s.x * k, s.y * k, s.z * k};
}
FoaSample n3dToSn3d(FoaSample s) {
    const double k = 1.0 / std::sqrt(3.0);
    return {s.w, s.x * k, s.y * k, s.z * k};
}
FoaSample sn3dToFuMa(FoaSample s) {
    return {s.w / std::sqrt(2.0), s.x, s.y, s.z};
}
FoaSample fuMaToSn3d(FoaSample s) {
    return {s.w * std::sqrt(2.0), s.x, s.y, s.z};
}
FoaBuffer foaRotate(const FoaBuffer& in, double yawDeg, double pitchDeg,
                    double rollDeg) {
    FoaBuffer out = in;
    if (!in.valid) { out.valid = false; return out; }
    double cy = std::cos(rad(yawDeg)), sy = std::sin(rad(yawDeg));
    double cp = std::cos(rad(pitchDeg)), sp = std::sin(rad(pitchDeg));
    double cr = std::cos(rad(rollDeg)), sr2 = std::sin(rad(rollDeg));
    for (std::size_t i = 0; i < in.w.size(); ++i) {
        double x = in.x[i], y = in.y[i], z = in.z[i];
        // Yaw about z: rotating the field by +yaw moves sources left.
        double x1 = cy * x - sy * y, y1 = sy * x + cy * y, z1 = z;
        // Pitch about y (positive tilts front up).
        double x2 = cp * x1 + sp * z1, y2 = y1, z2 = -sp * x1 + cp * z1;
        // Roll about x.
        double x3 = x2, y3 = cr * y2 - sr2 * z2, z3 = sr2 * y2 + cr * z2;
        out.x[i] = float(x3); out.y[i] = float(y3); out.z[i] = float(z3);
    }
    return out;
}
std::vector<float> foaVirtualMic(const FoaBuffer& in, double az, double el,
                                 double pattern01) {
    if (!in.valid) return {};
    pattern01 = clampd(pattern01, 0.0, 1.0);
    auto d = dirVec(az, el);
    std::vector<float> out(in.w.size());
    for (std::size_t i = 0; i < in.w.size(); ++i) {
        double dir = d[0] * in.x[i] + d[1] * in.y[i] + d[2] * in.z[i];
        out[i] = float((1.0 - pattern01) * in.w[i] + pattern01 * dir);
    }
    return out;
}
std::vector<std::vector<float>> foaDecode(
        const FoaBuffer& in, const std::vector<Speaker>& layout) {
    std::vector<std::vector<float>> out;
    if (!in.valid || layout.empty()) return out;
    const double k = std::sqrt(3.0);  // max-rE-ish order-1 weight
    for (const auto& sp : layout) {
        auto d = dirVec(sp.azimuthDeg, sp.elevationDeg);
        std::vector<float> buf(in.w.size());
        for (std::size_t i = 0; i < in.w.size(); ++i)
            buf[i] = float((in.w[i] + k * (d[0] * in.x[i] + d[1] * in.y[i] +
                                            d[2] * in.z[i])) /
                           (1.0 + k));
        out.push_back(std::move(buf));
    }
    // Power-normalise so a frontal source does not gain overall energy:
    // scale by sqrt(N / sum of squared DC gains for a frontal source).
    auto probe = foaEncodeSample(1.0, 0, 0);
    double power = 0;
    for (const auto& sp : layout) {
        auto d = dirVec(sp.azimuthDeg, sp.elevationDeg);
        double g = (probe.w + k * d[0] * probe.x) / (1.0 + k);
        power += g * g;
    }
    if (power > 0) {
        double scale = 1.0 / std::sqrt(power);
        for (auto& buf : out) for (float& v : buf) v = float(v * scale);
    }
    return out;
}
DoaReport foaDirectionOfArrival(const FoaBuffer& in) {
    DoaReport r;
    if (!in.valid || in.w.empty()) return r;
    double ix = 0, iy = 0, iz = 0, energy = 0;
    for (std::size_t i = 0; i < in.w.size(); ++i) {
        double w = in.w[i];
        ix += -w * in.x[i]; iy += -w * in.y[i]; iz += -w * in.z[i];
        energy += w * w + 0.5 * (double(in.x[i]) * in.x[i] +
                                  double(in.y[i]) * in.y[i] +
                                  double(in.z[i]) * in.z[i]);
    }
    double n = double(in.w.size());
    ix /= n; iy /= n; iz /= n; energy /= n;
    r.energyDbFs = energy > 1e-24 ? 10.0 * std::log10(energy) : -120.0;
    double imag = std::sqrt(ix * ix + iy * iy + iz * iz);
    r.valid = true;
    if (energy <= 1e-24 || imag <= 1e-24) {
        r.diffuseness01 = 1.0;
        return r;
    }
    // Intensity points away from the source for an encoded plane wave
    // (I = -w*xyz), so source direction = -I/|I|.
    double sx = -ix / imag, sy = -iy / imag, sz = -iz / imag;
    r.azimuthDeg = deg(std::atan2(sy, sx));
    r.elevationDeg = deg(std::asin(clampd(sz, -1, 1)));
    // For SN3D plane wave: |I| = <s^2>, E = <s^2>(1+0.5)=1.5<s^2>.
    r.diffuseness01 = clampd(1.0 - imag / (energy / 1.5), 0.0, 1.0);
    return r;
}
std::string doaJson(const DoaReport& r) {
    char buf[256];
    std::snprintf(buf, sizeof buf,
        "{\"valid\":%s,\"azimuthDeg\":%.2f,\"elevationDeg\":%.2f,"
        "\"diffuseness01\":%.3f,\"energyDbFs\":%.2f}",
        r.valid ? "true" : "false", r.azimuthDeg, r.elevationDeg,
        r.diffuseness01, r.energyDbFs);
    return buf;
}
std::string explainDoa(const DoaReport& r) {
    if (!r.valid) return "doa: invalid field";
    char buf[256];
    std::snprintf(buf, sizeof buf,
        "doa: azimuth %.0f deg, elevation %.0f deg, diffuseness %.2f "
        "(%s), energy %.1f dBFS",
        r.azimuthDeg, r.elevationDeg, r.diffuseness01,
        r.diffuseness01 < 0.3 ? "localised" :
        r.diffuseness01 < 0.7 ? "partly diffuse" : "diffuse",
        r.energyDbFs);
    return buf;
}

double woodworthItdMicroSec(double azimuthDeg) {
    // Woodworth: ITD = (r/c)(theta + sin theta), theta from median plane.
    double az = wrap180(azimuthDeg);
    double theta = rad(clampd(az, -90.0, 90.0));
    if (az > 90.0) theta = rad(180.0 - az);
    if (az < -90.0) theta = rad(-180.0 - az);
    const double rOverC = 0.0875 / 343.0;  // seconds
    return rOverC * (theta + std::sin(theta)) * 1e6;
}

DistanceModel distanceModel(double distanceM) {
    DistanceModel m;
    double d = clampd(distanceM, 0.1, 1000.0);
    m.gainDb = clampd(-20.0 * std::log10(d), -60.0, 12.0);  // ref 1 m
    m.delayMs = d / 343.0 * 1000.0;
    // Crude air absorption: corner falls with distance.
    m.airLowpassHz = clampd(20000.0 * std::exp(-d / 60.0), 800.0, 20000.0);
    return m;
}

BinauralReport renderBinaural(std::span<const float> mono, int sr,
                              double azimuthDeg, double elevationDeg,
                              double distanceM) {
    BinauralReport r;
    if (mono.empty() || sr <= 0) return r;
    double az = wrap180(azimuthDeg);
    r.itdMicroSec = woodworthItdMicroSec(az);
    // ILD model: up to ~18 dB at 90 deg, less from behind/above.
    double side = std::sin(rad(az));
    double elFactor = std::cos(rad(clampd(elevationDeg, -90, 90)));
    r.ildDb = 18.0 * side * elFactor;
    auto dist = distanceModel(distanceM);
    double distGain = std::pow(10.0, dist.gainDb / 20.0);
    double gainL = distGain * std::pow(10.0, r.ildDb / 40.0);
    double gainR = distGain * std::pow(10.0, -r.ildDb / 40.0);
    // Fractional delays: near ear earlier. Base delay keeps indices >= 0.
    double itdSamp = r.itdMicroSec * 1e-6 * sr;  // + => left first
    double delayL = std::max(0.0, -itdSamp);
    double delayR = std::max(0.0, itdSamp);
    // Head-shadow lowpass on the far ear + air absorption on both.
    auto lpCoef = [&](double hz) {
        return 1.0 - std::exp(-2 * PI * clampd(hz, 100, sr * 0.49) / sr);
    };
    double shadowHz = 16000.0 - 13000.0 * std::abs(side) * elFactor;
    double aL = lpCoef(std::min(dist.airLowpassHz,
                                side < 0 ? shadowHz : 20000.0));
    double aR = lpCoef(std::min(dist.airLowpassHz,
                                side > 0 ? shadowHz : 20000.0));
    const std::size_t pad = std::size_t(std::ceil(std::max(delayL, delayR))) + 2;
    r.audio.left.assign(mono.size() + pad, 0.0f);
    r.audio.right.assign(mono.size() + pad, 0.0f);
    auto readDelayed = [&](double delay, std::size_t i) {
        double pos = double(i) - delay;
        if (pos < 0) return 0.0;
        std::size_t i0 = std::size_t(pos);
        double frac = pos - double(i0);
        double a = i0 < mono.size() && std::isfinite(mono[i0]) ? mono[i0] : 0.0;
        double b = i0 + 1 < mono.size() && std::isfinite(mono[i0 + 1])
                       ? mono[i0 + 1] : 0.0;
        return a * (1 - frac) + b * frac;
    };
    double lpL = 0, lpR = 0;
    for (std::size_t i = 0; i < r.audio.left.size(); ++i) {
        lpL += aL * (readDelayed(delayL, i) - lpL);
        lpR += aR * (readDelayed(delayR, i) - lpR);
        r.audio.left[i] = float(gainL * lpL);
        r.audio.right[i] = float(gainR * lpR);
    }
    r.audio.valid = true;
    r.valid = true;
    return r;
}

} // namespace lumen::audio10

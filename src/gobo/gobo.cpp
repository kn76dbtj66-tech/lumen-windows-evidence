// LUMEN gobo projection (S18.02) — see gobo.hpp. Original procedural
// patterns, wheel model, cone/plane projection, deterministic raster.
// Demo/virtual only, no output of any kind.
#include "lumen/gobo/gobo.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace lumen::gobo {
namespace {
constexpr double kPi = 3.14159265358979323846;
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
double smoothstep(double a, double b, double x) {
  const double t = clamp01((x - a) / (b - a));
  return t * t * (3 - 2 * t);
}
double normDeg(double d) {
  d = std::fmod(d, 360.0);
  return d < 0 ? d + 360.0 : d;
}
// Deterministic value-noise hash on an integer lattice (no rand, no seed
// state): same input -> same output on every platform/run.
double hash2(int ix, int iy) {
  std::uint32_t h = static_cast<std::uint32_t>(ix) * 374761393u
                  + static_cast<std::uint32_t>(iy) * 668265263u;
  h = (h ^ (h >> 13)) * 1274126177u;
  return static_cast<double>((h ^ (h >> 16)) & 0xffffffu) / 16777215.0;
}
double valueNoise(double x, double y) {
  const int ix = static_cast<int>(std::floor(x));
  const int iy = static_cast<int>(std::floor(y));
  const double fx = x - ix, fy = y - iy;
  const double sx = fx * fx * (3 - 2 * fx), sy = fy * fy * (3 - 2 * fy);
  const double a = hash2(ix, iy), b = hash2(ix + 1, iy);
  const double c = hash2(ix, iy + 1), d = hash2(ix + 1, iy + 1);
  return a + (b - a) * sx + (c - a) * sy + (a - b - c + d) * sx * sy;
}
double fbm(double x, double y) {
  return 0.55 * valueNoise(x, y) + 0.30 * valueNoise(x * 2.1 + 5.2, y * 2.1 + 1.3) +
         0.15 * valueNoise(x * 4.3 + 9.1, y * 4.3 + 7.7);
}

Vec3 add(Vec3 a, Vec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 sub(Vec3 a, Vec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
Vec3 scale(Vec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double dot(Vec3 a, Vec3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
Vec3 cross(Vec3 a, Vec3 b) {
  return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
double length(Vec3 a) { return std::sqrt(dot(a, a)); }
bool finite(Vec3 a) {
  return std::isfinite(a.x) && std::isfinite(a.y) && std::isfinite(a.z);
}
std::optional<Vec3> unit(Vec3 a) {
  if (!finite(a)) return std::nullopt;
  const double l = length(a);
  if (l < 1e-12) return std::nullopt;
  return scale(a, 1.0 / l);
}
// Ray/plane: origin + t*dir, t > 0 required.
std::optional<Vec3> rayPlane(Vec3 origin, Vec3 dir, Vec3 point, Vec3 normal) {
  const double denom = dot(dir, normal);
  if (std::abs(denom) < 1e-12) return std::nullopt;
  const double t = dot(sub(point, origin), normal) / denom;
  if (!(t > 0) || !std::isfinite(t)) return std::nullopt;
  return add(origin, scale(dir, t));
}
bool validBeam(const Beam& b) {
  return finite(b.origin) && finite(b.direction) &&
         std::isfinite(b.halfAngleDeg) && b.halfAngleDeg > 0 &&
         b.halfAngleDeg < 80 && std::isfinite(b.focus) && b.focus >= 0 &&
         b.focus <= 1 && std::isfinite(b.intensity) && b.intensity >= 0 &&
         clamp01(b.tintR) == b.tintR && clamp01(b.tintG) == b.tintG &&
         clamp01(b.tintB) == b.tintB && std::isfinite(b.tintR) &&
         std::isfinite(b.tintG) && std::isfinite(b.tintB);
}
}  // namespace

const char* patternName(Pattern p) {
  switch (p) {
    case Pattern::Open: return "Open";
    case Pattern::Breakup: return "Breakup";
    case Pattern::Dots: return "Dots";
    case Pattern::Bars: return "Bars";
    case Pattern::Radial: return "Radial";
    case Pattern::Leaf: return "Leaf";
    case Pattern::Geometric: return "Geometric";
  }
  return "Unknown";
}

double sampleMask(Pattern p, double u, double v) {
  if (!std::isfinite(u) || !std::isfinite(v)) return 0;
  const double r = std::sqrt(u * u + v * v);
  if (r > 1.0) return 0;
  const double edge = 1.0 - smoothstep(0.97, 1.0, r);  // disc rim
  double m = 1.0;
  switch (p) {
    case Pattern::Open:
      m = 1.0;
      break;
    case Pattern::Breakup:  // irregular organic blobs (fbm threshold)
      m = smoothstep(0.42, 0.58, fbm(u * 3.0 + 10.0, v * 3.0 + 10.0));
      break;
    case Pattern::Dots: {  // staggered dot grid
      const double s = 5.0;
      double x = u * s, y = v * s;
      if (static_cast<int>(std::floor(y)) % 2 != 0) x += 0.5;
      const double dx = x - std::floor(x) - 0.5;
      const double dy = y - std::floor(y) - 0.5;
      m = 1.0 - smoothstep(0.24, 0.32, std::sqrt(dx * dx + dy * dy));
      break;
    }
    case Pattern::Bars: {  // vertical bars with soft gaps
      const double t = std::abs(std::fmod(u * 3.0 + 30.0, 1.0) - 0.5);
      m = smoothstep(0.30, 0.38, t) * 0.92 + 0.08;
      m = 1.0 - m + 0.08;  // bright bars, dim gaps
      break;
    }
    case Pattern::Radial: {  // spokes + centre hub
      const double ang = std::atan2(v, u);
      const double spoke = 0.5 + 0.5 * std::cos(ang * 12.0);
      m = smoothstep(0.55, 0.8, spoke) * smoothstep(0.08, 0.2, r) +
          (1.0 - smoothstep(0.10, 0.16, r));
      break;
    }
    case Pattern::Leaf: {  // elongated organic noise + diagonal veins
      const double n = fbm(u * 2.0 + 30.0, v * 5.0 + 30.0);
      const double vein = 0.5 + 0.5 * std::sin((u + v * 2.2) * 14.0);
      m = smoothstep(0.38, 0.6, n) * (0.55 + 0.45 * smoothstep(0.2, 0.8, vein));
      break;
    }
    case Pattern::Geometric: {  // rotated diamond lattice
      const double a = (u + v) * 3.5, b = (u - v) * 3.5;
      const double da = std::abs(a - std::floor(a) - 0.5);
      const double db = std::abs(b - std::floor(b) - 0.5);
      m = 1.0 - smoothstep(0.30, 0.42, std::max(da, db));
      m = 0.12 + 0.88 * m;
      break;
    }
  }
  return clamp01(m) * edge;
}

double meanTransmission(Pattern p, int grid) {
  if (grid < 4 || grid > 1024) throw std::invalid_argument("grid");
  double sum = 0;
  long inside = 0;
  for (int j = 0; j < grid; ++j)
    for (int i = 0; i < grid; ++i) {
      const double u = -1.0 + 2.0 * (i + 0.5) / grid;
      const double v = -1.0 + 2.0 * (j + 0.5) / grid;
      if (u * u + v * v <= 1.0) { sum += sampleMask(p, u, v); ++inside; }
    }
  return inside ? sum / inside : 0;
}

// ---- wheel ----------------------------------------------------------------
GoboWheel::GoboWheel() {
  for (int i = 0; i < kPatternCount; ++i) {
    WheelSlot s;
    s.pattern = static_cast<Pattern>(i);
    s.name = patternName(s.pattern);
    slots_.push_back(s);
  }
}
const WheelSlot& GoboWheel::slot(int i) const {
  if (i < 0 || i >= slotCount()) throw std::out_of_range("gobo slot");
  return slots_[static_cast<size_t>(i)];
}
void GoboWheel::select(int i) {
  (void)slot(i);
  selected_ = i;
}
int GoboWheel::next() { selected_ = (selected_ + 1) % slotCount(); return selected_; }
int GoboWheel::previous() {
  selected_ = (selected_ + slotCount() - 1) % slotCount();
  return selected_;
}
void GoboWheel::setRotationDeg(double deg) {
  if (!std::isfinite(deg)) throw std::invalid_argument("rotation");
  slots_[selected_].rotationDeg = normDeg(deg);
}
void GoboWheel::setSpinDegPerSec(double v) {
  if (!std::isfinite(v) || std::abs(v) > 720)
    throw std::invalid_argument("spin");
  slots_[selected_].spinDegPerSec = v;
}
void GoboWheel::setShake(double ampDeg, double hz) {
  if (!std::isfinite(ampDeg) || ampDeg < 0 || ampDeg > 45 ||
      !std::isfinite(hz) || hz <= 0 || hz > 20)
    throw std::invalid_argument("shake");
  slots_[selected_].shakeAmpDeg = ampDeg;
  slots_[selected_].shakeHz = hz;
}
void GoboWheel::advance(double dtSec) {
  if (!std::isfinite(dtSec) || dtSec < 0) throw std::invalid_argument("dt");
  time_ += dtSec;
  WheelSlot& s = slots_[selected_];
  s.rotationDeg = normDeg(s.rotationDeg + s.spinDegPerSec * dtSec);
}
double GoboWheel::effectiveRotationDegAt(double tSec) const {
  const WheelSlot& s = current();
  const double shake =
      s.shakeAmpDeg * std::sin(2 * kPi * s.shakeHz * tSec);
  return normDeg(s.rotationDeg + shake);
}
double GoboWheel::effectiveRotationDeg() const {
  return effectiveRotationDegAt(time_);
}

// ---- projection -------------------------------------------------------------
std::optional<Footprint> projectFootprint(const Beam& beam, const Plane& plane,
                                          int segments) {
  if (!validBeam(beam) || segments < 8 || segments > 720) return std::nullopt;
  const auto dir = unit(beam.direction);
  const auto normal = unit(plane.normal);
  if (!dir || !normal || !finite(plane.point)) return std::nullopt;
  const auto center = rayPlane(beam.origin, *dir, plane.point, *normal);
  if (!center) return std::nullopt;
  // Beam basis (u,v) perpendicular to the axis.
  const Vec3 helper = std::abs(dir->y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
  const auto bu = unit(cross(*dir, helper));
  const Vec3 bv = cross(*bu, *dir);
  const double half = beam.halfAngleDeg * kPi / 180.0;
  Footprint fp;
  fp.center = *center;
  fp.throwM = length(sub(*center, beam.origin));
  const double cosInc = std::abs(dot(scale(*dir, -1), *normal));
  fp.incidenceDeg = std::acos(std::clamp(cosInc, 0.0, 1.0)) * 180.0 / kPi;
  fp.peakIntensity =
      fp.throwM > 0 ? beam.intensity * cosInc / (fp.throwM * fp.throwM) : 0;
  double rMin = 1e30, rMax = 0;
  for (int i = 0; i < segments; ++i) {
    const double th = 2 * kPi * i / segments;
    const Vec3 edge = add(scale(*dir, std::cos(half)),
                          scale(add(scale(*bu, std::cos(th)),
                                    scale(bv, std::sin(th))),
                                std::sin(half)));
    const auto hit = rayPlane(beam.origin, edge, plane.point, *normal);
    if (!hit) return std::nullopt;  // grazing: footprint unbounded, say so
    fp.polygon.push_back(*hit);
    const double d = length(sub(*hit, *center));
    rMin = std::min(rMin, d);
    rMax = std::max(rMax, d);
  }
  fp.semiMajorM = rMax;
  fp.semiMinorM = rMin;
  fp.keystone = rMin > 0 ? rMax / rMin : 1;
  // Focus blur: sharp focus leaves a small residual, defocus spreads up to
  // 35% of the minor semi-axis (preview model, not lens data).
  fp.blurRadiusM = (1.0 - beam.focus) * 0.35 * rMin + 0.002 * fp.throwM;
  return fp;
}

std::optional<Raster> renderPreview(const Beam& beam, const Plane& plane,
                                    const GoboWheel& wheel, int width,
                                    int height) {
  if (width < 4 || width > 1024 || height < 4 || height > 1024)
    return std::nullopt;
  const auto fp = projectFootprint(beam, plane, 64);
  if (!fp) return std::nullopt;
  const auto dir = unit(beam.direction);
  const auto normal = unit(plane.normal);
  const Vec3 helper = std::abs(dir->y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0};
  const auto bu = unit(cross(*dir, helper));
  const Vec3 bv = cross(*bu, *dir);
  // Plane basis for the image: e1 = world-ish right, e2 = up on the plane.
  const Vec3 pHelper = std::abs(normal->y) < 0.9 ? Vec3{0, 1, 0} : Vec3{0, 0, 1};
  const auto e1 = unit(cross(pHelper, *normal));
  const Vec3 e2 = cross(*normal, *e1);
  const double extent = fp->semiMajorM * 1.3;
  const double tanHalf = std::tan(beam.halfAngleDeg * kPi / 180.0);
  const double rot = wheel.effectiveRotationDeg() * kPi / 180.0;
  const double cosR = std::cos(rot), sinR = std::sin(rot);
  const Pattern pat = wheel.current().pattern;
  const double blurUv = fp->semiMinorM > 0
                            ? std::min(0.25, fp->blurRadiusM / fp->semiMinorM)
                            : 0;
  // Centre reference for falloff normalisation (relative units).
  const double centreFall = std::abs(dot(scale(*dir, -1), *normal)) /
                            std::max(1e-9, fp->throwM * fp->throwM);
  Raster out;
  out.width = width;
  out.height = height;
  out.extentM = extent;
  out.rgba.assign(static_cast<size_t>(width) * height * 4, 0);
  for (int j = 0; j < height; ++j) {
    for (int i = 0; i < width; ++i) {
      const double px = -extent + 2 * extent * (i + 0.5) / width;
      const double py = extent - 2 * extent * (j + 0.5) / height;
      const Vec3 point = add(fp->center, add(scale(*e1, px), scale(e2, py)));
      const Vec3 toPoint = sub(point, beam.origin);
      const double dist = length(toPoint);
      const auto ray = unit(toPoint);
      double value = 0;
      if (ray && dist > 0) {
        const double cosAng = dot(*ray, *dir);
        if (cosAng > 0) {
          const double rho = std::tan(std::acos(std::clamp(cosAng, -1.0, 1.0))) /
                             tanHalf;
          if (rho < 1.0 + blurUv) {
            const double phi = std::atan2(dot(*ray, bv), dot(*ray, *bu));
            const double gu = rho * std::cos(phi), gv = rho * std::sin(phi);
            // Rotate into gobo space (wheel rotation spins the pattern).
            const double ru = gu * cosR + gv * sinR;
            const double rv = -gu * sinR + gv * cosR;
            double mask;
            if (blurUv < 0.004) {
              mask = sampleMask(pat, ru, rv);
            } else {  // 4-tap focus blur in disc space
              const double o = blurUv * 0.7;
              mask = 0.25 * (sampleMask(pat, ru + o, rv) +
                             sampleMask(pat, ru - o, rv) +
                             sampleMask(pat, ru, rv + o) +
                             sampleMask(pat, ru, rv - o));
            }
            const double profile = 1.0 - 0.35 * std::min(1.0, rho * rho);
            const double fall =
                std::abs(dot(scale(*ray, -1), *normal)) / (dist * dist);
            const double rel = centreFall > 0 ? fall / centreFall : 0;
            value = beam.intensity * mask * profile * rel;
          }
        }
      }
      const size_t k = (static_cast<size_t>(j) * width + i) * 4;
      out.rgba[k] = static_cast<std::uint8_t>(
          std::lround(255 * clamp01(value * beam.tintR)));
      out.rgba[k + 1] = static_cast<std::uint8_t>(
          std::lround(255 * clamp01(value * beam.tintG)));
      out.rgba[k + 2] = static_cast<std::uint8_t>(
          std::lround(255 * clamp01(value * beam.tintB)));
      out.rgba[k + 3] = 255;
    }
  }
  return out;
}

}  // namespace lumen::gobo

// ---- C ABI ------------------------------------------------------------------
namespace {
using namespace lumen::gobo;
Beam floorBeam(double tiltDeg, double beamAngleDeg, double focus,
               double intensity, double r, double g, double b) {
  Beam beam;
  beam.origin = {0, 6, 0};
  const double t = tiltDeg * 3.14159265358979323846 / 180.0;
  beam.direction = {0, -std::cos(t), std::sin(t)};  // tilt from nadir -> +z
  beam.halfAngleDeg = beamAngleDeg / 2.0;
  beam.focus = focus;
  beam.intensity = intensity;
  beam.tintR = r; beam.tintG = g; beam.tintB = b;
  return beam;
}
bool validFloorArgs(double tiltDeg, double beamAngleDeg, double focus,
                    double intensity) {
  return std::isfinite(tiltDeg) && tiltDeg >= 0 && tiltDeg <= 80 &&
         std::isfinite(beamAngleDeg) && beamAngleDeg > 0 &&
         beamAngleDeg < 120 && std::isfinite(focus) && focus >= 0 &&
         focus <= 1 && std::isfinite(intensity) && intensity >= 0;
}
}  // namespace

extern "C" {
void* lumen_gobo_create() {
  try { return new GoboWheel(); } catch (...) { return nullptr; }
}
void lumen_gobo_destroy(void* h) { delete static_cast<GoboWheel*>(h); }
int lumen_gobo_pattern_count() { return kPatternCount; }
const char* lumen_gobo_pattern_name(int pattern) {
  if (pattern < 0 || pattern >= kPatternCount) return "Unknown";
  return patternName(static_cast<Pattern>(pattern));
}
int lumen_gobo_set_pattern(void* h, int pattern) {
  if (!h || pattern < 0 || pattern >= kPatternCount) return 0;
  try { static_cast<GoboWheel*>(h)->select(pattern); return 1; }
  catch (...) { return 0; }
}
int lumen_gobo_set_rotation(void* h, double deg) {
  if (!h) return 0;
  try { static_cast<GoboWheel*>(h)->setRotationDeg(deg); return 1; }
  catch (...) { return 0; }
}
int lumen_gobo_set_spin(void* h, double degPerSec) {
  if (!h) return 0;
  try { static_cast<GoboWheel*>(h)->setSpinDegPerSec(degPerSec); return 1; }
  catch (...) { return 0; }
}
int lumen_gobo_set_shake(void* h, double ampDeg, double hz) {
  if (!h) return 0;
  try { static_cast<GoboWheel*>(h)->setShake(ampDeg, hz); return 1; }
  catch (...) { return 0; }
}
int lumen_gobo_advance(void* h, double dtSec) {
  if (!h) return 0;
  try { static_cast<GoboWheel*>(h)->advance(dtSec); return 1; }
  catch (...) { return 0; }
}
double lumen_gobo_effective_rotation(void* h) {
  if (!h) return -1;
  return static_cast<GoboWheel*>(h)->effectiveRotationDeg();
}
int lumen_gobo_footprint(void* h, double tiltDeg, double beamAngleDeg,
                         double focus, double intensity, double* stats8) {
  if (!h || !stats8 || !validFloorArgs(tiltDeg, beamAngleDeg, focus, intensity))
    return 0;
  const Beam beam = floorBeam(tiltDeg, beamAngleDeg, focus, intensity, 1, 1, 1);
  const auto fp = projectFootprint(beam, Plane{{0, 0, 0}, {0, 1, 0}});
  if (!fp) return 0;
  stats8[0] = fp->semiMajorM; stats8[1] = fp->semiMinorM;
  stats8[2] = fp->keystone;   stats8[3] = fp->throwM;
  stats8[4] = fp->blurRadiusM; stats8[5] = fp->peakIntensity;
  stats8[6] = fp->incidenceDeg;
  stats8[7] = std::sqrt(fp->center.x * fp->center.x +
                        fp->center.z * fp->center.z);
  return 1;
}
int lumen_gobo_render(void* h, double tiltDeg, double beamAngleDeg,
                      double focus, double intensity, double tintR,
                      double tintG, double tintB, int width, int height,
                      unsigned char* out, int outLen) {
  if (!h || !out || width < 4 || height < 4 ||
      outLen != width * height * 4 ||
      !validFloorArgs(tiltDeg, beamAngleDeg, focus, intensity))
    return 0;
  const Beam beam =
      floorBeam(tiltDeg, beamAngleDeg, focus, intensity, tintR, tintG, tintB);
  const auto raster = renderPreview(beam, Plane{{0, 0, 0}, {0, 1, 0}},
                                    *static_cast<GoboWheel*>(h), width, height);
  if (!raster) return 0;
  std::copy(raster->rgba.begin(), raster->rgba.end(), out);
  return 1;
}
}  // extern "C"

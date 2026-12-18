// LUMEN gobo tests (S18.02) — procedural masks, wheel, projection, raster.
#include "lumen/gobo/gobo.hpp"
#include <cmath>
#include <cstdio>
#include <limits>
#include <set>
using namespace lumen::gobo;
static int checks = 0, fails = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; \
  std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b, e) CHECK(std::abs((a) - (b)) < (e))
template <typename F> static bool throws(F&& f) {
  try { f(); } catch (...) { return true; } return false;
}
static Beam floorBeam(double tiltDeg, double halfDeg = 15) {
  Beam b; b.origin = {0, 6, 0};
  const double t = tiltDeg * M_PI / 180.0;
  b.direction = {0, -std::cos(t), std::sin(t)};
  b.halfAngleDeg = halfDeg;
  return b;
}
static const Plane kFloor{{0, 0, 0}, {0, 1, 0}};
static double lum(const Raster& r, int i, int j) {
  const size_t k = (static_cast<size_t>(j) * r.width + i) * 4;
  return (r.rgba[k] + r.rgba[k + 1] + r.rgba[k + 2]) / 3.0;
}

int main() {
  // ---- masks: range, disc rim, determinism, distinct patterns ----
  for (int pi = 0; pi < kPatternCount; ++pi) {
    const Pattern p = static_cast<Pattern>(pi);
    CHECK(patternName(p)[0] != '\0');
    for (double u = -1; u <= 1; u += 0.1)
      for (double v = -1; v <= 1; v += 0.1) {
        const double m = sampleMask(p, u, v);
        CHECK(m >= 0 && m <= 1);
        CHECK(m == sampleMask(p, u, v));  // deterministic
      }
    CHECK(sampleMask(p, 1.2, 0) == 0);    // outside disc
    CHECK(sampleMask(p, 0, -1.5) == 0);
    CHECK(sampleMask(p, std::numeric_limits<double>::quiet_NaN(), 0) == 0);
    const double mean = meanTransmission(p);
    CHECK(mean > 0.05 && mean <= 1.0);
    if (p == Pattern::Open) NEAR(mean, 1.0, 0.05);  // minus disc-rim falloff
    else CHECK(mean < 0.95);              // patterns actually mask light
  }
  CHECK(meanTransmission(Pattern::Breakup) != meanTransmission(Pattern::Dots));
  CHECK(throws([] { meanTransmission(Pattern::Dots, 2); }));
  // Bars vary along u, ~constant along v; radial hub is bright.
  CHECK(std::abs(sampleMask(Pattern::Bars, -0.5, 0) -
                 sampleMask(Pattern::Bars, 0.0, 0)) > 0.3);
  NEAR(sampleMask(Pattern::Bars, 0.2, -0.4), sampleMask(Pattern::Bars, 0.2, 0.4), 1e-9);
  CHECK(sampleMask(Pattern::Radial, 0, 0) > 0.9);
  CHECK(sampleMask(Pattern::Dots, 0.1, 0.1) != sampleMask(Pattern::Dots, 0.2, 0.1));

  // ---- wheel: slots, select/wrap, rotation/spin/shake ----
  GoboWheel w;
  CHECK(w.slotCount() == kPatternCount);
  CHECK(w.current().pattern == Pattern::Breakup);
  w.select(0); CHECK(w.current().pattern == Pattern::Open);
  CHECK(w.next() == 1); CHECK(w.previous() == 0);
  CHECK(w.previous() == kPatternCount - 1);  // wrap
  CHECK(w.next() == 0);
  CHECK(throws([&] { w.select(kPatternCount); }));
  CHECK(throws([&] { w.select(-1); }));
  CHECK(throws([&] { (void)w.slot(99); }));
  w.select(2);
  w.setRotationDeg(370); NEAR(w.current().rotationDeg, 10, 1e-9);
  w.setRotationDeg(-90); NEAR(w.current().rotationDeg, 270, 1e-9);
  CHECK(throws([&] { w.setRotationDeg(std::numeric_limits<double>::infinity()); }));
  w.setRotationDeg(0); w.setSpinDegPerSec(90);
  w.advance(1.0); NEAR(w.current().rotationDeg, 90, 1e-9);
  w.advance(3.0); NEAR(w.current().rotationDeg, 0, 1e-9);  // full turn wraps
  NEAR(w.timeSec(), 4.0, 1e-9);
  CHECK(throws([&] { w.setSpinDegPerSec(721); }));
  CHECK(throws([&] { w.advance(-0.1); }));
  w.setSpinDegPerSec(0); w.setRotationDeg(45); w.setShake(10, 1.0);
  NEAR(w.effectiveRotationDegAt(0), 45, 1e-9);            // sin(0)=0
  NEAR(w.effectiveRotationDegAt(0.25), 55, 1e-9);         // sin(pi/2)=1
  NEAR(w.effectiveRotationDegAt(0.75), 35, 1e-9);
  CHECK(throws([&] { w.setShake(46, 1); }));
  CHECK(throws([&] { w.setShake(5, 0); }));
  // Per-slot state: switching away and back keeps rotation.
  w.select(3); NEAR(w.current().rotationDeg, 0, 1e-9);
  w.select(2); NEAR(w.current().rotationDeg, 45, 1e-9);

  // ---- footprint: nadir circle, tilt keystone, wall, misses ----
  const auto nadir = projectFootprint(floorBeam(0), kFloor);
  CHECK(nadir.has_value());
  NEAR(nadir->throwM, 6.0, 1e-9);
  NEAR(nadir->semiMajorM, 6.0 * std::tan(15 * M_PI / 180), 1e-6);
  NEAR(nadir->keystone, 1.0, 1e-6);                        // circle at nadir
  NEAR(nadir->incidenceDeg, 0.0, 1e-9);
  NEAR(nadir->center.z, 0.0, 1e-9);
  CHECK(nadir->polygon.size() == 64);
  const auto tilted = projectFootprint(floorBeam(45), kFloor);
  CHECK(tilted.has_value());
  CHECK(tilted->keystone > 1.3);                           // ellipse stretches
  CHECK(tilted->semiMajorM > nadir->semiMajorM);
  NEAR(tilted->center.z, 6.0, 1e-9);                       // tan45 * 6 m
  NEAR(tilted->throwM, 6.0 / std::cos(M_PI / 4), 1e-9);
  NEAR(tilted->incidenceDeg, 45.0, 1e-9);
  CHECK(tilted->peakIntensity < nadir->peakIntensity);     // falloff+cosine
  const auto more = projectFootprint(floorBeam(60), kFloor);
  CHECK(more && more->keystone > tilted->keystone);        // keystone grows
  // Wider zoom -> bigger footprint; defocus -> bigger blur.
  const auto wide = projectFootprint(floorBeam(0, 30), kFloor);
  CHECK(wide && wide->semiMajorM > nadir->semiMajorM * 1.9);
  Beam soft = floorBeam(0); soft.focus = 0;
  Beam sharp = floorBeam(0); sharp.focus = 1;
  CHECK(projectFootprint(soft, kFloor)->blurRadiusM >
        projectFootprint(sharp, kFloor)->blurRadiusM * 5);
  // Wall plane (z=8, facing -z): horizontal beam makes a circle.
  Beam horiz; horiz.origin = {0, 3, 0}; horiz.direction = {0, 0, 1};
  const auto wall = projectFootprint(horiz, Plane{{0, 0, 8}, {0, 0, -1}});
  CHECK(wall.has_value()); NEAR(wall->throwM, 8.0, 1e-9);
  NEAR(wall->keystone, 1.0, 1e-6);
  // Misses/invalid: pointing up, parallel, grazing cone edge, bad inputs.
  Beam up = floorBeam(0); up.direction = {0, 1, 0};
  CHECK(!projectFootprint(up, kFloor));
  Beam par = floorBeam(0); par.direction = {1, 0, 0};
  CHECK(!projectFootprint(par, kFloor));
  CHECK(!projectFootprint(floorBeam(85, 15), kFloor));    // edge ray misses
  Beam bad = floorBeam(0); bad.halfAngleDeg = 0;
  CHECK(!projectFootprint(bad, kFloor));
  bad = floorBeam(0); bad.focus = 1.5;
  CHECK(!projectFootprint(bad, kFloor));
  bad = floorBeam(0); bad.tintR = 2;
  CHECK(!projectFootprint(bad, kFloor));
  CHECK(!projectFootprint(floorBeam(0), Plane{{0, 0, 0}, {0, 0, 0}}));

  // ---- raster: pattern visible, tint, rotation, focus, determinism ----
  GoboWheel wheel;  // Breakup
  const auto img = renderPreview(floorBeam(35), kFloor, wheel, 96, 96);
  CHECK(img.has_value() && img->rgba.size() == 96u * 96 * 4);
  CHECK(img->extentM > 0);
  double mx = 0, sum = 0; long lit = 0;
  for (int j = 0; j < 96; ++j) for (int i = 0; i < 96; ++i) {
    const double l = lum(*img, i, j); mx = std::max(mx, l); sum += l;
    if (l > 20) ++lit;
  }
  CHECK(mx > 150);                       // bright pattern peaks
  CHECK(lit > 200 && lit < 96 * 96 / 2); // footprint fills part, not all
  CHECK(lum(*img, 0, 0) == 0 && lum(*img, 95, 95) == 0);  // corners dark
  const auto img2 = renderPreview(floorBeam(35), kFloor, wheel, 96, 96);
  CHECK(img->rgba == img2->rgba);        // deterministic bytes
  // Open gobo brighter on average than Breakup; tint kills other channels.
  GoboWheel open; open.select(0);
  const auto imgOpen = renderPreview(floorBeam(35), kFloor, open, 96, 96);
  double sumOpen = 0;
  for (int j = 0; j < 96; ++j) for (int i = 0; i < 96; ++i) sumOpen += lum(*imgOpen, i, j);
  CHECK(sumOpen > sum * 1.2);
  Beam red = floorBeam(35); red.tintG = 0; red.tintB = 0;
  const auto imgRed = renderPreview(red, kFloor, open, 64, 64);
  bool greenZero = true, redLit = false;
  for (size_t k = 0; k < imgRed->rgba.size(); k += 4) {
    if (imgRed->rgba[k + 1] != 0 || imgRed->rgba[k + 2] != 0) greenZero = false;
    if (imgRed->rgba[k] > 100) redLit = true;
    CHECK(imgRed->rgba[k + 3] == 255);
  }
  CHECK(greenZero && redLit);
  // Rotation changes the raster; spin advance too; intensity 0 = black.
  GoboWheel rot; rot.setRotationDeg(40);
  const auto imgRot = renderPreview(floorBeam(35), kFloor, rot, 96, 96);
  CHECK(imgRot->rgba != img->rgba);
  Beam dark = floorBeam(35); dark.intensity = 0;
  const auto imgDark = renderPreview(dark, kFloor, wheel, 32, 32);
  CHECK(imgDark && lum(*imgDark, 16, 16) == 0);
  // Defocus softens contrast (peak lower than sharp for a hard pattern).
  GoboWheel dots; dots.select(2);
  Beam bSharp = floorBeam(0); bSharp.focus = 1;
  Beam bSoft = floorBeam(0); bSoft.focus = 0;
  const auto iSharp = renderPreview(bSharp, kFloor, dots, 96, 96);
  const auto iSoft = renderPreview(bSoft, kFloor, dots, 96, 96);
  double mSharp = 0, mSoft = 0;
  for (int j = 0; j < 96; ++j) for (int i = 0; i < 96; ++i) {
    mSharp = std::max(mSharp, lum(*iSharp, i, j));
    mSoft = std::max(mSoft, lum(*iSoft, i, j));
  }
  CHECK(mSoft < mSharp);
  CHECK(!renderPreview(floorBeam(35), kFloor, wheel, 2, 96));
  CHECK(!renderPreview(up, kFloor, wheel, 64, 64));

  // ---- C ABI ----
  void* h = lumen_gobo_create();
  CHECK(h != nullptr);
  CHECK(lumen_gobo_pattern_count() == kPatternCount);
  CHECK(std::string(lumen_gobo_pattern_name(1)) == "Breakup");
  CHECK(std::string(lumen_gobo_pattern_name(99)) == "Unknown");
  CHECK(lumen_gobo_set_pattern(h, 2) == 1);
  CHECK(lumen_gobo_set_pattern(h, 99) == 0);
  CHECK(lumen_gobo_set_pattern(nullptr, 1) == 0);
  CHECK(lumen_gobo_set_rotation(h, 30) == 1);
  CHECK(lumen_gobo_set_spin(h, 60) == 1);
  CHECK(lumen_gobo_advance(h, 0.5) == 1);
  NEAR(lumen_gobo_effective_rotation(h), 60, 1e-9);
  CHECK(lumen_gobo_set_shake(h, 5, 2) == 1);
  CHECK(lumen_gobo_set_shake(h, 99, 2) == 0);
  double stats[8] = {0};
  CHECK(lumen_gobo_footprint(h, 45, 30, 0.85, 1.0, stats) == 1);
  CHECK(stats[0] > stats[1] && stats[2] > 1.3);       // major>minor, keystone
  NEAR(stats[7], 6.0, 1e-9);                          // centre offset at 45°
  CHECK(lumen_gobo_footprint(h, 200, 30, 0.85, 1.0, stats) == 0);
  CHECK(lumen_gobo_footprint(h, 45, 30, 0.85, 1.0, nullptr) == 0);
  std::vector<unsigned char> buf(64 * 64 * 4, 0);
  CHECK(lumen_gobo_render(h, 35, 30, 0.85, 1.0, 1, 0.8, 0.6, 64, 64,
                          buf.data(), (int)buf.size()) == 1);
  CHECK(lumen_gobo_render(h, 35, 30, 0.85, 1.0, 1, 1, 1, 64, 64,
                          buf.data(), 10) == 0);    // wrong length refused
  std::set<int> distinct(buf.begin(), buf.end());
  CHECK(distinct.size() > 10);                        // real pattern, not flat
  lumen_gobo_destroy(h);
  lumen_gobo_destroy(nullptr);                        // safe no-op
  CHECK(lumen_gobo_effective_rotation(nullptr) == -1);

  std::printf("gobo tests: %d/%d checks passed\n", checks - fails, checks);
  return fails ? 1 : 0;
}

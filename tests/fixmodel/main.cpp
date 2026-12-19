// S17.02 fixmodel tests: procedural original low-poly fixture models,
// registry/aliases, validation, LOD + decimation, JSON round-trip,
// determinism. Planning geometry only — nominal dims, no output.
// Build/run: g++ -std=c++20 -O2 -Iinclude src/fixmodel/*.cpp
//   tests/fixmodel/main.cpp -o /tmp/lumen_fixmodel_tests && run it.
#include "lumen/fixmodel/fixmodel.hpp"
#include "lumen/fixmodel/fixmodel_c_api.h"
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
using namespace lumen::fixmodel;
static int checks = 0, fails = 0;
#define CHECK(cond, msg) do { ++checks; if (!(cond)) { ++fails; \
  std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
static bool hasPart(const FixtureModel& m, const char* role) {
  for (auto& p : m.parts) if (p.role == role) return true;
  return false;
}
static bool hasCode(const std::vector<Diagnostic>& d, const char* c) {
  for (auto& x : d) if (x.code == c) return true;
  return false;
}

int main() {
  auto fams = families();
  CHECK(fams.size() == 8, "8 fixture families");
  // aliases / patch profile names
  CHECK(resolveFamily("moving-head") == "moving-head-spot", "alias moving-head");
  CHECK(resolveFamily("RGBW") == "moving-head-wash", "alias rgbw case-insensitive");
  CHECK(resolveFamily("par64") == "par", "alias par64");
  CHECK(resolveFamily("led-bar") == "led-bar", "canonical led-bar");
  CHECK(resolveFamily("laser-9000").empty(), "unknown family empty");
  CHECK(generate("laser-9000", Lod::High).parts.empty(), "unknown -> empty model");

  for (auto& fam : fams) {
    auto hi = generate(fam, Lod::High), lo = generate(fam, Lod::Low);
    CHECK(isValid(hi), (fam + " high valid").c_str());
    CHECK(isValid(lo), (fam + " low valid").c_str());
    CHECK(lo.vertexCount() < hi.vertexCount(), (fam + " low LOD fewer verts").c_str());
    CHECK(lo.faceCount() < hi.faceCount(), (fam + " low LOD fewer faces").c_str());
    CHECK(hi.dimensionsM.x > 0.1 && hi.dimensionsM.y > 0.05 &&
          hi.dimensionsM.z > 0.05, (fam + " plausible dims").c_str());
    CHECK(std::abs(hi.dimensionsM.x - lo.dimensionsM.x) < 0.03,
          (fam + " LOD keeps footprint").c_str());
    CHECK(hasPart(hi, "lens"), (fam + " has lens part").c_str());
    CHECK(hi.massKg > 0 && hi.beamAngleDeg > 0, (fam + " mass/beam set").c_str());
    // determinism: identical hash + JSON on regeneration
    CHECK(modelHash(hi) == modelHash(generate(fam, Lod::High)),
          (fam + " deterministic").c_str());
    // JSON round-trip preserves geometry
    FixtureModel back; std::string err;
    CHECK(fromJson(toJson(hi), back, err), (fam + " json round-trip").c_str());
    CHECK(back.vertexCount() == hi.vertexCount() &&
          back.faceCount() == hi.faceCount() && back.family == fam,
          (fam + " round-trip counts").c_str());
    CHECK(modelHash(back) == modelHash(hi), (fam + " round-trip hash").c_str());
    // decimation shrinks and stays valid
    auto dec = decimate(hi, 0.05);
    CHECK(dec.vertexCount() < hi.vertexCount(), (fam + " decimate shrinks").c_str());
    CHECK(isValid(dec), (fam + " decimated valid").c_str());
  }

  // moving-head structure: base/yoke/head/lens + pivots + ranges
  auto spot = generate("moving-head-spot", Lod::High);
  CHECK(hasPart(spot, "base") && hasPart(spot, "yoke") && hasPart(spot, "head"),
        "spot base/yoke/head parts");
  CHECK(spot.panMaxDeg - spot.panMinDeg == 540, "spot pan 540 deg");
  CHECK(spot.tiltMaxDeg - spot.tiltMinDeg == 270, "spot tilt 270 deg");
  CHECK(spot.beamOrigin.z > 0 && spot.beamDirection.z > 0.9,
        "spot beam exits lens forward");
  CHECK(generate("moving-head-beam", Lod::High).beamAngleDeg <
        generate("moving-head-wash", Lod::High).beamAngleDeg,
        "beam narrower than wash");
  auto bar = generate("led-bar", Lod::High);
  CHECK(bar.dimensionsM.x > 0.9 && bar.dimensionsM.x > bar.dimensionsM.y * 4,
        "bar is long and low");
  CHECK(decimate(spot, 0).vertexCount() == spot.vertexCount(),
        "decimate cell<=0 is identity");
  CHECK(decimate(spot, std::numeric_limits<double>::quiet_NaN())
            .vertexCount() == spot.vertexCount(), "decimate NaN is identity");

  // validation catches corruption
  auto bad = spot; bad.parts[0].vertices[0].x = std::numeric_limits<double>::infinity();
  CHECK(hasCode(validate(bad), "finite"), "validate: non-finite vertex");
  bad = spot; bad.parts[0].faces[0].a = 99999;
  CHECK(hasCode(validate(bad), "index"), "validate: index out of range");
  bad = spot; bad.parts[0].faces[0] = {0, 0, 1};
  CHECK(hasCode(validate(bad), "degenerate"), "validate: degenerate face");
  bad = spot; bad.dimensionsM.x += 1;
  CHECK(hasCode(validate(bad), "bbox"), "validate: bbox mismatch");
  bad = spot; bad.beamDirection = {0, 0, 2};
  CHECK(hasCode(validate(bad), "beam-direction"), "validate: beam not normalised");
  bad = spot; bad.parts.clear();
  CHECK(hasCode(validate(bad), "parts"), "validate: no parts");

  // import rejects garbage / wrong kind / corrupt geometry
  FixtureModel m; std::string err;
  CHECK(!fromJson("not json", m, err) && !err.empty(), "import garbage refused");
  CHECK(!fromJson("{\"kind\":\"other\"}", m, err), "import wrong kind refused");
  std::string js = toJson(spot);
  auto pos = js.find("\"faces\":[[");
  CHECK(pos != std::string::npos, "json has faces");
  std::string corrupt = js;
  corrupt.replace(pos + 10, 1, "9");  // first face index -> 9x, out of range-ish
  if (fromJson(corrupt, m, err))  // only acceptable if still in range
    CHECK(isValid(m), "corrupt-index import either refused or valid");
  else
    CHECK(!err.empty(), "corrupt import refused with error");

  // catalog + C ABI
  std::string cat = catalogJson();
  CHECK(cat.find("moving-head-spot") != std::string::npos &&
        cat.find("\"valid\":true") != std::string::npos, "catalog lists valid models");
  char buf[262144];
  int n = lumen_fixmodel_catalog_json(buf, sizeof buf);
  CHECK(n > 0 && std::string(buf).find("strobe") != std::string::npos, "C ABI catalog");
  n = lumen_fixmodel_model_json("wash", 0, buf, sizeof buf);
  CHECK(n > 0 && std::string(buf).find("\"lod\":\"low\"") != std::string::npos,
        "C ABI model via alias, low LOD");
  CHECK(lumen_fixmodel_validate_json(buf) == 1, "C ABI validate ok");
  CHECK(lumen_fixmodel_validate_json("{}") == 0, "C ABI validate refuses");
  CHECK(lumen_fixmodel_model_json("nope", 1, buf, sizeof buf) == -1,
        "C ABI unknown family -1");
  char ebuf[256];
  CHECK(lumen_fixmodel_last_error(ebuf, sizeof ebuf) > 0 &&
        std::string(ebuf).find("nope") != std::string::npos, "C ABI error text");

  std::printf("fixmodel: %d checks, %d fails\n", checks, fails);
  return fails ? 1 : 0;
}

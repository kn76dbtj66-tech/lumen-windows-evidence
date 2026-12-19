// LUMEN stage5 — venue templates. Planning model only (see venue.hpp).
#include "lumen/stage5/venue.hpp"
#include "detail_json.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace lumen::stage5 {
using namespace detail;
namespace {

bool fin(double v) { return std::isfinite(v); }
std::string fmt(const char* f, double v) {
  char b[64]; std::snprintf(b, sizeof b, f, v); return b;
}
std::string csvEsc(const std::string& s) {
  if (s.find_first_of(",\"\n") == std::string::npos) return s;
  std::string o = "\"";
  for (char c : s) { if (c == '"') o += "\"\""; else o += c; }
  return o + "\"";
}
Aabb box(double x0, double y0, double z0, double x1, double y1, double z1) {
  Aabb b; b.expand(Vec3{x0, y0, z0}); b.expand(Vec3{x1, y1, z1}); return b;
}
VenueZone zone(std::string name, ZoneKind k, Aabb b, std::string notes = "") {
  VenueZone z; z.name = std::move(name); z.kind = k; z.bounds = b;
  Vec3 s = b.size(); z.areaM2 = std::max(0.0, s.x) * std::max(0.0, s.z);
  z.notes = std::move(notes); return z;
}
double clampNote(double v, double lo, double hi, const char* what,
                 std::vector<VenueDiagnostic>& d) {
  double c = std::clamp(v, lo, hi);
  if (c != v) d.push_back({VenueSeverity::Warning, "sanitized",
      std::string(what) + " adjusted from " + fmt("%.2f", v) + " to " +
      fmt("%.2f", c) + " m"});
  return c;
}

std::string paramsJson(const VenueParams& p) {
  std::string s = "{";
  auto n = [&](const char* k, double v, bool first = false) {
    if (!first) s += ",";
    s += jsonStr(k) + ":" + jsonNum(v);
  };
  n("stageWidthM", p.stageWidthM, true); n("stageDepthM", p.stageDepthM);
  n("stageHeightM", p.stageHeightM); n("apronDepthM", p.apronDepthM);
  n("wingWidthM", p.wingWidthM); n("backstageDepthM", p.backstageDepthM);
  n("roomWidthM", p.roomWidthM); n("roomDepthM", p.roomDepthM);
  n("ceilingHeightM", p.ceilingHeightM); n("gridHeightM", p.gridHeightM);
  n("prosceniumWidthM", p.prosceniumWidthM);
  n("prosceniumHeightM", p.prosceniumHeightM);
  n("orchestraPitDepthM", p.orchestraPitDepthM);
  n("audienceWidthM", p.audienceWidthM); n("audienceDepthM", p.audienceDepthM);
  n("audienceGapM", p.audienceGapM); n("audienceRakeM", p.audienceRakeM);
  n("areaPerPersonM2", p.areaPerPersonM2);
  s += ",\"standing\":"; s += p.standing ? "true" : "false";
  n("fohDistanceM", p.fohDistanceM); n("fohHeightM", p.fohHeightM);
  n("fohWidthM", p.fohWidthM);
  s += ",\"exitCount\":" + std::to_string(p.exitCount);
  n("exitWidthM", p.exitWidthM);
  n("egressWidthPerPersonM", p.egressWidthPerPersonM);
  return s + "}";
}
VenueParams paramsFromJson(const Json& j, const VenueParams& dflt = {}) {
  VenueParams p = dflt;
  auto g = [&](const char* k, double& v) { v = j.getNum(k, v); };
  g("stageWidthM", p.stageWidthM); g("stageDepthM", p.stageDepthM);
  g("stageHeightM", p.stageHeightM); g("apronDepthM", p.apronDepthM);
  g("wingWidthM", p.wingWidthM); g("backstageDepthM", p.backstageDepthM);
  g("roomWidthM", p.roomWidthM); g("roomDepthM", p.roomDepthM);
  g("ceilingHeightM", p.ceilingHeightM); g("gridHeightM", p.gridHeightM);
  g("prosceniumWidthM", p.prosceniumWidthM);
  g("prosceniumHeightM", p.prosceniumHeightM);
  g("orchestraPitDepthM", p.orchestraPitDepthM);
  g("audienceWidthM", p.audienceWidthM); g("audienceDepthM", p.audienceDepthM);
  g("audienceGapM", p.audienceGapM); g("audienceRakeM", p.audienceRakeM);
  g("areaPerPersonM2", p.areaPerPersonM2);
  p.standing = j.getBool("standing", p.standing);
  g("fohDistanceM", p.fohDistanceM); g("fohHeightM", p.fohHeightM);
  g("fohWidthM", p.fohWidthM);
  p.exitCount = int(j.getNum("exitCount", p.exitCount));
  g("exitWidthM", p.exitWidthM);
  g("egressWidthPerPersonM", p.egressWidthPerPersonM);
  return p;
}
std::string templateJson(const VenueTemplate& t) {
  std::string s = "{\"kind\":" + jsonStr(toString(t.kind)) +
      ",\"name\":" + jsonStr(t.name) + ",\"nameIt\":" + jsonStr(t.nameIt) +
      ",\"description\":" + jsonStr(t.description) + ",\"tags\":[";
  bool first = true;
  for (auto& tag : t.tags) { if (!first) s += ","; first = false; s += jsonStr(tag); }
  return s + "],\"params\":" + paramsJson(t.defaults) + "}";
}
std::optional<VenueTemplate> templateFromJson(const Json& j) {
  auto kind = venueKindFromString(j.getStr("kind"));
  if (!kind || j.getStr("name").empty()) return std::nullopt;
  VenueTemplate t; t.kind = *kind; t.name = j.getStr("name");
  t.nameIt = j.getStr("nameIt"); t.description = j.getStr("description");
  if (const Json* tags = j.find("tags"); tags && tags->type == Json::Type::Arr)
    for (auto& e : tags->arr) if (e.type == Json::Type::Str) t.tags.push_back(e.str);
  if (const Json* p = j.find("params")) t.defaults = paramsFromJson(*p);
  if (!t.defaults.finite()) return std::nullopt;
  return t;
}
} // namespace

bool VenueParams::finite() const {
  const double v[] = {stageWidthM, stageDepthM, stageHeightM, apronDepthM,
      wingWidthM, backstageDepthM, roomWidthM, roomDepthM, ceilingHeightM,
      gridHeightM, prosceniumWidthM, prosceniumHeightM, orchestraPitDepthM,
      audienceWidthM, audienceDepthM, audienceGapM, audienceRakeM,
      areaPerPersonM2, fohDistanceM, fohHeightM, fohWidthM, exitWidthM,
      egressWidthPerPersonM};
  for (double x : v) if (!fin(x)) return false;
  return true;
}

const char* toString(VenueKind k) {
  switch (k) {
    case VenueKind::Proscenium: return "proscenium";
    case VenueKind::BlackBox: return "black-box";
    case VenueKind::Thrust: return "thrust";
    case VenueKind::ArenaEndStage: return "arena";
    case VenueKind::FestivalOutdoor: return "festival";
    case VenueKind::Club: return "club";
    case VenueKind::Ballroom: return "ballroom";
    case VenueKind::InTheRound: return "in-the-round";
  }
  return "proscenium";
}
const char* toString(ZoneKind k) {
  switch (k) {
    case ZoneKind::Stage: return "stage";
    case ZoneKind::Apron: return "apron";
    case ZoneKind::Wing: return "wing";
    case ZoneKind::Audience: return "audience";
    case ZoneKind::Foh: return "foh";
    case ZoneKind::Backstage: return "backstage";
    case ZoneKind::OrchestraPit: return "orchestra-pit";
    case ZoneKind::Exit: return "exit";
    case ZoneKind::Proscenium: return "proscenium";
  }
  return "stage";
}
std::optional<VenueKind> venueKindFromString(const std::string& s) {
  std::string t = modules::toLower(s);
  auto has = [&](const char* w) { return t.find(w) != std::string::npos; };
  if (has("proscen") || has("teatro") || has("theatre") || has("theater"))
    return VenueKind::Proscenium;
  if (has("black") || has("scatola")) return VenueKind::BlackBox;
  if (has("thrust") || has("sporgente") || has("passerella")) return VenueKind::Thrust;
  if (has("arena") || has("palasport") || has("stadio")) return VenueKind::ArenaEndStage;
  if (has("festival") || has("outdoor") || has("aperto") || has("piazza"))
    return VenueKind::FestivalOutdoor;
  if (has("club") || has("discoteca") || has("locale")) return VenueKind::Club;
  if (has("ballroom") || has("congress") || has("sala") || has("hotel"))
    return VenueKind::Ballroom;
  if (has("round") || has("centrale") || has("360")) return VenueKind::InTheRound;
  return std::nullopt;
}

std::vector<VenueTemplate> venueCatalog() {
  std::vector<VenueTemplate> out;
  auto add = [&](VenueKind k, std::string name, std::string it,
                 std::string desc, std::vector<std::string> tags,
                 VenueParams p) {
    out.push_back({k, std::move(name), std::move(it), std::move(desc),
                   std::move(tags), p});
  };
  { VenueParams p; p.prosceniumWidthM = 11; p.prosceniumHeightM = 7;
    p.orchestraPitDepthM = 2.5;
    add(VenueKind::Proscenium, "Proscenium theatre", "Teatro con boccascena",
        "Raked stalls, orchestra pit, wings and fly grid reference.",
        {"teatro", "theatre", "boccascena", "opera", "prosa"}, p); }
  { VenueParams p; p.stageWidthM = 8; p.stageDepthM = 6; p.stageHeightM = 0.2;
    p.apronDepthM = 0; p.wingWidthM = 1.5; p.backstageDepthM = 2;
    p.roomWidthM = 14; p.ceilingHeightM = 5.5; p.gridHeightM = 4.8;
    p.audienceDepthM = 8; p.audienceRakeM = 1.2; p.fohDistanceM = 10;
    p.exitCount = 2;
    add(VenueKind::BlackBox, "Black box", "Scatola nera",
        "Flexible studio space, low grid, flat-ish audience rake.",
        {"studio", "scatola nera", "sperimentale", "fringe"}, p); }
  { VenueParams p; p.stageWidthM = 10; p.stageDepthM = 7; p.apronDepthM = 0.5;
    p.roomWidthM = 22; p.audienceDepthM = 13; p.fohDistanceM = 15;
    add(VenueKind::Thrust, "Thrust stage", "Palco sporgente",
        "Stage tongue into the audience, seating on three sides.",
        {"thrust", "passerella", "tre lati"}, p); }
  { VenueParams p; p.stageWidthM = 18; p.stageDepthM = 12; p.stageHeightM = 1.8;
    p.apronDepthM = 2; p.wingWidthM = 6; p.backstageDepthM = 8;
    p.roomWidthM = 60; p.ceilingHeightM = 18; p.gridHeightM = 14;
    p.audienceDepthM = 40; p.audienceRakeM = 10; p.areaPerPersonM2 = 0.5;
    p.fohDistanceM = 35; p.fohHeightM = 2; p.exitCount = 12; p.exitWidthM = 2.4;
    add(VenueKind::ArenaEndStage, "Arena end stage", "Arena palco in fondo",
        "End-stage arena bowl with side seating and high trim.",
        {"arena", "palasport", "concerto", "tour"}, p); }
  { VenueParams p; p.stageWidthM = 16; p.stageDepthM = 12; p.stageHeightM = 1.6;
    p.apronDepthM = 1; p.wingWidthM = 5; p.backstageDepthM = 10;
    p.roomWidthM = 80; p.ceilingHeightM = 12; p.gridHeightM = 10;
    p.audienceDepthM = 60; p.audienceRakeM = 0; p.areaPerPersonM2 = 0.4;
    p.standing = true; p.audienceGapM = 3; p.fohDistanceM = 40;
    p.fohHeightM = 3; p.exitCount = 8; p.exitWidthM = 4;
    add(VenueKind::FestivalOutdoor, "Festival outdoor", "Festival all'aperto",
        "Roofed festival stage, standing field, FOH tower position.",
        {"festival", "outdoor", "piazza", "estate", "sagra"}, p); }
  { VenueParams p; p.stageWidthM = 6; p.stageDepthM = 4; p.stageHeightM = 0.6;
    p.apronDepthM = 0; p.wingWidthM = 0.5; p.backstageDepthM = 1.5;
    p.roomWidthM = 16; p.ceilingHeightM = 4.5; p.gridHeightM = 3.8;
    p.audienceDepthM = 12; p.audienceRakeM = 0; p.areaPerPersonM2 = 0.35;
    p.standing = true; p.audienceGapM = 1; p.fohDistanceM = 11;
    p.exitCount = 3;
    add(VenueKind::Club, "Club", "Discoteca / live club",
        "Low ceiling, standing floor, DJ/live stage at one end.",
        {"club", "discoteca", "live", "dj"}, p); }
  { VenueParams p; p.stageWidthM = 10; p.stageDepthM = 5; p.stageHeightM = 0.8;
    p.apronDepthM = 0.5; p.wingWidthM = 2; p.backstageDepthM = 2;
    p.roomWidthM = 30; p.ceilingHeightM = 6; p.gridHeightM = 5;
    p.audienceDepthM = 20; p.audienceRakeM = 0; p.areaPerPersonM2 = 1.1;
    p.fohDistanceM = 18; p.exitCount = 6;
    add(VenueKind::Ballroom, "Ballroom / corporate", "Sala congressi",
        "Flat-floor hotel ballroom, banquet/conference seating density.",
        {"ballroom", "congressi", "hotel", "corporate", "gala"}, p); }
  { VenueParams p; p.stageWidthM = 8; p.stageDepthM = 8; p.stageHeightM = 0.8;
    p.apronDepthM = 0; p.wingWidthM = 0; p.backstageDepthM = 0;
    p.roomWidthM = 28; p.ceilingHeightM = 9; p.gridHeightM = 8;
    p.audienceDepthM = 16; p.audienceRakeM = 4; p.audienceGapM = 1.5;
    p.fohDistanceM = 13; p.exitCount = 4;
    add(VenueKind::InTheRound, "In the round", "Palco centrale",
        "Central stage with audience on all four sides.",
        {"round", "centrale", "360", "circo"}, p); }
  return out;
}
std::optional<VenueTemplate> findVenueTemplate(const std::string& query) {
  if (query.empty()) return std::nullopt;
  auto cat = venueCatalog();
  for (auto& t : cat)
    if (modules::toLower(t.name) == modules::toLower(query) ||
        modules::toLower(t.nameIt) == modules::toLower(query) ||
        modules::toLower(toString(t.kind)) == modules::toLower(query))
      return t;
  for (auto& t : cat) {
    if (modules::containsCi(t.name, query) || modules::containsCi(t.nameIt, query) ||
        modules::containsCi(t.description, query))
      return t;
    for (auto& tag : t.tags) if (modules::containsCi(tag, query)) return t;
  }
  if (auto k = venueKindFromString(query))
    for (auto& t : cat) if (t.kind == *k) return t;
  return std::nullopt;
}

std::vector<VenueDiagnostic> validateVenueParams(VenueKind kind,
                                                 const VenueParams& p) {
  std::vector<VenueDiagnostic> d;
  auto warn = [&](const char* code, std::string m) {
    d.push_back({VenueSeverity::Warning, code, std::move(m)}); };
  if (!p.finite()) {
    d.push_back({VenueSeverity::Error, "non-finite", "venue params contain NaN/Inf"});
    return d;
  }
  if (p.stageWidthM <= 0 || p.stageDepthM <= 0)
    d.push_back({VenueSeverity::Error, "stage-size", "stage width/depth must be positive"});
  if (p.roomWidthM < p.stageWidthM + 2 * p.wingWidthM)
    warn("room-narrow", "room width is less than stage + both wings");
  if (p.gridHeightM > p.ceilingHeightM)
    warn("grid-above-ceiling", "grid height exceeds ceiling height");
  if (p.ceilingHeightM < 2.5)
    warn("ceiling-low", "ceiling below 2.5 m - check trim and headroom");
  double frontZ = p.apronDepthM + p.orchestraPitDepthM + p.audienceGapM;
  if (kind != VenueKind::InTheRound && p.fohDistanceM < frontZ)
    warn("foh-in-front", "FOH sits in front of the first audience row");
  if (p.roomDepthM > 0) {
    double needed = p.backstageDepthM + p.stageDepthM + frontZ + p.audienceDepthM;
    if (kind == VenueKind::InTheRound) needed = p.stageDepthM + p.audienceDepthM;
    if (p.roomDepthM < needed)
      warn("room-shallow", "room depth " + fmt("%.1f", p.roomDepthM) +
           " m is less than the zoned depth " + fmt("%.1f", needed) + " m");
  }
  if (kind == VenueKind::Proscenium) {
    if (p.prosceniumWidthM <= 0)
      d.push_back({VenueSeverity::Info, "no-proscenium",
                   "proscenium opening not entered"});
    else if (p.prosceniumWidthM > p.stageWidthM)
      warn("proscenium-wide", "proscenium opening wider than the stage");
    if (p.wingWidthM <= 0) warn("no-wings", "proscenium venue without wings");
  }
  if (p.exitCount <= 0) warn("no-exits", "no exits entered - egress cannot be estimated");
  if (p.standing && p.areaPerPersonM2 > 0.6)
    d.push_back({VenueSeverity::Info, "density",
                 "standing venue with seated-style area per person"});
  if (!p.standing && p.areaPerPersonM2 < 0.4)
    warn("density-tight", "seated venue with very tight area per person");
  if (p.audienceRakeM > p.audienceDepthM * 0.6 && p.audienceDepthM > 0)
    warn("rake-steep", "audience rake is very steep relative to its depth");
  return d;
}

std::optional<VenueInstance> buildVenue(VenueKind kind, const VenueParams& in,
                                        const std::string& name) {
  if (!in.finite()) return std::nullopt;
  VenueInstance v; v.kind = kind;
  v.name = name.empty() ? std::string(toString(kind)) : name;
  VenueParams p = in;
  auto& d = v.diagnostics;
  p.stageWidthM = clampNote(p.stageWidthM, 1, 200, "stage width", d);
  p.stageDepthM = clampNote(p.stageDepthM, 0.5, 100, "stage depth", d);
  p.stageHeightM = clampNote(p.stageHeightM, 0, 5, "stage height", d);
  p.apronDepthM = clampNote(p.apronDepthM, 0, 20, "apron depth", d);
  p.wingWidthM = clampNote(p.wingWidthM, 0, 50, "wing width", d);
  p.backstageDepthM = clampNote(p.backstageDepthM, 0, 50, "backstage depth", d);
  p.roomWidthM = clampNote(p.roomWidthM, p.stageWidthM, 400, "room width", d);
  p.ceilingHeightM = clampNote(p.ceilingHeightM, 2, 60, "ceiling height", d);
  p.gridHeightM = clampNote(p.gridHeightM, 0, p.ceilingHeightM, "grid height", d);
  p.prosceniumWidthM = clampNote(p.prosceniumWidthM, 0, p.roomWidthM, "proscenium width", d);
  p.prosceniumHeightM = clampNote(p.prosceniumHeightM, 0, p.ceilingHeightM, "proscenium height", d);
  p.orchestraPitDepthM = clampNote(p.orchestraPitDepthM, 0, 20, "pit depth", d);
  p.audienceWidthM = clampNote(p.audienceWidthM, 0, p.roomWidthM, "audience width", d);
  p.audienceDepthM = clampNote(p.audienceDepthM, 1, 200, "audience depth", d);
  p.audienceGapM = clampNote(p.audienceGapM, 0, 20, "audience gap", d);
  p.audienceRakeM = clampNote(p.audienceRakeM, 0, 30, "audience rake", d);
  p.areaPerPersonM2 = clampNote(p.areaPerPersonM2, 0.1, 5, "area per person", d);
  p.fohDistanceM = clampNote(p.fohDistanceM, 1, 300, "FOH distance", d);
  p.fohHeightM = clampNote(p.fohHeightM, 0, 30, "FOH height", d);
  p.fohWidthM = clampNote(p.fohWidthM, 0.5, 30, "FOH width", d);
  p.exitCount = std::clamp(p.exitCount, 0, 64);
  p.exitWidthM = clampNote(p.exitWidthM, 0, 10, "exit width", d);
  p.egressWidthPerPersonM = clampNote(p.egressWidthPerPersonM, 0, 0.05, "egress allowance", d);
  p.roomDepthM = clampNote(p.roomDepthM, 0, 500, "room depth", d);

  const double sw = p.stageWidthM, sd = p.stageDepthM, sh = p.stageHeightM;
  const double frontZ = p.apronDepthM + p.orchestraPitDepthM + p.audienceGapM;
  const double audW = p.audienceWidthM > 0 ? p.audienceWidthM : p.roomWidthM;
  const double audBackZ = frontZ + p.audienceDepthM;
  auto audience = [&](std::string nm, Aabb b, std::string notes = "") {
    VenueZone z = zone(std::move(nm), ZoneKind::Audience, b, std::move(notes));
    z.capacity = int(std::floor(z.areaM2 / p.areaPerPersonM2));
    v.zones.push_back(std::move(z));
  };

  if (kind == VenueKind::InTheRound) {
    v.zones.push_back(zone("Stage", ZoneKind::Stage,
        box(-sw/2, 0, -sd/2, sw/2, sh, sd/2), "central stage"));
    double sideW = std::max(0.0, (p.roomWidthM - sw) / 2 - p.audienceGapM);
    double fbDepth = std::max(1.0, p.audienceDepthM / 2);
    audience("Audience front", box(-p.roomWidthM/2, 0, sd/2 + p.audienceGapM,
             p.roomWidthM/2, p.audienceRakeM, sd/2 + p.audienceGapM + fbDepth));
    audience("Audience back", box(-p.roomWidthM/2, 0, -sd/2 - p.audienceGapM - fbDepth,
             p.roomWidthM/2, p.audienceRakeM, -sd/2 - p.audienceGapM));
    if (sideW > 0.1) {
      audience("Audience SL", box(sw/2 + p.audienceGapM, 0, -sd/2,
               sw/2 + p.audienceGapM + sideW, p.audienceRakeM, sd/2));
      audience("Audience SR", box(-sw/2 - p.audienceGapM - sideW, 0, -sd/2,
               -sw/2 - p.audienceGapM, p.audienceRakeM, sd/2));
    }
    v.stageCenter = {0, sh, 0};
  } else {
    v.zones.push_back(zone("Stage", ZoneKind::Stage, box(-sw/2, 0, -sd, sw/2, sh, 0)));
    if (p.apronDepthM > 0)
      v.zones.push_back(zone("Apron", ZoneKind::Apron,
          box(-sw/2, 0, 0, sw/2, sh, p.apronDepthM)));
    if (p.wingWidthM > 0) { // stage-left is +X (stage4 convention)
      v.zones.push_back(zone("Wing SL", ZoneKind::Wing,
          box(sw/2, 0, -sd, sw/2 + p.wingWidthM, sh, 0)));
      v.zones.push_back(zone("Wing SR", ZoneKind::Wing,
          box(-sw/2 - p.wingWidthM, 0, -sd, -sw/2, sh, 0)));
    }
    if (p.backstageDepthM > 0)
      v.zones.push_back(zone("Backstage", ZoneKind::Backstage,
          box(-sw/2 - p.wingWidthM, 0, -sd - p.backstageDepthM,
              sw/2 + p.wingWidthM, std::max(sh, 2.5), -sd)));
    if (p.orchestraPitDepthM > 0)
      v.zones.push_back(zone("Orchestra pit", ZoneKind::OrchestraPit,
          box(-sw/2, -2, p.apronDepthM, sw/2, 0,
              p.apronDepthM + p.orchestraPitDepthM)));
    if (p.prosceniumWidthM > 0 && p.prosceniumWidthM < p.roomWidthM) {
      double ph = p.prosceniumHeightM > 0 ? p.prosceniumHeightM : p.ceilingHeightM;
      v.zones.push_back(zone("Proscenium SL", ZoneKind::Proscenium,
          box(p.prosceniumWidthM/2, 0, -0.2, p.roomWidthM/2, ph, 0.2)));
      v.zones.push_back(zone("Proscenium SR", ZoneKind::Proscenium,
          box(-p.roomWidthM/2, 0, -0.2, -p.prosceniumWidthM/2, ph, 0.2)));
    }
    if (kind == VenueKind::Thrust) {
      double tw = std::min(sw * 0.6, audW * 0.5);
      double thrustEnd = frontZ + p.audienceDepthM * 0.45;
      v.zones.push_back(zone("Thrust", ZoneKind::Stage,
          box(-tw/2, 0, 0, tw/2, sh, thrustEnd), "stage tongue"));
      audience("Audience SL", box(tw/2, 0, frontZ, audW/2, p.audienceRakeM, thrustEnd));
      audience("Audience SR", box(-audW/2, 0, frontZ, -tw/2, p.audienceRakeM, thrustEnd));
      audience("Audience front", box(-audW/2, 0, thrustEnd, audW/2,
               p.audienceRakeM, audBackZ));
    } else {
      audience("Audience", box(-audW/2, 0, frontZ, audW/2, p.audienceRakeM, audBackZ),
               p.standing ? "standing" : "seated");
      if (kind == VenueKind::ArenaEndStage) {
        double sideBack = frontZ + p.audienceDepthM * 0.6;
        if (p.roomWidthM > sw + 2) {
          audience("Audience bowl SL", box(sw/2 + 1, 0, -sd, p.roomWidthM/2,
                   p.audienceRakeM, sideBack), "side bowl");
          audience("Audience bowl SR", box(-p.roomWidthM/2, 0, -sd, -sw/2 - 1,
                   p.audienceRakeM, sideBack), "side bowl");
        }
      }
    }
    v.stageCenter = {0, sh, -sd / 2};
  }

  v.fohPosition = {0, p.fohHeightM + 1.6, p.fohDistanceM};
  v.zones.push_back(zone("FOH", ZoneKind::Foh,
      box(-p.fohWidthM/2, p.fohHeightM, p.fohDistanceM - 1,
          p.fohWidthM/2, p.fohHeightM + 1.7, p.fohDistanceM + 1),
      "mix / lighting position"));
  double exitZ = (kind == VenueKind::InTheRound)
      ? sd/2 + p.audienceGapM + p.audienceDepthM/2 : audBackZ;
  for (int i = 0; i < p.exitCount; ++i) {
    double x = p.exitCount == 1 ? 0
        : -audW/2 + audW * (i + 0.5) / p.exitCount;
    v.zones.push_back(zone("Exit " + std::to_string(i + 1), ZoneKind::Exit,
        box(x - p.exitWidthM/2, 0, exitZ, x + p.exitWidthM/2, 2.2, exitZ + 0.5),
        "entered clear width " + fmt("%.2f", p.exitWidthM) + " m"));
  }

  for (auto& z : v.zones) {
    v.bounds.expand(z.bounds);
    if (z.kind == ZoneKind::Audience) {
      v.capacityEstimate += z.capacity;
      v.audienceAreaM2 += z.areaM2;
    }
  }
  v.bounds.max.y = std::max(v.bounds.max.y, p.ceilingHeightM);
  if (p.roomDepthM == 0) p.roomDepthM = v.bounds.size().z;
  v.params = p;
  v.totalExitWidthM = p.exitCount * p.exitWidthM;
  v.requiredExitWidthM = v.capacityEstimate * p.egressWidthPerPersonM;
  v.egressWithinAllowance = p.exitCount > 0 &&
      v.totalExitWidthM + 1e-9 >= v.requiredExitWidthM;
  if (!v.egressWithinAllowance && p.exitCount > 0)
    d.push_back({VenueSeverity::Warning, "egress-allowance",
        "entered exit width " + fmt("%.2f", v.totalExitWidthM) +
        " m is below the planning allowance " +
        fmt("%.2f", v.requiredExitWidthM) + " m (not a code check)"});
  v.fohThrowM = (v.fohPosition - (v.stageCenter + Vec3{0, 1.6, 0})).length();
  for (auto& diag : validateVenueParams(kind, p)) {
    bool dup = false;
    for (auto& e : d) if (e.code == diag.code) dup = true;
    if (!dup) d.push_back(diag);
  }
  return v;
}
std::optional<VenueInstance> buildVenue(const VenueTemplate& t,
                                        const std::string& name) {
  return buildVenue(t.kind, t.defaults, name.empty() ? t.name : name);
}

const VenueZone* VenueInstance::zone(const std::string& name) const {
  for (auto& z : zones)
    if (modules::toLower(z.name) == modules::toLower(name)) return &z;
  return nullptr;
}
std::vector<const VenueZone*> VenueInstance::zonesOfKind(ZoneKind k) const {
  std::vector<const VenueZone*> out;
  for (auto& z : zones) if (z.kind == k) out.push_back(&z);
  return out;
}
const VenueZone* VenueInstance::zoneAt(Vec3 p) const {
  for (auto& z : zones) {
    const Aabb& b = z.bounds;
    if (p.x >= b.min.x && p.x <= b.max.x && p.y >= b.min.y &&
        p.y <= b.max.y && p.z >= b.min.z && p.z <= b.max.z) return &z;
  }
  return nullptr;
}
bool VenueInstance::containsXZ(Vec3 p) const {
  return bounds.valid && p.x >= bounds.min.x && p.x <= bounds.max.x &&
         p.z >= bounds.min.z && p.z <= bounds.max.z;
}
std::string VenueInstance::toJson() const {
  return "{\"schema\":\"lumen.stage5.venue\",\"version\":1,\"kind\":" +
      jsonStr(toString(kind)) + ",\"name\":" + jsonStr(name) +
      ",\"params\":" + paramsJson(params) + "}";
}
std::optional<VenueInstance> venueFromJson(const std::string& text,
                                           std::string* error) {
  auto j = parseJson(text, error);
  if (!j || j->type != Json::Type::Obj) {
    if (error && error->empty()) *error = "venue JSON must be an object";
    return std::nullopt;
  }
  auto kind = venueKindFromString(j->getStr("kind"));
  if (!kind) { if (error) *error = "unknown venue kind"; return std::nullopt; }
  VenueParams p;
  if (const Json* pj = j->find("params")) p = paramsFromJson(*pj);
  auto v = buildVenue(*kind, p, j->getStr("name"));
  if (!v && error) *error = "non-finite venue params";
  return v;
}
std::string VenueInstance::zonesCsv() const {
  std::string s = "# " + std::string(kVenueDisclaimer) + "\n";
  s += "zone,kind,min_x,min_y,min_z,max_x,max_y,max_z,area_m2,capacity,notes\n";
  for (auto& z : zones) {
    s += csvEsc(z.name) + "," + toString(z.kind);
    auto n = [&](double v) { s += "," + fmt("%.3f", v); };
    n(z.bounds.min.x); n(z.bounds.min.y); n(z.bounds.min.z);
    n(z.bounds.max.x); n(z.bounds.max.y); n(z.bounds.max.z);
    n(z.areaM2);
    s += "," + std::to_string(z.capacity) + "," + csvEsc(z.notes) + "\n";
  }
  return s;
}
VenueParams scaledVenueParams(const VenueParams& p, double factor) {
  if (!fin(factor) || factor <= 0) return p;
  VenueParams q = p;
  double* fields[] = {&q.stageWidthM, &q.stageDepthM, &q.stageHeightM,
      &q.apronDepthM, &q.wingWidthM, &q.backstageDepthM, &q.roomWidthM,
      &q.ceilingHeightM, &q.gridHeightM, &q.prosceniumWidthM,
      &q.prosceniumHeightM, &q.orchestraPitDepthM, &q.audienceWidthM,
      &q.audienceDepthM, &q.audienceGapM, &q.audienceRakeM,
      &q.fohDistanceM, &q.fohHeightM, &q.fohWidthM, &q.exitWidthM};
  for (double* f : fields) *f *= factor;
  if (q.roomDepthM > 0) q.roomDepthM *= factor;
  return q;
}

// ------------------------------------------------------------- sightlines
namespace {
double sightlineT(Vec3 eye, Vec3 head, Vec3 focus) {
  double dx = focus.x - eye.x, dz = focus.z - eye.z;
  double dd = dx * dx + dz * dz;
  if (dd < 1e-12) return 0;
  return std::clamp(((head.x - eye.x) * dx + (head.z - eye.z) * dz) / dd, 0.0, 1.0);
}
} // namespace
double sightlineClearanceM(Vec3 eye, Vec3 headTopFront, Vec3 focus) {
  double t = sightlineT(eye, headTopFront, focus);
  return eye.y + (focus.y - eye.y) * t - headTopFront.y;
}
double requiredEyeHeightM(double eyeX, double eyeZ, Vec3 headTopFront,
                          Vec3 focus, double clearanceM) {
  Vec3 eye{eyeX, 0, eyeZ};
  double t = sightlineT(eye, headTopFront, focus);
  double target = headTopFront.y + clearanceM;
  if (t >= 1 - 1e-9) return focus.y + clearanceM;
  return (target - t * focus.y) / (1 - t);
}
RakeCheck checkAudienceRake(const VenueInstance& v, int rows,
                            double seatedEyeM, double headTopM) {
  RakeCheck r;
  const VenueParams& p = v.params;
  rows = std::max(2, rows);
  double frontZ = p.apronDepthM + p.orchestraPitDepthM + p.audienceGapM;
  double rowDepth = p.audienceDepthM / rows;
  double backDist = p.audienceDepthM - rowDepth / 2;   // from first-row front
  double headDist = backDist - rowDepth;
  auto floorY = [&](double dist) {
    return p.audienceDepthM > 0 ? p.audienceRakeM * dist / p.audienceDepthM : 0;
  };
  Vec3 eye{0, floorY(backDist) + seatedEyeM, frontZ + backDist};
  Vec3 head{0, floorY(headDist) + headTopM, frontZ + headDist};
  Vec3 focus{0, p.stageHeightM, 0};                    // downstage edge, feet
  r.clearanceM = sightlineClearanceM(eye, head, focus);
  r.clears = r.clearanceM >= 0.06;
  // Solve for total rake R with BOTH floors rising: eyeY=R*fracBack+eye,
  // headY=R*fracHead+headTop, clearance = eyeY+(focusY-eyeY)*t-headY.
  // (Treating the head as fixed understates R by an order of magnitude:
  // flat ballroom, 10 rows -> ~0.28 m fixed-head vs 25.55 m correct, so
  // the note below flags it impractical instead of promising a fix.)
  // coeff <= 0 means raising the rake lifts the head at least as fast
  // as the sightline, so no finite rake clears it: requiredRakeM=+inf.
  double t = sightlineT(eye, head, focus);
  double fracBack = p.audienceDepthM > 0 ? backDist / p.audienceDepthM : 1;
  double fracHead = p.audienceDepthM > 0 ? headDist / p.audienceDepthM : 1;
  double coeff = fracBack * (1 - t) - fracHead;
  double constant = seatedEyeM * (1 - t) - headTopM + t * focus.y;
  r.requiredRakeM = coeff > 1e-9
      ? std::max(0.0, (0.06 - constant) / coeff)
      : (constant >= 0.06 ? 0.0
                           : std::numeric_limits<double>::infinity());
  r.note = r.clears ? "back row clears the head in front (planning model)"
           : !std::isfinite(r.requiredRakeM) ||
                     r.requiredRakeM > p.audienceDepthM
               ? "rake alone cannot practically clear the head in front "
                 "toward the downstage edge - raise the focus/stage or "
                 "stagger seating (planning model)"
               : "back row sightline is tight - more rake or higher stage helps";
  return r;
}

// ------------------------------------------------------------------- book
bool VenueBook::addTemplate(VenueTemplate t) {
  if (t.name.empty() || !t.defaults.finite() || find(t.name)) return false;
  templates_.push_back(std::move(t));
  return true;
}
bool VenueBook::removeTemplate(const std::string& name) {
  for (size_t i = 0; i < templates_.size(); ++i)
    if (modules::toLower(templates_[i].name) == modules::toLower(name)) {
      templates_.erase(templates_.begin() + long(i)); return true;
    }
  return false;
}
const VenueTemplate* VenueBook::find(const std::string& name) const {
  for (auto& t : templates_)
    if (modules::toLower(t.name) == modules::toLower(name) ||
        modules::toLower(t.nameIt) == modules::toLower(name)) return &t;
  return nullptr;
}
std::vector<const VenueTemplate*> VenueBook::search(const std::string& text) const {
  std::vector<const VenueTemplate*> out;
  for (auto& t : templates_) {
    if (text.empty() || modules::containsCi(t.name, text) ||
        modules::containsCi(t.nameIt, text) ||
        modules::containsCi(t.description, text) ||
        modules::containsCi(toString(t.kind), text)) { out.push_back(&t); continue; }
    for (auto& tag : t.tags)
      if (modules::containsCi(tag, text)) { out.push_back(&t); break; }
  }
  return out;
}
std::optional<VenueInstance> VenueBook::instantiate(
    const std::string& name, const std::string& instanceName) const {
  const VenueTemplate* t = find(name);
  if (!t) return std::nullopt;
  return buildVenue(*t, instanceName);
}
int VenueBook::addBuiltins() {
  int n = 0;
  for (auto& t : venueCatalog()) if (addTemplate(t)) ++n;
  return n;
}
std::string VenueBook::toJson() const {
  std::string s = "{\"schema\":\"lumen.stage5.venue-book\",\"version\":1,\"templates\":[";
  bool first = true;
  for (auto& t : templates_) { if (!first) s += ","; first = false; s += templateJson(t); }
  return s + "]}";
}
bool VenueBook::fromJson(const std::string& text, std::string* error) {
  auto j = parseJson(text, error);
  if (!j || j->type != Json::Type::Obj) {
    if (error && error->empty()) *error = "venue book JSON must be an object";
    return false;
  }
  const Json* arr = j->find("templates");
  if (!arr || arr->type != Json::Type::Arr) {
    if (error) *error = "missing templates array";
    return false;
  }
  std::vector<VenueTemplate> loaded;
  for (auto& e : arr->arr) {
    auto t = templateFromJson(e);
    if (!t) { if (error) *error = "invalid template entry";
    return false; }
    for (auto& o : loaded)
      if (modules::toLower(o.name) == modules::toLower(t->name)) {
        if (error) *error = "duplicate template name";
    return false;
      }
    loaded.push_back(std::move(*t));
  }
  templates_ = std::move(loaded);
  return true;
}

} // namespace lumen::stage5

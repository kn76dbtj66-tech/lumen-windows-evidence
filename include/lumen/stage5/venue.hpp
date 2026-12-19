#pragma once
// LUMEN stage5 — venue templates (Stage Designer depth 5).
// Parametric venue archetypes (proscenium, black box, thrust, arena,
// festival, club, ballroom, in-the-round) that expand into named zones
// (stage / wings / audience / FOH / backstage / exits), a capacity
// estimate, sightline helpers and egress-width planning figures.
// *** PLANNING MODEL ONLY: capacity, sightline and egress numbers are
// rough authoring aids over user-entered dimensions. They are NOT a
// building-code, fire-safety or accessibility compliance check. ***
// Demo/visualization only; no physical output of any kind.
// Coordinates: metres, x right, y up, z toward audience. The downstage
// edge is z=0, the stage extends to negative z, the audience to +z.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage5 {
using modules::Aabb;
using modules::Vec3;

inline constexpr const char* kVenueDisclaimer =
    "PLANNING ESTIMATE ONLY - capacity/sightline/egress figures derive from "
    "user-entered dimensions and rough area allowances; NOT a building, "
    "fire-safety or accessibility compliance check.";

enum class VenueKind { Proscenium, BlackBox, Thrust, ArenaEndStage,
                       FestivalOutdoor, Club, Ballroom, InTheRound };
const char* toString(VenueKind k);
std::optional<VenueKind> venueKindFromString(const std::string& s); // EN+IT

struct VenueParams {
  double stageWidthM = 12, stageDepthM = 8, stageHeightM = 1.0;
  double apronDepthM = 1.0;            // forestage in front of z=0
  double wingWidthM = 3.0;             // each side, 0 = none
  double backstageDepthM = 3.0;
  double roomWidthM = 24, roomDepthM = 30; // 0 depth = derive from zones
  double ceilingHeightM = 9.0;
  double gridHeightM = 7.5;            // lighting grid / trim reference
  double prosceniumWidthM = 0, prosceniumHeightM = 0; // 0 = n/a
  double orchestraPitDepthM = 0;
  double audienceWidthM = 0;           // 0 = room width
  double audienceDepthM = 14;
  double audienceGapM = 1.5;           // apron/pit front -> first row
  double audienceRakeM = 3.0;          // floor rise front -> back row
  double areaPerPersonM2 = 0.65;       // seated ~0.65, standing ~0.35
  bool standing = false;
  double fohDistanceM = 16;            // from downstage edge (z of FOH)
  double fohHeightM = 1.2;             // FOH platform / eye reference
  double fohWidthM = 4.0;
  int exitCount = 4;
  double exitWidthM = 1.6;             // clear width per exit (entered)
  double egressWidthPerPersonM = 0.005; // planning allowance only
  [[nodiscard]] bool finite() const;
};

struct VenueTemplate {
  VenueKind kind = VenueKind::Proscenium;
  std::string name;                    // e.g. "Proscenium theatre"
  std::string nameIt;
  std::string description;
  std::vector<std::string> tags;       // search terms EN+IT
  VenueParams defaults;
};
std::vector<VenueTemplate> venueCatalog();
std::optional<VenueTemplate> findVenueTemplate(const std::string& query); // ci

enum class ZoneKind { Stage, Apron, Wing, Audience, Foh, Backstage,
                      OrchestraPit, Exit, Proscenium };
const char* toString(ZoneKind k);

struct VenueZone {
  std::string name;                    // "Stage", "Wing SL", "Audience L"
  ZoneKind kind = ZoneKind::Stage;
  Aabb bounds;
  double areaM2 = 0;                   // footprint area
  int capacity = 0;                    // audience zones only
  std::string notes;
};

enum class VenueSeverity { Info, Warning, Error };
struct VenueDiagnostic {
  VenueSeverity severity = VenueSeverity::Info;
  std::string code, message;
};
// Validate raw params for a kind WITHOUT mutating them.
std::vector<VenueDiagnostic> validateVenueParams(VenueKind kind,
                                                 const VenueParams& p);

struct VenueInstance {
  VenueKind kind = VenueKind::Proscenium;
  std::string name;
  VenueParams params;                  // sanitized copy actually used
  std::vector<VenueZone> zones;
  Aabb bounds;                         // union of zones, top = ceiling
  Vec3 fohPosition;                    // centre of FOH zone (eye ref)
  Vec3 stageCenter;                    // aim reference on stage
  int capacityEstimate = 0;
  double audienceAreaM2 = 0;
  double totalExitWidthM = 0;
  double requiredExitWidthM = 0;       // planning allowance, see disclaimer
  bool egressWithinAllowance = false;  // entered width >= allowance
  double fohThrowM = 0;                // FOH -> stage centre aim (+1.6 m)
  std::vector<VenueDiagnostic> diagnostics; // incl. sanitization notes
  std::string disclaimer = kVenueDisclaimer;
  const VenueZone* zone(const std::string& name) const;      // ci exact
  std::vector<const VenueZone*> zonesOfKind(ZoneKind k) const;
  const VenueZone* zoneAt(Vec3 p) const; // first zone containing p (XZ+Y)
  [[nodiscard]] bool containsXZ(Vec3 p) const;
  std::string toJson() const;
  std::string zonesCsv() const;
};
// Build (sanitizes impossible values, reporting each adjustment in
// diagnostics; never fails on finite input, returns nullopt only for
// non-finite params).
std::optional<VenueInstance> buildVenue(VenueKind kind, const VenueParams& p,
                                        const std::string& name = "");
std::optional<VenueInstance> buildVenue(const VenueTemplate& t,
                                        const std::string& name = "");
std::optional<VenueInstance> venueFromJson(const std::string& text,
                                           std::string* error = nullptr);
// Scale every length (areas/capacity follow); exit count is kept.
VenueParams scaledVenueParams(const VenueParams& p, double factor);

// ------------------------------------------------------------- sightlines
// C-value style clearance: vertical distance (m) between the sightline
// eye->focus and the top of the head in front, measured at the head's
// horizontal distance from the eye. Positive = clears the head.
double sightlineClearanceM(Vec3 eye, Vec3 headTopFront, Vec3 focus);
// Eye height needed at eyeXZ for `clearanceM` over headTopFront to focus.
double requiredEyeHeightM(double eyeX, double eyeZ, Vec3 headTopFront,
                          Vec3 focus, double clearanceM = 0.06);
// Audience rake check: clearance for a back row eye over the row in front
// of it toward a focus at the downstage edge, from venue params.
// requiredRakeM solves with both rows' floors rising with the rake;
// +inf when rake alone cannot achieve 60 mm clearance to the downstage
// edge (a value >> audience depth likewise means "not practical").
struct RakeCheck { double clearanceM = 0; bool clears = false;
                   double requiredRakeM = 0; std::string note; };
RakeCheck checkAudienceRake(const VenueInstance& v, int rows = 12,
                            double seatedEyeM = 1.15, double headTopM = 1.30);

// ------------------------------------------------- custom template library
class VenueBook {
 public:
  bool addTemplate(VenueTemplate t);   // rejects empty/dup name (ci)
  bool removeTemplate(const std::string& name);
  const VenueTemplate* find(const std::string& name) const; // ci exact
  std::vector<const VenueTemplate*> search(const std::string& text) const;
  const std::vector<VenueTemplate>& templates() const { return templates_; }
  std::optional<VenueInstance> instantiate(const std::string& name,
                                           const std::string& instanceName = "") const;
  // Seed with the builtin catalog (skips names already present).
  int addBuiltins();
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
 private:
  std::vector<VenueTemplate> templates_;
};

} // namespace lumen::stage5

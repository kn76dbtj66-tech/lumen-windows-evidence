// LUMEN stage20 tests — camping zones, accreditation desks, lockers.
#include "lumen/stage20/stage20.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
using namespace lumen::stage20;
static int checks = 0, fails = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; \
  std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b) CHECK(std::abs((a) - (b)) < 1e-9)
template <typename D> static bool hasCode(const std::vector<D>& d, const char* c) {
  for (auto& x : d) { if (x.code == c) return true; }
  return false;
}

int main() {
  // ---------- camping ----------
  CampingZone z; z.name = "North Tents";
  NEAR(campingFootprintM2(z), 4000); NEAR(campingPerimeterM(z), 260);
  NEAR(*campingAreaPerPitchM2(z), 100); CHECK(campingCapacityPersons(z) == 160);
  CHECK(!campingUtilisation(z)); CHECK(!campingCamperShortfall(z));
  CHECK(!campingPitchesRequired(z)); CHECK(!campingPitchShortfall(z));
  CHECK(!campingAreaPerCamperM2(z)); CHECK(!campingCamperNights(z));
  CHECK(!campingWaterLitres(z)); CHECK(!campingTankfulsRequired(z));
  CHECK(!campingEnergyKwh(z)); CHECK(!campingHookupsRequired(z));
  CHECK(!campingHookupShortfall(z)); CHECK(!campingTotalMassKg(z));
  CHECK(campingUtilisationStatus(z) == CampingUtilisationStatus::Unknown);
  CHECK(campingAreaStatus(z) == CampingAreaStatus::Unknown);
  CHECK(campingHookupStatus(z) == CampingHookupStatus::Unknown);
  CHECK(campingDistanceStatus(z) == CampingDistanceStatus::Unknown);
  CHECK(explainCamping(z).find(kCampingDisclaimer) != std::string::npos);
  CHECK(validateCamping({z}).empty());

  CampingZone f = z; f.expectedCampers = 128; f.nights = 3;
  f.hookupsEntered = 20; f.hookupsPerPitch = 0.5;
  f.waterLitresPerCamperNight = 10; f.tankLitres = 1000;
  f.powerKw = 8; f.hoursPerNight = 10;
  NEAR(*campingUtilisation(f), 0.8); CHECK(campingCamperShortfall(f) == 0);
  CHECK(campingPitchesRequired(f) == 32); CHECK(campingPitchShortfall(f) == 0);
  NEAR(*campingAreaPerCamperM2(f), 31.25); NEAR(*campingCamperNights(f), 384);
  NEAR(*campingWaterLitres(f), 3840); CHECK(campingTankfulsRequired(f) == 4);
  f.tankLitres = 1920; CHECK(campingTankfulsRequired(f) == 2);  // exact fit
  NEAR(*campingEnergyKwh(f), 240);
  CHECK(campingHookupsRequired(f) == 20); CHECK(campingHookupShortfall(f) == 0);
  CHECK(campingHookupStatus(f) == CampingHookupStatus::MeetsEnteredNeed);
  f.hookupsEntered = 19; CHECK(campingHookupShortfall(f) == 1);
  CHECK(campingHookupStatus(f) == CampingHookupStatus::BelowEnteredNeed);
  CHECK(hasCode(validateCamping({f}), "hookup-shortfall"));
  f.hookupsEntered = 20;
  f.expectedCampers = 160;  // exact capacity: 40 pitches, no extra
  NEAR(*campingUtilisation(f), 1); CHECK(campingPitchesRequired(f) == 40);
  CHECK(campingPitchShortfall(f) == 0);
  f.expectedCampers = 161;
  CHECK(campingPitchesRequired(f) == 41); CHECK(campingPitchShortfall(f) == 1);
  CHECK(campingCamperShortfall(f) == 1);
  CHECK(hasCode(validateCamping({f}), "camper-shortfall"));
  f.expectedCampers = 128; f.maxUtilisation = 0.8;  // exactly at ceiling
  CHECK(campingUtilisationStatus(f) == CampingUtilisationStatus::WithinEnteredMax);
  f.maxUtilisation = 0.79;
  CHECK(campingUtilisationStatus(f) == CampingUtilisationStatus::OverEnteredMax);
  CHECK(hasCode(validateCamping({f}), "utilisation-over-entered-max"));
  f.maxUtilisation = 0.9; f.minAreaPerPitchM2 = 100;
  CHECK(campingAreaStatus(f) == CampingAreaStatus::MeetsEnteredMinimum);
  f.minAreaPerPitchM2 = 101;
  CHECK(campingAreaStatus(f) == CampingAreaStatus::BelowEnteredMinimum);
  CHECK(hasCode(validateCamping({f}), "area-below-entered-minimum"));
  f.minAreaPerPitchM2 = 90; f.maxDistanceM = 500;
  CHECK(campingDistanceStatus(f) == CampingDistanceStatus::Unknown);
  f.distanceEntered = true; f.distanceToArenaM = 0;  // entered true zero
  CHECK(campingDistanceStatus(f) == CampingDistanceStatus::WithinEnteredMax);
  f.distanceToArenaM = 600;
  CHECK(campingDistanceStatus(f) == CampingDistanceStatus::OverEnteredMax);
  CHECK(hasCode(validateCamping({f}), "distance-over-entered-max"));
  f.distanceToArenaM = 300;
  f.infrastructureMassKg = 1000; CHECK(!campingTotalMassKg(f));  // both or unknown
  f.fitoutMassKg = 500; NEAR(*campingTotalMassKg(f), 1500);

  CampingZone noNights = z; noNights.expectedCampers = 10;
  CHECK(hasCode(validateCamping({noNights}), "campers-without-nights"));
  CampingZone waterOnly = z; waterOnly.waterLitresPerCamperNight = 5;
  CHECK(hasCode(validateCamping({waterOnly}), "water-rate-without-campers"));
  CampingZone pwr = z; pwr.powerKw = 2;
  CHECK(hasCode(validateCamping({pwr}), "power-without-duration"));
  CampingZone longNight = f; longNight.hoursPerNight = 25;
  CHECK(hasCode(validateCamping({longNight}), "hours-per-night-over-24"));
  CampingZone ceilOver = z; ceilOver.maxUtilisation = 1.2;
  CHECK(hasCode(validateCamping({ceilOver}), "utilisation-ceiling-over-one"));
  CampingZone nan = z; nan.widthM = std::numeric_limits<double>::quiet_NaN();
  CHECK(hasCode(validateCamping({nan}), "non-finite"));
  CampingZone below = z; below.base.y = -1;
  CHECK(hasCode(validateCamping({below}), "base-below-ground"));
  CampingZone dup = z;
  CHECK(hasCode(validateCamping({z, dup}), "duplicate-name"));
  CHECK(hasCode(validateCamping({z, dup}), "footprint-overlap"));
  CampingZone edge = z; edge.name = "Edge"; edge.base.x = z.base.x + 80;
  CHECK(!hasCode(validateCamping({z, edge}), "footprint-overlap"));

  CHECK(campingKindFromString("Campervan pitch") == CampingKind::CampervanPitch);
  CHECK(campingKindFromString("piazzola famiglia") == CampingKind::FamilyPitch);
  CHECK(!campingKindFromString("stage"));
  CHECK(suggestCampingKind("area glamping nord") == CampingKind::GlampingUnit);
  CHECK(suggestCampingKind("piazzole camper") == CampingKind::CampervanPitch);
  CHECK(suggestCampingKind("piazzola accessibile") == CampingKind::AccessiblePitch);
  CHECK(suggestCampingKind("family camping") == CampingKind::FamilyPitch);
  CHECK(suggestCampingKind("campeggio equipaggio") == CampingKind::CrewCamping);
  CHECK(suggestCampingKind("tende nord") == CampingKind::TentPitch);
  CHECK(!suggestCampingKind("FOH"));
  for (auto k : {CampingKind::TentPitch, CampingKind::CampervanPitch,
                 CampingKind::GlampingUnit, CampingKind::CrewCamping,
                 CampingKind::AccessiblePitch, CampingKind::FamilyPitch}) {
    CHECK(campingKindFromString(toString(k)) == k);
    CHECK(campingKindFromString(campingKindNameIt(k)) == k);
  }

  CampingBook cb;
  CHECK(cb.add(f));
  CampingZone z2 = z; z2.name = "Camper West"; z2.kind = CampingKind::CampervanPitch;
  z2.base = {60, 0, 60}; z2.widthM = 40; z2.depthM = 25; z2.pitches = 20;
  z2.personsPerPitch = 2; z2.quantity = 2; z2.expectedCampers = 30;
  z2.nights = 2; z2.waterLitresPerCamperNight = 5;
  z2.infrastructureMassKg = 400; z2.fitoutMassKg = 100;
  z2.notes = "quiet, \"west\"";
  CHECK(cb.add(z2)); CHECK(!cb.add(z2));
  CHECK(cb.find("camper west") != nullptr); CHECK(cb.find("nope") == nullptr);
  CHECK(cb.search("piazzola camper").size() == 1); CHECK(cb.search("").size() == 2);
  CHECK(cb.byKind(CampingKind::TentPitch).size() == 1);
  CHECK(cb.byKind(CampingKind::GlampingUnit).empty());
  CHECK(cb.totalQuantity() == 3); CHECK(cb.totalPitches() == 80);
  CHECK(cb.totalExpectedCampers() == 188); NEAR(cb.totalFootprintM2(), 6000);
  NEAR(*cb.totalMassKg(), 2500); NEAR(*cb.totalCamperNights(), 504);
  NEAR(*cb.totalWaterLitres(), 4440);
  CHECK(cb.unknownMassCount() == 0); CHECK(cb.overUtilisedCount() == 0);
  CHECK(cb.largestZoneName() == "North Tents");
  std::string json = cb.toJson();
  CampingBook cb2; std::string err;
  CHECK(cb2.fromJson(json, &err));
  CHECK(cb2.zones().size() == 2);
  CHECK(cb2.find("Camper West")->notes == "quiet, \"west\"");
  CHECK(cb2.find("North Tents")->distanceEntered);
  NEAR(*cb2.totalWaterLitres(), 4440);
  CHECK(!cb2.fromJson("{bad", &err)); CHECK(!err.empty());
  CHECK(!cb2.fromJson("{}", &err));
  CHECK(!cb2.fromJson("{\"camping\":[{\"name\":\"\"}]}", &err));
  std::string csv = cb.scheduleCsv();
  CHECK(csv.find(kCampingDisclaimer) != std::string::npos);
  CHECK(csv.find("\"quiet") == std::string::npos);  // notes not in schedule
  CHECK(csv.find("North Tents,Tent pitch,1,40,4000,160,0.8") != std::string::npos);
  CHECK(cb.remove("CAMPER WEST")); CHECK(!cb.remove("Camper West"));
  CHECK(cb.zones().size() == 1);
  CampingBook emptyCb;
  CHECK(!emptyCb.largestZoneName()); NEAR(*emptyCb.totalMassKg(), 0);

  // ---------- accreditation ----------
  AccreditationDesk d; d.name = "Crew Accreditation";
  NEAR(accreditationFootprintM2(d), 48); NEAR(accreditationPerimeterM(d), 32);
  NEAR(*accreditationAreaPerStationM2(d), 12);
  CHECK(!accreditationPassesPerHour(d)); CHECK(!accreditationCapacityPasses(d));
  CHECK(!accreditationUtilisation(d)); CHECK(!accreditationPassShortfall(d));
  CHECK(!accreditationStationsRequired(d));
  CHECK(!accreditationStationShortfall(d));
  CHECK(!accreditationClearanceHours(d));
  CHECK(!accreditationReprintsExpected(d)); CHECK(!accreditationStockNeeded(d));
  CHECK(!accreditationStockShortfall(d)); CHECK(!accreditationPassesPerStaff(d));
  CHECK(!accreditationTotalMassKg(d));
  CHECK(accreditationUtilisationStatus(d) ==
        AccreditationUtilisationStatus::Unknown);
  CHECK(accreditationClearanceStatus(d) == AccreditationClearanceStatus::Unknown);
  CHECK(accreditationStockStatus(d) == AccreditationStockStatus::Unknown);
  CHECK(accreditationAreaStatus(d) == AccreditationAreaStatus::Unknown);
  CHECK(explainAccreditation(d).find(kAccreditationDisclaimer) != std::string::npos);
  CHECK(validateAccreditation({d}).empty());

  AccreditationDesk g = d; g.passesToIssue = 480; g.minutesPerPass = 2;
  g.operatingHours = 5; g.passStockEntered = 500;
  g.reprintFraction = 0.05; g.reprintEntered = true; g.staffEntered = 6;
  NEAR(*accreditationPassesPerHour(g), 120);
  NEAR(*accreditationCapacityPasses(g), 600);
  NEAR(*accreditationUtilisation(g), 0.8);
  NEAR(*accreditationPassShortfall(g), 0);
  CHECK(accreditationStationsRequired(g) == 4);
  CHECK(accreditationStationShortfall(g) == 0);
  NEAR(*accreditationClearanceHours(g), 4);
  NEAR(*accreditationReprintsExpected(g), 24);
  CHECK(accreditationStockNeeded(g) == 504);
  CHECK(accreditationStockShortfall(g) == 4);
  CHECK(accreditationStockStatus(g) == AccreditationStockStatus::BelowEnteredNeed);
  CHECK(hasCode(validateAccreditation({g}), "stock-shortfall"));
  g.passStockEntered = 504;
  CHECK(accreditationStockStatus(g) == AccreditationStockStatus::CoversEnteredNeed);
  NEAR(*accreditationPassesPerStaff(g), 80);
  g.passesToIssue = 600;  // exact window capacity, no extra station
  NEAR(*accreditationUtilisation(g), 1);
  CHECK(accreditationStationsRequired(g) == 4);
  NEAR(*accreditationClearanceHours(g), 5);
  g.passesToIssue = 601;
  CHECK(accreditationStationsRequired(g) == 5);
  CHECK(accreditationStationShortfall(g) == 1);
  NEAR(*accreditationPassShortfall(g), 1);
  CHECK(hasCode(validateAccreditation({g}), "pass-shortfall"));
  g.passesToIssue = 480; g.maxUtilisation = 0.8;
  CHECK(accreditationUtilisationStatus(g) ==
        AccreditationUtilisationStatus::WithinEnteredMax);
  g.maxUtilisation = 0.79;
  CHECK(accreditationUtilisationStatus(g) ==
        AccreditationUtilisationStatus::OverEnteredMax);
  CHECK(hasCode(validateAccreditation({g}), "utilisation-over-entered-max"));
  g.maxUtilisation = 0.85; g.maxClearanceHours = 4;
  CHECK(accreditationClearanceStatus(g) ==
        AccreditationClearanceStatus::WithinEnteredMax);
  g.maxClearanceHours = 3.9;
  CHECK(accreditationClearanceStatus(g) ==
        AccreditationClearanceStatus::OverEnteredMax);
  CHECK(hasCode(validateAccreditation({g}), "clearance-over-entered-max"));
  g.maxClearanceHours = 5; g.minAreaPerStationM2 = 12;
  CHECK(accreditationAreaStatus(g) ==
        AccreditationAreaStatus::MeetsEnteredMinimum);
  g.minAreaPerStationM2 = 13;
  CHECK(accreditationAreaStatus(g) ==
        AccreditationAreaStatus::BelowEnteredMinimum);
  g.minAreaPerStationM2 = 10;
  g.deskMassKg = 300; CHECK(!accreditationTotalMassKg(g));
  g.fitoutMassKg = 100; NEAR(*accreditationTotalMassKg(g), 400);

  AccreditationDesk noReprint = g; noReprint.reprintEntered = false;
  CHECK(!accreditationReprintsExpected(noReprint));  // stays unknown
  CHECK(!accreditationStockNeeded(noReprint));
  CHECK(accreditationStockStatus(noReprint) == AccreditationStockStatus::Unknown);
  CHECK(hasCode(validateAccreditation({noReprint}),
                "stock-without-reprint-figure"));
  AccreditationDesk zeroReprint = g;
  zeroReprint.reprintFraction = 0;  // entered true zero
  NEAR(*accreditationReprintsExpected(zeroReprint), 0);
  CHECK(accreditationStockNeeded(zeroReprint) == 480);
  AccreditationDesk badReprint = g; badReprint.reprintFraction = 1.5;
  CHECK(hasCode(validateAccreditation({badReprint}),
                "reprint-fraction-out-of-range"));
  AccreditationDesk noRate = d; noRate.passesToIssue = 10;
  CHECK(hasCode(validateAccreditation({noRate}), "passes-without-rate"));
  CHECK(hasCode(validateAccreditation({noRate}), "passes-without-window"));
  AccreditationDesk ceilOverA = d; ceilOverA.maxUtilisation = 1.2;
  CHECK(hasCode(validateAccreditation({ceilOverA}),
                "utilisation-ceiling-over-one"));
  AccreditationDesk nanA = d;
  nanA.minutesPerPass = std::numeric_limits<double>::quiet_NaN();
  CHECK(hasCode(validateAccreditation({nanA}), "non-finite"));
  AccreditationDesk dupA = d;
  CHECK(hasCode(validateAccreditation({d, dupA}), "duplicate-name"));
  CHECK(hasCode(validateAccreditation({d, dupA}), "footprint-overlap"));
  AccreditationDesk edgeA = d; edgeA.name = "Edge"; edgeA.base.x = 12;
  CHECK(!hasCode(validateAccreditation({d, edgeA}), "footprint-overlap"));

  CHECK(accreditationKindFromString("Media desk") == AccreditationKind::MediaDesk);
  CHECK(accreditationKindFromString("banco volontari") ==
        AccreditationKind::VolunteerDesk);
  CHECK(!accreditationKindFromString("stage"));
  CHECK(suggestAccreditationKind("accrediti volontari") ==
        AccreditationKind::VolunteerDesk);
  CHECK(suggestAccreditationKind("banco stampa") == AccreditationKind::MediaDesk);
  CHECK(suggestAccreditationKind("accrediti fornitori") ==
        AccreditationKind::VendorDesk);
  CHECK(suggestAccreditationKind("guest list desk") == AccreditationKind::GuestDesk);
  CHECK(suggestAccreditationKind("banco artisti") == AccreditationKind::ArtistDesk);
  CHECK(suggestAccreditationKind("accrediti equipaggio") ==
        AccreditationKind::CrewDesk);
  CHECK(!suggestAccreditationKind("FOH"));
  for (auto k : {AccreditationKind::ArtistDesk, AccreditationKind::CrewDesk,
                 AccreditationKind::MediaDesk, AccreditationKind::VendorDesk,
                 AccreditationKind::GuestDesk, AccreditationKind::VolunteerDesk}) {
    CHECK(accreditationKindFromString(toString(k)) == k);
    CHECK(accreditationKindFromString(accreditationKindNameIt(k)) == k);
  }

  AccreditationBook ab;
  CHECK(ab.add(g));
  AccreditationDesk d2 = d; d2.name = "Media Desk"; d2.kind = AccreditationKind::MediaDesk;
  d2.base = {20, 0, 55}; d2.widthM = 8; d2.depthM = 3; d2.stations = 2;
  d2.quantity = 2; d2.passesToIssue = 100; d2.minutesPerPass = 3;
  d2.operatingHours = 5; d2.deskMassKg = 150; d2.fitoutMassKg = 50;
  d2.notes = "press, \"photo\"";
  CHECK(ab.add(d2)); CHECK(!ab.add(d2));
  CHECK(ab.find("media desk") != nullptr); CHECK(ab.find("nope") == nullptr);
  CHECK(ab.search("banco stampa").size() == 1); CHECK(ab.search("").size() == 2);
  CHECK(ab.byKind(AccreditationKind::CrewDesk).size() == 1);
  CHECK(ab.byKind(AccreditationKind::GuestDesk).empty());
  CHECK(ab.totalQuantity() == 3); CHECK(ab.totalStations() == 8);
  CHECK(ab.totalPassesToIssue() == 680); NEAR(ab.totalFootprintM2(), 96);
  NEAR(*ab.totalMassKg(), 800); NEAR(*ab.totalCapacityPasses(), 1000);
  CHECK(ab.unknownMassCount() == 0); CHECK(ab.overUtilisedCount() == 0);
  CHECK(ab.largestDeskName() == "Crew Accreditation");
  AccreditationBook ab2;
  CHECK(ab2.fromJson(ab.toJson(), &err));
  CHECK(ab2.desks().size() == 2);
  CHECK(ab2.find("Media Desk")->notes == "press, \"photo\"");
  CHECK(ab2.find("Crew Accreditation")->reprintEntered);
  NEAR(*ab2.totalCapacityPasses(), 1000);
  CHECK(!ab2.fromJson("{bad", &err));
  CHECK(!ab2.fromJson("{}", &err));
  CHECK(!ab2.fromJson("{\"accreditation\":[{\"name\":\"\"}]}", &err));
  std::string csvA = ab.scheduleCsv();
  CHECK(csvA.find(kAccreditationDisclaimer) != std::string::npos);
  CHECK(csvA.find("Crew Accreditation,Crew desk,1,4,48,600,0.8") !=
        std::string::npos);
  CHECK(ab.remove("MEDIA DESK")); CHECK(!ab.remove("Media Desk"));
  AccreditationBook emptyAb;
  CHECK(!emptyAb.largestDeskName()); NEAR(*emptyAb.totalMassKg(), 0);
  AccreditationBook unknownAb; CHECK(unknownAb.add(d));
  CHECK(!unknownAb.totalMassKg()); CHECK(!unknownAb.totalCapacityPasses());
  CHECK(unknownAb.unknownMassCount() == 1);

  // ---------- lockers ----------
  LockerUnit u; u.name = "Main Lockers";
  NEAR(lockerFootprintM2(u), 20); NEAR(lockerPerimeterM(u), 24);
  NEAR(*lockerAreaPerCompartmentM2(u), 0.2);
  CHECK(!lockerTurnovers(u)); CHECK(!lockerCapacityItems(u));
  CHECK(!lockerUtilisation(u)); CHECK(!lockerItemShortfall(u));
  CHECK(!lockerCompartmentsRequired(u)); CHECK(!lockerCompartmentShortfall(u));
  CHECK(!lockerMeanOccupied(u)); CHECK(!lockerPeakUtilisation(u));
  CHECK(!lockerPowerKw(u)); CHECK(!lockerEnergyKwh(u)); CHECK(!lockerTotalMassKg(u));
  CHECK(lockerUtilisationStatus(u) == LockerUtilisationStatus::Unknown);
  CHECK(lockerPeakStatus(u) == LockerPeakStatus::Unknown);
  CHECK(lockerAreaStatus(u) == LockerAreaStatus::Unknown);
  CHECK(explainLockers(u).find(kLockersDisclaimer) != std::string::npos);
  CHECK(validateLockers({u}).empty());

  LockerUnit h = u; h.expectedItems = 400; h.peakItemsEntered = 90;
  h.dwellHours = 2; h.operatingHours = 10; h.wattsPerCompartment = 10;
  NEAR(*lockerTurnovers(h), 5); NEAR(*lockerCapacityItems(h), 500);
  NEAR(*lockerUtilisation(h), 0.8); NEAR(*lockerItemShortfall(h), 0);
  CHECK(lockerCompartmentsRequired(h) == 80);
  CHECK(lockerCompartmentShortfall(h) == 0);
  NEAR(*lockerMeanOccupied(h), 80); NEAR(*lockerPeakUtilisation(h), 0.9);
  NEAR(*lockerPowerKw(h), 1); NEAR(*lockerEnergyKwh(h), 10);
  h.expectedItems = 500;  // exact window capacity, no extra compartment
  NEAR(*lockerUtilisation(h), 1); CHECK(lockerCompartmentsRequired(h) == 100);
  CHECK(lockerCompartmentShortfall(h) == 0);
  h.expectedItems = 501;
  CHECK(lockerCompartmentsRequired(h) == 101);
  CHECK(lockerCompartmentShortfall(h) == 1);
  NEAR(*lockerItemShortfall(h), 1);
  CHECK(hasCode(validateLockers({h}), "item-shortfall"));
  h.expectedItems = 400; h.maxUtilisation = 0.8;
  CHECK(lockerUtilisationStatus(h) == LockerUtilisationStatus::WithinEnteredMax);
  h.maxUtilisation = 0.79;
  CHECK(lockerUtilisationStatus(h) == LockerUtilisationStatus::OverEnteredMax);
  CHECK(hasCode(validateLockers({h}), "utilisation-over-entered-max"));
  h.maxUtilisation = 0.85; h.maxPeakUtilisation = 0.9;
  CHECK(lockerPeakStatus(h) == LockerPeakStatus::WithinEnteredMax);
  h.maxPeakUtilisation = 0.89;
  CHECK(lockerPeakStatus(h) == LockerPeakStatus::OverEnteredMax);
  CHECK(hasCode(validateLockers({h}), "peak-over-entered-max"));
  h.maxPeakUtilisation = 0.95; h.minAreaPerCompartmentM2 = 0.2;
  CHECK(lockerAreaStatus(h) == LockerAreaStatus::MeetsEnteredMinimum);
  h.minAreaPerCompartmentM2 = 0.21;
  CHECK(lockerAreaStatus(h) == LockerAreaStatus::BelowEnteredMinimum);
  CHECK(hasCode(validateLockers({h}), "area-below-entered-minimum"));
  h.minAreaPerCompartmentM2 = 0.15;
  h.unitMassKg = 800; CHECK(!lockerTotalMassKg(h));
  h.fitoutMassKg = 200; NEAR(*lockerTotalMassKg(h), 1000);

  LockerUnit noDwell = u; noDwell.expectedItems = 10;
  CHECK(hasCode(validateLockers({noDwell}), "items-without-dwell"));
  CHECK(hasCode(validateLockers({noDwell}), "items-without-window"));
  LockerUnit longDwell = h; longDwell.dwellHours = 12;
  CHECK(hasCode(validateLockers({longDwell}), "dwell-exceeds-window"));
  NEAR(*lockerTurnovers(longDwell), 10.0 / 12.0);
  LockerUnit bigPeak = h; bigPeak.peakItemsEntered = 120;
  CHECK(hasCode(validateLockers({bigPeak}), "peak-exceeds-compartments"));
  LockerUnit ceilOverL = u; ceilOverL.maxPeakUtilisation = 1.2;
  CHECK(hasCode(validateLockers({ceilOverL}), "utilisation-ceiling-over-one"));
  LockerUnit nanL = u; nanL.dwellHours = std::numeric_limits<double>::quiet_NaN();
  CHECK(hasCode(validateLockers({nanL}), "non-finite"));
  LockerUnit dupL = u;
  CHECK(hasCode(validateLockers({u, dupL}), "duplicate-name"));
  CHECK(hasCode(validateLockers({u, dupL}), "footprint-overlap"));
  LockerUnit edgeL = u; edgeL.name = "Edge"; edgeL.base.x = u.base.x + 10;
  CHECK(!hasCode(validateLockers({u, edgeL}), "footprint-overlap"));

  CHECK(lockerKindFromString("Charging lockers") == LockerKind::ChargingLockers);
  CHECK(lockerKindFromString("guardaroba") == LockerKind::Cloakroom);
  CHECK(!lockerKindFromString("stage"));
  CHECK(suggestLockerKind("armadietti ricarica telefoni") ==
        LockerKind::ChargingLockers);
  CHECK(suggestLockerKind("guardaroba nord") == LockerKind::Cloakroom);
  CHECK(suggestLockerKind("deposito valori") == LockerKind::ValuablesStore);
  CHECK(suggestLockerKind("deposito strumenti") == LockerKind::InstrumentStore);
  CHECK(suggestLockerKind("deposito borse") == LockerKind::BagStore);
  CHECK(suggestLockerKind("armadietti ingresso") == LockerKind::LockerBank);
  CHECK(!suggestLockerKind("FOH"));
  for (auto k : {LockerKind::LockerBank, LockerKind::Cloakroom,
                 LockerKind::ChargingLockers, LockerKind::ValuablesStore,
                 LockerKind::InstrumentStore, LockerKind::BagStore}) {
    CHECK(lockerKindFromString(toString(k)) == k);
    CHECK(lockerKindFromString(lockerKindNameIt(k)) == k);
  }

  LockerBook lb;
  CHECK(lb.add(h));
  LockerUnit u2 = u; u2.name = "Charging East";
  u2.kind = LockerKind::ChargingLockers; u2.base = {50, 0, 55};
  u2.widthM = 5; u2.compartments = 50; u2.quantity = 2;
  u2.expectedItems = 100; u2.dwellHours = 5; u2.operatingHours = 10;
  u2.wattsPerCompartment = 20; u2.unitMassKg = 300; u2.fitoutMassKg = 100;
  u2.notes = "usb, \"fast\"";
  CHECK(lb.add(u2)); CHECK(!lb.add(u2));
  CHECK(lb.find("charging east") != nullptr); CHECK(lb.find("nope") == nullptr);
  CHECK(lb.search("ricarica").size() == 1); CHECK(lb.search("").size() == 2);
  CHECK(lb.byKind(LockerKind::LockerBank).size() == 1);
  CHECK(lb.byKind(LockerKind::Cloakroom).empty());
  CHECK(lb.totalQuantity() == 3); CHECK(lb.totalCompartments() == 200);
  CHECK(lb.totalExpectedItems() == 600); NEAR(lb.totalFootprintM2(), 40);
  NEAR(*lb.totalMassKg(), 1800); NEAR(*lb.totalCapacityItems(), 700);
  NEAR(*lb.totalEnergyKwh(), 30);
  CHECK(lb.unknownMassCount() == 0); CHECK(lb.overUtilisedCount() == 0);
  CHECK(lb.largestUnitName() == "Main Lockers");
  LockerBook lb2;
  CHECK(lb2.fromJson(lb.toJson(), &err));
  CHECK(lb2.units().size() == 2);
  CHECK(lb2.find("Charging East")->notes == "usb, \"fast\"");
  NEAR(*lb2.totalCapacityItems(), 700); NEAR(*lb2.totalEnergyKwh(), 30);
  CHECK(!lb2.fromJson("{bad", &err));
  CHECK(!lb2.fromJson("{}", &err));
  CHECK(!lb2.fromJson("{\"lockers\":[{\"name\":\"\"}]}", &err));
  std::string csvL = lb.scheduleCsv();
  CHECK(csvL.find(kLockersDisclaimer) != std::string::npos);
  CHECK(csvL.find("Main Lockers,Locker bank,1,100,20,500,0.8") !=
        std::string::npos);
  CHECK(lb.remove("CHARGING EAST")); CHECK(!lb.remove("Charging East"));
  LockerBook emptyLb;
  CHECK(!emptyLb.largestUnitName()); NEAR(*emptyLb.totalMassKg(), 0);
  LockerBook unknownLb; CHECK(unknownLb.add(u));
  CHECK(!unknownLb.totalMassKg()); CHECK(!unknownLb.totalCapacityItems());
  CHECK(!unknownLb.totalEnergyKwh()); CHECK(unknownLb.unknownMassCount() == 1);

  // Light perf smoke: explain+validate stay cheap at book scale.
  auto t0 = std::chrono::steady_clock::now();
  double sink = 0;
  for (int i = 0; i < 2000; ++i) {
    sink += static_cast<double>(explainCamping(f).size());
    sink += static_cast<double>(validateAccreditation({g}).size());
    sink += static_cast<double>(explainLockers(h).size());
  }
  auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - t0).count();
  CHECK(sink > 0); CHECK(ms < 5000);
  std::printf("stage20: %d checks, %d fails (perf smoke %lld ms)\n", checks,
              fails, static_cast<long long>(ms));
  return fails ? 1 : 0;
}

#pragma once
// LUMEN hal15 -- cable ramp / floor-crossing planning.
//
// hal9 planned cable runs and hal14 getting the rig to the venue; the
// feeder still has to cross the floor where crew, audience, wheelchairs
// and forklifts pass. This module plans that crossing: channel fill by
// cable cross-section, whether a cable physically fits the channel,
// sections needed to cover the crossing width, slope/angle of the ramp
// profile, and static + dynamic axle/wheel load against the ramp rating.
//
// SAFETY (AGENTS.md S39 / SAFETY.md): arithmetic only. Nothing here lays
// a ramp, routes or energises a cable, drives a vehicle, opens a
// device/socket, transmits DMX/RF/network traffic, or enables output.
// Fill, slope and load figures are labelled planning heuristics, not a
// ramp manufacturer's rating, accessibility certification or site risk
// assessment. An unknown axle rating never passes silently.
#include <string>
#include <vector>

#include "lumen/hal2/common.hpp"

namespace lumen::hal15 {

// Ramp slope as rise/run percent. Invalid (run <= 0, height < 0,
// non-finite) -> 0. 1:12 wheelchair heuristic = 8.33%.
[[nodiscard]] double rampSlopePercent(double heightMm, double runMm);
// Slope angle in degrees, atan(height/run). Invalid -> 0.
[[nodiscard]] double rampAngleDeg(double heightMm, double runMm);
// Channel / cable cross-section areas (mm^2). Invalid -> 0.
[[nodiscard]] double channelAreaMm2(double widthMm, double heightMm);
[[nodiscard]] double cableAreaMm2(double diameterMm);
// Fill fraction of one channel: sum of cable areas / channel area.
// Diameters <= 0 are ignored; invalid channel -> 0. May exceed 1.
[[nodiscard]] double channelFillFraction(const std::vector<double>& diametersMm,
                                         double channelWidthMm,
                                         double channelHeightMm);
// Sections to cover a crossing: ceil(width / sectionLength), at least
// 1 for a positive width. Invalid -> 0.
[[nodiscard]] int requiredRampSections(double crossingWidthM, double sectionLengthM);
// Load on one wheel: axleKg / wheelsPerAxle. Invalid -> 0.
[[nodiscard]] double wheelLoadKg(double axleKg, int wheelsPerAxle = 2);
// Dynamic (impact) load: static * factor, factor clamped to [1, 3]
// (a factor below 1 would understate the load, so it never applies).
// Invalid static -> 0; non-finite factor -> static load.
[[nodiscard]] double dynamicLoadKg(double staticKg, double dynamicFactor);

struct RampCable {
    std::string id;
    double diameterMm = 0.0;  // 0 = unknown (never passes silently)
    int count = 1;            // identical cables of this type
    int channel = -1;         // 0-based channel, -1 = unassigned
    bool fragile = false;     // fibre / signal: no vehicle crossing
};

struct RampSpec {
    std::string id;
    int channels = 0;               // 0 = unknown ramp
    double channelWidthMm = 0.0;    // 0 = unknown
    double channelHeightMm = 0.0;   // 0 = unknown
    double sectionLengthM = 0.0;    // length along the crossing, 0 = unknown
    double heightMm = 0.0;          // overall ramp height
    double runMm = 0.0;             // horizontal run of one sloped side
    double maxAxleKg = 0.0;         // 0 = unknown (never passes w/ vehicles)
    double maxWheelKg = 0.0;        // 0 = unknown
};

struct CrossingSpec {
    double widthM = 0.0;            // width to cover, 0 = unknown
    int sectionsAvailable = 0;
    double expectedAxleKg = 0.0;    // heaviest axle crossing, 0 = pedestrian only
    int wheelsPerAxle = 2;
    double dynamicFactor = 1.25;    // impact allowance heuristic
    bool pedestrianTraffic = true;
    bool wheelchairRoute = false;   // slope judged against 1:12 heuristic
};

enum class RampVerdict { Ready, Tight, Overloaded, Unsafe };
[[nodiscard]] const char* rampVerdictName(RampVerdict v);

struct RampEvaluation {
    double slopePercent = 0.0;
    double angleDeg = 0.0;
    double worstChannelFill = 0.0;  // fraction, may exceed 1
    int worstChannel = -1;
    int totalCables = 0;
    int requiredSections = 0;
    double coverageM = 0.0;         // sectionsAvailable * sectionLengthM
    double dynamicAxleKg = 0.0;
    double dynamicWheelKg = 0.0;
    std::string largestCableId;
    RampVerdict verdict = RampVerdict::Ready;
    std::vector<hal2::Issue> issues;
};

class RampPlan {
public:
    void setRamp(const RampSpec& ramp) { ramp_ = ramp; }
    [[nodiscard]] const RampSpec& ramp() const { return ramp_; }
    void setCrossing(const CrossingSpec& crossing) { crossing_ = crossing; }
    [[nodiscard]] const CrossingSpec& crossing() const { return crossing_; }

    bool addCable(const RampCable& cable, std::string* error = nullptr);
    bool removeCable(const std::string& id);
    [[nodiscard]] const std::vector<RampCable>& cables() const { return cables_; }
    [[nodiscard]] const RampCable* findCable(const std::string& id) const;

    [[nodiscard]] RampEvaluation evaluate() const;
    [[nodiscard]] int totalCables() const;

    // What-ifs (copies): bring enough sections, use a ramp with one
    // more channel (cables keep their assignment), drop a cable type.
    [[nodiscard]] RampPlan withFullSections() const;
    [[nodiscard]] RampPlan withExtraChannel() const;
    [[nodiscard]] RampPlan withoutCable(const std::string& id) const;

    [[nodiscard]] std::vector<hal2::Issue> validate() const;
    [[nodiscard]] std::string summary() const;
    [[nodiscard]] std::string toCsv() const;

private:
    RampSpec ramp_;
    CrossingSpec crossing_;
    std::vector<RampCable> cables_;
};

}  // namespace lumen::hal15

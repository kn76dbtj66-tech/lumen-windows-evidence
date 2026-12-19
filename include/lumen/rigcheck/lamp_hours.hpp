#pragma once
// LUMEN rig check: lamp / light-source life tracking.
// Pure C++20 data model, no I/O, no DMX/RDM transmission (demo mode,
// AGENTS.md). Time is always supplied by the caller (epoch seconds or
// elapsed seconds) so behaviour is deterministic and testable.
//
// Model: each fixture has one tracked source. Wear is tracked two ways:
//   * clock hours  - wall time the source was actually on;
//   * equivalent hours - clock time weighted by drive level, so a discharge
//     lamp run at half power or an LED dimmed to 20% ages slower. The
//     weighting curve is per source type (see wearWeight()).
// Strikes (ignitions) are counted separately: discharge lamps are often
// strike-limited before they are hour-limited. Replacement keeps a history
// entry so a rig's maintenance log survives lamp swaps.
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::rigcheck {

enum class SourceType { Discharge, Led, Tungsten, Laser, Unknown };
[[nodiscard]] const char* toString(SourceType t);
[[nodiscard]] std::optional<SourceType> sourceTypeFromString(const std::string& s);

// Typical rated life used only as a default when a profile gives none.
// These are planning defaults, not manufacturer claims.
[[nodiscard]] double defaultRatedHours(SourceType t);
[[nodiscard]] std::uint32_t defaultRatedStrikes(SourceType t);  // 0 = not strike-limited

enum class LampHealth { Ok, Watch, DueSoon, Overdue, Failed, Unknown };
[[nodiscard]] const char* toString(LampHealth h);

// Wear weight for one clock second at drive level 0..1 (0 = off / shuttered
// with lamp still struck is handled by the caller passing the lamp state).
// Discharge: struck lamp ages even shuttered -> floor of 0.55, rising to 1.
// LED: roughly quadratic in drive (junction temperature driven).
// Tungsten: strongly superlinear (evaporation), ~drive^3 with a small floor.
// Laser: near-linear with a standby floor.
[[nodiscard]] double wearWeight(SourceType t, double drive01);

struct LampConfig {
    SourceType type = SourceType::Unknown;
    double ratedHours = 0.0;          // <=0 -> defaultRatedHours(type)
    std::uint32_t ratedStrikes = 0;   // 0 -> defaultRatedStrikes(type)
    double watchFraction = 0.75;      // of rated life -> Watch
    double dueSoonFraction = 0.90;    // -> DueSoon; >=1.0 -> Overdue
    // A strike also costs equivalent life (ignition wear), in hours.
    double strikeCostHours = 0.0;     // 0 -> per-type default in tracker
    bool validate(std::string* error = nullptr) const;
};

struct LampHistoryEntry {
    std::int64_t installedAt = 0;   // epoch s, 0 = unknown
    std::int64_t removedAt = 0;
    double clockHours = 0.0;
    double equivalentHours = 0.0;
    std::uint32_t strikes = 0;
    std::string reason;             // "replaced", "failed", free text
};

class LampTracker {
public:
    LampTracker() = default;
    explicit LampTracker(LampConfig cfg) : cfg_(cfg) {}

    [[nodiscard]] const LampConfig& config() const { return cfg_; }
    void setConfig(LampConfig cfg) { cfg_ = cfg; }
    [[nodiscard]] double ratedHours() const;
    [[nodiscard]] std::uint32_t ratedStrikes() const;
    [[nodiscard]] double strikeCostHours() const;

    // --- state -------------------------------------------------------------
    [[nodiscard]] bool isOn() const { return on_; }
    [[nodiscard]] bool failed() const { return failed_; }
    [[nodiscard]] double clockHours() const { return clockSeconds_ / 3600.0; }
    [[nodiscard]] double equivalentHours() const { return equivSeconds_ / 3600.0; }
    [[nodiscard]] std::uint32_t strikes() const { return strikes_; }
    [[nodiscard]] std::uint32_t powerCycles() const { return powerCycles_; }
    [[nodiscard]] std::int64_t installedAt() const { return installedAt_; }
    [[nodiscard]] const std::vector<LampHistoryEntry>& history() const { return history_; }

    // Seed from a fixture's own counters (e.g. RDM LAMP_HOURS / LAMP_STRIKES
    // read by the HAL layer). Negative values are rejected.
    bool seedFromCounters(double clockHours, std::uint32_t strikes,
                          std::string* error = nullptr);
    void setInstalledAt(std::int64_t epoch) { installedAt_ = epoch; }

    // Strike / douse. strike() on an already-on lamp is a no-op (returns
    // false) so double commands do not inflate the strike count. A failed
    // lamp cannot strike until replaced/cleared.
    bool strike(std::int64_t nowEpoch = 0);
    bool douse(std::int64_t nowEpoch = 0);
    void markFailed(std::string reason = {});
    void clearFailure() { failed_ = false; }
    void notePowerCycle() { ++powerCycles_; }

    // Advance time. If the lamp is on, clock time accrues and equivalent
    // time accrues at wearWeight(type, drive01). drive01 is clamped 0..1.
    // Negative dt is ignored. Returns equivalent hours added.
    double tick(double dtSeconds, double drive01);
    // Convenience: integrate a sampled drive curve (uniform sample period).
    double tickSamples(const std::vector<double>& drive01, double samplePeriodSeconds);

    // Replace the source: archives the old one into history(), zeroes the
    // counters, clears failure, lamp ends off. Returns the archived entry.
    LampHistoryEntry replace(std::int64_t nowEpoch = 0, std::string reason = "replaced");

    // --- derived -----------------------------------------------------------
    // Fraction of rated life consumed: max(equivalent-hours fraction,
    // strikes fraction) so whichever limit bites first drives health.
    [[nodiscard]] double lifeFraction() const;
    [[nodiscard]] double remainingEquivalentHours() const;  // may go negative
    [[nodiscard]] std::uint32_t remainingStrikes() const;   // 0 if unlimited/used up
    [[nodiscard]] LampHealth health() const;
    [[nodiscard]] bool maintenanceDue() const {
        auto h = health();
        return h == LampHealth::DueSoon || h == LampHealth::Overdue || h == LampHealth::Failed;
    }
    // Days until rated life at an assumed usage rate; nullopt if rate <= 0.
    // Already-overdue returns 0.
    [[nodiscard]] std::optional<double> forecastDaysToReplacement(double equivHoursPerDay) const;
    // Average equivalent hours/day since install; nullopt if unknown span.
    [[nodiscard]] std::optional<double> averageHoursPerDay(std::int64_t nowEpoch) const;

    // --- persistence (line-based key=value, stable, diff-friendly) ---------
    [[nodiscard]] std::string serialize() const;
    bool deserialize(const std::string& text, std::string* error = nullptr);

private:
    LampConfig cfg_{};
    bool on_ = false;
    bool failed_ = false;
    double clockSeconds_ = 0.0;
    double equivSeconds_ = 0.0;
    std::uint32_t strikes_ = 0;
    std::uint32_t powerCycles_ = 0;
    std::int64_t installedAt_ = 0;
    std::int64_t lastStrikeAt_ = 0;
    std::vector<LampHistoryEntry> history_;
};

}  // namespace lumen::rigcheck

#pragma once
// LUMEN stage18 — show comms planning (depth 18).
// Radio repeaters/bases, partyline intercom, talkback, comms racks,
// antenna masts and cue-light controllers: entered coverage, channel
// loading, battery runtime and a free-space path-loss planning figure.
// *** PLANNING MODEL ONLY: nothing is transmitted; no spectrum, RF-safety
// or licensing standard is embedded and free-space loss is an idealised
// figure, not a coverage prediction. Every limit is entered; an
// unentered figure is Unknown. ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage18 {
using modules::Vec3;

inline constexpr const char* kCommsDisclaimer =
    "PLANNING ONLY - comms figures use entered coverage/channels/limits "
    "and idealised free-space loss, not an RF, spectrum or licensing "
    "assessment; nothing is transmitted";

enum class CommsKind { RadioRepeater, RadioBase, PartylineIntercom,
                       Talkback, CommsRack, AntennaMast, CueLightController };
const char* toString(CommsKind k);
const char* commsKindNameIt(CommsKind k);
std::optional<CommsKind> commsKindFromString(const std::string& s);
std::optional<CommsKind> suggestCommsKind(const std::string& label);

struct CommsUnit {
  std::uint64_t id = 0;
  std::string name;
  CommsKind kind = CommsKind::RadioRepeater;
  Vec3 base{12, 0, -6};             // plan centre (mast/rack position)
  double widthM = 1.2;
  double depthM = 0.8;
  double mastHeightM = 9;           // entered antenna height (0 = none)
  int channelCount = 8;
  int userCount = 40;               // entered handsets/beltpacks
  double coverageRadiusM = 350;     // entered planning radius
  int quantity = 1;                 // identical units
  // Entered figures (0 = unset -> dependent result nullopt/Unknown).
  double frequencyMHz = 0;          // entered carrier for FSPL/wavelength
  double linkDistanceM = 0;         // entered farthest link to check
  int simultaneousTalkers = 0;      // entered peak concurrent talkers
  double batteryWh = 0;             // entered usable battery energy
  double drawW = 0;                 // entered mean draw
  double shiftHours = 0;            // entered operating shift
  double maxUsersPerChannel = 0;
  double minRuntimeHours = 0;
  double maxPathLossDb = 0;
  double minCoverageRadiusM = 0;
  double unitMassKg = 0;            // both masses or unknown
  double mastMassKg = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

double commsFootprintM2(const CommsUnit& c);
double commsCoverageAreaM2(const CommsUnit& c);       // pi r^2 planning disc
std::optional<double> commsUsersPerChannel(const CommsUnit& c);
std::optional<double> commsChannelUtilisation(const CommsUnit& c);  // talkers/ch
std::optional<double> commsRuntimeHours(const CommsUnit& c);        // Wh / W
// Battery swaps beyond the fitted pack for the entered shift (ceil packs-1;
// a shift exactly one runtime long needs 0 swaps).
std::optional<int> commsBatterySwaps(const CommsUnit& c);
std::optional<double> commsWavelengthM(const CommsUnit& c);         // c / f
// Idealised free-space path loss at the entered link distance/frequency:
// 20log10(d_km) + 20log10(f_MHz) + 32.44 dB.
std::optional<double> commsFreeSpacePathLossDb(const CommsUnit& c);
// Entered coverage radius minus entered link distance (>=0 = inside disc).
std::optional<double> commsCoverageMarginM(const CommsUnit& c);
std::optional<double> commsTotalMassKg(const CommsUnit& c);  // per unit

enum class CommsLoadingStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(CommsLoadingStatus s);
CommsLoadingStatus commsLoadingStatus(const CommsUnit& c);
enum class CommsRuntimeStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(CommsRuntimeStatus s);
CommsRuntimeStatus commsRuntimeStatus(const CommsUnit& c);
enum class CommsPathLossStatus { Unknown, WithinEnteredMax, OverEnteredMax };
const char* toString(CommsPathLossStatus s);
CommsPathLossStatus commsPathLossStatus(const CommsUnit& c);
enum class CommsCoverageStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(CommsCoverageStatus s);
CommsCoverageStatus commsCoverageStatus(const CommsUnit& c);
std::string explainComms(const CommsUnit& c);

struct CommsDiagnostic { std::string code, level, unit, message; };
std::vector<CommsDiagnostic> validateComms(const std::vector<CommsUnit>& items);

class CommsBook {
 public:
  bool add(CommsUnit c);
  bool remove(const std::string& name);
  const CommsUnit* find(const std::string& name) const;
  std::vector<const CommsUnit*> search(const std::string& text) const;
  std::vector<const CommsUnit*> byKind(CommsKind k) const;
  int totalQuantity() const;
  int totalChannels() const;
  int totalUsers() const;
  double totalFootprintM2() const;
  std::optional<double> totalMassKg() const;  // all-or-nothing
  int unknownMassCount() const;
  int overLoadedCount() const;                // over entered users/channel
  std::optional<std::string> widestCoverageName() const;
  const std::vector<CommsUnit>& units() const { return items_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<CommsUnit> items_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage18

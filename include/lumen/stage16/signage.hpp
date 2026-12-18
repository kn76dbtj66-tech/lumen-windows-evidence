#pragma once
// LUMEN stage16 — site signage / wayfinding planning (depth 16).
// Wayfinding, identification, information, schedule, sponsor and
// accessible-information signs: panel area, entered letter-height /
// viewing-ratio readability model, text capacity from an entered
// character-width factor, mount height and entered illumination.
// *** PLANNING MODEL ONLY: no legibility, accessibility, safety-signage
// or licensing standard is embedded; every ratio/limit is entered and
// an unentered figure is Unknown, never "readable" or "compliant". ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage16 {
using modules::Vec3;

inline constexpr const char* kSignageDisclaimer =
    "PLANNING ONLY - signage figures use entered ratios/limits, not a "
    "legibility, accessibility or safety-signage assessment";

enum class SignKind { Wayfinding, Identification, Information, Schedule, Sponsor, AccessibleInfo };
const char* toString(SignKind k);
const char* signKindNameIt(SignKind k);
std::optional<SignKind> signKindFromString(const std::string& s);
std::optional<SignKind> suggestSignKind(const std::string& label);

struct Sign {
  std::uint64_t id = 0;
  std::string name;
  SignKind kind = SignKind::Wayfinding;
  Vec3 base{6, 0, 16};             // plan centre; mount height is separate
  double widthM = 1.2;
  double heightM = 0.4;
  double depthM = 0.05;
  double mountHeightM = 2.2;       // centre height above ground
  double letterHeightM = 0.1;
  int lines = 2;
  bool doubleSided = false;
  int quantity = 1;                // identical signs
  double charWidthFactor = 0.6;    // entered model: char width / letter height
  // Entered figures (0 = unset -> dependent result nullopt/Unknown).
  double panelMassKgPerM2 = 0;
  double frameMassKg = 0;          // both masses or unknown
  double viewingRatio = 0;         // entered readable distance / letter height
  double viewingDistanceM = 0;     // entered intended viewing distance
  double minLetterHeightM = 0;
  double minMountHeightM = 0;
  double maxMountHeightM = 0;
  double illuminationLux = 0;
  double minIlluminationLux = 0;
  int textChars = 0;               // entered characters to fit (0 = unset)
  std::string notes;
  [[nodiscard]] bool finite() const;
};

double signAreaM2(const Sign& s);            // one face
double signTotalFaceAreaM2(const Sign& s);   // both faces if double-sided
double signPerimeterM(const Sign& s);
double signAspectRatio(const Sign& s);       // width / height
double signFrameLengthM(const Sign& s);      // perimeter x faces
double signBottomHeightM(const Sign& s);     // mount centre - height/2
double signTopHeightM(const Sign& s);
std::optional<double> signReadableDistanceM(const Sign& s);
std::optional<double> signRequiredLetterHeightM(const Sign& s);
int signCharsPerLine(const Sign& s);         // entered char-width model
int signCharCapacity(const Sign& s);         // per face
std::optional<double> signTextUtilisation(const Sign& s);  // chars/capacity
std::optional<double> signTotalMassKg(const Sign& s);      // per sign

enum class SignReadabilityStatus { Unknown, MeetsEnteredDistance, BelowEnteredDistance };
const char* toString(SignReadabilityStatus s);
SignReadabilityStatus signReadabilityStatus(const Sign& s);
enum class SignLetterStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(SignLetterStatus s);
SignLetterStatus signLetterStatus(const Sign& s);
enum class SignMountStatus { Unknown, WithinEnteredRange, BelowEnteredMinimum, AboveEnteredMaximum };
const char* toString(SignMountStatus s);
SignMountStatus signMountStatus(const Sign& s);
enum class SignLuxStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum, NotApplicable };
const char* toString(SignLuxStatus s);
SignLuxStatus signLuxStatus(const Sign& s);
enum class SignTextStatus { Unknown, FitsEnteredText, OverEnteredText };
const char* toString(SignTextStatus s);
SignTextStatus signTextStatus(const Sign& s);
std::string explainSign(const Sign& s);

struct SignDiagnostic { std::string code, level, sign, message; };
std::vector<SignDiagnostic> validateSignage(const std::vector<Sign>& items);

class SignBook {
 public:
  bool add(Sign s);
  bool remove(const std::string& name);
  const Sign* find(const std::string& name) const;
  std::vector<const Sign*> search(const std::string& text) const;
  std::vector<const Sign*> byKind(SignKind k) const;
  int totalQuantity() const;
  double totalFaceAreaM2() const;
  std::optional<double> totalMassKg() const;  // all-or-nothing
  int unknownMassCount() const;
  int unreadableCount() const;                // below entered distance
  std::optional<std::string> largestSignName() const;  // face area
  const std::vector<Sign>& signs() const { return items_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<Sign> items_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage16

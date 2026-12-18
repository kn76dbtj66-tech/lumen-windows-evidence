#pragma once
// LUMEN stage17 — vendor / concession stalls planning (depth 17).
// Food, beverage, merchandise, information, sponsor and service stalls:
// frontage, entered service-time throughput, queue area, entered power /
// water demand. *** PLANNING MODEL ONLY: no food-safety, licensing,
// electrical or crowd standard is embedded; every figure is entered and an
// unentered figure is Unknown, never "sufficient" or "compliant". ***
// Demo/visualization only; no physical output of any kind.
#include "lumen/modules/common.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::stage17 {
using modules::Vec3;

inline constexpr const char* kVendorsDisclaimer =
    "PLANNING ONLY - vendor figures use entered service/demand figures, "
    "not a food-safety, licensing or crowd assessment";

enum class VendorKind { Food, Beverage, Merchandise, Information, Sponsor, Service };
const char* toString(VendorKind k);
const char* vendorKindNameIt(VendorKind k);
std::optional<VendorKind> vendorKindFromString(const std::string& s);
std::optional<VendorKind> suggestVendorKind(const std::string& label);

struct Vendor {
  std::uint64_t id = 0;
  std::string name;
  VendorKind kind = VendorKind::Food;
  Vec3 base{-14, 0, 20};           // plan centre
  double widthM = 6;               // frontage side
  double depthM = 3;
  int servicePoints = 4;
  double secondsPerCustomer = 60;  // entered service model
  double queueDepthM = 4;          // queue apron in front of the stall
  int quantity = 1;                // identical stalls
  // Entered figures (0 = unset -> dependent result nullopt/Unknown).
  int expectedCustomers = 0;       // entered demand over the open period
  double openHours = 0;
  double powerKw = 0;              // entered demand per stall
  double maxPowerKw = 0;           // entered supply limit per stall
  double waterLitresPerHour = 0;
  double minFrontagePerPointM = 0;
  double queueAreaPerPersonM2 = 0; // entered queue density model
  int maxQueuePersons = 0;
  double unitMassKg = 0;           // both masses or unknown
  double fitoutMassKgPerM2 = 0;
  std::string notes;
  [[nodiscard]] bool finite() const;
};

double vendorFootprintM2(const Vendor& v);
double vendorPerimeterM(const Vendor& v);
double vendorFrontagePerPointM(const Vendor& v);   // width / service points
double vendorThroughputPerHour(const Vendor& v);   // points x 3600 / seconds
std::optional<double> vendorThroughputTotal(const Vendor& v);  // x open hours
std::optional<double> vendorDemandUtilisation(const Vendor& v);  // demand/capacity
double vendorQueueAreaM2(const Vendor& v);         // width x queue depth
std::optional<int> vendorQueueCapacityPersons(const Vendor& v);
std::optional<double> vendorTotalPowerKw(const Vendor& v);   // entered kW, per stall
std::optional<double> vendorTotalWaterLitres(const Vendor& v);  // per stall, open period
std::optional<double> vendorTotalMassKg(const Vendor& v);       // per stall

enum class VendorThroughputStatus { Unknown, MeetsEnteredDemand, BelowEnteredDemand };
const char* toString(VendorThroughputStatus s);
VendorThroughputStatus vendorThroughputStatus(const Vendor& v);
enum class VendorPowerStatus { Unknown, WithinEnteredSupply, OverEnteredSupply };
const char* toString(VendorPowerStatus s);
VendorPowerStatus vendorPowerStatus(const Vendor& v);
enum class VendorFrontageStatus { Unknown, MeetsEnteredMinimum, BelowEnteredMinimum };
const char* toString(VendorFrontageStatus s);
VendorFrontageStatus vendorFrontageStatus(const Vendor& v);
enum class VendorQueueStatus { Unknown, WithinEnteredMax, OverEnteredMax, NotApplicable };
const char* toString(VendorQueueStatus s);
VendorQueueStatus vendorQueueStatus(const Vendor& v);
std::string explainVendor(const Vendor& v);

struct VendorDiagnostic { std::string code, level, vendor, message; };
std::vector<VendorDiagnostic> validateVendors(const std::vector<Vendor>& items);

class VendorBook {
 public:
  bool add(Vendor v);
  bool remove(const std::string& name);
  const Vendor* find(const std::string& name) const;
  std::vector<const Vendor*> search(const std::string& text) const;
  std::vector<const Vendor*> byKind(VendorKind k) const;
  int totalQuantity() const;
  int totalServicePoints() const;
  double totalFootprintM2() const;
  double totalThroughputPerHour() const;
  std::optional<double> totalPowerKw() const;  // all-or-nothing, incl. qty
  std::optional<double> totalMassKg() const;   // all-or-nothing, incl. qty
  int unknownPowerCount() const;
  int unknownMassCount() const;
  int belowDemandCount() const;                // below entered demand
  std::optional<std::string> busiestVendorName() const;  // throughput/hour
  const std::vector<Vendor>& vendors() const { return items_; }
  std::string toJson() const;
  bool fromJson(const std::string& text, std::string* error = nullptr);
  std::string scheduleCsv() const;
 private:
  std::vector<Vendor> items_;
  std::uint64_t nextId_ = 1;
};
}  // namespace lumen::stage17

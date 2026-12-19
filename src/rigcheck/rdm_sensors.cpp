// LUMEN rig check: RDM sensor model implementation.
#include "lumen/rigcheck/rdm_sensors.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace lumen::rigcheck {

const char* toString(LampState s) {
    switch (s) {
        case LampState::Off: return "off";
        case LampState::On: return "on";
        case LampState::Strike: return "strike";
        case LampState::Standby: return "standby";
        case LampState::NotPresent: return "not-present";
    }
    return "unknown";
}
const char* toString(SensorType t) {
    switch (t) {
        case SensorType::Temperature: return "temperature";
        case SensorType::Voltage: return "voltage";
        case SensorType::Power: return "power";
        case SensorType::Current: return "current";
        case SensorType::Resistance: return "resistance";
        case SensorType::Frequency: return "frequency";
        case SensorType::Mass: return "mass";
        case SensorType::Length: return "length";
        case SensorType::Area: return "area";
        case SensorType::Volume: return "volume";
        case SensorType::Density: return "density";
        case SensorType::Velocity: return "velocity";
        case SensorType::Acceleration: return "acceleration";
        case SensorType::Force: return "force";
        case SensorType::Energy: return "energy";
        case SensorType::Pressure: return "pressure";
        case SensorType::Time: return "time";
        case SensorType::Angle: return "angle";
        case SensorType::PositionX: return "position-x";
        case SensorType::PositionY: return "position-y";
        case SensorType::PositionZ: return "position-z";
        case SensorType::AngularVelocity: return "angular-velocity";
        case SensorType::LuminousIntensity: return "luminous-intensity";
        case SensorType::LuminousFlux: return "luminous-flux";
        case SensorType::Illuminance: return "illuminance";
        case SensorType::Other: return "other";
    }
    return "other";
}
const char* toString(SensorUnit u) {
    switch (u) {
        case SensorUnit::None: return "none";
        case SensorUnit::Centigrade: return "centigrade";
        case SensorUnit::VoltsDc: return "volts DC";
        case SensorUnit::VoltsAcPeak: return "volts AC peak";
        case SensorUnit::VoltsAcRms: return "volts AC RMS";
        case SensorUnit::AmpsDc: return "amps DC";
        case SensorUnit::AmpsAcPeak: return "amps AC peak";
        case SensorUnit::AmpsAcRms: return "amps AC RMS";
        case SensorUnit::Watts: return "watts";
        case SensorUnit::Kilograms: return "kilograms";
        case SensorUnit::Meters: return "meters";
        case SensorUnit::SquareMeters: return "square meters";
        case SensorUnit::CubicMeters: return "cubic meters";
        case SensorUnit::KgPerCubicMeter: return "kg/m3";
        case SensorUnit::MetersPerSecond: return "m/s";
        case SensorUnit::MetersPerSecondSq: return "m/s2";
        case SensorUnit::Newtons: return "newtons";
        case SensorUnit::Joules: return "joules";
        case SensorUnit::Pascals: return "pascals";
        case SensorUnit::Seconds: return "seconds";
        case SensorUnit::Degrees: return "degrees";
        case SensorUnit::Steradians: return "steradians";
        case SensorUnit::Candelas: return "candelas";
        case SensorUnit::Lumens: return "lumens";
        case SensorUnit::Lux: return "lux";
        case SensorUnit::Ire: return "IRE";
        case SensorUnit::Bytes: return "bytes";
    }
    return "none";
}
const char* unitSymbol(SensorUnit u) {
    switch (u) {
        case SensorUnit::Centigrade: return "C";
        case SensorUnit::VoltsDc: case SensorUnit::VoltsAcPeak:
        case SensorUnit::VoltsAcRms: return "V";
        case SensorUnit::AmpsDc: case SensorUnit::AmpsAcPeak:
        case SensorUnit::AmpsAcRms: return "A";
        case SensorUnit::Watts: return "W";
        case SensorUnit::Kilograms: return "kg";
        case SensorUnit::Meters: return "m";
        case SensorUnit::SquareMeters: return "m2";
        case SensorUnit::CubicMeters: return "m3";
        case SensorUnit::KgPerCubicMeter: return "kg/m3";
        case SensorUnit::MetersPerSecond: return "m/s";
        case SensorUnit::MetersPerSecondSq: return "m/s2";
        case SensorUnit::Newtons: return "N";
        case SensorUnit::Joules: return "J";
        case SensorUnit::Pascals: return "Pa";
        case SensorUnit::Seconds: return "s";
        case SensorUnit::Degrees: return "deg";
        case SensorUnit::Steradians: return "sr";
        case SensorUnit::Candelas: return "cd";
        case SensorUnit::Lumens: return "lm";
        case SensorUnit::Lux: return "lx";
        case SensorUnit::Ire: return "IRE";
        case SensorUnit::Bytes: return "B";
        case SensorUnit::None: return "";
    }
    return "";
}

std::optional<int> prefixExponent(std::uint8_t prefix) {
    if (prefix == 0x00) return 0;
    if (prefix >= 0x01 && prefix <= 0x0A) return -static_cast<int>(prefix);       // deci..yocto
    if (prefix >= 0x11 && prefix <= 0x1A) return static_cast<int>(prefix) - 0x10; // deca..yotta
    return std::nullopt;
}
std::optional<std::uint8_t> prefixForExponent(int e) {
    if (e == 0) return std::uint8_t{0x00};
    if (e >= -10 && e <= -1) return static_cast<std::uint8_t>(-e);
    if (e >= 1 && e <= 10) return static_cast<std::uint8_t>(0x10 + e);
    return std::nullopt;
}
double scaleRaw(std::int16_t raw, std::uint8_t prefix) {
    const auto e = prefixExponent(prefix);
    if (!e) return std::numeric_limits<double>::quiet_NaN();
    return raw * std::pow(10.0, *e);
}
std::optional<std::int16_t> unscaleRaw(double physical, std::uint8_t prefix) {
    const auto e = prefixExponent(prefix);
    if (!e || !std::isfinite(physical)) return std::nullopt;
    const double raw = std::round(physical / std::pow(10.0, *e));
    return static_cast<std::int16_t>(std::clamp(raw, -32768.0, 32767.0));
}

// --- PD codec ----------------------------------------------------------------
namespace {
void putI16(std::vector<std::uint8_t>& out, std::int16_t v) {
    const auto u = static_cast<std::uint16_t>(v);
    out.push_back(static_cast<std::uint8_t>(u >> 8));
    out.push_back(static_cast<std::uint8_t>(u & 0xFF));
}
std::int16_t getI16(std::span<const std::uint8_t> pd, std::size_t off) {
    return static_cast<std::int16_t>(
        (static_cast<std::uint16_t>(pd[off]) << 8) | pd[off + 1]);
}
}  // namespace

bool SensorDefinition::validate(std::string* error) const {
    auto fail = [&](const char* m) { if (error) *error = m; return false; };
    if (number == 0xFF) return fail("sensor number 0xFF means 'all sensors', not a definition");
    if (!prefixExponent(prefix)) return fail("invalid sensor prefix byte");
    if (rangeMin > rangeMax) return fail("sensor range min > max");
    if (normalMin > normalMax) return fail("sensor normal min > max");
    if (normalMin < rangeMin || normalMax > rangeMax)
        return fail("sensor normal range outside measurement range");
    return true;
}

std::optional<std::vector<std::uint8_t>> encodeSensorDefinition(
    const SensorDefinition& def, std::string* error) {
    if (!def.validate(error)) return std::nullopt;
    std::vector<std::uint8_t> out;
    out.reserve(kSensorDefinitionPdSize);
    out.push_back(def.number);
    out.push_back(static_cast<std::uint8_t>(def.type));
    out.push_back(static_cast<std::uint8_t>(def.unit));
    out.push_back(def.prefix);
    putI16(out, def.rangeMin);
    putI16(out, def.rangeMax);
    putI16(out, def.normalMin);
    putI16(out, def.normalMax);
    out.push_back(def.recordedSupported ? 1 : 0);
    for (std::size_t i = 0; i < 32; ++i)
        out.push_back(i < def.description.size()
                          ? static_cast<std::uint8_t>(def.description[i]) : 0);
    return out;
}

std::optional<SensorDefinition> decodeSensorDefinition(
    std::span<const std::uint8_t> pd, std::string* error) {
    if (pd.size() < 13) {
        if (error) *error = "SENSOR_DEFINITION PD too short";
        return std::nullopt;
    }
    SensorDefinition d;
    d.number = pd[0];
    d.type = static_cast<SensorType>(pd[1]);
    d.unit = static_cast<SensorUnit>(pd[2]);
    d.prefix = pd[3];
    d.rangeMin = getI16(pd, 4);
    d.rangeMax = getI16(pd, 6);
    d.normalMin = getI16(pd, 8);
    d.normalMax = getI16(pd, 10);
    d.recordedSupported = pd[12] != 0;
    for (std::size_t i = 13; i < pd.size() && i < kSensorDefinitionPdSize; ++i) {
        if (pd[i] == 0) break;
        d.description.push_back(static_cast<char>(pd[i]));
    }
    if (!d.validate(error)) return std::nullopt;
    return d;
}

std::vector<std::uint8_t> encodeSensorValue(const SensorValue& v) {
    std::vector<std::uint8_t> out;
    out.push_back(v.number);
    putI16(out, v.present);
    putI16(out, v.lowest);
    putI16(out, v.highest);
    putI16(out, v.recorded);
    return out;
}
std::optional<SensorValue> decodeSensorValue(std::span<const std::uint8_t> pd,
                                             std::string* error) {
    if (pd.size() < kSensorValuePdSize) {
        if (error) *error = "SENSOR_VALUE PD too short";
        return std::nullopt;
    }
    return SensorValue{pd[0], getI16(pd, 1), getI16(pd, 3), getI16(pd, 5), getI16(pd, 7)};
}
std::optional<std::uint32_t> decodeUint32Pd(std::span<const std::uint8_t> pd) {
    if (pd.size() < 4) return std::nullopt;
    return (std::uint32_t{pd[0]} << 24) | (std::uint32_t{pd[1]} << 16) |
           (std::uint32_t{pd[2]} << 8) | std::uint32_t{pd[3]};
}
std::vector<std::uint8_t> encodeUint32Pd(std::uint32_t v) {
    return {static_cast<std::uint8_t>(v >> 24), static_cast<std::uint8_t>(v >> 16),
            static_cast<std::uint8_t>(v >> 8), static_cast<std::uint8_t>(v)};
}

// --- channel -----------------------------------------------------------------
const char* toString(SensorStatus s) {
    switch (s) {
        case SensorStatus::Ok: return "ok";
        case SensorStatus::BelowNormal: return "below-normal";
        case SensorStatus::AboveNormal: return "above-normal";
        case SensorStatus::OutOfRange: return "out-of-range";
        case SensorStatus::Stale: return "stale";
        case SensorStatus::NoData: return "no-data";
    }
    return "no-data";
}

SensorChannel::SensorChannel(SensorDefinition def, std::size_t historyCapacity)
    : def_(std::move(def)), capacity_(historyCapacity == 0 ? 1 : historyCapacity) {}

SensorStatus SensorChannel::classify(double physical) const {
    if (!std::isfinite(physical)) return SensorStatus::OutOfRange;
    if (physical < def_.rangeMinPhysical() || physical > def_.rangeMaxPhysical())
        return SensorStatus::OutOfRange;
    if (physical < def_.normalMinPhysical()) return SensorStatus::BelowNormal;
    if (physical > def_.normalMaxPhysical()) return SensorStatus::AboveNormal;
    return SensorStatus::Ok;
}

SensorStatus SensorChannel::ingest(const SensorValue& v, std::int64_t nowEpoch) {
    last_ = v;
    hasData_ = true;
    if (nowEpoch > lastSeen_) lastSeen_ = nowEpoch;
    const double physical = def_.physical(v.present);
    history_.push_back(physical);
    while (history_.size() > capacity_) history_.pop_front();

    const SensorStatus st = classify(physical);
    const bool bad = st == SensorStatus::AboveNormal || st == SensorStatus::BelowNormal ||
                     st == SensorStatus::OutOfRange;
    if (bad && !alert_) { alert_ = true; ++alertCount_; }
    if (!bad && alert_) {
        // Clear only once back inside the normal band by the hysteresis
        // margin, so borderline values do not flap.
        const double span = def_.normalMaxPhysical() - def_.normalMinPhysical();
        const double margin = span * hysteresis_;
        if (physical >= def_.normalMinPhysical() + margin &&
            physical <= def_.normalMaxPhysical() - margin)
            alert_ = false;
    }
    return st;
}
SensorStatus SensorChannel::ingestPhysical(double physical, std::int64_t nowEpoch) {
    SensorValue v;
    v.number = def_.number;
    v.present = unscaleRaw(physical, def_.prefix).value_or(0);
    v.lowest = v.highest = v.recorded = v.present;
    return ingest(v, nowEpoch);
}
double SensorChannel::presentPhysical() const {
    return hasData_ ? def_.physical(last_.present)
                    : std::numeric_limits<double>::quiet_NaN();
}
SensorStatus SensorChannel::statusAt(std::int64_t nowEpoch, std::int64_t maxAgeSeconds) const {
    if (!hasData_) return SensorStatus::NoData;
    if (maxAgeSeconds > 0 && nowEpoch - lastSeen_ > maxAgeSeconds)
        return SensorStatus::Stale;
    return classify(presentPhysical());
}
SensorChannel::Stats SensorChannel::stats() const {
    Stats s;
    s.samples = history_.size();
    if (history_.empty()) return s;
    s.min = s.max = history_.front();
    double sum = 0;
    for (double v : history_) { s.min = std::min(s.min, v); s.max = std::max(s.max, v); sum += v; }
    s.mean = sum / static_cast<double>(history_.size());
    return s;
}

// --- bank --------------------------------------------------------------------
bool SensorBank::addDefinition(SensorDefinition def, std::string* error) {
    if (!def.validate(error)) return false;
    if (channel(def.number)) {
        if (error) *error = "duplicate sensor number";
        return false;
    }
    channels_.emplace_back(std::move(def));
    std::sort(channels_.begin(), channels_.end(),
              [](const SensorChannel& a, const SensorChannel& b) {
                  return a.definition().number < b.definition().number;
              });
    return true;
}
SensorChannel* SensorBank::channel(std::uint8_t number) {
    for (auto& c : channels_) if (c.definition().number == number) return &c;
    return nullptr;
}
const SensorChannel* SensorBank::channel(std::uint8_t number) const {
    for (const auto& c : channels_) if (c.definition().number == number) return &c;
    return nullptr;
}
std::optional<SensorStatus> SensorBank::ingest(const SensorValue& v, std::int64_t nowEpoch) {
    auto* c = channel(v.number);
    if (!c) return std::nullopt;
    return c->ingest(v, nowEpoch);
}
std::vector<std::uint8_t> SensorBank::numbers() const {
    std::vector<std::uint8_t> out;
    for (const auto& c : channels_) out.push_back(c.definition().number);
    return out;
}
namespace {
int rank(SensorStatus s) {
    switch (s) {
        case SensorStatus::OutOfRange: return 5;
        case SensorStatus::AboveNormal: case SensorStatus::BelowNormal: return 4;
        case SensorStatus::Stale: return 3;
        case SensorStatus::NoData: return 2;
        case SensorStatus::Ok: return 1;
    }
    return 0;
}
std::string fmt(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.1f", v);
    return buf;
}
}  // namespace
SensorStatus SensorBank::worstStatus(std::int64_t nowEpoch, std::int64_t maxAgeSeconds) const {
    SensorStatus worst = channels_.empty() ? SensorStatus::NoData : SensorStatus::Ok;
    for (const auto& c : channels_) {
        const auto st = c.statusAt(nowEpoch, maxAgeSeconds);
        if (rank(st) > rank(worst)) worst = st;
    }
    return worst;
}
std::size_t SensorBank::alertingCount() const {
    std::size_t n = 0;
    for (const auto& c : channels_) if (c.alertActive()) ++n;
    return n;
}
std::vector<std::string> SensorBank::problems(std::int64_t nowEpoch,
                                              std::int64_t maxAgeSeconds) const {
    std::vector<std::string> out;
    for (const auto& c : channels_) {
        const auto st = c.statusAt(nowEpoch, maxAgeSeconds);
        if (st == SensorStatus::Ok) continue;
        const auto& d = c.definition();
        std::string label = "sensor " + std::to_string(d.number);
        if (!d.description.empty()) label += " '" + d.description + "'";
        const std::string sym = unitSymbol(d.unit);
        switch (st) {
            case SensorStatus::AboveNormal:
                out.push_back(label + ": " + fmt(c.presentPhysical()) + " " + sym +
                              " above normal max " + fmt(d.normalMaxPhysical()) + " " + sym);
                break;
            case SensorStatus::BelowNormal:
                out.push_back(label + ": " + fmt(c.presentPhysical()) + " " + sym +
                              " below normal min " + fmt(d.normalMinPhysical()) + " " + sym);
                break;
            case SensorStatus::OutOfRange:
                out.push_back(label + ": " + fmt(c.presentPhysical()) + " " + sym +
                              " outside measurement range " + fmt(d.rangeMinPhysical()) +
                              ".." + fmt(d.rangeMaxPhysical()) + " " + sym);
                break;
            case SensorStatus::Stale:
                out.push_back(label + ": stale (last seen " +
                              std::to_string(nowEpoch - c.lastSeenEpoch()) + " s ago)");
                break;
            case SensorStatus::NoData:
                out.push_back(label + ": no data");
                break;
            case SensorStatus::Ok: break;
        }
    }
    return out;
}

}  // namespace lumen::rigcheck

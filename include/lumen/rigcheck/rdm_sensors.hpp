#pragma once
// LUMEN rig check: RDM (ANSI E1.20) sensor model.
// Pure data model + parameter-data (PD) encode/decode for SENSOR_DEFINITION
// (PID 0x0200), SENSOR_VALUE (0x0201), RECORD_SENSORS (0x0202) and the lamp
// PIDs. Nothing here transmits: the HAL layer (lumen/hal/protocols.hpp) owns
// packets and the demo-mode guard; this module only interprets payloads a
// caller already obtained (or synthesises for the virtual rig).
//
// E1.20 sensor values are signed 16-bit integers scaled by a decimal prefix:
// physical = raw * 10^(prefix exponent). E.g. 85 with prefix deci (10^-1)
// centigrade = 8.5 C; 2300 with prefix deci volts = 230.0 V.
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lumen::rigcheck {

// --- PIDs (E1.20 Table A-3 subset relevant to diagnostics) -----------------
inline constexpr std::uint16_t kPidStatusMessages = 0x0030;
inline constexpr std::uint16_t kPidSensorDefinition = 0x0200;
inline constexpr std::uint16_t kPidSensorValue = 0x0201;
inline constexpr std::uint16_t kPidRecordSensors = 0x0202;
inline constexpr std::uint16_t kPidLampHours = 0x0401;
inline constexpr std::uint16_t kPidLampStrikes = 0x0402;
inline constexpr std::uint16_t kPidLampState = 0x0403;
inline constexpr std::uint16_t kPidLampOnMode = 0x0404;
inline constexpr std::uint16_t kPidDevicePowerCycles = 0x0405;

// LAMP_STATE values (E1.20): 0 off, 1 on, 2 strike, 3 standby, 0x7F not present.
enum class LampState : std::uint8_t { Off = 0, On = 1, Strike = 2, Standby = 3, NotPresent = 0x7F };
[[nodiscard]] const char* toString(LampState s);

// --- Sensor type / unit / prefix tables (E1.20 Tables A-12..A-14) ----------
enum class SensorType : std::uint8_t {
    Temperature = 0x00, Voltage = 0x01, Power = 0x02, Current = 0x03,
    Resistance = 0x04, Frequency = 0x05, Mass = 0x06, Length = 0x07,
    Area = 0x08, Volume = 0x09, Density = 0x0A, Velocity = 0x0B,
    Acceleration = 0x0C, Force = 0x0D, Energy = 0x0E, Pressure = 0x0F,
    Time = 0x10, Angle = 0x11, PositionX = 0x12, PositionY = 0x13,
    PositionZ = 0x14, AngularVelocity = 0x15, LuminousIntensity = 0x16,
    LuminousFlux = 0x17, Illuminance = 0x18, Other = 0x7F,
};
[[nodiscard]] const char* toString(SensorType t);

enum class SensorUnit : std::uint8_t {
    None = 0, Centigrade = 1, VoltsDc = 2, VoltsAcPeak = 3, VoltsAcRms = 4,
    AmpsDc = 5, AmpsAcPeak = 6, AmpsAcRms = 7, Watts = 8, Kilograms = 9,
    Meters = 10, SquareMeters = 11, CubicMeters = 12, KgPerCubicMeter = 13,
    MetersPerSecond = 14, MetersPerSecondSq = 15, Newtons = 16, Joules = 17,
    Pascals = 18, Seconds = 19, Degrees = 20, Steradians = 21, Candelas = 22,
    Lumens = 23, Lux = 24, Ire = 25, Bytes = 26,
};
[[nodiscard]] const char* toString(SensorUnit u);       // e.g. "degC", "V AC RMS"
[[nodiscard]] const char* unitSymbol(SensorUnit u);     // e.g. "°C" avoided: "C", "V", "W"

// Decimal prefix byte -> power-of-ten exponent. 0x00 none, 0x01 deci ...
// 0x0A yocto (negative side), 0x11 deca ... 0x1A yotta (positive side).
// Unknown bytes return nullopt.
[[nodiscard]] std::optional<int> prefixExponent(std::uint8_t prefix);
[[nodiscard]] std::optional<std::uint8_t> prefixForExponent(int exponent);
[[nodiscard]] double scaleRaw(std::int16_t raw, std::uint8_t prefix);  // NaN if bad prefix
// Inverse: quantise a physical value to the raw int16 for a prefix,
// clamped to int16 range; nullopt on bad prefix / non-finite input.
[[nodiscard]] std::optional<std::int16_t> unscaleRaw(double physical, std::uint8_t prefix);

// --- Definitions & values ---------------------------------------------------
struct SensorDefinition {
    std::uint8_t number = 0;                 // 0..254 (0xFF = all sensors)
    SensorType type = SensorType::Other;
    SensorUnit unit = SensorUnit::None;
    std::uint8_t prefix = 0;                 // E1.20 prefix byte
    std::int16_t rangeMin = 0;               // raw, scaled by prefix
    std::int16_t rangeMax = 0;
    std::int16_t normalMin = 0;
    std::int16_t normalMax = 0;
    bool recordedSupported = false;
    std::string description;                 // <=32 chars on the wire

    [[nodiscard]] double physical(std::int16_t raw) const { return scaleRaw(raw, prefix); }
    [[nodiscard]] double rangeMinPhysical() const { return physical(rangeMin); }
    [[nodiscard]] double rangeMaxPhysical() const { return physical(rangeMax); }
    [[nodiscard]] double normalMinPhysical() const { return physical(normalMin); }
    [[nodiscard]] double normalMaxPhysical() const { return physical(normalMax); }
    bool validate(std::string* error = nullptr) const;
};

// SENSOR_DEFINITION response PD: 13 fixed bytes + 32-byte description = 45.
inline constexpr std::size_t kSensorDefinitionPdSize = 45;
[[nodiscard]] std::optional<std::vector<std::uint8_t>> encodeSensorDefinition(
    const SensorDefinition& def, std::string* error = nullptr);
[[nodiscard]] std::optional<SensorDefinition> decodeSensorDefinition(
    std::span<const std::uint8_t> pd, std::string* error = nullptr);

struct SensorValue {
    std::uint8_t number = 0;
    std::int16_t present = 0;
    std::int16_t lowest = 0;     // since power-on / last RECORD_SENSORS reset
    std::int16_t highest = 0;
    std::int16_t recorded = 0;   // value at last RECORD_SENSORS
};
// SENSOR_VALUE response PD: number + 4 x int16 = 9 bytes.
inline constexpr std::size_t kSensorValuePdSize = 9;
[[nodiscard]] std::vector<std::uint8_t> encodeSensorValue(const SensorValue& v);
[[nodiscard]] std::optional<SensorValue> decodeSensorValue(
    std::span<const std::uint8_t> pd, std::string* error = nullptr);
// LAMP_HOURS / LAMP_STRIKES / DEVICE_POWER_CYCLES PD: one uint32, big-endian.
[[nodiscard]] std::optional<std::uint32_t> decodeUint32Pd(std::span<const std::uint8_t> pd);
[[nodiscard]] std::vector<std::uint8_t> encodeUint32Pd(std::uint32_t v);

enum class SensorStatus { Ok, BelowNormal, AboveNormal, OutOfRange, Stale, NoData };
[[nodiscard]] const char* toString(SensorStatus s);

// One sensor on one fixture: definition + latest value + bounded history
// with threshold alerting (hysteresis so a value hovering on the normal-max
// edge does not flap the alert).
class SensorChannel {
public:
    explicit SensorChannel(SensorDefinition def, std::size_t historyCapacity = 256);

    [[nodiscard]] const SensorDefinition& definition() const { return def_; }
    // Ingest a reading. nowEpoch is caller time; out-of-order samples
    // (now < last) are accepted but do not move the freshness clock back.
    SensorStatus ingest(const SensorValue& v, std::int64_t nowEpoch);
    SensorStatus ingestPhysical(double physical, std::int64_t nowEpoch);

    [[nodiscard]] bool hasData() const { return hasData_; }
    [[nodiscard]] double presentPhysical() const;   // NaN if no data
    [[nodiscard]] const SensorValue& lastValue() const { return last_; }
    [[nodiscard]] std::int64_t lastSeenEpoch() const { return lastSeen_; }
    // Status at a moment in time: Stale if no sample within maxAgeSeconds
    // (maxAgeSeconds <= 0 disables staleness).
    [[nodiscard]] SensorStatus statusAt(std::int64_t nowEpoch,
                                        std::int64_t maxAgeSeconds = 0) const;
    [[nodiscard]] bool alertActive() const { return alert_; }
    [[nodiscard]] std::uint32_t alertCount() const { return alertCount_; }
    void setHysteresisFraction(double f) { hysteresis_ = f < 0 ? 0 : (f > 0.5 ? 0.5 : f); }

    struct Stats { std::size_t samples = 0; double min = 0, max = 0, mean = 0; };
    [[nodiscard]] Stats stats() const;  // over retained history (physical units)
    [[nodiscard]] std::size_t historySize() const { return history_.size(); }

private:
    SensorStatus classify(double physical) const;
    SensorDefinition def_;
    std::size_t capacity_;
    bool hasData_ = false;
    SensorValue last_{};
    std::int64_t lastSeen_ = 0;
    bool alert_ = false;
    std::uint32_t alertCount_ = 0;
    double hysteresis_ = 0.02;  // 2% of normal span
    std::deque<double> history_;
};

// All sensors reported by one RDM device (one fixture / sub-device).
class SensorBank {
public:
    bool addDefinition(SensorDefinition def, std::string* error = nullptr);  // dup number -> false
    [[nodiscard]] SensorChannel* channel(std::uint8_t number);
    [[nodiscard]] const SensorChannel* channel(std::uint8_t number) const;
    // Ingest by sensor number; unknown number returns nullopt.
    std::optional<SensorStatus> ingest(const SensorValue& v, std::int64_t nowEpoch);
    [[nodiscard]] std::size_t size() const { return channels_.size(); }
    [[nodiscard]] std::vector<std::uint8_t> numbers() const;  // sorted
    // Worst status across channels (OutOfRange > Above/BelowNormal > Stale
    // > NoData > Ok). Empty bank -> NoData.
    [[nodiscard]] SensorStatus worstStatus(std::int64_t nowEpoch,
                                           std::int64_t maxAgeSeconds = 0) const;
    [[nodiscard]] std::size_t alertingCount() const;
    // Human-readable one-liners for channels not Ok, e.g.
    // "sensor 0 'Base temp': 92.0 C above normal max 85.0 C".
    [[nodiscard]] std::vector<std::string> problems(std::int64_t nowEpoch,
                                                    std::int64_t maxAgeSeconds = 0) const;

private:
    std::vector<SensorChannel> channels_;
};

}  // namespace lumen::rigcheck

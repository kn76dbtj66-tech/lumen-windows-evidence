#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace lumen::thermal {

enum class Severity {
    Normal,
    Warm,
    Hot,
    Emergency
};

enum class EventKind {
    QualityChanged,
    EmergencyShed,
    SensorFault,
    SensorRestored
};

struct QualityProfile {
    double visualizer_resolution_scale = 1.0;
    double beam_count_scale = 1.0;
    std::uint32_t ai_concurrency_limit = 8;
    std::uint32_t frame_rate_hz = 60;
    bool dmx_priority_reserved = true;
};

struct Thresholds {
    double warning_c = 70.0;
    double critical_c = 82.0;
    double emergency_c = 92.0;
    double hysteresis_c = 5.0;
    std::int64_t recovery_interval_ms = 5000;
};

struct GovernorState {
    Severity severity = Severity::Normal;
    QualityProfile quality{};
    std::optional<double> temperature_celsius;
    bool sensor_valid = false;
    bool dmx_output_preserved = true;
};

struct Event {
    EventKind kind = EventKind::QualityChanged;
    std::int64_t time_ms = 0;
    std::optional<double> temperature_celsius;
    Severity from = Severity::Normal;
    Severity to = Severity::Normal;
};

class TemperatureSensor {
public:
    virtual ~TemperatureSensor() = default;
    [[nodiscard]] virtual std::optional<double> read_celsius() const = 0;
};

class InjectedTemperatureSensor final : public TemperatureSensor {
public:
    explicit InjectedTemperatureSensor(
        std::optional<double> reading = std::nullopt) noexcept;

    void set_reading(std::optional<double> reading) noexcept;
    [[nodiscard]] std::optional<double> read_celsius() const override;

private:
    std::optional<double> reading_;
};

class ThermalGovernor final {
public:
    explicit ThermalGovernor(Thresholds thresholds = {});

    // now_ms is supplied by the caller's virtual or monotonic clock.
    // Readings outside -100..200 C, missing readings, and NaN are invalid.
    [[nodiscard]] GovernorState update(
        std::int64_t now_ms,
        const TemperatureSensor& sensor);

    [[nodiscard]] const GovernorState& state() const noexcept;
    [[nodiscard]] const std::vector<Event>& events() const noexcept;

private:
    [[nodiscard]] Severity classify(double temperature_c) const noexcept;
    [[nodiscard]] double threshold_for(Severity severity) const noexcept;
    void transition(
        Severity next,
        std::int64_t now_ms,
        double temperature_c);

    Thresholds thresholds_;
    GovernorState state_{};
    std::vector<Event> events_;
    std::optional<std::int64_t> last_update_ms_;
    std::optional<std::int64_t> recovery_since_ms_;
    std::optional<bool> last_sensor_valid_;
};

}  // namespace lumen::thermal

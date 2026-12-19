#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::autoe2e {

inline constexpr std::size_t kVirtualChannelCount = 512;
inline constexpr double kAbsoluteStrobeLimitHz = 3.0;

struct AudioFeatures {
    double rms = 0.0;
    double onset = 0.0;
    bool beat = false;
};

struct StageLatency {
    std::uint32_t featuresUs = 120;
    std::uint32_t sectionEnergyUs = 80;
    std::uint32_t intentUs = 60;
    std::uint32_t safetyUs = 30;
    std::uint32_t virtualFrameUs = 100;
};

struct SafetyEnvelope {
    double maxIntensity = 0.8;
    double maxStrobeHz = kAbsoluteStrobeLimitHz;
    bool allowStrobe = true;

    bool tighten(double intensity, double strobeHz, bool permitStrobe) noexcept;
};

struct PipelineConfig {
    bool enabled = true;
    SafetyEnvelope safety{};
    StageLatency latency{};
};

bool validConfig(const PipelineConfig& config) noexcept;
std::string encodeConfig(const PipelineConfig& config);
std::optional<PipelineConfig> decodeConfig(std::string_view encoded);

enum class Section {
    Unknown,
    Breakdown,
    Intro,
    Verse,
    Build,
    Drop
};

enum class ProcessStatus {
    Applied,
    ManualTakeover,
    Disabled,
    InvalidFeatures
};

struct Intent {
    double intensity = 0.0;
    double red = 0.0;
    double green = 0.0;
    double blue = 0.0;
    double strobeHz = 0.0;
};

struct LatencyReport {
    std::uint32_t featuresUs = 0;
    std::uint32_t sectionEnergyUs = 0;
    std::uint32_t intentUs = 0;
    std::uint32_t safetyUs = 0;
    std::uint32_t virtualFrameUs = 0;
    std::uint64_t totalUs = 0;
};

struct VirtualDmxFrame {
    std::array<std::uint8_t, kVirtualChannelCount> channels{};
};

struct PipelineResult {
    std::uint64_t sequence = 0;
    ProcessStatus status = ProcessStatus::InvalidFeatures;
    Section section = Section::Unknown;
    double energy = 0.0;
    Intent requestedIntent{};
    Intent safeIntent{};
    bool safetyClamped = false;
    VirtualDmxFrame frame{};
    LatencyReport latency{};
};

struct DecisionRecord {
    std::uint64_t sequence = 0;
    ProcessStatus status = ProcessStatus::InvalidFeatures;
    Section section = Section::Unknown;
    double energy = 0.0;
    double requestedIntensity = 0.0;
    double safeIntensity = 0.0;
    double requestedStrobeHz = 0.0;
    double safeStrobeHz = 0.0;
    bool safetyClamped = false;
    LatencyReport latency{};
};

class Engine {
public:
    explicit Engine(PipelineConfig config = {});

    const PipelineConfig& config() const noexcept;
    bool configAccepted() const noexcept;
    bool tightenSafety(double maxIntensity, double maxStrobeHz,
                       bool allowStrobe) noexcept;

    void setManualTakeover(bool enabled) noexcept;
    bool manualTakeover() const noexcept;
    void setManualFrame(const VirtualDmxFrame& frame) noexcept;

    PipelineResult process(const AudioFeatures& features);
    const std::vector<DecisionRecord>& decisionLog() const noexcept;

private:
    void appendDecision(const PipelineResult& result);

    PipelineConfig config_{};
    bool configAccepted_ = true;
    bool manualTakeover_ = false;
    VirtualDmxFrame manualFrame_{};
    std::uint64_t sequence_ = 0;
    std::vector<DecisionRecord> decisionLog_{};
};

} // namespace lumen::autoe2e

#include "lumen/autoe2e/autoe2e.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <locale>
#include <map>
#include <sstream>
#include <string>
#include <system_error>

namespace lumen::autoe2e {
namespace {

bool parseBool(const std::string& text, bool& value) {
    if (text == "true") {
        value = true;
        return true;
    }
    if (text == "false") {
        value = false;
        return true;
    }
    return false;
}

bool parseDouble(const std::string& text, double& value) {
    std::istringstream input(text);
    input.imbue(std::locale::classic());
    if (!(input >> value)) {
        return false;
    }
    input >> std::ws;
    return input.eof() && std::isfinite(value);
}

bool parseUint32(const std::string& text, std::uint32_t& value) {
    if (text.empty()) {
        return false;
    }
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto parsed = std::from_chars(begin, end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

bool validFeatures(const AudioFeatures& features) noexcept {
    return std::isfinite(features.rms) && std::isfinite(features.onset) &&
           features.rms >= 0.0 && features.rms <= 1.0 &&
           features.onset >= 0.0 && features.onset <= 1.0;
}

Section classify(double energy) noexcept {
    if (energy < 0.12) {
        return Section::Breakdown;
    }
    if (energy < 0.30) {
        return Section::Intro;
    }
    if (energy < 0.55) {
        return Section::Verse;
    }
    if (energy < 0.78) {
        return Section::Build;
    }
    return Section::Drop;
}

Intent deriveIntent(Section section, double energy,
                    const AudioFeatures& features) noexcept {
    Intent intent{};
    double gain = 0.0;

    switch (section) {
    case Section::Breakdown:
        gain = 0.25;
        intent.red = 0.05;
        intent.green = 0.10;
        intent.blue = 0.35;
        break;
    case Section::Intro:
        gain = 0.70;
        intent.red = 0.12;
        intent.green = 0.25;
        intent.blue = 0.90;
        break;
    case Section::Verse:
        gain = 0.80;
        intent.red = 0.10;
        intent.green = 0.80;
        intent.blue = 0.75;
        break;
    case Section::Build:
        gain = 0.95;
        intent.red = 0.85;
        intent.green = 0.25;
        intent.blue = 0.10;
        break;
    case Section::Drop:
        gain = 1.15;
        intent.red = 1.0;
        intent.green = 0.10;
        intent.blue = 0.75;
        break;
    case Section::Unknown:
        break;
    }

    intent.intensity = std::clamp(energy * gain, 0.0, 1.0);
    if (features.beat && energy >= 0.50) {
        intent.strobeHz = 1.0 + 3.5 * energy;
    }
    return intent;
}

std::uint8_t toByte(double normalized) noexcept {
    const double clamped = std::clamp(normalized, 0.0, 1.0);
    return static_cast<std::uint8_t>(std::lround(clamped * 255.0));
}

VirtualDmxFrame makeFrame(const Intent& intent) noexcept {
    VirtualDmxFrame frame{};
    frame.channels[0] = toByte(intent.intensity);
    frame.channels[1] = toByte(intent.red * intent.intensity);
    frame.channels[2] = toByte(intent.green * intent.intensity);
    frame.channels[3] = toByte(intent.blue * intent.intensity);
    frame.channels[4] = toByte(intent.strobeHz / kAbsoluteStrobeLimitHz);
    return frame;
}

void addLatencyTotal(LatencyReport& latency) noexcept {
    latency.totalUs = static_cast<std::uint64_t>(latency.featuresUs) +
                      latency.sectionEnergyUs + latency.intentUs +
                      latency.safetyUs + latency.virtualFrameUs;
}

} // namespace

bool SafetyEnvelope::tighten(double intensity, double strobeHz,
                             bool permitStrobe) noexcept {
    if (!std::isfinite(maxIntensity) || !std::isfinite(maxStrobeHz) ||
        maxIntensity < 0.0 || maxIntensity > 1.0 ||
        maxStrobeHz < 0.0 || maxStrobeHz > kAbsoluteStrobeLimitHz ||
        !std::isfinite(intensity) || !std::isfinite(strobeHz) ||
        intensity < 0.0 || intensity > 1.0 || strobeHz < 0.0 ||
        strobeHz > kAbsoluteStrobeLimitHz) {
        return false;
    }

    maxIntensity = std::min(maxIntensity, intensity);
    maxStrobeHz = std::min(maxStrobeHz, strobeHz);
    allowStrobe = allowStrobe && permitStrobe;
    return true;
}

bool validConfig(const PipelineConfig& config) noexcept {
    return std::isfinite(config.safety.maxIntensity) &&
           std::isfinite(config.safety.maxStrobeHz) &&
           config.safety.maxIntensity >= 0.0 &&
           config.safety.maxIntensity <= 1.0 &&
           config.safety.maxStrobeHz >= 0.0 &&
           config.safety.maxStrobeHz <= kAbsoluteStrobeLimitHz;
}

std::string encodeConfig(const PipelineConfig& config) {
    if (!validConfig(config)) {
        return {};
    }

    std::ostringstream output;
    output.imbue(std::locale::classic());
    output << std::setprecision(17)
           << "version=1\n"
           << "enabled=" << (config.enabled ? "true" : "false") << '\n'
           << "max_intensity=" << config.safety.maxIntensity << '\n'
           << "max_strobe_hz=" << config.safety.maxStrobeHz << '\n'
           << "allow_strobe=" << (config.safety.allowStrobe ? "true" : "false")
           << '\n'
           << "latency_features_us=" << config.latency.featuresUs << '\n'
           << "latency_section_energy_us="
           << config.latency.sectionEnergyUs << '\n'
           << "latency_intent_us=" << config.latency.intentUs << '\n'
           << "latency_safety_us=" << config.latency.safetyUs << '\n'
           << "latency_virtual_frame_us=" << config.latency.virtualFrameUs
           << '\n';
    return output.str();
}

std::optional<PipelineConfig> decodeConfig(std::string_view encoded) {
    std::map<std::string, std::string> values;
    std::istringstream input{std::string(encoded)};
    std::string line;

    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        const std::size_t separator = line.find('=');
        if (separator == std::string::npos || separator == 0) {
            return std::nullopt;
        }
        const std::string key = line.substr(0, separator);
        const std::string value = line.substr(separator + 1);
        if (!values.emplace(key, value).second) {
            return std::nullopt;
        }
    }

    constexpr std::size_t kExpectedKeys = 10;
    if (values.size() != kExpectedKeys) {
        return std::nullopt;
    }

    const auto findValue = [&values](const char* key) -> const std::string* {
        const auto found = values.find(key);
        return found == values.end() ? nullptr : &found->second;
    };

    const std::string* version = findValue("version");
    const std::string* enabled = findValue("enabled");
    const std::string* maxIntensity = findValue("max_intensity");
    const std::string* maxStrobeHz = findValue("max_strobe_hz");
    const std::string* allowStrobe = findValue("allow_strobe");
    const std::string* featuresUs = findValue("latency_features_us");
    const std::string* sectionEnergyUs =
        findValue("latency_section_energy_us");
    const std::string* intentUs = findValue("latency_intent_us");
    const std::string* safetyUs = findValue("latency_safety_us");
    const std::string* virtualFrameUs =
        findValue("latency_virtual_frame_us");

    if (version == nullptr || *version != "1" || enabled == nullptr ||
        maxIntensity == nullptr || maxStrobeHz == nullptr ||
        allowStrobe == nullptr || featuresUs == nullptr ||
        sectionEnergyUs == nullptr || intentUs == nullptr ||
        safetyUs == nullptr || virtualFrameUs == nullptr) {
        return std::nullopt;
    }

    PipelineConfig config{};
    if (!parseBool(*enabled, config.enabled) ||
        !parseDouble(*maxIntensity, config.safety.maxIntensity) ||
        !parseDouble(*maxStrobeHz, config.safety.maxStrobeHz) ||
        !parseBool(*allowStrobe, config.safety.allowStrobe) ||
        !parseUint32(*featuresUs, config.latency.featuresUs) ||
        !parseUint32(*sectionEnergyUs, config.latency.sectionEnergyUs) ||
        !parseUint32(*intentUs, config.latency.intentUs) ||
        !parseUint32(*safetyUs, config.latency.safetyUs) ||
        !parseUint32(*virtualFrameUs, config.latency.virtualFrameUs) ||
        !validConfig(config)) {
        return std::nullopt;
    }
    return config;
}

Engine::Engine(PipelineConfig config)
    : config_(config), configAccepted_(validConfig(config)) {
    if (!configAccepted_) {
        config_ = PipelineConfig{};
    }
}

const PipelineConfig& Engine::config() const noexcept {
    return config_;
}

bool Engine::configAccepted() const noexcept {
    return configAccepted_;
}

bool Engine::tightenSafety(double maxIntensity, double maxStrobeHz,
                           bool allowStrobe) noexcept {
    return config_.safety.tighten(maxIntensity, maxStrobeHz, allowStrobe);
}

void Engine::setManualTakeover(bool enabled) noexcept {
    manualTakeover_ = enabled;
}

bool Engine::manualTakeover() const noexcept {
    return manualTakeover_;
}

void Engine::setManualFrame(const VirtualDmxFrame& frame) noexcept {
    manualFrame_ = frame;
}

PipelineResult Engine::process(const AudioFeatures& features) {
    PipelineResult result{};
    result.sequence = ++sequence_;

    if (manualTakeover_) {
        result.status = ProcessStatus::ManualTakeover;
        result.frame = manualFrame_;
        appendDecision(result);
        return result;
    }

    if (!config_.enabled) {
        result.status = ProcessStatus::Disabled;
        appendDecision(result);
        return result;
    }

    result.latency.featuresUs = config_.latency.featuresUs;
    if (!validFeatures(features)) {
        result.status = ProcessStatus::InvalidFeatures;
        addLatencyTotal(result.latency);
        appendDecision(result);
        return result;
    }

    result.latency.sectionEnergyUs = config_.latency.sectionEnergyUs;
    result.latency.intentUs = config_.latency.intentUs;
    result.latency.safetyUs = config_.latency.safetyUs;
    result.latency.virtualFrameUs = config_.latency.virtualFrameUs;
    addLatencyTotal(result.latency);

    result.energy = std::clamp(0.70 * features.rms + 0.30 * features.onset,
                               0.0, 1.0);
    result.section = classify(result.energy);
    result.requestedIntent = deriveIntent(result.section, result.energy, features);
    result.safeIntent = result.requestedIntent;

    result.safeIntent.intensity =
        std::min(result.safeIntent.intensity, config_.safety.maxIntensity);
    if (config_.safety.allowStrobe) {
        result.safeIntent.strobeHz =
            std::min({result.safeIntent.strobeHz,
                      config_.safety.maxStrobeHz,
                      kAbsoluteStrobeLimitHz});
    } else {
        result.safeIntent.strobeHz = 0.0;
    }

    result.safetyClamped =
        result.safeIntent.intensity < result.requestedIntent.intensity ||
        result.safeIntent.strobeHz < result.requestedIntent.strobeHz;
    result.frame = makeFrame(result.safeIntent);
    result.status = ProcessStatus::Applied;
    appendDecision(result);
    return result;
}

const std::vector<DecisionRecord>& Engine::decisionLog() const noexcept {
    return decisionLog_;
}

void Engine::appendDecision(const PipelineResult& result) {
    DecisionRecord record{};
    record.sequence = result.sequence;
    record.status = result.status;
    record.section = result.section;
    record.energy = result.energy;
    record.requestedIntensity = result.requestedIntent.intensity;
    record.safeIntensity = result.safeIntent.intensity;
    record.requestedStrobeHz = result.requestedIntent.strobeHz;
    record.safeStrobeHz = result.safeIntent.strobeHz;
    record.safetyClamped = result.safetyClamped;
    record.latency = result.latency;
    decisionLog_.push_back(record);
}

} // namespace lumen::autoe2e

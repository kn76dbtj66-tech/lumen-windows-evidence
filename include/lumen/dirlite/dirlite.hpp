#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::dirlite {

enum class Quantization { fp32, fp16, int8, int4 };
enum class SortField { id, name, model_bytes, latency_ms, quantization };
enum class IntentKind { set_level, fade };

struct LiteProfile {
    std::string id;
    std::string name;
    std::string template_id;
    Quantization quantization = Quantization::int8;
    std::uint64_t parameter_count = 0;
    std::uint64_t model_bytes = 0;
    double estimated_latency_ms = 0.0;
    unsigned threads = 1;
    bool enabled = true;
    std::vector<std::string> tags;
};

struct RuntimeBudget {
    std::uint64_t max_model_bytes = 64ULL * 1024ULL * 1024ULL;
    std::uint64_t available_memory_bytes = 256ULL * 1024ULL * 1024ULL;
    double max_latency_ms = 100.0;
    unsigned max_threads = 4;

    static RuntimeBudget unbounded();
};

struct ProfileCheck {
    bool ok = false;
    std::string reason;
};

ProfileCheck validate_profile(const LiteProfile& profile,
                              const RuntimeBudget& budget = {});

struct ProfileTemplate {
    std::string id;
    std::string name;
    Quantization quantization = Quantization::int8;
    std::uint64_t parameter_count = 0;
    double estimated_latency_ms = 0.0;
    unsigned threads = 1;
    std::vector<std::string> tags;
};

std::vector<ProfileTemplate> built_in_templates();
std::optional<LiteProfile> make_preset(std::string_view template_id);
std::vector<LiteProfile> preset_profiles();

struct ProfileSearch {
    std::string text;
    std::optional<Quantization> quantization;
    std::optional<bool> enabled;
    std::string tag;
    SortField sort = SortField::id;
    bool descending = false;
};

std::string encode_profile(const LiteProfile& profile);
std::optional<LiteProfile> decode_profile(std::string_view encoded,
                                          std::string* error = nullptr);

class ProfileRegistry {
public:
    bool add(const LiteProfile& profile);
    bool erase(std::string_view id);
    std::optional<LiteProfile> get(std::string_view id) const;
    std::size_t size() const noexcept;
    std::vector<LiteProfile> search(const ProfileSearch& options = {}) const;
    std::string export_text() const;
    // Imports merge by id: incoming profiles replace matches; other entries remain.
    // The registry is unchanged if parsing or validation fails.
    bool import_text(std::string_view text, std::string* error = nullptr);

private:
    std::map<std::string, LiteProfile, std::less<>> profiles_;
};

struct SyntheticIntent {
    IntentKind kind = IntentKind::set_level;
    std::string profile_id;
    std::uint16_t universe = 1;
    std::uint16_t channel = 1;
    double value = 0.0;
    std::uint32_t duration_ms = 1;
    double confidence = 0.0;
    std::string explanation;
    bool synthetic = true;
    bool physical_output = false;
};

struct IntentRequest {
    IntentKind kind = IntentKind::set_level;
    std::uint16_t universe = 1;
    std::uint16_t channel = 1;
    double value = 0.0;
    std::uint32_t duration_ms = 1;
    double confidence = 0.75;
    std::string explanation;
};

struct SafetyEnvelope {
    std::uint16_t max_universe = 1;
    std::uint16_t max_channel = 512;
    double max_value = 1.0;
    std::uint32_t max_duration_ms = 60000;
    double min_confidence = 0.5;
};

struct IntentResult {
    bool accepted = false;
    SyntheticIntent intent;
    std::vector<std::string> adjustments;
    std::string error;
};

IntentResult tighten_intent(SyntheticIntent intent,
                            const SafetyEnvelope& envelope = {});

class IntentOutputModel {
public:
    // Deterministic demo inference: turns the supplied request into a synthetic
    // intent, then applies the safety envelope. No model or dataset is loaded.
    IntentResult infer(const LiteProfile& profile, const IntentRequest& request,
                       const RuntimeBudget& budget = {},
                       const SafetyEnvelope& envelope = {}) const;
};

} // namespace lumen::dirlite

#include "lumen/dirlite/dirlite.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cctype>
#include <limits>
#include <string>
#include <system_error>
#include <utility>

namespace lumen::dirlite {
namespace {

void set_error(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
}

unsigned quantization_bits(Quantization quantization) {
    switch (quantization) {
    case Quantization::fp32: return 32;
    case Quantization::fp16: return 16;
    case Quantization::int8: return 8;
    case Quantization::int4: return 4;
    }
    return 0;
}

std::string quantization_name(Quantization quantization) {
    switch (quantization) {
    case Quantization::fp32: return "fp32";
    case Quantization::fp16: return "fp16";
    case Quantization::int8: return "int8";
    case Quantization::int4: return "int4";
    }
    return {};
}

bool parse_quantization(std::string_view text, Quantization& value) {
    if (text == "fp32") value = Quantization::fp32;
    else if (text == "fp16") value = Quantization::fp16;
    else if (text == "int8") value = Quantization::int8;
    else if (text == "int4") value = Quantization::int4;
    else return false;
    return true;
}

bool valid_identifier(std::string_view value) {
    if (value.empty() || value.size() > 64) return false;
    for (const unsigned char ch : value) {
        if (!((ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9') ||
              ch == '-' || ch == '_' || ch == '.')) {
            return false;
        }
    }
    return true;
}

std::uint64_t payload_bytes(std::uint64_t parameters, unsigned bits) {
    if (bits == 0 || parameters >
        (std::numeric_limits<std::uint64_t>::max() - 7U) / bits) {
        return 0;
    }
    return (parameters * bits + 7U) / 8U;
}

bool equal_folded(std::string_view left, std::string_view right) {
    if (left.size() != right.size()) return false;
    for (std::size_t i = 0; i < left.size(); ++i) {
        const auto a = static_cast<unsigned char>(left[i]);
        const auto b = static_cast<unsigned char>(right[i]);
        if (std::tolower(a) != std::tolower(b)) return false;
    }
    return true;
}

bool contains_folded(std::string_view text, std::string_view query) {
    if (query.empty()) return true;
    if (query.size() > text.size()) return false;
    for (std::size_t start = 0; start + query.size() <= text.size(); ++start) {
        bool match = true;
        for (std::size_t i = 0; i < query.size(); ++i) {
            const auto a = static_cast<unsigned char>(text[start + i]);
            const auto b = static_cast<unsigned char>(query[i]);
            if (std::tolower(a) != std::tolower(b)) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

std::string escape_field(std::string_view value) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char ch : value) {
        if (ch == '\\') result += "\\\\";
        else if (ch == '\t') result += "\\t";
        else if (ch == '\n') result += "\\n";
        else if (ch == '\r') result += "\\r";
        else if (ch < 0x20 || ch == 0x7f) {
            result += "\\x";
            result += hex[ch >> 4];
            result += hex[ch & 0x0f];
        } else {
            result += static_cast<char>(ch);
        }
    }
    return result;
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

bool unescape_field(std::string_view encoded, std::string& result) {
    result.clear();
    for (std::size_t i = 0; i < encoded.size(); ++i) {
        if (encoded[i] != '\\') {
            result += encoded[i];
            continue;
        }
        if (++i >= encoded.size()) return false;
        switch (encoded[i]) {
        case '\\': result += '\\'; break;
        case 't': result += '\t'; break;
        case 'n': result += '\n'; break;
        case 'r': result += '\r'; break;
        case 'x': {
            if (i + 2 >= encoded.size()) return false;
            const int high = hex_value(encoded[i + 1]);
            const int low = hex_value(encoded[i + 2]);
            if (high < 0 || low < 0) return false;
            result += static_cast<char>((high << 4) | low);
            i += 2;
            break;
        }
        default: return false;
        }
    }
    return true;
}

std::string encode_tags(const std::vector<std::string>& tags) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::vector<std::string> sorted = tags;
    std::sort(sorted.begin(), sorted.end());
    std::string result;
    for (std::size_t i = 0; i < sorted.size(); ++i) {
        if (i != 0) result += ',';
        for (const unsigned char ch : sorted[i]) {
            result += hex[ch >> 4];
            result += hex[ch & 0x0f];
        }
    }
    return result;
}

bool decode_tags(std::string_view encoded, std::vector<std::string>& tags) {
    tags.clear();
    if (encoded.empty()) return true;
    std::size_t start = 0;
    while (start <= encoded.size()) {
        const std::size_t end = encoded.find(',', start);
        const std::string_view item = encoded.substr(
            start, end == std::string_view::npos ? encoded.size() - start
                                                 : end - start);
        if (item.empty() || item.size() % 2 != 0) return false;
        std::string tag;
        for (std::size_t i = 0; i < item.size(); i += 2) {
            const int high = hex_value(item[i]);
            const int low = hex_value(item[i + 1]);
            if (high < 0 || low < 0) return false;
            tag += static_cast<char>((high << 4) | low);
        }
        tags.push_back(std::move(tag));
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return true;
}

template <typename Integer>
bool parse_integer(std::string_view text, Integer& value) {
    if (text.empty()) return false;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
}

bool parse_double(std::string_view text, double& value) {
    if (text.empty()) return false;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(),
                                        value, std::chars_format::general);
    return parsed.ec == std::errc{} && parsed.ptr == text.data() + text.size();
}

bool split_record(std::string_view line, std::vector<std::string_view>& fields) {
    fields.clear();
    std::size_t start = 0;
    for (std::size_t i = 0; i <= line.size(); ++i) {
        if (i == line.size() || line[i] == '\t') {
            fields.push_back(line.substr(start, i - start));
            start = i + 1;
        }
    }
    return fields.size() == 10;
}

bool valid_kind(IntentKind kind) {
    return kind == IntentKind::set_level || kind == IntentKind::fade;
}

} // namespace

RuntimeBudget RuntimeBudget::unbounded() {
    RuntimeBudget budget;
    budget.max_model_bytes = std::numeric_limits<std::uint64_t>::max();
    budget.available_memory_bytes = std::numeric_limits<std::uint64_t>::max();
    budget.max_latency_ms = std::numeric_limits<double>::max();
    budget.max_threads = std::numeric_limits<unsigned>::max();
    return budget;
}

ProfileCheck validate_profile(const LiteProfile& profile,
                              const RuntimeBudget& budget) {
    if (!valid_identifier(profile.id) || !valid_identifier(profile.template_id)) {
        return {false, "invalid profile or template id"};
    }
    if (profile.name.empty() || profile.name.size() > 128) {
        return {false, "name must contain 1 to 128 bytes"};
    }
    const unsigned bits = quantization_bits(profile.quantization);
    if (bits == 0) return {false, "unsupported quantization"};
    if (profile.parameter_count == 0 || profile.model_bytes == 0) {
        return {false, "parameter count and model size must be positive"};
    }
    const std::uint64_t minimum = payload_bytes(profile.parameter_count, bits);
    if (minimum == 0 || profile.model_bytes < minimum) {
        return {false, "model size is below the quantized weight payload"};
    }
    if (!std::isfinite(profile.estimated_latency_ms) ||
        profile.estimated_latency_ms <= 0.0) {
        return {false, "latency estimate must be finite and positive"};
    }
    if (profile.threads == 0) return {false, "thread count must be positive"};
    if (profile.tags.size() > 32) return {false, "at most 32 tags are allowed"};
    for (std::size_t i = 0; i < profile.tags.size(); ++i) {
        if (profile.tags[i].empty() || profile.tags[i].size() > 64) {
            return {false, "tags must contain 1 to 64 bytes"};
        }
        for (std::size_t j = i + 1; j < profile.tags.size(); ++j) {
            if (profile.tags[i] == profile.tags[j]) {
                return {false, "duplicate tags are not allowed"};
            }
        }
    }
    if (budget.max_model_bytes == 0 || budget.available_memory_bytes == 0 ||
        budget.max_threads == 0 || !std::isfinite(budget.max_latency_ms) ||
        budget.max_latency_ms <= 0.0) {
        return {false, "invalid runtime budget"};
    }
    if (profile.model_bytes > budget.max_model_bytes) {
        return {false, "model exceeds model-size budget"};
    }
    if (profile.model_bytes > budget.available_memory_bytes) {
        return {false, "model exceeds available-memory budget"};
    }
    if (profile.estimated_latency_ms > budget.max_latency_ms) {
        return {false, "latency estimate exceeds runtime budget"};
    }
    if (profile.threads > budget.max_threads) {
        return {false, "thread count exceeds runtime budget"};
    }
    return {true, {}};
}

std::vector<ProfileTemplate> built_in_templates() {
    ProfileTemplate fast;
    fast.id = "pi5-fast-int4";
    fast.name = "Fast CPU";
    fast.quantization = Quantization::int4;
    fast.parameter_count = 12000000;
    fast.estimated_latency_ms = 18.0;
    fast.threads = 4;
    fast.tags = {"cpu", "fast", "demo"};

    ProfileTemplate balanced;
    balanced.id = "pi5-balanced-int8";
    balanced.name = "Balanced CPU";
    balanced.quantization = Quantization::int8;
    balanced.parameter_count = 12000000;
    balanced.estimated_latency_ms = 42.0;
    balanced.threads = 4;
    balanced.tags = {"cpu", "balanced", "demo"};

    ProfileTemplate quality;
    quality.id = "pi5-quality-int8";
    quality.name = "Quality CPU";
    quality.quantization = Quantization::int8;
    quality.parameter_count = 20000000;
    quality.estimated_latency_ms = 80.0;
    quality.threads = 4;
    quality.tags = {"cpu", "quality", "demo"};
    return {fast, balanced, quality};
}

std::optional<LiteProfile> make_preset(std::string_view template_id) {
    for (const ProfileTemplate& item : built_in_templates()) {
        if (item.id != template_id) continue;
        LiteProfile profile;
        profile.id = item.id;
        profile.name = item.name;
        profile.template_id = item.id;
        profile.quantization = item.quantization;
        profile.parameter_count = item.parameter_count;
        profile.model_bytes = payload_bytes(item.parameter_count,
                                             quantization_bits(item.quantization));
        profile.estimated_latency_ms = item.estimated_latency_ms;
        profile.threads = item.threads;
        profile.tags = item.tags;
        return profile;
    }
    return std::nullopt;
}

std::vector<LiteProfile> preset_profiles() {
    std::vector<LiteProfile> result;
    for (const ProfileTemplate& item : built_in_templates()) {
        const auto profile = make_preset(item.id);
        if (profile) result.push_back(*profile);
    }
    return result;
}

std::string encode_profile(const LiteProfile& profile) {
    char latency[64]{};
    const auto formatted = std::to_chars(
        latency, latency + sizeof(latency), profile.estimated_latency_ms,
        std::chars_format::general, std::numeric_limits<double>::max_digits10);
    if (formatted.ec != std::errc{}) return {};

    const std::vector<std::string> fields = {
        profile.id,
        profile.name,
        profile.template_id,
        quantization_name(profile.quantization),
        std::to_string(profile.parameter_count),
        std::to_string(profile.model_bytes),
        std::string(latency, formatted.ptr),
        std::to_string(profile.threads),
        profile.enabled ? "1" : "0",
        encode_tags(profile.tags)
    };
    std::string result;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (i != 0) result += '\t';
        result += escape_field(fields[i]);
    }
    return result;
}

std::optional<LiteProfile> decode_profile(std::string_view encoded,
                                          std::string* error) {
    std::vector<std::string_view> raw_fields;
    if (!split_record(encoded, raw_fields)) {
        set_error(error, "profile record must contain 10 fields");
        return std::nullopt;
    }
    std::vector<std::string> fields(10);
    for (std::size_t i = 0; i < raw_fields.size(); ++i) {
        if (!unescape_field(raw_fields[i], fields[i])) {
            set_error(error, "invalid field escape");
            return std::nullopt;
        }
    }

    LiteProfile profile;
    profile.id = fields[0];
    profile.name = fields[1];
    profile.template_id = fields[2];
    if (!parse_quantization(fields[3], profile.quantization) ||
        !parse_integer(fields[4], profile.parameter_count) ||
        !parse_integer(fields[5], profile.model_bytes) ||
        !parse_double(fields[6], profile.estimated_latency_ms) ||
        !parse_integer(fields[7], profile.threads) ||
        (fields[8] != "0" && fields[8] != "1") ||
        !decode_tags(fields[9], profile.tags)) {
        set_error(error, "invalid profile field");
        return std::nullopt;
    }
    profile.enabled = fields[8] == "1";
    const ProfileCheck check = validate_profile(profile, RuntimeBudget::unbounded());
    if (!check.ok) {
        set_error(error, check.reason);
        return std::nullopt;
    }
    if (error != nullptr) error->clear();
    return profile;
}

bool ProfileRegistry::add(const LiteProfile& profile) {
    if (!validate_profile(profile, RuntimeBudget::unbounded()).ok ||
        profiles_.find(profile.id) != profiles_.end()) {
        return false;
    }
    profiles_.emplace(profile.id, profile);
    return true;
}

bool ProfileRegistry::erase(std::string_view id) {
    return profiles_.erase(std::string(id)) != 0;
}

std::optional<LiteProfile> ProfileRegistry::get(std::string_view id) const {
    const auto found = profiles_.find(id);
    if (found == profiles_.end()) return std::nullopt;
    return found->second;
}

std::size_t ProfileRegistry::size() const noexcept {
    return profiles_.size();
}

std::vector<LiteProfile> ProfileRegistry::search(const ProfileSearch& options) const {
    std::vector<LiteProfile> result;
    for (const auto& entry : profiles_) {
        const LiteProfile& profile = entry.second;
        if (options.quantization && profile.quantization != *options.quantization) {
            continue;
        }
        if (options.enabled && profile.enabled != *options.enabled) continue;

        bool tag_found = options.tag.empty();
        for (const std::string& tag : profile.tags) {
            if (equal_folded(tag, options.tag)) tag_found = true;
        }
        if (!tag_found) continue;

        if (!contains_folded(profile.id, options.text) &&
            !contains_folded(profile.name, options.text) &&
            !contains_folded(profile.template_id, options.text)) {
            bool found = false;
            for (const std::string& tag : profile.tags) {
                if (contains_folded(tag, options.text)) found = true;
            }
            if (!found) continue;
        }
        result.push_back(profile);
    }

    const auto compare = [&options](const LiteProfile& left,
                                    const LiteProfile& right) {
        int order = 0;
        switch (options.sort) {
        case SortField::id:
            order = left.id.compare(right.id);
            break;
        case SortField::name:
            order = left.name.compare(right.name);
            break;
        case SortField::model_bytes:
            order = left.model_bytes < right.model_bytes ? -1
                  : left.model_bytes > right.model_bytes ? 1 : 0;
            break;
        case SortField::latency_ms:
            order = left.estimated_latency_ms < right.estimated_latency_ms ? -1
                  : left.estimated_latency_ms > right.estimated_latency_ms ? 1 : 0;
            break;
        case SortField::quantization:
            order = quantization_name(left.quantization).compare(
                quantization_name(right.quantization));
            break;
        }
        if (order == 0) order = left.id.compare(right.id);
        return options.descending ? order > 0 : order < 0;
    };
    std::sort(result.begin(), result.end(), compare);
    return result;
}

std::string ProfileRegistry::export_text() const {
    std::string result = "DLITE/1";
    for (const auto& entry : profiles_) {
        result += '\n';
        result += encode_profile(entry.second);
    }
    return result;
}

bool ProfileRegistry::import_text(std::string_view text, std::string* error) {
    constexpr std::string_view header = "DLITE/1";
    const std::size_t header_end = text.find('\n');
    const std::string_view actual_header = text.substr(
        0, header_end == std::string_view::npos ? text.size() : header_end);
    if (actual_header != header) {
        set_error(error, "unsupported profile document header");
        return false;
    }
    if (header_end == std::string_view::npos || header_end + 1 == text.size()) {
        if (error != nullptr) error->clear();
        return true;
    }

    std::map<std::string, LiteProfile, std::less<>> incoming;
    std::size_t position = header_end + 1;
    while (position < text.size()) {
        const std::size_t end = text.find('\n', position);
        const std::string_view line = text.substr(
            position, end == std::string_view::npos ? text.size() - position
                                                     : end - position);
        if (line.empty()) {
            set_error(error, "empty profile record");
            return false;
        }
        std::string record_error;
        const auto profile = decode_profile(line, &record_error);
        if (!profile) {
            set_error(error, record_error);
            return false;
        }
        if (!incoming.emplace(profile->id, *profile).second) {
            set_error(error, "duplicate profile id in document");
            return false;
        }
        if (end == std::string_view::npos) break;
        position = end + 1;
    }

    for (const auto& entry : incoming) {
        profiles_.insert_or_assign(entry.first, entry.second);
    }
    if (error != nullptr) error->clear();
    return true;
}

IntentResult tighten_intent(SyntheticIntent intent,
                            const SafetyEnvelope& envelope) {
    IntentResult result;
    result.intent = std::move(intent);
    SyntheticIntent& candidate = result.intent;
    if (!valid_kind(candidate.kind) || !valid_identifier(candidate.profile_id)) {
        result.error = "invalid intent kind or profile id";
        return result;
    }
    if (!candidate.synthetic) {
        result.error = "only synthetic intents are accepted";
        return result;
    }
    if (envelope.max_universe == 0 || envelope.max_channel == 0 ||
        envelope.max_duration_ms == 0 || !std::isfinite(envelope.max_value) ||
        envelope.max_value < 0.0 || !std::isfinite(envelope.min_confidence) ||
        envelope.min_confidence < 0.0 || envelope.min_confidence > 1.0) {
        result.error = "invalid safety envelope";
        return result;
    }
    if (!std::isfinite(candidate.value) || !std::isfinite(candidate.confidence)) {
        result.error = "intent values must be finite";
        return result;
    }

    if (candidate.physical_output) {
        candidate.physical_output = false;
        result.adjustments.emplace_back("physical_output_disabled");
    }
    if (candidate.universe == 0) {
        candidate.universe = 1;
        result.adjustments.emplace_back("universe_raised");
    }
    if (candidate.universe > envelope.max_universe) {
        candidate.universe = envelope.max_universe;
        result.adjustments.emplace_back("universe_clamped");
    }
    if (candidate.channel == 0) {
        candidate.channel = 1;
        result.adjustments.emplace_back("channel_raised");
    }
    if (candidate.channel > envelope.max_channel) {
        candidate.channel = envelope.max_channel;
        result.adjustments.emplace_back("channel_clamped");
    }
    const double bounded_value = std::clamp(candidate.value, 0.0, envelope.max_value);
    if (bounded_value != candidate.value) {
        candidate.value = bounded_value;
        result.adjustments.emplace_back("value_clamped");
    }
    const double bounded_confidence = std::clamp(candidate.confidence, 0.0, 1.0);
    if (bounded_confidence != candidate.confidence) {
        candidate.confidence = bounded_confidence;
        result.adjustments.emplace_back("confidence_clamped");
    }
    if (candidate.confidence < envelope.min_confidence) {
        result.error = "confidence is below the safety threshold";
        return result;
    }
    if (candidate.duration_ms == 0) {
        candidate.duration_ms = 1;
        result.adjustments.emplace_back("duration_raised");
    }
    if (candidate.duration_ms > envelope.max_duration_ms) {
        candidate.duration_ms = envelope.max_duration_ms;
        result.adjustments.emplace_back("duration_clamped");
    }
    if (candidate.explanation.size() > 240) {
        candidate.explanation.resize(240);
        result.adjustments.emplace_back("explanation_truncated");
    }
    result.accepted = true;
    return result;
}

IntentResult IntentOutputModel::infer(const LiteProfile& profile,
                                      const IntentRequest& request,
                                      const RuntimeBudget& budget,
                                      const SafetyEnvelope& envelope) const {
    const ProfileCheck check = validate_profile(profile, budget);
    if (!check.ok) {
        IntentResult result;
        result.error = "profile rejected: " + check.reason;
        return result;
    }
    if (!profile.enabled) {
        IntentResult result;
        result.error = "profile is disabled";
        return result;
    }

    SyntheticIntent intent;
    intent.kind = request.kind;
    intent.profile_id = profile.id;
    intent.universe = request.universe;
    intent.channel = request.channel;
    intent.value = request.value;
    intent.duration_ms = request.duration_ms;
    intent.confidence = request.confidence;
    intent.explanation = request.explanation;
    intent.synthetic = true;
    intent.physical_output = false;
    return tighten_intent(std::move(intent), envelope);
}

} // namespace lumen::dirlite

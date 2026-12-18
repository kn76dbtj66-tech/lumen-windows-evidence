#include "lumen/datarobust/datarobust.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::datarobust {
namespace {

constexpr std::size_t kMaximumWeights = 4096;
constexpr std::size_t kMaximumEncodedSize = 1024 * 1024;
constexpr std::size_t kMaximumMutationCases = 256;

std::uint64_t fnv1a(std::string_view value) {
    std::uint64_t hash = 14695981039346656037ULL;
    for (const unsigned char byte : value) {
        hash ^= byte;
        hash *= 1099511628211ULL;
    }
    return hash;
}

std::string hex64(std::uint64_t value) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result(16, '0');
    for (std::size_t i = result.size(); i > 0; --i) {
        result[i - 1] = digits[value & 0x0fU];
        value >>= 4U;
    }
    return result;
}

std::string hex_encode(std::string_view value) {
    constexpr char digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(value.size() * 2);
    for (const unsigned char byte : value) {
        result.push_back(digits[byte >> 4U]);
        result.push_back(digits[byte & 0x0fU]);
    }
    return result;
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    return -1;
}

bool hex_decode(std::string_view value, std::string& decoded) {
    if (value.empty() || value.size() % 2 != 0) {
        return false;
    }
    decoded.clear();
    decoded.reserve(value.size() / 2);
    for (std::size_t i = 0; i < value.size(); i += 2) {
        const int high = hex_value(value[i]);
        const int low = hex_value(value[i + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        decoded.push_back(static_cast<char>((high << 4) | low));
    }
    return true;
}

std::string format_double(double value) {
    char buffer[64]{};
    const auto result = std::to_chars(
        buffer, buffer + sizeof(buffer), value,
        std::chars_format::general, std::numeric_limits<double>::max_digits10);
    if (result.ec != std::errc{}) {
        return {};
    }
    return std::string(buffer, result.ptr);
}

bool parse_double(std::string_view value, double& parsed) {
    if (value.empty()) {
        return false;
    }
    const auto result = std::from_chars(
        value.data(), value.data() + value.size(), parsed,
        std::chars_format::general);
    return result.ec == std::errc{} &&
           result.ptr == value.data() + value.size() &&
           std::isfinite(parsed);
}

bool parse_unsigned(std::string_view value, unsigned& parsed) {
    if (value.empty()) {
        return false;
    }
    const auto result = std::from_chars(
        value.data(), value.data() + value.size(), parsed);
    return result.ec == std::errc{} &&
           result.ptr == value.data() + value.size();
}

bool parse_size(std::string_view value, std::size_t& parsed) {
    if (value.empty()) {
        return false;
    }
    const auto result = std::from_chars(
        value.data(), value.data() + value.size(), parsed);
    return result.ec == std::errc{} &&
           result.ptr == value.data() + value.size();
}

std::vector<std::string_view> split_lines(std::string_view value) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start < value.size()) {
        const std::size_t end = value.find('\n', start);
        if (end == std::string_view::npos) {
            return {};
        }
        lines.push_back(value.substr(start, end - start));
        start = end + 1;
    }
    return lines;
}

bool is_ascii_alphanumeric(char ch) {
    return (ch >= 'a' && ch <= 'z') ||
           (ch >= 'A' && ch <= 'Z') ||
           (ch >= '0' && ch <= '9');
}

char ascii_lower(char ch) {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch - 'A' + 'a');
    }
    return ch;
}

std::vector<std::string> tokens(std::string_view content) {
    std::vector<std::string> result;
    std::string current;
    for (const char ch : content) {
        if (is_ascii_alphanumeric(ch)) {
            current.push_back(ascii_lower(ch));
        } else if (!current.empty()) {
            result.push_back(std::move(current));
            current.clear();
        }
    }
    if (!current.empty()) {
        result.push_back(std::move(current));
    }
    return result;
}

bool record_eligible(const Example& example, std::string& reason) {
    const ProvenanceCheck check = validate_provenance(example);
    if (!check.eligible) {
        reason = check.reason;
    }
    if (example.id.empty()) {
        if (!reason.empty()) {
            reason += "; ";
        }
        reason += "sample id is empty";
    }
    return check.eligible && !example.id.empty();
}

} // namespace

std::string fingerprint(std::string_view content) {
    return hex64(fnv1a(content));
}

ProvenanceCheck validate_provenance(const Example& example) {
    if (example.provenance.status != ProvenanceStatus::verified) {
        return {false, "provenance is UNVERIFIED"};
    }
    if (example.provenance.source.empty()) {
        return {false, "provenance source is empty"};
    }
    if (example.provenance.content_digest != fingerprint(example.content)) {
        return {false, "provenance digest does not match content"};
    }
    return {true, {}};
}

DatasetAudit audit_dataset(std::span<const Example> examples) {
    struct Seen {
        Split split;
        std::string id;
    };

    DatasetAudit audit;
    audit.total = examples.size();
    std::map<std::string, Seen> ids;
    std::map<std::string, Seen> contents;

    for (const Example& example : examples) {
        std::string reason;
        if (record_eligible(example, reason)) {
            ++audit.provenance_eligible;
            if (example.split == Split::train) {
                ++audit.eligible_training;
            }
        } else {
            ++audit.blocked_records;
            audit.blocked.push_back({example.id, std::move(reason)});
        }

        if (!example.id.empty()) {
            const auto [it, inserted] =
                ids.emplace(example.id, Seen{example.split, example.id});
            if (!inserted && it->second.split != example.split) {
                audit.leakage.push_back(
                    {example.id, it->second.split, example.split, false});
            }
        }

        const auto [content_it, content_inserted] =
            contents.emplace(example.content,
                             Seen{example.split, example.id});
        if (!content_inserted && content_it->second.split != example.split) {
            audit.leakage.push_back(
                {example.id, content_it->second.split, example.split, true});
        }
    }
    return audit;
}

std::vector<Example> training_examples(std::span<const Example> examples) {
    const DatasetAudit audit = audit_dataset(examples);
    if (!audit.training_allowed()) {
        return {};
    }

    std::vector<Example> result;
    for (const Example& example : examples) {
        std::string reason;
        if (example.split == Split::train &&
            record_eligible(example, reason)) {
            result.push_back(example);
        }
    }
    return result;
}

bool valid_profile(const ModelProfile& profile) {
    if (profile.schema_version != 1 ||
        !std::isfinite(profile.bias) ||
        !std::isfinite(profile.threshold) ||
        profile.weights.size() > kMaximumWeights) {
        return false;
    }
    for (const auto& [feature, weight] : profile.weights) {
        if (feature.empty() || !std::isfinite(weight)) {
            return false;
        }
    }
    return true;
}

std::string encode_profile(const ModelProfile& profile) {
    if (!valid_profile(profile)) {
        return {};
    }

    std::string body = "LDR1\n";
    body += std::to_string(profile.schema_version) + "\n";
    body += format_double(profile.bias) + "\n";
    body += format_double(profile.threshold) + "\n";
    body += std::to_string(profile.weights.size()) + "\n";

    for (const auto& [feature, weight] : profile.weights) {
        body += hex_encode(feature);
        body += '\t';
        body += format_double(weight);
        body += '\n';
    }

    return body + "C\t" + hex64(fnv1a(body)) + "\n";
}

DecodeResult decode_profile(std::string_view encoded) {
    const auto fail = [](std::string message) {
        return DecodeResult{std::nullopt, std::move(message)};
    };

    if (encoded.size() > kMaximumEncodedSize) {
        return fail("encoded profile exceeds size limit");
    }
    if (encoded.empty() || encoded.back() != '\n') {
        return fail("encoded profile is incomplete");
    }

    const std::vector<std::string_view> lines = split_lines(encoded);
    if (lines.size() < 6 || lines[0] != "LDR1") {
        return fail("unsupported or malformed profile header");
    }
    if (lines.back().size() != 18 ||
        lines.back().substr(0, 2) != "C\t") {
        return fail("profile checksum is missing");
    }

    const std::size_t body_size = encoded.size() - lines.back().size() - 1;
    const std::string_view body = encoded.substr(0, body_size);
    if (lines.back().substr(2) != hex64(fnv1a(body))) {
        return fail("profile checksum mismatch");
    }

    unsigned schema = 0;
    double bias = 0.0;
    double threshold = 0.0;
    std::size_t count = 0;
    if (!parse_unsigned(lines[1], schema) ||
        !parse_double(lines[2], bias) ||
        !parse_double(lines[3], threshold) ||
        !parse_size(lines[4], count)) {
        return fail("profile header contains an invalid value");
    }
    if (count > kMaximumWeights || lines.size() != count + 6) {
        return fail("profile weight count is invalid");
    }

    ModelProfile profile;
    profile.schema_version = schema;
    profile.bias = bias;
    profile.threshold = threshold;

    for (std::size_t i = 0; i < count; ++i) {
        const std::string_view line = lines[i + 5];
        const std::size_t separator = line.find('\t');
        if (separator == std::string_view::npos ||
            line.find('\t', separator + 1) != std::string_view::npos) {
            return fail("profile weight entry is malformed");
        }

        std::string feature;
        if (!hex_decode(line.substr(0, separator), feature)) {
            return fail("profile feature encoding is malformed");
        }
        double weight = 0.0;
        if (!parse_double(line.substr(separator + 1), weight)) {
            return fail("profile weight is invalid");
        }
        if (!profile.weights.emplace(std::move(feature), weight).second) {
            return fail("profile contains a duplicate feature");
        }
    }

    if (!valid_profile(profile)) {
        return fail("profile values are outside the supported schema");
    }
    return {std::move(profile), {}};
}

RecoveryResult recover_profile(
    std::string_view encoded,
    const ModelProfile& fallback) {
    DecodeResult decoded = decode_profile(encoded);
    if (decoded) {
        return {std::move(*decoded.profile), false, {}};
    }
    return {valid_profile(fallback) ? fallback : ModelProfile{},
            true, std::move(decoded.error)};
}

Prediction predict(const ModelProfile& profile, std::string_view content) {
    if (!valid_profile(profile)) {
        return {};
    }

    double score = profile.bias;
    for (const std::string& token : tokens(content)) {
        const auto found = profile.weights.find(token);
        if (found != profile.weights.end()) {
            score += found->second;
        }
    }
    if (!std::isfinite(score)) {
        return {};
    }
    return {true, score >= profile.threshold, score};
}

Evaluation evaluate(
    const ModelProfile& profile,
    std::span<const Example> examples,
    Split split) {
    Evaluation result;
    if (!valid_profile(profile)) {
        result.blocked_by_guard = true;
        result.reason = "model profile is invalid";
        return result;
    }

    const DatasetAudit audit = audit_dataset(examples);
    if (!audit.leakage_free()) {
        result.blocked_by_guard = true;
        result.reason = "dataset split leakage detected";
        return result;
    }

    for (const Example& example : examples) {
        if (example.split != split) {
            continue;
        }
        ++result.considered;
        std::string reason;
        if (!record_eligible(example, reason)) {
            ++result.blocked_records;
            continue;
        }

        const Prediction prediction = predict(profile, example.content);
        if (!prediction.valid) {
            ++result.blocked_records;
            continue;
        }
        ++result.evaluated;
        if (prediction.label == example.label) {
            ++result.correct;
        }
    }

    if (result.evaluated > 0) {
        result.accuracy = static_cast<double>(result.correct) /
                          static_cast<double>(result.evaluated);
    }
    return result;
}

MutationReport run_mutation_sweep(
    const ModelProfile& profile,
    std::string_view content,
    std::size_t max_cases) {
    MutationReport report;
    const Prediction baseline = predict(profile, content);
    if (!baseline.valid) {
        return report;
    }

    report.valid = true;
    report.cases = 1;
    report.baseline_label = baseline.label;
    report.baseline_score = baseline.score;
    report.minimum_score = baseline.score;
    report.maximum_score = baseline.score;

    const std::size_t limit =
        std::max<std::size_t>(1, std::min(max_cases, kMaximumMutationCases));
    const auto consider = [&](std::string_view mutated,
                              MutationReport& current) -> bool {
        const Prediction prediction = predict(profile, mutated);
        if (!prediction.valid) {
            current.valid = false;
            return false;
        }
        ++current.cases;
        if (prediction.label != current.baseline_label) {
            ++current.label_changes;
        }
        current.minimum_score =
            std::min(current.minimum_score, prediction.score);
        current.maximum_score =
            std::max(current.maximum_score, prediction.score);
        return true;
    };

    for (std::size_t i = 0; i < content.size() && report.cases < limit; ++i) {
        std::string mutated(content);
        mutated.erase(i, 1);
        if (!consider(mutated, report)) {
            return report;
        }
        if (report.cases >= limit) {
            break;
        }

        mutated.assign(content);
        mutated[i] = content[i] == 'a' ? 'b' : 'a';
        if (!consider(mutated, report)) {
            return report;
        }
        if (report.cases >= limit) {
            break;
        }

        mutated.assign(content);
        mutated.insert(i, "#");
        if (!consider(mutated, report)) {
            return report;
        }
    }
    return report;
}

} // namespace lumen::datarobust

#include "lumen/parity/parity.hpp"

#include <algorithm>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lumen::parity {
namespace {

constexpr std::string_view kHeader = "LUMEN_PARITY\t1";

void setError(std::string* error, std::string_view message) {
    if (error != nullptr) {
        error->assign(message);
    }
}

int hexValue(char ch) noexcept {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    return -1;
}

void appendHexBytes(std::string_view bytes, std::string& output) {
    constexpr char digits[] = "0123456789ABCDEF";
    for (const unsigned char byte : bytes) {
        output.push_back(digits[(byte >> 4U) & 0x0FU]);
        output.push_back(digits[byte & 0x0FU]);
    }
}

std::string hexBytes(std::string_view bytes) {
    std::string result;
    result.reserve(bytes.size() * 2U);
    appendHexBytes(bytes, result);
    return result;
}

bool decodeHexBytes(std::string_view hex, std::string& output) {
    if ((hex.size() % 2U) != 0U) {
        return false;
    }

    std::string decoded;
    decoded.reserve(hex.size() / 2U);
    for (std::size_t i = 0; i < hex.size(); i += 2U) {
        const int high = hexValue(hex[i]);
        const int low = hexValue(hex[i + 1U]);
        if (high < 0 || low < 0) {
            return false;
        }
        const auto byte = static_cast<unsigned char>((high << 4) | low);
        decoded.push_back(static_cast<char>(byte));
    }

    output = std::move(decoded);
    return true;
}

std::string hexFlags(CapabilityFlags flags) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string result(16U, '0');
    for (std::size_t i = 0; i < result.size(); ++i) {
        const auto shift = static_cast<unsigned int>((15U - i) * 4U);
        result[i] = digits[(flags >> shift) & 0x0FU];
    }
    return result;
}

bool parseHexFlags(std::string_view text, CapabilityFlags& flags) noexcept {
    if (text.size() != 16U) {
        return false;
    }

    CapabilityFlags parsed = 0;
    for (const char ch : text) {
        const int value = hexValue(ch);
        if (value < 0) {
            return false;
        }
        parsed = (parsed << 4U) | static_cast<CapabilityFlags>(value);
    }

    flags = parsed;
    return true;
}

std::vector<std::string_view> split(std::string_view text, char delimiter) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t end = text.find(delimiter, start);
        if (end == std::string_view::npos) {
            fields.push_back(text.substr(start));
            break;
        }
        fields.push_back(text.substr(start, end - start));
        start = end + 1U;
    }
    return fields;
}

std::vector<std::string_view> splitLines(std::string_view text) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;

    while (start < text.size()) {
        const std::size_t end = text.find('\n', start);
        std::string_view line;
        if (end == std::string_view::npos) {
            line = text.substr(start);
            start = text.size();
        } else {
            line = text.substr(start, end - start);
            start = end + 1U;
        }

        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1U);
        }
        lines.push_back(line);
    }

    return lines;
}

} // namespace

std::string_view platformName(Platform platform) noexcept {
    switch (platform) {
    case Platform::Windows:
        return "windows";
    case Platform::MacOS:
        return "macos";
    case Platform::Linux:
        return "linux";
    case Platform::Pi:
        return "pi";
    }
    return {};
}

std::string_view statusName(Status status) noexcept {
    switch (status) {
    case Status::Planned:
        return "PLANNED";
    case Status::Partial:
        return "PARTIAL";
    case Status::Implemented:
        return "IMPLEMENTED";
    case Status::Verified:
        return "VERIFIED";
    case Status::Blocked:
        return "BLOCKED";
    case Status::Missing:
        return "MISSING";
    }
    return {};
}

bool parseStatus(std::string_view text, Status& status) noexcept {
    for (const Status candidate : {
             Status::Planned, Status::Partial, Status::Implemented,
             Status::Verified, Status::Blocked, Status::Missing}) {
        if (statusName(candidate) == text) {
            status = candidate;
            return true;
        }
    }
    return false;
}

double statusCredit(Status status) noexcept {
    switch (status) {
    case Status::Verified:
        return 1.0;
    case Status::Implemented:
        return 0.5;
    case Status::Partial:
        return 0.25;
    case Status::Planned:
    case Status::Blocked:
    case Status::Missing:
        return 0.0;
    }
    return 0.0;
}

std::array<double, kPlatformCount> computePlatformScores(
    const Matrix& matrix) noexcept {
    std::array<double, kPlatformCount> scores{};
    if (matrix.features.empty()) {
        return scores;
    }

    for (std::size_t platform = 0; platform < kPlatformCount; ++platform) {
        double total = 0.0;
        for (const Feature& feature : matrix.features) {
            total += statusCredit(feature.statuses[platform]);
        }
        scores[platform] =
            (total / static_cast<double>(matrix.features.size())) * 100.0;
    }
    return scores;
}

double computeParityScore(const Matrix& matrix) noexcept {
    if (matrix.features.empty()) {
        return 0.0;
    }

    const auto scores = computePlatformScores(matrix);
    return *std::min_element(scores.begin(), scores.end());
}

std::vector<Gap> gapList(const Matrix& matrix) {
    std::vector<Gap> gaps;
    for (const Feature& feature : matrix.features) {
        for (const Platform platform : kPlatforms) {
            const auto index = static_cast<std::size_t>(platform);
            const Status status = feature.statuses[index];
            if (status != Status::Verified) {
                gaps.push_back({feature.id, feature.name, platform, status});
            }
        }
    }

    std::sort(gaps.begin(), gaps.end(),
              [](const Gap& lhs, const Gap& rhs) {
                  if (lhs.featureId != rhs.featureId) {
                      return lhs.featureId < rhs.featureId;
                  }
                  if (lhs.platform != rhs.platform) {
                      return static_cast<std::uint8_t>(lhs.platform) <
                             static_cast<std::uint8_t>(rhs.platform);
                  }
                  if (lhs.featureName != rhs.featureName) {
                      return lhs.featureName < rhs.featureName;
                  }
                  return static_cast<std::uint8_t>(lhs.status) <
                         static_cast<std::uint8_t>(rhs.status);
              });
    return gaps;
}

bool validate(const Matrix& matrix, std::string* error) {
    std::set<std::string> ids;
    for (const Feature& feature : matrix.features) {
        if (feature.id.empty()) {
            setError(error, "feature ID must not be empty");
            return false;
        }
        if (feature.name.empty()) {
            setError(error, "feature name must not be empty");
            return false;
        }
        if (!ids.insert(feature.id).second) {
            setError(error, "feature IDs must be unique");
            return false;
        }
        for (const Status status : feature.statuses) {
            if (statusName(status).empty()) {
                setError(error, "feature contains an invalid status");
                return false;
            }
        }
    }

    setError(error, {});
    return true;
}

std::string encode(const Matrix& matrix, std::string* error) {
    if (!validate(matrix, error)) {
        return {};
    }

    std::string output;
    output.reserve(64U + matrix.features.size() * 64U);
    output.append(kHeader);
    output.push_back('\n');

    for (const Platform platform : kPlatforms) {
        const auto index = static_cast<std::size_t>(platform);
        output.append("P\t");
        output.append(platformName(platform));
        output.push_back('\t');
        output.append(hexFlags(matrix.capabilities[index]));
        output.push_back('\n');
    }

    std::vector<const Feature*> ordered;
    ordered.reserve(matrix.features.size());
    for (const Feature& feature : matrix.features) {
        ordered.push_back(&feature);
    }
    std::sort(ordered.begin(), ordered.end(),
              [](const Feature* lhs, const Feature* rhs) {
                  return lhs->id < rhs->id;
              });

    for (const Feature* feature : ordered) {
        output.append("F\t");
        output.append(hexBytes(feature->id));
        output.push_back('\t');
        output.append(hexBytes(feature->name));
        for (const Status status : feature->statuses) {
            output.push_back('\t');
            output.append(statusName(status));
        }
        output.push_back('\n');
    }

    setError(error, {});
    return output;
}

bool decode(std::string_view text, Matrix& out, std::string* error) {
    const auto lines = splitLines(text);
    if (lines.size() < 1U || lines[0] != kHeader) {
        setError(error, "invalid parity matrix header");
        return false;
    }
    if (lines.size() < 1U + kPlatformCount) {
        setError(error, "parity matrix is missing platform records");
        return false;
    }

    Matrix parsed;
    for (std::size_t i = 0; i < kPlatformCount; ++i) {
        const auto fields = split(lines[i + 1U], '\t');
        if (fields.size() != 3U || fields[0] != "P" ||
            fields[1] != platformName(kPlatforms[i])) {
            setError(error, "invalid or out-of-order platform record");
            return false;
        }

        if (!parseHexFlags(fields[2], parsed.capabilities[i])) {
            setError(error, "invalid platform capability flags");
            return false;
        }
    }

    for (std::size_t lineIndex = 1U + kPlatformCount;
         lineIndex < lines.size(); ++lineIndex) {
        const auto fields = split(lines[lineIndex], '\t');
        if (fields.size() != 3U + kPlatformCount || fields[0] != "F") {
            setError(error, "invalid feature record");
            return false;
        }

        Feature feature;
        if (!decodeHexBytes(fields[1], feature.id) ||
            !decodeHexBytes(fields[2], feature.name)) {
            setError(error, "invalid feature text encoding");
            return false;
        }

        for (std::size_t i = 0; i < kPlatformCount; ++i) {
            if (!parseStatus(fields[i + 3U], feature.statuses[i])) {
                setError(error, "invalid feature status");
                return false;
            }
        }
        parsed.features.push_back(std::move(feature));
    }

    if (!validate(parsed, error)) {
        return false;
    }

    out = std::move(parsed);
    setError(error, {});
    return true;
}

} // namespace lumen::parity

#include "lumen/renexp/renexp.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <limits>
#include <map>
#include <string>
#include <system_error>
#include <type_traits>
#include <utility>

namespace lumen::renexp {
namespace {

ValidationResult invalid(std::string message) {
    return {false, std::move(message)};
}

bool isKnownFormat(ExportFormat format) noexcept {
    return !formatExtension(format).empty();
}

bool validTemplate(std::string_view value, std::string& error) {
    if (value.empty()) {
        error = "filename template must not be empty";
        return false;
    }

    for (std::size_t i = 0; i < value.size();) {
        if (value[i] == '}') {
            error = "unexpected closing brace in filename template";
            return false;
        }
        if (value[i] != '{') {
            ++i;
            continue;
        }

        const std::size_t close = value.find('}', i + 1);
        if (close == std::string_view::npos) {
            error = "unclosed token in filename template";
            return false;
        }
        const std::string_view token = value.substr(i + 1, close - i - 1);
        if (token != "project" && token != "frame" && token != "frame:04" &&
            token != "ext") {
            error = "unsupported filename template token";
            return false;
        }
        i = close + 1;
    }
    return true;
}

std::string paddedFrame(std::int64_t frame) {
    const std::string raw = std::to_string(frame);
    const bool negative = !raw.empty() && raw.front() == '-';
    const std::size_t digits = raw.size() - (negative ? 1U : 0U);
    if (digits >= 4U) {
        return raw;
    }

    std::string result;
    if (negative) {
        result.push_back('-');
    }
    result.append(4U - digits, '0');
    result.append(raw, negative ? 1U : 0U, std::string::npos);
    return result;
}

std::uint64_t frameCount(const VideoSequenceSpec& sequence) noexcept {
    const auto start = static_cast<std::uint64_t>(sequence.startFrame);
    const auto end = static_cast<std::uint64_t>(sequence.endFrame);
    return (end - start) + 1U;
}

std::uint64_t unitCount(const ExportJobSpec& spec) noexcept {
    if (const auto* sequence = std::get_if<VideoSequenceSpec>(&spec.details)) {
        return frameCount(*sequence);
    }
    return 1U;
}

std::string jsonEscape(std::string_view value) {
    static constexpr char hex[] = "0123456789abcdef";
    std::string result;
    result.push_back('"');
    for (const char character : value) {
        const auto byte = static_cast<unsigned char>(character);
        switch (byte) {
        case '"':
            result.append("\\\"");
            break;
        case '\\':
            result.append("\\\\");
            break;
        case '\b':
            result.append("\\b");
            break;
        case '\f':
            result.append("\\f");
            break;
        case '\n':
            result.append("\\n");
            break;
        case '\r':
            result.append("\\r");
            break;
        case '\t':
            result.append("\\t");
            break;
        default:
            if (byte < 0x20U) {
                result.append("\\u00");
                result.push_back(hex[(byte >> 4U) & 0x0fU]);
                result.push_back(hex[byte & 0x0fU]);
            } else {
                result.push_back(character);
            }
            break;
        }
    }
    result.push_back('"');
    return result;
}

void appendUtf8(std::string& output, std::uint32_t codePoint) {
    if (codePoint <= 0x7fU) {
        output.push_back(static_cast<char>(codePoint));
    } else if (codePoint <= 0x7ffU) {
        output.push_back(static_cast<char>(0xc0U | (codePoint >> 6U)));
        output.push_back(static_cast<char>(0x80U | (codePoint & 0x3fU)));
    } else if (codePoint <= 0xffffU) {
        output.push_back(static_cast<char>(0xe0U | (codePoint >> 12U)));
        output.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3fU)));
        output.push_back(static_cast<char>(0x80U | (codePoint & 0x3fU)));
    } else {
        output.push_back(static_cast<char>(0xf0U | (codePoint >> 18U)));
        output.push_back(static_cast<char>(0x80U | ((codePoint >> 12U) & 0x3fU)));
        output.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3fU)));
        output.push_back(static_cast<char>(0x80U | (codePoint & 0x3fU)));
    }
}

struct JsonScalar {
    bool isString{false};
    std::string stringValue;
    std::int64_t numberValue{0};
};

class FlatJsonParser {
public:
    explicit FlatJsonParser(std::string_view input) : input_(input) {}

    bool parse(std::map<std::string, JsonScalar>& fields, std::string& error) {
        skipWhitespace();
        if (!consume('{')) {
            error = "expected JSON object";
            return false;
        }

        skipWhitespace();
        if (consume('}')) {
            skipWhitespace();
            if (position_ != input_.size()) {
                error = "trailing data after JSON object";
                return false;
            }
            return true;
        }

        for (;;) {
            skipWhitespace();
            std::string key;
            if (!readString(key)) {
                error = error_.empty() ? "expected JSON object key" : error_;
                return false;
            }
            skipWhitespace();
            if (!consume(':')) {
                error = "expected colon after JSON object key";
                return false;
            }
            skipWhitespace();

            JsonScalar value;
            if (!readScalar(value)) {
                error = error_.empty() ? "expected JSON string or integer" : error_;
                return false;
            }
            if (!fields.emplace(std::move(key), std::move(value)).second) {
                error = "duplicate JSON object key";
                return false;
            }

            skipWhitespace();
            if (consume('}')) {
                break;
            }
            if (!consume(',')) {
                error = "expected comma or closing brace";
                return false;
            }
        }

        skipWhitespace();
        if (position_ != input_.size()) {
            error = "trailing data after JSON object";
            return false;
        }
        return true;
    }

private:
    bool consume(char expected) {
        if (position_ < input_.size() && input_[position_] == expected) {
            ++position_;
            return true;
        }
        return false;
    }

    void skipWhitespace() {
        while (position_ < input_.size()) {
            const char character = input_[position_];
            if (character != ' ' && character != '\t' && character != '\r' &&
                character != '\n') {
                break;
            }
            ++position_;
        }
    }

    bool readHexQuad(std::uint32_t& value) {
        if (input_.size() - position_ < 4U) {
            error_ = "incomplete Unicode escape";
            return false;
        }
        value = 0U;
        for (unsigned int i = 0; i < 4U; ++i) {
            const char character = input_[position_++];
            unsigned int digit = 0U;
            if (character >= '0' && character <= '9') {
                digit = static_cast<unsigned int>(character - '0');
            } else if (character >= 'a' && character <= 'f') {
                digit = static_cast<unsigned int>(character - 'a') + 10U;
            } else if (character >= 'A' && character <= 'F') {
                digit = static_cast<unsigned int>(character - 'A') + 10U;
            } else {
                error_ = "invalid Unicode escape";
                return false;
            }
            value = (value << 4U) | digit;
        }
        return true;
    }

    bool readString(std::string& output) {
        if (!consume('"')) {
            return false;
        }

        while (position_ < input_.size()) {
            const unsigned char byte =
                static_cast<unsigned char>(input_[position_++]);
            if (byte == static_cast<unsigned char>('"')) {
                return true;
            }
            if (byte < 0x20U) {
                error_ = "unescaped control character in JSON string";
                return false;
            }
            if (byte != static_cast<unsigned char>('\\')) {
                output.push_back(static_cast<char>(byte));
                continue;
            }
            if (position_ >= input_.size()) {
                error_ = "incomplete JSON escape";
                return false;
            }

            const char escaped = input_[position_++];
            switch (escaped) {
            case '"':
            case '\\':
            case '/':
                output.push_back(escaped);
                break;
            case 'b':
                output.push_back('\b');
                break;
            case 'f':
                output.push_back('\f');
                break;
            case 'n':
                output.push_back('\n');
                break;
            case 'r':
                output.push_back('\r');
                break;
            case 't':
                output.push_back('\t');
                break;
            case 'u': {
                std::uint32_t codePoint = 0U;
                if (!readHexQuad(codePoint)) {
                    return false;
                }
                if (codePoint >= 0xd800U && codePoint <= 0xdbffU) {
                    if (input_.size() - position_ < 2U ||
                        input_[position_] != '\\' ||
                        input_[position_ + 1U] != 'u') {
                        error_ = "missing low surrogate in Unicode escape";
                        return false;
                    }
                    position_ += 2U;
                    std::uint32_t low = 0U;
                    if (!readHexQuad(low)) {
                        return false;
                    }
                    if (low < 0xdc00U || low > 0xdfffU) {
                        error_ = "invalid low surrogate in Unicode escape";
                        return false;
                    }
                    codePoint = 0x10000U + ((codePoint - 0xd800U) << 10U) +
                                (low - 0xdc00U);
                } else if (codePoint >= 0xdc00U && codePoint <= 0xdfffU) {
                    error_ = "unexpected low surrogate in Unicode escape";
                    return false;
                }
                appendUtf8(output, codePoint);
                break;
            }
            default:
                error_ = "invalid JSON escape";
                return false;
            }
        }

        error_ = "unterminated JSON string";
        return false;
    }

    bool readScalar(JsonScalar& value) {
        if (position_ < input_.size() && input_[position_] == '"') {
            value.isString = true;
            return readString(value.stringValue);
        }

        const std::size_t start = position_;
        if (position_ < input_.size() && input_[position_] == '-') {
            ++position_;
        }
        if (position_ >= input_.size()) {
            error_ = "incomplete JSON integer";
            return false;
        }

        if (input_[position_] == '0') {
            ++position_;
            if (position_ < input_.size() && std::isdigit(
                    static_cast<unsigned char>(input_[position_])) != 0) {
                error_ = "leading zero in JSON integer";
                return false;
            }
        } else {
            if (input_[position_] < '1' || input_[position_] > '9') {
                error_ = "invalid JSON integer";
                return false;
            }
            while (position_ < input_.size() &&
                   input_[position_] >= '0' && input_[position_] <= '9') {
                ++position_;
            }
        }

        const char* begin = input_.data() + start;
        const char* end = input_.data() + position_;
        const auto parsed = std::from_chars(begin, end, value.numberValue);
        if (parsed.ec != std::errc{} || parsed.ptr != end) {
            error_ = "JSON integer is out of range";
            return false;
        }
        return true;
    }

    std::string_view input_;
    std::size_t position_{0};
    std::string error_;
};

bool getStringField(
    const std::map<std::string, JsonScalar>& fields,
    const std::string& name,
    std::string& value) {
    const auto found = fields.find(name);
    if (found == fields.end() || !found->second.isString) {
        return false;
    }
    value = found->second.stringValue;
    return true;
}

bool getNumberField(
    const std::map<std::string, JsonScalar>& fields,
    const std::string& name,
    std::int64_t& value) {
    const auto found = fields.find(name);
    if (found == fields.end() || found->second.isString) {
        return false;
    }
    value = found->second.numberValue;
    return true;
}

} // namespace

std::string_view formatName(ExportFormat format) noexcept {
    switch (format) {
    case ExportFormat::Png:
        return "png";
    case ExportFormat::Jpeg:
        return "jpeg";
    case ExportFormat::Webp:
        return "webp";
    case ExportFormat::Exr:
        return "exr";
    }
    return {};
}

std::string_view formatExtension(ExportFormat format) noexcept {
    switch (format) {
    case ExportFormat::Png:
        return "png";
    case ExportFormat::Jpeg:
        return "jpg";
    case ExportFormat::Webp:
        return "webp";
    case ExportFormat::Exr:
        return "exr";
    }
    return {};
}

bool parseFormat(std::string_view name, ExportFormat& format) noexcept {
    if (name == "png") {
        format = ExportFormat::Png;
    } else if (name == "jpeg") {
        format = ExportFormat::Jpeg;
    } else if (name == "webp") {
        format = ExportFormat::Webp;
    } else if (name == "exr") {
        format = ExportFormat::Exr;
    } else {
        return false;
    }
    return true;
}

std::string_view jobStatusName(JobStatus status) noexcept {
    switch (status) {
    case JobStatus::Queued:
        return "queued";
    case JobStatus::Running:
        return "running";
    case JobStatus::CancelRequested:
        return "cancel_requested";
    case JobStatus::Completed:
        return "completed";
    case JobStatus::Cancelled:
        return "cancelled";
    case JobStatus::Failed:
        return "failed";
    }
    return {};
}

ValidationResult validate(const ExportSettings& settings) {
    if (settings.resolution.width == 0U || settings.resolution.height == 0U) {
        return invalid("resolution dimensions must be greater than zero");
    }
    if (!isKnownFormat(settings.format)) {
        return invalid("unsupported export format");
    }
    if (settings.quality < 0 || settings.quality > 100) {
        return invalid("quality must be between 0 and 100");
    }

    std::string error;
    if (!validTemplate(settings.filenameTemplate, error)) {
        return invalid(std::move(error));
    }
    return {true, {}};
}

ValidationResult validate(const ExportJobSpec& spec) {
    const ValidationResult settingsResult = std::visit(
        [](const auto& details) { return validate(details.settings); },
        spec.details);
    if (!settingsResult) {
        return settingsResult;
    }

    if (const auto* sequence = std::get_if<VideoSequenceSpec>(&spec.details)) {
        if (sequence->startFrame > sequence->endFrame) {
            return invalid("sequence start frame must not exceed end frame");
        }
        if (sequence->fpsNumerator == 0U || sequence->fpsDenominator == 0U) {
            return invalid("sequence frame rate numerator and denominator must be positive");
        }
        const auto start = static_cast<std::uint64_t>(sequence->startFrame);
        const auto end = static_cast<std::uint64_t>(sequence->endFrame);
        if ((end - start) == std::numeric_limits<std::uint64_t>::max()) {
            return invalid("sequence frame count exceeds the supported range");
        }
    }
    return {true, {}};
}

ValidationResult validate(const ExportPreset& preset) {
    if (preset.name.empty()) {
        return invalid("preset name must not be empty");
    }
    const ValidationResult settingsResult = validate(preset.settings);
    if (!settingsResult) {
        return settingsResult;
    }
    if (preset.fpsNumerator == 0U || preset.fpsDenominator == 0U) {
        return invalid("preset frame rate numerator and denominator must be positive");
    }
    return {true, {}};
}

TemplateResult renderFilenameTemplate(
    std::string_view filenameTemplate,
    std::string_view project,
    std::int64_t frame,
    ExportFormat format) {
    std::string error;
    if (!validTemplate(filenameTemplate, error)) {
        return {false, {}, std::move(error)};
    }
    const std::string_view extension = formatExtension(format);
    if (extension.empty()) {
        return {false, {}, "unsupported export format"};
    }

    std::string result;
    for (std::size_t i = 0; i < filenameTemplate.size();) {
        if (filenameTemplate[i] != '{') {
            result.push_back(filenameTemplate[i]);
            ++i;
            continue;
        }

        const std::size_t close = filenameTemplate.find('}', i + 1);
        const std::string_view token =
            filenameTemplate.substr(i + 1, close - i - 1);
        if (token == "project") {
            result.append(project);
        } else if (token == "frame") {
            result.append(std::to_string(frame));
        } else if (token == "frame:04") {
            result.append(paddedFrame(frame));
        } else {
            result.append(extension);
        }
        i = close + 1;
    }
    return {true, std::move(result), {}};
}

PresetEncodeResult encodePreset(const ExportPreset& preset) {
    const ValidationResult result = validate(preset);
    if (!result) {
        return {false, {}, result.error};
    }

    std::string data;
    data.reserve(preset.name.size() + preset.settings.filenameTemplate.size() + 192U);
    data.append("{\"version\":1,\"name\":");
    data.append(jsonEscape(preset.name));
    data.append(",\"width\":");
    data.append(std::to_string(preset.settings.resolution.width));
    data.append(",\"height\":");
    data.append(std::to_string(preset.settings.resolution.height));
    data.append(",\"format\":");
    data.append(jsonEscape(formatName(preset.settings.format)));
    data.append(",\"quality\":");
    data.append(std::to_string(preset.settings.quality));
    data.append(",\"filenameTemplate\":");
    data.append(jsonEscape(preset.settings.filenameTemplate));
    data.append(",\"fpsNumerator\":");
    data.append(std::to_string(preset.fpsNumerator));
    data.append(",\"fpsDenominator\":");
    data.append(std::to_string(preset.fpsDenominator));
    data.push_back('}');
    return {true, std::move(data), {}};
}

PresetDecodeResult decodePreset(std::string_view data) {
    std::map<std::string, JsonScalar> fields;
    std::string error;
    FlatJsonParser parser(data);
    if (!parser.parse(fields, error)) {
        return {false, {}, std::move(error)};
    }
    if (fields.size() != 9U) {
        return {false, {}, "preset has missing or unsupported fields"};
    }

    std::int64_t version = 0;
    std::int64_t width = 0;
    std::int64_t height = 0;
    std::int64_t quality = 0;
    std::int64_t fpsNumerator = 0;
    std::int64_t fpsDenominator = 0;
    std::string name;
    std::string formatText;
    std::string filenameTemplate;
    if (!getNumberField(fields, "version", version) ||
        !getStringField(fields, "name", name) ||
        !getNumberField(fields, "width", width) ||
        !getNumberField(fields, "height", height) ||
        !getStringField(fields, "format", formatText) ||
        !getNumberField(fields, "quality", quality) ||
        !getStringField(fields, "filenameTemplate", filenameTemplate) ||
        !getNumberField(fields, "fpsNumerator", fpsNumerator) ||
        !getNumberField(fields, "fpsDenominator", fpsDenominator)) {
        return {false, {}, "preset fields have missing or incorrect types"};
    }
    if (version != 1) {
        return {false, {}, "unsupported preset version"};
    }
    if (width <= 0 ||
        static_cast<std::uint64_t>(width) >
            std::numeric_limits<std::uint32_t>::max() ||
        height <= 0 ||
        static_cast<std::uint64_t>(height) >
            std::numeric_limits<std::uint32_t>::max() ||
        quality < 0 || quality > 100 || fpsNumerator <= 0 ||
        static_cast<std::uint64_t>(fpsNumerator) >
            std::numeric_limits<std::uint32_t>::max() ||
        fpsDenominator <= 0 ||
        static_cast<std::uint64_t>(fpsDenominator) >
            std::numeric_limits<std::uint32_t>::max()) {
        return {false, {}, "preset numeric value is out of range"};
    }

    ExportFormat format = ExportFormat::Png;
    if (!parseFormat(formatText, format)) {
        return {false, {}, "unsupported preset format"};
    }

    ExportPreset preset;
    preset.name = std::move(name);
    preset.settings.resolution.width = static_cast<std::uint32_t>(width);
    preset.settings.resolution.height = static_cast<std::uint32_t>(height);
    preset.settings.format = format;
    preset.settings.quality = static_cast<int>(quality);
    preset.settings.filenameTemplate = std::move(filenameTemplate);
    preset.fpsNumerator = static_cast<std::uint32_t>(fpsNumerator);
    preset.fpsDenominator = static_cast<std::uint32_t>(fpsDenominator);

    const ValidationResult validation = validate(preset);
    if (!validation) {
        return {false, {}, validation.error};
    }
    return {true, std::move(preset), {}};
}

double ExportJob::progressFraction() const noexcept {
    if (totalUnits == 0U) {
        return 0.0;
    }
    return static_cast<double>(completedUnits) / static_cast<double>(totalUnits);
}

QueueResult ExportQueue::enqueue(ExportJobSpec spec) {
    if (spec.id.empty()) {
        return {false, "job id must not be empty"};
    }
    if (find(spec.id) != nullptr) {
        return {false, "job id must be unique"};
    }
    const ValidationResult validation = validate(spec);
    if (!validation) {
        return {false, validation.error};
    }

    const std::uint64_t total = unitCount(spec);
    jobs_.push_back(
        ExportJob{std::move(spec), JobStatus::Queued, 0U, total, {}});
    return {true, {}};
}

bool ExportQueue::startNext(std::string* startedJobId) {
    const auto active = std::find_if(
        jobs_.begin(), jobs_.end(), [](const ExportJob& job) {
            return job.status == JobStatus::Running ||
                   job.status == JobStatus::CancelRequested;
        });
    if (active != jobs_.end()) {
        return false;
    }

    const auto queued = std::find_if(
        jobs_.begin(), jobs_.end(), [](const ExportJob& job) {
            return job.status == JobStatus::Queued;
        });
    if (queued == jobs_.end()) {
        return false;
    }

    queued->status = JobStatus::Running;
    if (startedJobId != nullptr) {
        *startedJobId = queued->spec.id;
    }
    return true;
}

QueueResult ExportQueue::updateProgress(
    std::string_view jobId,
    std::uint64_t completedUnits) {
    const auto found = std::find_if(
        jobs_.begin(), jobs_.end(), [jobId](const ExportJob& job) {
            return job.spec.id == jobId;
        });
    if (found == jobs_.end()) {
        return {false, "unknown job id"};
    }
    if (found->status != JobStatus::Running) {
        return {false, "progress can only be updated for a running job"};
    }
    if (completedUnits < found->completedUnits) {
        return {false, "progress must be monotonic"};
    }
    if (completedUnits > found->totalUnits) {
        return {false, "progress cannot exceed the job unit count"};
    }

    found->completedUnits = completedUnits;
    if (completedUnits == found->totalUnits) {
        found->status = JobStatus::Completed;
    }
    return {true, {}};
}

QueueResult ExportQueue::requestCancel(std::string_view jobId) {
    const auto found = std::find_if(
        jobs_.begin(), jobs_.end(), [jobId](const ExportJob& job) {
            return job.spec.id == jobId;
        });
    if (found == jobs_.end()) {
        return {false, "unknown job id"};
    }
    if (found->status == JobStatus::Queued) {
        found->status = JobStatus::Cancelled;
        return {true, {}};
    }
    if (found->status == JobStatus::Running) {
        found->status = JobStatus::CancelRequested;
        return {true, {}};
    }
    return {false, "job cannot be cancelled in its current state"};
}

QueueResult ExportQueue::acknowledgeCancel(std::string_view jobId) {
    const auto found = std::find_if(
        jobs_.begin(), jobs_.end(), [jobId](const ExportJob& job) {
            return job.spec.id == jobId;
        });
    if (found == jobs_.end()) {
        return {false, "unknown job id"};
    }
    if (found->status != JobStatus::CancelRequested) {
        return {false, "job has no pending cancellation request"};
    }
    found->status = JobStatus::Cancelled;
    return {true, {}};
}

QueueResult ExportQueue::markFailed(
    std::string_view jobId,
    std::string reason) {
    const auto found = std::find_if(
        jobs_.begin(), jobs_.end(), [jobId](const ExportJob& job) {
            return job.spec.id == jobId;
        });
    if (found == jobs_.end()) {
        return {false, "unknown job id"};
    }
    if (found->status != JobStatus::Running) {
        return {false, "only a running job can be marked failed"};
    }
    found->status = JobStatus::Failed;
    found->error = std::move(reason);
    return {true, {}};
}

const std::vector<ExportJob>& ExportQueue::jobs() const noexcept {
    return jobs_;
}

const ExportJob* ExportQueue::find(std::string_view jobId) const noexcept {
    const auto found = std::find_if(
        jobs_.begin(), jobs_.end(), [jobId](const ExportJob& job) {
            return job.spec.id == jobId;
        });
    return found == jobs_.end() ? nullptr : &*found;
}

} // namespace lumen::renexp

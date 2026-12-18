#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace lumen::renexp {

enum class ExportFormat {
    Png,
    Jpeg,
    Webp,
    Exr
};

enum class JobStatus {
    Queued,
    Running,
    CancelRequested,
    Completed,
    Cancelled,
    Failed
};

struct Resolution {
    std::uint32_t width{1920};
    std::uint32_t height{1080};
};

struct ExportSettings {
    Resolution resolution{};
    ExportFormat format{ExportFormat::Png};
    int quality{90};
    std::string filenameTemplate{"{project}_{frame:04}"};
};

struct StillImageSpec {
    ExportSettings settings{};
    std::int64_t frame{0};
};

// A video sequence describes frame files and their timeline rate. It does not
// describe a video container or claim that rendering or encoding has occurred.
struct VideoSequenceSpec {
    ExportSettings settings{};
    std::int64_t startFrame{0};
    std::int64_t endFrame{0};
    std::uint32_t fpsNumerator{30};
    std::uint32_t fpsDenominator{1};
};

struct ExportJobSpec {
    std::string id;
    std::variant<StillImageSpec, VideoSequenceSpec> details;
};

struct ExportPreset {
    std::string name;
    ExportSettings settings{};
    std::uint32_t fpsNumerator{30};
    std::uint32_t fpsDenominator{1};
};

struct ValidationResult {
    bool ok{false};
    std::string error;

    explicit operator bool() const noexcept { return ok; }
};

struct TemplateResult {
    bool ok{false};
    std::string value;
    std::string error;
};

struct PresetEncodeResult {
    bool ok{false};
    std::string data;
    std::string error;
};

struct PresetDecodeResult {
    bool ok{false};
    ExportPreset preset{};
    std::string error;
};

struct QueueResult {
    bool ok{false};
    std::string error;
};

struct ExportJob {
    ExportJobSpec spec;
    JobStatus status{JobStatus::Queued};
    std::uint64_t completedUnits{0};
    std::uint64_t totalUnits{0};
    std::string error;

    double progressFraction() const noexcept;
};

std::string_view formatName(ExportFormat format) noexcept;
std::string_view formatExtension(ExportFormat format) noexcept;
bool parseFormat(std::string_view name, ExportFormat& format) noexcept;
std::string_view jobStatusName(JobStatus status) noexcept;

ValidationResult validate(const ExportSettings& settings);
ValidationResult validate(const ExportJobSpec& spec);
ValidationResult validate(const ExportPreset& preset);

TemplateResult renderFilenameTemplate(
    std::string_view filenameTemplate,
    std::string_view project,
    std::int64_t frame,
    ExportFormat format);

// Presets use a stable, versioned JSON representation with fields in a fixed
// order. The codec has no third-party dependencies.
PresetEncodeResult encodePreset(const ExportPreset& preset);
PresetDecodeResult decodePreset(std::string_view data);

class ExportQueue {
public:
    QueueResult enqueue(ExportJobSpec spec);
    bool startNext(std::string* startedJobId = nullptr);
    QueueResult updateProgress(std::string_view jobId, std::uint64_t completedUnits);
    QueueResult requestCancel(std::string_view jobId);
    QueueResult acknowledgeCancel(std::string_view jobId);
    QueueResult markFailed(std::string_view jobId, std::string reason);

    const std::vector<ExportJob>& jobs() const noexcept;
    const ExportJob* find(std::string_view jobId) const noexcept;

private:
    std::vector<ExportJob> jobs_;
};

} // namespace lumen::renexp

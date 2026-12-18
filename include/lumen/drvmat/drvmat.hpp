#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::drvmat {

enum class AdapterClass : std::uint8_t {
    EnttecOpen = 0,
    EnttecPro,
    EnttecProMk2,
    Ftdi,
    Udmx,
    GenericSerial,
    ArtNet,
    Sacn,
    Rdm,
    VirtualDemo
};

enum class OperatingSystem : std::uint8_t {
    Windows = 0,
    MacOS,
    Linux
};

enum class DriverModel : std::uint8_t {
    BuiltIn = 0,
    Vendor,
    None
};

enum class Language : std::uint8_t {
    Italian = 0,
    English
};

inline constexpr std::size_t adapter_class_count() noexcept {
    return 10;
}

inline constexpr std::size_t operating_system_count() noexcept {
    return 3;
}

struct MatrixEntry {
    AdapterClass adapter{};
    OperatingSystem operating_system{};
    DriverModel driver_model{};
    std::string firmware_note_key;
    std::string firmware_it;
    std::string firmware_en;

    bool operator==(const MatrixEntry&) const = default;
};

using Matrix = std::vector<MatrixEntry>;

enum class LookupStatus : std::uint8_t {
    GuidanceAvailable = 0,
    UnknownAdapter,
    UnknownOperatingSystem,
    MissingEntry
};

struct CompatibilityResult {
    LookupStatus status{LookupStatus::MissingEntry};
    const MatrixEntry* entry{nullptr};

    explicit operator bool() const noexcept {
        return status == LookupStatus::GuidanceAvailable && entry != nullptr;
    }
};

struct CoverageAudit {
    std::size_t expected_cells{adapter_class_count() * operating_system_count()};
    std::size_t present_cells{0};
    std::size_t missing_cells{0};
    std::size_t duplicate_cells{0};
    std::size_t invalid_entries{0};
    std::size_t incomplete_guidance_entries{0};

    bool complete() const noexcept;
};

std::string_view to_string(AdapterClass value) noexcept;
std::string_view to_string(OperatingSystem value) noexcept;
std::string_view to_string(DriverModel value) noexcept;

std::optional<AdapterClass> adapter_class_from_string(std::string_view value) noexcept;
std::optional<OperatingSystem> operating_system_from_string(
    std::string_view value) noexcept;
std::optional<DriverModel> driver_model_from_string(std::string_view value) noexcept;

Matrix make_default_matrix();
CoverageAudit audit_coverage(const Matrix& matrix) noexcept;

CompatibilityResult lookup_compatibility(
    const Matrix& matrix,
    AdapterClass adapter,
    OperatingSystem operating_system) noexcept;

std::string_view driver_model_guidance(
    DriverModel model,
    Language language) noexcept;

std::string_view firmware_note(
    const MatrixEntry& entry,
    Language language) noexcept;

std::string_view unknown_device_fallback(Language language) noexcept;

std::optional<std::string> encode_matrix(const Matrix& matrix);
std::optional<Matrix> decode_matrix(std::string_view encoded);

} // namespace lumen::drvmat

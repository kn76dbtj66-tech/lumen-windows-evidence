#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lumen::stagerobust {

inline constexpr std::uint16_t kFormatVersion = 1;
inline constexpr std::size_t kNoIndex = std::numeric_limits<std::size_t>::max();

enum class ErrorCode {
    none,
    invalid_profile,
    unsupported_version,
    truncated,
    trailing_data,
    bad_magic,
    checksum_mismatch,
    invalid_flags,
    limit_exceeded,
    too_many_nodes,
    too_many_links,
    invalid_id,
    duplicate_id,
    empty_name,
    name_too_long,
    invalid_name_character,
    non_finite_coordinate,
    coordinate_out_of_range,
    missing_endpoint,
    ambiguous_reference,
    self_link,
    duplicate_link
};

enum class CoordinateField { none, x, y, z };

struct Error {
    ErrorCode code{ErrorCode::none};
    std::size_t offset{kNoIndex};
    std::size_t index{kNoIndex};
};

struct Diagnostic {
    ErrorCode code{ErrorCode::none};
    std::size_t index{kNoIndex};
    CoordinateField field{CoordinateField::none};
    std::uint32_t subject_id{0};
};

struct Limits {
    std::uint32_t max_nodes{512};
    std::uint32_t max_links{2048};
    std::uint32_t max_name_bytes{64};
    double max_abs_coordinate{100000.0};
};

struct CodecProfile {
    std::uint16_t format_version{kFormatVersion};
    Limits limits{};
    std::size_t max_encoded_bytes{1024U * 1024U};
};

struct StageNode {
    std::uint32_t id{0};
    std::string name;
    double x{0.0};
    double y{0.0};
    double z{0.0};
    bool enabled{true};

    bool operator==(const StageNode&) const = default;
};

struct StageLink {
    std::uint32_t from_id{0};
    std::uint32_t to_id{0};

    bool operator==(const StageLink&) const = default;
};

struct StageScene {
    std::uint16_t format_version{kFormatVersion};
    std::vector<StageNode> nodes;
    std::vector<StageLink> links;

    bool operator==(const StageScene&) const = default;
};

template <typename T>
struct Result {
    std::optional<T> value;
    Error error{};

    [[nodiscard]] bool ok() const noexcept {
        return value.has_value() && error.code == ErrorCode::none;
    }
};

enum class RecoveryAction { dropped_node, dropped_link, clamped_coordinate };

struct RecoveryEvent {
    RecoveryAction action{RecoveryAction::dropped_node};
    ErrorCode reason{ErrorCode::none};
    std::size_t index{kNoIndex};
    CoordinateField field{CoordinateField::none};
    std::uint32_t subject_id{0};
};

struct RecoveryPolicy {
    bool clamp_finite_coordinates{true};
};

struct RecoveryResult {
    StageScene scene;
    std::vector<RecoveryEvent> events;
};

[[nodiscard]] Error validate_profile(const CodecProfile& profile);
[[nodiscard]] std::vector<Diagnostic> validate(
    const StageScene& scene, const Limits& limits = Limits{});
[[nodiscard]] Result<std::vector<std::uint8_t>> encode(
    const StageScene& scene, const CodecProfile& profile = CodecProfile{});
[[nodiscard]] Result<StageScene> decode(
    std::span<const std::uint8_t> bytes,
    const CodecProfile& profile = CodecProfile{});
[[nodiscard]] Result<RecoveryResult> recover(
    const StageScene& scene,
    const CodecProfile& profile = CodecProfile{},
    const RecoveryPolicy& policy = RecoveryPolicy{});

}  // namespace lumen::stagerobust

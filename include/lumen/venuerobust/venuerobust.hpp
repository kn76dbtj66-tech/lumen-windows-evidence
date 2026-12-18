#pragma once

#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::venuerobust {

inline constexpr std::size_t no_object_index =
    std::numeric_limits<std::size_t>::max();

struct Vec3 {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct Bounds {
    Vec3 min;
    Vec3 max;
};

enum class LengthUnit : std::uint8_t {
    Meter = 1,
    Foot = 2
};

enum class ObjectKind : std::uint8_t {
    Fixture = 1,
    Prop = 2,
    Surface = 3,
    Camera = 4
};

struct Transform {
    Vec3 position;
    Vec3 rotation_degrees;
    Vec3 scale{1.0, 1.0, 1.0};
};

struct VenueObject {
    std::uint64_t id = 0;
    ObjectKind kind = ObjectKind::Fixture;
    std::string name;
    Transform transform;
    Vec3 dimensions{1.0, 1.0, 1.0};
    bool enabled = true;
};

struct VenueScene {
    std::string name;
    LengthUnit unit = LengthUnit::Meter;
    Vec3 origin;
    std::optional<Bounds> bounds;
    std::vector<VenueObject> objects;
};

enum class ErrorCode {
    None,
    EmptyInput,
    InputTooLarge,
    BadMagic,
    UnsupportedVersion,
    UnsupportedProfile,
    BadChecksum,
    Truncated,
    InvalidSyntax,
    InvalidNumber,
    InvalidEncoding,
    LimitExceeded,
    InvalidOptions,
    EmptyName,
    InvalidId,
    DuplicateId,
    InvalidKind,
    InvalidUnit,
    NonFiniteValue,
    OutOfRange,
    NonPositiveScale,
    NonPositiveDimensions,
    InvalidBounds,
    OutsideBounds
};

struct Issue {
    ErrorCode code = ErrorCode::None;
    std::string path;
    std::string message;
    std::uint64_t object_id = 0;
    std::size_t object_index = no_object_index;
};

struct ValidationOptions {
    std::size_t max_objects = 100000;
    std::size_t max_name_bytes = 1024;
    double coordinate_limit = 1000000.0;
    bool require_origins_inside_bounds = false;
};

struct ValidationReport {
    std::vector<Issue> issues;

    [[nodiscard]] bool ok() const noexcept;
};

enum class EncodingProfile {
    CanonicalV1
};

enum class RecoveryAction {
    ReplacedNonFinite,
    ClampedCoordinate,
    DroppedObject
};

struct RecoveryEvent {
    RecoveryAction action = RecoveryAction::DroppedObject;
    std::string path;
    std::uint64_t object_id = 0;
    std::size_t object_index = no_object_index;
};

struct RecoveryPolicy {
    bool replace_non_finite = false;
    bool clamp_coordinates = false;
    bool drop_invalid_objects = false;
};

struct DecodeOptions {
    ValidationOptions validation;
    RecoveryPolicy recovery;
    std::size_t max_input_bytes = 16 * 1024 * 1024;
    std::size_t max_line_bytes = 8192;
};

struct EncodeResult {
    bool ok = false;
    std::string bytes;
    std::vector<Issue> issues;
};

struct DecodeResult {
    bool ok = false;
    VenueScene scene;
    std::vector<Issue> issues;
    std::vector<RecoveryEvent> recoveries;
};

[[nodiscard]] std::string_view profile_name(EncodingProfile profile) noexcept;
[[nodiscard]] ValidationReport validate(
    const VenueScene& scene,
    const ValidationOptions& options = {});
[[nodiscard]] EncodeResult encode(
    const VenueScene& scene,
    EncodingProfile profile = EncodingProfile::CanonicalV1,
    const ValidationOptions& options = {});
[[nodiscard]] DecodeResult decode(
    std::string_view bytes,
    EncodingProfile profile = EncodingProfile::CanonicalV1,
    const DecodeOptions& options = {});

}  // namespace lumen::venuerobust

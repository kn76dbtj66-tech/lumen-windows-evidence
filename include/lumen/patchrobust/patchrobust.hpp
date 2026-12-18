#ifndef LUMEN_PATCHROBUST_PATCHROBUST_HPP
#define LUMEN_PATCHROBUST_PATCHROBUST_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::patchrobust {

inline constexpr std::size_t MaxPatchCount = 4096;
inline constexpr std::size_t MaxNameBytes = 64;
inline constexpr std::size_t MaxProfileBytes = 1'048'576;
inline constexpr std::size_t NoIndex = static_cast<std::size_t>(-1);

struct Patch {
    std::uint32_t fixture_id{0};
    std::string name;
    std::uint16_t universe{0};
    std::uint16_t address{0};
    std::uint16_t footprint{0};

    bool operator==(const Patch&) const = default;
};

struct Profile {
    std::vector<Patch> patches;

    bool operator==(const Profile&) const = default;
};

enum class ErrorCode {
    EmptyInput,
    InputTooLarge,
    BadMagic,
    UnsupportedVersion,
    Truncated,
    TrailingData,
    ChecksumMismatch,
    CountLimit,
    InvalidFixtureId,
    DuplicateFixtureId,
    InvalidUniverse,
    AddressOutOfRange,
    FootprintOutOfRange,
    AddressRangeOverflow,
    InvalidName,
    NameTooLong,
    InvalidUtf8,
    ControlCharacter,
    Overlap
};

struct Error {
    ErrorCode code{ErrorCode::EmptyInput};
    std::size_t index{NoIndex};

    bool operator==(const Error&) const = default;
};

const char* error_name(ErrorCode code) noexcept;

struct ValidationReport {
    std::vector<Error> errors;

    bool ok() const noexcept;
};

ValidationReport validate_profile(const Profile& profile);

struct EncodeResult {
    std::vector<std::uint8_t> bytes;
    std::vector<Error> errors;

    bool ok() const noexcept;
};

struct DecodeResult {
    Profile profile;
    std::vector<Error> errors;

    bool ok() const noexcept;
};

// Binary profile v1: "LPRB", version byte, little-endian patch count,
// records, then little-endian CRC-32 of every preceding byte.
EncodeResult encode_profile(const Profile& profile);
DecodeResult decode_profile(const std::vector<std::uint8_t>& bytes);

enum class RecoveryAction {
    Accept,
    Reject,
    Quarantine,
    ManualRepair
};

struct RecoveryDecision {
    RecoveryAction action{RecoveryAction::Accept};
    bool may_use_profile{true};
    bool requires_user_confirmation{false};
};

// Recovery is a recommendation only; it never mutates a profile or raw input.
RecoveryDecision recovery_for(ErrorCode code) noexcept;
RecoveryDecision recovery_for(const std::vector<Error>& errors) noexcept;

}  // namespace lumen::patchrobust

#endif

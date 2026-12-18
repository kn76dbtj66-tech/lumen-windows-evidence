#include "lumen/patchrobust/patchrobust.hpp"

#include <utility>

namespace lumen::patchrobust {
namespace {

constexpr std::uint8_t Magic[] = {'L', 'P', 'R', 'B'};
constexpr std::uint8_t FormatVersion = 1;
constexpr std::size_t HeaderSize = 7;
constexpr std::size_t ChecksumSize = 4;
constexpr std::size_t RecordFixedSize = 11;

Error make_error(ErrorCode code, std::size_t index = NoIndex) {
    return Error{code, index};
}

DecodeResult decode_failure(ErrorCode code, std::size_t index = NoIndex) {
    DecodeResult result;
    result.errors.push_back(make_error(code, index));
    return result;
}

void append_u16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xffU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xffU));
}

void append_u32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xffU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xffU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xffU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 24U) & 0xffU));
}

std::uint16_t read_u16(const std::vector<std::uint8_t>& bytes,
                       std::size_t offset) noexcept {
    const auto low = static_cast<std::uint16_t>(bytes[offset]);
    const auto high = static_cast<std::uint16_t>(bytes[offset + 1]);
    return static_cast<std::uint16_t>(low | static_cast<std::uint16_t>(high << 8U));
}

std::uint32_t read_u32(const std::vector<std::uint8_t>& bytes,
                       std::size_t offset) noexcept {
    return static_cast<std::uint32_t>(bytes[offset]) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 8U) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 3]) << 24U);
}

// CRC-32/ISO-HDLC.
std::uint32_t crc32(const std::vector<std::uint8_t>& bytes,
                    std::size_t length) noexcept {
    std::uint32_t crc = 0xffffffffU;
    for (std::size_t i = 0; i < length; ++i) {
        crc ^= static_cast<std::uint32_t>(bytes[i]);
        for (unsigned bit = 0; bit < 8U; ++bit) {
            if ((crc & 1U) != 0U) {
                crc = (crc >> 1U) ^ 0xedb88320U;
            } else {
                crc >>= 1U;
            }
        }
    }
    return ~crc;
}

enum class NameIssue {
    None,
    InvalidUtf8,
    ControlCharacter
};

NameIssue inspect_name(const std::string& name) noexcept {
    std::size_t offset = 0;
    while (offset < name.size()) {
        const auto first = static_cast<unsigned char>(name[offset]);
        std::uint32_t codepoint = 0;
        std::uint32_t minimum = 0;
        std::size_t continuation_count = 0;

        if (first <= 0x7fU) {
            codepoint = first;
        } else if (first >= 0xc2U && first <= 0xdfU) {
            codepoint = static_cast<std::uint32_t>(first & 0x1fU);
            minimum = 0x80U;
            continuation_count = 1;
        } else if (first >= 0xe0U && first <= 0xefU) {
            codepoint = static_cast<std::uint32_t>(first & 0x0fU);
            minimum = 0x800U;
            continuation_count = 2;
        } else if (first >= 0xf0U && first <= 0xf4U) {
            codepoint = static_cast<std::uint32_t>(first & 0x07U);
            minimum = 0x10000U;
            continuation_count = 3;
        } else {
            return NameIssue::InvalidUtf8;
        }

        if (continuation_count > name.size() - offset - 1) {
            return NameIssue::InvalidUtf8;
        }

        for (std::size_t i = 1; i <= continuation_count; ++i) {
            const auto next = static_cast<unsigned char>(name[offset + i]);
            if ((next & 0xc0U) != 0x80U) {
                return NameIssue::InvalidUtf8;
            }
            codepoint = (codepoint << 6U) |
                        static_cast<std::uint32_t>(next & 0x3fU);
        }

        if (continuation_count != 0 &&
            (codepoint < minimum || codepoint > 0x10ffffU ||
             (codepoint >= 0xd800U && codepoint <= 0xdfffU))) {
            return NameIssue::InvalidUtf8;
        }

        if (codepoint <= 0x1fU ||
            (codepoint >= 0x7fU && codepoint <= 0x9fU)) {
            return NameIssue::ControlCharacter;
        }

        offset += continuation_count + 1;
    }
    return NameIssue::None;
}

bool has_valid_span(const Patch& patch) noexcept {
    if (patch.universe == 0 || patch.address == 0 || patch.address > 512 ||
        patch.footprint == 0 || patch.footprint > 512) {
        return false;
    }
    const auto last = static_cast<std::uint32_t>(patch.address) +
                      static_cast<std::uint32_t>(patch.footprint) - 1U;
    return last <= 512U;
}

int recovery_rank(RecoveryAction action) noexcept {
    switch (action) {
        case RecoveryAction::Accept:
            return 0;
        case RecoveryAction::ManualRepair:
            return 1;
        case RecoveryAction::Quarantine:
            return 2;
        case RecoveryAction::Reject:
            return 3;
    }
    return 3;
}

}  // namespace

const char* error_name(ErrorCode code) noexcept {
    switch (code) {
        case ErrorCode::EmptyInput:
            return "EmptyInput";
        case ErrorCode::InputTooLarge:
            return "InputTooLarge";
        case ErrorCode::BadMagic:
            return "BadMagic";
        case ErrorCode::UnsupportedVersion:
            return "UnsupportedVersion";
        case ErrorCode::Truncated:
            return "Truncated";
        case ErrorCode::TrailingData:
            return "TrailingData";
        case ErrorCode::ChecksumMismatch:
            return "ChecksumMismatch";
        case ErrorCode::CountLimit:
            return "CountLimit";
        case ErrorCode::InvalidFixtureId:
            return "InvalidFixtureId";
        case ErrorCode::DuplicateFixtureId:
            return "DuplicateFixtureId";
        case ErrorCode::InvalidUniverse:
            return "InvalidUniverse";
        case ErrorCode::AddressOutOfRange:
            return "AddressOutOfRange";
        case ErrorCode::FootprintOutOfRange:
            return "FootprintOutOfRange";
        case ErrorCode::AddressRangeOverflow:
            return "AddressRangeOverflow";
        case ErrorCode::InvalidName:
            return "InvalidName";
        case ErrorCode::NameTooLong:
            return "NameTooLong";
        case ErrorCode::InvalidUtf8:
            return "InvalidUtf8";
        case ErrorCode::ControlCharacter:
            return "ControlCharacter";
        case ErrorCode::Overlap:
            return "Overlap";
    }
    return "UnknownError";
}

bool ValidationReport::ok() const noexcept {
    return errors.empty();
}

bool EncodeResult::ok() const noexcept {
    return errors.empty();
}

bool DecodeResult::ok() const noexcept {
    return errors.empty();
}

ValidationReport validate_profile(const Profile& profile) {
    ValidationReport report;
    if (profile.patches.size() > MaxPatchCount) {
        report.errors.push_back(make_error(ErrorCode::CountLimit));
        return report;
    }

    for (std::size_t i = 0; i < profile.patches.size(); ++i) {
        const Patch& patch = profile.patches[i];

        if (patch.fixture_id == 0) {
            report.errors.push_back(make_error(ErrorCode::InvalidFixtureId, i));
        } else {
            for (std::size_t previous = 0; previous < i; ++previous) {
                if (profile.patches[previous].fixture_id == patch.fixture_id) {
                    report.errors.push_back(
                        make_error(ErrorCode::DuplicateFixtureId, i));
                    break;
                }
            }
        }

        if (patch.universe == 0) {
            report.errors.push_back(make_error(ErrorCode::InvalidUniverse, i));
        }
        if (patch.address == 0 || patch.address > 512) {
            report.errors.push_back(make_error(ErrorCode::AddressOutOfRange, i));
        }
        if (patch.footprint == 0 || patch.footprint > 512) {
            report.errors.push_back(make_error(ErrorCode::FootprintOutOfRange, i));
        }
        if (patch.address >= 1 && patch.address <= 512 &&
            patch.footprint >= 1 && patch.footprint <= 512) {
            const auto last = static_cast<std::uint32_t>(patch.address) +
                              static_cast<std::uint32_t>(patch.footprint) - 1U;
            if (last > 512U) {
                report.errors.push_back(
                    make_error(ErrorCode::AddressRangeOverflow, i));
            }
        }

        if (patch.name.empty()) {
            report.errors.push_back(make_error(ErrorCode::InvalidName, i));
        } else if (patch.name.size() > MaxNameBytes) {
            report.errors.push_back(make_error(ErrorCode::NameTooLong, i));
        } else {
            const NameIssue issue = inspect_name(patch.name);
            if (issue == NameIssue::InvalidUtf8) {
                report.errors.push_back(make_error(ErrorCode::InvalidUtf8, i));
            } else if (issue == NameIssue::ControlCharacter) {
                report.errors.push_back(
                    make_error(ErrorCode::ControlCharacter, i));
            }
        }
    }

    for (std::size_t i = 0; i < profile.patches.size(); ++i) {
        const Patch& left = profile.patches[i];
        if (!has_valid_span(left)) {
            continue;
        }
        const auto left_end = static_cast<std::uint32_t>(left.address) +
                              static_cast<std::uint32_t>(left.footprint) - 1U;

        for (std::size_t j = i + 1; j < profile.patches.size(); ++j) {
            const Patch& right = profile.patches[j];
            if (!has_valid_span(right) || left.universe != right.universe) {
                continue;
            }
            const auto right_end = static_cast<std::uint32_t>(right.address) +
                                   static_cast<std::uint32_t>(right.footprint) -
                                   1U;
            if (static_cast<std::uint32_t>(left.address) <= right_end &&
                static_cast<std::uint32_t>(right.address) <= left_end) {
                report.errors.push_back(make_error(ErrorCode::Overlap, j));
            }
        }
    }

    return report;
}

// Coordinator completion (Luna Max output truncated before these functions):
// encode/decode/recovery implemented to the header contract + tests.
EncodeResult encode_profile(const Profile& profile) {
    EncodeResult result;
    const ValidationReport report = validate_profile(profile);
    if (!report.ok()) {
        result.errors = report.errors;
        return result;
    }
    result.bytes.insert(result.bytes.end(), Magic, Magic + 4);
    result.bytes.push_back(FormatVersion);
    append_u16(result.bytes, static_cast<std::uint16_t>(profile.patches.size()));
    for (const Patch& patch : profile.patches) {
        append_u32(result.bytes, patch.fixture_id);
        append_u16(result.bytes, patch.universe);
        append_u16(result.bytes, patch.address);
        append_u16(result.bytes, patch.footprint);
        result.bytes.push_back(static_cast<std::uint8_t>(patch.name.size()));
        result.bytes.insert(result.bytes.end(), patch.name.begin(), patch.name.end());
    }
    append_u32(result.bytes, crc32(result.bytes, result.bytes.size()));
    return result;
}

DecodeResult decode_profile(const std::vector<std::uint8_t>& bytes) {
    if (bytes.empty()) return decode_failure(ErrorCode::EmptyInput);
    if (bytes.size() > MaxProfileBytes) return decode_failure(ErrorCode::InputTooLarge);
    if (bytes.size() < HeaderSize + ChecksumSize) return decode_failure(ErrorCode::Truncated);
    for (std::size_t i = 0; i < 4; ++i) {
        if (bytes[i] != Magic[i]) return decode_failure(ErrorCode::BadMagic);
    }
    if (bytes[4] != FormatVersion) return decode_failure(ErrorCode::UnsupportedVersion);
    const std::uint16_t count = read_u16(bytes, 5);
    if (count > MaxPatchCount) return decode_failure(ErrorCode::CountLimit);
    const std::size_t limit = bytes.size() - ChecksumSize;
    std::size_t offset = HeaderSize;
    Profile profile;
    for (std::uint16_t i = 0; i < count; ++i) {
        if (offset + RecordFixedSize > limit) return decode_failure(ErrorCode::Truncated, i);
        Patch patch;
        patch.fixture_id = read_u32(bytes, offset);
        patch.universe = read_u16(bytes, offset + 4);
        patch.address = read_u16(bytes, offset + 6);
        patch.footprint = read_u16(bytes, offset + 8);
        const std::size_t name_len = bytes[offset + 10];
        offset += RecordFixedSize;
        if (offset + name_len > limit) return decode_failure(ErrorCode::Truncated, i);
        patch.name.assign(reinterpret_cast<const char*>(bytes.data() + offset), name_len);
        offset += name_len;
        profile.patches.push_back(std::move(patch));
    }
    if (offset != limit) return decode_failure(ErrorCode::TrailingData);
    if (read_u32(bytes, limit) != crc32(bytes, limit)) {
        return decode_failure(ErrorCode::ChecksumMismatch);
    }
    const ValidationReport report = validate_profile(profile);
    if (!report.ok()) {
        DecodeResult result;
        result.errors = report.errors;
        return result;
    }
    DecodeResult result;
    result.profile = std::move(profile);
    return result;
}

RecoveryDecision recovery_for(ErrorCode code) noexcept {
    switch (code) {
        case ErrorCode::BadMagic:
        case ErrorCode::UnsupportedVersion:
        case ErrorCode::EmptyInput:
        case ErrorCode::InputTooLarge:
            return {RecoveryAction::Reject, false, false};
        case ErrorCode::ChecksumMismatch:
        case ErrorCode::Truncated:
        case ErrorCode::TrailingData:
            return {RecoveryAction::Quarantine, false, true};
        default:
            return {RecoveryAction::ManualRepair, false, true};
    }
}

RecoveryDecision recovery_for(const std::vector<Error>& errors) noexcept {
    if (errors.empty()) return {RecoveryAction::Accept, true, false};
    RecoveryDecision worst = recovery_for(errors.front().code);
    for (const Error& error : errors) {
        const RecoveryDecision candidate = recovery_for(error.code);
        if (recovery_rank(candidate.action) > recovery_rank(worst.action)) {
            worst = candidate;
        }
    }
    return worst;
}

}  // namespace lumen::patchrobust

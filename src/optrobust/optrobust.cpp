#include "lumen/optrobust/optrobust.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>

namespace lumen::optrobust {
namespace {

static_assert(sizeof(double) == sizeof(std::uint64_t));
static_assert(std::numeric_limits<double>::is_iec559);

constexpr std::array<std::uint8_t, 4> kMagic{'L', 'O', 'R', 'B'};
constexpr std::size_t kHeaderSize = 8;
constexpr std::size_t kEncodedNumbersSize = 7 * sizeof(std::uint64_t);

bool valid_name(const std::string& name) {
    if (name.empty() || name.size() > kMaxNameBytes) {
        return false;
    }

    for (const char raw : name) {
        const auto ch = static_cast<unsigned char>(raw);
        if (ch < 0x20U || ch > 0x7EU) {
            return false;
        }
    }
    return true;
}

void check_number(std::vector<Error>& errors,
                  double value,
                  double minimum,
                  double maximum,
                  const char* field) {
    if (!std::isfinite(value)) {
        errors.push_back({ErrorCode::non_finite, field, kNoOffset});
    } else if (value < minimum || value > maximum) {
        errors.push_back({ErrorCode::out_of_range, field, kNoOffset});
    }
}

double recover_number(double value,
                      double minimum,
                      double maximum,
                      double fallback) {
    if (!std::isfinite(value)) {
        return fallback;
    }
    return std::clamp(value, minimum, maximum);
}

void append_u16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
}

void append_u64(std::vector<std::uint8_t>& bytes, std::uint64_t value) {
    for (unsigned int shift = 0; shift < 64U; shift += 8U) {
        bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

void append_double(std::vector<std::uint8_t>& bytes, double value) {
    append_u64(bytes, std::bit_cast<std::uint64_t>(value));
}

std::uint16_t read_u16(std::span<const std::uint8_t> bytes,
                       std::size_t offset) {
    const auto low = static_cast<std::uint32_t>(bytes[offset]);
    const auto high = static_cast<std::uint32_t>(bytes[offset + 1]);
    return static_cast<std::uint16_t>(low | (high << 8U));
}

std::uint64_t read_u64(std::span<const std::uint8_t> bytes,
                       std::size_t offset) {
    std::uint64_t value = 0;
    for (std::size_t i = 0; i < sizeof(value); ++i) {
        const auto shift = static_cast<unsigned int>(8U * i);
        value |= static_cast<std::uint64_t>(bytes[offset + i]) << shift;
    }
    return value;
}

}  // namespace

std::vector<Error> validate(const Profile& profile) {
    std::vector<Error> errors;

    if (profile.version != kSchemaVersion) {
        errors.push_back(
            {ErrorCode::unsupported_version, "version", kNoOffset});
    }

    if (profile.name.empty()) {
        errors.push_back({ErrorCode::invalid_name, "name", kNoOffset});
    } else if (profile.name.size() > kMaxNameBytes) {
        errors.push_back({ErrorCode::length_limit, "name", kNoOffset});
    } else if (!valid_name(profile.name)) {
        errors.push_back({ErrorCode::invalid_name, "name", kNoOffset});
    }

    check_number(errors, profile.beam.intensity, 0.0, 1.0,
                 "beam.intensity");
    check_number(errors, profile.beam.angle_deg, -180.0, 180.0,
                 "beam.angle_deg");
    check_number(errors, profile.beam.length_m, 0.01, 100.0,
                 "beam.length_m");
    check_number(errors, profile.beam.width_m, 0.001, 50.0,
                 "beam.width_m");

    if (std::isfinite(profile.beam.length_m) &&
        std::isfinite(profile.beam.width_m) &&
        profile.beam.width_m > profile.beam.length_m) {
        errors.push_back(
            {ErrorCode::inconsistent, "beam.width_m", kNoOffset});
    }

    check_number(errors, profile.optics.transmission, 0.0, 1.0,
                 "optics.transmission");
    check_number(errors, profile.optics.focus, 0.0, 1.0, "optics.focus");
    check_number(errors, profile.optics.aperture_mm, 0.1, 500.0,
                 "optics.aperture_mm");

    return errors;
}

RecoveryResult recover(const Profile& profile) {
    RecoveryResult result;
    result.profile = profile;
    result.repaired = validate(profile);
    result.changed = !result.repaired.empty();

    if (result.profile.version != kSchemaVersion) {
        result.profile.version = kSchemaVersion;
    }
    if (!valid_name(result.profile.name)) {
        result.profile.name = "Recovered";
    }

    result.profile.beam.intensity =
        recover_number(result.profile.beam.intensity, 0.0, 1.0, 1.0);
    result.profile.beam.angle_deg =
        recover_number(result.profile.beam.angle_deg, -180.0, 180.0, 0.0);
    result.profile.beam.length_m =
        recover_number(result.profile.beam.length_m, 0.01, 100.0, 10.0);
    result.profile.beam.width_m =
        recover_number(result.profile.beam.width_m, 0.001, 50.0, 1.0);
    if (result.profile.beam.width_m > result.profile.beam.length_m) {
        result.profile.beam.width_m = result.profile.beam.length_m;
    }

    result.profile.optics.transmission =
        recover_number(result.profile.optics.transmission, 0.0, 1.0, 1.0);
    result.profile.optics.focus =
        recover_number(result.profile.optics.focus, 0.0, 1.0, 0.5);
    result.profile.optics.aperture_mm =
        recover_number(result.profile.optics.aperture_mm, 0.1, 500.0, 25.0);

    return result;
}

EncodeResult encode(const Profile& profile) {
    EncodeResult result;
    result.errors = validate(profile);
    if (!result.errors.empty()) {
        return result;
    }

    result.bytes.reserve(kHeaderSize + profile.name.size() +
                         kEncodedNumbersSize);
    result.bytes.insert(result.bytes.end(), kMagic.begin(), kMagic.end());
    append_u16(result.bytes, profile.version);
    append_u16(result.bytes, static_cast<std::uint16_t>(profile.name.size()));
    for (const char raw : profile.name) {
        result.bytes.push_back(static_cast<std::uint8_t>(
            static_cast<unsigned char>(raw)));
    }

    append_double(result.bytes, profile.beam.intensity);
    append_double(result.bytes, profile.beam.angle_deg);
    append_double(result.bytes, profile.beam.length_m);
    append_double(result.bytes, profile.beam.width_m);
    append_double(result.bytes, profile.optics.transmission);
    append_double(result.bytes, profile.optics.focus);
    append_double(result.bytes, profile.optics.aperture_mm);

    result.ok = true;
    return result;
}

DecodeResult decode(std::span<const std::uint8_t> bytes) {
    DecodeResult result;
    const auto fail = [&result](ErrorCode code,
                                const char* field,
                                std::size_t offset) {
        result.errors.push_back({code, field, offset});
        return result;
    };

    if (bytes.size() < kMagic.size()) {
        return fail(ErrorCode::truncated, "magic", bytes.size());
    }
    for (std::size_t i = 0; i < kMagic.size(); ++i) {
        if (bytes[i] != kMagic[i]) {
            return fail(ErrorCode::bad_magic, "magic", i);
        }
    }
    if (bytes.size() < kHeaderSize) {
        return fail(ErrorCode::truncated, "header", bytes.size());
    }

    const std::uint16_t version = read_u16(bytes, 4);
    if (version != kSchemaVersion) {
        return fail(ErrorCode::unsupported_version, "version", 4);
    }

    const std::uint16_t name_size_u16 = read_u16(bytes, 6);
    const std::size_t name_size = static_cast<std::size_t>(name_size_u16);
    if (name_size == 0) {
        return fail(ErrorCode::invalid_name, "name", 6);
    }
    if (name_size > kMaxNameBytes) {
        return fail(ErrorCode::length_limit, "name", 6);
    }

    const std::size_t expected_size =
        kHeaderSize + name_size + kEncodedNumbersSize;
    if (bytes.size() < expected_size) {
        return fail(ErrorCode::truncated, "payload", bytes.size());
    }
    if (bytes.size() > expected_size) {
        return fail(ErrorCode::trailing_data, "payload", expected_size);
    }

    result.profile.version = version;
    result.profile.name.assign(
        reinterpret_cast<const char*>(bytes.data() + kHeaderSize), name_size);

    std::size_t offset = kHeaderSize + name_size;
    const auto read_number = [&bytes, &offset]() {
        const double value = std::bit_cast<double>(read_u64(bytes, offset));
        offset += sizeof(std::uint64_t);
        return value;
    };

    result.profile.beam.intensity = read_number();
    result.profile.beam.angle_deg = read_number();
    result.profile.beam.length_m = read_number();
    result.profile.beam.width_m = read_number();
    result.profile.optics.transmission = read_number();
    result.profile.optics.focus = read_number();
    result.profile.optics.aperture_mm = read_number();

    result.errors = validate(result.profile);
    result.ok = result.errors.empty();
    return result;
}

}  // namespace lumen::optrobust

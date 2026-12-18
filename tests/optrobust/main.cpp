#include "lumen/optrobust/optrobust.hpp"

#include <bit>
#include <cstdint>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";  \
        }                                                                     \
    } while (false)

bool has_error(const std::vector<lumen::optrobust::Error>& errors,
               lumen::optrobust::ErrorCode code,
               const char* field) {
    for (const auto& error : errors) {
        if (error.code == code && error.field == field) {
            return true;
        }
    }
    return false;
}

}  // namespace

int main() {
    using namespace lumen::optrobust;

    Profile sample;
    sample.name = "Studio";
    sample.beam = {0.75, -30.0, 12.0, 0.8};
    sample.optics = {0.9, 0.4, 32.0};

    CHECK(validate(sample).empty());

    const EncodeResult encoded = encode(sample);
    CHECK(encoded.ok);
    CHECK(encoded.errors.empty());

    const EncodeResult encoded_again = encode(sample);
    CHECK(encoded_again.ok);
    CHECK(encoded.bytes == encoded_again.bytes);

    const DecodeResult decoded = decode(encoded.bytes);
    CHECK(decoded.ok);
    CHECK(decoded.errors.empty());
    CHECK(decoded.profile == sample);

    Profile invalid = sample;
    invalid.name = "Bad\nName";
    invalid.beam.intensity = std::numeric_limits<double>::quiet_NaN();
    invalid.beam.angle_deg = 181.0;
    invalid.beam.length_m = 0.0;
    invalid.beam.width_m = 1.0;
    invalid.optics.transmission = 1.5;
    invalid.optics.aperture_mm = -1.0;

    const std::vector<Error> validation = validate(invalid);
    CHECK(has_error(validation, ErrorCode::invalid_name, "name"));
    CHECK(has_error(validation, ErrorCode::non_finite, "beam.intensity"));
    CHECK(has_error(validation, ErrorCode::out_of_range, "beam.angle_deg"));
    CHECK(has_error(validation, ErrorCode::inconsistent, "beam.width_m"));
    CHECK(has_error(validation, ErrorCode::out_of_range,
                    "optics.transmission"));
    CHECK(has_error(validation, ErrorCode::out_of_range,
                    "optics.aperture_mm"));
    CHECK(!encode(invalid).ok);

    Profile old_version = sample;
    old_version.version = 2;
    CHECK(has_error(validate(old_version), ErrorCode::unsupported_version,
                    "version"));

    Profile damaged = sample;
    damaged.version = 99;
    damaged.name = "Bad\nName";
    damaged.beam.intensity = std::numeric_limits<double>::quiet_NaN();
    damaged.beam.angle_deg = 999.0;
    damaged.beam.length_m = -1.0;
    damaged.beam.width_m = 60.0;
    damaged.optics.transmission = 2.0;
    damaged.optics.focus = -0.1;
    damaged.optics.aperture_mm = std::numeric_limits<double>::infinity();

    const RecoveryResult recovered = recover(damaged);
    CHECK(recovered.changed);
    CHECK(!recovered.repaired.empty());
    CHECK(validate(recovered.profile).empty());
    CHECK(recovered.profile.version == kSchemaVersion);
    CHECK(recovered.profile.name == "Recovered");
    CHECK(recovered.profile.beam.intensity == 1.0);
    CHECK(recovered.profile.beam.angle_deg == 180.0);
    CHECK(recovered.profile.beam.length_m == 0.01);
    CHECK(recovered.profile.beam.width_m == 0.01);
    CHECK(recovered.profile.optics.transmission == 1.0);
    CHECK(recovered.profile.optics.focus == 0.0);
    CHECK(recovered.profile.optics.aperture_mm == 25.0);

    const DecodeResult bad_magic = [&encoded]() {
        std::vector<std::uint8_t> bytes = encoded.bytes;
        bytes[0] = static_cast<std::uint8_t>('X');
        return decode(bytes);
    }();
    CHECK(!bad_magic.ok);
    CHECK(has_error(bad_magic.errors, ErrorCode::bad_magic, "magic"));

    const std::vector<std::uint8_t> short_header(encoded.bytes.begin(),
                                                 encoded.bytes.begin() + 5);
    const DecodeResult truncated = decode(short_header);
    CHECK(!truncated.ok);
    CHECK(has_error(truncated.errors, ErrorCode::truncated, "header"));

    std::vector<std::uint8_t> extra = encoded.bytes;
    extra.push_back(0);
    const DecodeResult trailing = decode(extra);
    CHECK(!trailing.ok);
    CHECK(has_error(trailing.errors, ErrorCode::trailing_data, "payload"));

    std::vector<std::uint8_t> future = encoded.bytes;
    future[4] = 2;
    const DecodeResult unsupported = decode(future);
    CHECK(!unsupported.ok);
    CHECK(has_error(unsupported.errors, ErrorCode::unsupported_version,
                    "version"));

    std::vector<std::uint8_t> oversized_name = encoded.bytes;
    oversized_name[6] = 65;
    oversized_name[7] = 0;
    const DecodeResult oversized = decode(oversized_name);
    CHECK(!oversized.ok);
    CHECK(has_error(oversized.errors, ErrorCode::length_limit, "name"));

    std::vector<std::uint8_t> out_of_range = encoded.bytes;
    const std::size_t number_offset = 8 + sample.name.size();
    const std::uint64_t two_bits = std::bit_cast<std::uint64_t>(2.0);
    for (std::size_t i = 0; i < sizeof(two_bits); ++i) {
        const auto shift = static_cast<unsigned int>(8U * i);
        out_of_range[number_offset + i] =
            static_cast<std::uint8_t>((two_bits >> shift) & 0xFFU);
    }
    const DecodeResult semantic_error = decode(out_of_range);
    CHECK(!semantic_error.ok);
    CHECK(has_error(semantic_error.errors, ErrorCode::out_of_range,
                    "beam.intensity"));

    std::cout << (failures == 0 ? "PASS " : "FAIL ")
              << checks - failures << "/" << checks << '\n';
    return failures == 0 ? 0 : 1;
}

#include "lumen/parity/parity.hpp"

#include <iostream>
#include <string>

namespace {

std::size_t checks = 0;
std::size_t passed = 0;

#define CHECK(condition)                                                   \
    do {                                                                   \
        ++checks;                                                          \
        if (static_cast<bool>(condition)) {                                \
            ++passed;                                                      \
        } else {                                                           \
            std::cerr << "CHECK FAIL " << __LINE__ << ": " #condition    \
                      << '\n';                                             \
        }                                                                  \
    } while (false)

} // namespace

int main() {
    using namespace lumen::parity;

    CHECK(statusCredit(Status::Verified) == 1.0);
    CHECK(statusCredit(Status::Implemented) == 0.5);
    CHECK(statusCredit(Status::Partial) == 0.25);
    CHECK(statusCredit(Status::Planned) == 0.0);
    CHECK(statusCredit(Status::Blocked) == 0.0);
    CHECK(statusCredit(Status::Missing) == 0.0);
    CHECK(platformName(Platform::Linux) == "linux");

    Matrix matrix;
    matrix.capabilities[0] =
        CapabilityFlag::TouchInput | CapabilityFlag::HighDpiDisplay;

    const Feature lighting{
        "S01", "Lighting",
        {Status::Verified, Status::Implemented, Status::Partial, Status::Missing}
    };
    const Feature midi{
        "S02", "MIDI",
        {Status::Planned, Status::Blocked, Status::Verified, Status::Partial}
    };
    matrix.features = {lighting, midi};

    std::string error;
    CHECK(validate(matrix, &error));
    const auto scores = computePlatformScores(matrix);
    CHECK(scores[0] == 50.0);
    CHECK(scores[1] == 25.0);
    CHECK(scores[2] == 62.5);
    CHECK(scores[3] == 12.5);
    CHECK(computeParityScore(matrix) == 12.5);

    const auto gaps = gapList(matrix);
    CHECK(gaps.size() == 6U);
    CHECK(gaps[0].featureId == "S01");
    CHECK(gaps[0].platform == Platform::MacOS);
    CHECK(gaps[1].platform == Platform::Linux);

    CHECK(hasCapability(matrix.capabilities[0], CapabilityFlag::TouchInput));
    CHECK(hasCapability(matrix.capabilities[0], CapabilityFlag::HighDpiDisplay));
    CHECK(!hasCapability(matrix.capabilities[0], CapabilityFlag::SerialPort));

    const std::string encoded = encode(matrix, &error);
    CHECK(!encoded.empty());
    CHECK(encode(matrix) == encoded);

    Matrix decoded;
    CHECK(decode(encoded, decoded, &error));
    CHECK(encode(decoded) == encoded);
    CHECK(computeParityScore(decoded) == computeParityScore(matrix));
    CHECK(gapList(decoded).size() == gaps.size());

    Matrix untouched;
    untouched.features.push_back({
        "KEEP", "Sentinel",
        {Status::Verified, Status::Verified, Status::Verified, Status::Verified}
    });
    const std::string beforeFailure = encode(untouched);
    CHECK(!decode("LUMEN_PARITY\t2\n", untouched, &error));
    CHECK(encode(untouched) == beforeFailure);

    Matrix invalid;
    invalid.features.push_back({
        "", "Name",
        {Status::Missing, Status::Missing, Status::Missing, Status::Missing}
    });
    CHECK(!validate(invalid, &error));
    CHECK(encode(invalid, &error).empty());

    Matrix duplicate;
    duplicate.features = {lighting, lighting};
    CHECK(!validate(duplicate, &error));

    Matrix empty;
    CHECK(computeParityScore(empty) == 0.0);
    CHECK(computePlatformScores(empty)[0] == 0.0);

    if (passed == checks) {
        std::cout << "CHECK PASS " << passed << '/' << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << passed << '/' << checks << '\n';
    return 1;
}

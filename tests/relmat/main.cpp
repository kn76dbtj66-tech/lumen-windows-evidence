#include "lumen/relmat/relmat.hpp"

#include <iostream>
#include <string>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                   \
    do {                                                                    \
        ++checks;                                                           \
        if (!(expression)) {                                                \
            ++failures;                                                     \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression      \
                      << '\n';                                              \
        }                                                                   \
    } while (false)

lumen::relmat::ReleaseMatrix sample_matrix() {
    using namespace lumen::relmat;

    ReleaseMatrix matrix;
    matrix.release = "v1:beta\n";

    ReleaseTarget windows;
    windows.platform = "windows";
    windows.architecture = "x86_64";
    windows.configuration = "Release";
    windows.artifacts = {
        {"installer", "Installer\nzip", Status::verified, true, "sha256:abc"},
        {"notes", "Release notes", Status::partial, false, "docs/release.md"}
    };

    ReleaseTarget linux_os;
    linux_os.platform = "linux";
    linux_os.architecture = "x86_64";
    linux_os.configuration = "Release";
    linux_os.artifacts = {
        {"appimage", "AppImage", Status::implemented, true, "ci/123"}
    };

    matrix.targets = {windows, linux_os};
    matrix.blockers.push_back(
        {"signing", windows.key(), "Signing review pending", "release", false});
    matrix.gates = {
        {"legal", "Legal review", "", true, true, "A. User", "ticket-7"},
        {"windows-signoff", "Windows sign-off", windows.key(), true, false, "", ""}
    };
    return matrix;
}

} // namespace

int main() {
    using namespace lumen::relmat;

    const auto matrix = sample_matrix();
    CHECK(validate(matrix).ok);
    CHECK(matrix.targets[0].key() != matrix.targets[1].key());
    CHECK(readiness_percent(matrix, matrix.targets[0]) == 50);
    CHECK(readiness_percent(matrix, matrix.targets[1]) == 75);
    CHECK(readiness_percent(matrix) == 63);
    CHECK(status_name(Status::missing) == "MISSING");

    const auto encoded = encode(matrix);
    CHECK(encoded.ok);
    if (encoded.ok) {
        CHECK(encode(matrix).data == encoded.data);
        const auto decoded = decode(encoded.data);
        CHECK(decoded.ok);
        if (decoded.ok) {
            CHECK(decoded.matrix == matrix);
        }
        CHECK(!decode(encoded.data + "x").ok);
    }

    CHECK(!decode("LUMEN-RELMAT-1\nx").ok);

    auto duplicate = matrix;
    duplicate.targets.push_back(matrix.targets.front());
    CHECK(!validate(duplicate).ok);
    CHECK(!encode(duplicate).ok);

    ReleaseMatrix empty;
    ReleaseTarget unchecked;
    CHECK(readiness_percent(empty, unchecked) == 100);
    CHECK(readiness_percent(empty) == 0);

    ReleaseTarget statuses;
    statuses.artifacts = {
        {"planned", "", Status::planned, true, ""},
        {"partial", "", Status::partial, true, ""},
        {"implemented", "", Status::implemented, true, ""},
        {"verified", "", Status::verified, true, ""},
        {"blocked", "", Status::blocked, true, ""},
        {"missing", "", Status::missing, true, ""}
    };
    CHECK(readiness_percent(empty, statuses) == 29);

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << (checks - failures) << "/" << checks << '\n';
    return 1;
}

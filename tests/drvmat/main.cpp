#include "lumen/drvmat/drvmat.hpp"

#include <algorithm>
#include <cstdint>
#include <iostream>
#include <string>
using namespace std::string_literals; // coordinator fix

namespace {

int checks = 0;
int failures = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++checks;                                                               \
        if (!(condition)) {                                                     \
            ++failures;                                                         \
            std::cerr << "CHECK failed at line " << __LINE__ << ": "            \
                      << #condition << '\n';                                    \
        }                                                                       \
    } while (false)

} // namespace

int main() {
    using namespace lumen::drvmat;

    Matrix matrix = make_default_matrix();
    CHECK(matrix.size() == adapter_class_count() * operating_system_count());

    const CoverageAudit audit = audit_coverage(matrix);
    CHECK(audit.complete());
    CHECK(audit.expected_cells == 30);
    CHECK(audit.present_cells == 30);

    const auto windows_serial =
        lookup_compatibility(matrix, AdapterClass::GenericSerial, OperatingSystem::Windows);
    CHECK(windows_serial.status == LookupStatus::GuidanceAvailable);
    CHECK(windows_serial.entry != nullptr);
    CHECK(windows_serial.entry != nullptr &&
          windows_serial.entry->driver_model == DriverModel::Vendor);

    const auto linux_demo =
        lookup_compatibility(matrix, AdapterClass::VirtualDemo, OperatingSystem::Linux);
    CHECK(static_cast<bool>(linux_demo));
    CHECK(linux_demo.entry != nullptr &&
          linux_demo.entry->driver_model == DriverModel::None);

    const auto unknown_adapter = lookup_compatibility(
        matrix,
        static_cast<AdapterClass>(255),
        OperatingSystem::Windows);
    CHECK(unknown_adapter.status == LookupStatus::UnknownAdapter);

    const auto unknown_os = lookup_compatibility(
        matrix,
        AdapterClass::Ftdi,
        static_cast<OperatingSystem>(255));
    CHECK(unknown_os.status == LookupStatus::UnknownOperatingSystem);

    CHECK(!driver_model_guidance(DriverModel::BuiltIn, Language::English).empty());
    CHECK(!unknown_device_fallback(Language::Italian).empty());
    CHECK(!unknown_device_fallback(Language::English).empty());

    const auto encoded = encode_matrix(matrix);
    CHECK(encoded.has_value());

    const auto encoded_again = encode_matrix(matrix);
    CHECK(encoded_again == encoded);

    const auto decoded = encoded ? decode_matrix(*encoded) : std::nullopt;
    CHECK(decoded.has_value());
    CHECK(decoded.has_value() && *decoded == matrix);

    const auto reencoded = decoded ? encode_matrix(*decoded) : std::nullopt;
    CHECK(reencoded == encoded);

    Matrix escaped = matrix;
    escaped.front().firmware_note_key = "FW\\KEY\tONE";
    escaped.front().firmware_it = "Nota italiana\nseconda riga";
    escaped.front().firmware_en = "Note with \0 byte"s;
    const auto escaped_encoded = encode_matrix(escaped);
    CHECK(escaped_encoded.has_value());
    const auto escaped_decoded =
        escaped_encoded ? decode_matrix(*escaped_encoded) : std::nullopt;
    CHECK(escaped_decoded.has_value());
    CHECK(escaped_decoded.has_value() && *escaped_decoded == escaped);

    Matrix missing = matrix;
    missing.pop_back();
    const auto missing_audit = audit_coverage(missing);
    CHECK(missing_audit.missing_cells == 1);
    CHECK(!missing_audit.complete());
    CHECK(!encode_matrix(missing).has_value());

    const auto missing_lookup = lookup_compatibility(
        missing,
        AdapterClass::VirtualDemo,
        OperatingSystem::Linux);
    CHECK(missing_lookup.status == LookupStatus::MissingEntry);

    Matrix duplicate = matrix;
    duplicate.push_back(matrix.front());
    const auto duplicate_audit = audit_coverage(duplicate);
    CHECK(duplicate_audit.duplicate_cells == 1);
    CHECK(!duplicate_audit.complete());

    CHECK(!decode_matrix("LUMEN-DRVMAT\t1\ninvalid\n").has_value());
    CHECK(adapter_class_from_string("artnet") == AdapterClass::ArtNet);
    CHECK(operating_system_from_string("macos") == OperatingSystem::MacOS);
    CHECK(driver_model_from_string("none") == DriverModel::None);

    if (failures == 0) {
        std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
        return 0;
    }

    std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks << '\n';
    return 1;
}

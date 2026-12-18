#include "lumen/winevidence/winevidence.hpp"

#include <iostream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace {

int checks = 0;
int failures = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (!(expression)) {                                                  \
            ++failures;                                                       \
            std::cerr << "FAIL line " << __LINE__ << ": " << #expression     \
                      << '\n';                                                \
        }                                                                     \
    } while (false)

bool has_blocker(const std::vector<lumen::winevidence::Blocker>& list,
                 std::string_view item_id,
                 std::string_view reason) {
    for (const auto& blocker : list) {
        if (blocker.item_id == item_id && blocker.reason == reason) {
            return true;
        }
    }
    return false;
}

} // namespace

int main() {
    using namespace lumen::winevidence;

    const Checklist original{
        "s36.01",
        "Windows checklist\tphase\nA",
        {
            ChecklistItem{
                "build",
                ItemKind::Build,
                "Release build log",
                true,
                ItemStatus::Passed,
                std::optional<EvidenceRecord>{EvidenceRecord{
                    "ci-user",
                    "2026-12-17T12:00:00Z",
                    "sha256:abc",
                    "artifacts/build\tlog\n.txt"}},
            },
            ChecklistItem{
                "installer",
                ItemKind::Installer,
                "Installer install and uninstall",
                true,
                ItemStatus::Failed,
                std::nullopt,
            },
            ChecklistItem{
                "smoke",
                ItemKind::Smoke,
                "Application launch smoke check",
                true,
                ItemStatus::Pending,
                std::nullopt,
            },
            ChecklistItem{
                "hardware",
                ItemKind::Hardware,
                "Hardware evidence checklist item",
                true,
                ItemStatus::Blocked,
                std::nullopt,
            },
            ChecklistItem{
                "optional-note",
                ItemKind::Smoke,
                "Optional supporting note",
                false,
                ItemStatus::NotApplicable,
                std::nullopt,
            },
        },
    };

    CHECK(validate(original).empty());

    const Completeness completeness = score(original);
    CHECK(completeness.completed_required == 1);
    CHECK(completeness.total_required == 4);
    CHECK(completeness.percent == 25);

    const std::vector<Blocker> found = blockers(original);
    CHECK(found.size() == 3);
    CHECK(has_blocker(found, "installer", "required evidence item failed"));
    CHECK(has_blocker(found, "smoke", "required evidence item is pending"));
    CHECK(has_blocker(found, "hardware", "required evidence item is blocked"));

    const std::string encoded = encode(original);
    CHECK(encoded == encode(original));
    CHECK(encoded.find("%09") != std::string::npos);
    CHECK(encoded.find("%0A") != std::string::npos);

    Checklist decoded;
    std::string error;
    CHECK(decode(encoded, decoded, &error));
    CHECK(error.empty());
    CHECK(decoded == original);
    CHECK(encode(decoded) == encoded);

    const Checklist preserved = decoded;
    CHECK(!decode(encoded + "x", decoded, &error));
    CHECK(!error.empty());
    CHECK(decoded == preserved);

    std::string malformed = encoded;
    const std::size_t escaped_tab = malformed.find("%09");
    CHECK(escaped_tab != std::string::npos);
    if (escaped_tab != std::string::npos) {
        malformed.replace(escaped_tab, 3, "%GG");
    }
    CHECK(!decode(malformed, decoded, &error));
    CHECK(decoded == preserved);

    Checklist passed_without_provenance{
        "missing-evidence",
        "Missing provenance",
        {ChecklistItem{
            "smoke",
            ItemKind::Smoke,
            "Smoke check",
            true,
            ItemStatus::Passed,
            std::nullopt}},
    };
    CHECK(score(passed_without_provenance).completed_required == 0);
    CHECK(score(passed_without_provenance).percent == 0);
    CHECK(blockers(passed_without_provenance).size() == 1);
    CHECK(has_blocker(blockers(passed_without_provenance),
                      "smoke",
                      "passed item has no provenance record"));

    Checklist no_required_items{
        "optional-only",
        "Optional items",
        {ChecklistItem{
            "note",
            ItemKind::Smoke,
            "Optional note",
            false,
            ItemStatus::NotApplicable,
            std::nullopt}},
    };
    CHECK(score(no_required_items).total_required == 0);
    CHECK(score(no_required_items).percent == 0);
    CHECK(blockers(no_required_items).empty());

    Checklist duplicate_ids = original;
    duplicate_ids.items.push_back(duplicate_ids.items.front());
    CHECK(!validate(duplicate_ids).empty());

    if (failures != 0) {
        std::cout << "CHECK FAIL " << (checks - failures) << '/' << checks
                  << '\n';
        return 1;
    }
    std::cout << "CHECK PASS " << checks << '/' << checks << '\n';
    return 0;
}

#include "lumen/piarm/piarm.hpp"

#include <iostream>
#include <string>
#include <vector>

namespace {

int checks = 0;
int passed = 0;

#define CHECK(expression)                                                     \
    do {                                                                      \
        ++checks;                                                             \
        if (expression) {                                                     \
            ++passed;                                                         \
        } else {                                                              \
            std::cerr << "FAIL line " << __LINE__ << ": " #expression "\n";  \
        }                                                                     \
    } while (false)

lumen::piarm::Profile fixture(std::string id) {
    using lumen::piarm::Profile;
    Profile profile;
    profile.id = std::move(id);
    profile.name = "Pi 5";
    profile.toolchain = "clang";
    profile.target = "aarch64-pi5";
    profile.compiler_version = "18.1.2";
    profile.sysroot = "pi5-sdk-v1";
    profile.configuration = "release";
    profile.artifact_name = "app.bin";
    profile.artifact_payload = "abc";
    profile.artifact_size = profile.artifact_payload.size();
    profile.artifact_sha256 = lumen::piarm::sha256(profile.artifact_payload);
    profile.created_utc = "2026-12-18T00:00:00Z";
    profile.tags = {"smoke", "arm64", "smoke"};
    profile.evidence_kind = "synthetic";
    return profile;
}

} // namespace

int main() {
    using namespace lumen::piarm;

    CHECK(sha256("abc") ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    Profile original = fixture("fixture-1");
    CHECK(validate_profile(original).ok);

    Profile wrong_size = original;
    ++wrong_size.artifact_size;
    CHECK(!validate_profile(wrong_size).ok);

    Profile wrong_hash = original;
    wrong_hash.artifact_sha256 = std::string(64, '0');
    CHECK(!validate_profile(wrong_hash).ok);

    Profile wrong_toolchain = original;
    wrong_toolchain.toolchain = "unknown";
    CHECK(!validate_profile(wrong_toolchain).ok);

    Profile wrong_target = original;
    wrong_target.target = "x86-demo";
    CHECK(!validate_profile(wrong_target).ok);

    const std::string encoded = encode_profile(original);
    const std::string expected =
        "PIARM-PROFILE-1\n"
        "id=fixture-1\n"
        "name=Pi%205\n"
        "toolchain=clang\n"
        "target=aarch64-pi5\n"
        "compiler_version=18.1.2\n"
        "sysroot=pi5-sdk-v1\n"
        "configuration=release\n"
        "artifact_name=app.bin\n"
        "artifact_payload=abc\n"
        "artifact_size=3\n"
        "artifact_sha256="
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad\n"
        "created_utc=2026-12-18T00%3A00%3A00Z\n"
        "tags=arm64,smoke\n"
        "evidence_kind=synthetic\n";
    CHECK(encoded == expected);

    Profile decoded;
    std::string error;
    CHECK(decode_profile(encoded, decoded, &error));
    CHECK(decoded.name == original.name);
    CHECK(decoded.artifact_payload == "abc");
    CHECK((decoded.tags == std::vector<std::string>{"arm64", "smoke"}));

    Profile literal_percent = original;
    literal_percent.name = "Pi%205";
    Profile literal_roundtrip;
    CHECK(decode_profile(encode_profile(literal_percent), literal_roundtrip));
    CHECK(literal_roundtrip.name == "Pi%205");

    CHECK(!decode_profile("PIARM-PROFILE-1\nid=%Q0\n", decoded, &error));

    CHECK(presets().size() == 3U);
    CHECK(presets()[0].id == "pi5-clang-debug");
    const auto from_template = make_profile_from_preset(
        "pi5-gcc-release", "template-1", "Template",
        "synthetic.bin", "synthetic payload", "2026-12-18T00:00:00Z");
    CHECK(from_template.has_value());
    CHECK(from_template->evidence_kind == "synthetic");
    CHECK(validate_profile(*from_template).ok);
    CHECK(!make_profile_from_preset("missing", "x", "X", "x.bin", "x", "now")
               .has_value());

    Registry registry;
    CHECK(registry.add(original, &error));
    CHECK(!registry.add(original, &error));
    CHECK(registry.find("fixture-1") != nullptr);
    CHECK(registry.size() == 1U);

    SearchOptions tag_search;
    tag_search.text = "arm64";
    CHECK(registry.search(tag_search).size() == 1U);
    tag_search.include_tags = false;
    CHECK(registry.search(tag_search).empty());

    Profile zeta = fixture("zeta");
    Profile alpha = fixture("alpha");
    CHECK(registry.add(zeta));
    CHECK(registry.add(alpha));

    SearchOptions sorted;
    sorted.sort_key = SortKey::name;
    const auto sorted_profiles = registry.search(sorted);
    CHECK(sorted_profiles.size() == 3U);
    CHECK(sorted_profiles[0].id == "alpha");
    CHECK(sorted_profiles[1].id == "fixture-1");
    CHECK(sorted_profiles[2].id == "zeta");

    sorted.descending = true;
    const auto descending_ties = registry.search(sorted);
    CHECK(descending_ties[0].id == "alpha");
    CHECK(descending_ties[2].id == "zeta");

    SearchOptions filtered;
    filtered.toolchain = "clang";
    filtered.target = "aarch64-pi5";
    filtered.required_tags = {"arm64"};
    CHECK(registry.search(filtered).size() == 3U);

    const std::string exported = registry.export_all();
    Registry roundtrip;
    CHECK(roundtrip.import_all(exported, &error));
    CHECK(roundtrip.export_all() == exported);

    Registry merged;
    Profile keep = fixture("keep");
    keep.name = "Keep";
    Profile replaced = fixture("fixture-1");
    replaced.name = "Old";
    CHECK(merged.add(keep));
    CHECK(merged.add(replaced));
    CHECK(merged.import_all(exported, &error));
    CHECK(merged.size() == 4U);
    CHECK(merged.find("keep") != nullptr);
    CHECK(merged.find("fixture-1")->name == "Pi 5");

    const std::size_t before_bad_import = merged.size();
    CHECK(!merged.import_all(exported + "extra", &error));
    CHECK(merged.size() == before_bad_import);

    CHECK(merged.erase("zeta"));
    CHECK(!merged.erase("absent"));
    CHECK(merged.size() == 3U);

    if (passed == checks) {
        std::cout << "CHECK PASS " << passed << "/" << checks << "\n";
        return 0;
    }
    std::cout << "CHECK FAIL " << passed << "/" << checks << "\n";
    return 1;
}

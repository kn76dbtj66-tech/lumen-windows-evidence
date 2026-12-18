#include "lumen/usbupd/usbupd.hpp"

#include <iostream>
#include <string>
#include <string_view>

using namespace lumen::usbupd;

namespace {

int checks = 0;
int passed = 0;

#define CHECK(expression)                                      \
  do {                                                          \
    ++checks;                                                   \
    if (expression) {                                           \
      ++passed;                                                 \
    } else {                                                    \
      std::cerr << "CHECK FAIL line " << __LINE__ << '\n';      \
    }                                                           \
  } while (false)

Package make_package(std::string id, Version version, Channel channel,
                     std::string model, char checksum_digit) {
  Package package;
  package.id = std::move(id);
  package.version = version;
  package.channel = channel;
  package.device_model = std::move(model);
  package.checksum_sha256 = std::string(64, checksum_digit);
  package.size_bytes = 1024;
  package.signature = {"ed25519", "demo-key", package.checksum_sha256,
                       std::string(128, 'a')};
  return package;
}

}  // namespace

int main() {
  const auto parsed_version = Version::parse("1.2.3");
  const Version expected_version{1, 2, 3};
  CHECK(parsed_version.has_value());
  CHECK(parsed_version && *parsed_version == expected_version);
  CHECK(!Version::parse("01.2.3"));
  CHECK(!Version::parse("1.2"));
  CHECK((Version{2, 0, 0} > Version{1, 99, 99}));
  CHECK(to_string(Channel::beta) == "beta");
  CHECK(parse_channel("nightly") == Channel::nightly);
  CHECK(!parse_channel("preview"));

  PackageRegistry registry;
  const Package zeta = make_package(
      "zeta", Version{1, 2, 0}, Channel::stable, "Raspberry Pi 5", '1');
  const Package alpha = make_package(
      "alpha", Version{1, 3, 0}, Channel::stable, "Raspberry Pi 5", '2');
  const Package preview = make_package(
      "beta-preview", Version{2, 0, 0}, Channel::beta, "Raspberry Pi 5", '3');
  const Package other_model = make_package(
      "pi-zero", Version{1, 0, 0}, Channel::stable, "Raspberry Pi Zero", '4');
  CHECK(registry.add(zeta).valid);
  CHECK(registry.add(alpha).valid);
  CHECK(registry.add(preview).valid);
  CHECK(registry.add(other_model).valid);
  CHECK(registry.size() == 4);

  const std::vector<Package> canonical = registry.all();
  CHECK(canonical.size() == 4);
  CHECK(canonical[0].id == "alpha");
  CHECK(canonical[1].id == "beta-preview");
  CHECK(canonical[2].id == "pi-zero");
  CHECK(canonical[3].id == "zeta");

  SearchQuery query;
  query.channel = Channel::stable;
  query.device_model = "Raspberry Pi 5";
  query.sort = SortBy::version;
  query.descending = true;
  const std::vector<Package> filtered = registry.search(query);
  CHECK(filtered.size() == 2);
  CHECK(filtered[0].id == "alpha");
  CHECK(filtered[1].id == "zeta");

  query.text = "PREVIEW";
  CHECK(registry.search(query).empty());
  query.channel = Channel::beta;
  query.device_model.clear();
  CHECK(registry.search(query).size() == 1);
  CHECK(registry.search(query)[0].id == "beta-preview");

  const SearchPreset* stable_preset = find_search_preset("stable-latest");
  CHECK(stable_preset != nullptr);
  CHECK(stable_preset && stable_preset->query.channel == Channel::stable);
  CHECK(find_search_preset("missing") == nullptr);

  Package escaped = make_package("escaped", Version{1, 0, 0},
                                 Channel::nightly, "Raspberry Pi 5", 'e');
  escaped.device_model = "Pi=5\nlab";
  const std::string package_wire = export_package(escaped);
  CHECK(package_wire.find("device_model=Pi=5\\nlab\n") != std::string::npos);
  const std::optional<Package> decoded_package = decode_package(package_wire);
  CHECK(decoded_package.has_value());
  CHECK(decoded_package && *decoded_package == escaped);
  CHECK(registry.import_encoded(package_wire).valid);
  CHECK(registry.find("escaped") != nullptr);

  Package invalid_signature = escaped;
  invalid_signature.signature.signature_hex = "not-hex";
  CHECK(!validate_package(invalid_signature));
  CHECK(!registry.add(invalid_signature).valid);

  const std::vector<Package> stable_results =
      registry.search(stable_preset->query);
  CHECK(stable_results.size() == 3);
  CHECK(stable_results[0].id == "alpha");
  CHECK(stable_results[1].id == "zeta");
  CHECK(stable_results[2].id == "pi-zero");

  const std::string_view erase_id = "zeta";
  CHECK(registry.erase(erase_id));
  CHECK(!registry.erase(erase_id));
  CHECK(registry.find("zeta") == nullptr);

  DeviceProfile profile;
  profile.model = "Pi=5\nlab";
  profile.installed_version = Version{1, 2, 3};
  profile.channel = Channel::beta;
  profile.installed_checksum = std::string(64, 'f');
  profile.allow_downgrade = true;
  profile.template_name = "preview\\lab";

  std::string expected_profile =
      "LUMEN-USBUPD-PROFILE/1\n"
      "model=Pi=5\\nlab\n"
      "installed_version=1.2.3\n"
      "channel=beta\n"
      "installed_checksum=";
  expected_profile += std::string(64, 'f');
  expected_profile +=
      "\nallow_downgrade=true\n"
      "template_name=preview\\\\lab\n";
  const std::string profile_wire = encode_profile(profile);
  CHECK(profile_wire == expected_profile);
  const std::optional<DeviceProfile> decoded_profile =
      decode_profile(profile_wire);
  CHECK(decoded_profile.has_value());
  CHECK(decoded_profile && *decoded_profile == profile);
  CHECK(!decode_profile(profile_wire + "extra=value\n"));

  DeviceProfile templated_profile;
  CHECK(apply_profile_template(templated_profile, "preview-beta"));
  CHECK(templated_profile.channel == Channel::beta);
  CHECK(templated_profile.template_name == "preview-beta");
  CHECK(!templated_profile.allow_downgrade);
  CHECK(apply_profile_template(templated_profile, "recovery-stable"));
  CHECK(templated_profile.channel == Channel::stable);
  CHECK(templated_profile.allow_downgrade);
  CHECK(!apply_profile_template(templated_profile, "unknown"));

  DeviceProfile installed;
  installed.installed_version = Version{1, 0, 0};
  installed.installed_checksum = std::string(64, 'b');
  const Package candidate = make_package(
      "candidate", Version{1, 1, 0}, Channel::stable, "Raspberry Pi 5", 'c');
  CHECK(check_update(installed, candidate).allowed);

  const Package beta_candidate = make_package(
      "beta-candidate", Version{1, 1, 0}, Channel::beta,
      "Raspberry Pi 5", 'd');
  CHECK(check_update(installed, beta_candidate).reason == "channel_mismatch");

  const Package wrong_model = make_package(
      "wrong-model", Version{1, 1, 0}, Channel::stable, "Other Pi", 'e');
  CHECK(check_update(installed, wrong_model).reason == "device_model_mismatch");

  const Package older = make_package(
      "older", Version{0, 9, 0}, Channel::stable, "Raspberry Pi 5", 'f');
  CHECK(check_update(installed, older).reason == "downgrade_blocked");
  installed.allow_downgrade = true;
  CHECK(check_update(installed, older).allowed);
  installed.allow_downgrade = false;

  const Package same_version = make_package(
      "same", Version{1, 0, 0}, Channel::stable, "Raspberry Pi 5", 'a');
  CHECK(check_update(installed, same_version).reason == "version_not_newer");

  const RollbackPlan rollback = plan_rollback(installed, candidate);
  CHECK(rollback.possible);
  CHECK(rollback.from_version == candidate.version);
  CHECK(rollback.target_version == installed.installed_version);
  CHECK(rollback.target_checksum == installed.installed_checksum);
  installed.installed_checksum.clear();
  CHECK(plan_rollback(installed, candidate).reason ==
        "installed_checksum_missing");

  if (passed == checks) {
    std::cout << "CHECK PASS " << passed << "/" << checks << '\n';
    return 0;
  }
  std::cout << "CHECK FAIL " << passed << "/" << checks << '\n';
  return 1;
}

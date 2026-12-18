#include "lumen/usbupd/usbupd.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <initializer_list>
#include <limits>
#include <utility>

namespace lumen::usbupd {
namespace {

bool is_hex(std::string_view value, std::size_t length) {
  if (value.size() != length) return false;
  for (const char ch : value) {
    const bool digit = ch >= '0' && ch <= '9';
    const bool lower = ch >= 'a' && ch <= 'f';
    const bool upper = ch >= 'A' && ch <= 'F';
    if (!digit && !lower && !upper) return false;
  }
  return true;
}

bool valid_package_id(std::string_view id) {
  if (id.empty()) return false;
  for (std::size_t i = 0; i < id.size(); ++i) {
    const char ch = id[i];
    const bool alphanumeric =
        (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9');
    if (!alphanumeric && (i == 0 || (ch != '.' && ch != '_' && ch != '-'))) {
      return false;
    }
  }
  return true;
}

std::string escape(std::string_view value) {
  std::string result;
  for (const char ch : value) {
    if (ch == '\\') {
      result += "\\\\";
    } else if (ch == '\n') {
      result += "\\n";
    } else if (ch == '\r') {
      result += "\\r";
    } else {
      result.push_back(ch);
    }
  }
  return result;
}

bool unescape(std::string_view value, std::string& result) {
  result.clear();
  for (std::size_t i = 0; i < value.size(); ++i) {
    if (value[i] != '\\') {
      result.push_back(value[i]);
      continue;
    }
    if (++i == value.size()) return false;
    if (value[i] == '\\') {
      result.push_back('\\');
    } else if (value[i] == 'n') {
      result.push_back('\n');
    } else if (value[i] == 'r') {
      result.push_back('\r');
    } else {
      return false;
    }
  }
  return true;
}

void append_field(std::string& output, std::string_view key,
                  std::string_view value) {
  output.append(key);
  output.push_back('=');
  output += escape(value);
  output.push_back('\n');
}

bool parse_record(std::string_view encoded, std::string_view magic,
                  std::initializer_list<std::string_view> keys,
                  std::vector<std::string>& values) {
  const std::size_t header_end = encoded.find('\n');
  if (header_end == std::string_view::npos ||
      encoded.substr(0, header_end) != magic) {
    return false;
  }

  values.clear();
  std::size_t position = header_end + 1;
  for (const std::string_view key : keys) {
    const std::size_t line_end = encoded.find('\n', position);
    if (line_end == std::string_view::npos) return false;
    const std::string_view line = encoded.substr(position, line_end - position);
    if (line.size() <= key.size() || line.substr(0, key.size()) != key ||
        line[key.size()] != '=') {
      return false;
    }
    std::string value;
    if (!unescape(line.substr(key.size() + 1), value)) return false;
    values.push_back(std::move(value));
    position = line_end + 1;
  }
  return position == encoded.size();
}

bool parse_unsigned(std::string_view value, std::uint64_t& result) {
  if (value.empty()) return false;
  std::uint64_t parsed = 0;
  for (const char ch : value) {
    if (ch < '0' || ch > '9') return false;
    const auto digit = static_cast<std::uint64_t>(ch - '0');
    if (parsed > (std::numeric_limits<std::uint64_t>::max() - digit) / 10) {
      return false;
    }
    parsed = parsed * 10 + digit;
  }
  result = parsed;
  return true;
}

std::string lowercase(std::string_view value) {
  std::string result;
  result.reserve(value.size());
  for (const char ch : value) {
    result.push_back(static_cast<char>(
        std::tolower(static_cast<unsigned char>(ch))));
  }
  return result;
}

}  // namespace

std::string_view to_string(Channel channel) noexcept {
  switch (channel) {
    case Channel::stable:
      return "stable";
    case Channel::beta:
      return "beta";
    case Channel::nightly:
      return "nightly";
  }
  return "unknown";
}

std::optional<Channel> parse_channel(std::string_view value) noexcept {
  if (value == "stable") return Channel::stable;
  if (value == "beta") return Channel::beta;
  if (value == "nightly") return Channel::nightly;
  return std::nullopt;
}

std::optional<Version> Version::parse(std::string_view value) noexcept {
  const std::size_t first_dot = value.find('.');
  if (first_dot == std::string_view::npos) return std::nullopt;
  const std::size_t second_dot = value.find('.', first_dot + 1);
  if (second_dot == std::string_view::npos ||
      value.find('.', second_dot + 1) != std::string_view::npos) {
    return std::nullopt;
  }

  const std::array<std::string_view, 3> parts{
      value.substr(0, first_dot),
      value.substr(first_dot + 1, second_dot - first_dot - 1),
      value.substr(second_dot + 1)};
  std::array<std::uint32_t, 3> numbers{};
  for (std::size_t i = 0; i < parts.size(); ++i) {
    if (parts[i].empty() || (parts[i].size() > 1 && parts[i][0] == '0')) {
      return std::nullopt;
    }
    std::uint64_t parsed = 0;
    for (const char ch : parts[i]) {
      if (ch < '0' || ch > '9') return std::nullopt;
      const auto digit = static_cast<std::uint64_t>(ch - '0');
      const auto maximum =
          static_cast<std::uint64_t>(std::numeric_limits<std::uint32_t>::max());
      if (parsed > (maximum - digit) / 10) return std::nullopt;
      parsed = parsed * 10 + digit;
    }
    numbers[i] = static_cast<std::uint32_t>(parsed);
  }
  return Version{numbers[0], numbers[1], numbers[2]};
}

std::string Version::string() const {
  return std::to_string(major) + "." + std::to_string(minor) + "." +
         std::to_string(patch);
}

Validation validate_signature_metadata(const Package& package) {
  if (!is_hex(package.checksum_sha256, 64)) {
    return {false, "invalid_checksum"};
  }
  if (package.signature.algorithm != "ed25519") {
    return {false, "unsupported_signature_algorithm"};
  }
  if (package.signature.key_id.empty()) {
    return {false, "missing_signature_key_id"};
  }
  if (package.signature.signed_checksum != package.checksum_sha256) {
    return {false, "signed_checksum_mismatch"};
  }
  if (!is_hex(package.signature.signature_hex, 128)) {
    return {false, "invalid_signature_metadata"};
  }
  return {true, {}};
}

Validation validate_package(const Package& package) {
  if (!valid_package_id(package.id)) return {false, "invalid_package_id"};
  if (package.device_model.empty()) return {false, "missing_device_model"};
  if (package.size_bytes == 0) return {false, "invalid_package_size"};
  return validate_signature_metadata(package);
}

Validation validate_profile(const DeviceProfile& profile) {
  if (profile.model.empty()) return {false, "missing_device_model"};
  if (profile.template_name.empty()) return {false, "missing_template_name"};
  if (!profile.installed_checksum.empty() &&
      !is_hex(profile.installed_checksum, 64)) {
    return {false, "invalid_installed_checksum"};
  }
  return {true, {}};
}

CheckResult check_update(const DeviceProfile& profile,
                         const Package& package) {
  if (!validate_profile(profile)) return {false, "invalid_profile"};
  if (!validate_package(package)) return {false, "invalid_package"};
  if (package.device_model != profile.model) {
    return {false, "device_model_mismatch"};
  }
  if (package.channel != profile.channel) return {false, "channel_mismatch"};
  if (package.version == profile.installed_version) {
    return {false, "version_not_newer"};
  }
  if (package.version < profile.installed_version && !profile.allow_downgrade) {
    return {false, "downgrade_blocked"};
  }
  return {true, {}};
}

RollbackPlan plan_rollback(const DeviceProfile& profile,
                           const Package& candidate) {
  DeviceProfile strict_profile = profile;
  strict_profile.allow_downgrade = false;
  if (!check_update(strict_profile, candidate).allowed) {
    return {false, {}, {}, Channel::stable, {}, "candidate_not_applicable"};
  }
  if (profile.installed_checksum.empty()) {
    return {false, {}, {}, Channel::stable, {}, "installed_checksum_missing"};
  }
  return {true, candidate.version, profile.installed_version, profile.channel,
          profile.installed_checksum, {}};
}

const std::vector<SearchPreset>& search_presets() noexcept {
  static const std::vector<SearchPreset> values{
      {"all-latest", {"", std::nullopt, "", SortBy::version, true}},
      {"stable-latest",
       {"", Channel::stable, "", SortBy::version, true}}};
  return values;
}

const SearchPreset* find_search_preset(std::string_view name) noexcept {
  for (const SearchPreset& preset : search_presets()) {
    if (preset.name == name) return &preset;
  }
  return nullptr;
}

const std::vector<ProfileTemplate>& profile_templates() noexcept {
  static const std::vector<ProfileTemplate> values{
      {"safe-stable", Channel::stable, false, true},
      {"preview-beta", Channel::beta, false, true},
      {"recovery-stable", Channel::stable, true, true}};
  return values;
}

const ProfileTemplate* find_profile_template(
    std::string_view name) noexcept {
  for (const ProfileTemplate& profile_template : profile_templates()) {
    if (profile_template.name == name) return &profile_template;
  }
  return nullptr;
}

bool apply_profile_template(DeviceProfile& profile,
                            std::string_view template_name) {
  const ProfileTemplate* profile_template =
      find_profile_template(template_name);
  if (profile_template == nullptr) return false;
  profile.template_name = profile_template->name;
  profile.channel = profile_template->channel;
  profile.allow_downgrade = profile_template->allow_downgrade;
  return true;
}

Validation PackageRegistry::add(Package package) {
  const Validation validation = validate_package(package);
  if (!validation) return validation;
  if (packages_.find(package.id) != packages_.end()) {
    return {false, "duplicate_package_id"};
  }
  packages_.emplace(package.id, std::move(package));
  return {true, {}};
}

bool PackageRegistry::erase(std::string_view id) {
  return packages_.erase(std::string(id)) != 0;
}

const Package* PackageRegistry::find(std::string_view id) const noexcept {
  const auto found = packages_.find(id);
  return found == packages_.end() ? nullptr : &found->second;
}

std::size_t PackageRegistry::size() const noexcept {
  return packages_.size();
}

std::vector<Package> PackageRegistry::all() const {
  std::vector<Package> result;
  result.reserve(packages_.size());
  for (const auto& entry : packages_) result.push_back(entry.second);
  return result;
}

std::vector<Package> PackageRegistry::search(const SearchQuery& query) const {
  const std::string needle = lowercase(query.text);
  std::vector<Package> result;
  for (const auto& entry : packages_) {
    const Package& package = entry.second;
    if (query.channel && package.channel != *query.channel) continue;
    if (!query.device_model.empty() &&
        package.device_model != query.device_model) {
      continue;
    }
    if (!needle.empty()) {
      const std::string haystack =
          lowercase(package.id + " " + package.device_model + " " +
                    package.version.string() + " " +
                    std::string(to_string(package.channel)));
      if (haystack.find(needle) == std::string::npos) continue;
    }
    result.push_back(package);
  }

  const auto less = [&query](const Package& left, const Package& right) {
    if (query.sort == SortBy::version && left.version != right.version) {
      return query.descending ? right.version < left.version
                              : left.version < right.version;
    }
    if (query.sort == SortBy::channel &&
        left.channel != right.channel) {
      const bool before =
          to_string(left.channel) < to_string(right.channel);
      return query.descending ? !before : before;
    }
    if (query.sort == SortBy::id && query.descending) {
      return right.id < left.id;
    }
    return left.id < right.id;
  };
  std::sort(result.begin(), result.end(), less);
  return result;
}

Validation PackageRegistry::import_encoded(std::string_view encoded) {
  const std::optional<Package> package = decode_package(encoded);
  if (!package) return {false, "invalid_package_encoding_or_metadata"};
  return add(*package);
}

std::string encode_package(const Package& package) {
  std::string result = "LUMEN-USBUPD-PACKAGE/1\n";
  append_field(result, "id", package.id);
  append_field(result, "version", package.version.string());
  append_field(result, "channel", to_string(package.channel));
  append_field(result, "device_model", package.device_model);
  append_field(result, "checksum_sha256", package.checksum_sha256);
  append_field(result, "size_bytes", std::to_string(package.size_bytes));
  append_field(result, "signature_algorithm", package.signature.algorithm);
  append_field(result, "signature_key_id", package.signature.key_id);
  append_field(result, "signature_signed_checksum",
               package.signature.signed_checksum);
  append_field(result, "signature_hex", package.signature.signature_hex);
  return result;
}

std::string export_package(const Package& package) {
  return encode_package(package);
}

std::optional<Package> decode_package(std::string_view encoded) {
  std::vector<std::string> values;
  if (!parse_record(
          encoded, "LUMEN-USBUPD-PACKAGE/1",
          {"id", "version", "channel", "device_model", "checksum_sha256",
           "size_bytes", "signature_algorithm", "signature_key_id",
           "signature_signed_checksum", "signature_hex"},
          values)) {
    return std::nullopt;
  }

  const std::optional<Version> version = Version::parse(values[1]);
  const std::optional<Channel> channel = parse_channel(values[2]);
  std::uint64_t size_bytes = 0;
  if (!version || !channel || !parse_unsigned(values[5], size_bytes)) {
    return std::nullopt;
  }

  Package package;
  package.id = values[0];
  package.version = *version;
  package.channel = *channel;
  package.device_model = values[3];
  package.checksum_sha256 = values[4];
  package.size_bytes = size_bytes;
  package.signature = {values[6], values[7], values[8], values[9]};
  if (!validate_package(package)) return std::nullopt;
  return package;
}

std::string encode_profile(const DeviceProfile& profile) {
  std::string result = "LUMEN-USBUPD-PROFILE/1\n";
  append_field(result, "model", profile.model);
  append_field(result, "installed_version", profile.installed_version.string());
  append_field(result, "channel", to_string(profile.channel));
  append_field(result, "installed_checksum", profile.installed_checksum);
  append_field(result, "allow_downgrade",
               profile.allow_downgrade ? "true" : "false");
  append_field(result, "template_name", profile.template_name);
  return result;
}

std::optional<DeviceProfile> decode_profile(std::string_view encoded) {
  std::vector<std::string> values;
  if (!parse_record(encoded, "LUMEN-USBUPD-PROFILE/1",
                    {"model", "installed_version", "channel",
                     "installed_checksum", "allow_downgrade", "template_name"},
                    values)) {
    return std::nullopt;
  }

  const std::optional<Version> version = Version::parse(values[1]);
  const std::optional<Channel> channel = parse_channel(values[2]);
  if (!version || !channel ||
      (values[4] != "true" && values[4] != "false")) {
    return std::nullopt;
  }

  DeviceProfile profile;
  profile.model = values[0];
  profile.installed_version = *version;
  profile.channel = *channel;
  profile.installed_checksum = values[3];
  profile.allow_downgrade = values[4] == "true";
  profile.template_name = values[5];
  if (!validate_profile(profile)) return std::nullopt;
  return profile;
}

}  // namespace lumen::usbupd

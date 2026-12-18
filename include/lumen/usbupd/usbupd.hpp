#pragma once

#include <compare>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::usbupd {

enum class Channel { stable, beta, nightly };
std::string_view to_string(Channel channel) noexcept;
std::optional<Channel> parse_channel(std::string_view value) noexcept;

struct Version {
  std::uint32_t major{};
  std::uint32_t minor{};
  std::uint32_t patch{};

  static std::optional<Version> parse(std::string_view value) noexcept;
  std::string string() const;

  friend bool operator==(const Version&, const Version&) = default;
  friend auto operator<=>(const Version&, const Version&) = default;
};

struct Validation {
  bool valid{};
  std::string reason;

  explicit operator bool() const noexcept { return valid; }
};

struct SignatureMetadata {
  std::string algorithm;
  std::string key_id;
  std::string signed_checksum;
  std::string signature_hex;

  friend bool operator==(const SignatureMetadata&,
                         const SignatureMetadata&) = default;
};

struct Package {
  std::string id;
  Version version;
  Channel channel{Channel::stable};
  std::string device_model;
  std::string checksum_sha256;
  std::uint64_t size_bytes{};
  SignatureMetadata signature;

  friend bool operator==(const Package&, const Package&) = default;
};

// Checks metadata shape and consistency only; no cryptographic verification occurs.
Validation validate_signature_metadata(const Package& package);
Validation validate_package(const Package& package);

struct DeviceProfile {
  std::string model{"Raspberry Pi 5"};
  Version installed_version{};
  Channel channel{Channel::stable};
  std::string installed_checksum;
  bool allow_downgrade{};
  std::string template_name{"safe-stable"};

  friend bool operator==(const DeviceProfile&, const DeviceProfile&) = default;
};

Validation validate_profile(const DeviceProfile& profile);

struct CheckResult {
  bool allowed{};
  std::string reason;
};

CheckResult check_update(const DeviceProfile& profile, const Package& package);

struct RollbackPlan {
  bool possible{};
  Version from_version;
  Version target_version;
  Channel target_channel{Channel::stable};
  std::string target_checksum;
  std::string reason;
};

RollbackPlan plan_rollback(const DeviceProfile& profile,
                           const Package& candidate);

enum class SortBy { id, version, channel };

struct SearchQuery {
  std::string text;
  std::optional<Channel> channel;
  std::string device_model;
  SortBy sort{SortBy::id};
  bool descending{};
};

struct SearchPreset {
  std::string name;
  SearchQuery query;
};

const std::vector<SearchPreset>& search_presets() noexcept;
const SearchPreset* find_search_preset(std::string_view name) noexcept;

struct ProfileTemplate {
  std::string name;
  Channel channel{Channel::stable};
  bool allow_downgrade{};
  bool require_signature_metadata{true};
};

const std::vector<ProfileTemplate>& profile_templates() noexcept;
const ProfileTemplate* find_profile_template(std::string_view name) noexcept;
bool apply_profile_template(DeviceProfile& profile,
                            std::string_view template_name);

class PackageRegistry {
 public:
  Validation add(Package package);
  bool erase(std::string_view id);
  const Package* find(std::string_view id) const noexcept;
  std::size_t size() const noexcept;
  std::vector<Package> all() const;
  std::vector<Package> search(const SearchQuery& query = {}) const;
  Validation import_encoded(std::string_view encoded);

 private:
  std::map<std::string, Package, std::less<>> packages_;
};

std::string encode_package(const Package& package);
std::string export_package(const Package& package);
std::optional<Package> decode_package(std::string_view encoded);

std::string encode_profile(const DeviceProfile& profile);
std::optional<DeviceProfile> decode_profile(std::string_view encoded);

}  // namespace lumen::usbupd

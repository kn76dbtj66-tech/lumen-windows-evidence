#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::usbaudpi {

enum class SampleFormat { s16le, s24le, s32le, f32le };
enum class ClockMode { interface_clock, director_clock };

struct StreamConfig {
    std::uint32_t sample_rate_hz{48000};
    std::uint8_t channels{2};
    SampleFormat format{SampleFormat::f32le};
    std::uint32_t period_frames{256};
    std::uint32_t buffer_periods{4};
    friend bool operator==(const StreamConfig&, const StreamConfig&) = default;
};

struct LevelConfig {
    double gain_db{0.0};
    double target_peak_dbfs{-1.0};
    std::uint32_t meter_window_ms{100};
    friend bool operator==(const LevelConfig&, const LevelConfig&) = default;
};

struct ClockConfig {
    ClockMode mode{ClockMode::interface_clock};
    double drift_ppm{0.0};
    friend bool operator==(const ClockConfig&, const ClockConfig&) = default;
};

struct Device {
    std::string id;
    std::string name;
    std::uint16_t vendor_id{0};
    std::uint16_t product_id{0};
    bool enabled{true};
    friend bool operator==(const Device&, const Device&) = default;
};

struct Profile {
    std::string id;
    std::string name;
    std::string device_id;
    StreamConfig config;
    LevelConfig level;
    ClockConfig clock;
    std::vector<std::string> tags;
    friend bool operator==(const Profile&, const Profile&) = default;
};

std::vector<std::string> validate_stream_config(const StreamConfig& config);
std::vector<std::string> validate_level_config(const LevelConfig& config);
std::vector<std::string> validate_clock_config(const ClockConfig& config);
std::vector<std::string> validate_profile(const Profile& profile);

class ProfileRegistry {
public:
    bool upsert_device(Device device, std::string* error = nullptr);
    bool upsert_profile(Profile profile, std::string* error = nullptr);
    bool remove_device(std::string_view id);
    bool remove_profile(std::string_view id);

    const Device* find_device(std::string_view id) const;
    const Profile* find_profile(std::string_view id) const;
    std::vector<Device> devices() const;
    std::vector<Profile> profiles() const;

private:
    std::map<std::string, Device, std::less<>> devices_;
    std::map<std::string, Profile, std::less<>> profiles_;
};

enum class ProfileSort { name, id, sample_rate, channels, device_name };

struct SearchOptions {
    std::string query;
    std::optional<std::string> device_id;
    std::optional<std::uint32_t> sample_rate_hz;
    std::optional<std::uint8_t> channels;
    std::vector<std::string> required_tags;
    bool enabled_devices_only{false};
    ProfileSort sort{ProfileSort::name};
    bool descending{false};
};

std::vector<Profile> search_profiles(const ProfileRegistry& registry,
                                    const SearchOptions& options = {});

struct FallbackPolicy {
    std::vector<std::string> profile_ids;
    std::string default_profile_id;
};

std::optional<Profile> select_fallback(
    const ProfileRegistry& registry,
    const FallbackPolicy& policy,
    const std::set<std::string, std::less<>>& available_device_ids);

struct PresetTemplate {
    std::string id;
    std::string name;
    StreamConfig config;
    LevelConfig level;
    ClockConfig clock;
};

const std::vector<PresetTemplate>& preset_templates();
std::optional<Profile> profile_from_preset(std::string_view preset_id,
                                           std::string profile_id,
                                           std::string name,
                                           std::string device_id);

std::string encode_profile(const Profile& profile);
bool decode_profile(std::string_view encoded, Profile& profile,
                    std::string* error = nullptr);
std::string export_profiles(const ProfileRegistry& registry);

enum class ImportMode { replace, keep_existing, merge };

bool import_profiles(ProfileRegistry& registry, std::string_view encoded,
                     ImportMode mode = ImportMode::replace,
                     std::string* error = nullptr);

} // namespace lumen::usbaudpi

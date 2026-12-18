#include "lumen/usbaudpi/usbaudpi.hpp"

#include <cmath>
#include <iostream>
#include <set>
#include <string>

using namespace lumen::usbaudpi;

int main() {
    int checks = 0;
    int failures = 0;
#define CHECK(expression) do { \
    ++checks; \
    if (!(expression)) { \
        ++failures; \
        std::cerr << "FAIL line " << __LINE__ << ": " << #expression << '\n'; \
    } \
} while (false)

    const StreamConfig default_config;
    const LevelConfig default_level;
    const ClockConfig default_clock;
    CHECK(validate_stream_config(default_config).empty());
    CHECK(validate_level_config(default_level).empty());
    CHECK(validate_clock_config(default_clock).empty());

    StreamConfig invalid_config = default_config;
    invalid_config.sample_rate_hz = 12345;
    invalid_config.period_frames = 255;
    CHECK(validate_stream_config(invalid_config).size() == 2);
    LevelConfig invalid_level = default_level;
    invalid_level.gain_db = 25.0;
    CHECK(!validate_level_config(invalid_level).empty());
    ClockConfig invalid_clock = default_clock;
    invalid_clock.drift_ppm = 501.0;
    CHECK(!validate_clock_config(invalid_clock).empty());

    ProfileRegistry registry;
    Device primary{"dev-a", "Primary Mic", 0x1234, 0x5678, true};
    Device disabled{"dev-b", "Disabled mic", 0x1111, 0x2222, false};
    CHECK(registry.upsert_device(primary));
    CHECK(registry.upsert_device(disabled));

    Profile first;
    first.id = "p\"1";
    first.name = "A\nMic";
    first.device_id = "dev-a";
    first.tags = {"usb", "voice"};
    const std::string encoded = encode_profile(first);
    const std::string expected =
        "{\"clock\":{\"drift_ppm\":0,\"mode\":\"interface\"},"
        "\"config\":{\"buffer_periods\":4,\"channels\":2,\"format\":\"f32le\","
        "\"period_frames\":256,\"sample_rate_hz\":48000},"
        "\"device_id\":\"dev-a\",\"id\":\"p\\\"1\","
        "\"level\":{\"gain_db\":0,\"meter_window_ms\":100,"
        "\"target_peak_dbfs\":-1},\"name\":\"A\\nMic\","
        "\"tags\":[\"usb\",\"voice\"]}";
    CHECK(encoded == expected);

    Profile decoded;
    std::string error;
    CHECK(decode_profile(encoded, decoded, &error));
    CHECK(decoded == first);
    CHECK(!decode_profile("{bad", decoded, &error));
    CHECK(!error.empty());

    CHECK(registry.upsert_profile(first));
    Profile second = first;
    second.id = "p2";
    second.name = "Aux";
    second.device_id = "dev-b";
    second.config.sample_rate_hz = 96000;
    second.config.channels = 1;
    second.tags = {"monitor"};
    CHECK(registry.upsert_profile(second));

    const auto all = search_profiles(registry);
    CHECK(all.size() == 2);
    CHECK(all.front().id == first.id);
    SearchOptions enabled_only;
    enabled_only.enabled_devices_only = true;
    CHECK(search_profiles(registry, enabled_only).size() == 1);
    SearchOptions query;
    query.query = "disabled";
    const auto matches = search_profiles(registry, query);
    CHECK(matches.size() == 1);
    CHECK(matches.front().id == "p2");
    SearchOptions rate;
    rate.sample_rate_hz = 96000;
    rate.sort = ProfileSort::sample_rate;
    CHECK(search_profiles(registry, rate).size() == 1);

    FallbackPolicy policy{{"p2", first.id}, first.id};
    const std::set<std::string, std::less<>> ready{"dev-a", "dev-b"};
    const auto selected = select_fallback(registry, policy, ready);
    CHECK(selected.has_value());
    CHECK(selected->id == first.id);
    const std::set<std::string, std::less<>> disabled_only{"dev-b"};
    CHECK(!select_fallback(registry, policy, disabled_only).has_value());

    CHECK(!registry.remove_device("dev-a"));
    CHECK(registry.remove_profile("p2"));
    CHECK(registry.remove_device("dev-b"));

    ProfileRegistry imported;
    CHECK(imported.upsert_device(primary));
    CHECK(imported.upsert_device(disabled));
    const std::string export_data = export_profiles(registry);
    CHECK(import_profiles(imported, export_data));
    CHECK(export_profiles(imported) == export_data);
    CHECK(imported.profiles().size() == 1);

    ProfileRegistry merged;
    CHECK(merged.upsert_device(primary));
    Profile local = first;
    local.name = "Local";
    local.tags = {"local", "usb"};
    CHECK(merged.upsert_profile(local));
    Profile remote = first;
    remote.name = "Imported";
    remote.tags = {"usb", "remote"};
    CHECK(import_profiles(merged, "[" + encode_profile(remote) + "]",
                          ImportMode::merge));
    const Profile* merged_profile = merged.find_profile(first.id);
    CHECK(merged_profile != nullptr);
    CHECK(merged_profile->name == "Imported");
    CHECK((merged_profile->tags ==
           std::vector<std::string>{"local", "usb", "remote"}));

    ProfileRegistry kept;
    CHECK(kept.upsert_device(primary));
    CHECK(kept.upsert_profile(local));
    CHECK(import_profiles(kept, "[" + encode_profile(remote) + "]",
                          ImportMode::keep_existing));
    CHECK(kept.find_profile(first.id)->name == "Local");

    Profile missing_device = remote;
    missing_device.id = "missing-device";
    missing_device.device_id = "unknown";
    const std::size_t before = kept.profiles().size();
    CHECK(!import_profiles(kept, "[" + encode_profile(missing_device) + "]"));
    CHECK(kept.profiles().size() == before);

    const auto preset = profile_from_preset(
        "voice_mono", "preset-profile", "Voice", "dev-a");
    CHECK(preset.has_value());
    CHECK(preset->config.channels == 1);
    CHECK(!profile_from_preset("unknown", "x", "X", "dev-a").has_value());
    CHECK(!preset_templates().empty());

#undef CHECK
    if (failures != 0) {
        std::cout << "CHECK FAIL " << failures << "/" << checks << '\n';
        return 1;
    }
    std::cout << "CHECK PASS " << checks << "/" << checks << '\n';
    return 0;
}

#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::pisoak {

struct Thresholds {
    double maximum_temperature_c = 85.0;
    double maximum_rise_c = 60.0;
    double warning_temperature_c = 75.0;
    bool operator==(const Thresholds&) const = default;
};

struct Profile {
    std::string name = "Grand Chief";
    int duration_minutes = 120;
    int sample_interval_minutes = 5;
    double ambient_c = 25.0;
    double target_c = 82.0;
    Thresholds thresholds{};
    bool operator==(const Profile&) const = default;
};

struct Campaign {
    std::string id;
    std::string name;
    std::string notes;
    Profile profile;
    bool operator==(const Campaign&) const = default;
};

struct SoakTemplate {
    std::string id;
    std::string name;
    std::string notes;
    Profile profile;
    bool operator==(const SoakTemplate&) const = default;
};

enum class SearchScope { Id, Name, Notes, Profile, All };
enum class SortKey { Id, Name, Duration, TargetTemperature };
enum class ImportMode { Merge, Replace };

struct SearchFilter {
    std::string query;
    SearchScope scope = SearchScope::All;
    std::optional<int> minimum_duration_minutes;
    std::optional<int> maximum_duration_minutes;
    std::optional<double> maximum_target_c;
    SortKey sort = SortKey::Name;
    bool descending = false;
};

struct ThermalSample {
    int minute = 0;
    double temperature_c = 0.0;
    bool operator==(const ThermalSample&) const = default;
};

struct ThermalReport {
    bool valid = false;
    bool passed = false;
    std::size_t sample_count = 0;
    double peak_c = 0.0;
    double rise_c = 0.0;
    int peak_minute = 0;
    std::vector<std::string> warnings;
    std::vector<std::string> violations;
};

bool valid_profile(const Profile& profile);
bool valid_campaign(const Campaign& campaign);

std::vector<Profile> presets();
std::vector<SoakTemplate> templates();
std::optional<Campaign> create_campaign_from_template(
    std::string_view campaign_id, std::string_view template_id);

std::string encode_profile(const Profile& profile);
std::optional<Profile> decode_profile(std::string_view encoded);

std::vector<ThermalSample> make_thermal_series(const Profile& profile);
ThermalReport check_thermal(const std::vector<ThermalSample>& samples,
                            const Thresholds& thresholds);
std::string render_report(const Campaign& campaign,
                          const ThermalReport& report);

class CampaignRegistry {
public:
    bool upsert(Campaign campaign);
    std::optional<Campaign> find(std::string_view id) const;
    bool erase(std::string_view id);
    std::vector<Campaign> search(const SearchFilter& filter = {}) const;
    std::size_t size() const;
    std::string export_text() const;
    bool import_text(std::string_view text, ImportMode mode = ImportMode::Merge,
                     std::string* error = nullptr);

private:
    std::map<std::string, Campaign, std::less<>> campaigns_;
};

}  // namespace lumen::pisoak

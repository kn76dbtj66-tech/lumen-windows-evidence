#include "lumen/pisoak/pisoak.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <iomanip>
#include <limits>
#include <locale>
#include <map>
#include <sstream>
#include <string>
#include <system_error>
#include <utility>

namespace lumen::pisoak {
namespace {

constexpr int kMaximumDurationMinutes = 7 * 24 * 60;

bool valid_thresholds(const Thresholds& thresholds) {
    return std::isfinite(thresholds.maximum_temperature_c) &&
           std::isfinite(thresholds.maximum_rise_c) &&
           std::isfinite(thresholds.warning_temperature_c) &&
           thresholds.maximum_rise_c >= 0.0 &&
           thresholds.warning_temperature_c <= thresholds.maximum_temperature_c;
}

std::string encode_component(std::string_view value) {
    static constexpr char digits[] = "0123456789ABCDEF";
    std::string result;
    for (const unsigned char c : value) {
        const bool unreserved =
            (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.';
        if (unreserved) {
            result.push_back(static_cast<char>(c));
        } else {
            result.push_back('%');
            result.push_back(digits[c >> 4]);
            result.push_back(digits[c & 0x0F]);
        }
    }
    return result;
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    return -1;
}

std::optional<std::string> decode_component(std::string_view value) {
    std::string result;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '%') {
            result.push_back(value[i]);
            continue;
        }
        if (i + 2 >= value.size()) {
            return std::nullopt;
        }
        const int high = hex_value(value[i + 1]);
        const int low = hex_value(value[i + 2]);
        if (high < 0 || low < 0) {
            return std::nullopt;
        }
        result.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    return result;
}

bool parse_integer(std::string_view value, int& output) {
    const auto result = std::from_chars(value.data(), value.data() + value.size(), output);
    return result.ec == std::errc{} && result.ptr == value.data() + value.size();
}

bool parse_double(std::string_view value, double& output) {
    const auto result = std::from_chars(value.data(), value.data() + value.size(),
                                        output, std::chars_format::general);
    return result.ec == std::errc{} && result.ptr == value.data() + value.size() &&
           std::isfinite(output);
}

std::string lower_ascii(std::string_view value) {
    std::string result(value);
    for (char& c : result) {
        if (c >= 'A' && c <= 'Z') {
            c = static_cast<char>(c - 'A' + 'a');
        }
    }
    return result;
}

bool contains_text(std::string_view text, std::string_view query) {
    return lower_ascii(text).find(lower_ascii(query)) != std::string::npos;
}

bool matches_query(const Campaign& campaign, const SearchFilter& filter) {
    if (filter.query.empty()) {
        return true;
    }
    switch (filter.scope) {
        case SearchScope::Id:
            return contains_text(campaign.id, filter.query);
        case SearchScope::Name:
            return contains_text(campaign.name, filter.query);
        case SearchScope::Notes:
            return contains_text(campaign.notes, filter.query);
        case SearchScope::Profile:
            return contains_text(campaign.profile.name, filter.query);
        case SearchScope::All:
            return contains_text(campaign.id, filter.query) ||
                   contains_text(campaign.name, filter.query) ||
                   contains_text(campaign.notes, filter.query) ||
                   contains_text(campaign.profile.name, filter.query);
    }
    return false;
}

}  // namespace

bool valid_profile(const Profile& profile) {
    return !profile.name.empty() && profile.duration_minutes >= 2 &&
           profile.duration_minutes <= kMaximumDurationMinutes &&
           profile.sample_interval_minutes > 0 &&
           profile.sample_interval_minutes <= profile.duration_minutes &&
           std::isfinite(profile.ambient_c) && std::isfinite(profile.target_c) &&
           profile.target_c >= profile.ambient_c && valid_thresholds(profile.thresholds);
}

bool valid_campaign(const Campaign& campaign) {
    return !campaign.id.empty() && !campaign.name.empty() && valid_profile(campaign.profile);
}

std::vector<Profile> presets() {
    return {
        {"Grand Chief", 120, 5, 25.0, 82.0, {85.0, 60.0, 75.0}},
        {"Quick Thermal Check", 60, 2, 24.0, 78.0, {82.0, 58.0, 72.0}},
        {"Extended Stability", 1440, 10, 23.0, 80.0, {84.0, 60.0, 74.0}},
    };
}

std::vector<SoakTemplate> templates() {
    const auto profiles = presets();
    return {
        {"grand-chief-pi5", "Grand Chief Pi 5 Soak",
         "Synthetic local demo soak template.", profiles[0]},
        {"quick-check", "Quick Thermal Check",
         "Short synthetic thermal check.", profiles[1]},
        {"extended-stability", "Extended Stability Soak",
         "Long synthetic stability soak.", profiles[2]},
    };
}

std::optional<Campaign> create_campaign_from_template(
    std::string_view campaign_id, std::string_view template_id) {
    for (const auto& item : templates()) {
        if (std::string_view(item.id) == template_id) {
            Campaign campaign{std::string(campaign_id), item.name, item.notes,
                              item.profile};
            if (valid_campaign(campaign)) {
                return campaign;
            }
            return std::nullopt;
        }
    }
    return std::nullopt;
}

std::string encode_profile(const Profile& profile) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << std::setprecision(std::numeric_limits<double>::max_digits10)
        << "ambient_c=" << profile.ambient_c
        << ";duration_minutes=" << profile.duration_minutes
        << ";interval_minutes=" << profile.sample_interval_minutes
        << ";name=" << encode_component(profile.name)
        << ";target_c=" << profile.target_c
        << ";threshold_max_rise_c=" << profile.thresholds.maximum_rise_c
        << ";threshold_max_temp_c=" << profile.thresholds.maximum_temperature_c
        << ";threshold_warning_c=" << profile.thresholds.warning_temperature_c;
    return out.str();
}

std::optional<Profile> decode_profile(std::string_view encoded) {
    std::map<std::string, std::string, std::less<>> values;
    std::size_t start = 0;
    while (start < encoded.size()) {
        const auto end = encoded.find(';', start);
        const auto token = encoded.substr(
            start, end == std::string_view::npos ? encoded.size() - start : end - start);
        const auto equals = token.find('=');
        if (equals == std::string_view::npos || equals == 0) {
            return std::nullopt;
        }
        auto decoded = decode_component(token.substr(equals + 1));
        if (!decoded ||
            !values.emplace(std::string(token.substr(0, equals)), std::move(*decoded)).second) {
            return std::nullopt;
        }
        if (end == std::string_view::npos) {
            start = encoded.size();
        } else {
            start = end + 1;
        }
    }
    if (values.size() != 8) {
        return std::nullopt;
    }

    const auto get = [&values](std::string_view key) -> std::string_view {
        const auto it = values.find(key);
        return it == values.end() ? std::string_view{} : std::string_view(it->second);
    };

    Profile profile;
    std::string name(get("name"));
    if (name.empty() ||
        !parse_integer(get("duration_minutes"), profile.duration_minutes) ||
        !parse_integer(get("interval_minutes"), profile.sample_interval_minutes) ||
        !parse_double(get("ambient_c"), profile.ambient_c) ||
        !parse_double(get("target_c"), profile.target_c) ||
        !parse_double(get("threshold_max_rise_c"), profile.thresholds.maximum_rise_c) ||
        !parse_double(get("threshold_max_temp_c"), profile.thresholds.maximum_temperature_c) ||
        !parse_double(get("threshold_warning_c"), profile.thresholds.warning_temperature_c)) {
        return std::nullopt;
    }
    profile.name = std::move(name);
    if (!valid_profile(profile)) {
        return std::nullopt;
    }
    return profile;
}

std::vector<ThermalSample> make_thermal_series(const Profile& profile) {
    if (!valid_profile(profile)) {
        return {};
    }

    std::vector<int> minutes;
    for (int minute = 0; minute <= profile.duration_minutes;
         minute += profile.sample_interval_minutes) {
        minutes.push_back(minute);
    }
    if (minutes.back() != profile.duration_minutes) {
        minutes.push_back(profile.duration_minutes);
    }
    minutes.push_back(profile.duration_minutes / 2);
    std::sort(minutes.begin(), minutes.end());
    minutes.erase(std::unique(minutes.begin(), minutes.end()), minutes.end());

    std::vector<ThermalSample> samples;
    samples.reserve(minutes.size());
    for (const int minute : minutes) {
        const double position =
            static_cast<double>(minute) / static_cast<double>(profile.duration_minutes);
        double fraction = 1.0;
        if (position < 0.25) {
            fraction = position * 4.0;
        } else if (position > 0.75) {
            fraction = (1.0 - position) * 4.0;
        }
        const double temperature =
            profile.ambient_c + (profile.target_c - profile.ambient_c) * fraction;
        samples.push_back({minute, temperature});
    }
    return samples;
}

ThermalReport check_thermal(const std::vector<ThermalSample>& samples,
                            const Thresholds& thresholds) {
    ThermalReport report;
    report.sample_count = samples.size();
    if (!valid_thresholds(thresholds)) {
        report.violations.emplace_back("Invalid thermal thresholds.");
        return report;
    }
    if (samples.empty()) {
        report.violations.emplace_back("Thermal series is empty.");
        return report;
    }
    for (std::size_t i = 0; i < samples.size(); ++i) {
        if (samples[i].minute < 0 || !std::isfinite(samples[i].temperature_c) ||
            (i > 0 && samples[i].minute <= samples[i - 1].minute)) {
            report.violations.emplace_back("Thermal series must be finite and ordered.");
            return report;
        }
    }

    report.valid = true;
    report.peak_c = samples.front().temperature_c;
    report.peak_minute = samples.front().minute;
    for (const auto& sample : samples) {
        if (sample.temperature_c > report.peak_c) {
            report.peak_c = sample.temperature_c;
            report.peak_minute = sample.minute;
        }
    }
    report.rise_c = report.peak_c - samples.front().temperature_c;
    if (report.peak_c > thresholds.warning_temperature_c) {
        report.warnings.emplace_back("Warning temperature threshold exceeded.");
    }
    if (report.peak_c > thresholds.maximum_temperature_c) {
        report.violations.emplace_back("Maximum temperature exceeded.");
    }
    if (report.rise_c > thresholds.maximum_rise_c) {
        report.violations.emplace_back("Maximum temperature rise exceeded.");
    }
    report.passed = report.violations.empty();
    return report;
}

std::string render_report(const Campaign& campaign, const ThermalReport& report) {
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "LUMEN Pi 5 Soak Report\n"
        << "Campaign: " << campaign.id << " | " << campaign.name << '\n'
        << "Profile: " << campaign.profile.name << '\n'
        << "Samples: " << report.sample_count << '\n';
    if (report.valid) {
        out << std::fixed << std::setprecision(2)
            << "Peak: " << report.peak_c << " C @ " << report.peak_minute << " min\n"
            << "Rise: " << report.rise_c << " C\n";
    }
    out << "Status: "
        << (!report.valid ? "INVALID" : (report.passed ? "PASS" : "FAIL")) << '\n';
    out << "Warnings:";
    if (report.warnings.empty()) {
        out << " none\n";
    } else {
        out << '\n';
        for (const auto& warning : report.warnings) {
            out << " - " << warning << '\n';
        }
    }
    out << "Violations:";
    if (report.violations.empty()) {
        out << " none\n";
    } else {
        out << '\n';
        for (const auto& violation : report.violations) {
            out << " - " << violation << '\n';
        }
    }
    return out.str();
}

bool CampaignRegistry::upsert(Campaign campaign) {
    if (!valid_campaign(campaign)) {
        return false;
    }
    campaigns_.insert_or_assign(campaign.id, std::move(campaign));
    return true;
}

std::optional<Campaign> CampaignRegistry::find(std::string_view id) const {
    const auto it = campaigns_.find(id);
    if (it == campaigns_.end()) {
        return std::nullopt;
    }
    return it->second;
}

bool CampaignRegistry::erase(std::string_view id) {
    return campaigns_.erase(std::string(id)) != 0;
}

std::vector<Campaign> CampaignRegistry::search(const SearchFilter& filter) const {
    std::vector<Campaign> results;
    for (const auto& [id, campaign] : campaigns_) {
        static_cast<void>(id);
        const int duration = campaign.profile.duration_minutes;
        if ((filter.minimum_duration_minutes &&
             duration < *filter.minimum_duration_minutes) ||
            (filter.maximum_duration_minutes &&
             duration > *filter.maximum_duration_minutes) ||
            (filter.maximum_target_c && campaign.profile.target_c > *filter.maximum_target_c) ||
            !matches_query(campaign, filter)) {
            continue;
        }
        results.push_back(campaign);
    }

    std::sort(results.begin(), results.end(), [&filter](const Campaign& left,
                                                        const Campaign& right) {
        int order = 0;
        switch (filter.sort) {
            case SortKey::Id:
                order = std::string_view(left.id).compare(right.id);
                break;
            case SortKey::Name:
                order = std::string_view(left.name).compare(right.name);
                break;
            case SortKey::Duration:
                order = left.profile.duration_minutes < right.profile.duration_minutes
                            ? -1
                            : (left.profile.duration_minutes > right.profile.duration_minutes
                                   ? 1
                                   : 0);
                break;
            case SortKey::TargetTemperature:
                order = left.profile.target_c < right.profile.target_c
                            ? -1
                            : (left.profile.target_c > right.profile.target_c ? 1 : 0);
                break;
        }
        if (order == 0) {
            order = std::string_view(left.id).compare(right.id);
        }
        return filter.descending ? order > 0 : order < 0;
    });
    return results;
}

std::size_t CampaignRegistry::size() const {
    return campaigns_.size();
}

std::string CampaignRegistry::export_text() const {
    std::ostringstream out;
    for (const auto& [id, campaign] : campaigns_) {
        out << "campaign\t" << encode_component(id) << '\t'
            << encode_component(campaign.name) << '\t'
            << encode_component(campaign.notes) << '\t'
            << encode_profile(campaign.profile) << '\n';
    }
    return out.str();
}

bool CampaignRegistry::import_text(std::string_view text, ImportMode mode,
                                   std::string* error) {
    const auto fail = [error](std::string message) {
        if (error != nullptr) {
            *error = std::move(message);
        }
        return false;
    };

    std::map<std::string, Campaign, std::less<>> imported;
    std::size_t start = 0;
    while (start < text.size()) {
        const auto end = text.find('\n', start);
        auto line = text.substr(
            start, end == std::string_view::npos ? text.size() - start : end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        if (!line.empty()) {
            std::vector<std::string_view> fields;
            std::size_t field_start = 0;
            while (true) {
                const auto tab = line.find('\t', field_start);
                fields.push_back(line.substr(
                    field_start, tab == std::string_view::npos
                                     ? line.size() - field_start
                                     : tab - field_start));
                if (tab == std::string_view::npos) {
                    break;
                }
                field_start = tab + 1;
            }
            if (fields.size() != 5 || fields[0] != "campaign") {
                return fail("Malformed campaign row.");
            }
            auto id = decode_component(fields[1]);
            auto name = decode_component(fields[2]);
            auto notes = decode_component(fields[3]);
            auto profile = decode_profile(fields[4]);
            if (!id || !name || !notes || !profile) {
                return fail("Invalid campaign encoding or profile.");
            }
            Campaign campaign{std::move(*id), std::move(*name), std::move(*notes),
                              std::move(*profile)};
            if (!valid_campaign(campaign)) {
                return fail("Invalid campaign data.");
            }
            const std::string key = campaign.id;
            if (!imported.emplace(key, std::move(campaign)).second) {
                return fail("Duplicate campaign id.");
            }
        }
        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
    }

    auto updated = mode == ImportMode::Replace
                       ? std::map<std::string, Campaign, std::less<>>{}
                       : campaigns_;
    for (const auto& [id, campaign] : imported) {
        updated.insert_or_assign(id, campaign);
    }
    campaigns_.swap(updated);
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

}  // namespace lumen::pisoak

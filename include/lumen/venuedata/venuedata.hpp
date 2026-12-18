#pragma once

#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::venuedata {

struct VenueProfile {
    std::string name{"Default"};
    std::string coordinate_system{"right-handed-z-up"};
    double units_per_meter{1.0};
    bool mirrored_x{false};

    friend bool operator==(const VenueProfile&, const VenueProfile&) = default;
};

struct Zone {
    std::string id;
    std::string name;
    std::string role;
    double x_m{0.0};
    double y_m{0.0};
    double z_m{0.0};
    double width_m{1.0};
    double depth_m{1.0};
    double height_m{1.0};

    friend bool operator==(const Zone&, const Zone&) = default;
};

struct Venue {
    std::string id;
    std::string name;
    VenueProfile profile;
    double width_m{1.0};
    double depth_m{1.0};
    double height_m{1.0};
    std::string notes;
    std::vector<Zone> zones;

    friend bool operator==(const Venue&, const Venue&) = default;
};

bool validate_profile(const VenueProfile& profile, std::string* error = nullptr);
bool validate(const Venue& venue, std::string* error = nullptr);

std::optional<std::string> encode_profile(
    const VenueProfile& profile, std::string* error = nullptr);
bool decode_profile(
    std::string_view encoded, VenueProfile& profile, std::string* error = nullptr);

std::optional<std::string> export_venue(
    const Venue& venue, std::string* error = nullptr);
bool import_venue(
    std::string_view encoded, Venue& venue, std::string* error = nullptr);

struct NumericRange {
    std::optional<double> minimum;
    std::optional<double> maximum;
};

enum class SortField {
    Id,
    Name,
    Width,
    Depth,
    Height
};

struct SearchOptions {
    std::string query;
    NumericRange width_m;
    NumericRange depth_m;
    NumericRange height_m;
    SortField sort_by{SortField::Name};
    bool descending{false};
};

class VenueRegistry {
public:
    bool add(Venue venue, std::string* error = nullptr);
    bool upsert(Venue venue, std::string* error = nullptr);
    bool erase(std::string_view id);
    const Venue* find(std::string_view id) const;
    std::vector<Venue> all() const;
    std::vector<Venue> search(const SearchOptions& options = {}) const;
    std::size_t size() const noexcept;

private:
    std::map<std::string, Venue, std::less<>> venues_;
};

struct VenueTemplate {
    std::string id;
    std::string name;
    std::string description;
    Venue blueprint;
};

class TemplateLibrary {
public:
    bool add(VenueTemplate venue_template, std::string* error = nullptr);
    bool erase(std::string_view id);
    const VenueTemplate* find(std::string_view id) const;
    std::vector<VenueTemplate> all() const;
    std::optional<Venue> instantiate(
        std::string_view template_id,
        std::string venue_id,
        std::string venue_name,
        std::string* error = nullptr) const;
    std::size_t size() const noexcept;

private:
    std::map<std::string, VenueTemplate, std::less<>> templates_;
};

std::vector<VenueTemplate> built_in_presets();

}  // namespace lumen::venuedata

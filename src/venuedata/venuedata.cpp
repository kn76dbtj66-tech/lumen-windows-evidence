#include "lumen/venuedata/venuedata.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <set>
#include <sstream>
#include <system_error>
#include <utility>

namespace lumen::venuedata {
namespace {

void clear_error(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

bool fail(std::string* error, std::string_view message) {
    if (error != nullptr) {
        error->assign(message.data(), message.size());
    }
    return false;
}

bool nonempty(std::string_view value) {
    return !value.empty();
}

std::string format_double(double value) {
    std::array<char, 64> buffer{};
    const auto result = std::to_chars(
        buffer.data(), buffer.data() + buffer.size(), value,
        std::chars_format::general, std::numeric_limits<double>::max_digits10);
    if (result.ec != std::errc{}) {
        return {};
    }
    return std::string(buffer.data(), result.ptr);
}

bool parse_double(std::string_view text, double& value) {
    if (text.empty()) {
        return false;
    }
    double parsed = 0.0;
    const auto result = std::from_chars(
        text.data(), text.data() + text.size(), parsed, std::chars_format::general);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
        !std::isfinite(parsed)) {
        return false;
    }
    value = parsed;
    return true;
}

bool parse_size(std::string_view text, std::size_t& value) {
    if (text.empty()) {
        return false;
    }
    std::size_t parsed = 0;
    const auto result = std::from_chars(
        text.data(), text.data() + text.size(), parsed);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return false;
    }
    value = parsed;
    return true;
}

bool parse_bool(std::string_view text, bool& value) {
    if (text == "0") {
        value = false;
        return true;
    }
    if (text == "1") {
        value = true;
        return true;
    }
    return false;
}

bool safe_byte(unsigned char value) {
    return (value >= 'A' && value <= 'Z') ||
           (value >= 'a' && value <= 'z') ||
           (value >= '0' && value <= '9') ||
           value == '-' || value == '_' || value == '.' || value == '~';
}

std::string percent_encode(std::string_view text) {
    constexpr char digits[] = "0123456789ABCDEF";
    std::string encoded;
    for (const char raw : text) {
        const auto value = static_cast<unsigned char>(raw);
        if (safe_byte(value)) {
            encoded.push_back(static_cast<char>(value));
        } else {
            encoded.push_back('%');
            encoded.push_back(digits[value >> 4U]);
            encoded.push_back(digits[value & 0x0FU]);
        }
    }
    return encoded;
}

int hex_value(char value) {
    if (value >= '0' && value <= '9') {
        return value - '0';
    }
    if (value >= 'A' && value <= 'F') {
        return value - 'A' + 10;
    }
    if (value >= 'a' && value <= 'f') {
        return value - 'a' + 10;
    }
    return -1;
}

bool percent_decode(std::string_view text, std::string& decoded) {
    std::string result;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '%') {
            result.push_back(text[i]);
            continue;
        }
        if (i + 2 >= text.size()) {
            return false;
        }
        const int high = hex_value(text[i + 1]);
        const int low = hex_value(text[i + 2]);
        if (high < 0 || low < 0) {
            return false;
        }
        result.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    decoded = std::move(result);
    return true;
}

bool read_document(
    std::string_view text,
    std::string_view expected_header,
    bool allow_zones,
    std::map<std::string, std::string, std::less<>>& fields,
    std::vector<std::string>& zones,
    std::string* error) {
    std::istringstream input{std::string(text)};
    std::string line;
    if (!std::getline(input, line)) {
        return fail(error, "document is empty");
    }
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    if (line != expected_header) {
        return fail(error, "unsupported document header");
    }

    while (std::getline(input, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            return fail(error, "blank lines are not allowed");
        }
        const auto equals = line.find('=');
        if (equals == std::string::npos || equals == 0) {
            return fail(error, "malformed field");
        }
        const std::string_view key(line.data(), equals);
        const std::string_view value(line.data() + equals + 1, line.size() - equals - 1);
        if (key == "zone" && allow_zones) {
            zones.emplace_back(value);
        } else if (!fields.emplace(std::string(key), std::string(value)).second) {
            return fail(error, "duplicate field");
        }
    }
    if (input.bad()) {
        return fail(error, "document read failed");
    }
    return true;
}

bool exact_fields(
    const std::map<std::string, std::string, std::less<>>& fields,
    std::initializer_list<std::string_view> expected) {
    if (fields.size() != expected.size()) {
        return false;
    }
    for (const auto key : expected) {
        if (fields.find(key) == fields.end()) {
            return false;
        }
    }
    return true;
}

bool get_text(
    const std::map<std::string, std::string, std::less<>>& fields,
    std::string_view key,
    std::string& value,
    std::string* error) {
    const auto found = fields.find(key);
    if (found == fields.end()) {
        return fail(error, "missing text field");
    }
    if (!percent_decode(found->second, value)) {
        return fail(error, "invalid percent escape");
    }
    return true;
}

bool get_double(
    const std::map<std::string, std::string, std::less<>>& fields,
    std::string_view key,
    double& value,
    std::string* error) {
    const auto found = fields.find(key);
    if (found == fields.end() || !parse_double(found->second, value)) {
        return fail(error, "invalid numeric field");
    }
    return true;
}

std::string ascii_lower(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (const char raw : text) {
        auto value = static_cast<unsigned char>(raw);
        if (value >= 'A' && value <= 'Z') {
            value = static_cast<unsigned char>(value + ('a' - 'A'));
        }
        result.push_back(static_cast<char>(value));
    }
    return result;
}

bool contains_folded(std::string_view text, std::string_view folded_query) {
    return ascii_lower(text).find(folded_query) != std::string::npos;
}

bool valid_range(const NumericRange& range) {
    if ((range.minimum && !std::isfinite(*range.minimum)) ||
        (range.maximum && !std::isfinite(*range.maximum))) {
        return false;
    }
    return !range.minimum || !range.maximum ||
           *range.minimum <= *range.maximum;
}

bool in_range(double value, const NumericRange& range) {
    return (!range.minimum || value >= *range.minimum) &&
           (!range.maximum || value <= *range.maximum);
}

bool parse_zone(std::string_view row, Zone& zone, std::string* error) {
    std::array<std::string_view, 9> values{};
    std::size_t start = 0;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const auto delimiter = row.find('|', start);
        if (i + 1 < values.size()) {
            if (delimiter == std::string_view::npos) {
                return fail(error, "malformed zone record");
            }
            values[i] = row.substr(start, delimiter - start);
            start = delimiter + 1;
        } else {
            if (delimiter != std::string_view::npos) {
                return fail(error, "malformed zone record");
            }
            values[i] = row.substr(start);
        }
    }

    Zone parsed;
    if (!percent_decode(values[0], parsed.id) ||
        !percent_decode(values[1], parsed.name) ||
        !percent_decode(values[2], parsed.role)) {
        return fail(error, "invalid zone text escape");
    }
    if (!parse_double(values[3], parsed.x_m) ||
        !parse_double(values[4], parsed.y_m) ||
        !parse_double(values[5], parsed.z_m) ||
        !parse_double(values[6], parsed.width_m) ||
        !parse_double(values[7], parsed.depth_m) ||
        !parse_double(values[8], parsed.height_m)) {
        return fail(error, "invalid zone dimensions");
    }
    zone = std::move(parsed);
    return true;
}

Venue make_blueprint(
    std::string id,
    std::string name,
    double width,
    double depth,
    double height,
    std::vector<Zone> zones) {
    Venue venue;
    venue.id = std::move(id);
    venue.name = std::move(name);
    venue.width_m = width;
    venue.depth_m = depth;
    venue.height_m = height;
    venue.zones = std::move(zones);
    return venue;
}

}  // namespace

bool validate_profile(const VenueProfile& profile, std::string* error) {
    clear_error(error);
    if (!nonempty(profile.name) || !nonempty(profile.coordinate_system)) {
        return fail(error, "profile name and coordinate system are required");
    }
    if (!std::isfinite(profile.units_per_meter) || profile.units_per_meter <= 0.0) {
        return fail(error, "profile units_per_meter must be finite and positive");
    }
    return true;
}

bool validate(const Venue& venue, std::string* error) {
    clear_error(error);
    if (!nonempty(venue.id) || !nonempty(venue.name)) {
        return fail(error, "venue id and name are required");
    }
    if (!validate_profile(venue.profile, error)) {
        return false;
    }
    if (!std::isfinite(venue.width_m) || venue.width_m <= 0.0 ||
        !std::isfinite(venue.depth_m) || venue.depth_m <= 0.0 ||
        !std::isfinite(venue.height_m) || venue.height_m <= 0.0) {
        return fail(error, "venue dimensions must be finite and positive");
    }

    std::set<std::string> zone_ids;
    for (const auto& zone : venue.zones) {
        if (!nonempty(zone.id) || !nonempty(zone.name) || !nonempty(zone.role)) {
            return fail(error, "zone id, name, and role are required");
        }
        if (!zone_ids.insert(zone.id).second) {
            return fail(error, "zone ids must be unique within a venue");
        }
        if (!std::isfinite(zone.x_m) || !std::isfinite(zone.y_m) ||
            !std::isfinite(zone.z_m) || zone.x_m < 0.0 ||
            zone.y_m < 0.0 || zone.z_m < 0.0 ||
            !std::isfinite(zone.width_m) || zone.width_m <= 0.0 ||
            !std::isfinite(zone.depth_m) || zone.depth_m <= 0.0 ||
            !std::isfinite(zone.height_m) || zone.height_m <= 0.0) {
            return fail(error, "zone coordinates and dimensions are invalid");
        }
        if (zone.x_m + zone.width_m > venue.width_m ||
            zone.y_m + zone.depth_m > venue.depth_m ||
            zone.z_m + zone.height_m > venue.height_m) {
            return fail(error, "zone lies outside venue bounds");
        }
    }
    return true;
}

std::optional<std::string> encode_profile(
    const VenueProfile& profile, std::string* error) {
    clear_error(error);
    if (!validate_profile(profile, error)) {
        return std::nullopt;
    }
    std::string encoded = "LUMEN-VENUE-PROFILE/1\n";
    encoded += "name=" + percent_encode(profile.name) + "\n";
    encoded += "coordinate_system=" + percent_encode(profile.coordinate_system) + "\n";
    encoded += "units_per_meter=" + format_double(profile.units_per_meter) + "\n";
    encoded += std::string("mirrored_x=") + (profile.mirrored_x ? "1\n" : "0\n");
    return encoded;
}

bool decode_profile(
    std::string_view encoded, VenueProfile& profile, std::string* error) {
    clear_error(error);
    std::map<std::string, std::string, std::less<>> fields;
    std::vector<std::string> zones;
    if (!read_document(encoded, "LUMEN-VENUE-PROFILE/1", false, fields, zones, error)) {
        return false;
    }
    if (!exact_fields(fields, {"name", "coordinate_system", "units_per_meter", "mirrored_x"})) {
        return fail(error, "profile fields do not match version 1");
    }

    VenueProfile parsed;
    if (!get_text(fields, "name", parsed.name, error) ||
        !get_text(fields, "coordinate_system", parsed.coordinate_system, error) ||
        !get_double(fields, "units_per_meter", parsed.units_per_meter, error)) {
        return false;
    }
    const auto mirrored = fields.find("mirrored_x");
    if (mirrored == fields.end() || !parse_bool(mirrored->second, parsed.mirrored_x)) {
        return fail(error, "invalid mirrored_x field");
    }
    if (!validate_profile(parsed, error)) {
        return false;
    }
    profile = std::move(parsed);
    return true;
}

std::optional<std::string> export_venue(const Venue& venue, std::string* error) {
    clear_error(error);
    if (!validate(venue, error)) {
        return std::nullopt;
    }

    std::string encoded = "LUMEN-VENUE/1\n";
    encoded += "id=" + percent_encode(venue.id) + "\n";
    encoded += "name=" + percent_encode(venue.name) + "\n";
    encoded += "profile_name=" + percent_encode(venue.profile.name) + "\n";
    encoded += "coordinate_system=" + percent_encode(venue.profile.coordinate_system) + "\n";
    encoded += "units_per_meter=" + format_double(venue.profile.units_per_meter) + "\n";
    encoded += std::string("mirrored_x=") + (venue.profile.mirrored_x ? "1\n" : "0\n");
    encoded += "width_m=" + format_double(venue.width_m) + "\n";
    encoded += "depth_m=" + format_double(venue.depth_m) + "\n";
    encoded += "height_m=" + format_double(venue.height_m) + "\n";
    encoded += "notes=" + percent_encode(venue.notes) + "\n";
    encoded += "zone_count=" + std::to_string(venue.zones.size()) + "\n";
    for (const auto& zone : venue.zones) {
        encoded += "zone=" + percent_encode(zone.id) + "|" +
                   percent_encode(zone.name) + "|" +
                   percent_encode(zone.role) + "|" +
                   format_double(zone.x_m) + "|" +
                   format_double(zone.y_m) + "|" +
                   format_double(zone.z_m) + "|" +
                   format_double(zone.width_m) + "|" +
                   format_double(zone.depth_m) + "|" +
                   format_double(zone.height_m) + "\n";
    }
    return encoded;
}

bool import_venue(std::string_view encoded, Venue& venue, std::string* error) {
    clear_error(error);
    std::map<std::string, std::string, std::less<>> fields;
    std::vector<std::string> zone_rows;
    if (!read_document(encoded, "LUMEN-VENUE/1", true, fields, zone_rows, error)) {
        return false;
    }
    if (!exact_fields(fields, {
            "id", "name", "profile_name", "coordinate_system",
            "units_per_meter", "mirrored_x", "width_m", "depth_m",
            "height_m", "notes", "zone_count"})) {
        return fail(error, "venue fields do not match version 1");
    }

    Venue parsed;
    if (!get_text(fields, "id", parsed.id, error) ||
        !get_text(fields, "name", parsed.name, error) ||
        !get_text(fields, "profile_name", parsed.profile.name, error) ||
        !get_text(fields, "coordinate_system", parsed.profile.coordinate_system, error) ||
        !get_double(fields, "units_per_meter", parsed.profile.units_per_meter, error) ||
        !get_double(fields, "width_m", parsed.width_m, error) ||
        !get_double(fields, "depth_m", parsed.depth_m, error) ||
        !get_double(fields, "height_m", parsed.height_m, error) ||
        !get_text(fields, "notes", parsed.notes, error)) {
        return false;
    }

    const auto mirrored = fields.find("mirrored_x");
    if (mirrored == fields.end() ||
        !parse_bool(mirrored->second, parsed.profile.mirrored_x)) {
        return fail(error, "invalid mirrored_x field");
    }
    std::size_t expected_zones = 0;
    const auto count = fields.find("zone_count");
    if (count == fields.end() || !parse_size(count->second, expected_zones) ||
        expected_zones != zone_rows.size()) {
        return fail(error, "zone_count does not match zone records");
    }
    parsed.zones.reserve(zone_rows.size());
    for (const auto& row : zone_rows) {
        Zone zone;
        if (!parse_zone(row, zone, error)) {
            return false;
        }
        parsed.zones.push_back(std::move(zone));
    }
    if (!validate(parsed, error)) {
        return false;
    }
    venue = std::move(parsed);
    return true;
}

bool VenueRegistry::add(Venue venue, std::string* error) {
    clear_error(error);
    if (!validate(venue, error)) {
        return false;
    }
    const std::string id = venue.id;
    if (!venues_.emplace(id, std::move(venue)).second) {
        return fail(error, "venue id already exists");
    }
    return true;
}

bool VenueRegistry::upsert(Venue venue, std::string* error) {
    clear_error(error);
    if (!validate(venue, error)) {
        return false;
    }
    const std::string id = venue.id;
    venues_.insert_or_assign(id, std::move(venue));
    return true;
}

bool VenueRegistry::erase(std::string_view id) {
    const auto found = venues_.find(id);
    if (found == venues_.end()) {
        return false;
    }
    venues_.erase(found);
    return true;
}

const Venue* VenueRegistry::find(std::string_view id) const {
    const auto found = venues_.find(id);
    return found == venues_.end() ? nullptr : &found->second;
}

std::vector<Venue> VenueRegistry::all() const {
    std::vector<Venue> result;
    result.reserve(venues_.size());
    for (const auto& entry : venues_) {
        result.push_back(entry.second);
    }
    return result;
}

std::vector<Venue> VenueRegistry::search(const SearchOptions& options) const {
    if (!valid_range(options.width_m) || !valid_range(options.depth_m) ||
        !valid_range(options.height_m)) {
        return {};
    }

    const auto query = ascii_lower(options.query);
    std::vector<Venue> result;
    for (const auto& entry : venues_) {
        const auto& venue = entry.second;
        if (!in_range(venue.width_m, options.width_m) ||
            !in_range(venue.depth_m, options.depth_m) ||
            !in_range(venue.height_m, options.height_m)) {
            continue;
        }

        bool matches = query.empty() ||
            contains_folded(venue.id, query) ||
            contains_folded(venue.name, query) ||
            contains_folded(venue.profile.name, query) ||
            contains_folded(venue.profile.coordinate_system, query) ||
            contains_folded(venue.notes, query);
        for (const auto& zone : venue.zones) {
            matches = matches || contains_folded(zone.id, query) ||
                      contains_folded(zone.name, query) ||
                      contains_folded(zone.role, query);
        }
        if (matches) {
            result.push_back(venue);
        }
    }

    const auto compare = [&options](const Venue& left, const Venue& right) {
        int order = 0;
        switch (options.sort_by) {
        case SortField::Id:
            order = left.id < right.id ? -1 : (left.id > right.id ? 1 : 0);
            break;
        case SortField::Name:
            order = left.name < right.name ? -1 : (left.name > right.name ? 1 : 0);
            break;
        case SortField::Width:
            order = left.width_m < right.width_m ? -1 :
                    (left.width_m > right.width_m ? 1 : 0);
            break;
        case SortField::Depth:
            order = left.depth_m < right.depth_m ? -1 :
                    (left.depth_m > right.depth_m ? 1 : 0);
            break;
        case SortField::Height:
            order = left.height_m < right.height_m ? -1 :
                    (left.height_m > right.height_m ? 1 : 0);
            break;
        }
        if (order != 0) {
            return options.descending ? order > 0 : order < 0;
        }
        return left.id < right.id;
    };
    std::sort(result.begin(), result.end(), compare);
    return result;
}

std::size_t VenueRegistry::size() const noexcept {
    return venues_.size();
}

bool TemplateLibrary::add(VenueTemplate venue_template, std::string* error) {
    clear_error(error);
    if (!nonempty(venue_template.id) || !nonempty(venue_template.name)) {
        return fail(error, "template id and name are required");
    }
    if (!validate(venue_template.blueprint, error)) {
        return false;
    }
    const std::string id = venue_template.id;
    if (!templates_.emplace(id, std::move(venue_template)).second) {
        return fail(error, "template id already exists");
    }
    return true;
}

bool TemplateLibrary::erase(std::string_view id) {
    const auto found = templates_.find(id);
    if (found == templates_.end()) {
        return false;
    }
    templates_.erase(found);
    return true;
}

const VenueTemplate* TemplateLibrary::find(std::string_view id) const {
    const auto found = templates_.find(id);
    return found == templates_.end() ? nullptr : &found->second;
}

std::vector<VenueTemplate> TemplateLibrary::all() const {
    std::vector<VenueTemplate> result;
    result.reserve(templates_.size());
    for (const auto& entry : templates_) {
        result.push_back(entry.second);
    }
    return result;
}

std::optional<Venue> TemplateLibrary::instantiate(
    std::string_view template_id,
    std::string venue_id,
    std::string venue_name,
    std::string* error) const {
    clear_error(error);
    const auto* source = find(template_id);
    if (source == nullptr) {
        fail(error, "template not found");
        return std::nullopt;
    }
    if (!nonempty(venue_id) || !nonempty(venue_name)) {
        fail(error, "instantiated venue id and name are required");
        return std::nullopt;
    }
    Venue result = source->blueprint;
    result.id = std::move(venue_id);
    result.name = std::move(venue_name);
    if (!validate(result, error)) {
        return std::nullopt;
    }
    return result;
}

std::size_t TemplateLibrary::size() const noexcept {
    return templates_.size();
}

std::vector<VenueTemplate> built_in_presets() {
    std::vector<VenueTemplate> presets;

    VenueTemplate theatre;
    theatre.id = "theatre";
    theatre.name = "Proscenium Theatre";
    theatre.description = "Stage, audience, and fly space starter layout.";
    theatre.blueprint = make_blueprint(
        "template-theatre", theatre.name, 24.0, 18.0, 12.0,
        {{"stage", "Stage", "performance", 4.0, 2.0, 0.0, 16.0, 8.0, 8.0},
         {"audience", "Audience", "seating", 2.0, 10.0, 0.0, 20.0, 8.0, 3.0}});
    presets.push_back(std::move(theatre));

    VenueTemplate black_box;
    black_box.id = "black-box";
    black_box.name = "Black Box";
    black_box.description = "Flexible, open performance room.";
    black_box.blueprint = make_blueprint(
        "template-black-box", black_box.name, 18.0, 18.0, 8.0,
        {{"stage", "Performance Area", "performance", 4.0, 5.0, 0.0, 10.0, 8.0, 5.0}});
    presets.push_back(std::move(black_box));

    VenueTemplate studio;
    studio.id = "studio";
    studio.name = "Compact Studio";
    studio.description = "Small studio with a single working area.";
    studio.blueprint = make_blueprint(
        "template-studio", studio.name, 12.0, 10.0, 5.0,
        {{"floor", "Studio Floor", "work", 1.0, 1.0, 0.0, 10.0, 8.0, 4.0}});
    presets.push_back(std::move(studio));

    return presets;
}

}  // namespace lumen::venuedata

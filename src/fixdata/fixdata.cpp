#include "lumen/fixdata/fixdata.hpp"

#include <algorithm>
#include <charconv>
#include <set>
#include <system_error>
#include <utility>

namespace lumen::fixdata {
namespace {

constexpr std::size_t max_catalog_entries = 10000;
constexpr std::size_t max_tags = 256;
constexpr std::size_t max_profiles = 512;
constexpr std::size_t max_channels = 512;

class Writer {
public:
    void raw(std::string_view value) {
        data_.append(value.data(), value.size());
    }

    void field(std::string_view value) {
        raw(std::to_string(value.size()));
        data_.push_back(':');
        data_.append(value.data(), value.size());
    }

    void number(std::size_t value) {
        field(std::to_string(value));
    }

    std::string take() {
        return std::move(data_);
    }

private:
    std::string data_;
};

class Reader {
public:
    explicit Reader(std::string_view input) : input_(input) {}

    bool header(std::string_view expected) {
        if (input_.substr(0, expected.size()) != expected) {
            return false;
        }
        position_ = expected.size();
        return true;
    }

    bool field(std::string& value) {
        const auto colon = input_.find(':', position_);
        if (colon == std::string_view::npos) {
            return false;
        }

        std::size_t length = 0;
        const auto parsed = std::from_chars(
            input_.data() + position_, input_.data() + colon, length);
        if (parsed.ec != std::errc{} ||
            parsed.ptr != input_.data() + colon) {
            return false;
        }

        const auto start = colon + 1;
        if (length > input_.size() - start) {
            return false;
        }

        value.assign(input_.data() + start, length);
        position_ = start + length;
        return true;
    }

    bool number(std::size_t& value) {
        std::string text;
        if (!field(text) || text.empty()) {
            return false;
        }

        const auto parsed =
            std::from_chars(text.data(), text.data() + text.size(), value);
        return parsed.ec == std::errc{} &&
               parsed.ptr == text.data() + text.size();
    }

    bool count(std::size_t& value, std::size_t maximum) {
        return number(value) && value <= maximum;
    }

    bool done() const noexcept {
        return position_ == input_.size();
    }

private:
    std::string_view input_;
    std::size_t position_{};
};

char fold_ascii(char value) noexcept {
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value + ('a' - 'A'));
    }
    return value;
}

bool equal_folded(std::string_view left, std::string_view right) noexcept {
    if (left.size() != right.size()) {
        return false;
    }
    for (std::size_t i = 0; i < left.size(); ++i) {
        if (fold_ascii(left[i]) != fold_ascii(right[i])) {
            return false;
        }
    }
    return true;
}

bool contains_folded(std::string_view value,
                     std::string_view query) noexcept {
    if (query.empty()) {
        return true;
    }
    if (query.size() > value.size()) {
        return false;
    }

    for (std::size_t start = 0; start <= value.size() - query.size(); ++start) {
        std::size_t i = 0;
        while (i < query.size() &&
               fold_ascii(value[start + i]) == fold_ascii(query[i])) {
            ++i;
        }
        if (i == query.size()) {
            return true;
        }
    }
    return false;
}

void normalize(Profile& profile) {
    std::sort(profile.channels.begin(), profile.channels.end(),
              [](const Channel& a, const Channel& b) {
                  return a.offset < b.offset;
              });
}

void normalize(Fixture& fixture) {
    std::sort(fixture.tags.begin(), fixture.tags.end());
    for (auto& profile : fixture.profiles) {
        normalize(profile);
    }
    std::sort(fixture.profiles.begin(), fixture.profiles.end(),
              [](const Profile& a, const Profile& b) {
                  return a.id < b.id;
              });
}

void normalize(FixtureTemplate& value) {
    std::sort(value.tags.begin(), value.tags.end());
    normalize(value.profile);
}

bool valid_profile(const Profile& profile) {
    if (profile.id.empty() || profile.mode.empty() ||
        profile.channels.empty() || profile.channels.size() > max_channels) {
        return false;
    }

    std::set<std::uint16_t> offsets;
    for (const auto& channel : profile.channels) {
        if (channel.offset == 0 || channel.offset > max_channels ||
            channel.name.empty() || !offsets.insert(channel.offset).second) {
            return false;
        }
    }
    return true;
}

bool valid_tags(const std::vector<std::string>& tags) {
    if (tags.size() > max_tags ||
        std::any_of(tags.begin(), tags.end(),
                    [](const std::string& tag) { return tag.empty(); })) {
        return false;
    }
    return std::adjacent_find(tags.begin(), tags.end()) == tags.end();
}

bool valid_fixture(const Fixture& fixture) {
    if (fixture.id.empty() || fixture.manufacturer.empty() ||
        fixture.model.empty() || fixture.profiles.empty() ||
        fixture.profiles.size() > max_profiles || !valid_tags(fixture.tags)) {
        return false;
    }
    for (std::size_t i = 0; i < fixture.profiles.size(); ++i) {
        if (!valid_profile(fixture.profiles[i]) ||
            (i != 0 &&
             fixture.profiles[i - 1].id == fixture.profiles[i].id)) {
            return false;
        }
    }
    return true;
}

bool valid_template(const FixtureTemplate& value) {
    return !value.id.empty() && !value.name.empty() &&
           !value.manufacturer.empty() && !value.model.empty() &&
           valid_tags(value.tags) && valid_profile(value.profile);
}

bool valid_preset(const Preset& value) {
    return !value.id.empty() && !value.name.empty();
}

std::string encode_fixture(const Fixture& fixture) {
    Writer writer;
    writer.raw("LFE1");
    writer.field(fixture.id);
    writer.field(fixture.manufacturer);
    writer.field(fixture.model);
    writer.number(fixture.tags.size());
    for (const auto& tag : fixture.tags) {
        writer.field(tag);
    }
    writer.number(fixture.profiles.size());
    for (const auto& profile : fixture.profiles) {
        writer.field(encode_profile(profile));
    }
    return writer.take();
}

std::string encode_template(const FixtureTemplate& value) {
    Writer writer;
    writer.raw("LFT1");
    writer.field(value.id);
    writer.field(value.name);
    writer.field(value.manufacturer);
    writer.field(value.model);
    writer.number(value.tags.size());
    for (const auto& tag : value.tags) {
        writer.field(tag);
    }
    writer.field(encode_profile(value.profile));
    return writer.take();
}

std::string encode_preset(const Preset& value) {
    Writer writer;
    writer.raw("LFR1");
    writer.field(value.id);
    writer.field(value.name);
    writer.field(value.filter.query);
    writer.field(value.filter.manufacturer);
    writer.field(value.filter.tag);
    return writer.take();
}

bool parse_profile(std::string_view data, Profile& profile) {
    Reader reader(data);
    std::size_t channel_count = 0;
    if (!reader.header("LFP1") || !reader.field(profile.id) ||
        !reader.field(profile.mode) ||
        !reader.count(channel_count, max_channels)) {
        return false;
    }

    profile.channels.clear();
    for (std::size_t i = 0; i < channel_count; ++i) {
        std::size_t offset = 0;
        Channel channel;
        if (!reader.number(offset) ||
            offset > static_cast<std::size_t>(UINT16_MAX) ||
            !reader.field(channel.name) || !reader.field(channel.function)) {
            return false;
        }
        channel.offset = static_cast<std::uint16_t>(offset);
        profile.channels.push_back(std::move(channel));
    }

    normalize(profile);
    return reader.done() && valid_profile(profile);
}

bool parse_fixture(std::string_view data, Fixture& fixture) {
    Reader reader(data);
    std::size_t tag_count = 0;
    std::size_t profile_count = 0;
    if (!reader.header("LFE1") || !reader.field(fixture.id) ||
        !reader.field(fixture.manufacturer) || !reader.field(fixture.model) ||
        !reader.count(tag_count, max_tags)) {
        return false;
    }

    fixture.tags.clear();
    for (std::size_t i = 0; i < tag_count; ++i) {
        std::string tag;
        if (!reader.field(tag)) {
            return false;
        }
        fixture.tags.push_back(std::move(tag));
    }

    if (!reader.count(profile_count, max_profiles)) {
        return false;
    }
    fixture.profiles.clear();
    for (std::size_t i = 0; i < profile_count; ++i) {
        std::string profile_data;
        Profile profile;
        if (!reader.field(profile_data) ||
            !parse_profile(profile_data, profile)) {
            return false;
        }
        fixture.profiles.push_back(std::move(profile));
    }

    normalize(fixture);
    return reader.done() && valid_fixture(fixture);
}

bool parse_template(std::string_view data, FixtureTemplate& value) {
    Reader reader(data);
    std::size_t tag_count = 0;
    std::string profile_data;
    if (!reader.header("LFT1") || !reader.field(value.id) ||
        !reader.field(value.name) || !reader.field(value.manufacturer) ||
        !reader.field(value.model) || !reader.count(tag_count, max_tags)) {
        return false;
    }

    value.tags.clear();
    for (std::size_t i = 0; i < tag_count; ++i) {
        std::string tag;
        if (!reader.field(tag)) {
            return false;
        }
        value.tags.push_back(std::move(tag));
    }

    if (!reader.field(profile_data) ||
        !parse_profile(profile_data, value.profile)) {
        return false;
    }

    normalize(value);
    return reader.done() && valid_template(value);
}

bool parse_preset(std::string_view data, Preset& value) {
    Reader reader(data);
    return reader.header("LFR1") && reader.field(value.id) &&
           reader.field(value.name) && reader.field(value.filter.query) &&
           reader.field(value.filter.manufacturer) &&
           reader.field(value.filter.tag) && reader.done() &&
           valid_preset(value);
}

bool matches(const Fixture& fixture, const Filter& filter) {
    if (!filter.manufacturer.empty() &&
        !equal_folded(fixture.manufacturer, filter.manufacturer)) {
        return false;
    }

    if (!filter.tag.empty() &&
        std::none_of(fixture.tags.begin(), fixture.tags.end(),
                     [&filter](const std::string& tag) {
                         return equal_folded(tag, filter.tag);
                     })) {
        return false;
    }

    if (filter.query.empty()) {
        return true;
    }

    if (contains_folded(fixture.id, filter.query) ||
        contains_folded(fixture.manufacturer, filter.query) ||
        contains_folded(fixture.model, filter.query)) {
        return true;
    }
    for (const auto& tag : fixture.tags) {
        if (contains_folded(tag, filter.query)) {
            return true;
        }
    }
    for (const auto& profile : fixture.profiles) {
        if (contains_folded(profile.id, filter.query) ||
            contains_folded(profile.mode, filter.query)) {
            return true;
        }
        for (const auto& channel : profile.channels) {
            if (contains_folded(channel.name, filter.query) ||
                contains_folded(channel.function, filter.query)) {
                return true;
            }
        }
    }
    return false;
}

std::string_view sort_value(const Fixture& fixture, SortField field) {
    switch (field) {
    case SortField::Manufacturer:
        return fixture.manufacturer;
    case SortField::Model:
        return fixture.model;
    case SortField::Id:
    default:
        return fixture.id;
    }
}

} // namespace

std::string encode_profile(const Profile& profile) {
    Profile canonical = profile;
    normalize(canonical);

    Writer writer;
    writer.raw("LFP1");
    writer.field(canonical.id);
    writer.field(canonical.mode);
    writer.number(canonical.channels.size());
    for (const auto& channel : canonical.channels) {
        writer.number(channel.offset);
        writer.field(channel.name);
        writer.field(channel.function);
    }
    return writer.take();
}

std::optional<Profile> decode_profile(std::string_view data,
                                      std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
    Profile profile;
    if (!parse_profile(data, profile)) {
        if (error != nullptr) {
            *error = "invalid profile data";
        }
        return std::nullopt;
    }
    return profile;
}

bool Catalog::add_fixture(Fixture fixture) {
    normalize(fixture);
    if (!valid_fixture(fixture) || fixtures_.size() >= max_catalog_entries) {
        return false;
    }
    auto key = fixture.id;
    return fixtures_.emplace(std::move(key), std::move(fixture)).second;
}

bool Catalog::add_template(FixtureTemplate value) {
    normalize(value);
    if (!valid_template(value) || templates_.size() >= max_catalog_entries) {
        return false;
    }
    auto key = value.id;
    return templates_.emplace(std::move(key), std::move(value)).second;
}

bool Catalog::add_preset(Preset value) {
    if (!valid_preset(value) || presets_.size() >= max_catalog_entries) {
        return false;
    }
    auto key = value.id;
    return presets_.emplace(std::move(key), std::move(value)).second;
}

const Fixture* Catalog::find_fixture(std::string_view id) const noexcept {
    const auto found = fixtures_.find(id);
    return found == fixtures_.end() ? nullptr : &found->second;
}

const FixtureTemplate* Catalog::find_template(std::string_view id) const noexcept {
    const auto found = templates_.find(id);
    return found == templates_.end() ? nullptr : &found->second;
}

const Preset* Catalog::find_preset(std::string_view id) const noexcept {
    const auto found = presets_.find(id);
    return found == presets_.end() ? nullptr : &found->second;
}

std::optional<Fixture> Catalog::instantiate(std::string_view template_id,
                                             std::string fixture_id) const {
    const auto* value = find_template(template_id);
    if (value == nullptr || fixture_id.empty()) {
        return std::nullopt;
    }

    Fixture fixture;
    fixture.id = std::move(fixture_id);
    fixture.manufacturer = value->manufacturer;
    fixture.model = value->model;
    fixture.tags = value->tags;
    fixture.profiles.push_back(value->profile);
    return fixture;
}

std::vector<const Fixture*> Catalog::search(const Filter& filter,
                                             SortField sort,
                                             bool ascending) const {
    std::vector<const Fixture*> result;
    for (const auto& [id, fixture] : fixtures_) {
        (void)id;
        if (matches(fixture, filter)) {
            result.push_back(&fixture);
        }
    }

    const auto less = [sort](const Fixture* left, const Fixture* right) {
        const auto left_value = sort_value(*left, sort);
        const auto right_value = sort_value(*right, sort);
        if (left_value != right_value) {
            return left_value < right_value;
        }
        return left->id < right->id;
    };
    std::sort(result.begin(), result.end(),
              [&less, ascending](const Fixture* left, const Fixture* right) {
                  return ascending ? less(left, right) : less(right, left);
              });
    return result;
}

std::vector<const Fixture*> Catalog::search_preset(std::string_view preset_id,
                                                    SortField sort,
                                                    bool ascending) const {
    const auto* preset = find_preset(preset_id);
    return preset == nullptr ? std::vector<const Fixture*>{}
                             : search(preset->filter, sort, ascending);
}

std::size_t Catalog::fixture_count() const noexcept {
    return fixtures_.size();
}

std::size_t Catalog::template_count() const noexcept {
    return templates_.size();
}

std::size_t Catalog::preset_count() const noexcept {
    return presets_.size();
}

std::string Catalog::export_data() const {
    Writer writer;
    writer.raw("LFC1");
    writer.number(fixtures_.size());
    for (const auto& [id, fixture] : fixtures_) {
        (void)id;
        writer.field(encode_fixture(fixture));
    }

    writer.number(templates_.size());
    for (const auto& [id, value] : templates_) {
        (void)id;
        writer.field(encode_template(value));
    }

    writer.number(presets_.size());
    for (const auto& [id, value] : presets_) {
        (void)id;
        writer.field(encode_preset(value));
    }
    return writer.take();
}

bool Catalog::import_data(std::string_view data, std::string* error) {
    if (error != nullptr) {
        error->clear();
    }

    const auto invalid = [error]() {
        if (error != nullptr) {
            *error = "invalid catalog data";
        }
        return false;
    };

    Reader reader(data);
    Catalog parsed;
    std::size_t count = 0;
    if (!reader.header("LFC1") ||
        !reader.count(count, max_catalog_entries)) {
        return invalid();
    }

    for (std::size_t i = 0; i < count; ++i) {
        std::string blob;
        Fixture fixture;
        if (!reader.field(blob) || !parse_fixture(blob, fixture) ||
            !parsed.add_fixture(std::move(fixture))) {
            return invalid();
        }
    }

    if (!reader.count(count, max_catalog_entries)) {
        return invalid();
    }
    for (std::size_t i = 0; i < count; ++i) {
        std::string blob;
        FixtureTemplate value;
        if (!reader.field(blob) || !parse_template(blob, value) ||
            !parsed.add_template(std::move(value))) {
            return invalid();
        }
    }

    if (!reader.count(count, max_catalog_entries)) {
        return invalid();
    }
    for (std::size_t i = 0; i < count; ++i) {
        std::string blob;
        Preset value;
        if (!reader.field(blob) || !parse_preset(blob, value) ||
            !parsed.add_preset(std::move(value))) {
            return invalid();
        }
    }

    if (!reader.done()) {
        return invalid();
    }
    *this = std::move(parsed);
    return true;
}

} // namespace lumen::fixdata

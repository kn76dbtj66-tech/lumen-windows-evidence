#include "lumen/outdata/outdata.hpp"

#include <algorithm>
#include <charconv>
#include <initializer_list>
#include <limits>
#include <set>
#include <unordered_map>
#include <string>
#include <vector>

namespace lumen::outdata {
namespace {

bool fail(std::string* error, std::string message) {
    if (error != nullptr) {
        *error = std::move(message);
    }
    return false;
}

void clear_error(std::string* error) {
    if (error != nullptr) {
        error->clear();
    }
}

bool valid_id(std::string_view value) {
    if (value.empty() || value.size() > 64) {
        return false;
    }
    for (const unsigned char c : value) {
        const bool alpha = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
        const bool digit = c >= '0' && c <= '9';
        if (!alpha && !digit && c != '_' && c != '-' && c != '.') {
            return false;
        }
    }
    return true;
}

bool valid_text(std::string_view value) {
    if (value.empty() || value.size() > 128) {
        return false;
    }
    for (const unsigned char c : value) {
        if ((c < 0x20 && c != '\t' && c != '\n' && c != '\r') ||
            c == 0x7f) {
            return false;
        }
    }
    return true;
}

bool valid_order(ByteOrder order) {
    return order == ByteOrder::BigEndian || order == ByteOrder::LittleEndian;
}

std::uint16_t maximum_for(const Channel& channel) {
    return channel.width == 1 ? 0x00ffU : 0xffffU;
}

bool validate_channels(const std::vector<Channel>& channels, ByteOrder order,
                       std::string* error) {
    if (!valid_order(order)) {
        return fail(error, "invalid byte order");
    }
    if (channels.empty() || channels.size() > universe_slots) {
        return fail(error, "channel count must be between 1 and 512");
    }

    std::array<bool, universe_slots> occupied{};
    std::set<std::string, std::less<>> names;
    for (const Channel& channel : channels) {
        if (!valid_id(channel.name)) {
            return fail(error, "invalid channel name");
        }
        if (!names.insert(channel.name).second) {
            return fail(error, "duplicate channel name");
        }
        if (channel.width != 1 && channel.width != 2) {
            return fail(error, "channel width must be one or two");
        }
        if (channel.slot == 0 ||
            static_cast<std::size_t>(channel.slot) + channel.width - 1 >
                universe_slots) {
            return fail(error, "channel slot is outside the universe");
        }
        for (std::size_t i = 0; i < channel.width; ++i) {
            const std::size_t index =
                static_cast<std::size_t>(channel.slot - 1) + i;
            if (occupied[index]) {
                return fail(error, "channels overlap");
            }
            occupied[index] = true;
        }
    }
    return true;
}

bool validate_profile(const Profile& profile, std::string* error) {
    if (!valid_id(profile.id) || !valid_text(profile.name) ||
        profile.universe_id == 0) {
        return fail(error, "invalid profile identity or universe");
    }
    std::set<std::string, std::less<>> tags;
    for (const std::string& tag : profile.tags) {
        if (!valid_id(tag) || !tags.insert(tag).second) {
            return fail(error, "invalid or duplicate profile tag");
        }
    }
    if (profile.note.size() > 256 ||
        (!profile.note.empty() && !valid_text(profile.note))) {
        return fail(error, "invalid profile note");
    }
    return validate_channels(profile.channels, profile.byte_order, error);
}

bool validate_template(const Template& value, std::string* error) {
    if (!valid_id(value.id) || !valid_text(value.name)) {
        return fail(error, "invalid template identity");
    }
    return validate_channels(value.channels, value.byte_order, error);
}

Profile* find_profile(Document& document, std::string_view id) {
    // Reverse: codec channel/meta rows follow their profile row,
    // so import stays linear instead of rescanning from the top.
    const auto it = std::find_if(
        document.profiles.rbegin(), document.profiles.rend(),
        [id](const Profile& profile) { return profile.id == id; });
    return it == document.profiles.rend() ? nullptr : &*it;
}

const Profile* find_profile(const Document& document, std::string_view id) {
    const auto it = std::find_if(
        document.profiles.begin(), document.profiles.end(),
        [id](const Profile& profile) { return profile.id == id; });
    return it == document.profiles.end() ? nullptr : &*it;
}

std::string lower_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const unsigned char c : value) {
        result.push_back(c >= 'A' && c <= 'Z'
                             ? static_cast<char>(c - 'A' + 'a')
                             : static_cast<char>(c));
    }
    return result;
}

std::string escape(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const char c : value) {
        switch (c) {
        case '\\': result += "\\\\"; break;
        case '\t': result += "\\t"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        default: result.push_back(c); break;
        }
    }
    return result;
}

bool unescape(std::string_view value, std::string& result) {
    result.clear();
    result.reserve(value.size());
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '\\') {
            result.push_back(value[i]);
            continue;
        }
        if (++i == value.size()) {
            return false;
        }
        switch (value[i]) {
        case '\\': result.push_back('\\'); break;
        case 't': result.push_back('\t'); break;
        case 'n': result.push_back('\n'); break;
        case 'r': result.push_back('\r'); break;
        default: return false;
        }
    }
    return true;
}

void append_row(std::string& output,
                std::initializer_list<std::string> fields) {
    bool first = true;
    for (const std::string& field : fields) {
        if (!first) {
            output.push_back('\t');
        }
        first = false;
        output += escape(field);
    }
    output.push_back('\n');
}

std::vector<std::string_view> split_tabs(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (true) {
        const std::size_t tab = line.find('\t', start);
        if (tab == std::string_view::npos) {
            fields.push_back(line.substr(start));
            return fields;
        }
        fields.push_back(line.substr(start, tab - start));
        start = tab + 1;
    }
}

template <typename T>
bool parse_unsigned(std::string_view value, T& result) {
    if (value.empty()) {
        return false;
    }
    std::uint64_t parsed = 0;
    const char* const begin = value.data();
    const char* const end = begin + value.size();
    const auto conversion = std::from_chars(begin, end, parsed);
    if (conversion.ec != std::errc{} || conversion.ptr != end ||
        parsed > std::numeric_limits<T>::max()) {
        return false;
    }
    result = static_cast<T>(parsed);
    return true;
}

bool parse_order(std::string_view value, ByteOrder& order) {
    if (value == "B") {
        order = ByteOrder::BigEndian;
        return true;
    }
    if (value == "L") {
        order = ByteOrder::LittleEndian;
        return true;
    }
    return false;
}

std::string order_code(ByteOrder order) {
    return order == ByteOrder::BigEndian ? "B" : "L";
}

bool parse_row(std::string_view line, Document& document,
               std::string* error, int version = 1) {
    const std::vector<std::string_view> raw = split_tabs(line);
    std::vector<std::string> fields;
    fields.reserve(raw.size());
    for (const std::string_view field : raw) {
        fields.emplace_back();
        if (!unescape(field, fields.back())) {
            return fail(error, "invalid escape sequence");
        }
    }
    const std::string& kind = fields.front();

    if (kind == "U") {
        std::uint16_t id = 0;
        if (fields.size() != 3 || !parse_unsigned(fields[1], id)) {
            return fail(error, "invalid universe row");
        }
        document.universes.push_back({id, fields[2]});
        return true;
    }
    if (kind == "P") {
        std::uint16_t universe_id = 0;
        ByteOrder order{};
        if (fields.size() != 5 || !parse_unsigned(fields[3], universe_id) ||
            !parse_order(fields[4], order)) {
            return fail(error, "invalid profile row");
        }
        Profile profile;
        profile.id = fields[1]; profile.name = fields[2];
        profile.universe_id = universe_id; profile.byte_order = order;
        document.profiles.push_back(std::move(profile));
        return true;
    }
    if (kind == "C") {
        std::uint16_t slot = 0;
        std::uint16_t width = 0;
        if (fields.size() != 5 || !parse_unsigned(fields[3], slot) ||
            !parse_unsigned(fields[4], width) ||
            width > std::numeric_limits<std::uint8_t>::max()) {
            return fail(error, "invalid channel row");
        }
        Profile* const profile = find_profile(document, fields[1]);
        if (profile == nullptr) {
            return fail(error, "channel references an unknown profile");
        }
        profile->channels.push_back(
            {fields[2], slot, static_cast<std::uint8_t>(width)});
        return true;
    }
    if (kind == "R") {
        if (fields.size() != 4) {
            return fail(error, "invalid preset row");
        }
        document.presets.push_back({fields[1], fields[2], fields[3], {}});
        return true;
    }
    if (kind == "V") {
        std::uint16_t value = 0;
        if (fields.size() != 4 || !parse_unsigned(fields[3], value)) {
            return fail(error, "invalid preset value row");
        }
        const auto it = std::find_if(
            document.presets.begin(), document.presets.end(),
            [&fields](const Preset& preset) { return preset.id == fields[1]; });
        if (it == document.presets.end()) {
            return fail(error, "value references an unknown preset");
        }
        if (it->values.find(fields[2]) != it->values.end()) {
            return fail(error, "duplicate preset value");
        }
        it->values.emplace(fields[2], value);
        return true;
    }
    if (kind == "T") {
        ByteOrder order{};
        if (fields.size() != 4 || !parse_order(fields[3], order)) {
            return fail(error, "invalid template row");
        }
        document.templates.push_back({fields[1], fields[2], order, {}});
        return true;
    }
    if (kind == "X") {
        std::uint16_t slot = 0;
        std::uint16_t width = 0;
        if (fields.size() != 5 || !parse_unsigned(fields[3], slot) ||
            !parse_unsigned(fields[4], width) ||
            width > std::numeric_limits<std::uint8_t>::max()) {
            return fail(error, "invalid template channel row");
        }
        const auto it = std::find_if(
            document.templates.begin(), document.templates.end(),
            [&fields](const Template& value) { return value.id == fields[1]; });
        if (it == document.templates.end()) {
            return fail(error, "channel references an unknown template");
        }
        it->channels.push_back(
            {fields[2], slot, static_cast<std::uint8_t>(width)});
        return true;
    }
    if (kind == "M" && version >= 2) {
        // Profile meta: M id locked favorite note tags-csv
        if (fields.size() != 6 ||
            (fields[2] != "0" && fields[2] != "1") ||
            (fields[3] != "0" && fields[3] != "1")) {
            return fail(error, "invalid profile meta row");
        }
        Profile* const profile = find_profile(document, fields[1]);
        if (profile == nullptr) {
            return fail(error, "meta references an unknown profile");
        }
        profile->locked = fields[2] == "1";
        profile->favorite = fields[3] == "1";
        profile->note = fields[4];
        profile->tags.clear();
        std::size_t start = 0;
        while (start < fields[5].size()) {
            const std::size_t comma = fields[5].find(',', start);
            profile->tags.push_back(fields[5].substr(
                start, comma == std::string::npos
                           ? std::string::npos : comma - start));
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
        return true;
    }
    if (kind == "O" && version >= 2) {
        if (fields.size() != 2) {
            return fail(error, "invalid profile order row");
        }
        document.profile_order.clear();
        std::size_t start = 0;
        while (start < fields[1].size()) {
            const std::size_t comma = fields[1].find(',', start);
            document.profile_order.push_back(fields[1].substr(
                start, comma == std::string::npos
                           ? std::string::npos : comma - start));
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
        return true;
    }
    return fail(error, "unknown document row");
}

template <typename T, typename Less>
std::vector<const T*> sorted_pointers(const std::vector<T>& values,
                                      Less less) {
    std::vector<const T*> result;
    result.reserve(values.size());
    for (const T& value : values) {
        result.push_back(&value);
    }
    std::sort(result.begin(), result.end(),
              [less](const T* a, const T* b) { return less(*a, *b); });
    return result;
}

template <typename T, typename Less>
std::vector<const T*> sorted_channels(const std::vector<T>& values,
                                      Less less) {
    return sorted_pointers(values, less);
}

} // namespace

bool validate(const Document& document, std::string* error) {
    std::set<std::uint16_t> universe_ids;
    for (const Universe& universe : document.universes) {
        if (universe.id == 0 || !valid_text(universe.name) ||
            !universe_ids.insert(universe.id).second) {
            return fail(error, "invalid or duplicate universe");
        }
    }

    std::set<std::string, std::less<>> profile_ids;
    for (const Profile& profile : document.profiles) {
        if (!validate_profile(profile, error)) {
            return false;
        }
        if (!profile_ids.insert(profile.id).second) {
            return fail(error, "duplicate profile id");
        }
        if (universe_ids.find(profile.universe_id) == universe_ids.end()) {
            return fail(error, "profile references an unknown universe");
        }
    }

    std::unordered_map<std::string_view, const Profile*> by_id;
    by_id.reserve(document.profiles.size() * 2);
    for (const Profile& profile : document.profiles)
        by_id[profile.id] = &profile;
    std::set<std::string, std::less<>> preset_ids;
    for (const Preset& preset : document.presets) {
        if (!valid_id(preset.id) || !valid_text(preset.name) ||
            !preset_ids.insert(preset.id).second) {
            return fail(error, "invalid or duplicate preset");
        }
        const auto found = by_id.find(preset.profile_id);
        const Profile* const profile =
            found == by_id.end() ? nullptr : found->second;
        if (profile == nullptr) {
            return fail(error, "preset references an unknown profile");
        }
        for (const auto& [name, value] : preset.values) {
            const auto channel = std::find_if(
                profile->channels.begin(), profile->channels.end(),
                [&name](const Channel& item) { return item.name == name; });
            if (channel == profile->channels.end() ||
                value > maximum_for(*channel)) {
                return fail(error, "preset has an unknown channel or value");
            }
        }
    }

    if (!document.profile_order.empty()) {
        if (document.profile_order.size() != profile_ids.size()) {
            return fail(error, "profile order is not a permutation");
        }
        std::set<std::string, std::less<>> ordered;
        for (const std::string& id : document.profile_order) {
            if (profile_ids.find(id) == profile_ids.end() ||
                !ordered.insert(id).second) {
                return fail(error, "profile order is not a permutation");
            }
        }
    }

    std::set<std::string, std::less<>> template_ids;
    for (const Template& value : document.templates) {
        if (!validate_template(value, error)) {
            return false;
        }
        if (!template_ids.insert(value.id).second) {
            return fail(error, "duplicate template id");
        }
    }

    clear_error(error);
    return true;
}

bool register_universe(Document& document, Universe universe,
                       std::string* error) {
    if (universe.id == 0 || !valid_text(universe.name)) {
        return fail(error, "invalid universe");
    }
    const auto found = std::find_if(
        document.universes.begin(), document.universes.end(),
        [&universe](const Universe& item) { return item.id == universe.id; });
    if (found != document.universes.end()) {
        return fail(error, "universe id already registered");
    }
    document.universes.push_back(std::move(universe));
    clear_error(error);
    return true;
}

bool unregister_universe(Document& document, std::uint16_t id,
                         std::string* error) {
    const auto found = std::find_if(
        document.universes.begin(), document.universes.end(),
        [id](const Universe& item) { return item.id == id; });
    if (found == document.universes.end()) {
        return fail(error, "universe is not registered");
    }
    const auto used = std::find_if(
        document.profiles.begin(), document.profiles.end(),
        [id](const Profile& profile) { return profile.universe_id == id; });
    if (used != document.profiles.end()) {
        return fail(error, "universe is referenced by a profile");
    }
    document.universes.erase(found);
    clear_error(error);
    return true;
}

bool apply_template(Profile& profile, const Template& value,
                    std::string* error) {
    if (!validate_profile(profile, error) || !validate_template(value, error)) {
        return false;
    }
    Profile candidate = profile;
    candidate.byte_order = value.byte_order;
    candidate.channels = value.channels;
    if (!validate_profile(candidate, error)) {
        return false;
    }
    profile = std::move(candidate);
    clear_error(error);
    return true;
}

std::vector<std::string> registry_order(const Document& document) {
    if (!document.profile_order.empty()) return document.profile_order;
    std::vector<std::string> order;
    order.reserve(document.profiles.size());
    for (const Profile& profile : document.profiles) order.push_back(profile.id);
    return order;
}

std::vector<Profile> search_profiles(const Document& document,
                                     const ProfileQuery& query) {
    const std::string needle = lower_ascii(query.text);
    const std::string wanted_tag = lower_ascii(query.tag);
    const std::vector<std::string> order = registry_order(document);
    std::unordered_map<std::string_view, std::size_t> rank;
    rank.reserve(order.size() * 2);
    for (std::size_t i = 0; i < order.size(); ++i) rank[order[i]] = i;
    // Pointer pass: only matches are copied out.
    std::vector<const Profile*> matches;
    for (const Profile& profile : document.profiles) {
        if (query.universe_id && profile.universe_id != *query.universe_id)
            continue;
        if (query.favorites_only && !profile.favorite) continue;
        if (query.locked_only && !profile.locked) continue;
        if (!wanted_tag.empty()) {
            bool hit = false;
            for (const std::string& tag : profile.tags)
                if (lower_ascii(tag) == wanted_tag) hit = true;
            if (!hit) continue;
        }
        if (!needle.empty()) {
            bool hit = lower_ascii(profile.id).find(needle) != std::string::npos
                || lower_ascii(profile.name).find(needle) != std::string::npos
                || lower_ascii(profile.note).find(needle) != std::string::npos;
            for (const std::string& tag : profile.tags)
                if (lower_ascii(tag).find(needle) != std::string::npos) hit = true;
            for (const Channel& channel : profile.channels)
                if (lower_ascii(channel.name).find(needle) != std::string::npos) hit = true;
            if (!hit) continue;
        }
        matches.push_back(&profile);
    }
    const auto by_name = [](const Profile& a, const Profile& b) {
        const std::string an = lower_ascii(a.name);
        const std::string bn = lower_ascii(b.name);
        return an == bn ? a.id < b.id : an < bn;
    };
    const auto less = [&](const Profile& a, const Profile& b) {
        switch (query.sort_by) {
        case SortField::Id: return a.id < b.id;
        case SortField::Universe:
            if (a.universe_id != b.universe_id)
                return a.universe_id < b.universe_id;
            return by_name(a, b);
        case SortField::Registry: {
            const auto ra = rank.count(a.id) ? rank.at(a.id) : order.size();
            const auto rb = rank.count(b.id) ? rank.at(b.id) : order.size();
            return ra == rb ? a.id < b.id : ra < rb;
        }
        case SortField::Favorite:
            if (a.favorite != b.favorite) return a.favorite > b.favorite;
            return by_name(a, b);
        case SortField::Channels:
            if (a.channels.size() != b.channels.size())
                return a.channels.size() < b.channels.size();
            return by_name(a, b);
        case SortField::Name: break;
        }
        return by_name(a, b);
    };
    std::sort(matches.begin(), matches.end(),
              [&](const Profile* a, const Profile* b) {
                  return query.descending ? less(*b, *a) : less(*a, *b);
              });
    std::vector<Profile> result;
    result.reserve(matches.size());
    for (const Profile* profile : matches) result.push_back(*profile);
    return result;
}

bool encode_profile(const Profile& profile, const ChannelValues& values,
                    EncodedProfile& encoded, std::string* error) {
    if (!validate_profile(profile, error)) {
        return false;
    }
    if (values.size() != profile.channels.size()) {
        return fail(error, "value set must contain every profile channel");
    }

    EncodedProfile candidate{};
    for (const Channel& channel : profile.channels) {
        const auto it = values.find(channel.name);
        if (it == values.end() || it->second > maximum_for(channel)) {
            return fail(error, "missing channel value or value out of range");
        }
        const std::size_t index = static_cast<std::size_t>(channel.slot - 1);
        if (channel.width == 1) {
            candidate.slots[index] = static_cast<std::uint8_t>(it->second);
        } else if (profile.byte_order == ByteOrder::BigEndian) {
            candidate.slots[index] =
                static_cast<std::uint8_t>((it->second >> 8) & 0xffU);
            candidate.slots[index + 1] =
                static_cast<std::uint8_t>(it->second & 0xffU);
        } else {
            candidate.slots[index] =
                static_cast<std::uint8_t>(it->second & 0xffU);
            candidate.slots[index + 1] =
                static_cast<std::uint8_t>((it->second >> 8) & 0xffU);
        }
    }
    encoded = candidate;
    clear_error(error);
    return true;
}

bool decode_profile(const Profile& profile, const EncodedProfile& encoded,
                    ChannelValues& values, std::string* error) {
    if (!validate_profile(profile, error)) {
        return false;
    }
    ChannelValues candidate;
    for (const Channel& channel : profile.channels) {
        const std::size_t index = static_cast<std::size_t>(channel.slot - 1);
        std::uint16_t value = encoded.slots[index];
        if (channel.width == 2) {
            const std::uint16_t first = encoded.slots[index];
            const std::uint16_t second = encoded.slots[index + 1];
            value = profile.byte_order == ByteOrder::BigEndian
                        ? static_cast<std::uint16_t>((first << 8) | second)
                        : static_cast<std::uint16_t>((second << 8) | first);
        }
        candidate.emplace(channel.name, value);
    }
    values = std::move(candidate);
    clear_error(error);
    return true;
}

void set_output_enabled(Document& document, bool enabled) noexcept {
    document.output_enabled = enabled;
}

bool export_document(const Document& document, std::string& encoded,
                     std::string* error) {
    if (!validate(document, error)) {
        return false;
    }

    std::string candidate = "LUMEN-OUTDATA\t2\n";
    append_row(candidate, {"safety", "0"});

    const auto universes = sorted_pointers(
        document.universes,
        [](const Universe& a, const Universe& b) { return a.id < b.id; });
    for (const Universe* universe : universes) {
        append_row(candidate,
                   {"U", std::to_string(universe->id), universe->name});
    }

    const auto profiles = sorted_pointers(
        document.profiles,
        [](const Profile& a, const Profile& b) { return a.id < b.id; });
    for (const Profile* profile : profiles) {
        append_row(candidate,
                   {"P", profile->id, profile->name,
                    std::to_string(profile->universe_id),
                    order_code(profile->byte_order)});
        const auto channels = sorted_channels(
            profile->channels, [](const Channel& a, const Channel& b) {
                return a.slot == b.slot ? a.name < b.name : a.slot < b.slot;
            });
        for (const Channel* channel : channels) {
            append_row(candidate,
                       {"C", profile->id, channel->name,
                        std::to_string(channel->slot),
                        std::to_string(channel->width)});
        }
    }

    for (const Profile* profile : profiles) {
        std::string tags;
        for (const std::string& tag : profile->tags) {
            if (!tags.empty()) tags += ",";
            tags += tag;
        }
        append_row(candidate,
                   {"M", profile->id, profile->locked ? "1" : "0",
                    profile->favorite ? "1" : "0", profile->note, tags});
    }
    {
        std::string order;
        for (const std::string& id : registry_order(document)) {
            if (!order.empty()) order += ",";
            order += id;
        }
        append_row(candidate, {"O", order});
    }

    const auto presets = sorted_pointers(
        document.presets,
        [](const Preset& a, const Preset& b) { return a.id < b.id; });
    for (const Preset* preset : presets) {
        append_row(candidate,
                   {"R", preset->id, preset->name, preset->profile_id});
        for (const auto& [name, value] : preset->values) {
            append_row(candidate,
                       {"V", preset->id, name, std::to_string(value)});
        }
    }

    const auto templates = sorted_pointers(
        document.templates,
        [](const Template& a, const Template& b) { return a.id < b.id; });
    for (const Template* value : templates) {
        append_row(candidate,
                   {"T", value->id, value->name, order_code(value->byte_order)});
        const auto channels = sorted_channels(
            value->channels, [](const Channel& a, const Channel& b) {
                return a.slot == b.slot ? a.name < b.name : a.slot < b.slot;
            });
        for (const Channel* channel : channels) {
            append_row(candidate,
                       {"X", value->id, channel->name,
                        std::to_string(channel->slot),
                        std::to_string(channel->width)});
        }
    }

    encoded = std::move(candidate);
    clear_error(error);
    return true;
}

bool import_document(std::string_view encoded, Document& document,
                     std::string* error) {
    const std::size_t header_end = encoded.find('\n');
    int version = 0;
    if (header_end != std::string_view::npos) {
        const std::string_view header = encoded.substr(0, header_end);
        if (header == "LUMEN-OUTDATA\t1") version = 1;
        if (header == "LUMEN-OUTDATA\t2") version = 2;
    }
    if (version == 0) {
        return fail(error, "unsupported or missing document header");
    }

    std::size_t position = header_end + 1;
    if (position > encoded.size()) {
        return fail(error, "missing safety row");
    }
    const std::size_t safety_end = encoded.find('\n', position);
    const std::size_t safety_size =
        safety_end == std::string_view::npos ? encoded.size() - position
                                             : safety_end - position;
    if (encoded.substr(position, safety_size) != "safety\t0") {
        return fail(error, "import must specify output disabled");
    }
    position = safety_end == std::string_view::npos ? encoded.size()
                                                    : safety_end + 1;

    Document candidate;
    while (position < encoded.size()) {
        const std::size_t end = encoded.find('\n', position);
        const std::size_t size =
            end == std::string_view::npos ? encoded.size() - position
                                          : end - position;
        const std::string_view line = encoded.substr(position, size);
        if (line.empty() || !parse_row(line, candidate, error, version)) {
            if (line.empty()) {
                fail(error, "blank document row");
            }
            return false;
        }
        position = end == std::string_view::npos ? encoded.size() : end + 1;
    }

    if (!validate(candidate, error)) {
        return false;
    }
    candidate.output_enabled = false;
    document = std::move(candidate);
    clear_error(error);
    return true;
}

// ---- Depth S25.91 (locked/favorite/note/order/batch/report/
// import-policy/user-template/AI; output always OFF, TX OFF) ----
namespace {
void ensure_order(Document& document) {
    if (document.profile_order.empty())
        document.profile_order = registry_order(document);
}
Profile* find_mut(Document& document, std::string_view id) {
    return find_profile(document, id);
}
bool referenced(const Document& document, std::string_view id) {
    for (const Preset& preset : document.presets)
        if (preset.profile_id == id) return true;
    return false;
}
std::string unique_id(const std::set<std::string, std::less<>>& taken,
                      const std::string& base) {
    if (!taken.count(base)) return base;
    for (int n = 2; n < 10000; ++n) {
        std::string candidate = base + "-" + std::to_string(n);
        if (candidate.size() <= 64 && !taken.count(candidate))
            return candidate;
    }
    return base;
}
std::string csv_escape(const std::string& value) {
    if (value.find_first_of(",\"\n") == std::string::npos) return value;
    std::string out = "\"";
    for (char c : value) { if (c == '"') out += "\"\""; else out += c; }
    return out + "\"";
}
std::string join_tags(const std::vector<std::string>& tags) {
    std::string out;
    for (const std::string& tag : tags) {
        if (!out.empty()) out += ",";
        out += tag;
    }
    return out;
}
} // namespace

bool set_locked(Document& document, std::string_view id, bool value,
                std::string* error) {
    Profile* profile = find_mut(document, id);
    if (!profile) return fail(error, "profile not found");
    profile->locked = value;
    clear_error(error);
    return true;
}
bool set_favorite(Document& document, std::string_view id, bool value,
                  std::string* error) {
    Profile* profile = find_mut(document, id);
    if (!profile) return fail(error, "profile not found");
    if (profile->locked) return fail(error, "profile is locked");
    profile->favorite = value;
    clear_error(error);
    return true;
}
bool set_note(Document& document, std::string_view id, std::string note,
              std::string* error) {
    Profile* profile = find_mut(document, id);
    if (!profile) return fail(error, "profile not found");
    if (profile->locked) return fail(error, "profile is locked");
    Document candidate = document;
    find_mut(candidate, id)->note = note;
    if (!validate(candidate, error)) return false;
    document = std::move(candidate);
    document.output_enabled = false;
    clear_error(error);
    return true;
}
bool set_tags(Document& document, std::string_view id,
              std::vector<std::string> tags, std::string* error) {
    Profile* profile = find_mut(document, id);
    if (!profile) return fail(error, "profile not found");
    if (profile->locked) return fail(error, "profile is locked");
    Document candidate = document;
    find_mut(candidate, id)->tags = std::move(tags);
    if (!validate(candidate, error)) return false;
    document = std::move(candidate);
    document.output_enabled = false;
    clear_error(error);
    return true;
}
bool move_profile(Document& document, std::string_view id,
                  std::size_t new_index, std::string* error) {
    Profile* profile = find_mut(document, id);
    if (!profile) return fail(error, "profile not found");
    if (profile->locked) return fail(error, "profile is locked");
    ensure_order(document);
    auto& order = document.profile_order;
    const auto it = std::find(order.begin(), order.end(), std::string(id));
    if (it == order.end()) return fail(error, "profile not in registry order");
    const std::string moved = *it;
    order.erase(it);
    if (new_index > order.size()) new_index = order.size();
    order.insert(order.begin() + static_cast<std::ptrdiff_t>(new_index), moved);
    clear_error(error);
    return true;
}
bool rename_profile(Document& document, std::string_view id,
                    std::string new_id, std::string* error) {
    Profile* profile = find_mut(document, id);
    if (!profile) return fail(error, "profile not found");
    if (profile->locked) return fail(error, "profile is locked");
    if (!valid_id(new_id)) return fail(error, "invalid profile id");
    if (new_id != id && find_mut(document, new_id))
        return fail(error, "profile id already exists");
    ensure_order(document);
    profile->id = new_id;
    for (Preset& preset : document.presets)
        if (preset.profile_id == id) preset.profile_id = new_id;
    for (std::string& entry : document.profile_order)
        if (entry == id) entry = new_id;
    clear_error(error);
    return true;
}
std::optional<Profile> duplicate_profile(Document& document,
                                         std::string_view id,
                                         std::string new_id,
                                         std::string* error) {
    const Profile* source = find_profile(document, id);
    if (!source) { fail(error, "profile not found"); return std::nullopt; }
    if (!valid_id(new_id) || find_profile(document, new_id)) {
        fail(error, "duplicate or invalid profile id");
        return std::nullopt;
    }
    ensure_order(document);
    Profile copy = *source;
    copy.id = new_id;
    copy.locked = false; // duplicate is an unlocked copy; presets not copied
    Document candidate = document;
    candidate.profiles.push_back(copy);
    candidate.profile_order.push_back(new_id);
    if (!validate(candidate, error)) return std::nullopt;
    document = std::move(candidate);
    document.output_enabled = false;
    clear_error(error);
    return copy;
}
BatchResult batch_profiles(Document& document,
                           const std::vector<std::string>& ids,
                           std::string_view op, std::string_view value_text,
                           int value_int, std::string* error) {
    BatchResult result;
    const bool known = op == "delete" || op == "add-tag" ||
        op == "remove-tag" || op == "prefix-name" || op == "favorite" ||
        op == "lock" || op == "set-universe" || op == "set-byte-order";
    if (!known) { fail(error, "unknown batch operation"); return result; }
    if ((op == "add-tag" || op == "remove-tag") && !valid_id(value_text)) {
        fail(error, "invalid batch tag"); return result;
    }
    if (op == "prefix-name" && (value_text.empty() || value_text.size() > 32)) {
        fail(error, "invalid batch name prefix"); return result;
    }
    if (op == "set-universe") {
        bool exists = false;
        for (const Universe& u : document.universes)
            if (u.id == value_int) exists = true;
        if (!exists) { fail(error, "batch universe not registered"); return result; }
    }
    if (op == "set-byte-order" && value_int != 0 && value_int != 1) {
        fail(error, "batch byte order out of range 0..1"); return result;
    }
    ensure_order(document);
    result.valid = true;
    std::set<std::string, std::less<>> seen;
    for (const std::string& id : ids) {
        if (!seen.insert(id).second) { ++result.skipped; continue; }
        Profile* profile = find_mut(document, id);
        if (!profile) { ++result.missing; continue; }
        if (op == "lock") { // explicit lock/unlock reaches locked
            profile->locked = value_int != 0;
            ++result.changed;
            continue;
        }
        if (profile->locked) { ++result.locked; continue; }
        if (op == "delete") {
            if (referenced(document, id)) { ++result.skipped; continue; }
            document.profiles.erase(std::remove_if(
                document.profiles.begin(), document.profiles.end(),
                [&](const Profile& p) { return p.id == id; }),
                document.profiles.end());
            document.profile_order.erase(std::remove(
                document.profile_order.begin(), document.profile_order.end(), id),
                document.profile_order.end());
            ++result.changed;
        } else if (op == "add-tag") {
            if (std::find(profile->tags.begin(), profile->tags.end(),
                          value_text) != profile->tags.end()) {
                ++result.skipped; continue;
            }
            profile->tags.emplace_back(value_text);
            ++result.changed;
        } else if (op == "remove-tag") {
            const auto it = std::find(profile->tags.begin(), profile->tags.end(),
                                      value_text);
            if (it == profile->tags.end()) { ++result.skipped; continue; }
            profile->tags.erase(it);
            ++result.changed;
        } else if (op == "prefix-name") {
            if (profile->name.rfind(value_text, 0) == 0 ||
                profile->name.size() + value_text.size() > 128) {
                ++result.skipped; continue;
            }
            profile->name = std::string(value_text) + profile->name;
            ++result.changed;
        } else if (op == "favorite") {
            profile->favorite = value_int != 0;
            ++result.changed;
        } else if (op == "set-universe") {
            profile->universe_id = static_cast<std::uint16_t>(value_int);
            ++result.changed;
        } else if (op == "set-byte-order") {
            // Layout change can break presets only via values, which
            // byte order does not affect; validate whole doc below.
            profile->byte_order = value_int == 1 ? ByteOrder::LittleEndian
                                                 : ByteOrder::BigEndian;
            ++result.changed;
        }
    }
    document.output_enabled = false;
    std::string validation_error;
    if (!validate(document, &validation_error)) {
        result.valid = false;
        fail(error, validation_error);
        return result;
    }
    clear_error(error);
    return result;
}
OutputStats stats(const Document& document) {
    OutputStats out;
    out.universes = document.universes.size();
    out.profiles = document.profiles.size();
    out.presets = document.presets.size();
    out.templates = document.templates.size();
    std::map<std::string, std::size_t, std::less<>> names;
    for (const Profile& profile : document.profiles) {
        if (profile.locked) ++out.locked;
        if (profile.favorite) ++out.favorites;
        ++names[lower_ascii(profile.name)];
        if (profile.tags.empty())
            out.diagnostics.push_back("untagged profile " + profile.id);
        if (!referenced(document, profile.id))
            out.diagnostics.push_back("profile without preset " + profile.id);
        for (const Channel& channel : profile.channels)
            if (static_cast<int>(channel.slot) + channel.width - 1 >= 500)
                out.diagnostics.push_back("channel near universe end " +
                                          profile.id + "/" + channel.name);
    }
    for (const auto& [name, count] : names)
        if (count > 1)
            out.diagnostics.push_back("duplicate profile name " + name);
    for (const Universe& universe : document.universes) {
        bool used = false;
        for (const Profile& profile : document.profiles)
            if (profile.universe_id == universe.id) used = true;
        if (!used)
            out.diagnostics.push_back("empty universe " +
                                      std::to_string(universe.id));
    }
    for (const Preset& preset : document.presets) {
        const Profile* profile = find_profile(document, preset.profile_id);
        if (profile && preset.values.size() < profile->channels.size())
            out.diagnostics.push_back("partial preset " + preset.id);
    }
    out.issue_count = out.diagnostics.size();
    return out;
}
std::size_t favorite_tag_hits(const Document& document,
                              const std::vector<std::string>& tags) {
    std::size_t hits = 0;
    for (const Profile& profile : document.profiles) {
        if (!profile.favorite) continue;
        for (const std::string& tag : tags)
            if (std::find(profile.tags.begin(), profile.tags.end(), tag) !=
                profile.tags.end())
                ++hits;
    }
    return hits;
}
std::optional<std::string> report(const Document& document, int format,
                                  std::string* error) {
    if (format < 0 || format > 2) {
        fail(error, "report format out of range 0..2");
        return std::nullopt;
    }
    const OutputStats summary = stats(document);
    std::string out;
    if (format == 1) {
        out = "id,name,universe,byte_order,channels,tags,locked,favorite,note\n";
        ProfileQuery registry_query;
        registry_query.sort_by = SortField::Registry;
        for (const Profile& p : search_profiles(document, registry_query)) {
            std::string channels;
            for (const Channel& c : p.channels) {
                if (!channels.empty()) channels += ";";
                channels += c.name + "@" + std::to_string(c.slot) + ":" +
                            std::to_string(static_cast<int>(c.width));
            }
            out += csv_escape(p.id) + "," + csv_escape(p.name) + "," +
                   std::to_string(p.universe_id) + "," +
                   (p.byte_order == ByteOrder::LittleEndian ? "LE" : "BE") + "," +
                   csv_escape(channels) + "," + csv_escape(join_tags(p.tags)) +
                   "," + (p.locked ? "1" : "0") + "," +
                   (p.favorite ? "1" : "0") + "," + csv_escape(p.note) + "\n";
        }
    } else {
        out = format == 2 ? "# LUMEN output data report\n\n"
                          : "LUMEN output data report\n";
        out += "Output OFF (interlock), TX OFF; profiles are layout data only.\n";
        out += "Universes " + std::to_string(summary.universes) +
               " profiles " + std::to_string(summary.profiles) +
               " presets " + std::to_string(summary.presets) +
               " templates " + std::to_string(summary.templates) +
               " locked " + std::to_string(summary.locked) +
               " favorites " + std::to_string(summary.favorites) +
               " issues " + std::to_string(summary.issue_count) + "\n";
        ProfileQuery registry_query;
        registry_query.sort_by = SortField::Registry;
        for (const Profile& p : search_profiles(document, registry_query)) {
            out += (format == 2 ? "- " : "") + p.id + " " + p.name + " U" +
                   std::to_string(p.universe_id) + " " +
                   (p.byte_order == ByteOrder::LittleEndian ? "LE" : "BE") +
                   " channels " + std::to_string(p.channels.size()) +
                   " tags " + join_tags(p.tags) +
                   (p.locked ? " locked" : "") +
                   (p.favorite ? " favorite" : "") + "\n";
        }
        for (const std::string& issue : summary.diagnostics)
            out += "issue: " + issue + "\n";
    }
    clear_error(error);
    return out;
}
bool add_template_from_profile(Document& document, std::string template_id,
                               std::string name, std::string_view profile_id,
                               std::string* error) {
    const Profile* profile = find_profile(document, profile_id);
    if (!profile) return fail(error, "profile not found");
    for (const Template& t : document.templates)
        if (t.id == template_id) return fail(error, "template id already exists");
    Document candidate = document;
    candidate.templates.push_back(
        {template_id, name, profile->byte_order, profile->channels});
    if (!validate(candidate, error)) return false;
    document = std::move(candidate);
    document.output_enabled = false;
    clear_error(error);
    return true;
}
bool rename_template(Document& document, std::string_view template_id,
                     std::string new_name, std::string* error) {
    Document candidate = document;
    bool found = false;
    for (Template& t : candidate.templates)
        if (t.id == template_id) { t.name = new_name; found = true; }
    if (!found) return fail(error, "template not found");
    if (!validate(candidate, error)) return false;
    document = std::move(candidate);
    document.output_enabled = false;
    clear_error(error);
    return true;
}
bool instantiate_template(Document& document, std::string_view template_id,
                          std::string profile_id, std::string name,
                          std::uint16_t universe_id, Profile* created,
                          std::string* error) {
    const Template* value = nullptr;
    for (const Template& t : document.templates)
        if (t.id == template_id) value = &t;
    if (!value) return fail(error, "template not found");
    if (find_profile(document, profile_id))
        return fail(error, "profile id already exists");
    ensure_order(document);
    Profile profile;
    profile.id = profile_id;
    profile.name = name;
    profile.universe_id = universe_id;
    profile.byte_order = value->byte_order;
    profile.channels = value->channels;
    Document candidate = document;
    candidate.profiles.push_back(profile);
    candidate.profile_order.push_back(profile_id);
    if (!validate(candidate, error)) return false;
    document = std::move(candidate);
    document.output_enabled = false;
    if (created) *created = profile;
    clear_error(error);
    return true;
}
bool import_policy(std::string_view encoded, Document& document,
                   ImportPolicy policy, ImportResult* result,
                   std::string* error) {
    ImportResult counts;
    Document incoming;
    if (!import_document(encoded, incoming, error)) {
        if (result) *result = counts;
        return false;
    }
    Document candidate = document;
    ensure_order(candidate);
    candidate.output_enabled = false;
    std::map<std::uint16_t, std::uint16_t> universe_map;
    for (const Universe& universe : incoming.universes) {
        const auto existing = std::find_if(
            candidate.universes.begin(), candidate.universes.end(),
            [&](const Universe& u) { return u.id == universe.id; });
        if (existing == candidate.universes.end()) {
            candidate.universes.push_back(universe);
            universe_map[universe.id] = universe.id;
            ++counts.added;
        } else if (existing->name == universe.name) {
            universe_map[universe.id] = universe.id;
        } else if (policy == ImportPolicy::Reject) {
            fail(error, "import conflict: universe " +
                        std::to_string(universe.id));
            if (result) *result = counts;
            return false;
        } else if (policy == ImportPolicy::SkipExisting) {
            universe_map[universe.id] = 0; // profiles on it are skipped
            ++counts.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            existing->name = universe.name;
            universe_map[universe.id] = universe.id;
            ++counts.replaced;
        } else {
            std::uint16_t free_id = 1;
            while (std::any_of(candidate.universes.begin(),
                               candidate.universes.end(),
                               [&](const Universe& u) { return u.id == free_id; }))
                ++free_id;
            candidate.universes.push_back({free_id, universe.name});
            universe_map[universe.id] = free_id;
            ++counts.renamed;
        }
    }
    std::map<std::string, std::string, std::less<>> profile_map;
    for (Profile profile : incoming.profiles) {
        const std::string incoming_id = profile.id;
        const auto mapped = universe_map.find(profile.universe_id);
        if (mapped == universe_map.end() || mapped->second == 0) {
            ++counts.skipped;
            continue;
        }
        profile.universe_id = mapped->second;
        Profile* existing = find_mut(candidate, profile.id);
        if (!existing) {
            candidate.profiles.push_back(profile);
            candidate.profile_order.push_back(profile.id);
            profile_map[incoming_id] = profile.id;
            ++counts.added;
        } else if (policy == ImportPolicy::Reject) {
            fail(error, "import conflict: profile " + profile.id);
            if (result) *result = counts;
            return false;
        } else if (policy == ImportPolicy::SkipExisting) {
            profile_map[incoming_id] = profile.id;
            ++counts.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            if (existing->locked) {
                profile_map[incoming_id] = profile.id;
                ++counts.skipped;
                continue;
            }
            Document trial = candidate;
            *find_mut(trial, profile.id) = profile;
            std::string trial_error;
            if (!validate(trial, &trial_error)) {
                profile_map[incoming_id] = profile.id;
                ++counts.skipped;
                continue;
            }
            candidate = std::move(trial);
            profile_map[incoming_id] = profile.id;
            ++counts.replaced;
        } else {
            std::set<std::string, std::less<>> taken;
            for (const Profile& p : candidate.profiles) taken.insert(p.id);
            profile.id = unique_id(taken, profile.id);
            profile.locked = false;
            candidate.profiles.push_back(profile);
            candidate.profile_order.push_back(profile.id);
            profile_map[incoming_id] = profile.id;
            ++counts.renamed;
        }
    }
    for (Template value : incoming.templates) {
        const bool exists = std::any_of(
            candidate.templates.begin(), candidate.templates.end(),
            [&](const Template& t) { return t.id == value.id; });
        if (!exists) {
            candidate.templates.push_back(value);
            ++counts.added;
        } else if (policy == ImportPolicy::Reject) {
            fail(error, "import conflict: template " + value.id);
            if (result) *result = counts;
            return false;
        } else if (policy == ImportPolicy::SkipExisting) {
            ++counts.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            for (Template& t : candidate.templates)
                if (t.id == value.id) t = value;
            ++counts.replaced;
        } else {
            std::set<std::string, std::less<>> taken;
            for (const Template& t : candidate.templates) taken.insert(t.id);
            value.id = unique_id(taken, value.id);
            candidate.templates.push_back(value);
            ++counts.renamed;
        }
    }
    for (Preset preset : incoming.presets) {
        const auto mapped = profile_map.find(preset.profile_id);
        if (mapped == profile_map.end()) { ++counts.skipped; continue; }
        preset.profile_id = mapped->second;
        const bool exists = std::any_of(
            candidate.presets.begin(), candidate.presets.end(),
            [&](const Preset& p) { return p.id == preset.id; });
        auto trial_add = [&](const Preset& value) {
            Document trial = candidate;
            trial.presets.push_back(value);
            std::string trial_error;
            if (!validate(trial, &trial_error)) return false;
            candidate = std::move(trial);
            return true;
        };
        if (!exists) {
            if (trial_add(preset)) ++counts.added; else ++counts.skipped;
        } else if (policy == ImportPolicy::Reject) {
            fail(error, "import conflict: preset " + preset.id);
            if (result) *result = counts;
            return false;
        } else if (policy == ImportPolicy::SkipExisting) {
            ++counts.skipped;
        } else if (policy == ImportPolicy::ReplaceUnlocked) {
            Document trial = candidate;
            for (Preset& p : trial.presets)
                if (p.id == preset.id) p = preset;
            std::string trial_error;
            if (validate(trial, &trial_error)) {
                candidate = std::move(trial);
                ++counts.replaced;
            } else ++counts.skipped;
        } else {
            std::set<std::string, std::less<>> taken;
            for (const Preset& p : candidate.presets) taken.insert(p.id);
            preset.id = unique_id(taken, preset.id);
            if (trial_add(preset)) ++counts.renamed; else ++counts.skipped;
        }
    }
    if (!validate(candidate, error)) {
        if (result) *result = counts;
        return false;
    }
    candidate.output_enabled = false;
    document = std::move(candidate);
    counts.valid = true;
    if (result) *result = counts;
    clear_error(error);
    return true;
}
std::string profile_signature(const Profile& profile) {
    std::string signature = profile.id + "|U" +
        std::to_string(profile.universe_id) + "|" +
        (profile.byte_order == ByteOrder::LittleEndian ? "LE" : "BE");
    for (const Channel& channel : profile.channels)
        signature += "|" + channel.name + "@" +
                     std::to_string(channel.slot) + ":" +
                     std::to_string(static_cast<int>(channel.width));
    return signature;
}
ProfileProposal propose_profile(const Document& document,
                                const ProfileRequest& request,
                                const TeachFeedback& teach) {
    ProfileProposal proposal;
    const std::string purpose = lower_ascii(request.purpose);
    std::string kind = "custom";
    std::vector<Channel> channels;
    auto has = [&](std::string_view word) {
        return purpose.find(word) != std::string::npos;
    };
    if (has("rgbw")) { kind = "rgbw";
        channels = {{"dimmer",1,1},{"red",2,1},{"green",3,1},{"blue",4,1},{"white",5,1}};
    } else if (has("rgb") || has("color") || has("colour")) { kind = "rgb";
        channels = {{"dimmer",1,1},{"red",2,1},{"green",3,1},{"blue",4,1}};
    } else if (has("moving") || has("pan") || has("tilt") || has("beam") || has("spot")) {
        kind = "moving";
        channels = {{"pan",1,2},{"tilt",3,2},{"dimmer",5,1},{"strobe",6,1}};
    } else if (has("strobe")) { kind = "strobe";
        channels = {{"dimmer",1,1},{"strobe",2,1},{"duration",3,1}};
    } else if (has("laser")) { kind = "laser";
        channels = {{"intensity",1,1},{"pattern",2,1},{"speed",3,1}};
    } else if (has("house") || has("dimmer") || has("wash")) {
        kind = has("house") ? "house" : "dimmer";
        channels = {{"dimmer",1,1}};
    } else {
        channels = {{"dimmer",1,1},{"strobe",2,1}};
    }
    std::uint16_t universe = request.universe_id;
    bool universe_known = false;
    for (const Universe& u : document.universes)
        if (u.id == universe) universe_known = true;
    if (!universe_known) {
        std::size_t best = static_cast<std::size_t>(-1);
        for (const Universe& u : document.universes) {
            std::size_t used = 0;
            for (const Profile& p : document.profiles)
                if (p.universe_id == u.id) ++used;
            if (used < best) { best = used; universe = u.id; }
        }
        universe_known = universe != 0;
    }
    Profile profile;
    profile.universe_id = universe;
    profile.byte_order = ByteOrder::BigEndian;
    profile.channels = channels;
    profile.tags = request.tags;
    if (profile.tags.empty()) profile.tags = {kind};
    profile.favorite = request.favorite;
    profile.note = "AI proposal (data only, output OFF)";
    std::set<std::string, std::less<>> taken;
    for (const Profile& p : document.profiles) taken.insert(p.id);
    const std::string base_id = "ai-" + kind + "-u" + std::to_string(universe);
    int variant = 0;
    while (true) {
        profile.id = variant == 0 ? unique_id(taken, base_id)
            : unique_id(taken, base_id + "-v" + std::to_string(variant + 1));
        profile.name = "AI " + kind + " profile" +
            (variant ? " variant " + std::to_string(variant + 1) : "");
        profile.channels = channels;
        if (variant > 0) {
            std::uint16_t footprint = 0;
            for (const Channel& c : channels)
                footprint = std::max(footprint, static_cast<std::uint16_t>(
                    c.slot + c.width - 1));
            for (Channel& c : profile.channels)
                c.slot = static_cast<std::uint16_t>(c.slot + footprint * variant);
        }
        const std::string signature = profile_signature(profile);
        const bool rejected = std::find(teach.rejected_signatures.begin(),
            teach.rejected_signatures.end(), signature) !=
            teach.rejected_signatures.end();
        if (!rejected || variant >= 8) break;
        ++variant;
    }
    const int purpose_score = kind == "custom" ? 20 : 50;
    const std::size_t tag_hits = favorite_tag_hits(document, request.tags);
    const int tag_score = static_cast<int>(std::min<std::size_t>(tag_hits * 10, 30));
    const int universe_score = universe_known ? 15 : 0;
    proposal.score = purpose_score + tag_score + universe_score +
                     (request.favorite ? 5 : 0);
    proposal.profile = profile;
    proposal.rationale = "purpose " + kind + " score " +
        std::to_string(proposal.score) + " (purpose " +
        std::to_string(purpose_score) + " + favorite-tags " +
        std::to_string(tag_score) + " + universe " +
        std::to_string(universe_score) + ")";
    proposal.explain = "inputs purpose='" + request.purpose + "' tags=" +
        join_tags(request.tags) + " universe=" + std::to_string(universe) +
        " teach accepted=" + std::to_string(teach.accepted) +
        " rejected=" + std::to_string(teach.rejected) +
        " edited=" + std::to_string(teach.edited) + "; " +
        proposal.rationale +
        "; envelope: layout data only, apply is a validated undoable "
        "intent, output OFF, ON request refused by interlock, TX OFF";
    std::string error;
    proposal.valid = validate_profile(profile, &error) && universe_known;
    return proposal;
}
std::string preview_profile(const Document& document, const Profile& profile) {
    std::string error;
    if (!validate_profile(profile, &error))
        return "preview invalid: " + error + "; output OFF, TX OFF";
    bool universe_known = false;
    for (const Universe& u : document.universes)
        if (u.id == profile.universe_id) universe_known = true;
    if (!universe_known)
        return "preview invalid: unknown universe " +
               std::to_string(profile.universe_id) + "; output OFF, TX OFF";
    std::uint16_t footprint = 0;
    for (const Channel& c : profile.channels)
        footprint = std::max(footprint, static_cast<std::uint16_t>(
            c.slot + c.width - 1));
    const bool duplicate = find_profile(document, profile.id) != nullptr;
    return std::string("preview ") + (duplicate ? "duplicate-id" : "valid") +
           ": " + profile.id + " U" + std::to_string(profile.universe_id) +
           " channels " + std::to_string(profile.channels.size()) +
           " footprint " + std::to_string(footprint) +
           "; computed only, output OFF, ON refused, TX OFF";
}

} // namespace lumen::outdata

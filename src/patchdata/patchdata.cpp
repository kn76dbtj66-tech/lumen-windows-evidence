#include "lumen/patchdata/patchdata.hpp"

#include <algorithm>
#include <charconv>
#include <iterator>
#include <set>
#include <tuple>

namespace lumen::patchdata {
namespace {

void set_error(std::string* target, std::string message) {
    if (target != nullptr) {
        *target = std::move(message);
    }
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

bool contains_ci(std::string_view value, std::string_view needle) {
    if (needle.empty()) return true;
    if (needle.size() > value.size()) return false;
    auto fold = [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    };
    for (std::size_t i = 0; i + needle.size() <= value.size(); ++i) {
        bool match = true;
        for (std::size_t j = 0; j < needle.size(); ++j) {
            if (fold(value[i + j]) != fold(needle[j])) {
                match = false;
                break;
            }
        }
        if (match) return true;
    }
    return false;
}

bool valid_text(const std::string& value) {
    return !value.empty() && value.find('\0') == std::string::npos;
}

bool validate_entry(const PatchEntry& entry, std::string* error) {
    if (!valid_text(entry.id) || !valid_text(entry.fixture) ||
        !valid_text(entry.profile)) {
        set_error(error, "id, fixture, and profile must be nonempty text");
        return false;
    }
    if (entry.universe == 0) {
        set_error(error, "universe must be at least 1");
        return false;
    }
    if (entry.address == 0 || entry.address > 512) {
        set_error(error, "address must be in the range 1..512");
        return false;
    }
    if (entry.footprint == 0 || entry.footprint > 512 ||
        static_cast<unsigned>(entry.address) + entry.footprint - 1U > 512U) {
        set_error(error, "footprint must fit within the 512-slot universe");
        return false;
    }
    for (const auto& tag : entry.tags) {
        if (!valid_text(tag)) {
            set_error(error, "tags must be nonempty text");
            return false;
        }
    }
    return true;
}

bool overlaps(const PatchEntry& left, const PatchEntry& right) {
    if (left.universe != right.universe) {
        return false;
    }
    const unsigned left_end =
        static_cast<unsigned>(left.address) + left.footprint - 1U;
    const unsigned right_end =
        static_cast<unsigned>(right.address) + right.footprint - 1U;
    return left.address <= right_end && right.address <= left_end;
}

bool interval_clash(
    const std::map<std::uint16_t, std::map<unsigned, unsigned>>& occupied,
    const PatchEntry& entry, const PatchEntry* ignore) {
    const auto universe = occupied.find(entry.universe);
    if (universe == occupied.end()) return false;
    const unsigned start = entry.address;
    const unsigned end =
        static_cast<unsigned>(entry.address) + entry.footprint - 1U;
    auto it = universe->second.upper_bound(start);
    if (it != universe->second.begin()) {
        auto prev = std::prev(it);
        const bool is_ignore = ignore != nullptr &&
                               ignore->universe == entry.universe &&
                               prev->first == ignore->address;
        if (!is_ignore && prev->second >= start) return true;
    }
    if (it != universe->second.end() && it->first <= end) {
        const bool is_ignore = ignore != nullptr &&
                               ignore->universe == entry.universe &&
                               it->first == ignore->address;
        if (!is_ignore) return true;
        auto next = std::next(it);
        if (next != universe->second.end() && next->first <= end) {
            return true;
        }
    }
    return false;
}

void write_u16(std::string& output, std::uint16_t value) {
    output.push_back(static_cast<char>(value & 0xffU));
    output.push_back(static_cast<char>((value >> 8U) & 0xffU));
}

bool read_u16(std::string_view input, std::size_t& cursor,
              std::uint16_t& value) {
    if (input.size() - cursor < 2U) {
        return false;
    }
    const auto low = static_cast<unsigned char>(input[cursor]);
    const auto high = static_cast<unsigned char>(input[cursor + 1U]);
    value = static_cast<std::uint16_t>(
        static_cast<unsigned>(low) | (static_cast<unsigned>(high) << 8U));
    cursor += 2U;
    return true;
}

void write_text(std::string& output, const std::string& value) {
    write_u16(output, static_cast<std::uint16_t>(value.size()));
    output.append(value);
}

bool read_text(std::string_view input, std::size_t& cursor,
               std::string& value) {
    std::uint16_t size{};
    if (!read_u16(input, cursor, size) || input.size() - cursor < size) {
        return false;
    }
    value.assign(input.substr(cursor, size));
    cursor += size;
    return true;
}

std::string csv_escape(std::string_view value) {
    const bool quote = value.find_first_of(",\"\r\n") != std::string_view::npos;
    if (!quote) {
        return std::string(value);
    }

    std::string result{"\""};
    for (const char c : value) {
        if (c == '"') {
            result.push_back('"');
        }
        result.push_back(c);
    }
    result.push_back('"');
    return result;
}

std::string encode_tags(const std::vector<std::string>& tags) {
    std::string result;
    for (std::size_t i = 0; i < tags.size(); ++i) {
        if (i != 0U) {
            result.push_back(';');
        }
        for (const char c : tags[i]) {
            if (c == '\\' || c == ';') {
                result.push_back('\\');
            }
            result.push_back(c);
        }
    }
    return result;
}

Result<std::vector<std::string>> decode_tags(std::string_view encoded) {
    std::vector<std::string> tags;
    if (encoded.empty()) {
        return Result<std::vector<std::string>>::success(std::move(tags));
    }

    std::string current;
    bool escaped = false;
    for (const char c : encoded) {
        if (escaped) {
            if (c != '\\' && c != ';') {
                return Result<std::vector<std::string>>::failure(
                    "invalid tag escape");
            }
            current.push_back(c);
            escaped = false;
        } else if (c == '\\') {
            escaped = true;
        } else if (c == ';') {
            if (current.empty()) {
                return Result<std::vector<std::string>>::failure(
                    "tags cannot be empty");
            }
            tags.push_back(std::move(current));
            current.clear();
        } else {
            current.push_back(c);
        }
    }
    if (escaped || current.empty()) {
        return Result<std::vector<std::string>>::failure(
            "malformed tag list");
    }
    tags.push_back(std::move(current));
    return Result<std::vector<std::string>>::success(std::move(tags));
}

Result<std::vector<std::vector<std::string>>> parse_csv_rows(
    std::string_view input) {
    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> row;
    std::string field;
    bool quoted = false;
    bool quote_closed = false;

    auto finish_record = [&]() {
        row.push_back(field);
        rows.push_back(row);
        row.clear();
        field.clear();
        quote_closed = false;
    };

    for (std::size_t i = 0; i < input.size(); ++i) {
        const char c = input[i];
        if (quoted) {
            if (c == '"') {
                if (i + 1U < input.size() && input[i + 1U] == '"') {
                    field.push_back('"');
                    ++i;
                } else {
                    quoted = false;
                    quote_closed = true;
                }
            } else {
                field.push_back(c);
            }
            continue;
        }

        if (quote_closed) {
            if (c == ',') {
                row.push_back(field);
                field.clear();
                quote_closed = false;
            } else if (c == '\n' || c == '\r') {
                if (c == '\r' && i + 1U < input.size() &&
                    input[i + 1U] == '\n') {
                    ++i;
                }
                finish_record();
            } else {
                return Result<std::vector<std::vector<std::string>>>::failure(
                    "unexpected character after quoted field");
            }
            continue;
        }

        if (c == '"') {
            if (!field.empty()) {
                return Result<std::vector<std::vector<std::string>>>::failure(
                    "quote inside unquoted field");
            }
            quoted = true;
        } else if (c == ',') {
            row.push_back(field);
            field.clear();
        } else if (c == '\n' || c == '\r') {
            if (c == '\r' && i + 1U < input.size() &&
                input[i + 1U] == '\n') {
                ++i;
            }
            finish_record();
        } else {
            field.push_back(c);
        }
    }

    if (quoted) {
        return Result<std::vector<std::vector<std::string>>>::failure(
            "unterminated quoted field");
    }
    if (!row.empty() || !field.empty() || quote_closed) {
        finish_record();
    }
    if (rows.empty()) {
        return Result<std::vector<std::vector<std::string>>>::failure(
            "CSV is empty");
    }
    return Result<std::vector<std::vector<std::string>>>::success(
        std::move(rows));
}

bool parse_u16(const std::string& text, std::uint16_t& value) {
    unsigned long long parsed{};
    const auto result =
        std::from_chars(text.data(), text.data() + text.size(), parsed);
    if (result.ec != std::errc{} || result.ptr != text.data() + text.size() ||
        parsed > 65535ULL) {
        return false;
    }
    value = static_cast<std::uint16_t>(parsed);
    return true;
}

int compare_text(std::string_view left, std::string_view right) {
    auto fold = [](char c) {
        return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
    };
    const std::size_t common = std::min(left.size(), right.size());
    for (std::size_t i = 0; i < common; ++i) {
        if (fold(left[i]) != fold(right[i])) {
            return fold(left[i]) < fold(right[i]) ? -1 : 1;
        }
    }
    if (left.size() == right.size()) return 0;
    return left.size() < right.size() ? -1 : 1;
}

} // namespace

std::uint16_t Profile::footprint() const noexcept {
    std::uint16_t result{};
    for (const auto& channel : channels) {
        result = std::max(result, channel.offset);
    }
    return result;
}

bool validate_profile(const Profile& profile, std::string* error) {
    if (!valid_text(profile.name)) {
        set_error(error, "profile name must be nonempty text");
        return false;
    }
    if (profile.name.size() > 65535U || profile.channels.empty() ||
        profile.channels.size() > 512U) {
        set_error(error, "profile must have 1..512 channels and fit the codec");
        return false;
    }

    std::set<std::uint16_t> offsets;
    for (const auto& channel : profile.channels) {
        if (!valid_text(channel.name) || channel.name.size() > 65535U) {
            set_error(error, "channel names must be nonempty codec-safe text");
            return false;
        }
        if (channel.offset == 0 || channel.offset > 512) {
            set_error(error, "channel offset must be in the range 1..512");
            return false;
        }
        if (!offsets.insert(channel.offset).second) {
            set_error(error, "channel offsets must be unique");
            return false;
        }
    }
    return true;
}

Result<std::string> encode_profile(const Profile& profile) {
    std::string error;
    if (!validate_profile(profile, &error)) {
        return Result<std::string>::failure(std::move(error));
    }

    std::string output{"LMPF"};
    output.push_back('\1');
    write_text(output, profile.name);
    write_u16(output, static_cast<std::uint16_t>(profile.channels.size()));
    for (const auto& channel : profile.channels) {
        write_text(output, channel.name);
        write_u16(output, channel.offset);
        output.push_back(static_cast<char>(channel.default_value));
    }
    return Result<std::string>::success(std::move(output));
}

Result<Profile> decode_profile(std::string_view encoded) {
    if (encoded.size() < 5U || encoded.substr(0, 4) != "LMPF" ||
        static_cast<unsigned char>(encoded[4]) != 1U) {
        return Result<Profile>::failure("unsupported profile encoding");
    }

    std::size_t cursor = 5U;
    Profile profile;
    std::uint16_t count{};
    if (!read_text(encoded, cursor, profile.name) ||
        !read_u16(encoded, cursor, count)) {
        return Result<Profile>::failure("truncated profile header");
    }
    profile.channels.reserve(count);
    for (std::uint16_t i = 0; i < count; ++i) {
        Channel channel;
        std::uint16_t offset{};
        if (!read_text(encoded, cursor, channel.name) ||
            !read_u16(encoded, cursor, offset) ||
            cursor >= encoded.size()) {
            return Result<Profile>::failure("truncated profile channel");
        }
        channel.offset = offset;
        channel.default_value =
            static_cast<std::uint8_t>(
                static_cast<unsigned char>(encoded[cursor]));
        ++cursor;
        profile.channels.push_back(std::move(channel));
    }
    if (cursor != encoded.size()) {
        return Result<Profile>::failure("trailing bytes in profile encoding");
    }

    std::string error;
    if (!validate_profile(profile, &error)) {
        return Result<Profile>::failure(std::move(error));
    }
    return Result<Profile>::success(std::move(profile));
}

bool EntryRegistry::add(const PatchEntry& entry, std::string* error) {
    if (!validate_entry(entry, error)) {
        return false;
    }
    if (entries_.find(entry.id) != entries_.end()) {
        set_error(error, "duplicate patch entry id");
        return false;
    }
    if (interval_clash(occupied_, entry, nullptr)) {
        set_error(error, "patch address overlaps an existing entry");
        return false;
    }
    entries_.emplace(entry.id, entry);
    order_.push_back(entry.id);
    occupied_[entry.universe][entry.address] =
        static_cast<unsigned>(entry.address) + entry.footprint - 1U;
    return true;
}

bool EntryRegistry::replace(const PatchEntry& entry, std::string* error) {
    const auto found = entries_.find(entry.id);
    if (found == entries_.end()) {
        set_error(error, "patch entry to replace was not found");
        return false;
    }
    if (found->second.locked) {
        set_error(error, "patch entry is locked: replace refused");
        return false;
    }
    if (!validate_entry(entry, error)) {
        return false;
    }
    if (interval_clash(occupied_, entry, &found->second)) {
        set_error(error, "patch address overlaps an existing entry");
        return false;
    }
    occupied_[found->second.universe].erase(found->second.address);
    found->second = entry;  // registry order preserved
    occupied_[entry.universe][entry.address] =
        static_cast<unsigned>(entry.address) + entry.footprint - 1U;
    return true;
}

bool EntryRegistry::erase(std::string_view id) {
    const auto found = entries_.find(id);
    if (found == entries_.end() || found->second.locked) {
        return false;  // missing or locked: locked-safe
    }
    occupied_[found->second.universe].erase(found->second.address);
    entries_.erase(found);
    order_.erase(std::remove(order_.begin(), order_.end(),
                             std::string(id)),
                 order_.end());
    return true;
}

const PatchEntry* EntryRegistry::find(std::string_view id) const noexcept {
    const auto found = entries_.find(id);
    return found == entries_.end() ? nullptr : &found->second;
}

std::size_t EntryRegistry::size() const noexcept {
    return entries_.size();
}

std::vector<PatchEntry> EntryRegistry::entries() const {
    std::vector<PatchEntry> result;
    result.reserve(entries_.size());
    for (const std::string& id : order_) {
        const auto found = entries_.find(id);
        if (found != entries_.end()) result.push_back(found->second);
    }
    return result;
}

std::vector<PatchEntry> EntryRegistry::search(const SearchQuery& query) const {
    std::vector<PatchEntry> result;
    if (query.min_address && query.max_address &&
        *query.min_address > *query.max_address) {
        return result;
    }

    // Registry sort collects in drag order directly (no sort pass).
    std::vector<const PatchEntry*> collection;
    collection.reserve(entries_.size());
    if (query.sort == SortKey::Registry) {
        for (const std::string& id : order_) {
            const auto found = entries_.find(id);
            if (found != entries_.end()) collection.push_back(&found->second);
        }
    } else {
        for (const auto& [id, entry] : entries_) {
            (void)id;
            collection.push_back(&entry);
        }
    }
    for (const PatchEntry* entry_ptr : collection) {
        const PatchEntry& entry = *entry_ptr;
        if (query.universe && entry.universe != *query.universe) {
            continue;
        }
        if (query.favorites_only && !entry.favorite) continue;
        if (query.locked_only && !entry.locked) continue;
        if (query.profile &&
            lower_ascii(entry.profile) != lower_ascii(*query.profile)) {
            continue;
        }
        if (query.min_address && entry.address < *query.min_address) {
            continue;
        }
        if (query.max_address && entry.address > *query.max_address) {
            continue;
        }
        if (query.tag) {
            const bool found_tag = std::any_of(
                entry.tags.begin(), entry.tags.end(), [&](const auto& tag) {
                    return contains_ci(tag, *query.tag);
                });
            if (!found_tag) {
                continue;
            }
        }
        if (!query.text.empty()) {
            bool found_text = contains_ci(entry.id, query.text) ||
                              contains_ci(entry.fixture, query.text) ||
                              contains_ci(entry.profile, query.text);
            if (!found_text) {
                found_text = std::any_of(
                    entry.tags.begin(), entry.tags.end(), [&](const auto& tag) {
                        return contains_ci(tag, query.text);
                    });
            }
            if (!found_text) {
                continue;
            }
        }
        result.push_back(entry);
    }

    std::map<std::string, std::size_t> registry_index;
    if (query.sort == SortKey::Registry) {
        for (std::size_t i = 0; i < order_.size(); ++i) {
            registry_index[order_[i]] = i;
        }
    }
    auto less = [&](const PatchEntry& left, const PatchEntry& right) {
        int comparison{};
        switch (query.sort) {
        case SortKey::Fixture:
            comparison = compare_text(left.fixture, right.fixture);
            break;
        case SortKey::Profile:
            comparison = compare_text(left.profile, right.profile);
            break;
        case SortKey::Address:
            if (left.universe != right.universe) {
                comparison = left.universe < right.universe ? -1 : 1;
            } else if (left.address != right.address) {
                comparison = left.address < right.address ? -1 : 1;
            }
            break;
        case SortKey::Footprint:
            if (left.footprint != right.footprint) {
                comparison = left.footprint < right.footprint ? -1 : 1;
            }
            break;
        case SortKey::Registry: {
            const std::size_t li = registry_index[left.id];
            const std::size_t ri = registry_index[right.id];
            if (li != ri) comparison = li < ri ? -1 : 1;
            break;
        }
        case SortKey::Id:
            comparison = compare_text(left.id, right.id);
            break;
        }
        if (comparison == 0) {
            comparison = compare_text(left.id, right.id);
        }
        return query.descending ? comparison > 0 : comparison < 0;
    };
    if (query.sort == SortKey::Registry) {
        if (query.descending) {
            std::reverse(result.begin(), result.end());
        }
        return result;
    }
    std::sort(result.begin(), result.end(), less);
    return result;
}

bool EntryRegistry::import_csv(std::string_view csv, std::string* error) {
    auto parsed = patchdata::import_csv(csv);
    if (!parsed) {
        set_error(error, parsed.error);
        return false;
    }

    EntryRegistry staged = *this;
    for (const auto& entry : parsed.value) {
        if (!staged.add(entry, error)) {
            return false;
        }
    }
    entries_.swap(staged.entries_);
    order_.swap(staged.order_);
    occupied_.swap(staged.occupied_);
    return true;
}

bool TemplateRegistry::add(const PatchTemplate& value, std::string* error) {
    if (!valid_text(value.name)) {
        set_error(error, "template name must be nonempty text");
        return false;
    }
    PatchEntry probe{"template", value.fixture, value.profile, 1, 1,
                     value.footprint, value.tags};
    if (!validate_entry(probe, error)) {
        return false;
    }

    const std::string key = lower_ascii(value.name);
    if (templates_.find(key) != templates_.end()) {
        set_error(error, "duplicate template name");
        return false;
    }
    templates_.emplace(key, value);
    return true;
}

const PatchTemplate* TemplateRegistry::find(std::string_view name) const noexcept {
    const auto found = templates_.find(lower_ascii(name));
    return found == templates_.end() ? nullptr : &found->second;
}

std::vector<PatchTemplate> TemplateRegistry::templates() const {
    std::vector<PatchTemplate> result;
    result.reserve(templates_.size());
    for (const auto& [key, value] : templates_) {
        (void)key;
        result.push_back(value);
    }
    return result;
}

Result<PatchEntry> TemplateRegistry::instantiate(
    std::string_view name, std::string id, std::uint16_t universe,
    std::uint16_t address) const {
    const auto* value = find(name);
    if (value == nullptr) {
        return Result<PatchEntry>::failure("template was not found");
    }
    PatchEntry entry{std::move(id), value->fixture, value->profile, universe,
                     address, value->footprint, value->tags};
    std::string error;
    if (!validate_entry(entry, &error)) {
        return Result<PatchEntry>::failure(std::move(error));
    }
    return Result<PatchEntry>::success(std::move(entry));
}

Result<std::vector<PatchEntry>> import_csv(std::string_view csv) {
    auto parsed = parse_csv_rows(csv);
    if (!parsed) {
        return Result<std::vector<PatchEntry>>::failure(parsed.error);
    }

    const std::vector<std::string> header{
        "id", "fixture", "profile", "universe", "address", "footprint", "tags"};
    if (parsed.value.empty() || parsed.value.front() != header) {
        return Result<std::vector<PatchEntry>>::failure(
            "CSV header must be id,fixture,profile,universe,address,footprint,tags");
    }

    std::vector<PatchEntry> result;
    EntryRegistry check;
    for (std::size_t row_index = 1; row_index < parsed.value.size(); ++row_index) {
        const auto& row = parsed.value[row_index];
        if (row.size() == 1U && row[0].empty()) {
            continue;
        }
        if (row.size() != 7U) {
            return Result<std::vector<PatchEntry>>::failure(
                "CSV record must contain seven fields");
        }

        PatchEntry entry;
        entry.id = row[0];
        entry.fixture = row[1];
        entry.profile = row[2];
        if (!parse_u16(row[3], entry.universe) ||
            !parse_u16(row[4], entry.address) ||
            !parse_u16(row[5], entry.footprint)) {
            return Result<std::vector<PatchEntry>>::failure(
                "CSV numeric field is invalid or out of range");
        }
        auto tags = decode_tags(row[6]);
        if (!tags) {
            return Result<std::vector<PatchEntry>>::failure(tags.error);
        }
        entry.tags = std::move(tags.value);

        std::string error;
        if (!check.add(entry, &error)) {
            return Result<std::vector<PatchEntry>>::failure(
                "invalid CSV record " + std::to_string(row_index + 1U) + ": " +
                error);
        }
        result.push_back(std::move(entry));
    }
    return Result<std::vector<PatchEntry>>::success(std::move(result));
}

Result<std::string> export_csv(const std::vector<PatchEntry>& entries) {
    EntryRegistry registry;
    for (const auto& entry : entries) {
        std::string error;
        if (!registry.add(entry, &error)) {
            return Result<std::string>::failure(std::move(error));
        }
    }

    std::string output{"id,fixture,profile,universe,address,footprint,tags\n"};
    for (const auto& entry : registry.entries()) {
        output += csv_escape(entry.id) + "," + csv_escape(entry.fixture) + "," +
                  csv_escape(entry.profile) + "," +
                  std::to_string(entry.universe) + "," +
                  std::to_string(entry.address) + "," +
                  std::to_string(entry.footprint) + "," +
                  csv_escape(encode_tags(entry.tags)) + "\n";
    }
    return Result<std::string>::success(std::move(output));
}

// --- Depth (S07.91): locked/favorite/note, registry order,
// duplicate/rename, batch, import policies, gaps/stats/report,
// AI placement hooks. Model only, TX OFF. -------------------------

bool EntryRegistry::set_locked(std::string_view id, bool value,
                               std::string* error) {
    const auto found = entries_.find(id);
    if (found == entries_.end()) {
        set_error(error, "patch entry not found");
        return false;
    }
    found->second.locked = value;
    return true;
}

bool EntryRegistry::set_favorite(std::string_view id, bool value,
                                 std::string* error) {
    const auto found = entries_.find(id);
    if (found == entries_.end()) {
        set_error(error, "patch entry not found");
        return false;
    }
    if (found->second.locked) {
        set_error(error, "patch entry is locked: favorite refused");
        return false;
    }
    found->second.favorite = value;
    return true;
}

bool EntryRegistry::set_note(std::string_view id, std::string note,
                             std::string* error) {
    const auto found = entries_.find(id);
    if (found == entries_.end()) {
        set_error(error, "patch entry not found");
        return false;
    }
    if (found->second.locked) {
        set_error(error, "patch entry is locked: note refused");
        return false;
    }
    if (note.find('\0') != std::string::npos || note.size() > 512U) {
        set_error(error, "note must be text up to 512 bytes");
        return false;
    }
    found->second.note = std::move(note);
    return true;
}

bool EntryRegistry::move(std::string_view id, std::size_t new_index,
                         std::string* error) {
    const auto found = entries_.find(id);
    if (found == entries_.end()) {
        set_error(error, "patch entry not found");
        return false;
    }
    if (found->second.locked) {
        set_error(error, "patch entry is locked: move refused");
        return false;
    }
    const auto at = std::find(order_.begin(), order_.end(), std::string(id));
    if (at == order_.end()) {
        set_error(error, "patch entry not in registry order");
        return false;
    }
    const std::string value = *at;
    order_.erase(at);
    const std::size_t target = std::min(new_index, order_.size());
    order_.insert(order_.begin() + static_cast<std::ptrdiff_t>(target),
                  value);
    return true;
}

bool EntryRegistry::rename_id(std::string_view id, std::string new_id,
                              std::string* error) {
    const auto found = entries_.find(id);
    if (found == entries_.end()) {
        set_error(error, "patch entry not found");
        return false;
    }
    if (found->second.locked) {
        set_error(error, "patch entry is locked: rename refused");
        return false;
    }
    if (!valid_text(new_id)) {
        set_error(error, "new id must be nonempty text");
        return false;
    }
    if (new_id != id && entries_.find(new_id) != entries_.end()) {
        set_error(error, "duplicate patch entry id");
        return false;
    }
    PatchEntry entry = found->second;
    entries_.erase(found);
    entry.id = new_id;
    entries_.emplace(new_id, entry);
    std::replace(order_.begin(), order_.end(), std::string(id), new_id);
    return true;
}

std::vector<Gap> EntryRegistry::gaps(std::uint16_t universe) const {
    std::vector<Gap> result;
    unsigned cursor = 1;
    const auto found = occupied_.find(universe);
    if (found != occupied_.end()) {
        for (const auto& [start, end] : found->second) {
            if (start > cursor) {
                result.push_back(
                    {universe, static_cast<std::uint16_t>(cursor),
                     static_cast<std::uint16_t>(start - cursor)});
            }
            cursor = std::max(cursor, end + 1U);
        }
    }
    if (cursor <= 512U) {
        result.push_back({universe, static_cast<std::uint16_t>(cursor),
                          static_cast<std::uint16_t>(513U - cursor)});
    }
    return result;
}

std::optional<std::uint16_t> EntryRegistry::find_free(
    std::uint16_t universe, std::uint16_t footprint,
    std::uint16_t start) const {
    if (footprint == 0 || footprint > 512) return std::nullopt;
    for (const Gap& gap : gaps(universe)) {
        const unsigned from = std::max<unsigned>(gap.start, start);
        const unsigned gap_end =
            static_cast<unsigned>(gap.start) + gap.size - 1U;
        if (from + footprint - 1U <= gap_end) {
            return static_cast<std::uint16_t>(from);
        }
    }
    return std::nullopt;
}

Result<PatchEntry> EntryRegistry::duplicate(std::string_view id,
                                            std::string new_id) const {
    const PatchEntry* source = find(id);
    if (source == nullptr) {
        return Result<PatchEntry>::failure("patch entry not found");
    }
    if (!valid_text(new_id) || entries_.find(new_id) != entries_.end()) {
        return Result<PatchEntry>::failure("duplicate patch entry id");
    }
    const auto address = find_free(source->universe, source->footprint);
    if (!address) {
        return Result<PatchEntry>::failure(
            "no free slot in universe for duplicate footprint");
    }
    PatchEntry copy = *source;
    copy.id = std::move(new_id);
    copy.address = *address;
    copy.locked = false;  // the copy is a new, editable entry
    return Result<PatchEntry>::success(std::move(copy));
}

BatchResult EntryRegistry::batch(const std::vector<std::string>& ids,
                                 std::string_view op,
                                 std::string_view value_text, int value_int,
                                 std::string* error) {
    BatchResult result;
    const bool known = op == "delete" || op == "add-tag" ||
                       op == "remove-tag" || op == "prefix-fixture" ||
                       op == "favorite" || op == "lock" ||
                       op == "move-universe";
    if (!known) {
        set_error(error, "unknown batch op");
        return result;
    }
    if ((op == "add-tag" || op == "remove-tag" ||
         op == "prefix-fixture") &&
        !valid_text(std::string(value_text))) {
        set_error(error, "batch value must be nonempty text");
        return result;
    }
    if (op == "move-universe" && (value_int < 1 || value_int > 65535)) {
        set_error(error, "batch universe out of range");
        return result;
    }
    result.valid = true;
    std::set<std::string> seen;
    for (const std::string& id : ids) {
        if (!seen.insert(id).second) continue;  // dedupe, counted once
        const auto found = entries_.find(id);
        if (found == entries_.end()) {
            ++result.missing;
            continue;
        }
        PatchEntry& entry = found->second;
        if (entry.locked && op != "lock") {
            ++result.locked;
            continue;
        }
        if (op == "delete") {
            occupied_[entry.universe].erase(entry.address);
            entries_.erase(found);
            order_.erase(std::remove(order_.begin(), order_.end(), id),
                         order_.end());
            ++result.changed;
        } else if (op == "add-tag") {
            if (std::find(entry.tags.begin(), entry.tags.end(),
                          value_text) == entry.tags.end()) {
                entry.tags.emplace_back(value_text);
                ++result.changed;
            } else {
                ++result.skipped;
            }
        } else if (op == "remove-tag") {
            const auto at =
                std::find(entry.tags.begin(), entry.tags.end(), value_text);
            if (at != entry.tags.end()) {
                entry.tags.erase(at);
                ++result.changed;
            } else {
                ++result.skipped;
            }
        } else if (op == "prefix-fixture") {
            entry.fixture = std::string(value_text) + entry.fixture;
            ++result.changed;
        } else if (op == "favorite") {
            entry.favorite = value_int != 0;
            ++result.changed;
        } else if (op == "lock") {
            entry.locked = value_int != 0;
            ++result.changed;
        } else {  // move-universe: overlap guard per entry
            PatchEntry moved = entry;
            moved.universe = static_cast<std::uint16_t>(value_int);
            if (interval_clash(occupied_, moved, nullptr)) {
                ++result.skipped;
            } else {
                occupied_[entry.universe].erase(entry.address);
                entry.universe = moved.universe;
                occupied_[entry.universe][entry.address] =
                    static_cast<unsigned>(entry.address) +
                    entry.footprint - 1U;
                ++result.changed;
            }
        }
    }
    return result;
}

bool EntryRegistry::import_csv_policy(std::string_view csv,
                                      ImportPolicy policy,
                                      ImportResult* result,
                                      std::string* error) {
    ImportResult counts;
    auto parsed = patchdata::import_csv(csv);
    if (!parsed) {
        set_error(error, parsed.error);
        if (result != nullptr) *result = counts;
        return false;
    }
    if (policy == ImportPolicy::Reject) {
        if (!import_csv(csv, error)) {
            if (result != nullptr) *result = counts;
            return false;
        }
        counts.added = parsed.value.size();
        counts.valid = true;
        if (result != nullptr) *result = counts;
        return true;
    }
    EntryRegistry staged = *this;  // atomic: swap only at the end
    for (PatchEntry entry : parsed.value) {
        const auto existing = staged.entries_.find(entry.id);
        if (existing != staged.entries_.end()) {
            if (policy == ImportPolicy::SkipExisting) {
                ++counts.skipped;
                continue;
            }
            if (policy == ImportPolicy::ReplaceUnlocked) {
                if (existing->second.locked) {
                    ++counts.skipped;
                    continue;
                }
                PatchEntry replacement = entry;
                replacement.locked = existing->second.locked;
                replacement.favorite = existing->second.favorite;
                replacement.note = existing->second.note;
                std::string replace_error;
                if (staged.replace(replacement, &replace_error)) {
                    ++counts.replaced;
                } else {
                    ++counts.skipped;  // overlap guard kept the old row
                }
                continue;
            }
            // RenameIncoming: id-2, id-3, ... until free.
            std::string renamed = entry.id;
            for (int suffix = 2;
                 staged.entries_.find(renamed) != staged.entries_.end();
                 ++suffix) {
                renamed = entry.id + "-" + std::to_string(suffix);
            }
            entry.id = renamed;
            std::string add_error;
            if (staged.add(entry, &add_error)) {
                ++counts.renamed;
                ++counts.added;
            } else {
                ++counts.skipped;  // address overlap cannot be renamed
            }
            continue;
        }
        std::string add_error;
        if (staged.add(entry, &add_error)) {
            ++counts.added;
        } else {
            ++counts.skipped;  // overlap with an existing entry
        }
    }
    entries_.swap(staged.entries_);
    order_.swap(staged.order_);
    occupied_.swap(staged.occupied_);
    counts.valid = true;
    if (result != nullptr) *result = counts;
    return true;
}

PatchStats EntryRegistry::stats() const {
    PatchStats out;
    out.entries = entries_.size();
    std::set<std::uint16_t> universes;
    for (const auto& [id, entry] : entries_) {
        (void)id;
        universes.insert(entry.universe);
        out.used_slots += entry.footprint;
        if (entry.locked) ++out.locked;
        if (entry.favorite) ++out.favorites;
    }
    out.universes = universes.size();
    for (const std::uint16_t universe : universes) {
        std::size_t used = 0;
        for (const Gap& gap : gaps(universe)) {
            out.free_slots += gap.size;
            out.largest_gap = std::max<std::size_t>(out.largest_gap, gap.size);
            if (gap.size == 1U && gap.start > 1U) {
                out.diagnostics.push_back(
                    "U" + std::to_string(universe) + " single-slot gap at " +
                    std::to_string(gap.start));
            }
        }
        for (const auto& [id, entry] : entries_) {
            (void)id;
            if (entry.universe == universe) used += entry.footprint;
        }
        if (used >= 461U) {  // >=90% of 512
            out.diagnostics.push_back(
                "U" + std::to_string(universe) + " nearly full (" +
                std::to_string(used) + "/512 slots)");
        }
    }
    out.issue_count = out.diagnostics.size();
    return out;
}

Result<std::string> EntryRegistry::report(int format) const {
    if (format == 1) {
        return export_csv(entries());
    }
    if (format != 0 && format != 2) {
        return Result<std::string>::failure("report format must be 0, 1 or 2");
    }
    const PatchStats summary = stats();
    const bool md = format == 2;
    std::string out = md ? "# Patch report (model only, TX OFF)\n\n"
                         : "Patch report (model only, TX OFF)\n";
    out += "Entries " + std::to_string(summary.entries) + " · universes " +
           std::to_string(summary.universes) + " · used slots " +
           std::to_string(summary.used_slots) + " · free slots (used "
           "universes) " +
           std::to_string(summary.free_slots) + " · locked " +
           std::to_string(summary.locked) + " · favorites " +
           std::to_string(summary.favorites) + " · largest gap " +
           std::to_string(summary.largest_gap) + "\n";
    if (md) {
        out += "\n| Universe | Address | Id | Fixture | Profile | "
               "Footprint | Tags |\n|---|---|---|---|---|---|---|\n";
    }
    SearchQuery query;
    query.sort = SortKey::Address;
    for (const PatchEntry& entry : search(query)) {
        const unsigned end =
            static_cast<unsigned>(entry.address) + entry.footprint - 1U;
        if (md) {
            out += "| " + std::to_string(entry.universe) + " | " +
                   std::to_string(entry.address) + "-" + std::to_string(end) +
                   " | " + entry.id + " | " + entry.fixture + " | " +
                   entry.profile + " | " + std::to_string(entry.footprint) +
                   " | " + encode_tags(entry.tags) + " |\n";
        } else {
            out += "U" + std::to_string(entry.universe) + " " +
                   std::to_string(entry.address) + "-" + std::to_string(end) +
                   " " + entry.id + " " + entry.fixture + " [" +
                   entry.profile + "]" +
                   (entry.locked ? " locked" : "") +
                   (entry.favorite ? " favorite" : "") + "\n";
        }
    }
    for (const std::string& issue : summary.diagnostics) {
        out += (md ? "- " : "issue: ") + issue + "\n";
    }
    out += "Physical output blocked: patch model only, TX OFF.\n";
    return Result<std::string>::success(std::move(out));
}

bool TemplateRegistry::erase(std::string_view name) {
    return templates_.erase(lower_ascii(name)) != 0U;
}

bool TemplateRegistry::rename(std::string_view name, std::string new_name,
                              std::string* error) {
    const auto found = templates_.find(lower_ascii(name));
    if (found == templates_.end()) {
        set_error(error, "template was not found");
        return false;
    }
    if (!valid_text(new_name)) {
        set_error(error, "template name must be nonempty text");
        return false;
    }
    const std::string key = lower_ascii(new_name);
    if (key != found->first &&
        templates_.find(key) != templates_.end()) {
        set_error(error, "duplicate template name");
        return false;
    }
    PatchTemplate value = found->second;
    templates_.erase(found);
    value.name = new_name;
    templates_.emplace(key, std::move(value));
    return true;
}

std::string placement_key(std::uint16_t universe, std::uint16_t address) {
    return std::to_string(universe) + ":" + std::to_string(address);
}

PlacementProposal propose_placement(const EntryRegistry& registry,
                                    const PlacementRequest& request,
                                    const TeachFeedback& teach) {
    PlacementProposal proposal;
    PatchEntry probe{"proposal", request.fixture, request.profile, 1, 1,
                     request.footprint, request.tags};
    std::string error;
    if (!validate_entry(probe, &error)) {
        proposal.rationale = error;
        proposal.explain = "propose refused: " + error +
                           "; output blocked, TX OFF";
        return proposal;
    }
    std::set<std::uint16_t> universes;
    std::set<std::uint16_t> profile_universes;
    for (const PatchEntry& entry : registry.entries()) {
        universes.insert(entry.universe);
        if (lower_ascii(entry.profile) == lower_ascii(request.profile)) {
            profile_universes.insert(entry.universe);
        }
    }
    if (request.preferred_universe != 0) {
        universes.insert(request.preferred_universe);
    }
    if (universes.empty()) universes.insert(1);
    const std::set<std::string> rejected(teach.rejected_placements.begin(),
                                         teach.rejected_placements.end());
    int best_score = -1;
    for (const std::uint16_t universe : universes) {
        for (const Gap& gap : registry.gaps(universe)) {
            if (gap.size < request.footprint) continue;
            // Candidate starts: gap start, plus the first start the
            // operator has not teach-rejected inside this gap.
            for (unsigned start = gap.start;
                 start + request.footprint - 1U <=
                     static_cast<unsigned>(gap.start) + gap.size - 1U;
                 ++start) {
                if (rejected.count(placement_key(
                        universe, static_cast<std::uint16_t>(start)))) {
                    continue;
                }
                int score = 50;
                if (gap.size == request.footprint) score += 30;  // exact fit
                else if (static_cast<unsigned>(gap.size - request.footprint) <= 4U) score += 15;
                if (universe == request.preferred_universe) score += 20;
                if (start == gap.start) score += 5;  // keeps tail free
                if (profile_universes.count(universe)) {
                    score += 2;  // group same profile together
                }
                if (score > best_score) {
                    best_score = score;
                    proposal.entry = probe;
                    proposal.entry.universe = universe;
                    proposal.entry.address =
                        static_cast<std::uint16_t>(start);
                    proposal.score = score;
                }
                break;  // only the first admissible start per gap
            }
        }
    }
    if (best_score < 0) {
        proposal.rationale =
            "no free gap fits footprint " +
            std::to_string(request.footprint) +
            " in known universes (teach-rejected excluded)";
        proposal.explain = "propose: " + proposal.rationale +
                           "; output blocked, TX OFF";
        return proposal;
    }
    proposal.valid = true;
    proposal.rationale =
        "first-fit gap U" + std::to_string(proposal.entry.universe) +
        " @" + std::to_string(proposal.entry.address) + " footprint " +
        std::to_string(request.footprint);
    proposal.explain =
        "inputs fixture=" + request.fixture + " profile=" +
        request.profile + " footprint=" +
        std::to_string(request.footprint) + " preferredUniverse=" +
        std::to_string(request.preferred_universe) +
        " teach accepted=" + std::to_string(teach.accepted) +
        " rejected=" + std::to_string(teach.rejected) +
        " edited=" + std::to_string(teach.edited) + "; verdict " +
        proposal.rationale + "; confidence score " +
        std::to_string(proposal.score) +
        "/100; apply only as validated undoable intent; physical "
        "output blocked, TX OFF";
    return proposal;
}

std::string preview_placement(const EntryRegistry& registry,
                              const PatchEntry& entry) {
    std::string error;
    if (!validate_entry(entry, &error)) {
        return "preview refused: " + error + "; output blocked, TX OFF";
    }
    if (registry.find(entry.id) != nullptr) {
        return "preview refused: duplicate patch entry id " + entry.id +
               "; output blocked, TX OFF";
    }
    for (const PatchEntry& existing : registry.entries()) {
        if (overlaps(entry, existing)) {
            return "preview refused: overlaps " + existing.id + " U" +
                   std::to_string(existing.universe) + " @" +
                   std::to_string(existing.address) + "; output blocked, "
                   "TX OFF";
        }
    }
    return "preview ok: " + entry.id + " U" +
           std::to_string(entry.universe) + " @" +
           std::to_string(entry.address) + "-" +
           std::to_string(static_cast<unsigned>(entry.address) +
                          entry.footprint - 1U) +
           " no overlap; apply is undoable; physical output blocked, "
           "TX OFF";
}

} // namespace lumen::patchdata

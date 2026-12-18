#include "lumen/chgdata/chgdata.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace lumen::chgdata {
namespace {

constexpr std::string_view data_magic = "LUMEN-CHGDATA/1\n";
constexpr std::string_view profile_magic = "LUMEN-CHGPROFILE/1\n";

void set_error(std::string* error, std::string_view message) {
    if (error != nullptr) {
        error->assign(message);
    }
}

bool valid_date(std::string_view date) {
    if (date.empty()) {
        return true;
    }
    if (date.size() != 10 || date[4] != '-' || date[7] != '-') {
        return false;
    }
    for (std::size_t i = 0; i < date.size(); ++i) {
        if (i != 4 && i != 7 && (date[i] < '0' || date[i] > '9')) {
            return false;
        }
    }
    const int month = (date[5] - '0') * 10 + (date[6] - '0');
    const int day = (date[8] - '0') * 10 + (date[9] - '0');
    return month >= 1 && month <= 12 && day >= 1 && day <= 31;
}

bool validate_entry(const ChangelogEntry& entry, std::string* error) {
    if (entry.id.empty()) {
        set_error(error, "entry ID is empty");
        return false;
    }
    if (entry.version.empty()) {
        set_error(error, "entry version is empty");
        return false;
    }
    if (entry.title.empty()) {
        set_error(error, "entry title is empty");
        return false;
    }
    if (kind_name(entry.kind).empty()) {
        set_error(error, "entry kind is invalid");
        return false;
    }
    if (!valid_date(entry.date)) {
        set_error(error, "entry date must use YYYY-MM-DD");
        return false;
    }
    for (const auto& tag : entry.tags) {
        if (tag.empty()) {
            set_error(error, "entry tags cannot be empty");
            return false;
        }
    }
    for (const auto& link : entry.links) {
        if (link.empty()) {
            set_error(error, "entry links cannot be empty");
            return false;
        }
    }
    set_error(error, {});
    return true;
}

template <typename T>
void sort_unique(std::vector<T>& values) {
    std::sort(values.begin(), values.end());
    values.erase(std::unique(values.begin(), values.end()), values.end());
}

void canonicalize_entry(ChangelogEntry& entry) {
    sort_unique(entry.tags);
    sort_unique(entry.links);
}

char lower_ascii(char ch) {
    if (ch >= 'A' && ch <= 'Z') {
        return static_cast<char>(ch - 'A' + 'a');
    }
    return ch;
}

bool contains_ci(std::string_view text, std::string_view query) {
    if (query.empty()) {
        return true;
    }
    if (query.size() > text.size()) {
        return false;
    }
    for (std::size_t start = 0; start <= text.size() - query.size(); ++start) {
        std::size_t offset = 0;
        while (offset < query.size() &&
               lower_ascii(text[start + offset]) == lower_ascii(query[offset])) {
            ++offset;
        }
        if (offset == query.size()) {
            return true;
        }
    }
    return false;
}

int compare_ci(std::string_view left, std::string_view right) {
    const std::size_t shared = std::min(left.size(), right.size());
    for (std::size_t i = 0; i < shared; ++i) {
        const char a = lower_ascii(left[i]);
        const char b = lower_ascii(right[i]);
        if (a < b) {
            return -1;
        }
        if (a > b) {
            return 1;
        }
    }
    if (left.size() < right.size()) {
        return -1;
    }
    if (left.size() > right.size()) {
        return 1;
    }
    return 0;
}

std::string sort_name(SortField field) {
    switch (field) {
    case SortField::Id: return "id";
    case SortField::Date: return "date";
    case SortField::Version: return "version";
    case SortField::Title: return "title";
    }
    return {};
}

bool parse_sort(std::string_view name, SortField& field) {
    if (name == "id") {
        field = SortField::Id;
    } else if (name == "date") {
        field = SortField::Date;
    } else if (name == "version") {
        field = SortField::Version;
    } else if (name == "title") {
        field = SortField::Title;
    } else {
        return false;
    }
    return true;
}

bool parse_kind(std::string_view name, ChangeKind& kind) {
    if (name == "added") {
        kind = ChangeKind::Added;
    } else if (name == "changed") {
        kind = ChangeKind::Changed;
    } else if (name == "fixed") {
        kind = ChangeKind::Fixed;
    } else if (name == "security") {
        kind = ChangeKind::Security;
    } else if (name == "removed") {
        kind = ChangeKind::Removed;
    } else if (name == "note") {
        kind = ChangeKind::Note;
    } else {
        return false;
    }
    return true;
}

std::string escape_field(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const char ch : value) {
        switch (ch) {
        case '\\': result += "\\\\"; break;
        case '\t': result += "\\t"; break;
        case '\n': result += "\\n"; break;
        case '\r': result += "\\r"; break;
        default: result += ch; break;
        }
    }
    return result;
}

std::string encode_row(const std::vector<std::string>& fields) {
    std::string result;
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (i != 0) {
            result += '\t';
        }
        result += escape_field(fields[i]);
    }
    return result;
}

bool decode_row(std::string_view row, std::vector<std::string>& fields) {
    fields.clear();
    std::string field;
    bool escaped = false;
    for (const char ch : row) {
        if (escaped) {
            switch (ch) {
            case '\\': field += '\\'; break;
            case 't': field += '\t'; break;
            case 'n': field += '\n'; break;
            case 'r': field += '\r'; break;
            default: return false;
            }
            escaped = false;
        } else if (ch == '\\') {
            escaped = true;
        } else if (ch == '\t') {
            fields.push_back(std::move(field));
            field.clear();
        } else {
            field += ch;
        }
    }
    if (escaped) {
        return false;
    }
    fields.push_back(std::move(field));
    return true;
}

bool parse_size(std::string_view text, std::size_t& value) {
    if (text.empty()) {
        return false;
    }
    const char* begin = text.data();
    const char* end = begin + text.size();
    const auto parsed = std::from_chars(begin, end, value);
    return parsed.ec == std::errc{} && parsed.ptr == end;
}

bool parse_bool(std::string_view text, bool& value) {
    if (text == "0") {
        value = false;
    } else if (text == "1") {
        value = true;
    } else {
        return false;
    }
    return true;
}

void canonicalize_search(SearchOptions& search) {
    sort_unique(search.versions);
    sort_unique(search.required_tags);
    std::sort(search.kinds.begin(), search.kinds.end(),
              [](ChangeKind left, ChangeKind right) {
                  return kind_name(left) < kind_name(right);
              });
    search.kinds.erase(std::unique(search.kinds.begin(), search.kinds.end()),
                       search.kinds.end());
}

bool valid_profile(const Profile& profile) {
    if (sort_name(profile.search.sort).empty() ||
        !valid_date(profile.search.date_from) ||
        !valid_date(profile.search.date_to)) {
        return false;
    }
    return profile.search.date_from.empty() || profile.search.date_to.empty() ||
           profile.search.date_from <= profile.search.date_to;
}

bool decode_entries(std::string_view data, std::vector<ChangelogEntry>& entries,
                    std::string* error) {
    if (!data.starts_with(data_magic)) {
        set_error(error, "invalid changelog header");
        return false;
    }

    std::vector<ChangelogEntry> decoded;
    std::map<std::string, bool, std::less<>> seen;
    std::string_view rest = data.substr(data_magic.size());
    while (!rest.empty()) {
        const std::size_t newline = rest.find('\n');
        const std::string_view row = rest.substr(0, newline);
        if (row.empty()) {
            set_error(error, "empty changelog row");
            return false;
        }

        std::vector<std::string> fields;
        if (!decode_row(row, fields) || fields.size() < 10 || fields[0] != "E") {
            set_error(error, "malformed changelog row");
            return false;
        }

        ChangelogEntry entry;
        entry.id = fields[1];
        entry.version = fields[2];
        entry.date = fields[3];
        if (!parse_kind(fields[4], entry.kind)) {
            set_error(error, "unknown changelog kind");
            return false;
        }
        entry.title = fields[5];
        entry.body = fields[6];
        if (!parse_bool(fields[7], entry.breaking)) {
            set_error(error, "invalid breaking flag");
            return false;
        }

        std::size_t tag_count = 0;
        if (!parse_size(fields[8], tag_count)) {
            set_error(error, "invalid tag count");
            return false;
        }
        std::size_t pos = 9;
        if (tag_count > fields.size() - pos) {
            set_error(error, "truncated tag list");
            return false;
        }
        for (std::size_t i = 0; i < tag_count; ++i) {
            entry.tags.push_back(fields[pos++]);
        }
        if (pos >= fields.size()) {
            set_error(error, "missing link count");
            return false;
        }
        std::size_t link_count = 0;
        if (!parse_size(fields[pos++], link_count) ||
            link_count != fields.size() - pos) {
            set_error(error, "invalid link count");
            return false;
        }
        for (; pos < fields.size(); ++pos) {
            entry.links.push_back(fields[pos]);
        }

        if (!validate_entry(entry, error)) {
            return false;
        }
        canonicalize_entry(entry);
        if (!seen.emplace(entry.id, true).second) {
            set_error(error, "duplicate changelog ID");
            return false;
        }
        decoded.push_back(std::move(entry));

        if (newline == std::string_view::npos) {
            rest = {};
        } else {
            rest.remove_prefix(newline + 1);
        }
    }

    entries = std::move(decoded);
    set_error(error, {});
    return true;
}

std::string escape_markdown(std::string_view value) {
    std::string result;
    for (const char ch : value) {
        switch (ch) {
        case '\n': result += "<br>"; break;
        case '\r': break;
        case '&': result += "&amp;"; break;
        case '<': result += "&lt;"; break;
        case '>': result += "&gt;"; break;
        case '\\': result += "\\\\"; break;
        case '*':
        case '_':
        case '`':
        case '[':
        case ']':
        case '(':
        case ')':
        case '#':
        case '+':
        case '-':
        case '.':
        case '!':
        case '|':
            result += '\\';
            result += ch;
            break;
        default: result += ch; break;
        }
    }
    return result;
}

bool entry_matches(const ChangelogEntry& entry, const SearchOptions& options) {
    if (!options.versions.empty() &&
        std::find(options.versions.begin(), options.versions.end(), entry.version) ==
            options.versions.end()) {
        return false;
    }
    if (!options.kinds.empty() &&
        std::find(options.kinds.begin(), options.kinds.end(), entry.kind) ==
            options.kinds.end()) {
        return false;
    }
    if (!options.date_from.empty() && entry.date < options.date_from) {
        return false;
    }
    if (!options.date_to.empty() && entry.date > options.date_to) {
        return false;
    }
    if (options.breaking_only && !entry.breaking) {
        return false;
    }
    for (const auto& tag : options.required_tags) {
        if (std::find(entry.tags.begin(), entry.tags.end(), tag) == entry.tags.end()) {
            return false;
        }
    }

    if (options.query.empty()) {
        return true;
    }
    if (options.search_id && contains_ci(entry.id, options.query)) {
        return true;
    }
    if (options.search_title && contains_ci(entry.title, options.query)) {
        return true;
    }
    if (options.search_body && contains_ci(entry.body, options.query)) {
        return true;
    }
    if (options.search_tags) {
        for (const auto& tag : entry.tags) {
            if (contains_ci(tag, options.query)) {
                return true;
            }
        }
    }
    return false;
}

} // namespace

std::string kind_name(ChangeKind kind) {
    switch (kind) {
    case ChangeKind::Added: return "added";
    case ChangeKind::Changed: return "changed";
    case ChangeKind::Fixed: return "fixed";
    case ChangeKind::Security: return "security";
    case ChangeKind::Removed: return "removed";
    case ChangeKind::Note: return "note";
    }
    return {};
}

bool valid_entry(const ChangelogEntry& entry, std::string* error) {
    return validate_entry(entry, error);
}

bool Registry::upsert(ChangelogEntry entry, std::string* error) {
    if (!validate_entry(entry, error)) {
        return false;
    }
    canonicalize_entry(entry);
    const std::string key = entry.id;
    entries_.insert_or_assign(key, std::move(entry));
    set_error(error, {});
    return true;
}

bool Registry::erase(std::string_view id) {
    return entries_.erase(std::string(id)) != 0;
}

const ChangelogEntry* Registry::find(std::string_view id) const {
    const auto found = entries_.find(id);
    return found == entries_.end() ? nullptr : &found->second;
}

std::vector<ChangelogEntry> Registry::all() const {
    std::vector<ChangelogEntry> result;
    result.reserve(entries_.size());
    for (const auto& item : entries_) {
        result.push_back(item.second);
    }
    return result;
}

std::vector<ChangelogEntry> Registry::search(const SearchOptions& options) const {
    std::vector<ChangelogEntry> result;
    for (const auto& item : entries_) {
        if (entry_matches(item.second, options)) {
            result.push_back(item.second);
        }
    }

    const auto compare_primary = [&options](const ChangelogEntry& left,
                                            const ChangelogEntry& right) {
        switch (options.sort) {
        case SortField::Id: return compare_ci(left.id, right.id);
        case SortField::Date: return compare_ci(left.date, right.date);
        case SortField::Version: return compare_ci(left.version, right.version);
        case SortField::Title: return compare_ci(left.title, right.title);
        }
        return 0;
    };
    std::sort(result.begin(), result.end(),
              [&options, &compare_primary](const ChangelogEntry& left,
                                           const ChangelogEntry& right) {
                  const int compared = compare_primary(left, right);
                  if (compared != 0) {
                      return options.descending ? compared > 0 : compared < 0;
                  }
                  return left.id < right.id;
              });
    return result;
}

std::string Registry::export_data() const {
    std::string result(data_magic);
    for (const auto& item : entries_) {
        const ChangelogEntry& entry = item.second;
        std::vector<std::string> fields{
            "E", entry.id, entry.version, entry.date, kind_name(entry.kind),
            entry.title, entry.body, entry.breaking ? "1" : "0",
            std::to_string(entry.tags.size())};
        fields.insert(fields.end(), entry.tags.begin(), entry.tags.end());
        fields.push_back(std::to_string(entry.links.size()));
        fields.insert(fields.end(), entry.links.begin(), entry.links.end());
        result += encode_row(fields);
        result += '\n';
    }
    return result;
}

bool Registry::import_data(std::string_view data, ImportMode mode,
                           std::string* error) {
    std::vector<ChangelogEntry> decoded;
    if (!decode_entries(data, decoded, error)) {
        return false;
    }

    if (mode == ImportMode::Replace) {
        std::map<std::string, ChangelogEntry, std::less<>> replacement;
        for (auto& entry : decoded) {
            replacement.emplace(entry.id, std::move(entry));
        }
        entries_ = std::move(replacement);
    } else {
        for (auto& entry : decoded) {
            const std::string key = entry.id;
            entries_.insert_or_assign(key, std::move(entry));
        }
    }
    set_error(error, {});
    return true;
}

bool PresetLibrary::put(Profile profile) {
    if (profile.name.empty() || !valid_profile(profile)) {
        return false;
    }
    canonicalize_search(profile.search);
    const std::string key = profile.name;
    profiles_.insert_or_assign(key, std::move(profile));
    return true;
}

bool PresetLibrary::erase(std::string_view name) {
    return profiles_.erase(std::string(name)) != 0;
}

const Profile* PresetLibrary::find(std::string_view name) const {
    const auto found = profiles_.find(name);
    return found == profiles_.end() ? nullptr : &found->second;
}

std::vector<std::string> PresetLibrary::names() const {
    std::vector<std::string> result;
    result.reserve(profiles_.size());
    for (const auto& item : profiles_) {
        result.push_back(item.first);
    }
    return result;
}

bool TemplateLibrary::put(std::string name, ChangelogEntry prototype) {
    if (name.empty() || !validate_entry(prototype, nullptr)) {
        return false;
    }
    canonicalize_entry(prototype);
    templates_.insert_or_assign(std::move(name), std::move(prototype));
    return true;
}

bool TemplateLibrary::erase(std::string_view name) {
    return templates_.erase(std::string(name)) != 0;
}

std::optional<ChangelogEntry> TemplateLibrary::instantiate(
    std::string_view name, std::string_view id, std::string_view version,
    std::string_view date) const {
    const auto found = templates_.find(name);
    if (found == templates_.end()) {
        return std::nullopt;
    }
    ChangelogEntry result = found->second;
    result.id.assign(id);
    if (!version.empty()) {
        result.version.assign(version);
    }
    if (!date.empty()) {
        result.date.assign(date);
    }
    if (!validate_entry(result, nullptr)) {
        return std::nullopt;
    }
    return result;
}

std::vector<std::string> TemplateLibrary::names() const {
    std::vector<std::string> result;
    result.reserve(templates_.size());
    for (const auto& item : templates_) {
        result.push_back(item.first);
    }
    return result;
}

std::string encode_profile(const Profile& profile) {
    if (!valid_profile(profile)) {
        return {};
    }
    SearchOptions search = profile.search;
    canonicalize_search(search);

    std::vector<std::string> fields{
        "P", profile.name, search.query,
        search.search_id ? "1" : "0",
        search.search_title ? "1" : "0",
        search.search_body ? "1" : "0",
        search.search_tags ? "1" : "0",
        search.breaking_only ? "1" : "0",
        sort_name(search.sort),
        search.descending ? "1" : "0",
        search.date_from, search.date_to,
        std::to_string(search.versions.size())};
    fields.insert(fields.end(), search.versions.begin(), search.versions.end());
    fields.push_back(std::to_string(search.kinds.size()));
    for (const auto kind : search.kinds) {
        fields.push_back(kind_name(kind));
    }
    fields.push_back(std::to_string(search.required_tags.size()));
    fields.insert(fields.end(), search.required_tags.begin(),
                  search.required_tags.end());

    return std::string(profile_magic) + encode_row(fields) + '\n';
}

bool decode_profile(std::string_view data, Profile& profile, std::string* error) {
    if (!data.starts_with(profile_magic)) {
        set_error(error, "invalid profile header");
        return false;
    }
    std::string_view row = data.substr(profile_magic.size());
    if (!row.empty() && row.back() == '\n') {
        row.remove_suffix(1);
    }
    if (row.empty() || row.find('\n') != std::string_view::npos) {
        set_error(error, "malformed profile row");
        return false;
    }

    std::vector<std::string> fields;
    if (!decode_row(row, fields) || fields.size() < 15 || fields[0] != "P") {
        set_error(error, "malformed profile fields");
        return false;
    }

    Profile decoded;
    SearchOptions& search = decoded.search;
    decoded.name = fields[1];
    search.query = fields[2];
    if (!parse_bool(fields[3], search.search_id) ||
        !parse_bool(fields[4], search.search_title) ||
        !parse_bool(fields[5], search.search_body) ||
        !parse_bool(fields[6], search.search_tags) ||
        !parse_bool(fields[7], search.breaking_only) ||
        !parse_sort(fields[8], search.sort) ||
        !parse_bool(fields[9], search.descending)) {
        set_error(error, "invalid profile option");
        return false;
    }
    search.date_from = fields[10];
    search.date_to = fields[11];

    std::size_t pos = 12;
    std::size_t version_count = 0;
    if (!parse_size(fields[pos++], version_count) ||
        version_count > fields.size() - pos) {
        set_error(error, "invalid profile version list");
        return false;
    }
    for (std::size_t i = 0; i < version_count; ++i) {
        search.versions.push_back(fields[pos++]);
    }

    if (pos >= fields.size()) {
        set_error(error, "missing profile kind count");
        return false;
    }
    std::size_t kind_count = 0;
    if (!parse_size(fields[pos++], kind_count) ||
        kind_count > fields.size() - pos) {
        set_error(error, "invalid profile kind list");
        return false;
    }
    for (std::size_t i = 0; i < kind_count; ++i) {
        ChangeKind kind{};
        if (!parse_kind(fields[pos++], kind)) {
            set_error(error, "unknown profile kind");
            return false;
        }
        search.kinds.push_back(kind);
    }

    if (pos >= fields.size()) {
        set_error(error, "missing profile tag count");
        return false;
    }
    std::size_t tag_count = 0;
    if (!parse_size(fields[pos++], tag_count) ||
        tag_count != fields.size() - pos) {
        set_error(error, "invalid profile tag list");
        return false;
    }
    for (; pos < fields.size(); ++pos) {
        search.required_tags.push_back(fields[pos]);
    }

    canonicalize_search(search);
    if (!valid_profile(decoded)) {
        set_error(error, "invalid profile date range or sort field");
        return false;
    }
    profile = std::move(decoded);
    set_error(error, {});
    return true;
}

std::string render_release_notes(const std::vector<ChangelogEntry>& entries,
                                std::string_view version) {
    std::string result = "# Release notes";
    if (!version.empty()) {
        result += " — ";
        result += escape_markdown(version);
    }
    result += "\n\n";

    constexpr std::array<std::pair<ChangeKind, std::string_view>, 6> sections{{
        {ChangeKind::Added, "Added"},
        {ChangeKind::Changed, "Changed"},
        {ChangeKind::Fixed, "Fixed"},
        {ChangeKind::Security, "Security"},
        {ChangeKind::Removed, "Removed"},
        {ChangeKind::Note, "Notes"},
    }};

    bool wrote_section = false;
    for (const auto& section : sections) {
        std::vector<ChangelogEntry> group;
        for (const auto& entry : entries) {
            if (entry.kind == section.first &&
                (version.empty() || entry.version == version)) {
                group.push_back(entry);
            }
        }
        if (group.empty()) {
            continue;
        }
        std::sort(group.begin(), group.end(),
                  [](const ChangelogEntry& left, const ChangelogEntry& right) {
                      const int title_order = compare_ci(left.title, right.title);
                      if (title_order != 0) {
                          return title_order < 0;
                      }
                      if (left.date != right.date) {
                          return left.date < right.date;
                      }
                      return left.id < right.id;
                  });

        if (wrote_section) {
            result += '\n';
        }
        result += "## ";
        result += section.second;
        result += "\n\n";
        for (const auto& entry : group) {
            result += "- **";
            result += escape_markdown(entry.title);
            result += "**";
            if (!entry.body.empty()) {
                result += " — ";
                result += escape_markdown(entry.body);
            }
            if (!entry.date.empty() || !entry.links.empty()) {
                result += " _(";
                if (!entry.date.empty()) {
                    result += escape_markdown(entry.date);
                }
                if (!entry.links.empty()) {
                    if (!entry.date.empty()) {
                        result += "; ";
                    }
                    result += "links: ";
                    for (std::size_t i = 0; i < entry.links.size(); ++i) {
                        if (i != 0) {
                            result += ", ";
                        }
                        result += escape_markdown(entry.links[i]);
                    }
                }
                result += ")_";
            }
            result += '\n';
        }
        wrote_section = true;
    }

    if (!wrote_section) {
        result += "_No changes._\n";
    }
    return result;
}

} // namespace lumen::chgdata

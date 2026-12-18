#include "lumen/testdata/testdata.hpp"

#include <algorithm>
#include <set>
#include <utility>

namespace lumen::testdata {
namespace {

constexpr std::string_view profile_header = "LUMEN-PROFILE/1\n";

void set_error(std::string* error, std::string_view message)
{
    if (error != nullptr) {
        error->assign(message.data(), message.size());
    }
}

void clear_error(std::string* error)
{
    if (error != nullptr) {
        error->clear();
    }
}

char fold_ascii(char value)
{
    if (value >= 'A' && value <= 'Z') {
        return static_cast<char>(value - 'A' + 'a');
    }
    return value;
}

bool contains_ci(std::string_view text, std::string_view query)
{
    if (query.empty()) {
        return true;
    }
    if (query.size() > text.size()) {
        return false;
    }

    const std::size_t last_start = text.size() - query.size();
    for (std::size_t start = 0; start <= last_start; ++start) {
        bool matches = true;
        for (std::size_t offset = 0; offset < query.size(); ++offset) {
            if (fold_ascii(text[start + offset]) != fold_ascii(query[offset])) {
                matches = false;
                break;
            }
        }
        if (matches) {
            return true;
        }
    }
    return false;
}

bool valid_template_kind(TemplateKind kind)
{
    return kind == TemplateKind::preset ||
           kind == TemplateKind::profile_template;
}

void append_escaped(std::string_view input, std::string& output)
{
    for (const char value : input) {
        switch (value) {
        case '\\':
            output += "\\\\";
            break;
        case '\t':
            output += "\\t";
            break;
        case '\n':
            output += "\\n";
            break;
        case '\r':
            output += "\\r";
            break;
        default:
            output.push_back(value);
            break;
        }
    }
}

bool unescape_field(std::string_view input, std::string& output)
{
    output.clear();
    for (std::size_t index = 0; index < input.size(); ++index) {
        const char value = input[index];
        if (value == '\r') {
            return false;
        }
        if (value != '\\') {
            output.push_back(value);
            continue;
        }

        ++index;
        if (index == input.size()) {
            return false;
        }
        switch (input[index]) {
        case '\\':
            output.push_back('\\');
            break;
        case 't':
            output.push_back('\t');
            break;
        case 'n':
            output.push_back('\n');
            break;
        case 'r':
            output.push_back('\r');
            break;
        default:
            return false;
        }
    }
    return true;
}

bool template_matches(const ProfileTemplate& entry,
                      const TemplateQuery& query)
{
    if (query.kind.has_value() && entry.kind != *query.kind) {
        return false;
    }
    if (contains_ci(entry.id, query.text) ||
        contains_ci(entry.name, query.text) ||
        contains_ci(entry.description, query.text)) {
        return true;
    }
    for (const auto& [key, value] : entry.values) {
        if (contains_ci(key, query.text) || contains_ci(value, query.text)) {
            return true;
        }
    }
    return false;
}

bool case_matches_text(const TestCase& test_case, std::string_view query)
{
    if (contains_ci(test_case.id, query) ||
        contains_ci(test_case.name, query) ||
        contains_ci(test_case.category, query)) {
        return true;
    }
    return std::any_of(test_case.tags.begin(), test_case.tags.end(),
                       [query](const std::string& tag) {
                           return contains_ci(tag, query);
                       });
}

bool suite_matches_text(const TestSuite& suite, const SuiteQuery& query)
{
    if (contains_ci(suite.id, query.text) ||
        contains_ci(suite.name, query.text) ||
        contains_ci(suite.description, query.text)) {
        return true;
    }
    return std::any_of(
        suite.cases.begin(), suite.cases.end(),
        [&query](const TestCase& test_case) {
            return (!query.enabled_only || test_case.enabled) &&
                   case_matches_text(test_case, query.text);
        });
}

bool suite_has_required_tags(const TestSuite& suite,
                             const SuiteQuery& query)
{
    for (const auto& required_tag : query.required_tags) {
        const bool found = std::any_of(
            suite.cases.begin(), suite.cases.end(),
            [&query, &required_tag](const TestCase& test_case) {
                if (query.enabled_only && !test_case.enabled) {
                    return false;
                }
                return std::find(test_case.tags.begin(), test_case.tags.end(),
                                 required_tag) != test_case.tags.end();
            });
        if (!found) {
            return false;
        }
    }
    return true;
}

} // namespace

bool set_value(Profile& profile, std::string_view key, std::string value)
{
    if (key.empty()) {
        return false;
    }
    profile.insert_or_assign(std::string(key), std::move(value));
    return true;
}

bool erase_value(Profile& profile, std::string_view key)
{
    return profile.erase(std::string(key)) != 0U;
}

std::optional<std::string> get_value(const Profile& profile,
                                     std::string_view key)
{
    const auto found = profile.find(key);
    if (found == profile.end()) {
        return std::nullopt;
    }
    return found->second;
}

std::optional<std::string> encode_profile(const Profile& profile,
                                          std::string* error)
{
    for (const auto& [key, value] : profile) {
        static_cast<void>(value);
        if (key.empty()) {
            set_error(error, "profile keys must not be empty");
            return std::nullopt;
        }
    }

    std::string encoded(profile_header);
    for (const auto& [key, value] : profile) {
        append_escaped(key, encoded);
        encoded.push_back('\t');
        append_escaped(value, encoded);
        encoded.push_back('\n');
    }
    clear_error(error);
    return encoded;
}

std::optional<Profile> decode_profile(std::string_view encoded,
                                      std::string* error)
{
    if (!encoded.starts_with(profile_header)) {
        set_error(error, "invalid profile header");
        return std::nullopt;
    }

    Profile profile;
    std::string previous_key;
    std::size_t position = profile_header.size();
    while (position < encoded.size()) {
        const std::size_t newline = encoded.find('\n', position);
        if (newline == std::string_view::npos) {
            set_error(error, "profile record is missing its final newline");
            return std::nullopt;
        }

        const std::string_view line = encoded.substr(position,
                                                     newline - position);
        const std::size_t separator = line.find('\t');
        if (separator == std::string_view::npos ||
            line.find('\t', separator + 1U) != std::string_view::npos) {
            set_error(error, "profile record must contain one tab separator");
            return std::nullopt;
        }

        std::string key;
        std::string value;
        if (!unescape_field(line.substr(0U, separator), key) ||
            !unescape_field(line.substr(separator + 1U), value)) {
            set_error(error, "profile record contains an invalid escape");
            return std::nullopt;
        }
        if (key.empty()) {
            set_error(error, "profile keys must not be empty");
            return std::nullopt;
        }
        if (!previous_key.empty() && !(previous_key < key)) {
            set_error(error, "profile records are not in canonical key order");
            return std::nullopt;
        }

        previous_key = key;
        profile.emplace(std::move(key), std::move(value));
        position = newline + 1U;
    }

    clear_error(error);
    return profile;
}

std::optional<Profile> import_profile(std::string_view encoded,
                                      std::string* error)
{
    return decode_profile(encoded, error);
}

std::optional<std::string> export_profile(const Profile& profile,
                                          std::string* error)
{
    return encode_profile(profile, error);
}

bool TemplateRegistry::add(ProfileTemplate entry, std::string* error)
{
    if (entry.id.empty() || entry.name.empty()) {
        set_error(error, "template id and name must not be empty");
        return false;
    }
    if (!valid_template_kind(entry.kind)) {
        set_error(error, "invalid template kind");
        return false;
    }
    for (const auto& [key, value] : entry.values) {
        static_cast<void>(value);
        if (key.empty()) {
            set_error(error, "template profile keys must not be empty");
            return false;
        }
    }
    if (entries_.find(entry.id) != entries_.end()) {
        set_error(error, "template id already exists");
        return false;
    }

    std::string id = entry.id;
    entries_.emplace(std::move(id), std::move(entry));
    clear_error(error);
    return true;
}

bool TemplateRegistry::erase(std::string_view id)
{
    return entries_.erase(std::string(id)) != 0U;
}

const ProfileTemplate* TemplateRegistry::find(std::string_view id) const
{
    const auto found = entries_.find(id);
    return found == entries_.end() ? nullptr : &found->second;
}

std::vector<ProfileTemplate> TemplateRegistry::search(
    const TemplateQuery& query) const
{
    std::vector<ProfileTemplate> matches;
    for (const auto& [id, entry] : entries_) {
        static_cast<void>(id);
        if (template_matches(entry, query)) {
            matches.push_back(entry);
        }
    }

    std::sort(matches.begin(), matches.end(),
              [&query](const ProfileTemplate& left,
                       const ProfileTemplate& right) {
                  const std::string& left_key =
                      query.sort == SortOrder::name ? left.name : left.id;
                  const std::string& right_key =
                      query.sort == SortOrder::name ? right.name : right.id;
                  if (left_key != right_key) {
                      return query.ascending ? left_key < right_key
                                             : left_key > right_key;
                  }
                  return query.ascending ? left.id < right.id
                                         : left.id > right.id;
              });
    return matches;
}

std::size_t TemplateRegistry::size() const noexcept
{
    return entries_.size();
}

bool TemplateRegistry::apply(std::string_view id, Profile& profile,
                             ApplyMode mode, std::string* error) const
{
    const ProfileTemplate* entry = find(id);
    if (entry == nullptr) {
        set_error(error, "template id was not found");
        return false;
    }

    switch (mode) {
    case ApplyMode::merge:
        for (const auto& [key, value] : entry->values) {
            profile.insert_or_assign(key, value);
        }
        break;
    case ApplyMode::keep_existing:
        for (const auto& [key, value] : entry->values) {
            profile.try_emplace(key, value);
        }
        break;
    case ApplyMode::replace:
        profile = entry->values;
        break;
    default:
        set_error(error, "invalid template apply mode");
        return false;
    }

    clear_error(error);
    return true;
}

bool SuiteRegistry::add(TestSuite suite, std::string* error)
{
    if (suite.id.empty() || suite.name.empty()) {
        set_error(error, "suite id and name must not be empty");
        return false;
    }

    std::set<std::string, std::less<>> case_ids;
    for (const auto& test_case : suite.cases) {
        if (test_case.id.empty() || test_case.name.empty()) {
            set_error(error, "case id and name must not be empty");
            return false;
        }
        if (!case_ids.insert(test_case.id).second) {
            set_error(error, "case ids must be unique within a suite");
            return false;
        }
    }
    if (entries_.find(suite.id) != entries_.end()) {
        set_error(error, "suite id already exists");
        return false;
    }

    std::string id = suite.id;
    entries_.emplace(std::move(id), std::move(suite));
    clear_error(error);
    return true;
}

bool SuiteRegistry::erase(std::string_view id)
{
    return entries_.erase(std::string(id)) != 0U;
}

const TestSuite* SuiteRegistry::find(std::string_view id) const
{
    const auto found = entries_.find(id);
    return found == entries_.end() ? nullptr : &found->second;
}

std::vector<TestSuite> SuiteRegistry::search(const SuiteQuery& query) const
{
    std::vector<TestSuite> matches;
    for (const auto& [id, suite] : entries_) {
        static_cast<void>(id);
        if (query.enabled_only &&
            std::none_of(suite.cases.begin(), suite.cases.end(),
                         [](const TestCase& test_case) {
                             return test_case.enabled;
                         })) {
            continue;
        }
        if (!suite_matches_text(suite, query) ||
            !suite_has_required_tags(suite, query)) {
            continue;
        }
        matches.push_back(suite);
    }

    std::sort(matches.begin(), matches.end(),
              [&query](const TestSuite& left, const TestSuite& right) {
                  const std::string& left_key =
                      query.sort == SortOrder::name ? left.name : left.id;
                  const std::string& right_key =
                      query.sort == SortOrder::name ? right.name : right.id;
                  if (left_key != right_key) {
                      return query.ascending ? left_key < right_key
                                             : left_key > right_key;
                  }
                  return query.ascending ? left.id < right.id
                                         : left.id > right.id;
              });
    return matches;
}

std::size_t SuiteRegistry::size() const noexcept
{
    return entries_.size();
}

} // namespace lumen::testdata

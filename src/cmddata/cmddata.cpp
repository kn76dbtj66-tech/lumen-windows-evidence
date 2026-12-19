#include "lumen/cmddata/cmddata.hpp"

#include <iterator>
#include <algorithm>
#include <charconv>
#include <cctype>
#include <sstream>
#include <stdexcept>
#include <utility>

namespace lumen::cmddata {
namespace {

bool is_space(char ch) {
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

bool valid_name(std::string_view name) {
    if (name.empty()) {
        return false;
    }
    const auto first = static_cast<unsigned char>(name.front());
    const bool starts =
        (first >= 'a' && first <= 'z') || (first >= 'A' && first <= 'Z');
    if (!starts) {
        return false;
    }
    for (const char raw : name) {
        const auto ch = static_cast<unsigned char>(raw);
        const bool alphanumeric =
            (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') ||
            (ch >= '0' && ch <= '9');
        if (!alphanumeric && ch != '_' && ch != '.' && ch != '-') {
            return false;
        }
    }
    return true;
}

void require_name(std::string_view name) {
    if (!valid_name(name)) {
        throw std::invalid_argument("invalid name: " + std::string(name));
    }
}

std::string lower_ascii(std::string_view value) {
    std::string result;
    result.reserve(value.size());
    for (const char raw : value) {
        const auto ch = static_cast<unsigned char>(raw);
        result.push_back(ch >= 'A' && ch <= 'Z'
                             ? static_cast<char>(ch - 'A' + 'a')
                             : static_cast<char>(ch));
    }
    return result;
}

std::string join_lines(const std::vector<std::string>& lines) {
    std::string result;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i != 0) {
            result.push_back('\n');
        }
        result += lines[i];
    }
    return result;
}

void validate_script_lines(const std::vector<std::string>& lines) {
    for (const auto& line : lines) {
        (void)parse_script(line);
    }
}

void validate_profile(const Profile& profile) {
    require_name(profile.name);

    std::map<std::string, bool, std::less<>> command_names;
    for (const auto& command : profile.commands) {
        require_name(command.name);
        if (!command_names.emplace(command.name, true).second) {
            throw std::invalid_argument("duplicate command: " + command.name);
        }
    }

    std::map<std::string, bool, std::less<>> macro_names;
    for (const auto& macro : profile.macros) {
        require_name(macro.name);
        if (!macro_names.emplace(macro.name, true).second) {
            throw std::invalid_argument("duplicate macro: " + macro.name);
        }
        if (command_names.find(macro.name) != command_names.end()) {
            throw std::invalid_argument("command and macro share a name: " +
                                        macro.name);
        }
        validate_script_lines(macro.lines);
    }

    std::map<std::string, bool, std::less<>> preset_names;
    for (const auto& preset : profile.presets) {
        require_name(preset.name);
        if (!preset_names.emplace(preset.name, true).second) {
            throw std::invalid_argument("duplicate preset: " + preset.name);
        }
        validate_script_lines(preset.lines);
    }

    std::map<std::string, bool, std::less<>> template_names;
    for (const auto& source : profile.templates) {
        require_name(source.name);
        if (!template_names.emplace(source.name, true).second) {
            throw std::invalid_argument("duplicate template: " + source.name);
        }
    }
    const auto check_tags = [](const std::vector<std::string>& tags) {
        std::map<std::string, bool, std::less<>> seen;
        for (const auto& tag : tags) {
            if (tag.empty() || tag != lower_ascii(tag) ||
                tag.find_first_not_of(
                    "abcdefghijklmnopqrstuvwxyz0123456789_-") !=
                    std::string::npos ||
                !seen.emplace(tag, true).second) {
                throw std::invalid_argument("invalid or duplicate tag: " +
                                            tag);
            }
        }
    };
    for (const auto& e : profile.commands) check_tags(e.tags);
    for (const auto& e : profile.macros) check_tags(e.tags);
    for (const auto& e : profile.presets) check_tags(e.tags);
    for (const auto& e : profile.templates) check_tags(e.tags);
    std::map<std::string, bool, std::less<>> order_seen;
    for (const auto& key : profile.order) {
        const auto colon = key.find(':');
        const std::string kind = key.substr(0, colon);
        const std::string name =
            colon == std::string::npos ? "" : key.substr(colon + 1);
        const bool exists =
            (kind == "command" && command_names.count(name)) ||
            (kind == "macro" && macro_names.count(name)) ||
            (kind == "preset" && preset_names.count(name)) ||
            (kind == "template" && template_names.count(name));
        if (!exists || !order_seen.emplace(key, true).second) {
            throw std::invalid_argument("invalid registry order key: " +
                                        key);
        }
    }
}

std::string substitute_parameters(
    std::string_view input,
    const CommandLine& invocation,
    std::string_view macro_name) {
    std::string result;
    for (std::size_t i = 0; i < input.size();) {
        if (input[i] != '$' || i + 1 >= input.size() ||
            input[i + 1] < '0' || input[i + 1] > '9') {
            result.push_back(input[i]);
            ++i;
            continue;
        }

        std::size_t end = i + 1;
        std::size_t index = 0;
        while (end < input.size() && input[end] >= '0' && input[end] <= '9') {
            const auto digit = static_cast<std::size_t>(input[end] - '0');
            if (index > (static_cast<std::size_t>(-1) - digit) / 10) {
                throw std::invalid_argument("macro parameter index overflow");
            }
            index = index * 10 + digit;
            ++end;
        }

        if (index == 0) {
            result.append(macro_name);
        } else if (index > invocation.arguments.size()) {
            throw std::invalid_argument("missing macro argument $" +
                                        std::to_string(index));
        } else {
            result += invocation.arguments[index - 1];
        }
        i = end;
    }
    return result;
}

std::string encode_field(std::string_view value) {
    static constexpr char hex[] = "0123456789ABCDEF";
    std::string result;
    for (const char raw : value) {
        const auto ch = static_cast<unsigned char>(raw);
        if (ch == '%' || ch == '\t' || ch == '\n' || ch == '\r' ||
            ch < 0x20 || ch == 0x7f) {
            result.push_back('%');
            result.push_back(hex[ch >> 4]);
            result.push_back(hex[ch & 0x0f]);
        } else {
            result.push_back(static_cast<char>(ch));
        }
    }
    return result;
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    return -1;
}

std::string decode_field(std::string_view value) {
    std::string result;
    for (std::size_t i = 0; i < value.size(); ++i) {
        if (value[i] != '%') {
            result.push_back(value[i]);
            continue;
        }
        if (i + 2 >= value.size()) {
            throw std::invalid_argument("truncated profile escape");
        }
        const int high = hex_value(value[i + 1]);
        const int low = hex_value(value[i + 2]);
        if (high < 0 || low < 0) {
            throw std::invalid_argument("invalid profile escape");
        }
        result.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    return result;
}

std::vector<std::string_view> split_fields(std::string_view line) {
    std::vector<std::string_view> fields;
    std::size_t start = 0;
    while (start <= line.size()) {
        const auto end = line.find('\t', start);
        if (end == std::string_view::npos) {
            fields.push_back(line.substr(start));
            break;
        }
        fields.push_back(line.substr(start, end - start));
        start = end + 1;
    }
    return fields;
}

std::size_t parse_count(std::string_view value) {
    std::size_t result = 0;
    const auto parsed =
        std::from_chars(value.data(), value.data() + value.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != value.data() + value.size()) {
        throw std::invalid_argument("invalid profile item count");
    }
    return result;
}

void append_record(std::string& output,
                   const std::vector<std::string>& fields) {
    for (std::size_t i = 0; i < fields.size(); ++i) {
        if (i != 0) {
            output.push_back('\t');
        }
        output += encode_field(fields[i]);
    }
    output.push_back('\n');
}

std::vector<SearchEntry> collect_entries(const Profile& profile) {
    std::vector<SearchEntry> entries;
    const auto push = [&entries](EntryKind kind, const auto& item) {
        entries.push_back({kind, item.name, item.description, item.tags,
                           item.note, item.locked, item.favorite});
    };
    for (const auto& item : profile.commands) push(EntryKind::Command, item);
    for (const auto& item : profile.macros) push(EntryKind::Macro, item);
    for (const auto& item : profile.presets) push(EntryKind::Preset, item);
    for (const auto& item : profile.templates)
        push(EntryKind::Template, item);
    return entries;
}

const char* kind_str(EntryKind kind) {
    switch (kind) {
    case EntryKind::Command: return "command";
    case EntryKind::Macro: return "macro";
    case EntryKind::Preset: return "preset";
    case EntryKind::Template: return "template";
    }
    return "command";
}

bool parse_key(std::string_view key, EntryKind& kind, std::string& name) {
    const auto colon = key.find(':');
    if (colon == std::string_view::npos) return false;
    const auto k = key.substr(0, colon);
    name = std::string(key.substr(colon + 1));
    if (k == "command") kind = EntryKind::Command;
    else if (k == "macro") kind = EntryKind::Macro;
    else if (k == "preset") kind = EntryKind::Preset;
    else if (k == "template") kind = EntryKind::Template;
    else return false;
    return !name.empty();
}

template <typename Item>
Item* find_item(std::vector<Item>& items, std::string_view name) {
    for (auto& item : items)
        if (item.name == name) return &item;
    return nullptr;
}
template <typename Item>
const Item* find_item(const std::vector<Item>& items,
                      std::string_view name) {
    for (const auto& item : items)
        if (item.name == name) return &item;
    return nullptr;
}

template <typename Fn>
auto with_entry(Profile& profile, EntryKind kind, std::string_view name,
                Fn&& fn) -> decltype(fn(profile.commands.front())) {
    switch (kind) {
    case EntryKind::Command:
        if (auto* e = find_item(profile.commands, name)) return fn(*e);
        break;
    case EntryKind::Macro:
        if (auto* e = find_item(profile.macros, name)) return fn(*e);
        break;
    case EntryKind::Preset:
        if (auto* e = find_item(profile.presets, name)) return fn(*e);
        break;
    case EntryKind::Template:
        if (auto* e = find_item(profile.templates, name)) return fn(*e);
        break;
    }
    throw std::out_of_range(std::string(kind_str(kind)) +
                            " not found: " + std::string(name));
}

bool entry_locked(const Profile& profile, EntryKind kind,
                  std::string_view name) {
    Profile& mutable_profile = const_cast<Profile&>(profile);
    return with_entry(mutable_profile, kind, name,
                      [](auto& e) { return e.locked; });
}

void require_unlocked(const Profile& profile, EntryKind kind,
                      std::string_view name) {
    if (entry_locked(profile, kind, name)) {
        throw std::invalid_argument(std::string(kind_str(kind)) + " " +
                                    std::string(name) + " is locked");
    }
}

// Owners ("macro x" / "preset y") whose lines invoke `name`.
std::vector<std::string> referrers_of(const Profile& profile,
                                      std::string_view name,
                                      std::string_view skip_macro) {
    std::vector<std::string> refs;
    const auto scan = [&](const std::string& owner,
                          const std::vector<std::string>& lines) {
        for (const auto& line : lines) {
            try {
                for (const auto& parsed : parse_script(line)) {
                    if (parsed.command == name) {
                        refs.push_back(owner);
                        return;
                    }
                }
            } catch (...) {
            }
        }
    };
    for (const auto& m : profile.macros)
        if (m.name != skip_macro) scan("macro " + m.name, m.lines);
    for (const auto& p : profile.presets)
        scan("preset " + p.name, p.lines);
    return refs;
}

std::string quote_arg(const std::string& arg) {
    if (!arg.empty() &&
        arg.find_first_of(" \t\"'\\#") == std::string::npos) {
        return arg;
    }
    std::string out = "\"";
    for (const char ch : arg) {
        if (ch == '"' || ch == '\\') out.push_back('\\');
        out.push_back(ch);
    }
    out.push_back('"');
    return out;
}

std::string rebuild_line(const CommandLine& line) {
    std::string out = line.command;
    for (const auto& arg : line.arguments) out += " " + quote_arg(arg);
    return out;
}

} // namespace

CommandLine parse_command_line(std::string_view line) {
    const auto first = line.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos || line[first] == '#') {
        return {};
    }

    std::vector<std::string> words;
    std::string current;
    char quote = '\0';
    bool escaped = false;
    bool started = false;

    for (const char ch : line) {
        if (escaped) {
            current.push_back(ch);
            started = true;
            escaped = false;
            continue;
        }

        if (quote == '\'') {
            if (ch == '\'') {
                quote = '\0';
            } else {
                current.push_back(ch);
            }
            continue;
        }

        if (quote == '"') {
            if (ch == '"') {
                quote = '\0';
            } else if (ch == '\\') {
                escaped = true;
            } else {
                current.push_back(ch);
            }
            continue;
        }

        if (ch == '\\') {
            escaped = true;
            started = true;
        } else if (ch == '\'' || ch == '"') {
            quote = ch;
            started = true;
        } else if (is_space(ch)) {
            if (started) {
                words.push_back(std::move(current));
                current.clear();
                started = false;
            }
        } else {
            current.push_back(ch);
            started = true;
        }
    }

    if (escaped) {
        throw std::invalid_argument("trailing escape in command line");
    }
    if (quote != '\0') {
        throw std::invalid_argument("unterminated quote in command line");
    }
    if (started) {
        words.push_back(std::move(current));
    }
    if (words.empty()) {
        return {};
    }
    if (words.front().empty()) {
        throw std::invalid_argument("command name is empty");
    }

    CommandLine result;
    result.command = std::move(words.front());
    result.arguments.assign(std::make_move_iterator(words.begin() + 1),
                            std::make_move_iterator(words.end()));
    return result;
}

std::vector<CommandLine> parse_script(std::string_view script) {
    std::vector<CommandLine> result;
    std::size_t line_number = 1;
    std::size_t start = 0;

    while (start <= script.size()) {
        const auto end = script.find('\n', start);
        auto line = script.substr(
            start, end == std::string_view::npos ? script.size() - start
                                                 : end - start);
        if (!line.empty() && line.back() == '\r') {
            line.remove_suffix(1);
        }
        try {
            auto parsed = parse_command_line(line);
            if (!parsed.empty()) {
                result.push_back(std::move(parsed));
            }
        } catch (const std::invalid_argument& error) {
            throw std::invalid_argument("script line " +
                                        std::to_string(line_number) + ": " +
                                        error.what());
        }

        if (end == std::string_view::npos) {
            break;
        }
        start = end + 1;
        ++line_number;
    }
    return result;
}

std::string render_template(
    const Template& source,
    const std::map<std::string, std::string, std::less<>>& values) {
    std::string result;
    for (std::size_t i = 0; i < source.body.size();) {
        if (source.body[i] != '$' || i + 1 >= source.body.size() ||
            source.body[i + 1] != '{') {
            result.push_back(source.body[i]);
            ++i;
            continue;
        }

        const auto end = source.body.find('}', i + 2);
        if (end == std::string::npos || end == i + 2) {
            throw std::invalid_argument("invalid template placeholder");
        }
        const std::string key = source.body.substr(i + 2, end - i - 2);
        const auto found = values.find(key);
        if (found == values.end()) {
            throw std::invalid_argument("missing template value: " + key);
        }
        result += found->second;
        i = end + 1;
    }
    return result;
}

const Preset& find_preset(const Profile& profile, std::string_view name) {
    const auto found = std::find_if(
        profile.presets.begin(), profile.presets.end(),
        [name](const Preset& preset) { return preset.name == name; });
    if (found == profile.presets.end()) {
        throw std::out_of_range("preset not found: " + std::string(name));
    }
    return *found;
}

std::string preset_script(const Profile& profile, std::string_view name) {
    return join_lines(find_preset(profile, name).lines);
}

std::string entry_key(EntryKind kind, std::string_view name) {
    return std::string(kind_str(kind)) + ":" + std::string(name);
}

std::vector<std::string> normalize_tags(
    const std::vector<std::string>& tags) {
    std::vector<std::string> out;
    for (const auto& raw : tags) {
        std::string tag = lower_ascii(raw);
        const auto b = tag.find_first_not_of(" \t");
        if (b == std::string::npos) continue;
        tag = tag.substr(b, tag.find_last_not_of(" \t") - b + 1);
        if (tag.empty() ||
            tag.find_first_not_of(
                "abcdefghijklmnopqrstuvwxyz0123456789_-") !=
                std::string::npos) {
            throw std::invalid_argument("invalid tag: " + raw);
        }
        if (std::find(out.begin(), out.end(), tag) == out.end())
            out.push_back(tag);
    }
    std::sort(out.begin(), out.end());
    return out;
}

std::vector<std::string> registry_order(const Profile& profile) {
    std::vector<std::string> order;
    const auto entries = collect_entries(profile);
    std::map<std::string, bool, std::less<>> present;
    for (const auto& e : entries) present[entry_key(e.kind, e.name)] = true;
    std::map<std::string, bool, std::less<>> seen;
    for (const auto& key : profile.order) {
        if (present.count(key) && seen.emplace(key, true).second)
            order.push_back(key);
    }
    auto rest = entries;
    std::sort(rest.begin(), rest.end(),
              [](const SearchEntry& a, const SearchEntry& b) {
                  if (a.kind != b.kind) return a.kind < b.kind;
                  return lower_ascii(a.name) < lower_ascii(b.name);
              });
    for (const auto& e : rest) {
        const auto key = entry_key(e.kind, e.name);
        if (seen.emplace(key, true).second) order.push_back(key);
    }
    return order;
}

std::vector<SearchEntry> search_entries_ex(const Profile& profile,
                                           const SearchQuery& query) {
    auto entries = collect_entries(profile);
    const auto needle = lower_ascii(query.text);
    const auto wanted = normalize_tags(query.tags_any);
    entries.erase(
        std::remove_if(
            entries.begin(), entries.end(),
            [&](const SearchEntry& entry) {
                if (query.kind && entry.kind != *query.kind) return true;
                if (query.favorites_only && !entry.favorite) return true;
                if (query.locked_only && !entry.locked) return true;
                if (!wanted.empty() &&
                    std::none_of(wanted.begin(), wanted.end(),
                                 [&](const std::string& tag) {
                                     return std::find(entry.tags.begin(),
                                                      entry.tags.end(),
                                                      tag) !=
                                            entry.tags.end();
                                 }))
                    return true;
                if (needle.empty()) return false;
                if (lower_ascii(entry.name).find(needle) !=
                        std::string::npos ||
                    lower_ascii(entry.description).find(needle) !=
                        std::string::npos ||
                    lower_ascii(entry.note).find(needle) !=
                        std::string::npos)
                    return false;
                return std::none_of(
                    entry.tags.begin(), entry.tags.end(),
                    [&](const std::string& tag) {
                        return tag.find(needle) != std::string::npos;
                    });
            }),
        entries.end());

    std::map<std::string, std::size_t, std::less<>> rank;
    if (query.order == SortOrder::Registry) {
        const auto order = registry_order(profile);
        for (std::size_t i = 0; i < order.size(); ++i) rank[order[i]] = i;
    }
    std::sort(entries.begin(), entries.end(),
              [&](const SearchEntry& a, const SearchEntry& b) {
                  if (query.order == SortOrder::Registry) {
                      return rank[entry_key(a.kind, a.name)] <
                             rank[entry_key(b.kind, b.name)];
                  }
                  if (query.order == SortOrder::Favorite &&
                      a.favorite != b.favorite)
                      return a.favorite > b.favorite;
                  if ((query.order == SortOrder::KindThenName ||
                       query.order == SortOrder::Favorite) &&
                      a.kind != b.kind)
                      return a.kind < b.kind;
                  const auto ka = lower_ascii(a.name);
                  const auto kb = lower_ascii(b.name);
                  if (ka != kb) {
                      return query.order == SortOrder::NameDescending
                                 ? ka > kb
                                 : ka < kb;
                  }
                  if (a.kind != b.kind) return a.kind < b.kind;
                  return a.name < b.name;
              });
    return entries;
}

std::vector<SearchEntry> search_entries(const Profile& profile,
                                        std::string_view query,
                                        std::optional<EntryKind> kind,
                                        SortOrder order) {
    SearchQuery q;
    q.text = std::string(query);
    q.kind = kind;
    q.order = order;
    return search_entries_ex(profile, q);
}

std::string encode_profile(const Profile& profile) {
    validate_profile(profile);
    std::string result = "LUMEN-CMD-PROFILE\t1\n";
    append_record(result, {"profile", profile.name});

    auto commands = profile.commands;
    auto macros = profile.macros;
    auto presets = profile.presets;
    auto templates = profile.templates;
    const auto by_name = [](const auto& left, const auto& right) {
        return left.name < right.name;
    };
    std::sort(commands.begin(), commands.end(), by_name);
    std::sort(macros.begin(), macros.end(), by_name);
    std::sort(presets.begin(), presets.end(), by_name);
    std::sort(templates.begin(), templates.end(), by_name);

    for (const auto& command : commands) {
        append_record(result, {"command", command.name, command.description});
    }
    for (const auto& macro : macros) {
        std::vector<std::string> fields{
            "macro", macro.name, macro.description,
            std::to_string(macro.lines.size())};
        fields.insert(fields.end(), macro.lines.begin(), macro.lines.end());
        append_record(result, fields);
    }
    for (const auto& preset : presets) {
        std::vector<std::string> fields{
            "preset", preset.name, preset.description,
            std::to_string(preset.lines.size())};
        fields.insert(fields.end(), preset.lines.begin(), preset.lines.end());
        append_record(result, fields);
    }
    for (const auto& source : templates) {
        append_record(
            result, {"template", source.name, source.description, source.body});
    }
    return result;
}

Profile decode_profile(std::string_view data) {
    std::istringstream input{std::string(data)};
    std::string line;
    if (!std::getline(input, line)) {
        throw std::invalid_argument("empty profile");
    }
    if (!line.empty() && line.back() == '\r') {
        line.pop_back();
    }
    if (line == "LUMEN-CMD-PROFILE\t2") {
        return import_catalog(data);
    }
    if (line != "LUMEN-CMD-PROFILE\t1") {
        throw std::invalid_argument("unsupported profile header");
    }

    Profile profile;
    bool have_profile = false;
    std::size_t line_number = 1;

    while (std::getline(input, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            throw std::invalid_argument("empty profile record at line " +
                                        std::to_string(line_number));
        }

        const auto fields = split_fields(line);
        if (fields.empty()) {
            throw std::invalid_argument("empty profile record");
        }
        if (!have_profile) {
            if (fields.size() != 2 || fields[0] != "profile") {
                throw std::invalid_argument("profile name must be first record");
            }
            profile.name = decode_field(fields[1]);
            have_profile = true;
            continue;
        }

        const auto type = fields[0];
        if (type == "command") {
            if (fields.size() != 3) {
                throw std::invalid_argument("invalid command record");
            }
            profile.commands.push_back(
                {decode_field(fields[1]), decode_field(fields[2])});
        } else if (type == "macro" || type == "preset") {
            if (fields.size() < 4) {
                throw std::invalid_argument("invalid script record");
            }
            const auto count = parse_count(fields[3]);
            if (count > fields.size() - 4 || fields.size() != 4 + count) {
                throw std::invalid_argument("script item count mismatch");
            }
            std::vector<std::string> script_lines;
            script_lines.reserve(count);
            for (std::size_t i = 0; i < count; ++i) {
                script_lines.push_back(decode_field(fields[4 + i]));
            }
            if (type == "macro") {
                profile.macros.push_back({decode_field(fields[1]),
                                          decode_field(fields[2]),
                                          std::move(script_lines)});
            } else {
                profile.presets.push_back({decode_field(fields[1]),
                                           decode_field(fields[2]),
                                           std::move(script_lines)});
            }
        } else if (type == "template") {
            if (fields.size() != 4) {
                throw std::invalid_argument("invalid template record");
            }
            profile.templates.push_back({decode_field(fields[1]),
                                         decode_field(fields[2]),
                                         decode_field(fields[3])});
        } else {
            throw std::invalid_argument("unknown profile record: " +
                                        std::string(type));
        }
    }

    if (!have_profile) {
        throw std::invalid_argument("profile record missing");
    }
    validate_profile(profile);
    return profile;
}

std::string export_profile(const Profile& profile) {
    return encode_profile(profile);
}

Profile import_profile(std::string_view data) {
    return decode_profile(data);
}

// ---- Depth operations (S10.91) -------------------------------------

void set_locked(Profile& profile, EntryKind kind, std::string_view name,
                bool value) {
    with_entry(profile, kind, name,
               [value](auto& e) { e.locked = value; });
}
void set_favorite(Profile& profile, EntryKind kind, std::string_view name,
                  bool value) {
    with_entry(profile, kind, name,
               [value](auto& e) { e.favorite = value; });
}
void set_note(Profile& profile, EntryKind kind, std::string_view name,
              std::string note) {
    require_unlocked(profile, kind, name);
    with_entry(profile, kind, name,
               [&note](auto& e) { e.note = note; });
}
void set_tags(Profile& profile, EntryKind kind, std::string_view name,
              std::vector<std::string> tags) {
    require_unlocked(profile, kind, name);
    auto normalized = normalize_tags(tags);
    with_entry(profile, kind, name,
               [&normalized](auto& e) { e.tags = normalized; });
}

void move_entry(Profile& profile, EntryKind kind, std::string_view name,
                std::size_t new_index) {
    require_unlocked(profile, kind, name);
    auto order = registry_order(profile);
    const auto key = entry_key(kind, name);
    const auto it = std::find(order.begin(), order.end(), key);
    if (it == order.end())
        throw std::out_of_range("entry not found: " + key);
    if (new_index >= order.size())
        throw std::invalid_argument("move index out of range");
    order.erase(it);
    order.insert(order.begin() +
                     static_cast<std::ptrdiff_t>(new_index),
                 key);
    profile.order = std::move(order);
}

namespace {
bool name_taken(const Profile& profile, EntryKind kind,
                std::string_view name) {
    if (kind == EntryKind::Command || kind == EntryKind::Macro) {
        return find_item(profile.commands, name) != nullptr ||
               find_item(profile.macros, name) != nullptr;
    }
    if (kind == EntryKind::Preset)
        return find_item(profile.presets, name) != nullptr;
    return find_item(profile.templates, name) != nullptr;
}
} // namespace

void rename_entry(Profile& profile, EntryKind kind, std::string_view name,
                  std::string new_name) {
    require_name(new_name);
    require_unlocked(profile, kind, name);
    if (new_name == name) return;
    if (name_taken(profile, kind, new_name))
        throw std::invalid_argument("name already used: " + new_name);
    Profile candidate = profile;
    if (kind == EntryKind::Command || kind == EntryKind::Macro) {
        // Locked referrers would be rewritten: refuse.
        const auto refs = referrers_of(
            candidate, name,
            kind == EntryKind::Macro ? name : std::string_view{});
        for (const auto& ref : refs) {
            const auto space = ref.find(' ');
            const EntryKind ref_kind =
                ref.substr(0, space) == "macro" ? EntryKind::Macro
                                                : EntryKind::Preset;
            require_unlocked(candidate, ref_kind,
                             ref.substr(space + 1));
        }
        const auto rewrite = [&](std::vector<std::string>& lines) {
            for (auto& line : lines) {
                std::vector<std::string> rebuilt;
                for (const auto& parsed : parse_script(line)) {
                    CommandLine copy = parsed;
                    if (copy.command == name) copy.command = new_name;
                    rebuilt.push_back(rebuild_line(copy));
                }
                if (!rebuilt.empty()) line = join_lines(rebuilt);
            }
        };
        for (auto& m : candidate.macros)
            if (!(kind == EntryKind::Macro && m.name == name))
                rewrite(m.lines);
        for (auto& p : candidate.presets) rewrite(p.lines);
    }
    with_entry(candidate, kind, name,
               [&new_name](auto& e) { e.name = new_name; });
    for (auto& key : candidate.order) {
        if (key == entry_key(kind, name))
            key = entry_key(kind, new_name);
    }
    validate_profile(candidate);
    profile = std::move(candidate);
}

void duplicate_entry(Profile& profile, EntryKind kind,
                     std::string_view name, std::string new_name) {
    require_name(new_name);
    if (name_taken(profile, kind, new_name))
        throw std::invalid_argument("name already used: " + new_name);
    Profile candidate = profile;
    const auto copy_into = [&](auto& items) {
        const auto* source = find_item(items, name);
        if (source == nullptr)
            throw std::out_of_range("entry not found: " +
                                    std::string(name));
        auto copy = *source;
        copy.name = new_name;
        copy.locked = false;
        items.push_back(std::move(copy));
    };
    switch (kind) {
    case EntryKind::Command: copy_into(candidate.commands); break;
    case EntryKind::Macro: copy_into(candidate.macros); break;
    case EntryKind::Preset: copy_into(candidate.presets); break;
    case EntryKind::Template: copy_into(candidate.templates); break;
    }
    candidate.order.push_back(entry_key(kind, new_name));
    validate_profile(candidate);
    profile = std::move(candidate);
}

void add_preset_from_macro(Profile& profile, std::string name,
                           std::string_view macro_name) {
    require_name(name);
    if (name_taken(profile, EntryKind::Preset, name))
        throw std::invalid_argument("name already used: " + name);
    const auto* macro = find_item(profile.macros, macro_name);
    if (macro == nullptr)
        throw std::out_of_range("macro not found: " +
                                std::string(macro_name));
    Preset preset;
    preset.name = std::move(name);
    preset.description = "Preset da macro " + macro->name;
    preset.lines = macro->lines;
    preset.tags = macro->tags;
    preset.note = macro->note;
    profile.presets.push_back(std::move(preset));
    profile.order.push_back(
        entry_key(EntryKind::Preset, profile.presets.back().name));
    validate_profile(profile);
}

void add_template_from_preset(Profile& profile, std::string name,
                              std::string_view preset_name) {
    require_name(name);
    if (name_taken(profile, EntryKind::Template, name))
        throw std::invalid_argument("name already used: " + name);
    const auto* preset = find_item(profile.presets, preset_name);
    if (preset == nullptr)
        throw std::out_of_range("preset not found: " +
                                std::string(preset_name));
    Template source;
    source.name = std::move(name);
    source.description = "Template da preset " + preset->name;
    source.body = join_lines(preset->lines);
    source.tags = preset->tags;
    source.note = preset->note;
    profile.templates.push_back(std::move(source));
    profile.order.push_back(
        entry_key(EntryKind::Template, profile.templates.back().name));
    validate_profile(profile);
}

BatchResult batch_entries(Profile& profile,
                          const std::vector<std::string>& ids,
                          std::string_view op,
                          std::string_view value_text, int value_int) {
    static const char* kOps[] = {"delete",     "add-tag",
                                 "remove-tag", "favorite",
                                 "lock",       "prefix-note",
                                 "append-line"};
    bool known = false;
    for (const char* candidate : kOps) known = known || op == candidate;
    if (!known)
        throw std::invalid_argument("unknown batch op: " +
                                    std::string(op));
    std::string tag;
    if (op == "add-tag" || op == "remove-tag") {
        const auto tags = normalize_tags({std::string(value_text)});
        if (tags.empty())
            throw std::invalid_argument("batch tag must be non-empty");
        tag = tags.front();
    }
    if (op == "append-line") {
        if (parse_script(value_text).empty())
            throw std::invalid_argument("batch line must be a command");
    }
    Profile candidate = profile;
    BatchResult result;
    result.valid = true;
    std::vector<std::string> seen;
    for (const auto& id : ids) {
        if (std::find(seen.begin(), seen.end(), id) != seen.end())
            continue;
        seen.push_back(id);
        EntryKind kind;
        std::string name;
        if (!parse_key(id, kind, name)) {
            ++result.missing;
            continue;
        }
        bool exists = true;
        try {
            (void)entry_locked(candidate, kind, name);
        } catch (const std::out_of_range&) {
            exists = false;
        }
        if (!exists) {
            ++result.missing;
            continue;
        }
        const bool locked = entry_locked(candidate, kind, name);
        if (locked && op != "lock") {
            ++result.locked;
            continue;
        }
        if (op == "delete") {
            if (kind == EntryKind::Command ||
                kind == EntryKind::Macro) {
                const auto refs = referrers_of(
                    candidate, name,
                    kind == EntryKind::Macro
                        ? std::string_view(name)
                        : std::string_view{});
                if (!refs.empty()) {
                    ++result.skipped;
                    continue;
                }
            }
            const auto erase_from = [&](auto& items) {
                items.erase(std::remove_if(items.begin(), items.end(),
                                           [&](const auto& e) {
                                               return e.name == name;
                                           }),
                            items.end());
            };
            switch (kind) {
            case EntryKind::Command: erase_from(candidate.commands); break;
            case EntryKind::Macro: erase_from(candidate.macros); break;
            case EntryKind::Preset: erase_from(candidate.presets); break;
            case EntryKind::Template:
                erase_from(candidate.templates);
                break;
            }
            candidate.order.erase(
                std::remove(candidate.order.begin(),
                            candidate.order.end(), id),
                candidate.order.end());
            ++result.changed;
        } else if (op == "add-tag" || op == "remove-tag") {
            bool changed = false;
            with_entry(candidate, kind, name, [&](auto& e) {
                const auto it =
                    std::find(e.tags.begin(), e.tags.end(), tag);
                if (op == "add-tag" && it == e.tags.end()) {
                    e.tags.push_back(tag);
                    std::sort(e.tags.begin(), e.tags.end());
                    changed = true;
                } else if (op == "remove-tag" && it != e.tags.end()) {
                    e.tags.erase(it);
                    changed = true;
                }
            });
            if (changed) ++result.changed;
            else ++result.skipped;
        } else if (op == "favorite") {
            with_entry(candidate, kind, name, [value_int](auto& e) {
                e.favorite = value_int != 0;
            });
            ++result.changed;
        } else if (op == "lock") {
            with_entry(candidate, kind, name, [value_int](auto& e) {
                e.locked = value_int != 0;
            });
            ++result.changed;
        } else if (op == "prefix-note") {
            with_entry(candidate, kind, name, [&](auto& e) {
                e.note = std::string(value_text) + e.note;
            });
            ++result.changed;
        } else if (op == "append-line") {
            if (kind == EntryKind::Macro) {
                find_item(candidate.macros, name)
                    ->lines.push_back(std::string(value_text));
                ++result.changed;
            } else if (kind == EntryKind::Preset) {
                find_item(candidate.presets, name)
                    ->lines.push_back(std::string(value_text));
                ++result.changed;
            } else {
                ++result.skipped;
            }
        }
    }
    validate_profile(candidate);
    profile = std::move(candidate);
    return result;
}

CmdStats stats(const Profile& profile) {
    CmdStats out;
    out.commands = profile.commands.size();
    out.macros = profile.macros.size();
    out.presets = profile.presets.size();
    out.templates = profile.templates.size();
    for (const auto& e : collect_entries(profile)) {
        if (e.locked) ++out.locked;
        if (e.favorite) ++out.favorites;
        if (e.description.empty())
            out.diagnostics.push_back(entry_key(e.kind, e.name) +
                                      ": empty description");
    }
    const auto check_refs = [&](const std::string& owner,
                                const std::vector<std::string>& lines) {
        for (const auto& line : lines) {
            try {
                for (const auto& parsed : parse_script(line)) {
                    if (find_item(profile.commands, parsed.command) ==
                            nullptr &&
                        find_item(profile.macros, parsed.command) ==
                            nullptr) {
                        out.diagnostics.push_back(
                            owner + ": unknown reference " +
                            parsed.command);
                    }
                }
            } catch (const std::exception& error) {
                out.diagnostics.push_back(owner + ": " + error.what());
            }
        }
    };
    for (const auto& m : profile.macros)
        check_refs("macro " + m.name, m.lines);
    for (const auto& p : profile.presets)
        check_refs("preset " + p.name, p.lines);
    out.issue_count = out.diagnostics.size();
    return out;
}

std::size_t favorite_tag_hits(
    const Profile& profile, const std::vector<std::string>& tags) {
    const auto wanted = normalize_tags(tags);
    std::size_t hits = 0;
    for (const auto& e : collect_entries(profile)) {
        if (!e.favorite) continue;
        for (const auto& tag : wanted)
            if (std::find(e.tags.begin(), e.tags.end(), tag) !=
                e.tags.end())
                ++hits;
    }
    return hits;
}

std::string report(const Profile& profile, int format) {
    if (format < 0 || format > 2)
        throw std::invalid_argument("report format out of range");
    const auto st = stats(profile);
    SearchQuery query;
    query.order = SortOrder::Registry;
    const auto entries = search_entries_ex(profile, query);
    const auto detail = [&](const SearchEntry& e) {
        if (e.kind == EntryKind::Macro)
            return join_lines(find_item(profile.macros, e.name)->lines);
        if (e.kind == EntryKind::Preset)
            return join_lines(find_item(profile.presets, e.name)->lines);
        if (e.kind == EntryKind::Template)
            return find_item(profile.templates, e.name)->body;
        return std::string{};
    };
    const auto join_tags = [](const std::vector<std::string>& tags) {
        std::string out;
        for (const auto& tag : tags) {
            if (!out.empty()) out += ",";
            out += tag;
        }
        return out;
    };
    std::string out;
    if (format == 1) {
        out = "kind,name,description,tags,note,locked,favorite,detail\n";
        const auto csv = [](std::string value) {
            std::string escaped;
            for (const char ch : value) {
                if (ch == '"') escaped += "\"\"";
                else if (ch == '\n') escaped += "; ";
                else escaped.push_back(ch);
            }
            return "\"" + escaped + "\"";
        };
        for (const auto& e : entries) {
            out += csv(kind_str(e.kind)) + "," + csv(e.name) + "," +
                   csv(e.description) + "," + csv(join_tags(e.tags)) +
                   "," + csv(e.note) + "," + (e.locked ? "1" : "0") +
                   "," + (e.favorite ? "1" : "0") + "," +
                   csv(detail(e)) + "\n";
        }
        return out;
    }
    if (format == 2) {
        out = "# Cmddata report — " + profile.name +
              "\n\nPreview only, never executed. TX OFF.\n\n"
              "| kind | name | description | tags | locked | "
              "favorite |\n|---|---|---|---|---|---|\n";
        for (const auto& e : entries) {
            out += "| " + std::string(kind_str(e.kind)) + " | " +
                   e.name + " | " + e.description + " | " +
                   join_tags(e.tags) + " | " +
                   (e.locked ? "yes" : "no") + " | " +
                   (e.favorite ? "yes" : "no") + " |\n";
        }
    } else {
        out = "Cmddata report — " + profile.name +
              "\nPreview only, never executed. TX OFF.\n";
        for (const auto& e : entries) {
            out += std::string(kind_str(e.kind)) + " " + e.name +
                   " — " + e.description;
            if (!e.tags.empty()) out += " [" + join_tags(e.tags) + "]";
            if (e.locked) out += " (locked)";
            if (e.favorite) out += " (favorite)";
            if (!e.note.empty()) out += " note: " + e.note;
            const auto body = detail(e);
            if (!body.empty()) out += "\n  " + body;
            out += "\n";
        }
    }
    out += "Totals: commands " + std::to_string(st.commands) +
           ", macros " + std::to_string(st.macros) + ", presets " +
           std::to_string(st.presets) + ", templates " +
           std::to_string(st.templates) + ", locked " +
           std::to_string(st.locked) + ", favorites " +
           std::to_string(st.favorites) + ", issues " +
           std::to_string(st.issue_count) + "\n";
    for (const auto& issue : st.diagnostics) out += "issue: " + issue + "\n";
    return out;
}

// ---- Catalog codec v2 ----------------------------------------------

std::string export_catalog(const Profile& profile) {
    validate_profile(profile);
    std::string result = "LUMEN-CMD-PROFILE\t2\n";
    append_record(result, {"safety", "noExecute=1", "txOff=1"});
    append_record(result, {"profile", profile.name});
    const auto meta = [](const auto& e) {
        std::vector<std::string> fields{e.name, e.description, e.note,
                                        e.locked ? "1" : "0",
                                        e.favorite ? "1" : "0",
                                        std::to_string(e.tags.size())};
        fields.insert(fields.end(), e.tags.begin(), e.tags.end());
        return fields;
    };
    for (const auto& e : profile.commands) {
        auto fields = std::vector<std::string>{"command"};
        const auto m = meta(e);
        fields.insert(fields.end(), m.begin(), m.end());
        append_record(result, fields);
    }
    const auto script_record = [&](const char* kind, const auto& e) {
        auto fields = std::vector<std::string>{kind};
        const auto m = meta(e);
        fields.insert(fields.end(), m.begin(), m.end());
        fields.push_back(std::to_string(e.lines.size()));
        fields.insert(fields.end(), e.lines.begin(), e.lines.end());
        append_record(result, fields);
    };
    for (const auto& e : profile.macros) script_record("macro", e);
    for (const auto& e : profile.presets) script_record("preset", e);
    for (const auto& e : profile.templates) {
        auto fields = std::vector<std::string>{"template"};
        const auto m = meta(e);
        fields.insert(fields.end(), m.begin(), m.end());
        fields.push_back(e.body);
        append_record(result, fields);
    }
    const auto order = registry_order(profile);
    std::vector<std::string> fields{"order",
                                    std::to_string(order.size())};
    fields.insert(fields.end(), order.begin(), order.end());
    append_record(result, fields);
    return result;
}

Profile import_catalog(std::string_view text) {
    std::istringstream input{std::string(text)};
    std::string line;
    if (!std::getline(input, line))
        throw std::invalid_argument("empty catalog");
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line == "LUMEN-CMD-PROFILE\t1") return decode_profile(text);
    if (line != "LUMEN-CMD-PROFILE\t2")
        throw std::invalid_argument("unsupported catalog header");
    Profile profile;
    bool have_safety = false;
    bool have_profile = false;
    std::size_t line_number = 1;
    const auto parse_meta = [](const std::vector<std::string_view>& f,
                               std::size_t& at, auto& e) {
        // f[at..]: name desc note locked favorite tagcount tags...
        if (f.size() < at + 6)
            throw std::invalid_argument("invalid catalog record");
        e.name = decode_field(f[at]);
        e.description = decode_field(f[at + 1]);
        e.note = decode_field(f[at + 2]);
        if (f[at + 3] != "0" && f[at + 3] != "1")
            throw std::invalid_argument("invalid locked flag");
        if (f[at + 4] != "0" && f[at + 4] != "1")
            throw std::invalid_argument("invalid favorite flag");
        e.locked = f[at + 3] == "1";
        e.favorite = f[at + 4] == "1";
        const auto tag_count = parse_count(f[at + 5]);
        if (tag_count > f.size() || f.size() < at + 6 + tag_count)
            throw std::invalid_argument("catalog tag count mismatch");
        for (std::size_t i = 0; i < tag_count; ++i)
            e.tags.push_back(decode_field(f[at + 6 + i]));
        at += 6 + tag_count;
    };
    while (std::getline(input, line)) {
        ++line_number;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty())
            throw std::invalid_argument("empty catalog record at line " +
                                        std::to_string(line_number));
        const auto fields = split_fields(line);
        const auto type = fields[0];
        if (!have_safety) {
            if (fields.size() != 3 || type != "safety" ||
                fields[1] != "noExecute=1" || fields[2] != "txOff=1") {
                throw std::invalid_argument(
                    "catalog safety row must be noExecute=1 txOff=1");
            }
            have_safety = true;
            continue;
        }
        if (!have_profile) {
            if (fields.size() != 2 || type != "profile")
                throw std::invalid_argument(
                    "profile name must follow safety row");
            profile.name = decode_field(fields[1]);
            have_profile = true;
            continue;
        }
        std::size_t at = 1;
        if (type == "command") {
            Command e;
            parse_meta(fields, at, e);
            if (at != fields.size())
                throw std::invalid_argument("invalid command record");
            profile.commands.push_back(std::move(e));
        } else if (type == "macro" || type == "preset") {
            Macro macro;
            Preset preset;
            auto& lines = type == "macro" ? macro.lines : preset.lines;
            if (type == "macro") parse_meta(fields, at, macro);
            else parse_meta(fields, at, preset);
            if (at >= fields.size())
                throw std::invalid_argument("invalid script record");
            const auto count = parse_count(fields[at]);
            if (count > fields.size() || fields.size() != at + 1 + count)
                throw std::invalid_argument(
                    "catalog script count mismatch");
            for (std::size_t i = 0; i < count; ++i)
                lines.push_back(decode_field(fields[at + 1 + i]));
            if (type == "macro") profile.macros.push_back(std::move(macro));
            else profile.presets.push_back(std::move(preset));
        } else if (type == "template") {
            Template e;
            parse_meta(fields, at, e);
            if (fields.size() != at + 1)
                throw std::invalid_argument("invalid template record");
            e.body = decode_field(fields[at]);
            profile.templates.push_back(std::move(e));
        } else if (type == "order") {
            if (fields.size() < 2)
                throw std::invalid_argument("invalid order record");
            const auto count = parse_count(fields[1]);
            if (count > fields.size() || fields.size() != 2 + count)
                throw std::invalid_argument("order count mismatch");
            for (std::size_t i = 0; i < count; ++i)
                profile.order.push_back(decode_field(fields[2 + i]));
        } else {
            throw std::invalid_argument("unknown catalog record: " +
                                        std::string(type));
        }
    }
    if (!have_safety || !have_profile)
        throw std::invalid_argument("catalog safety/profile missing");
    validate_profile(profile);
    return profile;
}

ImportResult import_policy(Profile& profile, std::string_view text,
                           ImportPolicy policy) {
    const Profile incoming = import_catalog(text);
    Profile candidate = profile;
    ImportResult result;
    result.valid = true;
    const auto order = registry_order(incoming);
    if (policy == ImportPolicy::Reject) {
        for (const auto& key : order) {
            EntryKind kind;
            std::string name;
            (void)parse_key(key, kind, name);
            if (name_taken(candidate, kind, name))
                throw std::invalid_argument(
                    "import collision (reject policy): " + key);
        }
    }
    const auto merge = [&](EntryKind kind, const auto& source,
                           auto& items) {
        auto entry = source;
        if (!name_taken(candidate, kind, entry.name)) {
            items.push_back(entry);
            candidate.order.push_back(entry_key(kind, entry.name));
            ++result.added;
            return;
        }
        switch (policy) {
        case ImportPolicy::Reject:
            throw std::invalid_argument("import collision: " +
                                        entry.name);
        case ImportPolicy::SkipExisting:
            ++result.skipped;
            return;
        case ImportPolicy::ReplaceUnlocked: {
            auto* existing = find_item(items, entry.name);
            if (existing == nullptr || existing->locked) {
                ++result.skipped;
                return;
            }
            *existing = entry;
            ++result.replaced;
            return;
        }
        case ImportPolicy::RenameIncoming: {
            std::string base = entry.name;
            for (int suffix = 2;; ++suffix) {
                entry.name = base + "_" + std::to_string(suffix);
                if (!name_taken(candidate, kind, entry.name)) break;
            }
            items.push_back(entry);
            candidate.order.push_back(entry_key(kind, entry.name));
            ++result.renamed;
            ++result.added;
            return;
        }
        }
    };
    for (const auto& key : order) {
        EntryKind kind;
        std::string name;
        (void)parse_key(key, kind, name);
        switch (kind) {
        case EntryKind::Command:
            merge(kind, *find_item(incoming.commands, name),
                  candidate.commands);
            break;
        case EntryKind::Macro:
            merge(kind, *find_item(incoming.macros, name),
                  candidate.macros);
            break;
        case EntryKind::Preset:
            merge(kind, *find_item(incoming.presets, name),
                  candidate.presets);
            break;
        case EntryKind::Template:
            merge(kind, *find_item(incoming.templates, name),
                  candidate.templates);
            break;
        }
    }
    validate_profile(candidate);
    profile = std::move(candidate);
    return result;
}

// ---- AI hooks -------------------------------------------------------

std::string macro_signature(const Macro& macro) {
    return macro.name + "|" + join_lines(macro.lines);
}

MacroProposal propose_macro(const Profile& profile,
                            const MacroRequest& request,
                            const TeachFeedback& teach) {
    MacroProposal proposal;
    std::string purpose = lower_ascii(request.purpose);
    for (auto& ch : purpose) {
        const bool ok = (ch >= 'a' && ch <= 'z') ||
                        (ch >= '0' && ch <= '9') || ch == '_';
        if (!ok) ch = '_';
    }
    while (!purpose.empty() && purpose.front() == '_')
        purpose.erase(purpose.begin());
    if (purpose.empty()) purpose = "look";
    static const char* kKnown[] = {"warmup", "blackout", "look",
                                   "check",  "quiet",    "show",
                                   "serata", "rehearsal", "preset"};
    bool recognized = false;
    for (const char* known : kKnown) recognized = recognized || purpose == known;
    const auto wanted = normalize_tags(request.tags);
    struct Scored { const Command* command; int score; };
    std::vector<Scored> scored;
    for (const auto& command : profile.commands) {
        int score = 0;
        if (command.favorite) score += 3;
        for (const auto& tag : wanted)
            if (std::find(command.tags.begin(), command.tags.end(),
                          tag) != command.tags.end())
                score += 2;
        if (lower_ascii(command.description).find(purpose) !=
                std::string::npos ||
            std::find(command.tags.begin(), command.tags.end(),
                      purpose) != command.tags.end())
            score += 2;
        scored.push_back({&command, score});
    }
    std::sort(scored.begin(), scored.end(),
              [](const Scored& a, const Scored& b) {
                  if (a.score != b.score) return a.score > b.score;
                  return a.command->name < b.command->name;
              });
    std::vector<std::string> lines;
    int score = recognized ? 40 : 15;
    for (const auto& item : scored) {
        if (lines.size() >= 4) break;
        if (item.score <= 0 && !lines.empty()) break;
        if (item.score <= 0 && lines.size() >= 3) break;
        lines.push_back(item.command->name);
        score += item.score * 5;
    }
    if (lines.empty()) {
        proposal.valid = false;
        proposal.explain =
            "no commands in profile: cannot propose a macro";
        return proposal;
    }
    if (request.favorite) score += 5;
    for (int variant = 1; variant <= 8; ++variant) {
        Macro macro;
        macro.name = "ai_" + purpose +
                     (variant > 1 ? "_v" + std::to_string(variant) : "");
        macro.description = "AI macro per " + purpose + " (anteprima)";
        macro.lines = lines;
        if (variant > 1 && macro.lines.size() > 1)
            macro.lines.pop_back();
        macro.tags = wanted;
        if (std::find(macro.tags.begin(), macro.tags.end(), purpose) ==
            macro.tags.end())
            macro.tags.push_back(purpose);
        std::sort(macro.tags.begin(), macro.tags.end());
        macro.favorite = request.favorite;
        macro.note = "proposta AI, mai eseguita";
        if (name_taken(profile, EntryKind::Macro, macro.name))
            continue;
        if (std::find(teach.rejected_signatures.begin(),
                      teach.rejected_signatures.end(),
                      macro_signature(macro)) !=
            teach.rejected_signatures.end())
            continue;
        proposal.valid = true;
        proposal.macro = std::move(macro);
        proposal.score = score;
        proposal.rationale =
            "purpose " + purpose +
            (recognized ? " recognized" : " generic") +
            ", commands scored by favorite/tag overlap";
        proposal.explain =
            "inputs purpose=" + purpose + " tags=" +
            std::to_string(wanted.size()) + " favorite=" +
            (request.favorite ? "1" : "0") + " score=" +
            std::to_string(score) +
            "; preview only, apply is a validated undoable intent, "
            "output blocked, TX OFF";
        return proposal;
    }
    proposal.valid = false;
    proposal.explain = "all proposal variants rejected or taken";
    return proposal;
}

std::string preview_macro(const Profile& profile, const Macro& macro) {
    std::string verdict;
    try {
        require_name(macro.name);
    } catch (const std::exception& error) {
        return std::string("invalid: ") + error.what();
    }
    if (const auto* existing = find_item(profile.macros, macro.name)) {
        verdict += existing->locked
                       ? "existing macro is locked; "
                       : "macro already exists (apply would update); ";
    }
    if (find_item(profile.commands, macro.name) != nullptr)
        verdict += "name shared with a command; ";
    for (const auto& line : macro.lines) {
        try {
            for (const auto& parsed : parse_script(line)) {
                if (parsed.command == macro.name)
                    verdict += "recursive self-reference; ";
                else if (find_item(profile.commands, parsed.command) ==
                             nullptr &&
                         find_item(profile.macros, parsed.command) ==
                             nullptr)
                    verdict += "unknown reference " + parsed.command +
                               "; ";
            }
        } catch (const std::exception& error) {
            verdict += std::string("unparseable line: ") + error.what() +
                       "; ";
        }
    }
    if (verdict.empty()) {
        Profile candidate = profile;
        candidate.macros.push_back(macro);
        try {
            const auto expanded =
                Registry(candidate).expand_script(macro.name);
            verdict = "valid: expands to " +
                      std::to_string(expanded.size()) +
                      " preview line(s), never executed";
        } catch (const std::exception& error) {
            verdict = std::string("expansion preview refused: ") +
                      error.what();
        }
    }
    return verdict + " · output blocked, TX OFF";
}


Registry::Registry(const Profile& profile) {
    validate_profile(profile);
    for (const auto& command : profile.commands) {
        add_command(command);
    }
    for (const auto& macro : profile.macros) {
        add_macro(macro);
    }
}

void Registry::add_command(Command command) {
    require_name(command.name);
    if (macros_.find(command.name) != macros_.end()) {
        throw std::invalid_argument("command and macro share a name: " +
                                    command.name);
    }
    if (!commands_.emplace(command.name, std::move(command)).second) {
        throw std::invalid_argument("duplicate command");
    }
}

void Registry::add_macro(Macro macro) {
    require_name(macro.name);
    validate_script_lines(macro.lines);
    if (commands_.find(macro.name) != commands_.end()) {
        throw std::invalid_argument("command and macro share a name: " +
                                    macro.name);
    }
    if (!macros_.emplace(macro.name, std::move(macro)).second) {
        throw std::invalid_argument("duplicate macro");
    }
}

const Command* Registry::find_command(std::string_view name) const {
    const auto found = commands_.find(name);
    return found == commands_.end() ? nullptr : &found->second;
}

const Macro* Registry::find_macro(std::string_view name) const {
    const auto found = macros_.find(name);
    return found == macros_.end() ? nullptr : &found->second;
}

std::vector<CommandLine> Registry::expand_script(std::string_view script,
                                                 std::size_t max_depth) const {
    if (max_depth == 0) {
        throw std::invalid_argument("macro depth must be positive");
    }
    std::vector<CommandLine> result;
    std::vector<std::string> stack;
    for (const auto& line : parse_script(script)) {
        auto expanded = expand_one(line, stack, 0, max_depth);
        result.insert(result.end(), std::make_move_iterator(expanded.begin()),
                      std::make_move_iterator(expanded.end()));
    }
    return result;
}

std::vector<CommandLine> Registry::expand_one(
    const CommandLine& line,
    std::vector<std::string>& stack,
    std::size_t depth,
    std::size_t max_depth) const {
    const auto macro_it = macros_.find(line.command);
    if (macro_it == macros_.end()) {
        if (commands_.find(line.command) == commands_.end()) {
            throw std::invalid_argument("unknown command or macro: " +
                                        line.command);
        }
        return {line};
    }

    if (depth >= max_depth) {
        throw std::invalid_argument("macro expansion depth exceeded");
    }
    if (std::find(stack.begin(), stack.end(), line.command) != stack.end()) {
        throw std::invalid_argument("recursive macro: " + line.command);
    }

    stack.push_back(line.command);
    std::vector<CommandLine> result;
    for (const auto& source_line : macro_it->second.lines) {
        for (const auto& body_line : parse_script(source_line)) {
            CommandLine expanded_line;
            expanded_line.command = substitute_parameters(
                body_line.command, line, line.command);
            for (const auto& argument : body_line.arguments) {
                expanded_line.arguments.push_back(
                    substitute_parameters(argument, line, line.command));
            }
            auto expanded =
                expand_one(expanded_line, stack, depth + 1, max_depth);
            result.insert(result.end(),
                          std::make_move_iterator(expanded.begin()),
                          std::make_move_iterator(expanded.end()));
        }
    }
    stack.pop_back();
    return result;
}

} // namespace lumen::cmddata

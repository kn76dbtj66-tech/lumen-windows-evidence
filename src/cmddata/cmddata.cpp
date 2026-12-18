#include "lumen/cmddata/cmddata.hpp"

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
    for (const auto& item : profile.commands) {
        entries.push_back({EntryKind::Command, item.name, item.description});
    }
    for (const auto& item : profile.macros) {
        entries.push_back({EntryKind::Macro, item.name, item.description});
    }
    for (const auto& item : profile.presets) {
        entries.push_back({EntryKind::Preset, item.name, item.description});
    }
    for (const auto& item : profile.templates) {
        entries.push_back({EntryKind::Template, item.name, item.description});
    }
    return entries;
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

std::vector<SearchEntry> search_entries(const Profile& profile,
                                        std::string_view query,
                                        std::optional<EntryKind> kind,
                                        SortOrder order) {
    auto entries = collect_entries(profile);
    const auto needle = lower_ascii(query);
    entries.erase(
        std::remove_if(entries.begin(), entries.end(),
                       [&needle, kind](const SearchEntry& entry) {
                           if (kind && entry.kind != *kind) {
                               return true;
                           }
                           if (needle.empty()) {
                               return false;
                           }
                           return lower_ascii(entry.name).find(needle) ==
                                      std::string::npos &&
                                  lower_ascii(entry.description).find(needle) ==
                                      std::string::npos;
                       }),
        entries.end());

    const auto name_key = [](const SearchEntry& entry) {
        return lower_ascii(entry.name);
    };
    const auto tie_less = [](const SearchEntry& left,
                             const SearchEntry& right) {
        if (left.kind != right.kind) {
            return left.kind < right.kind;
        }
        if (left.name != right.name) {
            return left.name < right.name;
        }
        return left.description < right.description;
    };

    std::sort(entries.begin(), entries.end(),
              [&name_key, &tie_less, order](const SearchEntry& left,
                                            const SearchEntry& right) {
                  if (order == SortOrder::KindThenName &&
                      left.kind != right.kind) {
                      return left.kind < right.kind;
                  }
                  const auto left_key = name_key(left);
                  const auto right_key = name_key(right);
                  if (left_key != right_key) {
                      return order == SortOrder::NameDescending
                                 ? left_key > right_key
                                 : left_key < right_key;
                  }
                  return tie_less(left, right);
              });
    return entries;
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

#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::cmddata {

struct Command {
    std::string name;
    std::string description;
};

struct Macro {
    std::string name;
    std::string description;
    std::vector<std::string> lines;
};

struct Preset {
    std::string name;
    std::string description;
    std::vector<std::string> lines;
};

struct Template {
    std::string name;
    std::string description;
    std::string body;
};

struct Profile {
    std::string name;
    std::vector<Command> commands;
    std::vector<Macro> macros;
    std::vector<Preset> presets;
    std::vector<Template> templates;
};

struct CommandLine {
    std::string command;
    std::vector<std::string> arguments;

    bool empty() const noexcept { return command.empty(); }
};

enum class EntryKind {
    Command,
    Macro,
    Preset,
    Template
};

enum class SortOrder {
    NameAscending,
    NameDescending,
    KindThenName
};

struct SearchEntry {
    EntryKind kind;
    std::string name;
    std::string description;
};

CommandLine parse_command_line(std::string_view line);
std::vector<CommandLine> parse_script(std::string_view script);

std::string render_template(
    const Template& source,
    const std::map<std::string, std::string, std::less<>>& values);
const Preset& find_preset(const Profile& profile, std::string_view name);
std::string preset_script(const Profile& profile, std::string_view name);

std::vector<SearchEntry> search_entries(
    const Profile& profile,
    std::string_view query = {},
    std::optional<EntryKind> kind = std::nullopt,
    SortOrder order = SortOrder::NameAscending);

std::string encode_profile(const Profile& profile);
Profile decode_profile(std::string_view data);
std::string export_profile(const Profile& profile);
Profile import_profile(std::string_view data);

class Registry {
public:
    Registry() = default;
    explicit Registry(const Profile& profile);

    void add_command(Command command);
    void add_macro(Macro macro);

    const Command* find_command(std::string_view name) const;
    const Macro* find_macro(std::string_view name) const;

    // Expands macros into command lines. $1, $2, ... refer to invocation
    // arguments; $0 refers to the macro name.
    std::vector<CommandLine> expand_script(
        std::string_view script,
        std::size_t max_depth = 32) const;

private:
    std::vector<CommandLine> expand_one(
        const CommandLine& line,
        std::vector<std::string>& stack,
        std::size_t depth,
        std::size_t max_depth) const;

    std::map<std::string, Command, std::less<>> commands_;
    std::map<std::string, Macro, std::less<>> macros_;
};

} // namespace lumen::cmddata

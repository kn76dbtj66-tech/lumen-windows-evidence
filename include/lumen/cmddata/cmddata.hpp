#pragma once

#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::cmddata {

// Depth (S10.91): locked entries refuse edit/remove/move/
// rename/batch (except explicit unlock)/import-replace;
// favorite filters/sorts; note is the operator annotation;
// tags drive search/batch/AI. Expanded/rendered lines are
// preview only, never executed; output blocked, TX OFF.
struct Command {
    std::string name;
    std::string description;
    std::vector<std::string> tags;
    std::string note;
    bool locked{};
    bool favorite{};
};

struct Macro {
    std::string name;
    std::string description;
    std::vector<std::string> lines;
    std::vector<std::string> tags;
    std::string note;
    bool locked{};
    bool favorite{};
};

struct Preset {
    std::string name;
    std::string description;
    std::vector<std::string> lines;
    std::vector<std::string> tags;
    std::string note;
    bool locked{};
    bool favorite{};
};

struct Template {
    std::string name;
    std::string description;
    std::string body;
    std::vector<std::string> tags;
    std::string note;
    bool locked{};
    bool favorite{};
};

struct Profile {
    std::string name;
    std::vector<Command> commands;
    std::vector<Macro> macros;
    std::vector<Preset> presets;
    std::vector<Template> templates;
    // Registry order keys "kind:name"; partial is allowed,
    // missing entries append in kind/name order.
    std::vector<std::string> order;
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

// Values 0..2 are the original C ABI sort indices; depth
// sorts are appended, never renumbered.
enum class SortOrder {
    NameAscending,
    NameDescending,
    KindThenName,
    Registry,
    Favorite
};

struct SearchEntry {
    EntryKind kind;
    std::string name;
    std::string description;
    std::vector<std::string> tags;
    std::string note;
    bool locked{};
    bool favorite{};
};

struct SearchQuery {
    std::string text;
    std::optional<EntryKind> kind;
    SortOrder order{SortOrder::KindThenName};
    std::vector<std::string> tags_any;
    bool favorites_only{};
    bool locked_only{};
};

enum class ImportPolicy { Reject, SkipExisting, ReplaceUnlocked,
                          RenameIncoming };
struct ImportResult { std::size_t added{}; std::size_t replaced{};
    std::size_t renamed{}; std::size_t skipped{}; bool valid{}; };
struct BatchResult { std::size_t changed{}; std::size_t locked{};
    std::size_t missing{}; std::size_t skipped{}; bool valid{}; };
struct CmdStats { std::size_t commands{}; std::size_t macros{};
    std::size_t presets{}; std::size_t templates{};
    std::size_t locked{}; std::size_t favorites{};
    std::size_t issue_count{};
    std::vector<std::string> diagnostics; };

std::string entry_key(EntryKind kind, std::string_view name);
std::vector<std::string> normalize_tags(
    const std::vector<std::string>& tags);
std::vector<std::string> registry_order(const Profile& profile);
std::vector<SearchEntry> search_entries_ex(const Profile& profile,
                                           const SearchQuery& query);
// Depth operations on a profile (locked-safe; explicit unlock
// reaches locked entries). All throw std::invalid_argument /
// std::out_of_range on refusal and leave the profile untouched
// where the operation is atomic (rename/batch/import).
void set_locked(Profile& profile, EntryKind kind,
                std::string_view name, bool value);
void set_favorite(Profile& profile, EntryKind kind,
                  std::string_view name, bool value);
void set_note(Profile& profile, EntryKind kind,
              std::string_view name, std::string note);
void set_tags(Profile& profile, EntryKind kind,
              std::string_view name, std::vector<std::string> tags);
void move_entry(Profile& profile, EntryKind kind,
                std::string_view name, std::size_t new_index);
// Renaming a command/macro rewrites invoking lines in macros
// and presets; a locked referrer refuses the rename.
void rename_entry(Profile& profile, EntryKind kind,
                  std::string_view name, std::string new_name);
void duplicate_entry(Profile& profile, EntryKind kind,
                     std::string_view name, std::string new_name);
// User templates: preset captured from a macro, template
// captured from a preset (preview data only, never executed).
void add_preset_from_macro(Profile& profile, std::string name,
                           std::string_view macro_name);
void add_template_from_preset(Profile& profile, std::string name,
                              std::string_view preset_name);
// ids are "kind:name" keys, deduped. op: delete|add-tag|
// remove-tag|favorite|lock|prefix-note|append-line.
// Delete still refuses referenced commands/macros (skipped).
BatchResult batch_entries(Profile& profile,
                          const std::vector<std::string>& ids,
                          std::string_view op,
                          std::string_view value_text,
                          int value_int);
CmdStats stats(const Profile& profile);
std::size_t favorite_tag_hits(const Profile& profile,
                              const std::vector<std::string>& tags);
// format: 0 text, 1 CSV, 2 Markdown.
std::string report(const Profile& profile, int format);
// Catalog codec v2 (meta+order+safety row noExecute/txOff
// true); v1 encode_profile/decode_profile below still decode
// (meta defaults). txOff false in v2 is refused.
std::string export_catalog(const Profile& profile);
Profile import_catalog(std::string_view text);
ImportResult import_policy(Profile& profile, std::string_view text,
                           ImportPolicy policy);

// AI hooks: deterministic macro proposal from a purpose
// keyword, scored purpose recognition + favorite/tag overlap
// with existing commands; teach-rejected signatures excluded,
// variant changes the line set. Apply = validated undoable
// insert at the bridge; preview only, output blocked, TX OFF.
struct MacroRequest { std::string purpose;
    std::vector<std::string> tags; bool favorite{}; };
struct MacroProposal { bool valid{}; Macro macro;
    int score{}; std::string rationale; std::string explain; };
struct TeachFeedback { std::size_t accepted{}; std::size_t rejected{};
    std::size_t edited{}; std::vector<std::string> rejected_signatures; };
std::string macro_signature(const Macro& macro);
MacroProposal propose_macro(const Profile& profile,
                            const MacroRequest& request,
                            const TeachFeedback& teach = {});
std::string preview_macro(const Profile& profile, const Macro& macro);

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

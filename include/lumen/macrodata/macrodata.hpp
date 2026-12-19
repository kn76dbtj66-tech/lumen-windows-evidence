#pragma once

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::macrodata {

struct Trigger {
    std::string id;
    std::string type;
    std::string value;
    bool enabled{true};
    friend bool operator==(const Trigger&, const Trigger&) = default;
};

struct Macro {
    std::string id;
    std::string name;
    std::string description;
    std::vector<std::string> tags;
    bool enabled{true};
    std::vector<Trigger> triggers;
    // Depth (S26.91): locked macros refuse edit/remove/move/rename/
    // batch/import-replace, favorites filter/sort, note is operator
    // annotation. Virtual data only: a macro/trigger is never
    // executed and no physical output exists, TX OFF.
    bool locked{};
    bool favorite{};
    std::string note{};
    friend bool operator==(const Macro&, const Macro&) = default;
};

struct Profile {
    std::string id;
    std::string name;
    std::vector<Macro> macros;
    friend bool operator==(const Profile&, const Profile&) = default;
};

struct MacroTemplate {
    std::string id;
    std::string name;
    Macro macro;
    friend bool operator==(const MacroTemplate&, const MacroTemplate&) = default;
};

struct Preset {
    std::string id;
    std::string name;
    Profile profile;
    friend bool operator==(const Preset&, const Preset&) = default;
};

struct Result {
    bool ok{};
    std::string message;
    explicit operator bool() const noexcept { return ok; }
};

enum class SortField { id, name, trigger_count, registry, favorite };

struct Query {
    std::string text;
    std::string tag;
    std::optional<bool> enabled;
    SortField sort_by{SortField::id};
    bool ascending{true};
    bool favorites_only{false};
    bool locked_only{false};
};

enum class ImportPolicy { Reject, SkipExisting, ReplaceUnlocked, RenameIncoming };

struct ImportResult {
    std::size_t added{};
    std::size_t replaced{};
    std::size_t renamed{};
    std::size_t skipped{};
    bool valid{};
};

struct BatchResult {
    std::size_t changed{};
    std::size_t locked{};
    std::size_t missing{};
    std::size_t skipped{};
    bool valid{};
};

struct MacroStats {
    std::size_t macros{};
    std::size_t triggers{};
    std::size_t enabled{};
    std::size_t locked{};
    std::size_t favorites{};
    std::size_t issue_count{};
    std::vector<std::string> diagnostics;
};

// Tab-separated profile codec, fields escape control bytes and '%'
// as %HH. Codec /2 carries locked/favorite/note and registry order;
// /1 payloads still decode with default meta.
Result encode_profile(const Profile& profile, std::string& encoded);
Result decode_profile(std::string_view encoded, Profile& profile);

class Registry {
public:
    bool add(Macro macro, std::string* error = nullptr);
    bool replace(Macro macro, std::string* error = nullptr);
    bool erase(std::string_view id);
    bool erase(std::string_view id, std::string* error);
    const Macro* find(std::string_view id) const;
    Macro* find(std::string_view id);
    std::size_t size() const noexcept;
    std::vector<Macro> all() const;  // registry (drag) order
    std::vector<std::string> registry_order() const { return order_; }
    std::vector<Macro> search(std::string_view text) const;
    std::vector<Macro> filter(const Query& criteria) const;
    std::vector<Macro> query(const Query& criteria) const;
    static void sort(std::vector<Macro>& macros, SortField field,
                     bool ascending = true);
    bool add_template(MacroTemplate macro_template,
                      std::string* error = nullptr);
    bool add_template_from_macro(std::string template_id, std::string name,
                                 std::string_view macro_id,
                                 std::string* error = nullptr);
    bool erase_template(std::string_view template_id,
                        std::string* error = nullptr);
    bool rename_template(std::string_view template_id, std::string new_name,
                         std::string* error = nullptr);
    bool instantiate_template(std::string_view template_id,
                              std::string macro_id,
                              Macro* created = nullptr,
                              std::string* error = nullptr);
    std::vector<MacroTemplate> templates() const;
    bool add_preset(Preset preset, std::string* error = nullptr);
    bool apply_preset(std::string_view preset_id, bool replace,
                      std::string* error = nullptr);
    std::vector<Preset> presets() const;
    Profile export_profile(std::string id, std::string name) const;
    bool import_profile(const Profile& profile, bool replace,
                        std::string* error = nullptr);
    bool import_profile_policy(const Profile& profile, ImportPolicy policy,
                               ImportResult* result = nullptr,
                               std::string* error = nullptr);
    // Depth operations (locked-safe; explicit unlock reaches locked).
    bool set_locked(std::string_view id, bool value,
                    std::string* error = nullptr);
    bool set_favorite(std::string_view id, bool value,
                      std::string* error = nullptr);
    bool set_note(std::string_view id, std::string note,
                  std::string* error = nullptr);
    bool set_enabled(std::string_view id, bool value,
                     std::string* error = nullptr);
    bool move(std::string_view id, std::size_t new_index,
              std::string* error = nullptr);
    bool rename_id(std::string_view id, std::string new_id,
                   std::string* error = nullptr);
    std::optional<Macro> duplicate(std::string_view id, std::string new_id,
                                   std::string* error = nullptr);
    // op: delete|add-tag|remove-tag|prefix-name|favorite|lock|enable
    BatchResult batch(const std::vector<std::string>& ids,
                      std::string_view op, std::string_view value_text,
                      int value_int, std::string* error = nullptr);
    MacroStats stats() const;
    std::size_t favorite_tag_hits(const std::vector<std::string>& tags) const;
    std::optional<std::string> report(int format,
                                      std::string* error = nullptr) const;
private:
    std::map<std::string, Macro, std::less<>> macros_;
    std::vector<std::string> order_;
    std::map<std::string, MacroTemplate, std::less<>> templates_;
    std::map<std::string, Preset, std::less<>> presets_;
};

// AI hooks: deterministic virtual macro from purpose keyword
// (blackout/house/flash/strobe/fade/chase/default), scored purpose +
// favorite-tag overlap + trigger fit; teach-rejected signatures
// excluded, variant shifts. Apply = Registry::add validated undoable
// at bridge; macros never executed, output blocked, TX OFF.
struct MacroRequest {
    std::string purpose;
    std::vector<std::string> tags;
    int trigger_count{2};  // 0..4
    bool enabled{true};
};
struct MacroProposal {
    bool valid{};
    Macro macro;
    int score{};
    std::string rationale;
    std::string explain;
};
struct TeachFeedback {
    std::size_t accepted{};
    std::size_t rejected{};
    std::size_t edited{};
    std::vector<std::string> rejected_signatures;
};
std::string macro_signature(const Macro& macro);
MacroProposal propose_macro(const Registry& registry,
                            const MacroRequest& request,
                            const TeachFeedback& teach = {});
std::string preview_macro(const Registry& registry, const Macro& macro);

} // namespace lumen::macrodata

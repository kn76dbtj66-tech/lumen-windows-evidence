#pragma once
// LUMEN filter-cue & per-attribute timing depth (S08.01, CP420):
// separate registry of cue timing entries (list/cue/part, fade
// in/out, delay, follow, per-attribute class+delay+fade, scope,
// source, block/Mirror) + timing templates. Audit CP330-361: cuedata
// (lists/cues/presets/templates/search), cueedit (editor/history/
// resolved timing) and cueguard (safety evaluation) already exist;
// this closes the missing depth layer (lock/favorite/note/order/
// batch/report/import-policy/user templates/AI/persistence panel).
// Locked entries refuse edit/remove/move/rename/note/favorite/
// batch/import-replace/apply-template (explicit unlock reaches
// them). Registry data only: never touches ShowEngine (Luna),
// never plays a cue, physical output blocked, TX OFF. Applying a
// timing to the live show is a separate explicit staged intent.
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::seldepth {
// mode: 0 original,1 fan,2 wing,3 shuffle,4 reverse,5 odd-even,
// 6 centre-out,7 edges-in,8 step-interleave,9 grid.
// filter: 0 all,1 odd,2 even. centre: 0 start,1 centre,2 end,
// 3 alternate. scope: 0 selection-only,1 selection+order,
// 2 preview-only. source: 0 manual,1 selgrid,2 progtools,3 ai,
// 4 import. seed 0 = shuffle off (selgrid semantics).
struct SelTransform {
    std::string id; std::string name;
    int mode = 0; int filter = 0; int seed = 0;
    int step = 1; int blocks = 1;
    int wings = 1; int groups = 0;
    int centre = 1; int offset = 0; int repeat = 1;
    int scope = 0; int source = 0;
    bool invert{}; bool mirror{};
    std::vector<std::string> tags;
    bool locked{}; bool favorite{}; std::string note{};
    bool operator==(const SelTransform&) const = default;
};
struct TransformTemplate {
    std::string id; std::string name;
    int mode = 0; int filter = 0; int seed = 0;
    int step = 1; int blocks = 1;
    int wings = 1; int groups = 0;
    int centre = 1; int offset = 0; int repeat = 1;
    int scope = 0; int source = 0;
    bool invert{}; bool mirror{};
    std::vector<std::string> tags;
    bool operator==(const TransformTemplate&) const = default;
};
enum class Sort { id, name, mode, registry, favorite, step };
struct Filter {
    std::string text; int mode = -1; std::string tag;
    bool favorites_only{}; bool locked_only{};
};
enum class ImportPolicy { Reject, SkipExisting, ReplaceUnlocked, RenameIncoming };
struct ImportResult { std::size_t added{}; std::size_t replaced{};
    std::size_t renamed{}; std::size_t skipped{}; bool valid{}; };
struct BatchResult { std::size_t changed{}; std::size_t locked{};
    std::size_t missing{}; std::size_t skipped{}; bool valid{}; };
struct Stats { std::size_t entries{}; std::size_t templates{};
    std::size_t locked{}; std::size_t favorites{}; std::size_t modes{};
    std::size_t issue_count{}; std::vector<std::string> diagnostics; };
class Registry {
public:
    bool put(SelTransform value, std::string* error = nullptr);
    std::optional<SelTransform> find(std::string_view id) const;
    bool erase(std::string_view id, std::string* error = nullptr);
    bool put_template(TransformTemplate value, std::string* error = nullptr);
    std::optional<TransformTemplate> find_template(std::string_view id) const;
    bool erase_template(std::string_view id, std::string* error = nullptr);
    bool apply_template(std::string_view entry_id,
                        std::string_view template_id,
                        std::string* error = nullptr);
    bool add_template_from(std::string template_id, std::string name,
                           std::string_view entry_id,
                           std::string* error = nullptr);
    bool rename_template(std::string_view template_id, std::string new_name,
                         std::string* error = nullptr);
    bool instantiate_template(std::string_view template_id,
                              std::string entry_id, std::string name,
                              int mode, int seed, int filter,
                              SelTransform* created = nullptr,
                              std::string* error = nullptr);
    std::vector<SelTransform> search(const Filter& filter,
                                  Sort sort = Sort::id,
                                  bool ascending = true) const;
    std::size_t count() const noexcept { return items_.size(); }
    std::size_t template_count() const noexcept { return templates_.size(); }
    std::vector<SelTransform> entries() const;  // registry (drag) order
    std::vector<std::string> registry_order() const { return order_; }
    std::vector<TransformTemplate> templates() const;
    bool set_locked(std::string_view id, bool value, std::string* error = nullptr);
    bool set_favorite(std::string_view id, bool value, std::string* error = nullptr);
    bool set_note(std::string_view id, std::string note, std::string* error = nullptr);
    bool move(std::string_view id, std::size_t new_index, std::string* error = nullptr);
    bool rename_id(std::string_view id, std::string new_id, std::string* error = nullptr);
    // Duplicate is an unlocked copy; shuffle copies advance to
    // the next seed not used by the same mode (seed 0 -> 1).
    std::optional<SelTransform> duplicate(std::string_view id, std::string new_id,
                                       std::string* error = nullptr);
    // op: delete|add-tag|remove-tag|prefix-name|favorite|lock|
    //     set-mode|set-step|shift-seed|set-scope|set-wings
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view value_text, int value_int,
                      std::string* error = nullptr);
    Stats stats() const;
    std::size_t favorite_tag_hits(const std::vector<std::string>& tags) const;
    std::optional<std::string> report(int format, std::string* error = nullptr) const;
    // Codec /2 carries locked/favorite/note + registry order;
    // /1 payloads decode with default meta. Import merges
    // atomically; locked entries never replaced; identical
    // mode+seed+filter signatures are diagnostics, not silent.
    std::string export_data() const;
    bool import_data(std::string_view encoded, std::string* error = nullptr);
    bool import_policy(std::string_view encoded, ImportPolicy policy,
                       ImportResult* result = nullptr,
                       std::string* error = nullptr);
    static std::string encode_entry(const SelTransform& value);
    static std::optional<SelTransform> decode_entry(
        std::string_view encoded, std::string* error = nullptr);
    static bool validate(const SelTransform& value, std::string* error);
private:
    std::map<std::string, SelTransform, std::less<>> items_;
    std::map<std::string, TransformTemplate, std::less<>> templates_;
    std::vector<std::string> order_;
};
// AI hooks 6/6: read = registry state via C API; suggest =
// propose deterministic transform by purpose (original/fan/
// wing/shuffle/reverse/chase/symmetric/centre/edges/party/
// custom), scored purpose + favorite-tag overlap + energy fit;
// preview = validate/duplicate-id/duplicate-name/signature-
// collision/shuffle-without-seed/envelope verdict; apply =
// validated undoable insert at bridge (live selection apply is
// a separate staged intent, output blocked); teach accept/
// reject/edit (rejected signatures excluded, variant shifts
// seed); explain = inputs + score + safety envelope. Seed/step
// bounded, no attribute values written, TX OFF.
struct Request { std::string purpose; std::vector<std::string> tags;
    int energy = 50; bool favorite{}; };
struct Proposal { bool valid{}; SelTransform entry; int score{};
    std::string rationale; std::string explain; };
struct TeachFeedback { std::size_t accepted{}; std::size_t rejected{};
    std::size_t edited{}; std::vector<std::string> rejected_signatures; };
std::string signature(const SelTransform& value);
Proposal propose(const Registry& registry, const Request& request,
                 const TeachFeedback& teach = {});
std::string preview(const Registry& registry, const SelTransform& value);
} // namespace lumen::seldepth

#pragma once
// LUMEN executor assignment & page-bank depth (S13.01, CP411):
// separate registry of executor assignments (page/slot/sequence/
// priority/fader/button/fixed/kill-protect/exclusive-group, mirroring
// playback2::ExecutorConfig) + page-bank templates. Locked entries
// refuse edit/remove/move/rename/note/favorite/batch/import-replace/
// apply-template (explicit unlock reaches them). Registry data only:
// it never touches ShowEngine/ExecutorOutput (Luna active there),
// never starts playback, physical output blocked, TX OFF. Applying
// an assignment to the live engine is a separate explicit intent
// outside this registry.
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::engine::execdepth {
struct Assignment {
    std::string id; std::string name;
    int page = 1; int slot = 1; int sequence_id = 0;
    int priority = 0; int fader_mode = 0; int button_mode = 0;
    bool fixed{}; bool kill_protect{}; int exclusive_group = 0;
    std::vector<std::string> tags;
    bool locked{}; bool favorite{}; std::string note{};
    bool operator==(const Assignment&) const = default;
};
struct BankTemplate {
    std::string id; std::string name;
    int sequence_id = 0; int priority = 0;
    int fader_mode = 0; int button_mode = 0;
    bool fixed{}; bool kill_protect{}; int exclusive_group = 0;
    std::vector<std::string> tags;
    bool operator==(const BankTemplate&) const = default;
};
enum class Sort { id, name, page_slot, registry, favorite, priority };
struct Filter {
    std::string text; int page = -1; std::string tag;
    bool favorites_only{}; bool locked_only{};
};
enum class ImportPolicy { Reject, SkipExisting, ReplaceUnlocked, RenameIncoming };
struct ImportResult { std::size_t added{}; std::size_t replaced{};
    std::size_t renamed{}; std::size_t skipped{}; bool valid{}; };
struct BatchResult { std::size_t changed{}; std::size_t locked{};
    std::size_t missing{}; std::size_t skipped{}; bool valid{}; };
struct Stats { std::size_t assignments{}; std::size_t templates{};
    std::size_t locked{}; std::size_t favorites{}; std::size_t pages{};
    std::size_t issue_count{}; std::vector<std::string> diagnostics; };
class Registry {
public:
    bool put(Assignment value, std::string* error = nullptr);
    std::optional<Assignment> find(std::string_view id) const;
    bool erase(std::string_view id, std::string* error = nullptr);
    bool put_template(BankTemplate value, std::string* error = nullptr);
    std::optional<BankTemplate> find_template(std::string_view id) const;
    bool erase_template(std::string_view id, std::string* error = nullptr);
    bool apply_template(std::string_view assignment_id,
                        std::string_view template_id,
                        std::string* error = nullptr);
    bool add_template_from(std::string template_id, std::string name,
                           std::string_view assignment_id,
                           std::string* error = nullptr);
    bool rename_template(std::string_view template_id, std::string new_name,
                         std::string* error = nullptr);
    // Instantiate on an explicit page/slot (bank placement intent).
    bool instantiate_template(std::string_view template_id,
                              std::string assignment_id, std::string name,
                              int page, int slot,
                              Assignment* created = nullptr,
                              std::string* error = nullptr);
    std::vector<Assignment> search(const Filter& filter,
                                   Sort sort = Sort::id,
                                   bool ascending = true) const;
    std::size_t count() const noexcept { return items_.size(); }
    std::size_t template_count() const noexcept { return templates_.size(); }
    std::vector<Assignment> assignments() const;  // registry (drag) order
    std::vector<std::string> registry_order() const { return order_; }
    std::vector<BankTemplate> templates() const;
    bool set_locked(std::string_view id, bool value, std::string* error = nullptr);
    bool set_favorite(std::string_view id, bool value, std::string* error = nullptr);
    bool set_note(std::string_view id, std::string note, std::string* error = nullptr);
    bool move(std::string_view id, std::size_t new_index, std::string* error = nullptr);
    bool rename_id(std::string_view id, std::string new_id, std::string* error = nullptr);
    // Duplicate lands on the next free slot of the same page (or
    // first slot of next page); unlocked copy.
    std::optional<Assignment> duplicate(std::string_view id, std::string new_id,
                                        std::string* error = nullptr);
    // op: delete|add-tag|remove-tag|prefix-name|favorite|lock|
    //     set-priority|shift-page (value_int = delta -63..63)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view value_text, int value_int,
                      std::string* error = nullptr);
    Stats stats() const;
    std::size_t favorite_tag_hits(const std::vector<std::string>& tags) const;
    std::optional<std::string> report(int format, std::string* error = nullptr) const;
    // Codec /2 carries locked/favorite/note + registry order;
    // /1 payloads decode with default meta. Import merges
    // atomically; locked entries never replaced; page/slot
    // collisions with different ids are diagnostics, not silent.
    std::string export_data() const;
    bool import_data(std::string_view encoded, std::string* error = nullptr);
    bool import_policy(std::string_view encoded, ImportPolicy policy,
                       ImportResult* result = nullptr,
                       std::string* error = nullptr);
    static std::string encode_assignment(const Assignment& value);
    static std::optional<Assignment> decode_assignment(
        std::string_view encoded, std::string* error = nullptr);
    static bool validate(const Assignment& value, std::string* error);
private:
    std::map<std::string, Assignment, std::less<>> items_;
    std::map<std::string, BankTemplate, std::less<>> templates_;
    std::vector<std::string> order_;
};
// AI hooks 6/6: read = registry state via C API; suggest = propose
// deterministic assignment by purpose (main/chase/fx/wash/beam/
// house/inhibit/custom) on first free page/slot, scored purpose +
// favorite-tag overlap + energy/priority fit; preview = validate/
// duplicate-id/duplicate-name/page-slot-collision/envelope verdict;
// apply = validated undoable insert at bridge (live-engine apply is
// a separate explicit intent, output blocked); teach accept/reject/
// edit (rejected signatures excluded, variant shifts page/slot);
// explain = inputs + score + safety envelope. Priority capped to
// normal..high (never swap/super), TX OFF.
struct Request { std::string purpose; std::vector<std::string> tags;
    int energy = 50; bool favorite{}; };
struct Proposal { bool valid{}; Assignment assignment; int score{};
    std::string rationale; std::string explain; };
struct TeachFeedback { std::size_t accepted{}; std::size_t rejected{};
    std::size_t edited{}; std::vector<std::string> rejected_signatures; };
std::string signature(const Assignment& value);
Proposal propose(const Registry& registry, const Request& request,
                 const TeachFeedback& teach = {});
std::string preview(const Registry& registry, const Assignment& value);
} // namespace lumen::engine::execdepth

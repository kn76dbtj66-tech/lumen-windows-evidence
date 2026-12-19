#pragma once
// LUMEN part-cue & per-attribute timing depth (S12.01, CP417):
// separate registry of cue timing entries (list/cue/part, fade
// in/out, delay, follow, per-attribute class+delay+fade, tracking,
// trigger, block/MIB) + timing templates. Audit CP330-361: cuedata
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
namespace lumen::cuedepth {
// attr_class: 0 all,1 intensity,2 color,3 position,4 beam,
// 5 focus,6 control,7 custom. tracking: 0 tracking,1 cue-only,
// 2 block. trigger: 0 GO,1 follow,2 hang,3 timecode,4 audio.
// cue_x100: cue number x100 (150 = cue 1.50). follow_ms -1 = none.
struct CueTiming {
    std::string id; std::string name;
    int list_no = 1; int part = 0; int cue_x100 = 100;
    int fade_in_ms = 3000; int fade_out_ms = 3000;
    int delay_ms = 0; int follow_ms = -1;
    int attr_class = 0; int attr_delay_ms = 0; int attr_fade_ms = 0;
    int tracking = 0; int trigger = 0;
    bool block_cue{}; bool mib{};
    std::vector<std::string> tags;
    bool locked{}; bool favorite{}; std::string note{};
    bool operator==(const CueTiming&) const = default;
};
struct TimingTemplate {
    std::string id; std::string name;
    int fade_in_ms = 3000; int fade_out_ms = 3000;
    int delay_ms = 0; int follow_ms = -1;
    int attr_class = 0; int attr_delay_ms = 0; int attr_fade_ms = 0;
    int tracking = 0; int trigger = 0;
    bool block_cue{}; bool mib{};
    std::vector<std::string> tags;
    bool operator==(const TimingTemplate&) const = default;
};
enum class Sort { id, name, cue, registry, favorite, fade };
struct Filter {
    std::string text; int list_no = -1; std::string tag;
    bool favorites_only{}; bool locked_only{};
};
enum class ImportPolicy { Reject, SkipExisting, ReplaceUnlocked, RenameIncoming };
struct ImportResult { std::size_t added{}; std::size_t replaced{};
    std::size_t renamed{}; std::size_t skipped{}; bool valid{}; };
struct BatchResult { std::size_t changed{}; std::size_t locked{};
    std::size_t missing{}; std::size_t skipped{}; bool valid{}; };
struct Stats { std::size_t entries{}; std::size_t templates{};
    std::size_t locked{}; std::size_t favorites{}; std::size_t lists{};
    std::size_t issue_count{}; std::vector<std::string> diagnostics; };
class Registry {
public:
    bool put(CueTiming value, std::string* error = nullptr);
    std::optional<CueTiming> find(std::string_view id) const;
    bool erase(std::string_view id, std::string* error = nullptr);
    bool put_template(TimingTemplate value, std::string* error = nullptr);
    std::optional<TimingTemplate> find_template(std::string_view id) const;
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
                              int list_no, int cue_x100, int part,
                              CueTiming* created = nullptr,
                              std::string* error = nullptr);
    std::vector<CueTiming> search(const Filter& filter,
                                  Sort sort = Sort::id,
                                  bool ascending = true) const;
    std::size_t count() const noexcept { return items_.size(); }
    std::size_t template_count() const noexcept { return templates_.size(); }
    std::vector<CueTiming> entries() const;  // registry (drag) order
    std::vector<std::string> registry_order() const { return order_; }
    std::vector<TimingTemplate> templates() const;
    bool set_locked(std::string_view id, bool value, std::string* error = nullptr);
    bool set_favorite(std::string_view id, bool value, std::string* error = nullptr);
    bool set_note(std::string_view id, std::string note, std::string* error = nullptr);
    bool move(std::string_view id, std::size_t new_index, std::string* error = nullptr);
    bool rename_id(std::string_view id, std::string new_id, std::string* error = nullptr);
    // Duplicate lands on the next free part of the same list+cue
    // (then next whole cue, part 0); unlocked copy.
    std::optional<CueTiming> duplicate(std::string_view id, std::string new_id,
                                       std::string* error = nullptr);
    // op: delete|add-tag|remove-tag|prefix-name|favorite|lock|
    //     set-fade-in|shift-list|set-tracking
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view value_text, int value_int,
                      std::string* error = nullptr);
    Stats stats() const;
    std::size_t favorite_tag_hits(const std::vector<std::string>& tags) const;
    std::optional<std::string> report(int format, std::string* error = nullptr) const;
    // Codec /2 carries locked/favorite/note + registry order;
    // /1 payloads decode with default meta. Import merges
    // atomically; locked entries never replaced; cue/part
    // collisions with different ids are diagnostics, not silent.
    std::string export_data() const;
    bool import_data(std::string_view encoded, std::string* error = nullptr);
    bool import_policy(std::string_view encoded, ImportPolicy policy,
                       ImportResult* result = nullptr,
                       std::string* error = nullptr);
    static std::string encode_entry(const CueTiming& value);
    static std::optional<CueTiming> decode_entry(
        std::string_view encoded, std::string* error = nullptr);
    static bool validate(const CueTiming& value, std::string* error);
private:
    std::map<std::string, CueTiming, std::less<>> items_;
    std::map<std::string, TimingTemplate, std::less<>> templates_;
    std::vector<std::string> order_;
};
// AI hooks 6/6: read = registry state via C API; suggest = propose
// deterministic cue timing by purpose (blackout/opening/crossfade/
// follow/part/mib/house/party/custom) on next free cue/part,
// scored purpose + favorite-tag overlap + energy/fade fit;
// preview = validate/duplicate-id/duplicate-name/cue-part-
// collision/part-without-base/envelope verdict; apply = validated
// undoable insert at bridge (live apply is a separate staged
// intent, output blocked); teach accept/reject/edit (rejected
// signatures excluded, variant shifts cue); explain = inputs +
// score + safety envelope. Fade capped, no strobe timing, TX OFF.
struct Request { std::string purpose; std::vector<std::string> tags;
    int energy = 50; bool favorite{}; };
struct Proposal { bool valid{}; CueTiming entry; int score{};
    std::string rationale; std::string explain; };
struct TeachFeedback { std::size_t accepted{}; std::size_t rejected{};
    std::size_t edited{}; std::vector<std::string> rejected_signatures; };
std::string signature(const CueTiming& value);
Proposal propose(const Registry& registry, const Request& request,
                 const TeachFeedback& teach = {});
std::string preview(const Registry& registry, const CueTiming& value);
} // namespace lumen::cuedepth

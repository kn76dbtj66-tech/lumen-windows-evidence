#pragma once
// LUMEN fx2 effect-editor depth (S14.01, CP410): preset/template
// library for the phaser editor. Locked presets refuse edit/remove/
// move/rename/note/favorite/batch/import-replace/apply-template
// (explicit unlock reaches them), favorites filter/sort, note is an
// operator annotation. Presets are editor data only: loading one
// creates a draft in the editor, physical output stays blocked,
// TX OFF. Wave kinds mirror lumen::fx2::WaveKind (0..7).
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::fx2::fxedit {
struct Preset {
    std::string id; std::string name;
    int wave = 0; double speed_hz = 0.5; double size = 1.0;
    double spread = 1.0; double low = 0.0; double high = 1.0;
    std::vector<std::string> tags;
    bool locked{}; bool favorite{}; std::string note{};
    bool operator==(const Preset&) const = default;
};
struct PresetTemplate {
    std::string id; std::string name;
    int wave = 0; double speed_hz = 0.5; double size = 1.0;
    double spread = 1.0; double low = 0.0; double high = 1.0;
    std::vector<std::string> tags;
    bool operator==(const PresetTemplate&) const = default;
};
enum class PresetSort { id, name, speed, registry, favorite, wave };
struct PresetFilter {
    std::string text; int wave = -1; std::string tag;
    bool favorites_only{}; bool locked_only{};
};
enum class ImportPolicy { Reject, SkipExisting, ReplaceUnlocked, RenameIncoming };
struct ImportResult { std::size_t added{}; std::size_t replaced{};
    std::size_t renamed{}; std::size_t skipped{}; bool valid{}; };
struct BatchResult { std::size_t changed{}; std::size_t locked{};
    std::size_t missing{}; std::size_t skipped{}; bool valid{}; };
struct LibraryStats { std::size_t presets{}; std::size_t templates{};
    std::size_t locked{}; std::size_t favorites{};
    std::size_t issue_count{}; std::vector<std::string> diagnostics; };
class Library {
public:
    bool put_preset(Preset preset, std::string* error = nullptr);
    std::optional<Preset> find_preset(std::string_view id) const;
    bool erase_preset(std::string_view id, std::string* error = nullptr);
    bool put_template(PresetTemplate value, std::string* error = nullptr);
    std::optional<PresetTemplate> find_template(std::string_view id) const;
    bool erase_template(std::string_view id, std::string* error = nullptr);
    bool apply_template(std::string_view preset_id,
                        std::string_view template_id,
                        std::string* error = nullptr);
    bool add_template_from_preset(std::string template_id, std::string name,
                                  std::string_view preset_id,
                                  std::string* error = nullptr);
    bool rename_template(std::string_view template_id, std::string new_name,
                         std::string* error = nullptr);
    bool instantiate_template(std::string_view template_id,
                              std::string preset_id, std::string name,
                              Preset* created = nullptr,
                              std::string* error = nullptr);
    std::vector<Preset> search(const PresetFilter& filter,
                               PresetSort sort = PresetSort::id,
                               bool ascending = true) const;
    std::size_t preset_count() const noexcept { return presets_.size(); }
    std::size_t template_count() const noexcept { return templates_.size(); }
    std::vector<Preset> presets() const;  // registry (drag) order
    std::vector<std::string> registry_order() const { return order_; }
    std::vector<PresetTemplate> templates() const;
    bool set_locked(std::string_view id, bool value, std::string* error = nullptr);
    bool set_favorite(std::string_view id, bool value, std::string* error = nullptr);
    bool set_note(std::string_view id, std::string note, std::string* error = nullptr);
    bool move(std::string_view id, std::size_t new_index, std::string* error = nullptr);
    bool rename_id(std::string_view id, std::string new_id, std::string* error = nullptr);
    std::optional<Preset> duplicate(std::string_view id, std::string new_id,
                                    std::string* error = nullptr);
    // op: delete|add-tag|remove-tag|prefix-name|favorite|lock|
    //     set-wave|scale-speed (value_int = percent 10..400)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view value_text, int value_int,
                      std::string* error = nullptr);
    LibraryStats stats() const;
    std::size_t favorite_tag_hits(const std::vector<std::string>& tags) const;
    std::optional<std::string> report(int format, std::string* error = nullptr) const;
    // Codec /2 carries locked/favorite/note + registry order;
    // /1 payloads still decode with default meta. Import policy
    // merges atomically; locked presets are never replaced.
    std::string export_data() const;
    bool import_data(std::string_view encoded, std::string* error = nullptr);
    bool import_policy(std::string_view encoded, ImportPolicy policy,
                       ImportResult* result = nullptr,
                       std::string* error = nullptr);
    static std::string encode_preset(const Preset& preset);
    static std::optional<Preset> decode_preset(std::string_view encoded,
                                               std::string* error = nullptr);
    static bool validate_preset(const Preset& preset, std::string* error);
private:
    std::map<std::string, Preset, std::less<>> presets_;
    std::map<std::string, PresetTemplate, std::less<>> templates_;
    std::vector<std::string> order_;
};
// AI hooks 6/6: read = library state via C API; suggest = propose
// deterministic preset by purpose (chase/wave/pulse/sweep/color/
// calm/party/custom), scored purpose + favorite-tag overlap +
// energy fit; preview = validate/duplicate/envelope verdict;
// apply = validated undoable insert at bridge (draft load is a
// separate explicit editor intent); teach accept/reject/edit
// (rejected signatures excluded, variant shifts); explain =
// inputs + score + safety envelope. Speed is capped, square/
// pulse proposals stay under the strobe-warning envelope,
// physical output blocked, TX OFF.
struct PresetRequest { std::string purpose; std::vector<std::string> tags;
    int energy = 50; bool favorite{}; };
struct PresetProposal { bool valid{}; Preset preset; int score{};
    std::string rationale; std::string explain; };
struct TeachFeedback { std::size_t accepted{}; std::size_t rejected{};
    std::size_t edited{}; std::vector<std::string> rejected_signatures; };
std::string preset_signature(const Preset& preset);
PresetProposal propose_preset(const Library& library,
                              const PresetRequest& request,
                              const TeachFeedback& teach = {});
std::string preview_preset(const Library& library, const Preset& preset);
} // namespace lumen::fx2::fxedit

#ifndef LUMEN_PRESETDEPTH_HPP
#define LUMEN_PRESETDEPTH_HPP
// S11.01 depth (CP425): preset pool registry depth.
// Registry/metadata only, separate from ShowEngine (Luna): recall is
// a staged intent, never applied here; no DMX/network output (TX OFF).
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::presetdepth {
struct Preset {
    std::string id, name, pool{"All"}, attrs, note;  // attrs: csv DIMMER,PAN,..
    int slot{1}, page{1}, fixtures{0}, values{0};
    int fade_ms{1000}, delay_ms{0};
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Preset&) const = default;
};
struct Stats { int attr_count=0, total_ms=0; double coverage=0, density=0;
               bool empty=false; };
Stats stats(const Preset& p);
bool validate(const Preset& p, std::string* err=nullptr);
struct BatchResult { int changed=0, skipped_locked=0, missing=0; };
struct Proposal { Preset preset; double score=0; std::string purpose, rationale; };
class Registry {
public:
    Registry();
    const std::vector<Preset>& presets() const { return presets_; }
    const std::vector<Preset>& templates() const { return templates_; }
    const Preset* find(std::string_view id) const;
    bool upsert(Preset p, std::string* err=nullptr);
    bool remove(std::string_view id, std::string* err=nullptr);
    bool duplicate(std::string_view id, std::string new_id, std::string* err=nullptr);
    bool rename(std::string_view id, std::string name, std::string* err=nullptr);
    bool move(std::string_view id, int delta, std::string* err=nullptr);
    bool set_locked(std::string_view id, bool v, std::string* err=nullptr);
    bool set_favorite(std::string_view id, bool v, std::string* err=nullptr);
    bool set_note(std::string_view id, std::string note, std::string* err=nullptr);
    // op: delete|favorite|unfavorite|lock|unlock|add-tag|remove-tag|
    //     prefix-name|fade|delay|slot (num = delta for last three)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Preset> search(std::string_view text, int sort_idx, bool desc,
                               std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-PRESET-2
    std::string snapshot() const;
    bool decode(std::string_view data, std::string* err=nullptr);
    bool import_policy(std::string_view data, int policy, std::string* err=nullptr,
                       BatchResult* counts=nullptr);
    bool add_template_from(std::string_view pid, std::string tid,
                           std::string name, std::string* err=nullptr);
    bool rename_template(std::string_view tid, std::string name, std::string* err=nullptr);
    bool remove_template(std::string_view tid, std::string* err=nullptr);
    bool instantiate_template(std::string_view tid, std::string id,
                              std::string name, std::string* err=nullptr);
    bool save_search(std::string name, std::string query, std::string* err=nullptr);
    std::optional<std::string> saved_search(std::string_view name) const;
    bool delete_saved_search(std::string_view name);
    std::vector<std::string> saved_search_names() const;
    std::string ai_read() const;
    std::optional<Proposal> propose(std::string_view purpose, std::string_view tags,
                                    bool fav_only, int energy, std::string* err=nullptr) const;
    std::string preview(const Proposal& p) const;
    bool apply_proposal(const Proposal& p, std::string* err=nullptr);
    bool teach(std::string_view verdict, const Proposal& p, std::string* err=nullptr);
    std::string explain(const Proposal& p) const;
    bool stage_intent(std::string_view id, std::string* err=nullptr);  // recall intent only
    std::string staged_intent() const { return staged_; }
    bool request_output(bool on, std::string* err=nullptr) const;  // ON refused
    std::string state_json(std::string_view text, int sort_idx, bool desc,
                           std::string_view tag, bool fav, bool locked) const;
private:
    std::vector<Preset> presets_, templates_;
    std::vector<std::pair<std::string,std::string>> saved_;
    std::vector<std::string> teach_excluded_, audit_;
    std::string staged_;
    Preset* find_mut(std::string_view id);
    void log(std::string s) { audit_.push_back(std::move(s)); }
};
} // namespace lumen::presetdepth
#endif

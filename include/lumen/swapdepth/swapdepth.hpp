#ifndef LUMEN_SWAPDEPTH_HPP
#define LUMEN_SWAPDEPTH_HPP
// S07.04 depth: re-patch / fixture swap with cue remapping registry.
 // Derived fit/overflow/conflict reuse lumen::patch3 (permutation,
 // exchange, group swap, rig exchange previews on the two slots).
 // Registry/model only, separate from ShowEngine: stage is a validated
 // intent, never applied here; no DMX/network output (TX OFF).
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::swapdepth {
struct Profile {
    std::string id, name, kind{"swap"}, cue{"remap"}, note;
    // kind: swap|exchange|rotate|group|rig (patch3 operation)
    // cue: keep|remap|clone|strip|follow (cue/preset/group/fx ref policy)
    int src_id=1;             // 1..99999 source fixture id
    int dst_id=2;             // 1..99999 destination fixture id (!= src)
    int src_universe=1;       // 1..64
    int src_address=1;        // 1..512 DMX start address
    int dst_universe=1;       // 1..64
    int dst_address=25;       // 1..512
    int src_footprint=24;     // 1..512 DMX slots
    int dst_footprint=24;     // 1..512 DMX slots
    int cue_refs=0;           // 0..100000 cue references to remap
    int preset_refs=0;        // 0..100000 preset/palette references
    int group_refs=0;         // 0..100000 group memberships
    int fx_refs=0;            // 0..100000 effect references
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, overflow=false, conflict=false, unmatched=false;
    double src_end=0, dst_end=0, slot_delta=0;
    double remap_refs=0, total_refs=0, fit_ratio=0;
    double src_slots=0, dst_slots=0, refs_per_cue=0;
    double fit_frac=1, overlap_frac=0, confidence=1;
    int warnings=0, score=0; std::string grade;  // A..F deterministic
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
struct BatchResult { int changed=0, skipped_locked=0, missing=0; };
struct Proposal { Profile profile; double score=0; std::string purpose, rationale; };
class Registry {
public:
    Registry();
    const std::vector<Profile>& profiles() const { return profiles_; }
    const std::vector<Profile>& templates() const { return templates_; }
    const Profile* find(std::string_view id) const;
    bool upsert(Profile x, std::string* err=nullptr);
    bool remove(std::string_view id, std::string* err=nullptr);
    bool duplicate(std::string_view id, std::string new_id, std::string* err=nullptr);
    bool rename(std::string_view id, std::string name, std::string* err=nullptr);
    bool move(std::string_view id, int delta, std::string* err=nullptr);
    bool set_locked(std::string_view id, bool v, std::string* err=nullptr);
    bool set_favorite(std::string_view id, bool v, std::string* err=nullptr);
    bool set_note(std::string_view id, std::string note, std::string* err=nullptr);
    // op: delete|favorite|unfavorite|lock|unlock|add-tag|remove-tag|
    //     prefix-name|src-id|dst-id|src-universe|src-address|dst-universe|
    //     dst-footprint|cue-refs|preset-refs|group-refs
    //     (num delta) | kind|cue (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-SWAP-2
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
    bool stage_intent(std::string_view id, std::string* err=nullptr);  // intent only
    std::string staged_intent() const { return staged_; }
    bool request_output(bool on, std::string* err=nullptr) const;  // ON refused
    std::string state_json(std::string_view text, int sort_idx, bool desc,
                           std::string_view tag, bool fav, bool locked) const;
private:
    std::vector<Profile> profiles_, templates_;
    std::vector<std::pair<std::string,std::string>> saved_;
    std::vector<std::string> teach_excluded_, audit_;
    std::string staged_;
    Profile* find_mut(std::string_view id);
    void log(std::string s) { audit_.push_back(std::move(s)); }
};
} // namespace lumen::swapdepth
#endif

#ifndef LUMEN_CHANDEPTH_HPP
#define LUMEN_CHANDEPTH_HPP
// S06.01 depth: Fixture Studio channel-function editor registry.
// Each profile is one attribute's named value ranges (label, [lo,hi)
// in milli 0..1000, optional snap target) for a fixture type/channel.
// Derived coverage/gaps/overlap/label-at-probe/snap/step reuse
// lumen::prog10 FunctionBook (candidate chunk1: prog10 native idx486
// in expanded MODULES_ALL, DEPS_chandepth=prog10 at sync).
// Registry/model only, separate from ShowEngine/fixture library:
// stage is a validated intent, never applied here; no DMX/network
// output (TX OFF).
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::chandepth {
struct Fn {
    std::string label;        // unique per profile, case-insensitive
    int lo = 0;               // 0..999 milli, lo < hi
    int hi = 1000;            // 1..1000 milli, [lo,hi), top inclusive
    int snap = -1;            // -1 = range centre, else lo..hi milli
    std::string notes;
    bool operator==(const Fn&) const = default;
};
struct Profile {
    std::string id, name, kind{"shutter"}, snap{"centre"}, note;
    // kind: shutter|strobe|gobo|prism|iris|color|custom
    // snap: centre|low-edge|high-edge|nearest-edge|keep-if-inside
    //       (prog10 SnapMode names)
    std::string attribute{"shutter"};   // normalised by prog10 rules
    std::string fixture_type{"generic"};
    int channel = 1;          // 1..512 channel offset in personality
    int bit_depth = 8;        // 8|16
    int probe = 500;          // 0..1000 milli preview value
    int fixture_refs = 0;     // 0..100000 fixtures using this set
    int cue_refs = 0;         // 0..100000 cue references
    int preset_refs = 0;      // 0..100000 preset/palette references
    std::vector<Fn> functions;  // 1..64 ranges
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid = false, overlap = false, gap = false;
    double coverage = 0, gap_total = 0, fn_count = 0, gap_count = 0;
    double min_width = 0, max_width = 0, mean_width = 0;
    double snap_value = -1, step_next = -1, step_prev = -1;
    double total_refs = 0, confidence = 1;
    std::string probe_label;  // "" when probe falls in a gap
    int warnings = 0, score = 0; std::string grade;  // A..F
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err = nullptr);
// "label:lo-hi[@snap][#notes];..." editor/pipe encoding (milli).
std::string functions_text(const Profile& x);
bool parse_functions(std::string_view text, std::vector<Fn>& out,
                     std::string* err = nullptr);
struct BatchResult { int changed = 0, skipped_locked = 0, missing = 0; };
struct Proposal { Profile profile; double score = 0;
                  std::string purpose, rationale; };
class Registry {
public:
    Registry();
    const std::vector<Profile>& profiles() const { return profiles_; }
    const std::vector<Profile>& templates() const { return templates_; }
    const Profile* find(std::string_view id) const;
    bool upsert(Profile x, std::string* err = nullptr);
    bool remove(std::string_view id, std::string* err = nullptr);
    bool duplicate(std::string_view id, std::string new_id,
                   std::string* err = nullptr);
    bool rename(std::string_view id, std::string name,
                std::string* err = nullptr);
    bool move(std::string_view id, int delta, std::string* err = nullptr);
    bool set_locked(std::string_view id, bool v, std::string* err = nullptr);
    bool set_favorite(std::string_view id, bool v,
                      std::string* err = nullptr);
    bool set_note(std::string_view id, std::string note,
                  std::string* err = nullptr);
    // op: delete|favorite|unfavorite|lock|unlock|add-tag|remove-tag|
    //     prefix-name|channel|probe|fixture-refs|cue-refs|preset-refs
    //     (num delta) | kind|snap|bit-depth (arg)
    BatchResult batch(const std::vector<std::string>& ids,
                      std::string_view op, std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx,
                                bool desc, std::string_view tag,
                                bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-CHAN-2
    std::string snapshot() const;
    bool decode(std::string_view data, std::string* err = nullptr);
    bool import_policy(std::string_view data, int policy,
                       std::string* err = nullptr,
                       BatchResult* counts = nullptr);
    bool add_template_from(std::string_view pid, std::string tid,
                           std::string name, std::string* err = nullptr);
    bool rename_template(std::string_view tid, std::string name,
                         std::string* err = nullptr);
    bool remove_template(std::string_view tid, std::string* err = nullptr);
    bool instantiate_template(std::string_view tid, std::string id,
                              std::string name, std::string* err = nullptr);
    bool save_search(std::string name, std::string query,
                     std::string* err = nullptr);
    std::optional<std::string> saved_search(std::string_view name) const;
    bool delete_saved_search(std::string_view name);
    std::vector<std::string> saved_search_names() const;
    std::string ai_read() const;
    std::optional<Proposal> propose(std::string_view purpose,
                                    std::string_view tags, bool fav_only,
                                    int energy,
                                    std::string* err = nullptr) const;
    std::string preview(const Proposal& p) const;
    bool apply_proposal(const Proposal& p, std::string* err = nullptr);
    bool teach(std::string_view verdict, const Proposal& p,
               std::string* err = nullptr);
    std::string explain(const Proposal& p) const;
    bool stage_intent(std::string_view id, std::string* err = nullptr);
    std::string staged_intent() const { return staged_; }
    bool request_output(bool on, std::string* err = nullptr) const;
    std::string state_json(std::string_view text, int sort_idx, bool desc,
                           std::string_view tag, bool fav,
                           bool locked) const;
private:
    std::vector<Profile> profiles_, templates_;
    std::vector<std::pair<std::string, std::string>> saved_;
    std::vector<std::string> teach_excluded_, audit_;
    std::string staged_;
    Profile* find_mut(std::string_view id);
    void log(std::string s) { audit_.push_back(std::move(s)); }
};
} // namespace lumen::chandepth
#endif

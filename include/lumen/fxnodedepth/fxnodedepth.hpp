#ifndef LUMEN_FXNODEDEPTH_HPP
#define LUMEN_FXNODEDEPTH_HPP
// S15.01 depth: FX node-graph creator registry over fx5::node::Graph.
// Registry/model only, separate from ShowEngine (Luna): stage is a
// validated intent, never applied here; preview/render is a local
// 512-byte snapshot only, no DMX/network output (TX OFF).
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::fxnodedepth {
struct Profile {
    std::string id, name, purpose{"concert"}, note;
    // concert|theatre|club|broadcast|corporate|worship|custom
    std::string graph;        // fx5 LUMEN-FXGRAPH 1 text
    int fixtures=24;          // 1..1000 preview fixtures
    int base_address=1;       // 1..512 preview universe base
    int rate_x100=100;        // 1..2000 (0.01..20 Hz preview rate)
    int energy=60;            // 0..100
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    int nodes=0, edges=0, outputs=0, kinds=0, warnings=0, errors=0;
    int active_channels=0, score=0;
    double dimmer_mean=0, dimmer_min=0, dimmer_max=0;
    double pan_mean=0.5, tilt_mean=0.5, color_mean=0;
    bool valid=false, channel_overflow=false, duplicate_attr=false;
    std::string grade, driven, summary;  // driven: "dimmer,pan,..."
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
std::string demo_graph_text();  // fx5 demoGraph serialized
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
    //     prefix-name|fixtures|base|rate|energy (num delta) |
    //     purpose (arg=concert|theatre|club|broadcast|corporate|worship|custom)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-FXNODE-2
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
} // namespace lumen::fxnodedepth
#endif

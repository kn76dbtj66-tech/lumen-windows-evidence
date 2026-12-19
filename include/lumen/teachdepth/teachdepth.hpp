#ifndef LUMEN_TEACHDEPTH_HPP
#define LUMEN_TEACHDEPTH_HPP
// S29.02 depth: Teach mode registry (learn from operator
// corrections). Derived state parses the declared correction
// stream (kind:section:energy:warmth:saturation:intensity:
// movement:strobe:operator separated by ';', kind
// accept|reject|edit|rating|pair, values 0..100) into real
// lumen::teach PreferenceExamples and runs FeedbackCollector
// dedup, teach2 auditFeedback/sanitizeFeedback, OnlineLearner
// (or ContextualAdapters / frozen) prequential updates,
// selectQueries and decide() abstention. Registry/model only:
// corrections are declared/synthetic, no live show state is
// read, learned weights are never applied to Director or
// ShowEngine, safety caps are never loosened, TX OFF, stage
// is intent only.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::teachdepth {
struct Profile {
    std::string id, name, mode{"online"}, policy{"guarded"}, note;
    std::string stream;
    // mode: online|contextual|batch|frozen
    // policy: guarded|strict-quality|explore|locked-down
    int example_cap=64;             // 8..512 max declared corrections
    int memory_kb=2048;       // feedback memory cap (KB, snap set)
    int deadline_ms=12000;         // 0..30000 batch deadline (intent)
    int operators=4;                // 1..16 declared operators
    int contradiction_cap=2;         // 0..7 tolerated contradictions
    int context_cap=8;          // 1..64 section contexts (power of two)
    int query_budget=20;             // 1..60 active-query budget
    int source_count=3;            // 0..8 declared feedback sources
    int noise_pct=2;           // 0..80 declared label noise %
    int drift_pct=35;        // 0..100 declared taste-drift %
    int confidence_pct=85;        // 0..100 declared confidence %
    int consent_flag=1;           // 0|1 operator consent declared
    int feedback_present=1;        // 0|1 feedback collector declared
    int live_flag=1;         // 0|1 live learning declared (needs feedback)
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, degraded=false, awaiting_feedback=false;
    bool consent_blocked=false, mode_ok=false, safety_ok=false;
    bool abstain=false;
    std::string state, active, code;  // outcome; active=policy
    std::string decision, drift_state;
    int example_count=0, memory_used_kb=0, warnings=0, score=0;
    int budget_pct=0, load_pct=0, est_update_us=0, stream_bytes=0;
    int applied_count=0, query_picks=0, unique_sources=0;
    int unapplied_count=0, clean_count=0, quality_errors=0;
    int accuracy_pct=0, loss_x1000=0, weight_norm_x100=0;
    int parse_errors=0, contradictions=0; bool drift_alarm=false, caps_ok=false;
    std::string grade;  // A..F deterministic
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
    //     prefix-name|examplecap|deadline|operators|contradictioncap|contextcap|
    //     querybudget|sources|noise|drift|confidence (delta)|
    //     memorykb (snap)|mode|policy (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-TEACHDEPTH-2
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
} // namespace lumen::teachdepth
#endif

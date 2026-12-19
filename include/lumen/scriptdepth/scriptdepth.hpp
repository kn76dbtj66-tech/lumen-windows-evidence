#ifndef LUMEN_SCRIPTDEPTH_HPP
#define LUMEN_SCRIPTDEPTH_HPP
// S10.04 depth: sandboxed scripting API registry.
// Derived state runs the real lumen::scripting lexer/parser/runner
// on the declared source snippet under the profile caps: step
// budget, variable/intent/string/nesting caps, capability policy
// (demo-safe/intent-only/suggest-preview/locked-down; transmit,
// laser, file and network capabilities are never grantable).
// Sandbox only: intents are validated values, never applied here;
// no file/network/DMX output, no live show state read (TX OFF).
// Registry separate from ShowEngine: stage is intent only.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::scriptdepth {
struct Profile {
    std::string id, name, mode{"intent"}, capability_policy{"demo-safe"}, note;
    std::string source{"let level = 40; intent(\"level\", level);"};  // sandbox snippet <=8192 chars
    // mode: intent|suggest|preview|audit
    // capability_policy: demo-safe|intent-only|suggest-preview|locked-down
    int variable_cap=16;          // 1..64 max live variables
    int step_budget=1000;         // step budget (declared set)
    int source_limit_lines=30;    // 5..300 declared source line limit
    int nesting_max=2;            // 1..4 max repeat nesting depth
    int error_cap=3;              // 0..7 tolerated diagnostics
    int intent_cap=8;             // 1..64 max intents (power of two)
    int string_cap=16;            // 1..60 max string literal length
    int builtin_count=1;          // 0..8 declared builtin intent kinds
    int cpu_load_pct=2;           // 0..80 simulated host load %
    int complexity_pct=35;        // 0..100 declared complexity %
    int confidence_pct=85;        // 0..100 declared confidence %
    int permissions_flag=1;       // 0|1 permissions declared
    int runtime_present=1;        // 0|1 sandbox runtime present
    int deterministic_flag=1;     // 0|1 deterministic run declared (needs permissions)
    int output_enabled=0;      // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, degraded=false, awaiting_runtime=false;
    bool permission_blocked=false, run_ok=false, safety_ok=false;
    std::string state, active, code;  // run outcome; active=capability policy
    int intent_count=0, steps_used=0, warnings=0, score=0;
    int budget_pct=0, load_pct=0, run_latency_us=0, source_bytes=0;
    int variable_count=0, token_count=0, ast_nodes=0;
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
    //     prefix-name|variablecap|sourcelines|nesting|errorcap|intentcap|stringcap|
    //     builtins|cpuload|complexity|confidence (delta)|stepbudget (snap)|
    //     mode|capability (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-SCRIPTDEPTH-2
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
} // namespace lumen::scriptdepth
#endif

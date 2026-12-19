#ifndef LUMEN_TIERDEPTH_HPP
#define LUMEN_TIERDEPTH_HPP
// S41.05 depth: local quantized model tiers registry (tiny/small/
// medium, offline install, rule fallback). Derived state builds
// real lumen::converse3 ModelDescriptors from the declared models
// (id:paramsBx10:quant:ctxTokens:fileMb:verified:license:lang
// [:sha256hex] separated by ';') and runs validateDescriptor,
// catalogTemplates, estimateResidentMb, planForTier, selectModel
// (verified-only, tier-capped) and evaluateDegrade. Registry only:
// no model file is opened/downloaded/installed, no LM inference,
// sha/verified/license are declared by the operator (demo seeds
// carry placeholder sha, labelled), rules/extractive fallback is
// always complete, TX OFF, separate from ShowEngine: stage is
// intent only.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::tierdepth {
struct Profile {
    std::string id, name, tier{"small"}, install_policy{"verified-only"}, note;
    std::string models;
    // tier: tiny|small|medium|rules
    // install_policy: verified-only|offline-manual|rules-fallback|locked-down
    int model_cap=8;              // 1..16 max declared models
    int ram_budget_mb=2048;       // declared set (MB)
    int timeout_ms=12000;         // 0..30000 generation deadline (intent)
    int threads=4;                // 1..16 LM threads cap (intent)
    int unverified_cap=2;         // 0..7 tolerated unverified/invalid
    int context_cap_k=8;          // 1..64 context cap kTokens (power of two)
    int reply_cap=20;             // 1..60 max reply x16 tokens
    int quant_count=3;            // 0..8 declared supported quants
    int cpu_load_pct=2;           // 0..80 simulated cpu load %
    int complexity_pct=35;        // 0..100 declared complexity %
    int confidence_pct=85;        // 0..100 declared confidence %
    int license_flag=1;           // 0|1 licence declared
    int backend_present=1;        // 0|1 LM backend declared present
    int streaming_flag=1;         // 0|1 streaming declared (needs backend)
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, degraded=false, awaiting_backend=false;
    bool license_blocked=false, tier_ok=false, safety_ok=false;
    bool rules_fallback=false;
    std::string state, active, code;  // outcome; active=install policy
    std::string selected_id, degrade_level;
    int model_count=0, resident_mb=0, warnings=0, score=0;
    int budget_pct=0, load_pct=0, est_latency_us=0, models_bytes=0;
    int verified_count=0, catalog_hits=0, unique_quants=0;
    int unverified_count=0, selected_resident_mb=0, descriptor_errors=0;
    int params_mean_x10=0, selected_params_x10=0, plan_context_tokens=0;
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
    //     prefix-name|modelcap|timeout|threads|unverifiedcap|contextcap|
    //     replycap|quants|cpuload|complexity|confidence (delta)|
    //     rambudget (snap)|tier|install (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-TIERDEPTH-2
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
} // namespace lumen::tierdepth
#endif

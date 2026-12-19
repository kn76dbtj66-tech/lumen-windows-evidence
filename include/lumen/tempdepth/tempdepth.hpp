#ifndef LUMEN_TEMPDEPTH_HPP
#define LUMEN_TEMPDEPTH_HPP
// S28.01 depth: temporal model v2 (sequence context) registry.
// Derived state is a deterministic sequence-context model over the
// declared profile: dilated causal receptive field, parameter/MAC/
// latency/memory estimates, context coverage/truncation and safety
// gates (causal, context present, confidence floor, latency budget).
// Model only: no weights are loaded, no inference runs, no live
// show/audio state is read; simulated context/cpu/confidence only;
// without a simulated sequence context: awaiting_context. Registry/
// model only, separate from ShowEngine: stage is a validated
// intent, never applied here; no DMX/network output (TX OFF).
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::tempdepth {
struct Profile {
    std::string id, name, arch{"tcn"}, conditioning{"film"}, note;
    // arch: tcn|gru|transformer|mlp
    // conditioning: film|concat|embedding|none
    int channels=64;           // 8..256 model width C
    int history_bars=32;       // 4..64 bars of sequence context (declared set)
    int features_per_bar=16;   // 4..64 features per bar
    int layers=4;              // 1..8 temporal layers/blocks
    int kernel=3;              // 2..7 convolution kernel (tcn)
    int dilation_max=8;        // 1..64 max dilation (power of two)
    int horizon_bars=4;        // 1..16 aux prediction horizon bars
    int aux_heads=3;           // 0..8 auxiliary heads
    int dropout_pct=10;        // 0..80 training dropout % (declared)
    int cpu_pct=45;            // 0..100 simulated host cpu %
    int confidence_pct=70;     // 0..100 simulated confidence floor %
    int causal_flag=1;         // 0|1 causal masking declared
    int context_present=1;     // 0|1 simulated sequence context present
    int unknown_token_flag=1;  // 0|1 unknown genre/style token (film/embedding)
    int output_enabled=0;      // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, fallback=false, awaiting_context=false;
    bool noncausal_blocked=false, context_ok=false, safety_ok=false;
    std::string state, active, code;  // context/coverage outcome
    int receptive_field=0, params_k=0, warnings=0, score=0;
    int coverage_pct=0, cpu_out_pct=0, latency_us=0, macs_k=0;
    int effective_history=0, effective_channels=0, memory_kb=0;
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
    //     prefix-name|channels|features|layers|kernel|dilation|horizon|
    //     auxheads|dropout|cpu|confidence (delta)|history (snap steps)|
    //     arch|conditioning (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-TEMPDEPTH-2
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
} // namespace lumen::tempdepth
#endif

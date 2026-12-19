#ifndef LUMEN_TRAINDEPTH_HPP
#define LUMEN_TRAINDEPTH_HPP
// M15.04 depth: offline reproducible training pipeline registry.
// Declared sample stream (creator:section:energy:warmth:saturation:
// intensity:movement:strobe:target 0..100, ';'-separated) is split
// by creator (seeded hash, no creator leaks across train/val/test)
// and a tiny deterministic linear model is really trained in-core
// (SGD / Adam / Adam+early-stop on val MAE / eval-only), reporting
// held-out MAE vs mean baseline, accuracy, loss, epochs run and an
// FNV reproducibility hash over seed+mode+policy+stream+quantized
// weights (same inputs -> same hash). Registry/model only: samples
// are declared/synthetic, this is not the Director model, weights
// are never applied to Director/ShowEngine, no dataset file is
// read, safety caps never loosened, TX OFF, stage is intent only.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::traindepth {
struct Profile {
    std::string id, name, mode{"adam"}, policy{"reproducible"}, note;
    std::string stream;
    // mode: sgd|adam|early-stop|eval-only
    // policy: reproducible|strict-provenance|explore|locked-down
    int sample_cap=128;            // 8..512 max declared samples
    int memory_kb=2048;       // dataset memory cap (KB, snap set)
    int deadline_ms=12000;         // 0..30000 training deadline (intent)
    int workers=4;                // 1..16 declared workers
    int label_cap=2;         // 0..7 tolerated label conflicts
    int group_cap=16;         // 1..64 creator groups (power of two)
    int epoch_budget=30;            // 1..60 epoch budget
    int source_count=5;            // 0..8 declared dataset sources
    int noise_pct=2;           // 0..80 declared label noise %
    int shift_pct=35;        // 0..100 declared distribution shift %
    int confidence_pct=85;        // 0..100 declared confidence %
    int provenance_flag=1;           // 0|1 dataset provenance declared
    int dataset_present=1;        // 0|1 dataset declared present
    int train_flag=1;         // 0|1 training declared (needs dataset)
    int seed=7;                   // 0..99999 split/init/shuffle seed
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, degraded=false, awaiting_dataset=false;
    bool provenance_blocked=false, mode_ok=false, safety_ok=false;
    bool underfit=false, early_stopped=false;
    std::string state, active, code;  // outcome; active=policy
    std::string split_state, repro_state, repro_hash;
    int sample_count=0, memory_used_kb=0, warnings=0, score=0;
    int budget_pct=0, load_pct=0, est_train_us=0, stream_bytes=0;
    int train_count=0, epochs_run=0, unique_groups=0;
    int test_count=0, val_count=0, label_errors=0;
    int accuracy_pct=0, loss_x1000=0, weight_norm_x100=0;
    int mae_x1000=0, baseline_mae_x1000=0;
    int parse_errors=0, label_conflicts=0; bool shift_alarm=false, caps_ok=false;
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
    //     prefix-name|samplecap|deadline|workers|labelcap|groupcap|
    //     epochbudget|sources|noise|shift|confidence|seed (delta)|
    //     memorykb (snap)|mode|policy (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-TRAINDEPTH-2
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
} // namespace lumen::traindepth
#endif

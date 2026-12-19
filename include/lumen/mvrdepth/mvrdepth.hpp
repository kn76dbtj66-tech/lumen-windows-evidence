#ifndef LUMEN_MVRDEPTH_HPP
#define LUMEN_MVRDEPTH_HPP
// S35.02 depth: MVR scene import registry. Declared fixture
// stream (Name:GDTFSpec:GDTFMode:absoluteAddress:break:layer,
// ';'-separated) is turned into a deterministic
// GeneralSceneDescription.xml and really parsed in-core by
// lumen::persist::mvr::parseXml (the real MVR reader): layers/
// fixtures/objects/patched/duplicate absolute addresses/missing
// spec/coverage and an FNV import hash are measured from the
// parse. Registry/model only: the fixture stream is declared/
// synthetic, no .mvr file is read, nothing is patched into
// ShowEngine, safety caps never loosened, TX OFF, stage is
// intent only.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::mvrdepth {
struct Profile {
    std::string id, name, mode{"import"}, policy{"strict"}, note;
    std::string stream;
    // mode: inspect|import|validate|repair
    // policy: strict|identity-strict|lenient|locked-down
    int fixture_cap=128;            // 8..512 max declared fixtures
    int address_cap=256;        // absolute-address cap (snap set)
    int parse_budget_ms=8000;          // 0..30000 parse budget ms (intent)
    int break_cap=4;                // 1..16 max DMX breaks
    int duplicate_tol=2;         // 0..7 tolerated duplicate offsets
    int layer_cap=16;         // 1..64 layer cap (power of two)
    int object_cap=30;            // 1..60 scene-object cap
    int object_count=3;            // 0..8 declared objects
    int missing_pct=2;           // 0..80 declared missing-spec %
    int unpatched_pct=35;        // 0..100 declared unpatched %
    int confidence_pct=85;        // 0..100 declared confidence %
    int provider_flag=1;           // 0|1 provider declared
    int container_present=1;        // 0|1 .mvr container declared present
    int import_flag=1;         // 0|1 import declared (needs container)
    int seed=7;                   // 0..99999 variant/hash seed
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, degraded=false, awaiting_container=false;
    bool identity_blocked=false, mode_ok=false, safety_ok=false;
    bool incomplete=false, repair_applied=false;
    std::string state, active, code;  // outcome; active=policy
    std::string layer_state, parse_state, import_hash;
    int declared_fixtures=0, address_used=0, warnings=0, score=0;
    int budget_pct=0, load_pct=0, est_parse_us=0, stream_bytes=0;
    int layer_count=0, objects_parsed=0, unique_layers=0;
    int patched_count=0, fixture_count=0, duplicate_addresses=0;
    int coverage_pct=0, issue_x1000=0, spec_norm_x100=0;
    int address_x1000=0, coverage_x1000=0;
    int parse_errors=0, address_conflicts=0; bool gap_alarm=false, caps_ok=false;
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
    //     prefix-name|fixturecap|parsebudget|breakcap|duplicatetol|layercap|
    //     objectcap|objects|unknown|gap|confidence|seed (delta)|
    //     addresscap (snap)|mode|policy (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-MVRDEPTH-2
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
} // namespace lumen::mvrdepth
#endif

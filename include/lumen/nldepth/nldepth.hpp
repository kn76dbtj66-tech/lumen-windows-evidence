#ifndef LUMEN_NLDEPTH_HPP
#define LUMEN_NLDEPTH_HPP
// S30.01 depth: NL intent parser -> validated actions registry.
// Derived state reuses lumen::copilot (understand() IT/EN routing +
// entities, parseIntent() grammar group/cue/effect, validateIntent()
// vs known rig 1..rig, strobe cap 3Hz, unknown/physical-output tool
// refused): route/language/tool, entities/missing, clarifying
// questions, validation errors/warnings, guard violations (output
// request in text, strobe/percent/intensity/fade over caps, too
// many/unknown fixtures, children/strict safety), draft stale
// expiry (age vs ttl) and confidence decay. Command text is a
// declared/simulated input; no microphone/ASR, no live show state.
// Registry/model only, separate from ShowEngine/Copilot drafts:
// stage is a validated undoable intent, never applied here; no
// DMX/network output (TX OFF). Candidate chunk1: copilot native
// idx135 in expanded MODULES_ALL, DEPS_nldepth=copilot at sync.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::nldepth {
struct Profile {
    std::string id, name, kind{"concert"}, expect{"cue"}, note;
    // kind (purpose): concert|theatre|club|broadcast|corporate|
    //                 worship|festival|custom
    // expect: group|cue|effect|question|status|error|explain|any
    std::string lang{"it"};  // it|en|any|"" expected language
    std::string text{"crea cue 3 rosso al 80% fade 2 secondi fari 1-4"};
    std::string safety{"standard"};  // standard|strict|children|broadcast|quiet
    std::string channel{"chat"};  // chat|voice|command-line|touch|api
    int rig=48;             // 1..512 known fixture ids 1..rig
    int max_fixtures=32;    // 1..512 max fixtures per intent
    int confirm_ttl=120;    // 0..256 required confirm window s
    int percent_cap=90;     // 0..100 max percent entity allowed
    int intensity_cap=90;   // 0..100 max cue intensity % allowed
    int strobe_x10=10;      // 0..30 strobe cap x0.1 Hz (<=3 Hz)
    int fade_max_x10=100;   // 0..300 max fade x0.1 s (0 = none)
    int corpus=5000;        // 0..200000 declared RAG corpus chunks
    int draft_age=10;       // 0..86400 draft age seconds
    int draft_ttl=120;      // 10..86400 draft ttl seconds (expiry)
    int confidence=90;      // 0..100 declared parser confidence %
    int min_confidence=50;  // 0..100 confidence floor % for stage
    int output_enabled=0;   // must stay 0 (TX OFF interlock)
    std::vector<std::string> guards{"confirm-required","undo-required",
        "known-fixtures-only","no-output"};
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, matched=false, stale=false, unsafe=false;
    // state: ready|no-intent|invalid|mismatch|stale|unsafe
    std::string state, missing, code, route, language, tool, intent_name, errors;
    int entities=0, questions=0, guard_violations=0, confidence_eff=0;
    int entity_pct=0, warnings=0, score=0;
    int fixture_count=0, unknown_fixtures=0;
    int validation_errors=0, validation_warnings=0;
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
    //     add-guard|remove-guard|prefix-name|
    //     rig|max_fixtures|confirm_ttl|percent_cap|intensity_cap|strobe|fade|age|ttl|
    //     confidence|minconfidence (delta) |
    //     kind|expect|lang|safety|channel (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-NL-2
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
                                    bool fav_only, int percent_cap, std::string* err=nullptr) const;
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
} // namespace lumen::nldepth
#endif

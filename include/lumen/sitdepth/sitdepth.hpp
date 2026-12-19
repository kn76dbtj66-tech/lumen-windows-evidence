#ifndef LUMEN_SITDEPTH_HPP
#define LUMEN_SITDEPTH_HPP
// S41.02 depth: situation understanding registry (show/rig/
// audio-section/executor/safety/venue-event state model).
// Derived state reuses lumen::situation (understand() slot
// extraction from venue/phase/audience/mood/constraint tags,
// completeness(), clarifying_questions()): filled/missing slots,
// clarifying-question count, stale-fact expiry (age vs ttl),
// confidence decay, constraint contradictions (no-strobe vs
// strobe rate, low-noise vs energy, children vs strobe, ...).
// Facts are declared/simulated inputs with timestamp age +
// confidence; no microphone, no live show state is read here.
// Registry/model only, separate from ShowEngine/converse: stage
// is a validated intent, never applied here; no DMX/network
// output (TX OFF). Candidate chunk1: situation native idx561 in
// expanded MODULES_ALL, DEPS_sitdepth=situation at sync.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::sitdepth {
struct Profile {
    std::string id, name, kind{"concert"}, phase{"performance"}, note;
    // kind: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // phase: setup|doors|pre-show|performance|intermission|encore|
    //        teardown|rehearsal (situation event_phase aliases)
    std::string venue{"arena"};     // situation venue alias or "" (missing)
    std::string audience{"standing"};  // audience alias or ""
    std::string mood{"energetic"};  // mood alias or ""
    std::string section{"chorus"};
    // section: intro|verse|chorus|bridge|breakdown|drop|outro|unknown
    int fixtures=48;        // 1..512 rig fixtures declared
    int universes=4;        // 1..64 virtual universes declared
    int executors=12;       // 0..256 executors declared active
    int energy=80;          // 0..100 audio-section energy %
    int cap_pct=80;         // 0..100 safety intensity cap %
    int strobe_x10=10;      // 0..30 strobe rate cap x0.1 Hz (<=3 Hz)
    int bpm=128;            // 0..300 declared tempo (0 unknown)
    int audience_size=5000; // 0..200000 declared audience size
    int age_s=30;           // 0..86400 fact age seconds (timestamp)
    int ttl_s=300;          // 10..86400 fact ttl seconds (expiry)
    int confidence=90;      // 0..100 declared fact confidence %
    int min_confidence=50;  // 0..100 confidence floor % for stage
    int output_enabled=0;   // must stay 0 (TX OFF interlock)
    std::vector<std::string> constraints{"no-haze"};  // situation aliases
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, complete=false, stale=false, contradictory=false;
    std::string state, missing, code;  // ready|incomplete|stale|contradiction
    int filled=0, questions=0, contradictions=0, confidence_eff=0;
    int completeness_pct=0, warnings=0, score=0;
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
    //     add-constraint|remove-constraint|prefix-name|
    //     fixtures|universes|executors|energy|cap|strobe|bpm|age|ttl|
    //     confidence|minconfidence (delta) |
    //     kind|phase|venue|audience|mood|section (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-SIT-2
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
} // namespace lumen::sitdepth
#endif

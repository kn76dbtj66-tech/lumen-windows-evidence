#ifndef LUMEN_DLGDEPTH_HPP
#define LUMEN_DLGDEPTH_HPP
// S41.01 depth: multi-turn dialogue manager (context, coreference,
// clarification questions, topic switch). Profile declares
// purpose/language/topic + dialogue policy; a scripted multi-turn
// probe (description + coreference + clarification answer + topic
// switch + correction + defaults, IT/EN) runs through real converse2
// extractExtended + ClarificationPlanner + routeTechHelpMulti +
// detectLanguage, so completeness/questions/safety/contradictions/
// provenance/margin/assumptions/route are measured, never invented.
// Deterministic IT/EN keyword parser (no LM claim). Registry/model
// only, separate from ShowEngine/Director live: stage is a validated
// intent, never applied; no DMX/network output (TX OFF). Policy
// values are placeholders, not a usability certification.
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::dlgdepth {
struct Profile {
    std::string id, name, purpose{"concert"}, language{"it"}, note;
    // purpose: concert|theatre|club|broadcast|corporate|worship|festival|custom
    // language: it|en|mixed|auto
    // topic: setup|tech-help|live-control|mixed
    std::string topic{"setup"};
    std::string description;  // source architecture description
    int context_turns=16;  // 1..64 remembered turns
    int ready_pct=62;  // 30..95 completeness to propose
    int ambiguity_pct=25;  // 5..60 ambiguity margin
    int coref_window=8;  // 1..32 coreference lookback
    int confidence_floor_pct=35;  // 0..100 confidence floor
    int max_questions=2;  // 0..8 questions/turn
    int probe_turns=6;  // 1..32 scripted probe turns
    int turn_budget_ms=50;  // 10..2000 turn overhead budget
    int clarify_budget=12;  // 0..64 total clarify budget
    int switch_threshold_pct=70;  // 0..100 topic-switch sensitivity
    int max_reask=1;  // 0..3 re-ask cap
    int memory_slots=32;  // 0..128 remembered slots
    int confidence_pct=80;  // 0..100 declared confidence
    int assumptions_cap_pct=50;  // 0..100 assumptions cap
    int context_ttl_s=3600;  // 0..86400 context TTL
    int defaults_pct=50;  // 0..100 defaults cap
    int min_margin_pct=10;  // 0..100 min category margin
    int contradiction_cap=4;  // 0..16 tolerated contradictions
    int safety_first=1;  // 0/1 safety questions first
    int confirm_required=1;  // 0/1 confirm before stage
    int allow_defaults=0;  // 0/1 defaults allowed
    int output_enabled=0;         // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, safety_ok=false, stageable=false;
    int warnings=0, score=0, completeness_pct=0;
    int questions=0, violations=0, headroom_pct=0;
    std::string grade, state;  // A..F, ready|review|blocked
};
Stats stats(const Profile& x);
bool validate(const Profile& x, std::string* err=nullptr);
// Real converse2 multi-turn probe metrics.
struct DialogueMetrics {
    int completeness_pct=0, questions=0;
    int eff_ready_pct=0, eff_max_questions=0;
    int eff_ambiguity_pct=0, eff_margin_pct=0;
    int eff_completeness_pct=0, violation_count=0;
    int safety_questions=0, contradictions=0, provenance=0;
    int assumptions=0, turns_run=0;
    bool ready=false, blacked_out=false;
    std::string violations;  // stable codes, comma-joined
    std::string route, detected_language, category;
};
DialogueMetrics dialogue_metrics(const Profile& x);
// Deterministic description -> dialogue profile. Confidence from
// matched signals; physical-output requests never become a topic.
Profile generate(std::string_view description, std::string_view purpose);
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
    //     prefix-name|context|ready|ambiguity|coref|confidence-floor|
    //     max-questions|probe-turns|turn-budget|clarify-budget|switch|
    //     max-reask|memory|confidence|assumptions-cap|context-ttl|
    //     defaults|min-margin|contradiction-cap (delta clamped)|
    //     purpose|language|topic (arg)|safety-first|confirm-required|
    //     allow-defaults (num 0/1)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-DLGDEPTH-2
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
    std::vector<std::string> diagnostics_uncached() const;
    void log(std::string s) { audit_.push_back(std::move(s)); }
};
} // namespace lumen::dlgdepth
#endif

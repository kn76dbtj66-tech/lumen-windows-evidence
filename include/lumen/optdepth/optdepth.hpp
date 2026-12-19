#ifndef LUMEN_OPTDEPTH_HPP
#define LUMEN_OPTDEPTH_HPP
// S18.01 depth: optical engine registry (photometrics, beam angle,
// throw). Derived lux/diameters/transmission reuse lumen::opt3
// (FixturePhotometry + OpticalChain evaluateChain). Analytic model
// from rated data only: not measured photometry, no IES/LDT claim,
// no certification. Registry/model only, separate from ShowEngine:
// stage is a validated intent, never applied here; no DMX/network
// output (TX OFF).
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::optdepth {
struct Profile {
    std::string id, name, shape{"twopoint"}, chain{"none"}, note;
    // shape: twopoint|gaussian|cospower|flattop|batwing (opt3 Profile)
    // chain: none|frost|iris|gobo|prism|full (optical chain preset;
    //        frost/iris/gel/focus percentages always apply)
    int throw_mm=10000;       // 500..60000 throw distance
    int beam_x10=150;         // 10..1700 full beam angle deg x10 (50%)
    int field_x10=240;        // 10..1750 full field angle deg x10 (10%)
    int dimmer_pct=100;       // 0..100
    int peak_kcd_x10=0;       // 0..20000 rated peak candela, kcd x10
    int lumens_klm_x10=0;     // 0..20000 rated total lumens, klm x10
    int power_w=0;            // 0..5000 electrical input (efficacy)
    int lens_mm=150;          // 10..1000 lens diameter
    int frost_pct=0;          // 0..100 frost insertion
    int iris_pct=100;         // 0..100 iris aperture
    int gel_pct=100;          // 0..100 gel/colour transmission
    int focus_pct=50;         // 0..100, 50 = sharp (opt3 FocusParams)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, dim=false, lossy=false, mismatch=false;
    double throw_m=0, beam_diam_m=0, field_diam_m=0;
    double center_lux=0, avg_lux=0, uniformity=0;
    double eff_peak_cd=0, eff_lumens=0, efficacy=0;
    double transmission=1, flux_beam_frac=0, gobo_contrast=1;
    int warnings=0, score=0; std::string grade;  // A..F deterministic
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
    //     prefix-name|throw|beam|field|dimmer|peak|power|frost|iris|gel
    //     (num delta) | shape|chain (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-OPT-2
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
} // namespace lumen::optdepth
#endif

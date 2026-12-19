#ifndef LUMEN_CAPDEPTH_HPP
#define LUMEN_CAPDEPTH_HPP
// S21.01 depth: audio capture backends (WASAPI/ASIO/CoreAudio/ALSA)
// registry. Derived state reuses lumen::captureback: capability
// negotiation (rate/channels/format preference vs declared model
// capabilities), stream state machine drill, recovery policy and
// backend-config codec round-trip. Model only: no device is opened
// or queried, simulated device/permission/cpu/level only; without a
// simulated device: awaiting_device. Registry/model only, separate
// from ShowEngine: stage is a validated intent, never applied here;
// no DMX/network output (TX OFF).
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::capdepth {
struct Profile {
    std::string id, name, backend{"wasapi"}, format{"f32"}, note;
    // backend: wasapi|asio|coreaudio|alsa
    // format: u8|s16|s24|s32|f32|f64
    int channels=8;            // 1..64 requested input channels
    int sample_rate=48000;     // Hz, declared rate set
    int buffer_frames=256;     // 16..8192 frames per period
    int periods=4;             // 2..8 ring periods
    int gain_db_x10=0;         // -600..600 input gain (x0.1 dB)
    int retry_max=3;           // 0..10 transient retries
    int retry_delay_ms=100;    // 0..5000 initial recovery delay ms
    int retry_max_delay_ms=2000;  // 0..30000 recovery delay cap ms
    int xrun_budget_pct=5;     // 0..100 tolerated xrun-risk % (stage gate)
    int cpu_pct=45;            // 0..100 simulated host cpu %
    int level_pct=60;          // 0..100 simulated input level %
    int permission_flag=1;     // 0|1 simulated mic permission granted
    int device_present=1;      // 0|1 simulated device present
    int exclusive_flag=0;      // 0|1 exclusive mode (wasapi/asio model)
    int output_enabled=0;      // must stay 0 (TX OFF interlock)
    bool locked{false}, favorite{false};
    std::vector<std::string> tags;
    bool operator==(const Profile&) const = default;
};
struct Stats {
    bool valid=false, fallback=false, awaiting_device=false;
    bool permission_denied=false, stream_ok=false, safety_ok=false;
    std::string state, active, code;  // captureback negotiation/stream outcome
    int channels_ready=0, xruns_est=0, warnings=0, score=0;
    int level_out_pct=0, cpu_out_pct=0, latency_us=0, callbacks=0;
    int negotiated_rate=0, negotiated_channels=0, recovery_delay_ms=0;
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
    //     prefix-name|channels|buffer|periods|gain|retry|delay|maxdelay|
    //     xrunbudget|cpu|level (delta)|rate (snap delta steps)|
    //     backend|format (arg)
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view arg, int num);
    std::vector<Profile> search(std::string_view text, int sort_idx, bool desc,
                            std::string_view tag, bool fav_only, bool locked_only) const;
    std::vector<std::string> diagnostics() const;
    std::string report(int fmt) const;  // 0 text 1 csv 2 markdown
    std::string encode() const;         // LUMEN-CAPDEPTH-2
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
} // namespace lumen::capdepth
#endif

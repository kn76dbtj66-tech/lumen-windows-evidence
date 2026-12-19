#pragma once
#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
namespace lumen::userdata {
using StringMap = std::map<std::string, std::string, std::less<>>;
// Depth (S27.91): locked profiles refuse edit/remove/move/rename/
// batch/import-replace/apply-template (explicit unlock reaches
// them), favorites filter/sort, note is operator annotation.
// Sessions are data records only: no login/authentication is
// performed and no credential is ever stored (credential-like
// preference keys are refused); output blocked, TX OFF.
struct Profile {
    std::string id; std::string display_name;
    std::string locale{"en"}; std::string theme{"dark"};
    std::vector<std::string> tags; StringMap preferences;
    bool locked{}; bool favorite{}; std::string note{};
    bool operator==(const Profile&) const = default;
};
struct ProfileTemplate {
    std::string id; std::string name;
    std::string locale{"en"}; std::string theme{"dark"};
    std::vector<std::string> tags; StringMap preferences;
    bool operator==(const ProfileTemplate&) const = default;
};
struct Session {
    std::string id; std::string profile_id;
    std::string started_at; std::string last_seen_at;
    bool operator==(const Session&) const = default;
};
enum class ProfileSort { id, display_name, locale, registry, favorite, theme };
struct ProfileFilter {
    std::string text; std::string locale; std::string tag;
    bool favorites_only{}; bool locked_only{}; bool has_sessions_only{};
};
enum class ImportPolicy { Reject, SkipExisting, ReplaceUnlocked, RenameIncoming };
struct ImportResult { std::size_t added{}; std::size_t replaced{};
    std::size_t renamed{}; std::size_t skipped{}; bool valid{}; };
struct BatchResult { std::size_t changed{}; std::size_t locked{};
    std::size_t missing{}; std::size_t skipped{}; bool valid{}; };
struct UserStats { std::size_t profiles{}; std::size_t templates{};
    std::size_t sessions{}; std::size_t locked{}; std::size_t favorites{};
    std::size_t issue_count{}; std::vector<std::string> diagnostics; };
class Store {
public:
    bool put_profile(Profile profile, std::string* error = nullptr);
    std::optional<Profile> find_profile(std::string_view id) const;
    bool erase_profile(std::string_view id, std::string* error = nullptr);
    bool put_template(ProfileTemplate value, std::string* error = nullptr);
    std::optional<ProfileTemplate> find_template(std::string_view id) const;
    bool erase_template(std::string_view id, std::string* error = nullptr);
    bool apply_template(std::string_view profile_id,
                        std::string_view template_id,
                        std::string* error = nullptr);
    // User templates: create from a profile, rename, instantiate
    // as a new profile (settings only, never credentials/sessions).
    bool add_template_from_profile(std::string template_id, std::string name,
                                   std::string_view profile_id,
                                   std::string* error = nullptr);
    bool rename_template(std::string_view template_id, std::string new_name,
                         std::string* error = nullptr);
    bool instantiate_template(std::string_view template_id,
                              std::string profile_id,
                              std::string display_name,
                              Profile* created = nullptr,
                              std::string* error = nullptr);
    bool put_session(Session session, std::string* error = nullptr);
    std::optional<Session> find_session(std::string_view id) const;
    bool erase_session(std::string_view id);
    std::vector<Profile> search(const ProfileFilter& filter,
                                ProfileSort sort = ProfileSort::id,
                                bool ascending = true) const;
    std::size_t profile_count() const noexcept;
    std::size_t template_count() const noexcept;
    std::size_t session_count() const noexcept;
    std::vector<Profile> profiles() const;  // registry (drag) order
    std::vector<std::string> registry_order() const { return order_; }
    std::vector<ProfileTemplate> templates() const;
    std::vector<Session> sessions() const;
    // Depth operations (locked-safe; explicit unlock reaches locked).
    bool set_locked(std::string_view id, bool value, std::string* error = nullptr);
    bool set_favorite(std::string_view id, bool value, std::string* error = nullptr);
    bool set_note(std::string_view id, std::string note, std::string* error = nullptr);
    bool move(std::string_view id, std::size_t new_index, std::string* error = nullptr);
    bool rename_id(std::string_view id, std::string new_id, std::string* error = nullptr);
    std::optional<Profile> duplicate(std::string_view id, std::string new_id,
                                     std::string* error = nullptr);
    // op: delete|add-tag|remove-tag|prefix-name|favorite|lock|set-locale|set-theme
    BatchResult batch(const std::vector<std::string>& ids, std::string_view op,
                      std::string_view value_text, int value_int,
                      std::string* error = nullptr);
    UserStats stats() const;
    std::size_t favorite_tag_hits(const std::vector<std::string>& tags) const;
    std::optional<std::string> report(int format, std::string* error = nullptr) const;
    // Codec /2 carries locked/favorite/note + registry order;
    // /1 payloads still decode with default meta. Import policy
    // merges an incoming store atomically (sessions remapped on
    // rename, locked profiles never replaced).
    std::string export_data() const;
    bool import_data(std::string_view encoded, std::string* error = nullptr);
    bool import_policy(std::string_view encoded, ImportPolicy policy,
                       ImportResult* result = nullptr,
                       std::string* error = nullptr);
    static std::string encode_profile(const Profile& profile);
    static std::optional<Profile> decode_profile(std::string_view encoded,
                                                  std::string* error = nullptr);
private:
    using ProfileRegistry = std::map<std::string, Profile, std::less<>>;
    using TemplateRegistry = std::map<std::string, ProfileTemplate, std::less<>>;
    using SessionRegistry = std::map<std::string, Session, std::less<>>;
    ProfileRegistry profiles_; TemplateRegistry templates_;
    SessionRegistry sessions_; std::vector<std::string> order_;
};
// AI hooks: deterministic profile proposal from purpose keyword
// (operator/guest/artist/technician/designer/custom), scored
// purpose + favorite-tag overlap + locale fit; teach-rejected
// signatures excluded, variant shifts. Apply = put_profile
// validated undoable at bridge; no login, no credential stored,
// sessions never created by AI, output blocked, TX OFF.
struct ProfileRequest { std::string purpose; std::vector<std::string> tags;
    std::string locale{"it"}; bool favorite{}; };
struct ProfileProposal { bool valid{}; Profile profile; int score{};
    std::string rationale; std::string explain; };
struct TeachFeedback { std::size_t accepted{}; std::size_t rejected{};
    std::size_t edited{}; std::vector<std::string> rejected_signatures; };
std::string profile_signature(const Profile& profile);
ProfileProposal propose_profile(const Store& store,
                                const ProfileRequest& request,
                                const TeachFeedback& teach = {});
std::string preview_profile(const Store& store, const Profile& profile);
} // namespace lumen::userdata

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::kioskhead {

using Settings = std::map<std::string, std::string, std::less<>>;

enum class Role : int { Viewer = 0, Operator = 1, Admin = 2 };
enum class Capability { Read, Control, Configure, Recover };

struct AccessPolicy {
    Role read{Role::Viewer};
    Role control{Role::Operator};
    Role configure{Role::Admin};
    Role recover{Role::Admin};

    bool allows(Role actor, Capability capability) const noexcept;
    bool operator==(const AccessPolicy&) const = default;
};

struct Preset {
    std::string id;
    std::string name;
    Settings values;
    bool operator==(const Preset&) const = default;
};

struct ProfileTemplate {
    std::string id;
    std::string name;
    Settings settings;
    bool operator==(const ProfileTemplate&) const = default;
};

struct Profile {
    std::string id;
    std::string name;
    std::string template_id;
    bool enabled{true};
    bool auto_recover{true};
    std::uint32_t watchdog_timeout_ms{5000};
    AccessPolicy access;
    Settings settings;
    std::vector<Preset> presets;
    bool operator==(const Profile&) const = default;
};

// Encodings are deterministic JSON. Invalid values encode as an empty string;
// decoders leave their output unchanged on failure.
std::string encode_profile(const Profile& profile);
bool decode_profile(std::string_view encoded, Profile& output,
                    std::string* error = nullptr);
std::string encode_preset(const Preset& preset);
bool decode_preset(std::string_view encoded, Preset& output,
                   std::string* error = nullptr);
std::string encode_template(const ProfileTemplate& profile_template);
bool decode_template(std::string_view encoded, ProfileTemplate& output,
                     std::string* error = nullptr);

struct ProfileFilter {
    std::string text;
    std::optional<bool> enabled;
    std::string template_id;
};
enum class ProfileSort { Id, Name, WatchdogTimeout };
enum class SortOrder { Ascending, Descending };

class ProfileLibrary {
public:
    bool add_profile(Profile profile);
    bool add_template(ProfileTemplate profile_template);
    bool import_profile(std::string_view encoded, std::string* error = nullptr);
    bool import_template(std::string_view encoded, std::string* error = nullptr);
    std::optional<std::string> export_profile(std::string_view id) const;
    std::optional<std::string> export_template(std::string_view id) const;
    bool add_preset(std::string_view profile_id, Preset preset);
    bool apply_template(std::string_view profile_id,
                        std::string_view template_id);
    bool apply_preset(std::string_view profile_id, std::string_view preset_id);
    const Profile* find_profile(std::string_view id) const noexcept;
    std::vector<Profile> search(
        const ProfileFilter& filter = {},
        ProfileSort sort = ProfileSort::Name,
        SortOrder order = SortOrder::Ascending) const;

private:
    std::map<std::string, Profile, std::less<>> profiles_;
    std::map<std::string, ProfileTemplate, std::less<>> templates_;
};

enum class SessionState { Active, Unresponsive, Recovering, Failed, Stopped };

struct Session {
    std::string id;
    std::string label;
    std::string profile_id;
    SessionState state{SessionState::Active};
    std::uint64_t last_heartbeat_ms{};
    std::uint32_t watchdog_timeout_ms{5000};
    bool auto_recover{true};
    std::uint32_t recovery_attempts{};
    std::uint32_t recoveries{};
    Settings settings;
    bool operator==(const Session&) const = default;
};

struct SessionFilter {
    std::string text;
    std::optional<SessionState> state;
    std::optional<bool> auto_recover;
    std::string profile_id;
};
enum class SessionSort { Id, Label, LastHeartbeat };

class SessionRegistry {
public:
    bool add(Session session);
    bool erase(std::string_view id);
    Session* find(std::string_view id) noexcept;
    const Session* find(std::string_view id) const noexcept;
    bool heartbeat(std::string_view id, std::uint64_t now_ms);
    std::vector<Session> all() const;
    std::vector<Session> search(
        const SessionFilter& filter = {},
        SessionSort sort = SessionSort::Id,
        SortOrder order = SortOrder::Ascending) const;

private:
    friend class Watchdog;
    std::map<std::string, Session, std::less<>> sessions_;
};

enum class WatchdogAction { TimedOut, RecoveryRequested };
struct RecoveryEvent {
    std::string session_id;
    WatchdogAction action{WatchdogAction::TimedOut};
    std::uint32_t attempt{};
};

class Watchdog {
public:
    explicit Watchdog(std::uint32_t max_attempts = 2) noexcept;
    std::vector<RecoveryEvent> poll(SessionRegistry& registry,
                                    std::uint64_t now_ms) const;
    bool complete_recovery(SessionRegistry& registry, std::string_view id,
                           bool success, std::uint64_t now_ms) const;

private:
    std::uint32_t max_attempts_;
};

// This command model is local and deterministic; it performs no I/O.
enum class CommandType { Inspect, SetSetting, Stop, Recover };
enum class ResultCode { Ok, Denied, NotFound, Invalid, Conflict };

struct RemoteCommand {
    std::string request_id;
    std::string session_id;
    Role actor{Role::Viewer};
    CommandType type{CommandType::Inspect};
    std::string key;
    std::string value;
    std::uint64_t now_ms{};
};

struct CommandResult {
    ResultCode code{ResultCode::Invalid};
    Session session;
    bool has_session{};
};

class RemoteController {
public:
    CommandResult dispatch(SessionRegistry& registry,
                           const AccessPolicy& policy,
                           const RemoteCommand& command) const;
};

}  // namespace lumen::kioskhead

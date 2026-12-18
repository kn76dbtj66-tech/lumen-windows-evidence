#pragma once
// M10.08 remote focus LAN model (PARTIAL, demo): sessions, pairing, roles,
// focus target, pan/tilt nudge *intents*, heartbeat/timeout, rate limiting,
// message codec. No socket, no network, no DMX/TX: messages are plain structs
// and time is supplied by the caller (deterministic, monotonic ms).
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::remfocus {

enum class Role : std::uint8_t { View = 0, Operate = 1 };
enum class SessionState : std::uint8_t { Active = 0, Expired = 1, Revoked = 2, Closed = 3 };
enum class Action : std::uint8_t { ViewState = 0, SelectTarget = 1, Nudge = 2 };
enum class Status : std::uint8_t {
    Ok = 0, Invalid = 1, BadPairingCode = 2, UnknownSession = 3,
    PermissionDenied = 4, RateLimited = 5, Expired = 6, NoTarget = 7,
    SessionLimit = 8, DuplicateSeq = 9, NotActive = 10
};
enum class MessageKind : std::uint8_t {
    PairRequest = 0, Heartbeat = 1, SelectTarget = 2, Nudge = 3, Bye = 4, Ack = 5
};

struct Config {
    std::string pairing_code{"482913"};      // 4-8 chars [A-Z0-9]
    std::int64_t heartbeat_timeout_ms{5000}; // 1000..60000
    std::size_t max_clients{8};              // 1..16 (active)
    std::size_t max_operators{1};            // 1..4, <= max_clients
    std::size_t max_nudges_per_second{20};   // 1..60, sliding 1000 ms window
    double max_step_deg{5.0};                // (0,45], per-axis clamp per nudge
};
bool is_valid_config(const Config& c) noexcept;
bool is_valid_pairing_code(std::string_view code) noexcept;
bool is_valid_client_name(std::string_view name) noexcept; // 1..32 [A-Za-z0-9 _-]

struct Session {
    std::uint64_t id{};
    std::string client_name;
    Role role{Role::View};
    SessionState state{SessionState::Active};
    std::int64_t connected_ms{};
    std::int64_t last_seen_ms{};
    std::uint64_t last_seq{};      // last accepted nudge seq (0 = none yet)
    std::uint32_t target_fixture{}; // 0 = none selected
    friend bool operator==(const Session&, const Session&) = default;
};

struct NudgeIntent { // validated intent only; applying it to rig/DMX is out of scope (BLOCKED demo)
    std::uint64_t session_id{};
    std::uint32_t fixture_id{};
    double dpan_deg{};   // actually-applied (step- and range-clamped) deltas
    double dtilt_deg{};
    double pan_deg{};    // resulting hub focus position, pan [-270,270]
    double tilt_deg{};   // tilt [-135,135]
    std::uint64_t seq{};
    std::int64_t timestamp_ms{};
    friend bool operator==(const NudgeIntent&, const NudgeIntent&) = default;
};

struct Message {
    MessageKind kind{MessageKind::Heartbeat};
    std::uint64_t session_id{};   // 0 for PairRequest
    std::uint64_t seq{};
    std::int64_t timestamp_ms{};
    std::uint32_t fixture_id{};   // SelectTarget
    double dpan_deg{};            // Nudge
    double dtilt_deg{};
    Role role{Role::View};        // PairRequest: requested role
    std::string pairing_code;     // PairRequest
    std::string client_name;      // PairRequest
    friend bool operator==(const Message&, const Message&) = default;
};
std::string encode_message(const Message& m);
std::optional<Message> decode_message(std::string_view data);

struct ConnectResult { Status status{Status::Invalid}; std::uint64_t session_id{}; bool downgraded{}; };
struct NudgeResult { Status status{Status::Invalid}; std::optional<NudgeIntent> intent; };
struct HandleResult { Status status{Status::Invalid}; std::uint64_t session_id{}; bool downgraded{}; std::optional<NudgeIntent> intent; };

struct Stats {
    std::uint64_t connects_ok{}, connects_rejected{}, heartbeats{},
        nudges_accepted{}, nudges_rejected{}, expiries{}, selects{};
    friend bool operator==(const Stats&, const Stats&) = default;
};

class RemoteFocusHub {
public:
    explicit RemoteFocusHub(Config config = {}); // invalid config -> defaults kept per-field? see cpp: whole config replaced by default if invalid
    const Config& config() const noexcept;
    const std::vector<Session>& sessions() const noexcept;
    const Stats& stats() const noexcept;
    double pan_deg() const noexcept;
    double tilt_deg() const noexcept;
    std::uint32_t current_target() const noexcept; // target of first active operator, 0 if none
    std::size_t active_count() const noexcept;
    std::size_t operator_count() const noexcept;
    const Session* find(std::uint64_t session_id) const noexcept;

    bool set_pairing_code(std::string_view code); // rotates code; existing sessions unaffected
    // Operate request beyond max_operators connects downgraded to View (flag set).
    ConnectResult connect(std::string_view client_name, std::string_view code,
                          Role requested, std::int64_t now_ms);
    Status disconnect(std::uint64_t session_id, std::int64_t now_ms); // Bye -> Closed
    Status revoke(std::uint64_t session_id);                          // host-side kick
    Status heartbeat(std::uint64_t session_id, std::int64_t now_ms);
    bool is_alive(std::uint64_t session_id, std::int64_t now_ms) const noexcept;
    std::size_t prune_expired(std::int64_t now_ms); // marks newly expired, returns count
    bool can(std::uint64_t session_id, Action action, std::int64_t now_ms) const noexcept;
    Status select_target(std::uint64_t session_id, std::uint32_t fixture_id, std::int64_t now_ms);
    NudgeResult nudge(std::uint64_t session_id, double dpan_deg, double dtilt_deg,
                      std::uint64_t seq, std::int64_t now_ms);
    HandleResult handle_message(const Message& m); // dispatch by kind, uses m.timestamp_ms

    std::string encode() const; // state snapshot (rate-limit history not persisted)
    static bool decode(std::string_view data, RemoteFocusHub& output);

private:
    Session* find_mut(std::uint64_t session_id) noexcept;
    Status check_active(Session& s, std::int64_t now_ms); // expiry + clock checks, touches last_seen on Ok
    Config config_;
    std::vector<Session> sessions_;
    std::deque<std::int64_t> nudge_times_; // accepted nudge timestamps (hub-wide rate limit)
    std::uint64_t next_id_{1};
    double pan_deg_{};
    double tilt_deg_{};
    Stats stats_{};
};

} // namespace lumen::remfocus

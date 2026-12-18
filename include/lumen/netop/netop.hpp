#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lumen::netop {

inline constexpr std::size_t max_payload_size = 16U * 1024U * 1024U;

enum class MessageKind : std::uint8_t {
    hello = 1,
    snapshot = 2,
    delta = 3,
    acknowledgement = 4,
    resume = 5,
    heartbeat = 6
};

struct Envelope {
    std::uint64_t session_id = 0;
    std::uint64_t sender_id = 0;
    std::uint64_t recipient_id = 0;
    std::uint64_t sequence = 0;
    std::uint64_t acknowledgement = 0;
    std::uint32_t attempt = 0;
    MessageKind kind = MessageKind::heartbeat;
    std::vector<std::uint8_t> payload;

    friend bool operator==(const Envelope&, const Envelope&) = default;
};

enum class DecodeError {
    none,
    malformed,
    bad_magic,
    unsupported_version,
    invalid_kind,
    invalid_length,
    bad_checksum
};

struct DecodeResult {
    Envelope message;
    DecodeError error = DecodeError::malformed;

    [[nodiscard]] bool ok() const noexcept { return error == DecodeError::none; }
};

[[nodiscard]] bool valid_kind(MessageKind kind) noexcept;
[[nodiscard]] std::vector<std::uint8_t> encode(const Envelope& message);
[[nodiscard]] DecodeResult decode(std::span<const std::uint8_t> bytes);

struct BandwidthStats {
    std::uint64_t bytes_sent = 0;
    std::uint64_t bytes_received = 0;
    std::uint64_t messages_sent = 0;
    std::uint64_t messages_received = 0;
    std::uint64_t retry_bytes = 0;
    std::uint64_t retry_messages = 0;
};

enum class ReceiveStatus {
    accepted,
    duplicate,
    out_of_order,
    unknown_operator,
    wrong_session,
    wrong_recipient,
    invalid_sequence,
    invalid_acknowledgement,
    malformed
};

enum class ResumeStatus {
    resumed,
    snapshot_required,
    unknown_operator,
    wrong_session,
    invalid_progress
};

struct ResumeRequest {
    std::uint64_t session_id = 0;
    std::uint64_t operator_id = 0;
    // Highest local sequence received by the reconnecting operator.
    std::uint64_t last_received_sequence = 0;
    // Highest sequence sent by the reconnecting operator.
    std::uint64_t last_sent_sequence = 0;
};

struct ResumeResult {
    ResumeStatus status = ResumeStatus::invalid_progress;
    std::vector<Envelope> retransmit;
};

struct PeerResumeToken {
    std::uint64_t session_id = 0;
    std::uint64_t local_operator_id = 0;
    std::uint64_t peer_operator_id = 0;
    std::uint64_t last_sent_sequence = 0;
    std::uint64_t last_acknowledged_sequence = 0;
    std::uint64_t last_received_sequence = 0;
    std::vector<Envelope> pending;
};

class Session {
public:
    Session(std::uint64_t session_id, std::uint64_t local_operator_id);

    [[nodiscard]] bool add_operator(std::uint64_t operator_id);
    [[nodiscard]] bool remove_operator(std::uint64_t operator_id);
    [[nodiscard]] bool disconnect(std::uint64_t operator_id);
    [[nodiscard]] bool is_connected(std::uint64_t operator_id) const;

    [[nodiscard]] std::optional<Envelope> queue(
        std::uint64_t operator_id,
        MessageKind kind,
        std::vector<std::uint8_t> payload = {});

    // Retry calls are explicit and deterministic; no clock or socket is used.
    [[nodiscard]] std::optional<Envelope> retry(
        std::uint64_t operator_id,
        std::uint64_t sequence);
    [[nodiscard]] std::vector<Envelope> retry_all(std::uint64_t operator_id);

    [[nodiscard]] ReceiveStatus receive(const Envelope& message);
    [[nodiscard]] ReceiveStatus receive_wire(std::span<const std::uint8_t> bytes);

    [[nodiscard]] ResumeResult resume(const ResumeRequest& request);
    [[nodiscard]] std::optional<PeerResumeToken> resume_token(
        std::uint64_t operator_id) const;
    [[nodiscard]] bool restore_state(const PeerResumeToken& token);

    [[nodiscard]] std::size_t pending_count(std::uint64_t operator_id) const;
    [[nodiscard]] std::uint64_t last_sent_sequence(
        std::uint64_t operator_id) const;
    [[nodiscard]] std::uint64_t last_acknowledged_sequence(
        std::uint64_t operator_id) const;
    [[nodiscard]] std::uint64_t last_received_sequence(
        std::uint64_t operator_id) const;
    [[nodiscard]] const BandwidthStats& bandwidth() const noexcept;

private:
    struct PeerState {
        std::uint64_t last_sent = 0;
        std::uint64_t last_acknowledged = 0;
        std::uint64_t last_received = 0;
        bool connected = true;
        std::map<std::uint64_t, Envelope> pending;
    };

    [[nodiscard]] ReceiveStatus process(const Envelope& message);
    [[nodiscard]] std::optional<Envelope> retry_pending(
        PeerState& peer,
        std::uint64_t sequence);
    [[nodiscard]] bool apply_acknowledgement(
        PeerState& peer,
        std::uint64_t acknowledgement);

    std::uint64_t session_id_;
    std::uint64_t local_operator_id_;
    std::map<std::uint64_t, PeerState> peers_;
    BandwidthStats bandwidth_;
};

using Values = std::map<std::string, std::string>;

struct Snapshot {
    std::uint64_t revision = 0;
    Values values;
};

struct Change {
    std::string key;
    std::optional<std::string> value; // Empty means delete.

    friend bool operator==(const Change&, const Change&) = default;
};

struct Delta {
    std::uint64_t base_revision = 0;
    std::uint64_t revision = 0;
    std::vector<Change> changes;
};

enum class SyncStatus {
    applied,
    stale,
    revision_mismatch,
    invalid
};

class SyncModel {
public:
    [[nodiscard]] std::uint64_t revision() const noexcept;
    [[nodiscard]] const Values& values() const noexcept;
    [[nodiscard]] Snapshot snapshot() const;

    // Returns no delta for an invalid key, unchanged value, or revision overflow.
    [[nodiscard]] std::optional<Delta> assign(
        std::string key,
        std::optional<std::string> value);
    [[nodiscard]] std::optional<Delta> erase(std::string key);

    // Returns no delta when the requested revision is unavailable.
    [[nodiscard]] std::optional<Delta> delta_since(
        std::uint64_t revision) const;
    [[nodiscard]] SyncStatus apply_snapshot(const Snapshot& snapshot);
    [[nodiscard]] SyncStatus apply_delta(const Delta& delta);

private:
    std::uint64_t revision_ = 0;
    std::uint64_t history_floor_ = 0;
    Values values_;
    std::vector<Delta> journal_;
};

} // namespace lumen::netop

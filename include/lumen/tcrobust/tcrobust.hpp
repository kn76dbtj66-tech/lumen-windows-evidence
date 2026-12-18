#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace lumen::tcrobust {

enum class Rate : std::uint8_t {
    fps24 = 0,
    fps25 = 1,
    fps2997_non_drop = 2,
    fps2997_drop = 3,
    fps30 = 4
};

struct Profile {
    Rate rate{Rate::fps25};
};

struct Label {
    std::uint8_t hour{};
    std::uint8_t minute{};
    std::uint8_t second{};
    std::uint8_t frame{};
};

enum class Error {
    none,
    bad_profile,
    bad_label,
    frame_out_of_range,
    drop_frame_hole,
    bad_packet_size,
    bad_magic,
    unsupported_version,
    reserved_bits,
    checksum_mismatch,
    duplicate_sequence,
    sequence_regression,
    sequence_gap,
    arrival_not_increasing,
    timecode_discontinuity,
    stale_input,
    profile_change,
    awaiting_relock
};

Error validate(Profile profile, const Label& label) noexcept;
std::string_view to_string(Error error) noexcept;

inline constexpr std::size_t packet_size = 15;
using Packet = std::array<std::uint8_t, packet_size>;

struct EncodeResult {
    Error error{Error::none};
    Packet packet{};

    bool ok() const noexcept { return error == Error::none; }
};

struct DecodeResult {
    Error error{Error::none};
    Profile profile{};
    Label label{};
    std::uint32_t sequence{};

    bool ok() const noexcept { return error == Error::none; }
};

EncodeResult encode(Profile profile, const Label& label,
                    std::uint32_t sequence) noexcept;
DecodeResult decode(std::span<const std::uint8_t> bytes) noexcept;

enum class LockState { searching, locked, recovering };
enum class Disposition { accepted, accepted_with_gap, held, rejected, relocked };

struct RecoveryPolicy {
    // Logical clock units supplied by the caller; equality is still fresh.
    std::uint64_t stale_after_ticks{1000};
    std::uint32_t max_missing_frames{2};
    std::uint8_t relock_confirmations{2};
};

struct Frame {
    Profile profile{};
    Label label{};
    std::uint32_t sequence{};
    std::uint64_t arrival_tick{};
};

struct SyncEvent {
    Error error{Error::none};
    Disposition disposition{Disposition::rejected};
    LockState state{LockState::searching};
    std::uint32_t missed_frames{};
    std::optional<Frame> current{};
};

class Synchronizer {
public:
    explicit Synchronizer(RecoveryPolicy policy = {}) noexcept;

    SyncEvent ingest(const DecodeResult& input, std::uint64_t tick);
    void reset() noexcept;

    LockState state() const noexcept { return state_; }
    std::optional<Frame> current() const { return current_; }

private:
    RecoveryPolicy policy_;
    LockState state_{LockState::searching};
    std::optional<Frame> current_{};
    std::optional<Frame> candidate_{};
    std::optional<std::uint64_t> last_seen_tick_{};
    std::uint16_t candidate_count_{};

    SyncEvent begin_recovery(Error cause, const Frame& frame);
};

} // namespace lumen::tcrobust

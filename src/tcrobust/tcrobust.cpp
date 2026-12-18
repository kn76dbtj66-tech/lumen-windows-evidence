#include "lumen/tcrobust/tcrobust.hpp"

namespace lumen::tcrobust {
namespace {

constexpr std::uint8_t wire_version = 1;
constexpr std::uint8_t magic_0 = 0x4c;
constexpr std::uint8_t magic_1 = 0x54;
constexpr std::uint32_t sequence_half_range = 0x80000000U;

bool known_rate(Rate rate) noexcept {
    switch (rate) {
    case Rate::fps24:
    case Rate::fps25:
    case Rate::fps2997_non_drop:
    case Rate::fps2997_drop:
    case Rate::fps30:
        return true;
    }
    return false;
}

std::uint32_t nominal_rate(Rate rate) noexcept {
    switch (rate) {
    case Rate::fps24: return 24;
    case Rate::fps25: return 25;
    case Rate::fps2997_non_drop:
    case Rate::fps2997_drop:
    case Rate::fps30: return 30;
    }
    return 0;
}

std::uint64_t frames_per_day(Profile profile) noexcept {
    const std::uint64_t nominal = nominal_rate(profile.rate);
    std::uint64_t total = nominal * 24U * 60U * 60U;
    if (profile.rate == Rate::fps2997_drop) {
        total -= 2U * (1440U - 144U);
    }
    return total;
}

std::uint64_t frame_of_day(Profile profile, const Label& label) noexcept {
    const std::uint64_t nominal = nominal_rate(profile.rate);
    const std::uint64_t seconds =
        static_cast<std::uint64_t>(label.hour) * 3600U +
        static_cast<std::uint64_t>(label.minute) * 60U + label.second;
    std::uint64_t count = seconds * nominal + label.frame;
    if (profile.rate == Rate::fps2997_drop) {
        const std::uint64_t minutes =
            static_cast<std::uint64_t>(label.hour) * 60U + label.minute;
        count -= 2U * (minutes - minutes / 10U);
    }
    return count;
}

std::uint16_t crc16(std::span<const std::uint8_t> bytes) noexcept {
    std::uint16_t crc = 0xffffU;
    for (const auto byte : bytes) {
        crc ^= static_cast<std::uint16_t>(
            static_cast<std::uint16_t>(byte) << 8U);
        for (unsigned bit = 0; bit < 8; ++bit) {
            if ((crc & 0x8000U) != 0U) {
                crc = static_cast<std::uint16_t>((crc << 1U) ^ 0x1021U);
            } else {
                crc = static_cast<std::uint16_t>(crc << 1U);
            }
        }
    }
    return crc;
}

std::uint32_t sequence_delta(std::uint32_t before,
                             std::uint32_t after) noexcept {
    return after - before;
}

std::uint64_t timecode_delta(const Frame& before,
                             const Frame& after) noexcept {
    const auto day = frames_per_day(before.profile);
    const auto first = frame_of_day(before.profile, before.label);
    const auto second = frame_of_day(after.profile, after.label);
    return (second + day - first) % day;
}

bool consecutive(const Frame& before, const Frame& after) noexcept {
    if (before.profile.rate != after.profile.rate) {
        return false;
    }
    return sequence_delta(before.sequence, after.sequence) == 1U &&
           timecode_delta(before, after) == 1U;
}

SyncEvent make_event(Error error, Disposition disposition, LockState state,
                     const std::optional<Frame>& current,
                     std::uint32_t missed = 0) {
    return {error, disposition, state, missed, current};
}

} // namespace

Error validate(Profile profile, const Label& label) noexcept {
    if (!known_rate(profile.rate)) {
        return Error::bad_profile;
    }
    if (label.hour > 23 || label.minute > 59 || label.second > 59) {
        return Error::bad_label;
    }
    if (label.frame >= nominal_rate(profile.rate)) {
        return Error::frame_out_of_range;
    }
    if (profile.rate == Rate::fps2997_drop && label.second == 0 &&
        label.minute % 10U != 0U && label.frame < 2U) {
        return Error::drop_frame_hole;
    }
    return Error::none;
}

std::string_view to_string(Error error) noexcept {
    switch (error) {
    case Error::none: return "none";
    case Error::bad_profile: return "bad_profile";
    case Error::bad_label: return "bad_label";
    case Error::frame_out_of_range: return "frame_out_of_range";
    case Error::drop_frame_hole: return "drop_frame_hole";
    case Error::bad_packet_size: return "bad_packet_size";
    case Error::bad_magic: return "bad_magic";
    case Error::unsupported_version: return "unsupported_version";
    case Error::reserved_bits: return "reserved_bits";
    case Error::checksum_mismatch: return "checksum_mismatch";
    case Error::duplicate_sequence: return "duplicate_sequence";
    case Error::sequence_regression: return "sequence_regression";
    case Error::sequence_gap: return "sequence_gap";
    case Error::arrival_not_increasing: return "arrival_not_increasing";
    case Error::timecode_discontinuity: return "timecode_discontinuity";
    case Error::stale_input: return "stale_input";
    case Error::profile_change: return "profile_change";
    case Error::awaiting_relock: return "awaiting_relock";
    }
    return "unknown_error";
}

EncodeResult encode(Profile profile, const Label& label,
                    std::uint32_t sequence) noexcept {
    const auto validation = validate(profile, label);
    if (validation != Error::none) {
        return {validation, {}};
    }

    Packet packet{};
    packet[0] = magic_0;
    packet[1] = magic_1;
    packet[2] = wire_version;
    packet[3] = static_cast<std::uint8_t>(profile.rate);
    packet[4] = 0; // Reserved flags must remain zero.
    packet[5] = label.hour;
    packet[6] = label.minute;
    packet[7] = label.second;
    packet[8] = label.frame;
    packet[9] = static_cast<std::uint8_t>(sequence);
    packet[10] = static_cast<std::uint8_t>(sequence >> 8U);
    packet[11] = static_cast<std::uint8_t>(sequence >> 16U);
    packet[12] = static_cast<std::uint8_t>(sequence >> 24U);

    const auto checksum = crc16(
        std::span<const std::uint8_t>(packet.data(), 13));
    packet[13] = static_cast<std::uint8_t>(checksum >> 8U);
    packet[14] = static_cast<std::uint8_t>(checksum);
    return {Error::none, packet};
}

DecodeResult decode(std::span<const std::uint8_t> bytes) noexcept {
    if (bytes.size() != packet_size) {
        return {Error::bad_packet_size, {}, {}, 0};
    }
    if (bytes[0] != magic_0 || bytes[1] != magic_1) {
        return {Error::bad_magic, {}, {}, 0};
    }
    if (bytes[2] != wire_version) {
        return {Error::unsupported_version, {}, {}, 0};
    }
    if (bytes[4] != 0) {
        return {Error::reserved_bits, {}, {}, 0};
    }

    const auto profile = Profile{static_cast<Rate>(bytes[3])};
    if (!known_rate(profile.rate)) {
        return {Error::bad_profile, {}, {}, 0};
    }

    const auto expected = crc16(bytes.first(13));
    const auto actual = static_cast<std::uint16_t>(
        (static_cast<std::uint16_t>(bytes[13]) << 8U) | bytes[14]);
    if (actual != expected) {
        return {Error::checksum_mismatch, {}, {}, 0};
    }

    const Label label{bytes[5], bytes[6], bytes[7], bytes[8]};
    const auto validation = validate(profile, label);
    if (validation != Error::none) {
        return {validation, {}, {}, 0};
    }

    const std::uint32_t sequence =
        static_cast<std::uint32_t>(bytes[9]) |
        (static_cast<std::uint32_t>(bytes[10]) << 8U) |
        (static_cast<std::uint32_t>(bytes[11]) << 16U) |
        (static_cast<std::uint32_t>(bytes[12]) << 24U);
    return {Error::none, profile, label, sequence};
}

Synchronizer::Synchronizer(RecoveryPolicy policy) noexcept : policy_(policy) {
    if (policy_.relock_confirmations == 0) {
        policy_.relock_confirmations = 1;
    }
}

void Synchronizer::reset() noexcept {
    state_ = LockState::searching;
    current_.reset();
    candidate_.reset();
    last_seen_tick_.reset();
    candidate_count_ = 0;
}

SyncEvent Synchronizer::begin_recovery(Error cause, const Frame& frame) {
    state_ = LockState::recovering;
    candidate_ = frame;
    candidate_count_ = 1;
    if (policy_.relock_confirmations <= 1) {
        current_ = frame;
        candidate_.reset();
        candidate_count_ = 0;
        state_ = LockState::locked;
        return make_event(cause, Disposition::relocked, state_, current_);
    }
    return make_event(cause, Disposition::held, state_, current_);
}

SyncEvent Synchronizer::ingest(const DecodeResult& input, std::uint64_t tick) {
    if (!input.ok()) {
        return make_event(input.error, Disposition::rejected, state_, current_);
    }
    const auto validation = validate(input.profile, input.label);
    if (validation != Error::none) {
        return make_event(validation, Disposition::rejected, state_, current_);
    }
    if (last_seen_tick_ && tick <= *last_seen_tick_) {
        return make_event(Error::arrival_not_increasing, Disposition::rejected,
                          state_, current_);
    }
    last_seen_tick_ = tick;

    const Frame frame{input.profile, input.label, input.sequence, tick};
    if (!current_) {
        current_ = frame;
        state_ = LockState::locked;
        return make_event(Error::none, Disposition::accepted, state_, current_);
    }

    if (state_ == LockState::recovering) {
        const bool fresh = candidate_ &&
            tick - candidate_->arrival_tick <= policy_.stale_after_ticks;
        if (fresh && consecutive(*candidate_, frame)) {
            candidate_ = frame;
            if (candidate_count_ < policy_.relock_confirmations) {
                ++candidate_count_;
            }
        } else {
            candidate_ = frame;
            candidate_count_ = 1;
        }

        if (candidate_count_ >= policy_.relock_confirmations) {
            current_ = frame;
            candidate_.reset();
            candidate_count_ = 0;
            state_ = LockState::locked;
            return make_event(Error::none, Disposition::relocked, state_,
                              current_);
        }
        return make_event(Error::awaiting_relock, Disposition::held, state_,
                          current_);
    }

    if (tick - current_->arrival_tick > policy_.stale_after_ticks) {
        return begin_recovery(Error::stale_input, frame);
    }
    if (frame.profile.rate != current_->profile.rate) {
        return begin_recovery(Error::profile_change, frame);
    }

    const auto delta = sequence_delta(current_->sequence, frame.sequence);
    if (delta == 0) {
        return make_event(Error::duplicate_sequence, Disposition::rejected,
                          state_, current_);
    }
    if (delta >= sequence_half_range) {
        return begin_recovery(Error::sequence_regression, frame);
    }

    const auto expected_timecode_delta =
        static_cast<std::uint64_t>(delta) % frames_per_day(frame.profile);
    if (timecode_delta(*current_, frame) != expected_timecode_delta) {
        return begin_recovery(Error::timecode_discontinuity, frame);
    }

    const auto missed = delta - 1U;
    if (missed > policy_.max_missing_frames) {
        return begin_recovery(Error::sequence_gap, frame);
    }

    current_ = frame;
    const auto disposition = missed == 0
        ? Disposition::accepted
        : Disposition::accepted_with_gap;
    return make_event(Error::none, disposition, state_, current_, missed);
}

} // namespace lumen::tcrobust

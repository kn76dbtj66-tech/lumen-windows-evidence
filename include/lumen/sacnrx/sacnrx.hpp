#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lumen::sacnrx {

using Universe = std::uint16_t;
using Cid = std::array<std::uint8_t, 16>;
using Milliseconds = std::uint64_t;

inline constexpr Universe min_universe = 1;
inline constexpr Universe max_universe = 63999;
inline constexpr std::size_t max_slots = 512;

struct DataPacket {
    Universe universe{};
    std::uint8_t priority{};
    std::uint8_t sequence{};
    Cid cid{};
    std::vector<std::uint8_t> slots;

    bool operator==(const DataPacket&) const = default;
};

enum class ParseError {
    none,
    truncated,
    invalid_packet_length,
    invalid_preamble,
    invalid_acn_identifier,
    invalid_pdu_length,
    invalid_root_vector,
    invalid_framing_vector,
    invalid_dmp_vector,
    invalid_addressing,
    invalid_property_count,
    invalid_start_code,
    invalid_universe,
    invalid_priority
};

struct ParseResult {
    ParseError error{ParseError::none};
    DataPacket packet{};

    [[nodiscard]] bool ok() const noexcept {
        return error == ParseError::none;
    }

    explicit operator bool() const noexcept {
        return ok();
    }
};

// Parses an E1.31 data packet from bytes. This function has no network access.
[[nodiscard]] ParseResult parse_data_packet(
    std::span<const std::uint8_t> bytes);

struct SourceState {
    std::uint8_t priority{};
    std::uint8_t sequence{};
    std::vector<std::uint8_t> slots;
    Milliseconds last_seen_ms{};
    std::uint64_t missing_sequences{};

    bool operator==(const SourceState&) const = default;
};

enum class IngestStatus {
    accepted,
    duplicate,
    out_of_order,
    invalid_packet
};

struct IngestResult {
    IngestStatus status{IngestStatus::invalid_packet};
    std::uint64_t missing_sequences{};
};

struct MergedData {
    std::optional<std::uint8_t> priority;
    std::vector<std::uint8_t> slots;
};

class Receiver {
public:
    // Accepts modular sequence deltas 1..127. Delta 0 is a duplicate;
    // deltas 128..255 are treated as stale or reordered packets.
    [[nodiscard]] IngestResult ingest(
        const DataPacket& packet,
        Milliseconds now_ms);

    // Expires sources once elapsed time is at least timeout_ms.
    // A timestamp earlier than last_seen_ms does not expire that source.
    [[nodiscard]] std::size_t expire(
        Milliseconds now_ms,
        Milliseconds timeout_ms);

    [[nodiscard]] std::optional<SourceState> source(
        Universe universe,
        const Cid& cid) const;

    [[nodiscard]] std::size_t source_count() const;
    [[nodiscard]] std::size_t source_count(Universe universe) const;

    // HTP merges sources at the highest active priority. Missing slots count
    // as zero; the merged length is the longest slot list at that priority.
    [[nodiscard]] MergedData merged(Universe universe) const;

    // Versioned, deterministic state codec. Decoding is atomic: invalid input
    // leaves the current receiver state unchanged.
    [[nodiscard]] std::vector<std::uint8_t> encode_state() const;
    [[nodiscard]] bool decode_state(
        std::span<const std::uint8_t> bytes,
        std::string* error = nullptr);

private:
    using SourcesByCid = std::map<Cid, SourceState>;
    std::map<Universe, SourcesByCid> sources_;
};

}  // namespace lumen::sacnrx

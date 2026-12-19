#include "lumen/sacnrx/sacnrx.hpp"

#include <algorithm>
#include <limits>
#include <utility>

namespace lumen::sacnrx {
namespace {

constexpr std::array<std::uint8_t, 12> acn_identifier{
    'A', 'S', 'C', '-', 'E', '1', '.', '1', '7', 0, 0, 0};
constexpr std::array<std::uint8_t, 4> state_magic{'S', 'A', 'C', 'N'};
constexpr std::uint8_t state_version = 1;
constexpr std::size_t state_header_size = 10;
constexpr std::size_t state_source_min_size = 38;

[[nodiscard]] bool valid_universe(Universe universe) noexcept {
    return universe >= min_universe && universe <= max_universe;
}

[[nodiscard]] std::uint16_t read_be16(
    std::span<const std::uint8_t> bytes,
    std::size_t offset) noexcept {
    const auto high = static_cast<std::uint16_t>(bytes[offset]);
    const auto low = static_cast<std::uint16_t>(bytes[offset + 1]);
    return static_cast<std::uint16_t>((high << 8U) | low);
}

[[nodiscard]] std::uint32_t read_be32(
    std::span<const std::uint8_t> bytes,
    std::size_t offset) noexcept {
    return (static_cast<std::uint32_t>(bytes[offset]) << 24U) |
           (static_cast<std::uint32_t>(bytes[offset + 1]) << 16U) |
           (static_cast<std::uint32_t>(bytes[offset + 2]) << 8U) |
           static_cast<std::uint32_t>(bytes[offset + 3]);
}

[[nodiscard]] bool valid_pdu_length(
    std::span<const std::uint8_t> bytes,
    std::size_t offset) noexcept {
    if (offset + 2 > bytes.size()) {
        return false;
    }

    const std::uint16_t flags_and_length = read_be16(bytes, offset);
    const std::size_t encoded_length =
        static_cast<std::size_t>(flags_and_length & 0x0FFFU);

    return (flags_and_length & 0xF000U) == 0x7000U &&
           encoded_length == bytes.size() - offset;
}

void append_be16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value >> 8U));
    bytes.push_back(static_cast<std::uint8_t>(value & 0x00FFU));
}

void append_be32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value >> 24U));
    bytes.push_back(static_cast<std::uint8_t>((value >> 16U) & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8U) & 0xFFU));
    bytes.push_back(static_cast<std::uint8_t>(value & 0xFFU));
}

void append_be64(std::vector<std::uint8_t>& bytes, std::uint64_t value) {
    for (std::size_t i = 0; i < 8; ++i) {
        const unsigned int shift =
            static_cast<unsigned int>((7U - i) * 8U);
        bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xFFU));
    }
}

[[nodiscard]] bool read_u8(
    std::span<const std::uint8_t> bytes,
    std::size_t& cursor,
    std::uint8_t& value) noexcept {
    if (cursor >= bytes.size()) {
        return false;
    }
    value = bytes[cursor++];
    return true;
}

[[nodiscard]] bool read_u16(
    std::span<const std::uint8_t> bytes,
    std::size_t& cursor,
    std::uint16_t& value) noexcept {
    if (cursor > bytes.size() || bytes.size() - cursor < 2) {
        return false;
    }
    value = read_be16(bytes, cursor);
    cursor += 2;
    return true;
}

[[nodiscard]] bool read_u32(
    std::span<const std::uint8_t> bytes,
    std::size_t& cursor,
    std::uint32_t& value) noexcept {
    if (cursor > bytes.size() || bytes.size() - cursor < 4) {
        return false;
    }
    value = read_be32(bytes, cursor);
    cursor += 4;
    return true;
}

[[nodiscard]] bool read_u64(
    std::span<const std::uint8_t> bytes,
    std::size_t& cursor,
    std::uint64_t& value) noexcept {
    if (cursor > bytes.size() || bytes.size() - cursor < 8) {
        return false;
    }

    value = 0;
    for (std::size_t i = 0; i < 8; ++i) {
        value = (value << 8U) | bytes[cursor++];
    }
    return true;
}

}  // namespace

ParseResult parse_data_packet(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < 126) {
        return {ParseError::truncated, {}};
    }

    if (bytes[0] != 0 || bytes[1] != 0x10 ||
        bytes[2] != 0 || bytes[3] != 0) {
        return {ParseError::invalid_preamble, {}};
    }

    for (std::size_t i = 0; i < acn_identifier.size(); ++i) {
        if (bytes[4 + i] != acn_identifier[i]) {
            return {ParseError::invalid_acn_identifier, {}};
        }
    }

    if (!valid_pdu_length(bytes, 16) ||
        !valid_pdu_length(bytes, 38) ||
        !valid_pdu_length(bytes, 115)) {
        return {ParseError::invalid_pdu_length, {}};
    }

    if (read_be32(bytes, 18) != 0x00000004U) {
        return {ParseError::invalid_root_vector, {}};
    }
    if (read_be32(bytes, 40) != 0x00000002U) {
        return {ParseError::invalid_framing_vector, {}};
    }
    if (bytes[117] != 0x02) {
        return {ParseError::invalid_dmp_vector, {}};
    }

    if (bytes[118] != 0xA1 ||
        read_be16(bytes, 119) != 0 ||
        read_be16(bytes, 121) != 1) {
        return {ParseError::invalid_addressing, {}};
    }

    const std::uint16_t property_count = read_be16(bytes, 123);
    if (property_count < 1 || property_count > max_slots + 1) {
        return {ParseError::invalid_property_count, {}};
    }
    if (bytes.size() != 125U + property_count) {
        return {ParseError::invalid_packet_length, {}};
    }
    if (bytes[125] != 0) {
        return {ParseError::invalid_start_code, {}};
    }

    const Universe universe = read_be16(bytes, 113);
    if (!valid_universe(universe)) {
        return {ParseError::invalid_universe, {}};
    }
    if (bytes[108] > 200) {
        return {ParseError::invalid_priority, {}};
    }

    DataPacket packet;
    packet.universe = universe;
    packet.priority = bytes[108];
    packet.sequence = bytes[111];

    for (std::size_t i = 0; i < packet.cid.size(); ++i) {
        packet.cid[i] = bytes[22 + i];
    }
    packet.slots.reserve(property_count - 1U);
    for (std::size_t i = 0; i < property_count - 1U; ++i) {
        packet.slots.push_back(bytes[126 + i]);
    }

    return {ParseError::none, std::move(packet)};
}

IngestResult Receiver::ingest(
    const DataPacket& packet,
    Milliseconds now_ms) {
    if (!valid_universe(packet.universe) ||
        packet.priority > 200 ||
        packet.slots.size() > max_slots) {
        return {IngestStatus::invalid_packet, 0};
    }

    auto& sources = sources_[packet.universe];
    const auto found = sources.find(packet.cid);
    if (found == sources.end()) {
        SourceState state;
        state.priority = packet.priority;
        state.sequence = packet.sequence;
        state.slots = packet.slots;
        state.last_seen_ms = now_ms;
        sources.emplace(packet.cid, std::move(state));
        return {IngestStatus::accepted, 0};
    }

    SourceState& state = found->second;
    const auto delta = static_cast<std::uint8_t>(
        packet.sequence - state.sequence);

    if (delta == 0) {
        return {IngestStatus::duplicate, 0};
    }
    if (delta >= 128) {
        return {IngestStatus::out_of_order, 0};
    }

    const std::uint64_t missing = static_cast<std::uint64_t>(delta - 1U);
    if (std::numeric_limits<std::uint64_t>::max() -
            state.missing_sequences <
        missing) {
        state.missing_sequences = std::numeric_limits<std::uint64_t>::max();
    } else {
        state.missing_sequences += missing;
    }

    state.priority = packet.priority;
    state.sequence = packet.sequence;
    state.slots = packet.slots;
    state.last_seen_ms = std::max(state.last_seen_ms, now_ms);
    return {IngestStatus::accepted, missing};
}

std::size_t Receiver::expire(
    Milliseconds now_ms,
    Milliseconds timeout_ms) {
    std::size_t expired = 0;

    for (auto universe_it = sources_.begin();
         universe_it != sources_.end();) {
        auto& sources = universe_it->second;
        for (auto source_it = sources.begin(); source_it != sources.end();) {
            const SourceState& state = source_it->second;
            if (now_ms >= state.last_seen_ms &&
                now_ms - state.last_seen_ms >= timeout_ms) {
                source_it = sources.erase(source_it);
                ++expired;
            } else {
                ++source_it;
            }
        }

        if (sources.empty()) {
            universe_it = sources_.erase(universe_it);
        } else {
            ++universe_it;
        }
    }

    return expired;
}

std::optional<SourceState> Receiver::source(
    Universe universe,
    const Cid& cid) const {
    const auto universe_it = sources_.find(universe);
    if (universe_it == sources_.end()) {
        return std::nullopt;
    }

    const auto source_it = universe_it->second.find(cid);
    if (source_it == universe_it->second.end()) {
        return std::nullopt;
    }
    return source_it->second;
}

std::size_t Receiver::source_count() const {
    std::size_t count = 0;
    for (const auto& [universe, sources] : sources_) {
        static_cast<void>(universe);
        count += sources.size();
    }
    return count;
}

std::size_t Receiver::source_count(Universe universe) const {
    const auto found = sources_.find(universe);
    return found == sources_.end() ? 0 : found->second.size();
}

MergedData Receiver::merged(Universe universe) const {
    MergedData result;
    const auto found = sources_.find(universe);
    if (found == sources_.end() || found->second.empty()) {
        return result;
    }

    std::uint8_t highest_priority = 0;
    bool have_priority = false;
    std::size_t slot_count = 0;

    for (const auto& [cid, state] : found->second) {
        static_cast<void>(cid);
        if (!have_priority || state.priority > highest_priority) {
            highest_priority = state.priority;
            have_priority = true;
            slot_count = state.slots.size();
        } else if (state.priority == highest_priority) {
            slot_count = std::max(slot_count, state.slots.size());
        }
    }

    result.priority = highest_priority;
    result.slots.assign(slot_count, 0);

    for (const auto& [cid, state] : found->second) {
        static_cast<void>(cid);
        if (state.priority != highest_priority) {
            continue;
        }
        for (std::size_t i = 0; i < state.slots.size(); ++i) {
            result.slots[i] = std::max(result.slots[i], state.slots[i]);
        }
    }

    return result;
}

std::vector<std::uint8_t> Receiver::encode_state() const {
    std::vector<std::uint8_t> bytes;
    bytes.insert(bytes.end(), state_magic.begin(), state_magic.end());
    bytes.push_back(state_version);
    bytes.push_back(0);

    const std::size_t total_sources = source_count();
    append_be32(bytes, static_cast<std::uint32_t>(total_sources));

    for (const auto& [universe, sources] : sources_) {
        for (const auto& [cid, state] : sources) {
            append_be16(bytes, universe);
            bytes.insert(bytes.end(), cid.begin(), cid.end());
            bytes.push_back(state.priority);
            bytes.push_back(state.sequence);
            append_be64(bytes, state.last_seen_ms);
            append_be64(bytes, state.missing_sequences);
            append_be16(bytes, static_cast<std::uint16_t>(state.slots.size()));
            bytes.insert(bytes.end(), state.slots.begin(), state.slots.end());
        }
    }

    return bytes;
}

bool Receiver::decode_state(
    std::span<const std::uint8_t> bytes,
    std::string* error) {
    const auto fail = [error](const char* message) {
        if (error != nullptr) {
            *error = message;
        }
        return false;
    };

    if (error != nullptr) {
        error->clear();
    }
    if (bytes.size() < state_header_size) {
        return fail("state is truncated");
    }

    for (std::size_t i = 0; i < state_magic.size(); ++i) {
        if (bytes[i] != state_magic[i]) {
            return fail("invalid state signature");
        }
    }
    if (bytes[4] != state_version || bytes[5] != 0) {
        return fail("unsupported state version or flags");
    }

    std::size_t cursor = 6;
    std::uint32_t count = 0;
    if (!read_u32(bytes, cursor, count)) {
        return fail("state is truncated");
    }
    if (count > (bytes.size() - cursor) / state_source_min_size) {
        return fail("state source count exceeds available data");
    }

    std::map<Universe, SourcesByCid> decoded;
    for (std::uint32_t i = 0; i < count; ++i) {
        std::uint16_t universe_value = 0;
        if (!read_u16(bytes, cursor, universe_value)) {
            return fail("state source is truncated");
        }
        const Universe universe = universe_value;
        if (!valid_universe(universe)) {
            return fail("state contains an invalid universe");
        }

        Cid cid{};
        for (std::size_t byte_index = 0; byte_index < cid.size(); ++byte_index) {
            if (!read_u8(bytes, cursor, cid[byte_index])) {
                return fail("state source CID is truncated");
            }
        }

        SourceState state;
        if (!read_u8(bytes, cursor, state.priority) ||
            !read_u8(bytes, cursor, state.sequence) ||
            !read_u64(bytes, cursor, state.last_seen_ms) ||
            !read_u64(bytes, cursor, state.missing_sequences)) {
            return fail("state source fields are truncated");
        }

        std::uint16_t slot_count = 0;
        if (!read_u16(bytes, cursor, slot_count)) {
            return fail("state slot count is truncated");
        }
        if (state.priority > 200 || slot_count > max_slots) {
            return fail("state source fields are out of range");
        }
        if (static_cast<std::size_t>(slot_count) > bytes.size() - cursor) {
            return fail("state slots are truncated");
        }

        state.slots.reserve(slot_count);
        for (std::uint16_t slot = 0; slot < slot_count; ++slot) {
            std::uint8_t value = 0;
            if (!read_u8(bytes, cursor, value)) {
                return fail("state slots are truncated");
            }
            state.slots.push_back(value);
        }

        auto& sources = decoded[universe];
        if (!sources.emplace(cid, std::move(state)).second) {
            return fail("state contains a duplicate source");
        }
    }

    if (cursor != bytes.size()) {
        return fail("state has trailing bytes");
    }

    sources_ = std::move(decoded);
    return true;
}

}  // namespace lumen::sacnrx

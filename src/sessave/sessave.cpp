#include "lumen/sessave/sessave.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

namespace lumen::sessave {
namespace {

constexpr std::array<std::byte, 4> Magic{
    static_cast<std::byte>('L'),
    static_cast<std::byte>('S'),
    static_cast<std::byte>('E'),
    static_cast<std::byte>('S')
};
constexpr std::size_t HeaderSize = 10U;
constexpr std::size_t ChecksumSize = 4U;
constexpr std::uint16_t LegacyVersion = 1;

static_assert(sizeof(double) == sizeof(std::uint64_t));

[[nodiscard]] std::uint8_t byte_value(std::byte value) noexcept {
    return std::to_integer<std::uint8_t>(value);
}

[[nodiscard]] std::uint16_t read_u16_at(
    std::span<const std::byte> bytes, std::size_t offset) noexcept {
    std::uint16_t value = 0;
    for (std::size_t index = 0; index < 2U; ++index) {
        const auto shift = static_cast<unsigned int>(8U * index);
        value |= static_cast<std::uint16_t>(
            static_cast<std::uint16_t>(byte_value(bytes[offset + index])) << shift);
    }
    return value;
}

[[nodiscard]] std::uint32_t read_u32_at(
    std::span<const std::byte> bytes, std::size_t offset) noexcept {
    std::uint32_t value = 0;
    for (std::size_t index = 0; index < 4U; ++index) {
        const auto shift = static_cast<unsigned int>(8U * index);
        value |= static_cast<std::uint32_t>(byte_value(bytes[offset + index])) << shift;
    }
    return value;
}

[[nodiscard]] std::uint32_t checksum32(std::span<const std::byte> bytes) noexcept {
    std::uint32_t checksum = 2166136261U;
    for (const std::byte value : bytes) {
        checksum ^= static_cast<std::uint32_t>(byte_value(value));
        checksum *= 16777619U;
    }
    return checksum;
}

class Writer {
public:
    void u16(std::uint16_t value) {
        for (unsigned int index = 0; index < 2U; ++index) {
            const auto shift = 8U * index;
            bytes_.push_back(static_cast<std::byte>((value >> shift) & 0xffU));
        }
    }

    void u32(std::uint32_t value) {
        for (unsigned int index = 0; index < 4U; ++index) {
            const auto shift = 8U * index;
            bytes_.push_back(static_cast<std::byte>((value >> shift) & 0xffU));
        }
    }

    void u64(std::uint64_t value) {
        for (unsigned int index = 0; index < 8U; ++index) {
            const auto shift = 8U * index;
            bytes_.push_back(static_cast<std::byte>((value >> shift) & 0xffU));
        }
    }

    void text(const std::string& value) {
        u32(static_cast<std::uint32_t>(value.size()));
        for (const char character : value) {
            bytes_.push_back(
                static_cast<std::byte>(static_cast<unsigned char>(character)));
        }
    }

    [[nodiscard]] const Buffer& bytes() const noexcept {
        return bytes_;
    }

private:
    Buffer bytes_;
};

class Reader {
public:
    explicit Reader(std::span<const std::byte> bytes) : bytes_(bytes) {}

    [[nodiscard]] bool u32(std::uint32_t& value) noexcept {
        if (remaining() < 4U) {
            return false;
        }
        value = 0;
        for (unsigned int index = 0; index < 4U; ++index) {
            const auto shift = 8U * index;
            value |= static_cast<std::uint32_t>(
                         byte_value(bytes_[position_++]))
                     << shift;
        }
        return true;
    }

    [[nodiscard]] bool u64(std::uint64_t& value) noexcept {
        if (remaining() < 8U) {
            return false;
        }
        value = 0;
        for (unsigned int index = 0; index < 8U; ++index) {
            const auto shift = 8U * index;
            value |= static_cast<std::uint64_t>(
                         byte_value(bytes_[position_++]))
                     << shift;
        }
        return true;
    }

    [[nodiscard]] bool text(std::string& value) {
        std::uint32_t length = 0;
        if (!u32(length) || length > MaxStringBytes ||
            static_cast<std::size_t>(length) > remaining()) {
            return false;
        }

        value.clear();
        value.reserve(length);
        for (std::uint32_t index = 0; index < length; ++index) {
            value.push_back(static_cast<char>(byte_value(bytes_[position_++])));
        }
        return true;
    }

    [[nodiscard]] bool done() const noexcept {
        return position_ == bytes_.size();
    }

private:
    [[nodiscard]] std::size_t remaining() const noexcept {
        return bytes_.size() - position_;
    }

    std::span<const std::byte> bytes_;
    std::size_t position_{0};
};

[[nodiscard]] bool valid_text(const std::string& value) {
    return !value.empty() && value.size() <= MaxStringBytes &&
           value.find('\0') == std::string::npos;
}

void canonicalize(Snapshot& snapshot) {
    std::sort(snapshot.selection.begin(), snapshot.selection.end());
    std::sort(
        snapshot.executor_levels.begin(),
        snapshot.executor_levels.end(),
        [](const ExecutorLevel& left, const ExecutorLevel& right) {
            return left.executor_id < right.executor_id;
        });
    std::sort(
        snapshot.programmer_values.begin(),
        snapshot.programmer_values.end(),
        [](const ProgrammerValue& left, const ProgrammerValue& right) {
            return left.key < right.key;
        });
}

[[nodiscard]] bool read_count(Reader& reader, std::uint32_t& count) noexcept {
    return reader.u32(count) && count <= MaxItems;
}

} // namespace

Error validate(const Snapshot& snapshot) {
    if (snapshot.workspace.size() > MaxStringBytes ||
        snapshot.page.size() > MaxStringBytes ||
        snapshot.selection.size() > MaxItems ||
        snapshot.executor_levels.size() > MaxItems ||
        snapshot.programmer_values.size() > MaxItems) {
        return Error::TooLarge;
    }

    if (!valid_text(snapshot.workspace) || !valid_text(snapshot.page)) {
        return Error::InvalidSnapshot;
    }

    std::vector<std::uint32_t> selection = snapshot.selection;
    std::sort(selection.begin(), selection.end());
    if (std::adjacent_find(selection.begin(), selection.end()) != selection.end()) {
        return Error::InvalidSnapshot;
    }

    std::vector<std::string> executor_ids;
    executor_ids.reserve(snapshot.executor_levels.size());
    for (const ExecutorLevel& item : snapshot.executor_levels) {
        if (!valid_text(item.executor_id) || !std::isfinite(item.level) ||
            item.level < 0.0 || item.level > 1.0) {
            return Error::InvalidSnapshot;
        }
        executor_ids.push_back(item.executor_id);
    }
    std::sort(executor_ids.begin(), executor_ids.end());
    if (std::adjacent_find(executor_ids.begin(), executor_ids.end()) !=
        executor_ids.end()) {
        return Error::InvalidSnapshot;
    }

    std::vector<std::string> programmer_keys;
    programmer_keys.reserve(snapshot.programmer_values.size());
    for (const ProgrammerValue& item : snapshot.programmer_values) {
        if (!valid_text(item.key) || !std::isfinite(item.value)) {
            return Error::InvalidSnapshot;
        }
        programmer_keys.push_back(item.key);
    }
    std::sort(programmer_keys.begin(), programmer_keys.end());
    if (std::adjacent_find(programmer_keys.begin(), programmer_keys.end()) !=
        programmer_keys.end()) {
        return Error::InvalidSnapshot;
    }

    return Error::None;
}

Result<Buffer> encode(const Snapshot& snapshot) {
    const Error validation = validate(snapshot);
    if (validation != Error::None) {
        return {Buffer{}, validation};
    }

    Snapshot canonical = snapshot;
    canonicalize(canonical);

    Writer payload;
    payload.text(canonical.workspace);
    payload.text(canonical.page);

    payload.u32(static_cast<std::uint32_t>(canonical.selection.size()));
    for (const std::uint32_t selected_id : canonical.selection) {
        payload.u32(selected_id);
    }

    payload.u32(static_cast<std::uint32_t>(canonical.executor_levels.size()));
    for (const ExecutorLevel& item : canonical.executor_levels) {
        payload.text(item.executor_id);
        const double normalized = item.level == 0.0 ? 0.0 : item.level;
        payload.u64(std::bit_cast<std::uint64_t>(normalized));
    }

    payload.u32(static_cast<std::uint32_t>(canonical.programmer_values.size()));
    for (const ProgrammerValue& item : canonical.programmer_values) {
        payload.text(item.key);
        const double normalized = item.value == 0.0 ? 0.0 : item.value;
        payload.u64(std::bit_cast<std::uint64_t>(normalized));
    }

    const Buffer& payload_bytes = payload.bytes();
    if (payload_bytes.size() > MaxEncodedBytes - HeaderSize - ChecksumSize) {
        return {Buffer{}, Error::TooLarge};
    }

    Writer envelope;
    for (const std::byte value : Magic) {
        // The writer's byte order helpers are private to its numeric fields.
        // Append the fixed magic below through the envelope buffer instead.
        (void)value;
    }

    Buffer encoded;
    encoded.reserve(HeaderSize + payload_bytes.size() + ChecksumSize);
    encoded.insert(encoded.end(), Magic.begin(), Magic.end());

    Writer version_and_length;
    version_and_length.u16(CurrentVersion);
    version_and_length.u32(static_cast<std::uint32_t>(payload_bytes.size()));
    const Buffer& header_tail = version_and_length.bytes();
    encoded.insert(encoded.end(), header_tail.begin(), header_tail.end());
    encoded.insert(encoded.end(), payload_bytes.begin(), payload_bytes.end());

    Writer checksum_writer;
    checksum_writer.u32(checksum32(encoded));
    const Buffer& checksum_bytes = checksum_writer.bytes();
    encoded.insert(encoded.end(), checksum_bytes.begin(), checksum_bytes.end());

    return {std::move(encoded), Error::None};
}

Result<Snapshot> decode(std::span<const std::byte> bytes) {
    if (bytes.size() > MaxEncodedBytes) {
        return {Snapshot{}, Error::TooLarge};
    }
    if (bytes.size() < HeaderSize + ChecksumSize) {
        return {Snapshot{}, Error::Malformed};
    }

    for (std::size_t index = 0; index < Magic.size(); ++index) {
        if (bytes[index] != Magic[index]) {
            return {Snapshot{}, Error::Malformed};
        }
    }

    const std::uint16_t version = read_u16_at(bytes, 4U);
    if (version != LegacyVersion && version != CurrentVersion) {
        return {Snapshot{}, Error::UnsupportedVersion};
    }

    const std::uint32_t payload_size = read_u32_at(bytes, 6U);
    const std::size_t actual_payload_size =
        bytes.size() - HeaderSize - ChecksumSize;
    if (static_cast<std::size_t>(payload_size) != actual_payload_size) {
        return {Snapshot{}, Error::Malformed};
    }

    const std::uint32_t expected_checksum =
        read_u32_at(bytes, bytes.size() - ChecksumSize);
    if (checksum32(bytes.first(bytes.size() - ChecksumSize)) !=
        expected_checksum) {
        return {Snapshot{}, Error::ChecksumMismatch};
    }

    Reader reader(bytes.subspan(HeaderSize, payload_size));
    Snapshot snapshot;
    if (!reader.text(snapshot.workspace) || !reader.text(snapshot.page)) {
        return {Snapshot{}, Error::Malformed};
    }

    std::uint32_t count = 0;
    if (!read_count(reader, count)) {
        return {Snapshot{}, Error::Malformed};
    }
    snapshot.selection.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        std::uint32_t selected_id = 0;
        if (!reader.u32(selected_id)) {
            return {Snapshot{}, Error::Malformed};
        }
        snapshot.selection.push_back(selected_id);
    }

    if (!read_count(reader, count)) {
        return {Snapshot{}, Error::Malformed};
    }
    snapshot.executor_levels.reserve(count);
    for (std::uint32_t index = 0; index < count; ++index) {
        ExecutorLevel item;
        std::uint64_t encoded_level = 0;
        if (!reader.text(item.executor_id) || !reader.u64(encoded_level)) {
            return {Snapshot{}, Error::Malformed};
        }
        item.level = std::bit_cast<double>(encoded_level);
        snapshot.executor_levels.push_back(std::move(item));
    }

    if (version == CurrentVersion) {
        if (!read_count(reader, count)) {
            return {Snapshot{}, Error::Malformed};
        }
        snapshot.programmer_values.reserve(count);
        for (std::uint32_t index = 0; index < count; ++index) {
            ProgrammerValue item;
            std::uint64_t encoded_value = 0;
            if (!reader.text(item.key) || !reader.u64(encoded_value)) {
                return {Snapshot{}, Error::Malformed};
            }
            item.value = std::bit_cast<double>(encoded_value);
            snapshot.programmer_values.push_back(std::move(item));
        }
    }

    if (!reader.done()) {
        return {Snapshot{}, Error::Malformed};
    }

    canonicalize(snapshot);
    const Error validation = validate(snapshot);
    if (validation != Error::None) {
        return {Snapshot{}, validation};
    }

    return {std::move(snapshot), Error::None};
}

Result<Snapshot> restore(std::span<const std::byte> bytes) {
    return decode(bytes);
}

AutosaveRing::AutosaveRing(std::size_t slot_count) {
    if (slot_count == 0U || slot_count > MaxAutosaveSlots) {
        return;
    }
    slots_.resize(slot_count);
    valid_ = true;
}

Error AutosaveRing::status() const noexcept {
    return valid_ ? Error::None : Error::InvalidSlotCount;
}

std::size_t AutosaveRing::slot_count() const noexcept {
    return slots_.size();
}

std::size_t AutosaveRing::next_slot() const noexcept {
    return next_;
}

std::uint64_t AutosaveRing::write_count() const noexcept {
    return writes_;
}

std::optional<std::uint64_t> AutosaveRing::slot_generation(
    std::size_t index) const noexcept {
    if (index >= slots_.size() || slots_[index].generation == 0U) {
        return std::nullopt;
    }
    return slots_[index].generation;
}

std::span<const std::byte> AutosaveRing::slot_bytes(
    std::size_t index) const noexcept {
    if (index >= slots_.size() || slots_[index].generation == 0U) {
        return {};
    }
    return {slots_[index].bytes.data(), slots_[index].bytes.size()};
}

Result<std::size_t> AutosaveRing::save(const Snapshot& snapshot) {
    if (!valid_) {
        return {0U, Error::InvalidSlotCount};
    }
    if (writes_ == std::numeric_limits<std::uint64_t>::max()) {
        return {0U, Error::GenerationExhausted};
    }

    Result<Buffer> encoded = encode(snapshot);
    if (!encoded) {
        return {0U, encoded.error};
    }

    const std::size_t written_slot = next_;
    slots_[written_slot].bytes = std::move(encoded.value);
    slots_[written_slot].generation = writes_ + 1U;
    ++writes_;
    next_ = (next_ + 1U) % slots_.size();

    return {written_slot, Error::None};
}

Result<Snapshot> AutosaveRing::restore_latest() const {
    if (!valid_) {
        return {Snapshot{}, Error::InvalidSlotCount};
    }

    bool has_ceiling = false;
    bool tried_any = false;
    std::uint64_t ceiling = 0;
    Error newest_error = Error::NoAutosave;

    for (std::size_t attempt = 0; attempt < slots_.size(); ++attempt) {
        std::size_t candidate = slots_.size();
        std::uint64_t candidate_generation = 0;

        for (std::size_t index = 0; index < slots_.size(); ++index) {
            const std::uint64_t generation = slots_[index].generation;
            if (generation == 0U || (has_ceiling && generation >= ceiling)) {
                continue;
            }
            if (candidate == slots_.size() ||
                generation > candidate_generation) {
                candidate = index;
                candidate_generation = generation;
            }
        }

        if (candidate == slots_.size()) {
            break;
        }

        has_ceiling = true;
        ceiling = candidate_generation;
        Result<Snapshot> restored = restore(slots_[candidate].bytes);
        if (restored) {
            return restored;
        }
        if (!tried_any) {
            newest_error = restored.error;
            tried_any = true;
        }
    }

    return {Snapshot{}, tried_any ? newest_error : Error::NoAutosave};
}

} // namespace lumen::sessave

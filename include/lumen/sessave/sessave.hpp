#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace lumen::sessave {

inline constexpr std::uint16_t CurrentVersion = 2;
inline constexpr std::size_t MaxEncodedBytes = 1024U * 1024U;
inline constexpr std::size_t MaxStringBytes = 1024U;
inline constexpr std::size_t MaxItems = 4096U;
inline constexpr std::size_t MaxAutosaveSlots = 16U;

using Buffer = std::vector<std::byte>;

enum class Error : std::uint8_t {
    None,
    InvalidSnapshot,
    TooLarge,
    Malformed,
    UnsupportedVersion,
    ChecksumMismatch,
    InvalidSlotCount,
    NoAutosave,
    GenerationExhausted
};

template <typename T>
struct Result {
    T value{};
    Error error{Error::None};

    [[nodiscard]] explicit operator bool() const noexcept {
        return error == Error::None;
    }
};

struct ExecutorLevel {
    std::string executor_id;
    double level{0.0};

    friend bool operator==(const ExecutorLevel&, const ExecutorLevel&) = default;
};

struct ProgrammerValue {
    std::string key;
    double value{0.0};

    friend bool operator==(const ProgrammerValue&, const ProgrammerValue&) = default;
};

struct Snapshot {
    std::string workspace;
    std::string page;
    std::vector<std::uint32_t> selection;
    std::vector<ExecutorLevel> executor_levels;
    std::vector<ProgrammerValue> programmer_values;

    friend bool operator==(const Snapshot&, const Snapshot&) = default;
};

// Selection and keyed values are encoded in sorted order. Version 1 snapshots
// migrate on decode with an empty programmer_values collection.
[[nodiscard]] Error validate(const Snapshot& snapshot);
[[nodiscard]] Result<Buffer> encode(const Snapshot& snapshot);
[[nodiscard]] Result<Snapshot> decode(std::span<const std::byte> bytes);
[[nodiscard]] Result<Snapshot> restore(std::span<const std::byte> bytes);

// In-memory rotation model only. It stores encoded buffers and performs no I/O.
class AutosaveRing {
public:
    explicit AutosaveRing(std::size_t slot_count);

    [[nodiscard]] Error status() const noexcept;
    [[nodiscard]] std::size_t slot_count() const noexcept;
    [[nodiscard]] std::size_t next_slot() const noexcept;
    [[nodiscard]] std::uint64_t write_count() const noexcept;
    [[nodiscard]] std::optional<std::uint64_t> slot_generation(
        std::size_t index) const noexcept;
    [[nodiscard]] std::span<const std::byte> slot_bytes(
        std::size_t index) const noexcept;

    [[nodiscard]] Result<std::size_t> save(const Snapshot& snapshot);
    [[nodiscard]] Result<Snapshot> restore_latest() const;

private:
    struct Slot {
        std::uint64_t generation{0};
        Buffer bytes;
    };

    std::vector<Slot> slots_;
    std::size_t next_{0};
    std::uint64_t writes_{0};
    bool valid_{false};
};

} // namespace lumen::sessave

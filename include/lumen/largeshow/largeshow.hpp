#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <vector>

namespace lumen::largeshow {

using SectionId = std::uint32_t;

inline constexpr std::uint16_t kIndexVersion = 1;
inline constexpr std::size_t kMaximumIndexEntries = 1'000'000;

struct ChunkRecord {
    SectionId section_id{};
    std::uint64_t offset{};
    std::uint32_t encoded_size{};
    std::uint32_t decoded_size{};
};

enum class IndexError {
    None,
    InvalidMagic,
    UnsupportedVersion,
    Truncated,
    TooManyEntries,
    SizeMismatch,
    InvalidIndex
};

struct ChunkIndex {
    std::uint16_t version{kIndexVersion};
    std::vector<ChunkRecord> entries;

    const ChunkRecord* find(SectionId section_id) const noexcept;
    IndexError validate() const;
};

struct IndexEncodeResult {
    std::vector<std::byte> bytes;
    IndexError error{IndexError::None};

    bool ok() const noexcept { return error == IndexError::None; }
};

struct IndexDecodeResult {
    ChunkIndex index;
    IndexError error{IndexError::None};

    bool ok() const noexcept { return error == IndexError::None; }
};

IndexEncodeResult encode_index(const ChunkIndex& index);
IndexDecodeResult decode_index(std::span<const std::byte> bytes);

enum class LoadState {
    Unloaded,
    Queued,
    Loading,
    Loaded,
    Failed
};

enum class TransitionResult {
    Applied,
    Noop,
    NotFound,
    InvalidTransition,
    BudgetExceeded
};

struct SectionSnapshot {
    SectionId section_id{};
    std::uint64_t decoded_bytes{};
    LoadState state{LoadState::Unloaded};
};

class LazySectionLoader {
public:
    explicit LazySectionLoader(std::uint64_t memory_budget) noexcept;

    bool register_section(SectionId section_id,
                          std::uint64_t decoded_bytes);

    TransitionResult queue(SectionId section_id);
    TransitionResult begin(SectionId section_id);
    TransitionResult complete(SectionId section_id, bool success);
    TransitionResult cancel(SectionId section_id);
    TransitionResult evict(SectionId section_id);

    std::optional<SectionSnapshot> section(SectionId section_id) const noexcept;

    std::uint64_t memory_budget() const noexcept { return memory_budget_; }
    std::uint64_t loaded_bytes() const noexcept { return loaded_bytes_; }
    std::uint64_t reserved_bytes() const noexcept { return reserved_bytes_; }
    std::uint64_t used_bytes() const noexcept {
        return loaded_bytes_ + reserved_bytes_;
    }
    std::uint64_t remaining_budget() const noexcept {
        return memory_budget_ - used_bytes();
    }
    std::size_t pending_count() const noexcept;

private:
    struct SectionRecord {
        std::uint64_t decoded_bytes{};
        LoadState state{LoadState::Unloaded};
    };

    std::uint64_t memory_budget_{};
    std::uint64_t loaded_bytes_{};
    std::uint64_t reserved_bytes_{};
    std::map<SectionId, SectionRecord> sections_;
};

struct PrefetchPolicy {
    std::uint32_t lookahead{2};
    std::uint32_t max_in_flight{1};
    std::uint64_t max_prefetch_bytes{64U * 1024U * 1024U};
};

std::vector<SectionId> plan_prefetch(const ChunkIndex& index,
                                     SectionId current_section,
                                     const LazySectionLoader& loader,
                                     const PrefetchPolicy& policy);

} // namespace lumen::largeshow

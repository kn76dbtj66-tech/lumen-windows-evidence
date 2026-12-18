#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::copmem {

enum class Kind {
    fact,
    preference,
    decision
};

struct Memory {
    std::uint64_t id = 0;
    Kind kind = Kind::fact;
    std::string key;
    std::string value;
    std::string source;
    std::int64_t timestamp = 0;
    double confidence = 0.0;
    std::optional<std::int64_t> expires_at;
    bool corrected = false;
};

struct RecallResult {
    Memory memory;
    double score = 0.0;
};

class Store {
public:
    explicit Store(double half_life_seconds = 2592000.0);

    std::optional<std::uint64_t> remember(
        Kind kind,
        std::string_view key,
        std::string_view value,
        std::string_view source,
        std::int64_t timestamp,
        double confidence,
        std::optional<std::int64_t> expires_at = std::nullopt);

    bool correct(
        std::uint64_t id,
        std::string_view value,
        std::string_view source,
        std::int64_t timestamp,
        double confidence);

    std::vector<RecallResult> recall(
        std::string_view query,
        std::string_view context,
        std::int64_t now,
        std::size_t limit = 10) const;

    std::size_t expire(std::int64_t now);

    std::string encode() const;
    static std::optional<Store> decode(std::string_view data);

    std::size_t size() const noexcept;
    const std::vector<Memory>& memories() const noexcept;
    double half_life_seconds() const noexcept;

private:
    double half_life_seconds_;
    std::uint64_t next_id_ = 1;
    std::vector<Memory> memories_;
};

} // namespace lumen::copmem

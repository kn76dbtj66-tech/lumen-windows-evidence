#pragma once
// M13.08 Director decision log model. Log only: no Director intelligence,
// no AI inference, no output. Deterministic, standalone C++20.
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::dirlog {

enum class Mode : std::uint8_t { Observe = 0, Suggest = 1, Preview = 2, Apply = 3 };
enum class Verdict : std::uint8_t { Allow = 0, Warn = 1, Block = 2 };
enum class Outcome : std::uint8_t { Pending = 0, Applied = 1, Rejected = 2 };

inline constexpr std::size_t kDefaultCapacity = 512;
inline constexpr std::size_t kMaxCapacity = 100000;
inline constexpr std::size_t kMaxText = 256;

struct Entry {
    std::uint64_t seq{};          // assigned by log, monotonic from 1
    std::int64_t timestamp_ms{};  // caller supplied, >= 0
    Mode mode{Mode::Observe};
    std::string intent;           // non-empty, <= kMaxText
    double confidence{};          // finite, [0,1]
    Verdict verdict{Verdict::Allow};
    Outcome outcome{Outcome::Pending};
    std::string reason;           // may be empty, <= kMaxText
    friend bool operator==(const Entry&, const Entry&) = default;
};

bool is_valid(const Entry& e) noexcept;  // seq ignored; Block+Applied invalid

std::string_view to_string(Mode m) noexcept;
std::string_view to_string(Verdict v) noexcept;
std::string_view to_string(Outcome o) noexcept;
std::optional<Mode> parse_mode(std::string_view s) noexcept;
std::optional<Verdict> parse_verdict(std::string_view s) noexcept;
std::optional<Outcome> parse_outcome(std::string_view s) noexcept;

struct Filter {
    std::optional<Mode> mode;
    std::optional<Verdict> verdict;
    std::optional<Outcome> outcome;
    std::optional<std::int64_t> from_ms;  // inclusive
    std::optional<std::int64_t> to_ms;    // inclusive
    double min_confidence{0.0};
    bool matches(const Entry& e) const noexcept;
};

struct Stats {
    std::size_t total{};      // entries currently in buffer
    std::size_t applied{};
    std::size_t rejected{};
    std::size_t pending{};
    std::size_t blocked{};    // verdict == Block
    std::size_t warned{};
    double accept_rate{};     // applied/(applied+rejected), 0 if none decided
    double avg_confidence{};
    double min_confidence{};
    double max_confidence{};
    std::array<std::size_t, 4> by_mode{};
};

class DecisionLog {
public:
    explicit DecisionLog(std::size_t capacity = kDefaultCapacity);
    std::size_t capacity() const noexcept { return cap_; }
    std::size_t size() const noexcept { return buf_.size(); }
    bool empty() const noexcept { return buf_.empty(); }
    std::uint64_t total_pushed() const noexcept { return total_; }
    std::uint64_t dropped() const noexcept { return dropped_; }  // overwritten by ring
    std::uint64_t next_seq() const noexcept { return next_seq_; }

    // Returns assigned seq, or 0 if invalid (no mutation). Overwrites oldest at capacity.
    std::uint64_t append(Entry e);
    // Keep newest entries; false if capacity 0 or > kMaxCapacity (no mutation).
    bool set_capacity(std::size_t capacity);
    void clear() noexcept;  // entries+counters reset, capacity kept

    const std::vector<Entry>& entries() const noexcept { return buf_; }  // oldest -> newest
    std::optional<Entry> at(std::size_t i) const;                        // 0 = oldest
    std::optional<Entry> latest() const;
    std::optional<Entry> find(std::uint64_t seq) const;

    std::vector<Entry> query(const Filter& f) const;
    std::size_t count(const Filter& f) const noexcept;
    Stats stats() const noexcept;

    std::string export_text() const;  // human-readable, one line per entry
    std::string encode() const;       // round-trippable, escaped
    static std::optional<DecisionLog> decode(std::string_view data);

private:
    std::size_t cap_;
    std::vector<Entry> buf_;
    std::uint64_t next_seq_{1};
    std::uint64_t total_{};
    std::uint64_t dropped_{};
};

}  // namespace lumen::dirlog

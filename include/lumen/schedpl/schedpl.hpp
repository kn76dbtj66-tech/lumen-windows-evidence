#pragma once
// M11.03 scheduler/playlist model. Virtual clock only: no real time, no
// output of any kind (demo guard intact). Distinct from S26.03 `sched`.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::schedpl {

enum class Weekday : std::uint8_t { Mon = 0, Tue, Wed, Thu, Fri, Sat, Sun };
constexpr std::uint8_t weekday_bit(Weekday d) noexcept {
    return static_cast<std::uint8_t>(1u << static_cast<unsigned>(d));
}
constexpr std::uint8_t kAllDays = 0x7F;
constexpr double kDaySeconds = 86400.0;
constexpr double kWeekSeconds = 7.0 * kDaySeconds;

struct ShowItem {
    std::uint32_t id{};
    std::string name;
    double duration_sec{};  // (0, 86400]
    friend bool operator==(const ShowItem&, const ShowItem&) = default;
};

struct ScheduleEntry {
    std::uint32_t id{};
    std::uint32_t item_id{};        // show item (or playlist anchor) to run
    std::uint8_t weekday_mask{};    // bits Mon..Sun, non-zero, only 0x7F
    int start_minute{};             // minute of day [0,1440)
    double duration_sec{};          // (0, 86400], may cross midnight
    int priority{};                 // higher wins when active entries overlap
    bool enabled{true};
    friend bool operator==(const ScheduleEntry&, const ScheduleEntry&) = default;
};

bool is_valid_item(const ShowItem& it) noexcept;
bool is_valid_entry(const ScheduleEntry& e) noexcept;

// Virtual clock: advanced only explicitly by the caller.
struct VirtualClock {
    Weekday weekday{Weekday::Mon};
    double second_of_day{};  // [0,86400)
    bool valid() const noexcept;
    bool advance(double dt_sec) noexcept;  // dt>=0 finite; wraps day/week
    double week_second() const noexcept;   // [0,604800)
};

enum class FadeCurve : std::uint8_t { Linear = 0, Smoothstep = 1 };
struct FadePlan {
    std::uint32_t from_id{};
    std::uint32_t to_id{};
    double duration_sec{};  // >=0; 0 = hard cut
    FadeCurve curve{FadeCurve::Smoothstep};
    struct Gains { double from{}; double to{}; };
    Gains sample(double elapsed_sec) const noexcept;  // clamped
};

struct PlayPosition {
    std::size_t order_index{};   // index into play_order(cycle)
    std::uint32_t item_id{};
    double offset_sec{};         // inside the item
    double remaining_sec{};
    std::uint64_t cycle{};
    bool finished{};             // non-looping and past the end
};

struct Conflict {
    std::uint32_t a_id{};
    std::uint32_t b_id{};
    double overlap_sec{};
};

struct NextScheduled {
    std::uint32_t entry_id{};
    std::uint32_t item_id{};
    double delta_sec{};   // seconds from clock until start, in [0, week)
    Weekday weekday{};
    int start_minute{};
};

class SchedPl {
public:
    bool add_item(ShowItem item);
    bool remove_item(std::uint32_t id);
    bool move_item(std::size_t from, std::size_t to) noexcept;
    const std::vector<ShowItem>& items() const noexcept { return items_; }
    const ShowItem* find_item(std::uint32_t id) const noexcept;
    double total_duration() const noexcept;

    void set_loop(bool v) noexcept { loop_ = v; }
    bool loop() const noexcept { return loop_; }
    void set_shuffle(bool v, std::uint64_t seed = 1) noexcept {
        shuffle_ = v; seed_ = seed;
    }
    bool shuffle() const noexcept { return shuffle_; }
    std::uint64_t seed() const noexcept { return seed_; }
    bool set_fade(double sec, FadeCurve curve = FadeCurve::Smoothstep) noexcept;
    double fade_sec() const noexcept { return fade_sec_; }
    FadeCurve fade_curve() const noexcept { return fade_curve_; }

    // Deterministic play order (item indices) for a cycle. Shuffle uses a
    // seeded xorshift64* Fisher-Yates: same seed+cycle => same order.
    std::vector<std::size_t> play_order(std::uint64_t cycle = 0) const;

    // Position at elapsed virtual seconds from playlist start.
    std::optional<PlayPosition> position_at(double elapsed_sec) const;
    // Item following `item_id` in play order of `cycle` (wraps iff loop).
    std::optional<std::uint32_t> next_item(std::uint32_t item_id,
                                           std::uint64_t cycle = 0) const;
    // Crossfade active at elapsed time (last fade_sec of an item), if any.
    std::optional<FadePlan> fade_at(double elapsed_sec) const;
    std::optional<double> fade_elapsed_at(double elapsed_sec) const;

    bool add_entry(ScheduleEntry entry);
    bool remove_entry(std::uint32_t id);
    const std::vector<ScheduleEntry>& entries() const noexcept { return entries_; }
    // Pairwise overlaps of enabled entries on the week timeline
    // (midnight/week crossing handled by interval splitting).
    std::vector<Conflict> conflicts() const;
    bool has_conflicts() const { return !conflicts().empty(); }
    // Highest-priority enabled entry active at the clock, if any.
    std::optional<ScheduleEntry> active_at(const VirtualClock& clock) const;
    // Next enabled entry start at/after the clock (wraps the week).
    std::optional<NextScheduled> next_scheduled(const VirtualClock& clock) const;

    std::string encode() const;
    static bool decode(std::string_view data, SchedPl& output);

private:
    std::vector<ShowItem> items_;
    std::vector<ScheduleEntry> entries_;
    bool loop_{true};
    bool shuffle_{};
    std::uint64_t seed_{1};
    double fade_sec_{};
    FadeCurve fade_curve_{FadeCurve::Smoothstep};
};

} // namespace lumen::schedpl

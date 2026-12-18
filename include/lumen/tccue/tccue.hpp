#pragma once

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace lumen::tccue {

using Frame = std::int64_t;

struct Rate {
    int nominal_fps{30};
    bool drop_frame{false};

    [[nodiscard]] constexpr bool valid() const noexcept {
        const bool supported = nominal_fps == 24 || nominal_fps == 25 ||
                               nominal_fps == 30 || nominal_fps == 50 ||
                               nominal_fps == 60;
        return supported &&
               (!drop_frame || nominal_fps == 30 || nominal_fps == 60);
    }
};

// Encodes nonnegative frame counts as HH:MM:SS:FF, or HH:MM:SS;FF for
// drop-frame rates. Returns an empty string for invalid rates or out-of-range
// frame counts.
[[nodiscard]] std::string encode(Frame frames, Rate rate);

// Decodes exactly HH:MM:SS:FF or HH:MM:SS;FF, matching the selected rate.
// Invalid fields, skipped drop-frame labels, and mismatched separators return
// std::nullopt.
[[nodiscard]] std::optional<Frame> decode(std::string_view text, Rate rate);

struct Cue {
    std::string id;
    Frame frame{0};
    bool enabled{true};
};

enum class MissedCuePolicy {
    // On a forward jump, only cues at the destination frame fire.
    skip,
    // Every cue crossed by a forward jump fires.
    fire_all,
    // Cues at the latest crossed frame fire; earlier crossed cues are skipped.
    fire_latest
};

struct TriggeredCue {
    std::string cue_id;
    Frame cue_frame{0};
    Frame trigger_frame{0};
    Frame observed_frame{0};
    bool chased{false};
};

class Engine final {
public:
    explicit Engine(Frame preroll_frames = 0,
                    MissedCuePolicy policy = MissedCuePolicy::fire_all);

    // Rejects negative pre-roll. Existing settings are retained on failure.
    [[nodiscard]] bool set_preroll(Frame preroll_frames) noexcept;
    [[nodiscard]] Frame preroll() const noexcept;

    void set_missed_policy(MissedCuePolicy policy) noexcept;
    [[nodiscard]] MissedCuePolicy missed_policy() const noexcept;

    // Chase takes effect when arm() is next called. In chase mode, arming at a
    // position triggers all enabled cues at the latest trigger frame <= that
    // position and marks earlier cues as passed.
    void set_chase(bool enabled) noexcept;
    [[nodiscard]] bool chase() const noexcept;

    // Replaces the cue list if every ID is nonempty and unique and every frame
    // is nonnegative. A successful replacement clears per-arm cue history.
    [[nodiscard]] bool set_cues(std::vector<Cue> cues,
                                std::string* error = nullptr);
    [[nodiscard]] const std::vector<Cue>& cues() const noexcept;

    // Arming starts a new pass and clears history. Optional output receives
    // chase triggers, if any. Negative positions are rejected.
    [[nodiscard]] bool arm(Frame position,
                           std::vector<TriggeredCue>* triggered = nullptr);
    void disarm() noexcept;
    [[nodiscard]] bool armed() const noexcept;

    // Processes a timecode position. Backward movement updates the cursor but
    // never clears cue history; re-arming is required to trigger cues again.
    [[nodiscard]] std::vector<TriggeredCue> update(Frame position);

private:
    [[nodiscard]] Frame trigger_frame(Frame cue_frame) const noexcept;

    std::vector<Cue> cues_;
    std::set<std::string> seen_;
    Frame preroll_frames_{0};
    Frame cursor_{0};
    MissedCuePolicy policy_{MissedCuePolicy::fire_all};
    bool chase_{false};
    bool armed_{false};
};

}  // namespace lumen::tccue

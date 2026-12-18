#include <limits> // coordinator fix
#include "lumen/tccue/tccue.hpp"

#include <algorithm>
#include <cstdint>
#include <set>
#include <utility>
#include <vector>

namespace lumen::tccue {
namespace {

[[nodiscard]] std::uint64_t drop_count(Rate rate) noexcept {
    if (!rate.drop_frame) {
        return 0;
    }
    return rate.nominal_fps == 60 ? 4U : 2U;
}

[[nodiscard]] std::uint64_t max_frame_count(Rate rate) noexcept {
    const std::uint64_t fps = static_cast<std::uint64_t>(rate.nominal_fps);
    const std::uint64_t dropped = drop_count(rate);
    const std::uint64_t frames_per_hour =
        fps * 3600U - dropped * 54U;
    return frames_per_hour * 100U;
}

void append_two_digits(std::string& output, std::uint64_t value) {
    output.push_back(static_cast<char>('0' + (value / 10U) % 10U));
    output.push_back(static_cast<char>('0' + value % 10U));
}

[[nodiscard]] bool parse_two_digits(std::string_view text,
                                    std::size_t position,
                                    std::uint64_t* value) noexcept {
    const char first = text[position];
    const char second = text[position + 1U];
    if (first < '0' || first > '9' || second < '0' || second > '9') {
        return false;
    }
    *value = static_cast<std::uint64_t>(first - '0') * 10U +
             static_cast<std::uint64_t>(second - '0');
    return true;
}

}  // namespace

std::string encode(Frame frames, Rate rate) {
    if (!rate.valid() || frames < 0) {
        return {};
    }

    const std::uint64_t count = static_cast<std::uint64_t>(frames);
    if (count >= max_frame_count(rate)) {
        return {};
    }

    const std::uint64_t fps = static_cast<std::uint64_t>(rate.nominal_fps);
    const std::uint64_t dropped = drop_count(rate);
    std::uint64_t label_frames = count;

    if (rate.drop_frame) {
        const std::uint64_t frames_per_ten_minutes =
            fps * 600U - dropped * 9U;
        const std::uint64_t frames_per_minute = fps * 60U - dropped;
        const std::uint64_t ten_minute_chunks =
            count / frames_per_ten_minutes;
        const std::uint64_t remainder = count % frames_per_ten_minutes;

        label_frames += ten_minute_chunks * dropped * 9U;
        if (remainder >= dropped) {
            label_frames += dropped * ((remainder - dropped) /
                                       frames_per_minute);
        }
    }

    const std::uint64_t frames_per_hour = fps * 3600U;
    const std::uint64_t hours = label_frames / frames_per_hour;
    const std::uint64_t within_hour = label_frames % frames_per_hour;
    const std::uint64_t minutes = within_hour / (fps * 60U);
    const std::uint64_t within_minute = within_hour % (fps * 60U);
    const std::uint64_t seconds = within_minute / fps;
    const std::uint64_t frame = within_minute % fps;

    std::string result;
    result.reserve(11U);
    append_two_digits(result, hours);
    result.push_back(':');
    append_two_digits(result, minutes);
    result.push_back(':');
    append_two_digits(result, seconds);
    result.push_back(rate.drop_frame ? ';' : ':');
    append_two_digits(result, frame);
    return result;
}

std::optional<Frame> decode(std::string_view text, Rate rate) {
    if (!rate.valid() || text.size() != 11U) {
        return std::nullopt;
    }

    const char expected_separator = rate.drop_frame ? ';' : ':';
    if (text[2] != ':' || text[5] != ':' ||
        text[8] != expected_separator) {
        return std::nullopt;
    }

    std::uint64_t hours = 0;
    std::uint64_t minutes = 0;
    std::uint64_t seconds = 0;
    std::uint64_t frame = 0;
    if (!parse_two_digits(text, 0U, &hours) ||
        !parse_two_digits(text, 3U, &minutes) ||
        !parse_two_digits(text, 6U, &seconds) ||
        !parse_two_digits(text, 9U, &frame)) {
        return std::nullopt;
    }

    const std::uint64_t fps = static_cast<std::uint64_t>(rate.nominal_fps);
    if (minutes >= 60U || seconds >= 60U || frame >= fps) {
        return std::nullopt;
    }

    const std::uint64_t dropped = drop_count(rate);
    if (rate.drop_frame && minutes % 10U != 0U && seconds == 0U &&
        frame < dropped) {
        return std::nullopt;
    }

    const std::uint64_t total_minutes = hours * 60U + minutes;
    const std::uint64_t nominal =
        ((hours * 3600U + minutes * 60U + seconds) * fps) + frame;
    const std::uint64_t omitted =
        dropped * (total_minutes - total_minutes / 10U);
    if (nominal < omitted) {
        return std::nullopt;
    }

    const std::uint64_t count = nominal - omitted;
    if (count >= max_frame_count(rate) ||
        count > static_cast<std::uint64_t>(
                    std::numeric_limits<Frame>::max())) {
        return std::nullopt;
    }
    return static_cast<Frame>(count);
}

Engine::Engine(Frame preroll_frames, MissedCuePolicy policy)
    : preroll_frames_(preroll_frames < 0 ? 0 : preroll_frames),
      policy_(policy) {}

bool Engine::set_preroll(Frame preroll_frames) noexcept {
    if (preroll_frames < 0) {
        return false;
    }
    preroll_frames_ = preroll_frames;
    return true;
}

Frame Engine::preroll() const noexcept {
    return preroll_frames_;
}

void Engine::set_missed_policy(MissedCuePolicy policy) noexcept {
    policy_ = policy;
}

MissedCuePolicy Engine::missed_policy() const noexcept {
    return policy_;
}

void Engine::set_chase(bool enabled) noexcept {
    chase_ = enabled;
}

bool Engine::chase() const noexcept {
    return chase_;
}

bool Engine::set_cues(std::vector<Cue> cues, std::string* error) {
    std::set<std::string> ids;
    for (const Cue& cue : cues) {
        if (cue.id.empty()) {
            if (error != nullptr) {
                *error = "cue ID must not be empty";
            }
            return false;
        }
        if (cue.frame < 0) {
            if (error != nullptr) {
                *error = "cue frame must not be negative";
            }
            return false;
        }
        if (!ids.insert(cue.id).second) {
            if (error != nullptr) {
                *error = "cue IDs must be unique";
            }
            return false;
        }
    }

    std::stable_sort(cues.begin(), cues.end(),
                     [](const Cue& left, const Cue& right) {
                         return left.frame < right.frame;
                     });
    cues_ = std::move(cues);
    seen_.clear();
    if (error != nullptr) {
        error->clear();
    }
    return true;
}

const std::vector<Cue>& Engine::cues() const noexcept {
    return cues_;
}

bool Engine::arm(Frame position, std::vector<TriggeredCue>* triggered) {
    if (triggered != nullptr) {
        triggered->clear();
    }
    if (position < 0) {
        return false;
    }

    armed_ = true;
    cursor_ = position;
    seen_.clear();

    if (triggered == nullptr || !chase_) {
        return true;
    }

    Frame latest = -1;
    for (const Cue& cue : cues_) {
        if (!cue.enabled) {
            continue;
        }
        const Frame target = trigger_frame(cue.frame);
        if (target <= position && target > latest) {
            latest = target;
        }
    }

    for (const Cue& cue : cues_) {
        if (!cue.enabled) {
            continue;
        }
        const Frame target = trigger_frame(cue.frame);
        if (target <= position) {
            seen_.insert(cue.id);
            if (target == latest) {
                triggered->push_back(
                    TriggeredCue{cue.id, cue.frame, target, position, true});
            }
        }
    }
    return true;
}

void Engine::disarm() noexcept {
    armed_ = false;
}

bool Engine::armed() const noexcept {
    return armed_;
}

std::vector<TriggeredCue> Engine::update(Frame position) {
    std::vector<TriggeredCue> result;
    if (!armed_ || position < 0) {
        return result;
    }

    if (position <= cursor_) {
        cursor_ = position;
        return result;
    }

    const Frame previous = cursor_;
    cursor_ = position;

    std::vector<std::size_t> crossed;
    Frame latest = -1;
    for (std::size_t index = 0; index < cues_.size(); ++index) {
        const Cue& cue = cues_[index];
        if (!cue.enabled || seen_.contains(cue.id)) {
            continue;
        }
        const Frame target = trigger_frame(cue.frame);
        if (target > previous && target <= position) {
            crossed.push_back(index);
            if (target > latest) {
                latest = target;
            }
        }
    }

    for (const std::size_t index : crossed) {
        seen_.insert(cues_[index].id);
    }

    for (const std::size_t index : crossed) {
        const Cue& cue = cues_[index];
        const Frame target = trigger_frame(cue.frame);
        bool selected = false;

        switch (policy_) {
            case MissedCuePolicy::skip:
                selected = target == position;
                break;
            case MissedCuePolicy::fire_all:
                selected = true;
                break;
            case MissedCuePolicy::fire_latest:
                selected = target == latest;
                break;
            default:
                selected = target == position;
                break;
        }

        if (selected) {
            result.push_back(
                TriggeredCue{cue.id, cue.frame, target, position, false});
        }
    }
    return result;
}

Frame Engine::trigger_frame(Frame cue_frame) const noexcept {
    return cue_frame < preroll_frames_ ? 0 : cue_frame - preroll_frames_;
}

}  // namespace lumen::tccue

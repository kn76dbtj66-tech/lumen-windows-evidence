#include "lumen/schedpl/schedpl.hpp"

#include <algorithm>
#include <cmath>
#include <iomanip>
#include <limits>
#include <numeric>
#include <sstream>

namespace lumen::schedpl {
namespace {

bool finite_pos(double v, double max) noexcept {
    return std::isfinite(v) && v > 0.0 && v <= max;
}

std::uint64_t xorshift64star(std::uint64_t& s) noexcept {
    s ^= s >> 12; s ^= s << 25; s ^= s >> 27;
    return s * 0x2545F4914F6CDD1DULL;
}

// Week-timeline intervals [start,end) in seconds, split at week wrap.
struct Interval { double start; double end; };
std::vector<Interval> entry_intervals(const ScheduleEntry& e) {
    std::vector<Interval> out;
    for (int d = 0; d < 7; ++d) {
        if (!(e.weekday_mask & (1u << d))) continue;
        double s = d * kDaySeconds + e.start_minute * 60.0;
        double end = s + e.duration_sec;
        if (end <= kWeekSeconds) {
            out.push_back({s, end});
        } else {
            out.push_back({s, kWeekSeconds});
            out.push_back({0.0, end - kWeekSeconds});
        }
    }
    return out;
}

std::string escape_name(std::string_view n) {
    std::string o;
    for (char c : n) {
        if (c == '\\' || c == '|' || c == ';' || c == '\n') o += '\\';
        o += (c == '\n' ? 'n' : c);
    }
    return o;
}
bool unescape_name(std::string_view n, std::string& out) {
    out.clear();
    for (std::size_t i = 0; i < n.size(); ++i) {
        if (n[i] == '\\') {
            if (++i >= n.size()) return false;
            out += (n[i] == 'n' ? '\n' : n[i]);
        } else out += n[i];
    }
    return true;
}
std::vector<std::string> split(std::string_view s, char sep) {
    std::vector<std::string> parts;
    std::size_t begin = 0;
    for (std::size_t i = 0; i <= s.size(); ++i) {
        if (i == s.size() || s[i] == sep) {
            // honour backslash escapes for the separator
            std::size_t bs = 0;
            while (i > bs && s[i - 1 - bs] == '\\') ++bs;
            if (i < s.size() && bs % 2 == 1) continue;
            parts.emplace_back(s.substr(begin, i - begin));
            begin = i + 1;
        }
    }
    return parts;
}
template <typename T>
bool parse_num(std::string_view s, T& out) {
    if (s.empty()) return false;
    try {
        std::size_t used = 0;
        if constexpr (std::is_floating_point_v<T>) out = static_cast<T>(std::stod(std::string(s), &used));
        else if constexpr (std::is_signed_v<T>) out = static_cast<T>(std::stoll(std::string(s), &used));
        else out = static_cast<T>(std::stoull(std::string(s), &used));
        return used == s.size();
    } catch (...) { return false; }
}

} // namespace

bool is_valid_item(const ShowItem& it) noexcept {
    return it.id != 0 && !it.name.empty() && it.name.size() <= 128 &&
           finite_pos(it.duration_sec, kDaySeconds);
}
bool is_valid_entry(const ScheduleEntry& e) noexcept {
    return e.id != 0 && e.item_id != 0 && e.weekday_mask != 0 &&
           (e.weekday_mask & ~kAllDays) == 0 &&
           e.start_minute >= 0 && e.start_minute < 1440 &&
           finite_pos(e.duration_sec, kDaySeconds);
}

bool VirtualClock::valid() const noexcept {
    return static_cast<unsigned>(weekday) < 7 && std::isfinite(second_of_day) &&
           second_of_day >= 0.0 && second_of_day < kDaySeconds;
}
double VirtualClock::week_second() const noexcept {
    return static_cast<unsigned>(weekday) * kDaySeconds + second_of_day;
}
bool VirtualClock::advance(double dt) noexcept {
    if (!valid() || !std::isfinite(dt) || dt < 0.0) return false;
    double w = std::fmod(week_second() + dt, kWeekSeconds);
    weekday = static_cast<Weekday>(static_cast<int>(w / kDaySeconds));
    second_of_day = w - static_cast<unsigned>(weekday) * kDaySeconds;
    return true;
}

FadePlan::Gains FadePlan::sample(double elapsed) const noexcept {
    if (!std::isfinite(elapsed) || duration_sec <= 0.0)
        return elapsed >= duration_sec && std::isfinite(elapsed) ? Gains{0, 1} : Gains{1, 0};
    double t = std::clamp(elapsed / duration_sec, 0.0, 1.0);
    if (curve == FadeCurve::Smoothstep) t = t * t * (3.0 - 2.0 * t);
    return {1.0 - t, t};
}

bool SchedPl::add_item(ShowItem item) {
    if (!is_valid_item(item) || find_item(item.id)) return false;
    items_.push_back(std::move(item));
    return true;
}
bool SchedPl::remove_item(std::uint32_t id) {
    auto it = std::find_if(items_.begin(), items_.end(),
                           [&](const ShowItem& i) { return i.id == id; });
    if (it == items_.end()) return false;
    items_.erase(it);
    return true;
}
bool SchedPl::move_item(std::size_t from, std::size_t to) noexcept {
    if (from >= items_.size() || to >= items_.size()) return false;
    ShowItem it = items_[from];
    items_.erase(items_.begin() + static_cast<std::ptrdiff_t>(from));
    items_.insert(items_.begin() + static_cast<std::ptrdiff_t>(to), std::move(it));
    return true;
}
const ShowItem* SchedPl::find_item(std::uint32_t id) const noexcept {
    for (const auto& i : items_) if (i.id == id) return &i;
    return nullptr;
}
double SchedPl::total_duration() const noexcept {
    double t = 0.0;
    for (const auto& i : items_) t += i.duration_sec;
    return t;
}
bool SchedPl::set_fade(double sec, FadeCurve curve) noexcept {
    if (!std::isfinite(sec) || sec < 0.0 || sec > 3600.0) return false;
    fade_sec_ = sec; fade_curve_ = curve;
    return true;
}

std::vector<std::size_t> SchedPl::play_order(std::uint64_t cycle) const {
    std::vector<std::size_t> order(items_.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    if (!shuffle_ || order.size() < 2) return order;
    std::uint64_t s = seed_ ^ (cycle * 0x9E3779B97F4A7C15ULL);
    if (s == 0) s = 0xA0761D6478BD642FULL;
    for (std::size_t i = order.size() - 1; i > 0; --i) {
        std::size_t j = static_cast<std::size_t>(xorshift64star(s) % (i + 1));
        std::swap(order[i], order[j]);
    }
    return order;
}

std::optional<PlayPosition> SchedPl::position_at(double elapsed) const {
    if (items_.empty() || !std::isfinite(elapsed) || elapsed < 0.0) return std::nullopt;
    const double total = total_duration();
    std::uint64_t cycle = 0;
    double within = elapsed;
    if (elapsed >= total) {
        if (!loop_) {
            auto order = play_order(0);
            const ShowItem& last = items_[order.back()];
            return PlayPosition{order.size() - 1, last.id, last.duration_sec, 0.0, 0, true};
        }
        cycle = static_cast<std::uint64_t>(elapsed / total);
        within = elapsed - static_cast<double>(cycle) * total;
        if (within >= total) { within -= total; ++cycle; }  // fp guard
    }
    auto order = play_order(cycle);
    double acc = 0.0;
    for (std::size_t k = 0; k < order.size(); ++k) {
        const ShowItem& it = items_[order[k]];
        if (within < acc + it.duration_sec || k + 1 == order.size()) {
            double off = std::clamp(within - acc, 0.0, it.duration_sec);
            return PlayPosition{k, it.id, off, it.duration_sec - off, cycle, false};
        }
        acc += it.duration_sec;
    }
    return std::nullopt;  // unreachable
}

std::optional<std::uint32_t> SchedPl::next_item(std::uint32_t item_id,
                                                std::uint64_t cycle) const {
    auto order = play_order(cycle);
    for (std::size_t k = 0; k < order.size(); ++k) {
        if (items_[order[k]].id != item_id) continue;
        if (k + 1 < order.size()) return items_[order[k + 1]].id;
        if (loop_ && !order.empty()) return items_[play_order(cycle + 1).front()].id;
        return std::nullopt;
    }
    return std::nullopt;
}

std::optional<FadePlan> SchedPl::fade_at(double elapsed) const {
    if (fade_sec_ <= 0.0 || items_.size() < 2) return std::nullopt;
    auto pos = position_at(elapsed);
    if (!pos || pos->finished || pos->remaining_sec > fade_sec_) return std::nullopt;
    auto nxt = next_item(pos->item_id, pos->cycle);
    if (!nxt || *nxt == pos->item_id) return std::nullopt;
    // Fade cannot exceed either item; clamp to the shorter side known here.
    double dur = std::min(fade_sec_, find_item(pos->item_id)->duration_sec);
    return FadePlan{pos->item_id, *nxt, dur, fade_curve_};
}
std::optional<double> SchedPl::fade_elapsed_at(double elapsed) const {
    auto plan = fade_at(elapsed);
    if (!plan) return std::nullopt;
    auto pos = position_at(elapsed);
    return plan->duration_sec - pos->remaining_sec;
}

bool SchedPl::add_entry(ScheduleEntry entry) {
    if (!is_valid_entry(entry)) return false;
    for (const auto& e : entries_) if (e.id == entry.id) return false;
    entries_.push_back(entry);
    return true;
}
bool SchedPl::remove_entry(std::uint32_t id) {
    auto it = std::find_if(entries_.begin(), entries_.end(),
                           [&](const ScheduleEntry& e) { return e.id == id; });
    if (it == entries_.end()) return false;
    entries_.erase(it);
    return true;
}

std::vector<Conflict> SchedPl::conflicts() const {
    std::vector<Conflict> out;
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (!entries_[i].enabled) continue;
        for (std::size_t j = i + 1; j < entries_.size(); ++j) {
            if (!entries_[j].enabled) continue;
            double overlap = 0.0;
            for (auto a : entry_intervals(entries_[i]))
                for (auto b : entry_intervals(entries_[j]))
                    overlap += std::max(0.0, std::min(a.end, b.end) - std::max(a.start, b.start));
            if (overlap > 0.0) out.push_back({entries_[i].id, entries_[j].id, overlap});
        }
    }
    return out;
}

std::optional<ScheduleEntry> SchedPl::active_at(const VirtualClock& clock) const {
    if (!clock.valid()) return std::nullopt;
    const double w = clock.week_second();
    std::optional<ScheduleEntry> best;
    for (const auto& e : entries_) {
        if (!e.enabled) continue;
        for (auto iv : entry_intervals(e)) {
            if (w >= iv.start && w < iv.end) {
                if (!best || e.priority > best->priority) best = e;
                break;
            }
        }
    }
    return best;
}

std::optional<NextScheduled> SchedPl::next_scheduled(const VirtualClock& clock) const {
    if (!clock.valid()) return std::nullopt;
    const double w = clock.week_second();
    std::optional<NextScheduled> best;
    for (const auto& e : entries_) {
        if (!e.enabled) continue;
        for (int d = 0; d < 7; ++d) {
            if (!(e.weekday_mask & (1u << d))) continue;
            double start = d * kDaySeconds + e.start_minute * 60.0;
            double delta = start - w;
            if (delta < 0.0) delta += kWeekSeconds;
            if (!best || delta < best->delta_sec)
                best = NextScheduled{e.id, e.item_id, delta,
                                     static_cast<Weekday>(d), e.start_minute};
        }
    }
    return best;
}

std::string SchedPl::encode() const {
    std::ostringstream os;
    os << std::setprecision(std::numeric_limits<double>::max_digits10)
       << "LSP1|" << (loop_ ? 1 : 0) << '|' << (shuffle_ ? 1 : 0) << '|' << seed_
       << '|' << fade_sec_ << '|' << static_cast<int>(fade_curve_);
    for (const auto& i : items_)
        os << ";I|" << i.id << '|' << escape_name(i.name) << '|' << i.duration_sec;
    for (const auto& e : entries_)
        os << ";E|" << e.id << '|' << e.item_id << '|'
           << static_cast<int>(e.weekday_mask) << '|' << e.start_minute << '|'
           << e.duration_sec << '|' << e.priority << '|' << (e.enabled ? 1 : 0);
    return os.str();
}

bool SchedPl::decode(std::string_view data, SchedPl& output) {
    auto records = split(data, ';');
    if (records.empty()) return false;
    auto head = split(records[0], '|');
    if (head.size() != 6 || head[0] != "LSP1") return false;
    SchedPl tmp;
    int loop = 0, shuffle = 0, curve = 0;
    if (!parse_num(head[1], loop) || !parse_num(head[2], shuffle) ||
        !parse_num(head[3], tmp.seed_) || !parse_num(head[4], tmp.fade_sec_) ||
        !parse_num(head[5], curve))
        return false;
    if ((loop != 0 && loop != 1) || (shuffle != 0 && shuffle != 1) ||
        (curve != 0 && curve != 1) || !tmp.set_fade(tmp.fade_sec_))
        return false;
    tmp.loop_ = loop == 1; tmp.shuffle_ = shuffle == 1;
    tmp.fade_curve_ = static_cast<FadeCurve>(curve);
    for (std::size_t r = 1; r < records.size(); ++r) {
        auto f = split(records[r], '|');
        if (f.empty()) return false;
        if (f[0] == "I" && f.size() == 4) {
            ShowItem it;
            if (!parse_num(f[1], it.id) || !unescape_name(f[2], it.name) ||
                !parse_num(f[3], it.duration_sec) || !tmp.add_item(std::move(it)))
                return false;
        } else if (f[0] == "E" && f.size() == 8) {
            ScheduleEntry e;
            int mask = 0, enabled = 0;
            if (!parse_num(f[1], e.id) || !parse_num(f[2], e.item_id) ||
                !parse_num(f[3], mask) || !parse_num(f[4], e.start_minute) ||
                !parse_num(f[5], e.duration_sec) || !parse_num(f[6], e.priority) ||
                !parse_num(f[7], enabled) || mask < 0 || mask > 255 ||
                (enabled != 0 && enabled != 1))
                return false;
            e.weekday_mask = static_cast<std::uint8_t>(mask);
            e.enabled = enabled == 1;
            if (!tmp.add_entry(e)) return false;
        } else return false;
    }
    output = std::move(tmp);
    return true;
}

} // namespace lumen::schedpl

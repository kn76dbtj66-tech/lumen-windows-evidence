// LUMEN diag2: DMX monitor analysis implementation. See header.
#include "lumen/diag2/dmx_monitor.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::diag2 {
namespace {

std::string fmt(const char* pattern, double a) {
    char buf[160];
    std::snprintf(buf, sizeof buf, pattern, a);
    return buf;
}

int severityRank(Severity s) {
    switch (s) {
        case Severity::Blocker: return 0;
        case Severity::Warning: return 1;
        case Severity::Info: return 2;
    }
    return 2;
}

}  // namespace

const char* toString(Severity s) {
    switch (s) {
        case Severity::Info: return "info";
        case Severity::Warning: return "warning";
        case Severity::Blocker: return "blocker";
    }
    return "info";
}

const UniverseStats* FrameAnalysis::universe(int id) const {
    for (const auto& u : universes)
        if (u.universe == id) return &u;
    return nullptr;
}

double ChannelActivity::stddev() const { return std::sqrt(std::max(0.0, variance)); }

UniverseStats analyzeUniverse(
    int universe,
    const std::array<std::uint8_t, core::kChannelsPerUniverse>& effective,
    const std::array<std::uint8_t, core::kChannelsPerUniverse>* requested) {
    UniverseStats st;
    st.universe = universe;
    st.histogram.fill(0);
    std::array<std::size_t, 256> valueCounts{};
    valueCounts.fill(0);
    std::uint64_t requestedSum = 0;
    int runStart = -1;
    std::uint8_t runPeak = 0;
    for (int i = 0; i < core::kChannelsPerUniverse; ++i) {
        const std::uint8_t v = effective[std::size_t(i)];
        ++valueCounts[v];
        ++st.histogram[v >> 4];
        st.sum += v;
        if (v == 0) ++st.zero;
        else {
            ++st.active;
            if (v == 255) ++st.full;
            if (runStart < 0) { runStart = i; runPeak = v; }
            else runPeak = std::max(runPeak, v);
        }
        if (v == 0 && runStart >= 0) {
            st.runs.push_back({universe, runStart + 1, i, runPeak});
            runStart = -1;
        }
        if (v > st.peak) { st.peak = v; st.peakChannel = i + 1; }
        if (requested) {
            const std::uint8_t r = (*requested)[std::size_t(i)];
            requestedSum += r;
            if (r > 0) {
                ++st.requestedActive;
                if (v == 0) ++st.suppressed;
                else if (v < r) ++st.attenuated;
            }
        }
    }
    if (runStart >= 0)
        st.runs.push_back({universe, runStart + 1, core::kChannelsPerUniverse, runPeak});
    constexpr double kN = core::kChannelsPerUniverse;
    st.mean = double(st.sum) / kN;
    st.meanActive = st.active ? double(st.sum) / double(st.active) : 0.0;
    double entropy = 0.0;
    for (std::size_t c : valueCounts) {
        if (!c) continue;
        const double p = double(c) / kN;
        entropy -= p * std::log2(p);
    }
    st.entropyBits = entropy;
    if (requested) {
        st.hasRequested = true;
        st.meanRequested = double(requestedSum) / kN;
        st.masterTransmission =
            requestedSum ? double(st.sum) / double(requestedSum) : 1.0;
        // Effective can exceed requested only if caller mixes snapshots;
        // clamp so the documented 0..1 contract always holds.
        st.masterTransmission = std::clamp(st.masterTransmission, 0.0, 1.0);
    }
    return st;
}

FrameAnalysis analyzeFrame(const core::FrameSnapshot& snap) {
    FrameAnalysis fa;
    fa.frame = snap.frame;
    fa.timeSeconds = snap.timeSeconds;
    fa.grandMaster = snap.grandMaster;
    fa.blackout = snap.blackout;
    std::uint64_t sum = 0;
    for (const auto& [id, values] : snap.universes) {
        const auto it = snap.requested.find(id);
        const auto* req = it == snap.requested.end() ? nullptr : &it->second;
        UniverseStats st = analyzeUniverse(id, values, req);
        fa.totalChannels += core::kChannelsPerUniverse;
        fa.totalActive += st.active;
        fa.totalFull += st.full;
        fa.totalSuppressed += st.suppressed;
        sum += st.sum;
        fa.peak = std::max(fa.peak, st.peak);
        if (st.requestedActive > 0) fa.requestedAny = true;
        fa.universes.push_back(std::move(st));
    }
    fa.mean = fa.totalChannels ? double(sum) / double(fa.totalChannels) : 0.0;
    fa.allZero = fa.totalActive == 0;
    fa.darkWhileRequested = fa.allZero && fa.requestedAny;
    return fa;
}

FrameDiff diffFrames(const core::FrameSnapshot& before,
                     const core::FrameSnapshot& after,
                     std::size_t maxListedChanges) {
    FrameDiff d;
    std::uint64_t absSum = 0;
    std::vector<ChannelChange> all;
    // Union of universe ids, sorted (std::map iteration already is).
    std::vector<int> ids;
    for (const auto& [id, _] : before.universes) ids.push_back(id);
    for (const auto& [id, _] : after.universes)
        if (!before.universes.count(id)) ids.push_back(id);
    std::sort(ids.begin(), ids.end());
    static const std::array<std::uint8_t, core::kChannelsPerUniverse> kZero{};
    for (int id : ids) {
        const auto bi = before.universes.find(id);
        const auto ai = after.universes.find(id);
        const auto& b = bi == before.universes.end() ? kZero : bi->second;
        const auto& a = ai == after.universes.end() ? kZero : ai->second;
        d.comparedChannels += core::kChannelsPerUniverse;
        for (int i = 0; i < core::kChannelsPerUniverse; ++i) {
            const int bv = b[std::size_t(i)], av = a[std::size_t(i)];
            if (bv == av) continue;
            const int delta = av - bv;
            ++d.changed;
            if (delta > 0) ++d.increased; else ++d.decreased;
            if (bv == 0) ++d.turnedOn;
            if (av == 0) ++d.turnedOff;
            absSum += std::uint64_t(std::abs(delta));
            if (std::abs(delta) > d.maxAbsDelta) {
                d.maxAbsDelta = std::abs(delta);
                d.maxDeltaAt = {id, i + 1, std::uint8_t(av)};
            }
            all.push_back({id, i + 1, std::uint8_t(bv), std::uint8_t(av)});
        }
    }
    d.meanAbsDelta = d.comparedChannels
                         ? double(absSum) / double(d.comparedChannels) : 0.0;
    d.meanAbsDeltaChanged = d.changed ? double(absSum) / double(d.changed) : 0.0;
    std::sort(all.begin(), all.end(), [](const ChannelChange& x, const ChannelChange& y) {
        const int dx = std::abs(x.delta()), dy = std::abs(y.delta());
        if (dx != dy) return dx > dy;
        if (x.universe != y.universe) return x.universe < y.universe;
        return x.channel < y.channel;
    });
    d.truncated = all.size() > maxListedChanges;
    if (all.size() > maxListedChanges) all.resize(maxListedChanges);
    d.changes = std::move(all);
    return d;
}

// ---- DmxMonitor -----------------------------------------------------------

FrameAnalysis DmxMonitor::observe(const core::FrameSnapshot& snap) {
    FrameAnalysis fa = analyzeFrame(snap);
    if (prev_) lastDiff_ = diffFrames(*prev_, snap);
    prev_ = snap;
    latest_ = fa;
    ++frames_;
    for (const auto& [id, values] : snap.universes) {
        auto& cells = cells_[id];
        for (int i = 0; i < core::kChannelsPerUniverse; ++i) {
            Cell& cell = cells[std::size_t(i)];
            ChannelActivity& s = cell.stats;
            const std::uint8_t v = values[std::size_t(i)];
            if (!cell.seen) {
                cell.seen = true;
                s.universe = id;
                s.channel = i + 1;
                s.minValue = s.maxValue = v;
                s.firstSeenSeconds = snap.timeSeconds;
                s.lastChangeSeconds = snap.timeSeconds;
            }
            if (s.observations > 0 && v != s.current) {
                const int delta = int(v) - int(s.current);
                const int sign = delta > 0 ? 1 : -1;
                if (cell.lastDeltaSign != 0 && sign != cell.lastDeltaSign)
                    ++s.directionReversals;
                cell.lastDeltaSign = sign;
                ++s.changes;
                s.totalAbsDelta += std::uint64_t(std::abs(delta));
                // Never move lastChange backwards on out-of-order input.
                s.lastChangeSeconds = std::max(s.lastChangeSeconds, snap.timeSeconds);
            }
            s.current = v;
            s.minValue = std::min(s.minValue, v);
            s.maxValue = std::max(s.maxValue, v);
            ++s.observations;
            // Welford online mean/variance.
            const double d1 = double(v) - s.mean;
            s.mean += d1 / double(s.observations);
            cell.m2 += d1 * (double(v) - s.mean);
            s.variance = cell.m2 / double(s.observations);
        }
    }
    return fa;
}

void DmxMonitor::reset() {
    cells_.clear();
    prev_.reset();
    latest_.reset();
    lastDiff_.reset();
    frames_ = 0;
}

std::optional<ChannelActivity> DmxMonitor::channelStats(int universe,
                                                         int channel) const {
    if (channel < 1 || channel > core::kChannelsPerUniverse) return std::nullopt;
    const auto it = cells_.find(universe);
    if (it == cells_.end()) return std::nullopt;
    const Cell& cell = it->second[std::size_t(channel - 1)];
    if (!cell.seen) return std::nullopt;
    return cell.stats;
}

std::vector<ChannelActivity> DmxMonitor::topMovers(std::size_t n) const {
    std::vector<ChannelActivity> out;
    for (const auto& [_, cells] : cells_)
        for (const Cell& cell : cells)
            if (cell.seen && cell.stats.changes > 0) out.push_back(cell.stats);
    std::sort(out.begin(), out.end(), [](const ChannelActivity& a, const ChannelActivity& b) {
        if (a.totalAbsDelta != b.totalAbsDelta) return a.totalAbsDelta > b.totalAbsDelta;
        if (a.changes != b.changes) return a.changes > b.changes;
        if (a.universe != b.universe) return a.universe < b.universe;
        return a.channel < b.channel;
    });
    if (out.size() > n) out.resize(n);
    return out;
}

std::vector<ChannelActivity> DmxMonitor::stuckChannels(double nowSeconds) const {
    std::vector<ChannelActivity> out;
    for (const auto& [_, cells] : cells_)
        for (const Cell& cell : cells) {
            const ChannelActivity& s = cell.stats;
            if (cell.seen && s.current != 0 && s.observations > 1 &&
                nowSeconds - s.lastChangeSeconds >= opts_.stuckSeconds)
                out.push_back(s);
        }
    std::sort(out.begin(), out.end(), [](const ChannelActivity& a, const ChannelActivity& b) {
        if (a.lastChangeSeconds != b.lastChangeSeconds)
            return a.lastChangeSeconds < b.lastChangeSeconds;
        if (a.universe != b.universe) return a.universe < b.universe;
        return a.channel < b.channel;
    });
    return out;
}

std::vector<ChannelActivity> DmxMonitor::flickeringChannels() const {
    std::vector<ChannelActivity> out;
    for (const auto& [_, cells] : cells_)
        for (const Cell& cell : cells) {
            const ChannelActivity& s = cell.stats;
            if (cell.seen && s.directionReversals >= opts_.flickerMinReversals &&
                s.reversalRate() >= opts_.flickerMinReversalRate)
                out.push_back(s);
        }
    std::sort(out.begin(), out.end(), [](const ChannelActivity& a, const ChannelActivity& b) {
        if (a.directionReversals != b.directionReversals)
            return a.directionReversals > b.directionReversals;
        if (a.universe != b.universe) return a.universe < b.universe;
        return a.channel < b.channel;
    });
    return out;
}

std::vector<Issue> DmxMonitor::issues(double nowSeconds) const {
    std::vector<Issue> out;
    if (latest_) {
        const FrameAnalysis& fa = *latest_;
        if (fa.darkWhileRequested) {
            out.push_back({Severity::Blocker, "dmx.dark_while_requested",
                           fa.blackout
                               ? "Output is blacked out while a look is requested"
                               : "Output is dark while a look is requested "
                                 "(grand master at " +
                                     fmt("%.0f%%", fa.grandMaster * 100.0) + "?)",
                           0, 0});
        } else if (fa.allZero && fa.totalChannels > 0) {
            out.push_back({Severity::Info, "dmx.all_zero",
                           "All channels are at zero (nothing requested)", 0, 0});
        }
        for (const UniverseStats& u : fa.universes) {
            const double fullFrac =
                double(u.full) / double(core::kChannelsPerUniverse);
            if (fullFrac > opts_.saturationFraction)
                out.push_back({Severity::Warning, "dmx.saturation",
                               "Universe " + std::to_string(u.universe) + ": " +
                                   std::to_string(u.full) +
                                   " channels pinned at 255 (" +
                                   fmt("%.0f%%", fullFrac * 100.0) + ")",
                               u.universe, 0});
            if (u.hasRequested && u.suppressed > 0 && !fa.darkWhileRequested)
                out.push_back({Severity::Info, "dmx.suppressed_by_master",
                               "Universe " + std::to_string(u.universe) + ": " +
                                   std::to_string(u.suppressed) +
                                   " requested channels suppressed to zero by "
                                   "grand master / blackout",
                               u.universe, 0});
        }
        if (lastDiff_ && frames_ > 1 &&
            lastDiff_->changedFraction() > opts_.rapidChangeFraction)
            out.push_back({Severity::Info, "dmx.rapid_change",
                           fmt("%.0f%%", lastDiff_->changedFraction() * 100.0) +
                               " of channels changed in the last frame "
                               "(snap / blackout / chase?)",
                           0, 0});
    }
    const auto stuck = stuckChannels(nowSeconds);
    for (std::size_t i = 0; i < stuck.size() && i < opts_.maxIssuesPerCode; ++i) {
        const ChannelActivity& s = stuck[i];
        out.push_back({Severity::Warning, "dmx.stuck_channel",
                       "U" + std::to_string(s.universe) + "." +
                           std::to_string(s.channel) + " held at " +
                           std::to_string(s.current) + " unchanged for " +
                           fmt("%.0f s", nowSeconds - s.lastChangeSeconds) +
                           " (stuck or intentionally parked?)",
                       s.universe, s.channel});
    }
    if (stuck.size() > opts_.maxIssuesPerCode)
        out.push_back({Severity::Warning, "dmx.stuck_channel.more",
                       std::to_string(stuck.size() - opts_.maxIssuesPerCode) +
                           " further stuck channels not listed",
                       0, 0});
    const auto flicker = flickeringChannels();
    for (std::size_t i = 0; i < flicker.size() && i < opts_.maxIssuesPerCode; ++i) {
        const ChannelActivity& s = flicker[i];
        out.push_back({Severity::Warning, "dmx.flicker",
                       "U" + std::to_string(s.universe) + "." +
                           std::to_string(s.channel) + " oscillating: " +
                           std::to_string(s.directionReversals) +
                           " direction reversals over " +
                           std::to_string(s.changes) + " changes",
                       s.universe, s.channel});
    }
    if (flicker.size() > opts_.maxIssuesPerCode)
        out.push_back({Severity::Warning, "dmx.flicker.more",
                       std::to_string(flicker.size() - opts_.maxIssuesPerCode) +
                           " further flickering channels not listed",
                       0, 0});
    std::sort(out.begin(), out.end(), [](const Issue& a, const Issue& b) {
        if (severityRank(a.severity) != severityRank(b.severity))
            return severityRank(a.severity) < severityRank(b.severity);
        if (a.universe != b.universe) return a.universe < b.universe;
        if (a.channel != b.channel) return a.channel < b.channel;
        return a.code < b.code;
    });
    return out;
}

}  // namespace lumen::diag2

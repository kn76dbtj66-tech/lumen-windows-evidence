#include "lumen/reliability/fault_injection.hpp"

#include <algorithm>

namespace lumen::reliability {
namespace {
// splitmix64: tiny deterministic RNG, identical across platforms/runs.
std::uint64_t splitmix64(std::uint64_t& state) {
    std::uint64_t z = (state += 0x9E3779B97F4A7C15ull);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
    return z ^ (z >> 31);
}
} // namespace

void FaultInjector::arm(const std::string& point, FaultKind kind, int times,
                        std::int64_t delayMs) {
    Arm a;
    a.kind = kind;
    a.remaining = times;
    a.delayMs = delayMs;
    arms_[point] = a;
}

void FaultInjector::armRate(const std::string& point, FaultKind kind,
                            int ratePermille, std::uint64_t seed) {
    Arm a;
    a.kind = kind;
    a.ratePermille = std::clamp(ratePermille, 0, 1000);
    a.rngState = seed ^ fnv1a64(point); // same seed, independent per point
    arms_[point] = a;
}

void FaultInjector::disarm(const std::string& point) { arms_.erase(point); }

void FaultInjector::reset() {
    arms_.clear();
    hits_.clear();
    fired_.clear();
}

std::optional<FiredFault> FaultInjector::decide(const std::string& point) {
    if (!enabled_) return std::nullopt;
    ++hits_[point];
    auto it = arms_.find(point);
    if (it == arms_.end()) return std::nullopt;
    Arm& a = it->second;
    bool fire = false;
    if (a.ratePermille >= 0)
        fire = static_cast<int>(splitmix64(a.rngState) % 1000) < a.ratePermille;
    else if (a.remaining != 0) {
        fire = true;
        if (a.remaining > 0 && --a.remaining == 0) {
            const FiredFault f{point, a.kind, a.delayMs};
            arms_.erase(it);
            ++fired_[point];
            return f;
        }
    }
    if (!fire) return std::nullopt;
    ++fired_[point];
    return FiredFault{point, a.kind, a.delayMs};
}

std::optional<FiredFault> FaultInjector::checkpoint(const std::string& point) {
    auto f = decide(point);
    if (f && f->kind == FaultKind::Throw) throw FaultError(point);
    return f;
}

bool FaultInjector::applyToBuffer(const std::string& point, std::string& buffer) {
    auto f = decide(point);
    if (!f) return false;
    switch (f->kind) {
        case FaultKind::Drop: buffer.clear(); return true;
        case FaultKind::Truncate:
            buffer.resize(buffer.size() / 2);
            return true;
        case FaultKind::Corrupt:
            if (buffer.empty()) return false;
            // Deterministic corruption: flip every 7th byte.
            for (std::size_t i = 0; i < buffer.size(); i += 7)
                buffer[i] = static_cast<char>(buffer[i] ^ 0xFF);
            return true;
        default: return false; // Fail/Throw/Delay don't mutate buffers
    }
}

std::uint64_t FaultInjector::hits(const std::string& point) const {
    auto it = hits_.find(point);
    return it == hits_.end() ? 0 : it->second;
}
std::uint64_t FaultInjector::fired(const std::string& point) const {
    auto it = fired_.find(point);
    return it == fired_.end() ? 0 : it->second;
}
std::uint64_t FaultInjector::totalFired() const {
    std::uint64_t n = 0;
    for (const auto& [k, v] : fired_) (void)k, n += v;
    return n;
}
std::vector<std::string> FaultInjector::armedPoints() const {
    std::vector<std::string> out;
    for (const auto& [k, v] : arms_) (void)v, out.push_back(k);
    return out;
}

FaultInjector& globalFaults() {
    static FaultInjector inj; // disabled by default, see header
    return inj;
}

} // namespace lumen::reliability

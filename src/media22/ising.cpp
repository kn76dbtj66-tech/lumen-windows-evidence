// LUMEN media22 — Ising lattice MOCK implementation. See ising.hpp.
#include "lumen/media22/ising.hpp"

#include <algorithm>
#include <cmath>
#include <queue>

namespace lumen::media22 {
namespace {
bool finite(double v) { return std::isfinite(v); }
std::uint64_t splitmix64(std::uint64_t& state) {
    std::uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}
} // namespace

std::string isingMockDisclaimer() {
    return "Ising lattice mock only: virtual preview, no materials or "
           "sensor claim and no physical output.";
}

IsingLattice::IsingLattice(const IsingConfig& config) : config_(config) {
    valid_ = config_.width >= 4 && config_.width <= 256 &&
             config_.height >= 4 && config_.height <= 256 &&
             std::size_t(config_.width) * std::size_t(config_.height) <= 65536 &&
             finite(config_.temperature) && config_.temperature > 0 &&
             config_.temperature <= 10 && finite(config_.coupling) &&
             config_.coupling > 0 && config_.coupling <= 5 &&
             finite(config_.field) && std::abs(config_.field) <= 5 &&
             finite(config_.upFraction) && config_.upFraction >= 0 &&
             config_.upFraction <= 1;
    if (valid_) reset(config_.seed, config_.init);
}

double IsingLattice::nextUnit() {
    return double(splitmix64(rngState_) >> 11) * (1.0 / 9007199254740992.0);
}

std::size_t IsingLattice::index(int x, int y) const {
    const int w = config_.width, h = config_.height;
    const int xx = ((x % w) + w) % w;
    const int yy = ((y % h) + h) % h;
    return std::size_t(yy) * std::size_t(w) + std::size_t(xx);
}

void IsingLattice::reset(std::uint64_t seed, IsingInit init) {
    if (!valid_) return;
    config_.seed = seed;
    config_.init = init;
    rngState_ = seed ? seed : 0x123456789ULL;
    sweeps_ = attempted_ = accepted_ = 0;
    spins_.assign(std::size_t(config_.width) * std::size_t(config_.height), 1);
    for (int y = 0; y < config_.height; ++y) {
        for (int x = 0; x < config_.width; ++x) {
            std::int8_t s = 1;
            switch (init) {
                case IsingInit::AllUp: s = 1; break;
                case IsingInit::AllDown: s = -1; break;
                case IsingInit::Checkerboard:
                    s = ((x + y) % 2 == 0) ? 1 : -1;
                    break;
                case IsingInit::Random:
                    s = nextUnit() < config_.upFraction ? 1 : -1;
                    break;
            }
            spins_[index(x, y)] = s;
        }
    }
}

bool IsingLattice::setTemperature(double temperature) {
    if (!valid_ || !finite(temperature) || temperature <= 0 || temperature > 10)
        return false;
    config_.temperature = temperature;
    return true;
}

bool IsingLattice::setField(double field) {
    if (!valid_ || !finite(field) || std::abs(field) > 5) return false;
    config_.field = field;
    return true;
}

bool IsingLattice::setSpin(int x, int y, int spin) {
    if (!valid_ || (spin != 1 && spin != -1)) return false;
    spins_[index(x, y)] = std::int8_t(spin);
    return true;
}

int IsingLattice::spinAt(int x, int y) const {
    if (!valid_) return 0;
    return spins_[index(x, y)];
}

double IsingLattice::deltaEnergyForFlip(int x, int y) const {
    if (!valid_) return 0;
    const double s = spinAt(x, y);
    const double neighbours = spinAt(x + 1, y) + spinAt(x - 1, y) +
                              spinAt(x, y + 1) + spinAt(x, y - 1);
    // E contribution -J*s*sum(neighbours) - h*s flips sign.
    return 2.0 * s * (config_.coupling * neighbours + config_.field);
}

double IsingLattice::energy() const {
    if (!valid_) return 0;
    double bondSum = 0, spinSum = 0;
    for (int y = 0; y < config_.height; ++y) {
        for (int x = 0; x < config_.width; ++x) {
            const double s = spinAt(x, y);
            spinSum += s;
            // Right + down bonds only: each bond counted once.
            bondSum += s * (spinAt(x + 1, y) + spinAt(x, y + 1));
        }
    }
    return -config_.coupling * bondSum - config_.field * spinSum;
}

double IsingLattice::magnetization() const {
    if (!valid_ || spins_.empty()) return 0;
    double sum = 0;
    for (std::int8_t s : spins_) sum += s;
    return sum / double(spins_.size());
}

void IsingLattice::sweep(int count) {
    if (!valid_ || count <= 0) return;
    const std::size_t n = spins_.size();
    for (int sweepIdx = 0; sweepIdx < count; ++sweepIdx) {
        for (std::size_t attempt = 0; attempt < n; ++attempt) {
            const int x = int(nextUnit() * config_.width) % config_.width;
            const int y = int(nextUnit() * config_.height) % config_.height;
            ++attempted_;
            const double dE = deltaEnergyForFlip(x, y);
            if (dE <= 0 || nextUnit() < std::exp(-dE / config_.temperature)) {
                spins_[index(x, y)] = std::int8_t(-spins_[index(x, y)]);
                ++accepted_;
            }
        }
        ++sweeps_;
    }
}

IsingStats IsingLattice::stats() const {
    IsingStats out;
    if (!valid_) return out;
    const double n = double(spins_.size());
    out.energy = energy();
    out.energyPerSpin = out.energy / n;
    out.magnetization = magnetization();
    out.absMagnetization = std::abs(out.magnetization);
    std::size_t up = 0;
    for (std::int8_t s : spins_) up += (s > 0);
    out.upFraction = double(up) / n;
    const double p = out.upFraction;
    out.binaryEntropy =
        (p <= 0 || p >= 1)
            ? 0
            : -(p * std::log2(p) + (1 - p) * std::log2(1 - p));
    std::size_t unlike = 0;
    for (int y = 0; y < config_.height; ++y)
        for (int x = 0; x < config_.width; ++x) {
            unlike += spinAt(x, y) != spinAt(x + 1, y);
            unlike += spinAt(x, y) != spinAt(x, y + 1);
        }
    out.domainWallFraction = double(unlike) / (2.0 * n);
    // Largest same-spin cluster, BFS with toroidal wrap.
    std::vector<char> seen(spins_.size(), 0);
    std::size_t largest = 0;
    std::queue<std::pair<int, int>> queue;
    for (int y = 0; y < config_.height; ++y) {
        for (int x = 0; x < config_.width; ++x) {
            if (seen[index(x, y)]) continue;
            const int spin = spinAt(x, y);
            std::size_t size = 0;
            seen[index(x, y)] = 1;
            queue.emplace(x, y);
            while (!queue.empty()) {
                const auto [cx, cy] = queue.front();
                queue.pop();
                ++size;
                const int dx[4] = {1, -1, 0, 0};
                const int dy[4] = {0, 0, 1, -1};
                for (int dir = 0; dir < 4; ++dir) {
                    const int nx = cx + dx[dir], ny = cy + dy[dir];
                    const std::size_t ni = index(nx, ny);
                    if (!seen[ni] && spinAt(nx, ny) == spin) {
                        seen[ni] = 1;
                        queue.emplace(nx, ny);
                    }
                }
            }
            largest = std::max(largest, size);
        }
    }
    out.largestClusterFraction = double(largest) / n;
    out.sweeps = sweeps_;
    out.attemptedFlips = attempted_;
    out.acceptedFlips = accepted_;
    out.acceptanceRate =
        attempted_ ? double(accepted_) / double(attempted_) : 0;
    return out;
}

std::uint64_t IsingLattice::checksum() const {
    std::uint64_t hash = 1469598103934665603ULL;
    auto mix = [&hash](std::uint64_t v) {
        hash ^= v;
        hash *= 1099511628211ULL;
    };
    mix(std::uint64_t(config_.width));
    mix(std::uint64_t(config_.height));
    for (std::int8_t s : spins_) mix(s > 0 ? 1 : 2);
    return hash;
}

ledvideo::Frame IsingLattice::render() const {
    if (!valid_) return {};
    ledvideo::Frame frame(config_.width, config_.height);
    for (int y = 0; y < config_.height; ++y)
        for (int x = 0; x < config_.width; ++x)
            frame.set(x, y,
                      spinAt(x, y) > 0
                          ? ledvideo::Pixel{34, 211, 238, 255}   // cyan
                          : ledvideo::Pixel{38, 40, 84, 255});   // indigo
    frame.sourceId = "media22-ising-mock";
    return frame;
}

double IsingLattice::criticalTemperature(double coupling) {
    if (!finite(coupling) || coupling <= 0) return 0;
    return 2.0 * coupling / std::log(1.0 + std::sqrt(2.0));
}

double IsingLattice::spontaneousMagnetization(double temperature,
                                              double coupling) {
    if (!finite(temperature) || !finite(coupling) || temperature <= 0 ||
        coupling <= 0)
        return 0;
    if (temperature >= criticalTemperature(coupling)) return 0;
    const double sinhTerm = std::sinh(2.0 * coupling / temperature);
    const double inner = 1.0 - std::pow(sinhTerm, -4.0);
    return inner <= 0 ? 0 : std::pow(inner, 1.0 / 8.0);
}

IsingSuggestion IsingLattice::suggestTemperatureForMagnetization(
    double targetAbs) const {
    IsingSuggestion out;
    out.temperature = config_.temperature;
    out.criticalTemperature = criticalTemperature(config_.coupling);
    if (!valid_ || !finite(targetAbs) || targetAbs < 0 || targetAbs > 1) {
        out.rationale = "invalid target; keeping current temperature";
        return out;
    }
    if (targetAbs <= 0.001) {
        out.temperature = std::min(10.0, 1.5 * out.criticalTemperature);
        out.confidence = config_.field == 0 ? 0.85 : 0.4;
        out.rationale =
            "above Onsager Tc the spontaneous magnetisation vanishes";
        return out;
    }
    if (targetAbs >= 0.999) {
        out.temperature = 0.05 * out.criticalTemperature;
        out.confidence = 0.6;
        out.rationale = "near-saturated order needs T far below Tc";
        return out;
    }
    // Bisection: spontaneousMagnetization decreases with T on (0, Tc).
    double lo = 1e-4, hi = out.criticalTemperature;
    for (int iter = 0; iter < 80; ++iter) {
        const double mid = 0.5 * (lo + hi);
        if (spontaneousMagnetization(mid, config_.coupling) > targetAbs)
            lo = mid;
        else
            hi = mid;
    }
    out.temperature = 0.5 * (lo + hi);
    // Finite lattices round the transition; a field breaks the symmetry
    // the Onsager formula assumes.
    const double sizeFactor =
        std::min(1.0, double(std::min(config_.width, config_.height)) / 64.0);
    out.confidence = (config_.field == 0 ? 0.9 : 0.45) * (0.5 + 0.5 * sizeFactor);
    out.rationale =
        "inverted Onsager spontaneous magnetisation (zero-field, "
        "thermodynamic limit); finite lattice will round it";
    return out;
}

} // namespace lumen::media22

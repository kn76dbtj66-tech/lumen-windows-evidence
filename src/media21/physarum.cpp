// LUMEN media21 — Physarum agent MOCK implementation. See header.
#include "lumen/media21/physarum.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::media21 {
namespace {
constexpr double kPi = 3.14159265358979323846;
bool finite(double v) { return std::isfinite(v); }
double wrap(double v, double period) {
    double r = std::fmod(v, period);
    if (r < 0) r += period;
    return r;
}
int wrapIndex(int v, int period) {
    int r = v % period;
    return r < 0 ? r + period : r;
}
} // namespace

std::string physarumMockDisclaimer() {
    return "mock only: deterministic virtual Physarum agents; no biological "
           "claim, no sensor input and no physical output";
}

Physarum::Physarum(const PhysarumConfig& config) : config_(config) {
    const auto& c = config_;
    valid_ = c.width >= 8 && c.width <= 256 && c.height >= 8 && c.height <= 256 &&
             std::size_t(c.width) * std::size_t(c.height) <= 65536 &&
             c.agents >= 1 && c.agents <= 100000 && finite(c.sensorAngle) &&
             c.sensorAngle > 0 && c.sensorAngle <= kPi && finite(c.sensorDistance) &&
             c.sensorDistance > 0 && c.sensorDistance <= 64 && finite(c.turnAngle) &&
             c.turnAngle > 0 && c.turnAngle <= kPi && finite(c.stepLength) &&
             c.stepLength > 0 && c.stepLength <= 8 && finite(c.deposit) &&
             c.deposit >= 0 && finite(c.decay) && c.decay >= 0 && c.decay < 1 &&
             finite(c.diffusion) && c.diffusion >= 0 && c.diffusion <= 1 &&
             finite(c.jitter) && c.jitter >= 0 && c.jitter <= 1;
    if (!valid_) return;
    trail_.assign(std::size_t(c.width) * std::size_t(c.height), 0.0);
    reset(c.seed);
}

double Physarum::nextUnit() { // splitmix64
    std::uint64_t z = (rngState_ += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    z ^= z >> 31;
    return double(z >> 11) * (1.0 / 9007199254740992.0);
}

void Physarum::reset(std::uint64_t seed) {
    if (!valid_) return;
    rngState_ = seed ? seed : 1;
    steps_ = 0;
    std::fill(trail_.begin(), trail_.end(), 0.0);
    agents_.resize(std::size_t(config_.agents));
    for (auto& a : agents_) {
        a.x = nextUnit() * config_.width;
        a.y = nextUnit() * config_.height;
        a.heading = nextUnit() * 2.0 * kPi;
    }
}

void Physarum::seedRing(double cx, double cy, double radius) {
    if (!valid_ || !finite(cx) || !finite(cy) || !finite(radius) || radius < 0) return;
    for (auto& a : agents_) {
        const double t = nextUnit() * 2.0 * kPi;
        a.x = wrap(cx + radius * std::cos(t), config_.width);
        a.y = wrap(cy + radius * std::sin(t), config_.height);
        a.heading = t + kPi / 2.0; // tangential
    }
}

void Physarum::seedDisc(double cx, double cy, double radius) {
    if (!valid_ || !finite(cx) || !finite(cy) || !finite(radius) || radius < 0) return;
    for (auto& a : agents_) {
        const double t = nextUnit() * 2.0 * kPi;
        const double r = radius * std::sqrt(nextUnit());
        a.x = wrap(cx + r * std::cos(t), config_.width);
        a.y = wrap(cy + r * std::sin(t), config_.height);
        a.heading = nextUnit() * 2.0 * kPi;
    }
}

bool Physarum::addFood(const PhysarumFood& food) {
    if (!valid_ || !finite(food.x) || !finite(food.y) || !finite(food.radius) ||
        food.radius <= 0 || !finite(food.strength)) {
        return false;
    }
    food_.push_back(food);
    return true;
}

void Physarum::addTrailPuff(double cx, double cy, double radius, double amount) {
    if (!valid_ || !finite(cx) || !finite(cy) || !finite(radius) || radius <= 0 ||
        !finite(amount)) {
        return;
    }
    const int r = int(std::ceil(radius * 3.0));
    for (int dy = -r; dy <= r; ++dy) {
        for (int dx = -r; dx <= r; ++dx) {
            const double d2 = double(dx * dx + dy * dy);
            const double w = std::exp(-d2 / (2.0 * radius * radius));
            if (w < 1e-4) continue;
            const int x = wrapIndex(int(std::floor(cx)) + dx, config_.width);
            const int y = wrapIndex(int(std::floor(cy)) + dy, config_.height);
            trail_[std::size_t(y) * std::size_t(config_.width) + std::size_t(x)] +=
                amount * w;
        }
    }
}

double Physarum::trailAt(int x, int y) const {
    if (!valid_) return 0;
    return trail_[std::size_t(wrapIndex(y, config_.height)) *
                      std::size_t(config_.width) +
                  std::size_t(wrapIndex(x, config_.width))];
}

double Physarum::sampleTrail(double x, double y) const {
    if (!valid_ || !finite(x) || !finite(y)) return 0;
    const double wx = wrap(x - 0.5, config_.width);
    const double wy = wrap(y - 0.5, config_.height);
    const int x0 = int(std::floor(wx)), y0 = int(std::floor(wy));
    const double fx = wx - x0, fy = wy - y0;
    const double a = trailAt(x0, y0), b = trailAt(x0 + 1, y0);
    const double c = trailAt(x0, y0 + 1), d = trailAt(x0 + 1, y0 + 1);
    return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
}

double Physarum::sense(double x, double y, double heading) const {
    const double sx = x + config_.sensorDistance * std::cos(heading);
    const double sy = y + config_.sensorDistance * std::sin(heading);
    double value = sampleTrail(sx, sy);
    for (const auto& f : food_) { // toroidal distance to attractant
        double dx = std::abs(wrap(sx, config_.width) - wrap(f.x, config_.width));
        double dy = std::abs(wrap(sy, config_.height) - wrap(f.y, config_.height));
        dx = std::min(dx, config_.width - dx);
        dy = std::min(dy, config_.height - dy);
        value += f.strength *
                 std::exp(-(dx * dx + dy * dy) / (2.0 * f.radius * f.radius));
    }
    return value;
}

void Physarum::step(int count) {
    if (!valid_ || count <= 0) return;
    const int w = config_.width, h = config_.height;
    std::vector<double> blurred(trail_.size());
    for (int s = 0; s < count; ++s) {
        for (auto& a : agents_) {
            const double centre = sense(a.x, a.y, a.heading);
            const double left = sense(a.x, a.y, a.heading - config_.sensorAngle);
            const double right = sense(a.x, a.y, a.heading + config_.sensorAngle);
            if (centre >= left && centre >= right) {
                // keep heading
            } else if (left > right) {
                a.heading -= config_.turnAngle;
            } else if (right > left) {
                a.heading += config_.turnAngle;
            } else { // equal side sensors: deterministic coin flip
                a.heading += (nextUnit() < 0.5 ? -1.0 : 1.0) * config_.turnAngle;
            }
            if (config_.jitter > 0) {
                a.heading += (nextUnit() * 2.0 - 1.0) * config_.jitter;
            }
            a.x = wrap(a.x + config_.stepLength * std::cos(a.heading), w);
            a.y = wrap(a.y + config_.stepLength * std::sin(a.heading), h);
            const int ix = wrapIndex(int(std::floor(a.x)), w);
            const int iy = wrapIndex(int(std::floor(a.y)), h);
            trail_[std::size_t(iy) * std::size_t(w) + std::size_t(ix)] +=
                config_.deposit;
        }
        // Diffuse (3x3 mean mix) then decay, both toroidal.
        const double mix = config_.diffusion;
        for (int y = 0; y < h; ++y) {
            for (int x = 0; x < w; ++x) {
                double sum = 0;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx) sum += trailAt(x + dx, y + dy);
                const std::size_t i = std::size_t(y) * std::size_t(w) + std::size_t(x);
                blurred[i] = trail_[i] * (1.0 - mix) + (sum / 9.0) * mix;
            }
        }
        const double keep = 1.0 - config_.decay;
        for (std::size_t i = 0; i < trail_.size(); ++i) trail_[i] = blurred[i] * keep;
        ++steps_;
    }
}

PhysarumStats Physarum::stats(double coverageThreshold) const {
    PhysarumStats out;
    out.steps = steps_;
    if (!valid_ || trail_.empty()) return out;
    std::size_t covered = 0;
    double wx = 0, wy = 0;
    for (int y = 0; y < config_.height; ++y) {
        for (int x = 0; x < config_.width; ++x) {
            const double v = trail_[std::size_t(y) * std::size_t(config_.width) +
                                    std::size_t(x)];
            out.totalTrail += v;
            out.maxTrail = std::max(out.maxTrail, v);
            if (v > coverageThreshold) ++covered;
            wx += v * (x + 0.5);
            wy += v * (y + 0.5);
        }
    }
    out.meanTrail = out.totalTrail / double(trail_.size());
    out.coverage = double(covered) / double(trail_.size());
    if (out.totalTrail > 0) {
        out.centroidX = wx / out.totalTrail;
        out.centroidY = wy / out.totalTrail;
    }
    if (out.maxTrail > 0) { // 16-bin histogram entropy, normalised
        double bins[16] = {};
        for (double v : trail_) {
            const int b = std::clamp(int(v / out.maxTrail * 16.0), 0, 15);
            bins[b] += 1.0;
        }
        double entropy = 0;
        for (double count : bins) {
            if (count <= 0) continue;
            const double p = count / double(trail_.size());
            entropy -= p * std::log2(p);
        }
        out.entropy = entropy / 4.0; // log2(16)
    }
    if (!agents_.empty()) {
        double sx = 0, sy = 0;
        for (const auto& a : agents_) {
            sx += std::cos(a.heading);
            sy += std::sin(a.heading);
        }
        out.coherence =
            std::sqrt(sx * sx + sy * sy) / double(agents_.size());
    }
    return out;
}

std::uint64_t Physarum::trailChecksum() const {
    std::uint64_t hash = 1469598103934665603ULL;
    for (double v : trail_) {
        const auto q = std::uint64_t(std::llround(v * 1000.0));
        for (int i = 0; i < 8; ++i) {
            hash ^= (q >> (i * 8)) & 0xffULL;
            hash *= 1099511628211ULL;
        }
    }
    return hash;
}

ledvideo::Frame Physarum::render(double exposure) const {
    if (!valid_) return {};
    const double exp = finite(exposure) && exposure > 0 ? exposure : 1.0;
    ledvideo::Frame frame(config_.width, config_.height, {10, 12, 18, 255});
    for (int y = 0; y < config_.height; ++y) {
        for (int x = 0; x < config_.width; ++x) {
            const double t = 1.0 - std::exp(-trailAt(x, y) * 0.08 * exp);
            auto channel = [](double v) {
                return std::uint8_t(std::clamp(v, 0.0, 255.0));
            };
            frame.set(x, y,
                      {channel(10 + 225 * t * t), channel(12 + 200 * t),
                       channel(18 + 237 * std::sqrt(t)), 255});
        }
    }
    for (const auto& f : food_) {
        frame.set(wrapIndex(int(std::floor(f.x)), config_.width),
                  wrapIndex(int(std::floor(f.y)), config_.height),
                  {245, 158, 11, 255});
    }
    return frame;
}

PhysarumSuggestion Physarum::suggestForCoverage(double target) const {
    PhysarumSuggestion out;
    out.sensorAngle = config_.sensorAngle;
    out.sensorDistance = config_.sensorDistance;
    out.decay = config_.decay;
    out.deposit = config_.deposit;
    if (!valid_ || !finite(target)) {
        out.rationale = "invalid simulation or target; keep current parameters";
        return out;
    }
    const double clampedTarget = std::clamp(target, 0.0, 1.0);
    const double coverage = stats().coverage;
    const double error = clampedTarget - coverage;
    if (std::abs(error) < 0.02) {
        out.confidence = 0.9;
        out.rationale = "coverage already near target; keep parameters";
        return out;
    }
    if (error > 0) { // want more spread: persist trail, sense wider
        out.decay = std::max(0.0, config_.decay * (1.0 - error));
        out.deposit = config_.deposit * (1.0 + error);
        out.sensorAngle = std::min(kPi, config_.sensorAngle * (1.0 + 0.5 * error));
        out.rationale = "coverage below target: lower decay, raise deposit, "
                        "widen sensor angle (suggest-only)";
    } else { // want tighter networks: decay faster, sense nearer
        out.decay = std::min(0.95, config_.decay + (-error) * 0.2);
        out.sensorDistance = std::max(1.0, config_.sensorDistance * (1.0 + error * 0.5));
        out.rationale = "coverage above target: raise decay, shorten sensor "
                        "distance (suggest-only)";
    }
    out.confidence = std::clamp(0.85 - std::abs(error) * 0.5, 0.1, 0.85);
    return out;
}

} // namespace lumen::media21

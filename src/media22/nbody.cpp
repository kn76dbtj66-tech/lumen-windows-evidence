// LUMEN media22 — N-body MOCK implementation. See nbody.hpp.
#include "lumen/media22/nbody.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::media22 {
namespace {
constexpr double kPi = 3.14159265358979323846;
bool finite(double v) { return std::isfinite(v); }
bool finiteVec(NBodyVec2 v) { return finite(v.x) && finite(v.y); }
std::uint64_t splitmix64(std::uint64_t& state) {
    std::uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}
} // namespace

std::string nbodyMockDisclaimer() {
    return "N-body mock only: virtual preview, no ephemeris or physics "
           "claim and no physical output.";
}

NBodySystem::NBodySystem(const NBodyConfig& config) : config_(config) {
    valid_ = finite(config_.gravitationalConstant) &&
             config_.gravitationalConstant > 0 &&
             config_.gravitationalConstant <= 100 &&
             finite(config_.softening) && config_.softening >= 0 &&
             config_.softening <= 10 && finite(config_.timeStep) &&
             config_.timeStep > 0 && config_.timeStep <= 1 &&
             config_.maxBodies >= 2 && config_.maxBodies <= 1024;
}

bool NBodySystem::addBody(const NBodyBody& body) {
    if (!valid_ || bodies_.size() >= config_.maxBodies ||
        !finiteVec(body.position) || !finiteVec(body.velocity) ||
        !finite(body.mass) || body.mass <= 0)
        return false;
    bodies_.push_back(body);
    return true;
}

bool NBodySystem::removeBody(std::size_t index) {
    if (!valid_ || index >= bodies_.size()) return false;
    bodies_.erase(bodies_.begin() + std::ptrdiff_t(index));
    return true;
}

void NBodySystem::clear() {
    bodies_.clear();
    time_ = 0;
    steps_ = 0;
}

bool NBodySystem::setTimeStep(double dt) {
    if (!valid_ || !finite(dt) || dt <= 0 || dt > 1) return false;
    config_.timeStep = dt;
    return true;
}

bool NBodySystem::loadBinaryPreset(double separation, double massEach) {
    if (!valid_ || !finite(separation) || separation <= 0 ||
        !finite(massEach) || massEach <= 0)
        return false;
    // Circular orbit: each body at d/2, speed sqrt(G*m/(2d)).
    const double speed =
        std::sqrt(config_.gravitationalConstant * massEach / (2 * separation));
    bodies_ = {{{-separation / 2, 0}, {0, -speed}, massEach},
               {{separation / 2, 0}, {0, speed}, massEach}};
    time_ = 0;
    steps_ = 0;
    return true;
}

bool NBodySystem::loadRingPreset(int count, double radius,
                                 double centralMass, double bodyMass) {
    if (!valid_ || count < 1 ||
        std::size_t(count) + 1 > config_.maxBodies || !finite(radius) ||
        radius <= 0 || !finite(centralMass) || centralMass <= 0 ||
        !finite(bodyMass) || bodyMass <= 0)
        return false;
    const double speed =
        std::sqrt(config_.gravitationalConstant * centralMass / radius);
    std::vector<NBodyBody> bodies;
    bodies.reserve(std::size_t(count) + 1);
    NBodyVec2 momentum;
    for (int i = 0; i < count; ++i) {
        const double a = 2 * kPi * double(i) / double(count);
        NBodyBody body{{radius * std::cos(a), radius * std::sin(a)},
                       {-speed * std::sin(a), speed * std::cos(a)},
                       bodyMass};
        momentum.x += bodyMass * body.velocity.x;
        momentum.y += bodyMass * body.velocity.y;
        bodies.push_back(body);
    }
    bodies.insert(bodies.begin(),
                  {{0, 0},
                   {-momentum.x / centralMass, -momentum.y / centralMass},
                   centralMass});
    bodies_ = std::move(bodies);
    time_ = 0;
    steps_ = 0;
    return true;
}

bool NBodySystem::loadDiscPreset(int count, double radius,
                                 double centralMass, double bodyMass,
                                 std::uint64_t seed) {
    if (!valid_ || count < 1 ||
        std::size_t(count) + 1 > config_.maxBodies || !finite(radius) ||
        radius <= 0 || !finite(centralMass) || centralMass <= 0 ||
        !finite(bodyMass) || bodyMass <= 0)
        return false;
    std::uint64_t state = seed ? seed : 0x9e3779b97f4a7c15ULL;
    auto unit = [&state]() {
        return double(splitmix64(state) >> 11) * (1.0 / 9007199254740992.0);
    };
    std::vector<NBodyBody> bodies;
    bodies.reserve(std::size_t(count) + 1);
    NBodyVec2 momentum;
    for (int i = 0; i < count; ++i) {
        const double r = radius * (0.15 + 0.85 * std::sqrt(unit()));
        const double a = 2 * kPi * unit();
        const double speed =
            std::sqrt(config_.gravitationalConstant * centralMass / r);
        NBodyBody body{{r * std::cos(a), r * std::sin(a)},
                       {-speed * std::sin(a), speed * std::cos(a)},
                       bodyMass};
        momentum.x += bodyMass * body.velocity.x;
        momentum.y += bodyMass * body.velocity.y;
        bodies.push_back(body);
    }
    bodies.insert(bodies.begin(),
                  {{0, 0},
                   {-momentum.x / centralMass, -momentum.y / centralMass},
                   centralMass});
    bodies_ = std::move(bodies);
    time_ = 0;
    steps_ = 0;
    return true;
}

void NBodySystem::recenter() {
    if (!valid_ || bodies_.empty()) return;
    const auto diag = diagnostics();
    for (auto& body : bodies_) {
        body.position.x -= diag.centerOfMass.x;
        body.position.y -= diag.centerOfMass.y;
        body.velocity.x -= diag.centerOfMassVelocity.x;
        body.velocity.y -= diag.centerOfMassVelocity.y;
    }
}

std::vector<NBodyVec2> NBodySystem::accelerations() const {
    std::vector<NBodyVec2> acc(bodies_.size());
    if (!valid_) return acc;
    const double eps2 = config_.softening * config_.softening;
    for (std::size_t i = 0; i < bodies_.size(); ++i) {
        for (std::size_t j = 0; j < bodies_.size(); ++j) {
            if (i == j) continue;
            const double dx = bodies_[j].position.x - bodies_[i].position.x;
            const double dy = bodies_[j].position.y - bodies_[i].position.y;
            const double r2 = dx * dx + dy * dy + eps2;
            const double inv = config_.gravitationalConstant * bodies_[j].mass /
                               (r2 * std::sqrt(r2));
            acc[i].x += dx * inv;
            acc[i].y += dy * inv;
        }
    }
    return acc;
}

bool NBodySystem::step(int count) {
    if (!valid_ || bodies_.empty() || count < 1 || count > 1000000)
        return false;
    const double dt = config_.timeStep;
    for (int s = 0; s < count; ++s) {
        auto acc = accelerations();
        for (std::size_t i = 0; i < bodies_.size(); ++i) {
            bodies_[i].velocity.x += 0.5 * dt * acc[i].x;
            bodies_[i].velocity.y += 0.5 * dt * acc[i].y;
            bodies_[i].position.x += dt * bodies_[i].velocity.x;
            bodies_[i].position.y += dt * bodies_[i].velocity.y;
        }
        acc = accelerations();
        for (std::size_t i = 0; i < bodies_.size(); ++i) {
            bodies_[i].velocity.x += 0.5 * dt * acc[i].x;
            bodies_[i].velocity.y += 0.5 * dt * acc[i].y;
        }
        time_ += dt;
        ++steps_;
    }
    return true;
}

NBodyDiagnostics NBodySystem::diagnostics() const {
    NBodyDiagnostics out;
    out.time = time_;
    out.steps = steps_;
    out.bodies = bodies_.size();
    if (!valid_ || bodies_.empty()) return out;
    const double eps2 = config_.softening * config_.softening;
    for (const auto& body : bodies_) {
        out.totalMass += body.mass;
        out.kineticEnergy +=
            0.5 * body.mass *
            (body.velocity.x * body.velocity.x +
             body.velocity.y * body.velocity.y);
        out.angularMomentum +=
            body.mass * (body.position.x * body.velocity.y -
                         body.position.y * body.velocity.x);
        out.linearMomentum.x += body.mass * body.velocity.x;
        out.linearMomentum.y += body.mass * body.velocity.y;
        out.centerOfMass.x += body.mass * body.position.x;
        out.centerOfMass.y += body.mass * body.position.y;
        out.maxSpeed = std::max(
            out.maxSpeed, std::hypot(body.velocity.x, body.velocity.y));
    }
    out.centerOfMass.x /= out.totalMass;
    out.centerOfMass.y /= out.totalMass;
    out.centerOfMassVelocity = {out.linearMomentum.x / out.totalMass,
                                out.linearMomentum.y / out.totalMass};
    double weightedR2 = 0;
    for (const auto& body : bodies_) {
        const double dx = body.position.x - out.centerOfMass.x;
        const double dy = body.position.y - out.centerOfMass.y;
        weightedR2 += body.mass * (dx * dx + dy * dy);
    }
    out.rmsRadius = std::sqrt(weightedR2 / out.totalMass);
    bool havePair = false;
    for (std::size_t i = 0; i < bodies_.size(); ++i) {
        for (std::size_t j = i + 1; j < bodies_.size(); ++j) {
            const double dx = bodies_[j].position.x - bodies_[i].position.x;
            const double dy = bodies_[j].position.y - bodies_[i].position.y;
            const double dist = std::hypot(dx, dy);
            if (!havePair || dist < out.minPairDistance) {
                out.minPairDistance = dist;
                havePair = true;
            }
            out.potentialEnergy -=
                config_.gravitationalConstant * bodies_[i].mass *
                bodies_[j].mass / std::sqrt(dist * dist + eps2);
        }
    }
    out.totalEnergy = out.kineticEnergy + out.potentialEnergy;
    out.virialRatio = out.potentialEnergy != 0
                          ? 2 * out.kineticEnergy /
                                std::abs(out.potentialEnergy)
                          : 0;
    return out;
}

std::uint64_t NBodySystem::checksum() const {
    std::uint64_t hash = 1469598103934665603ULL;
    auto mix = [&hash](std::int64_t v) {
        hash ^= std::uint64_t(v);
        hash *= 1099511628211ULL;
    };
    mix(std::int64_t(bodies_.size()));
    for (const auto& body : bodies_) {
        mix(std::llround(body.position.x * 1e6));
        mix(std::llround(body.position.y * 1e6));
        mix(std::llround(body.velocity.x * 1e6));
        mix(std::llround(body.velocity.y * 1e6));
        mix(std::llround(body.mass * 1e6));
    }
    return hash;
}

ledvideo::Frame NBodySystem::render(int width, int height,
                                    double worldRadius) const {
    if (!valid_ || !finite(worldRadius) || worldRadius <= 0) return {};
    width = std::clamp(width, 16, 1024);
    height = std::clamp(height, 16, 1024);
    ledvideo::Frame frame(width, height, {17, 19, 24, 255});
    auto toPx = [&](NBodyVec2 p, int& px, int& py) {
        px = int(std::lround((p.x / worldRadius * 0.5 + 0.5) * (width - 1)));
        py = int(std::lround((0.5 - p.y / worldRadius * 0.5) * (height - 1)));
    };
    for (const auto& body : bodies_) {
        int px = 0, py = 0;
        toPx(body.position, px, py);
        const int discR =
            std::clamp(int(std::lround(1 + std::sqrt(body.mass))), 1, 12);
        for (int dy = -discR; dy <= discR; ++dy)
            for (int dx = -discR; dx <= discR; ++dx)
                if (dx * dx + dy * dy <= discR * discR)
                    frame.set(px + dx, py + dy, {34, 211, 238, 255});
    }
    if (!bodies_.empty()) {
        int px = 0, py = 0;
        toPx(diagnostics().centerOfMass, px, py);
        for (int d = -3; d <= 3; ++d) {
            frame.set(px + d, py, {245, 158, 11, 255});
            frame.set(px, py + d, {245, 158, 11, 255});
        }
    }
    frame.sourceId = "media22-nbody-mock";
    return frame;
}

NBodySuggestion NBodySystem::suggestTimeStep() const {
    NBodySuggestion out;
    out.timeStep = config_.timeStep;
    if (!valid_ || bodies_.size() < 2) {
        out.rationale = "fewer than two bodies; keeping configured dt";
        return out;
    }
    double best = 1.0;
    for (std::size_t i = 0; i < bodies_.size(); ++i) {
        for (std::size_t j = i + 1; j < bodies_.size(); ++j) {
            const double dx = bodies_[j].position.x - bodies_[i].position.x;
            const double dy = bodies_[j].position.y - bodies_[i].position.y;
            const double dist =
                std::max(std::hypot(dx, dy), config_.softening);
            const double pairMass = bodies_[i].mass + bodies_[j].mass;
            // 2% of the pair dynamical time sqrt(d^3 / (G*M)).
            const double dynamical =
                0.02 * std::sqrt(dist * dist * dist /
                                 (config_.gravitationalConstant * pairMass));
            const double relSpeed =
                std::hypot(bodies_[j].velocity.x - bodies_[i].velocity.x,
                           bodies_[j].velocity.y - bodies_[i].velocity.y);
            const double crossing =
                relSpeed > 0 ? 0.05 * dist / relSpeed : 1.0;
            best = std::min({best, dynamical, crossing});
        }
    }
    out.timeStep = std::clamp(best, 1e-6, 1.0);
    out.confidence = bodies_.size() <= 64 ? 0.85 : 0.65;
    out.rationale =
        "2% of closest-pair dynamical time, capped by 5% crossing time; "
        "close encounters may still need less";
    return out;
}

} // namespace lumen::media22

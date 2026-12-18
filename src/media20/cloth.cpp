#include "lumen/media20/cloth.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::media20 {
namespace {
ClothVec3 add(ClothVec3 a, ClothVec3 b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
ClothVec3 sub(ClothVec3 a, ClothVec3 b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
ClothVec3 scale(ClothVec3 a, double s) { return {a.x * s, a.y * s, a.z * s}; }
double length(ClothVec3 a) { return std::sqrt(a.x * a.x + a.y * a.y + a.z * a.z); }
bool finite3(ClothVec3 v) {
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}
}  // namespace

std::string clothMockDisclaimer() {
    return "cloth mock only: deterministic Verlet preview, no physical-"
           "fabric claim and no physical output; suggested iteration "
           "count is never auto-applied";
}

ClothSim::ClothSim(const ClothConfig& config) : config_(config) {
    config_.nx = std::clamp(config_.nx, 2, 128);
    config_.ny = std::clamp(config_.ny, 2, 128);
    if (config_.nx * config_.ny > 16384) config_.ny = 16384 / config_.nx;
    valid_ = std::isfinite(config_.spacing) && config_.spacing > 0 &&
             finite3(config_.origin) && finite3(config_.gravity);
    config_.damping = std::clamp(config_.damping, 0.0, 0.999);
    config_.stiffness = std::clamp(config_.stiffness, 0.001, 1.0);
    const std::size_t n = static_cast<std::size_t>(config_.nx * config_.ny);
    pos_.resize(n);
    for (int iy = 0; iy < config_.ny; ++iy)
        for (int ix = 0; ix < config_.nx; ++ix)
            pos_[index(ix, iy)] = {config_.origin.x + ix * config_.spacing,
                                   config_.origin.y - iy * config_.spacing,
                                   config_.origin.z};
    initial_ = pos_;
    prev_ = pos_;
    pinned_.assign(n, 0);
    if (config_.pinTopRow)
        for (int ix = 0; ix < config_.nx; ++ix) pinned_[index(ix, 0)] = 1;
    auto link = [&](int ax, int ay, int bx, int by, ClothConstraintKind kind) {
        if (ax < 0 || ay < 0 || ax >= config_.nx || ay >= config_.ny ||
            bx < 0 || by < 0 || bx >= config_.nx || by >= config_.ny)
            return;
        const std::size_t a = index(ax, ay), b = index(bx, by);
        cons_.push_back({a, b, length(sub(pos_[a], pos_[b])), kind});
    };
    for (int iy = 0; iy < config_.ny; ++iy)
        for (int ix = 0; ix < config_.nx; ++ix) {
            link(ix, iy, ix + 1, iy, ClothConstraintKind::Structural);
            link(ix, iy, ix, iy + 1, ClothConstraintKind::Structural);
            if (config_.shearConstraints) {
                link(ix, iy, ix + 1, iy + 1, ClothConstraintKind::Shear);
                link(ix + 1, iy, ix, iy + 1, ClothConstraintKind::Shear);
            }
            if (config_.bendConstraints) {
                link(ix, iy, ix + 2, iy, ClothConstraintKind::Bend);
                link(ix, iy, ix, iy + 2, ClothConstraintKind::Bend);
            }
        }
}

bool ClothSim::pinned(std::size_t i) const {
    return i < pinned_.size() && pinned_[i] != 0;
}
void ClothSim::setPinned(std::size_t i, bool pin) {
    if (i < pinned_.size()) pinned_[i] = pin ? 1 : 0;
}
void ClothSim::setVelocity(ClothVec3 v) {
    if (!finite3(v) || lastDt_ <= 0) {
        // Before the first step, encode velocity against a nominal dt
        // by storing it for the first integration via prev offset at
        // 60 Hz; step() uses (pos-prev) directly, so this is exact
        // only when the first dt is 1/60 — documented mock behaviour.
        if (finite3(v))
            for (std::size_t i = 0; i < pos_.size(); ++i)
                prev_[i] = sub(pos_[i], scale(v, 1.0 / 60.0));
        return;
    }
    for (std::size_t i = 0; i < pos_.size(); ++i)
        prev_[i] = sub(pos_[i], scale(v, lastDt_));
}
void ClothSim::displace(std::size_t i, ClothVec3 delta) {
    if (i >= pos_.size() || !finite3(delta)) return;
    pos_[i] = add(pos_[i], delta);
    prev_[i] = add(prev_[i], delta);
}
void ClothSim::reset() {
    pos_ = initial_;
    prev_ = initial_;
    steps_ = 0;
    lastDt_ = 0;
}

void ClothSim::step(double dt, int iterations, ClothVec3 wind,
                    const std::vector<ClothSphere>& colliders) {
    if (!valid_ || !std::isfinite(dt) || dt <= 0 || !finite3(wind)) return;
    iterations = std::clamp(iterations, 1, 64);
    const ClothVec3 accel = add(config_.gravity, wind);
    const double retain = 1.0 - config_.damping;
    for (std::size_t i = 0; i < pos_.size(); ++i) {
        if (pinned_[i]) {
            prev_[i] = pos_[i];
            continue;
        }
        const ClothVec3 vel = scale(sub(pos_[i], prev_[i]), retain);
        prev_[i] = pos_[i];
        pos_[i] = add(add(pos_[i], vel), scale(accel, dt * dt));
    }
    for (int it = 0; it < iterations; ++it) {
        for (const ClothConstraint& c : cons_) {
            const bool pa = pinned_[c.a] != 0, pb = pinned_[c.b] != 0;
            if (pa && pb) continue;
            const ClothVec3 delta = sub(pos_[c.b], pos_[c.a]);
            const double dist = length(delta);
            if (dist < 1e-12) continue;
            const double diff = (dist - c.restLength) / dist *
                                config_.stiffness;
            if (!pa && !pb) {
                pos_[c.a] = add(pos_[c.a], scale(delta, 0.5 * diff));
                pos_[c.b] = sub(pos_[c.b], scale(delta, 0.5 * diff));
            } else if (pa) {
                pos_[c.b] = sub(pos_[c.b], scale(delta, diff));
            } else {
                pos_[c.a] = add(pos_[c.a], scale(delta, diff));
            }
        }
        for (const ClothSphere& s : colliders) {
            if (!(s.radius > 0) || !finite3(s.center)) continue;
            for (std::size_t i = 0; i < pos_.size(); ++i) {
                if (pinned_[i]) continue;
                const ClothVec3 d = sub(pos_[i], s.center);
                const double dist = length(d);
                if (dist < s.radius) {
                    pos_[i] = (dist < 1e-12)
                                  ? add(s.center, {0, s.radius, 0})
                                  : add(s.center, scale(d, s.radius / dist));
                }
            }
        }
    }
    lastDt_ = dt;
    ++steps_;
}

ClothVec3 ClothSim::centerOfMass() const {
    ClothVec3 sum{};
    for (const ClothVec3& p : pos_) sum = add(sum, p);
    if (!pos_.empty()) sum = scale(sum, 1.0 / static_cast<double>(pos_.size()));
    return sum;
}
ClothVec3 ClothSim::velocityOf(std::size_t i) const {
    if (i >= pos_.size() || lastDt_ <= 0) return {};
    return scale(sub(pos_[i], prev_[i]), 1.0 / lastDt_);
}
double ClothSim::kineticEnergyApprox() const {
    double ke = 0;
    for (std::size_t i = 0; i < pos_.size(); ++i) {
        const ClothVec3 v = velocityOf(i);
        ke += 0.5 * (v.x * v.x + v.y * v.y + v.z * v.z);
    }
    return ke;
}
double ClothSim::potentialEnergyApprox() const {
    double pe = 0;
    for (const ClothVec3& p : pos_)
        pe -= config_.gravity.x * p.x + config_.gravity.y * p.y +
              config_.gravity.z * p.z;
    return pe;
}
ClothStrainStats ClothSim::strainStats() const {
    ClothStrainStats s;
    double sum = 0;
    for (const ClothConstraint& c : cons_) {
        if (c.kind != ClothConstraintKind::Structural) continue;
        const double ratio = length(sub(pos_[c.b], pos_[c.a])) / c.restLength;
        const double strain = std::abs(ratio - 1.0);
        sum += strain;
        s.maxAbsStrain = std::max(s.maxAbsStrain, strain);
        s.maxStretch = std::max(s.maxStretch, ratio);
        ++s.structuralCount;
    }
    if (s.structuralCount > 0)
        s.meanAbsStrain = sum / static_cast<double>(s.structuralCount);
    return s;
}

ClothIterationSuggestion suggestClothIterations(const ClothConfig& config,
                                                double targetMaxStrain,
                                                int steps, double dt) {
    ClothIterationSuggestion s;
    s.disclaimer = clothMockDisclaimer();
    steps = std::clamp(steps, 1, 600);
    if (!std::isfinite(dt) || dt <= 0) dt = 1.0 / 60.0;
    s.suggestedIterations = 32;
    for (int iterations : {1, 2, 4, 8, 16, 32}) {
        ClothSim sim(config);
        // Perturb the free edge so constraints actually work.
        if (sim.valid() && sim.config().ny > 1)
            for (int ix = 0; ix < sim.config().nx; ++ix)
                sim.displace(sim.index(ix, sim.config().ny - 1),
                             {0, 0, 0.25 * sim.config().spacing *
                                        sim.config().ny});
        for (int i = 0; i < steps; ++i) sim.step(dt, iterations);
        const double strain = sim.strainStats().maxAbsStrain;
        s.iterationsTried.push_back(iterations);
        s.maxStrainByIterations.push_back(strain);
        if (!s.meetsTarget && strain <= targetMaxStrain) {
            s.suggestedIterations = iterations;
            s.meetsTarget = true;
        }
    }
    return s;
}

}  // namespace lumen::media20

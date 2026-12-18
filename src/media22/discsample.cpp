// LUMEN media22 — Bridson Poisson-disc MOCK implementation.
// See discsample.hpp.
#include "lumen/media22/discsample.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::media22 {
namespace {
// Calibrated saturated-density constant: n ~= kPacking * area / r^2
// for Bridson maximal sets (hexagonal bound would be ~1.155).
constexpr double kPacking = 0.78;
constexpr double kPi = 3.14159265358979323846;
bool finite(double v) { return std::isfinite(v); }
std::uint64_t splitmix64(std::uint64_t& state) {
    std::uint64_t z = (state += 0x9e3779b97f4a7c15ULL);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
    return z ^ (z >> 31);
}
double dist2(DiscPoint a, DiscPoint b) {
    const double dx = a.x - b.x, dy = a.y - b.y;
    return dx * dx + dy * dy;
}
} // namespace

std::string discSampleMockDisclaimer() {
    return "Poisson-disc sampler mock only: virtual layout preview, no "
           "physical placement or output.";
}

BridsonDiscSampler::BridsonDiscSampler(const DiscSampleConfig& config)
    : config_(config) {
    valid_ = finite(config_.width) && config_.width > 0 &&
             config_.width <= 4096 && finite(config_.height) &&
             config_.height > 0 && config_.height <= 4096 &&
             finite(config_.radius) && config_.radius > 0 &&
             config_.radius <= std::min(config_.width, config_.height) &&
             config_.candidates >= 1 && config_.candidates <= 100 &&
             config_.maxPoints >= 1 && config_.maxPoints <= 20000;
}

bool BridsonDiscSampler::addFixedPoint(DiscPoint point) {
    if (!valid_ || !finite(point.x) || !finite(point.y) || point.x < 0 ||
        point.x > config_.width || point.y < 0 ||
        point.y > config_.height ||
        fixed_.size() >= config_.maxPoints)
        return false;
    const double r2 = config_.radius * config_.radius;
    for (DiscPoint other : fixed_)
        if (dist2(point, other) < r2) return false;
    fixed_.push_back(point);
    return true;
}

void BridsonDiscSampler::clearFixedPoints() { fixed_.clear(); }

std::size_t BridsonDiscSampler::generate() { return generate(config_.seed); }

std::size_t BridsonDiscSampler::generate(std::uint64_t seed) {
    if (!valid_) return 0;
    config_.seed = seed;
    std::uint64_t state = seed ? seed : 0x1234567ULL;
    auto unit = [&state]() {
        return double(splitmix64(state) >> 11) * (1.0 / 9007199254740992.0);
    };
    const double r = config_.radius;
    const double cell = r / std::sqrt(2.0);
    const int gridW = std::max(1, int(std::ceil(config_.width / cell)));
    const int gridH = std::max(1, int(std::ceil(config_.height / cell)));
    std::vector<int> grid(std::size_t(gridW) * std::size_t(gridH), -1);
    points_.clear();
    std::vector<std::size_t> active;

    auto cellIndex = [&](DiscPoint p) {
        const int gx = std::clamp(int(p.x / cell), 0, gridW - 1);
        const int gy = std::clamp(int(p.y / cell), 0, gridH - 1);
        return std::pair<int, int>{gx, gy};
    };
    auto farEnough = [&](DiscPoint p) {
        const auto [gx, gy] = cellIndex(p);
        // Neighbourhood radius 2 cells covers distance r (cell=r/sqrt2).
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                const int nx = gx + dx, ny = gy + dy;
                if (nx < 0 || ny < 0 || nx >= gridW || ny >= gridH) continue;
                const int idx =
                    grid[std::size_t(ny) * std::size_t(gridW) + std::size_t(nx)];
                if (idx >= 0 && dist2(p, points_[std::size_t(idx)]) < r * r)
                    return false;
            }
        return true;
    };
    auto insert = [&](DiscPoint p) {
        const auto [gx, gy] = cellIndex(p);
        grid[std::size_t(gy) * std::size_t(gridW) + std::size_t(gx)] =
            int(points_.size());
        active.push_back(points_.size());
        points_.push_back(p);
    };

    for (DiscPoint p : fixed_) {
        if (points_.size() >= config_.maxPoints) break;
        insert(p);
    }
    if (points_.empty())
        insert({unit() * config_.width, unit() * config_.height});

    while (!active.empty() && points_.size() < config_.maxPoints) {
        const std::size_t pick =
            std::size_t(unit() * double(active.size())) % active.size();
        const DiscPoint centre = points_[active[pick]];
        bool placed = false;
        for (int attempt = 0; attempt < config_.candidates; ++attempt) {
            const double angle = 2 * kPi * unit();
            const double dist = r * (1 + unit()); // annulus [r, 2r)
            const DiscPoint candidate{centre.x + dist * std::cos(angle),
                                      centre.y + dist * std::sin(angle)};
            if (candidate.x < 0 || candidate.x > config_.width ||
                candidate.y < 0 || candidate.y > config_.height)
                continue;
            if (!farEnough(candidate)) continue;
            insert(candidate);
            placed = true;
            break;
        }
        if (!placed) {
            active[pick] = active.back();
            active.pop_back();
        }
    }
    return points_.size();
}

bool BridsonDiscSampler::validateMinDistance(double epsilon) const {
    if (!valid_) return false;
    const double limit = config_.radius - epsilon;
    const double limit2 = limit * limit;
    for (std::size_t i = 0; i < points_.size(); ++i)
        for (std::size_t j = i + 1; j < points_.size(); ++j)
            if (dist2(points_[i], points_[j]) < limit2) return false;
    return true;
}

DiscSampleStats BridsonDiscSampler::stats() const {
    DiscSampleStats out;
    out.count = points_.size();
    if (!valid_ || points_.empty()) return out;
    const double area = config_.width * config_.height;
    out.density = double(points_.size()) / area;
    out.coverageEstimate = std::min(
        1.0, double(points_.size()) * kPi * config_.radius *
                 config_.radius / 4 / area);
    if (points_.size() < 2) return out;
    double sum = 0;
    out.minNearest = 1e300;
    for (std::size_t i = 0; i < points_.size(); ++i) {
        double nearest2 = 1e300;
        for (std::size_t j = 0; j < points_.size(); ++j) {
            if (i == j) continue;
            nearest2 = std::min(nearest2, dist2(points_[i], points_[j]));
        }
        const double nearest = std::sqrt(nearest2);
        sum += nearest;
        out.minNearest = std::min(out.minNearest, nearest);
        out.maxNearest = std::max(out.maxNearest, nearest);
    }
    out.meanNearest = sum / double(points_.size());
    out.uniformity =
        out.meanNearest > 0 ? out.minNearest / out.meanNearest : 0;
    return out;
}

std::vector<DiscPoint> BridsonDiscSampler::pointsInRect(double x0, double y0,
                                                        double x1,
                                                        double y1) const {
    std::vector<DiscPoint> out;
    if (!valid_) return out;
    const double loX = std::min(x0, x1), hiX = std::max(x0, x1);
    const double loY = std::min(y0, y1), hiY = std::max(y0, y1);
    for (DiscPoint p : points_)
        if (p.x >= loX && p.x <= hiX && p.y >= loY && p.y <= hiY)
            out.push_back(p);
    return out;
}

std::optional<DiscNearest> BridsonDiscSampler::nearestPoint(double x,
                                                            double y) const {
    if (!valid_ || points_.empty() || !finite(x) || !finite(y))
        return std::nullopt;
    DiscNearest best{0, 1e300};
    for (std::size_t i = 0; i < points_.size(); ++i) {
        const double d = std::sqrt(dist2(points_[i], {x, y}));
        if (d < best.distance) best = {i, d};
    }
    return best;
}

std::uint64_t BridsonDiscSampler::checksum() const {
    std::uint64_t hash = 1469598103934665603ULL;
    auto mix = [&hash](std::int64_t v) {
        hash ^= std::uint64_t(v);
        hash *= 1099511628211ULL;
    };
    mix(std::int64_t(points_.size()));
    for (DiscPoint p : points_) {
        mix(std::llround(p.x * 1e6));
        mix(std::llround(p.y * 1e6));
    }
    return hash;
}

std::size_t BridsonDiscSampler::relax(int iterations) {
    if (!valid_ || iterations <= 0 || points_.size() < 2) return 0;
    const double r = config_.radius;
    std::size_t accepted = 0;
    for (int iter = 0; iter < iterations; ++iter) {
        for (std::size_t i = 0; i < points_.size(); ++i) {
            bool isFixed = false;
            for (DiscPoint f : fixed_)
                if (f == points_[i]) isFixed = true;
            if (isFixed) continue;
            double pushX = 0, pushY = 0;
            for (std::size_t j = 0; j < points_.size(); ++j) {
                if (i == j) continue;
                const double dx = points_[i].x - points_[j].x;
                const double dy = points_[i].y - points_[j].y;
                const double d = std::hypot(dx, dy);
                if (d > 0 && d < 1.5 * r) {
                    const double weight = (1.5 * r - d) / (1.5 * r);
                    pushX += dx / d * weight;
                    pushY += dy / d * weight;
                }
            }
            if (pushX == 0 && pushY == 0) continue;
            const DiscPoint moved{
                std::clamp(points_[i].x + 0.1 * r * pushX, 0.0, config_.width),
                std::clamp(points_[i].y + 0.1 * r * pushY, 0.0,
                           config_.height)};
            bool ok = true;
            for (std::size_t j = 0; j < points_.size() && ok; ++j) {
                if (i == j) continue;
                if (dist2(moved, points_[j]) < r * r * 0.999 * 0.999)
                    ok = false;
            }
            if (ok && !(moved == points_[i])) {
                points_[i] = moved;
                ++accepted;
            }
        }
    }
    return accepted;
}

ledvideo::Frame BridsonDiscSampler::render(int width, int height,
                                           int dotRadiusPx) const {
    if (!valid_) return {};
    width = std::clamp(width, 16, 1024);
    height = std::clamp(height, 16, 1024);
    dotRadiusPx = std::clamp(dotRadiusPx, 0, 16);
    ledvideo::Frame frame(width, height, {26, 29, 38, 255});
    for (DiscPoint p : points_) {
        const int px = int(std::lround(p.x / config_.width * (width - 1)));
        const int py = int(std::lround(p.y / config_.height * (height - 1)));
        for (int dy = -dotRadiusPx; dy <= dotRadiusPx; ++dy)
            for (int dx = -dotRadiusPx; dx <= dotRadiusPx; ++dx)
                if (dx * dx + dy * dy <= dotRadiusPx * dotRadiusPx)
                    frame.set(px + dx, py + dy, {34, 211, 238, 255});
    }
    for (DiscPoint p : fixed_) {
        const int px = int(std::lround(p.x / config_.width * (width - 1)));
        const int py = int(std::lround(p.y / config_.height * (height - 1)));
        frame.set(px, py, {245, 158, 11, 255});
    }
    frame.sourceId = "media22-discsample-mock";
    return frame;
}

double BridsonDiscSampler::expectedCount(double width, double height,
                                         double radius) {
    if (!finite(width) || !finite(height) || !finite(radius) || width <= 0 ||
        height <= 0 || radius <= 0)
        return 0;
    return kPacking * width * height / (radius * radius);
}

DiscSampleSuggestion BridsonDiscSampler::suggestRadiusForCount(
    std::size_t targetCount) const {
    DiscSampleSuggestion out;
    out.radius = config_.radius;
    if (!valid_ || targetCount == 0) {
        out.rationale = "invalid target; keeping configured radius";
        return out;
    }
    const double area = config_.width * config_.height;
    out.radius = std::sqrt(kPacking * area / double(targetCount));
    out.radius = std::min(out.radius, std::min(config_.width, config_.height));
    out.expectedCount = expectedCount(config_.width, config_.height, out.radius);
    const double aspect =
        std::min(config_.width, config_.height) /
        std::max(config_.width, config_.height);
    out.confidence = 0.55 + 0.3 * aspect;
    if (targetCount > config_.maxPoints) out.confidence *= 0.5;
    out.rationale =
        "inverted saturated-density estimate n ~= 0.78*area/r^2; "
        "boundary effects shift small counts";
    return out;
}

} // namespace lumen::media22

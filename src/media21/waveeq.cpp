// LUMEN media21 — wave-equation ripple-tank MOCK implementation.
#include "lumen/media21/waveeq.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::media21 {
namespace {
constexpr double kPi = 3.14159265358979323846;
bool finite(double v) { return std::isfinite(v); }
} // namespace

std::string waveEqMockDisclaimer() {
    return "mock only: virtual scalar wave equation; no acoustic claim, no "
           "transducer and no physical output";
}

std::string toString(WaveBoundary b) {
    switch (b) {
    case WaveBoundary::Reflect: return "reflect";
    case WaveBoundary::Fixed: return "fixed";
    case WaveBoundary::Absorb: return "absorb";
    }
    return "reflect";
}

double waveCflLimit(double waveSpeed, double dx) {
    if (!finite(waveSpeed) || !finite(dx) || waveSpeed <= 0 || dx <= 0) return 0;
    return dx / (waveSpeed * std::sqrt(2.0));
}

bool waveStepStable(double waveSpeed, double dx, double dt) {
    const double limit = waveCflLimit(waveSpeed, dx);
    return limit > 0 && finite(dt) && dt > 0 && dt <= limit;
}

WaveTank::WaveTank(const WaveConfig& config) : config_(config) {
    const auto& c = config_;
    valid_ = c.nx >= 4 && c.nx <= 256 && c.ny >= 4 && c.ny <= 256 &&
             std::size_t(c.nx) * std::size_t(c.ny) <= 65536 && finite(c.dx) &&
             c.dx > 0 && finite(c.waveSpeed) && c.waveSpeed > 0 &&
             finite(c.damping) && c.damping >= 0;
    if (!valid_) return;
    const std::size_t n = std::size_t(c.nx) * std::size_t(c.ny);
    u_.assign(n, 0.0);
    uPrev_.assign(n, 0.0);
    uNext_.assign(n, 0.0);
    obstacle_.assign(n, 0);
}

void WaveTank::reset() {
    if (!valid_) return;
    std::fill(u_.begin(), u_.end(), 0.0);
    std::fill(uPrev_.begin(), uPrev_.end(), 0.0);
    std::fill(uNext_.begin(), uNext_.end(), 0.0);
    steps_ = 0;
    time_ = 0;
    lastDt_ = 0;
}

void WaveTank::drop(double cx, double cy, double radius, double amplitude) {
    if (!valid_ || !finite(cx) || !finite(cy) || !finite(radius) || radius <= 0 ||
        !finite(amplitude)) {
        return;
    }
    for (int y = 0; y < config_.ny; ++y) {
        for (int x = 0; x < config_.nx; ++x) {
            if (obstacle_[idx(x, y)]) continue;
            const double dx = x + 0.5 - cx, dy = y + 0.5 - cy;
            const double w =
                std::exp(-(dx * dx + dy * dy) / (2.0 * radius * radius));
            u_[idx(x, y)] += amplitude * w;
            uPrev_[idx(x, y)] += amplitude * w; // released from rest
        }
    }
}

void WaveTank::impulse(double cx, double cy, double radius, double velocity) {
    if (!valid_ || !finite(cx) || !finite(cy) || !finite(radius) || radius <= 0 ||
        !finite(velocity)) {
        return;
    }
    const double dt = waveCflLimit(config_.waveSpeed, config_.dx) * 0.9;
    for (int y = 0; y < config_.ny; ++y) {
        for (int x = 0; x < config_.nx; ++x) {
            if (obstacle_[idx(x, y)]) continue;
            const double dx = x + 0.5 - cx, dy = y + 0.5 - cy;
            const double w =
                std::exp(-(dx * dx + dy * dy) / (2.0 * radius * radius));
            uPrev_[idx(x, y)] -= velocity * dt * w; // u - uPrev ~ v*dt
        }
    }
}

void WaveTank::setSource(double cx, double cy, double frequencyHz, double amplitude) {
    if (!valid_ || !finite(cx) || !finite(cy) || !finite(frequencyHz) ||
        frequencyHz < 0 || !finite(amplitude)) {
        return;
    }
    srcX_ = cx;
    srcY_ = cy;
    srcFreq_ = frequencyHz;
    srcAmp_ = amplitude;
}

void WaveTank::addObstacleRect(int x0, int y0, int x1, int y1) {
    if (!valid_) return;
    const int xa = std::clamp(std::min(x0, x1), 0, config_.nx - 1);
    const int xb = std::clamp(std::max(x0, x1), 0, config_.nx - 1);
    const int ya = std::clamp(std::min(y0, y1), 0, config_.ny - 1);
    const int yb = std::clamp(std::max(y0, y1), 0, config_.ny - 1);
    for (int y = ya; y <= yb; ++y)
        for (int x = xa; x <= xb; ++x) {
            obstacle_[idx(x, y)] = 1;
            u_[idx(x, y)] = uPrev_[idx(x, y)] = uNext_[idx(x, y)] = 0;
        }
}

void WaveTank::addObstacleDisc(double cx, double cy, double radius) {
    if (!valid_ || !finite(cx) || !finite(cy) || !finite(radius) || radius < 0) return;
    for (int y = 0; y < config_.ny; ++y)
        for (int x = 0; x < config_.nx; ++x) {
            const double dx = x + 0.5 - cx, dy = y + 0.5 - cy;
            if (dx * dx + dy * dy <= radius * radius) addObstacleRect(x, y, x, y);
        }
}

void WaveTank::clearObstacles() {
    if (valid_) std::fill(obstacle_.begin(), obstacle_.end(), char(0));
}

bool WaveTank::obstacleAt(int x, int y) const {
    if (!valid_ || x < 0 || y < 0 || x >= config_.nx || y >= config_.ny) return false;
    return obstacle_[idx(x, y)] != 0;
}

std::size_t WaveTank::obstacleCount() const {
    std::size_t n = 0;
    for (char o : obstacle_) n += o ? 1 : 0;
    return n;
}

double WaveTank::neighbour(int x, int y, double centre) const {
    if (x >= 0 && y >= 0 && x < config_.nx && y < config_.ny) {
        return obstacle_[idx(x, y)] ? 0.0 : u_[idx(x, y)];
    }
    switch (config_.boundary) {
    case WaveBoundary::Reflect: return centre; // Neumann: zero gradient
    case WaveBoundary::Fixed: return 0.0;      // Dirichlet
    case WaveBoundary::Absorb: return centre;  // + sponge damping in step()
    }
    return centre;
}

bool WaveTank::step(double dt) {
    if (!valid_ || !waveStepStable(config_.waveSpeed, config_.dx, dt)) return false;
    const double r = config_.waveSpeed * dt / config_.dx;
    const double r2 = r * r;
    const double gamma = config_.damping * dt;
    const int nx = config_.nx, ny = config_.ny;
    for (int y = 0; y < ny; ++y) {
        for (int x = 0; x < nx; ++x) {
            const std::size_t i = idx(x, y);
            if (obstacle_[i]) {
                uNext_[i] = 0;
                continue;
            }
            const double centre = u_[i];
            const double lap = neighbour(x - 1, y, centre) +
                               neighbour(x + 1, y, centre) +
                               neighbour(x, y - 1, centre) +
                               neighbour(x, y + 1, centre) - 4.0 * centre;
            double g = gamma;
            if (config_.boundary == WaveBoundary::Absorb) {
                // Sponge layer: extra damping ramping up near the edge.
                const int edge = std::min(std::min(x, nx - 1 - x),
                                          std::min(y, ny - 1 - y));
                constexpr int kSponge = 6;
                if (edge < kSponge) {
                    const double t = 1.0 - double(edge) / kSponge;
                    g += 2.0 * t * t * dt * config_.waveSpeed / config_.dx;
                }
            }
            uNext_[i] = (2.0 * centre - (1.0 - g) * uPrev_[i] + r2 * lap) /
                        (1.0 + g);
        }
    }
    uPrev_.swap(u_);
    u_.swap(uNext_);
    time_ += dt;
    lastDt_ = dt;
    ++steps_;
    if (srcAmp_ != 0) { // soft source: blend centre cell toward sine
        const int sx = std::clamp(int(std::floor(srcX_)), 0, nx - 1);
        const int sy = std::clamp(int(std::floor(srcY_)), 0, ny - 1);
        if (!obstacle_[idx(sx, sy)]) {
            const double target =
                srcAmp_ * std::sin(2.0 * kPi * srcFreq_ * time_);
            u_[idx(sx, sy)] = 0.5 * u_[idx(sx, sy)] + 0.5 * target;
        }
    }
    return true;
}

bool WaveTank::stepStable() {
    if (!valid_) return false;
    return step(waveCflLimit(config_.waveSpeed, config_.dx) * 0.9);
}

int WaveTank::stepStable(int count) {
    int taken = 0;
    for (int i = 0; i < count; ++i) {
        if (!stepStable()) break;
        ++taken;
    }
    return taken;
}

double WaveTank::heightAt(int x, int y) const {
    if (!valid_ || x < 0 || y < 0 || x >= config_.nx || y >= config_.ny ||
        obstacle_[idx(x, y)]) {
        return 0;
    }
    return u_[idx(x, y)];
}

double WaveTank::sampleHeight(double x, double y) const {
    if (!valid_ || !finite(x) || !finite(y)) return 0;
    const double gx = std::clamp(x - 0.5, 0.0, double(config_.nx - 1));
    const double gy = std::clamp(y - 0.5, 0.0, double(config_.ny - 1));
    const int x0 = int(std::floor(gx)), y0 = int(std::floor(gy));
    const int x1 = std::min(x0 + 1, config_.nx - 1);
    const int y1 = std::min(y0 + 1, config_.ny - 1);
    const double fx = gx - x0, fy = gy - y0;
    const double a = heightAt(x0, y0), b = heightAt(x1, y0);
    const double c = heightAt(x0, y1), d = heightAt(x1, y1);
    return (a * (1 - fx) + b * fx) * (1 - fy) + (c * (1 - fx) + d * fx) * fy;
}

WaveStats WaveTank::stats() const {
    WaveStats out;
    out.steps = steps_;
    out.time = time_;
    if (!valid_ || u_.empty()) return out;
    double sum = 0, sumSq = 0;
    for (double v : u_) {
        sum += v;
        sumSq += v * v;
        out.maxAbs = std::max(out.maxAbs, std::abs(v));
    }
    out.mean = sum / double(u_.size());
    out.rms = std::sqrt(sumSq / double(u_.size()));
    if (lastDt_ > 0) {
        double kinetic = 0;
        for (std::size_t i = 0; i < u_.size(); ++i) {
            const double vel = (u_[i] - uPrev_[i]) / lastDt_;
            kinetic += 0.5 * vel * vel;
        }
        out.kinetic = kinetic;
    }
    double gradSq = 0;
    for (int y = 0; y < config_.ny; ++y) {
        for (int x = 0; x < config_.nx; ++x) {
            const double centre = heightAt(x, y);
            const double gx = (neighbour(x + 1, y, centre) - centre) / config_.dx;
            const double gy = (neighbour(x, y + 1, centre) - centre) / config_.dx;
            gradSq += gx * gx + gy * gy;
        }
    }
    out.potential = 0.5 * config_.waveSpeed * config_.waveSpeed * gradSq;
    out.energy = out.kinetic + out.potential;
    return out;
}

ledvideo::Frame WaveTank::render(double scale) const {
    if (!valid_) return {};
    const double s = finite(scale) && scale > 0 ? scale : 1.0;
    ledvideo::Frame frame(config_.nx, config_.ny, {17, 19, 24, 255});
    auto channel = [](double v) { return std::uint8_t(std::clamp(v, 0.0, 255.0)); };
    for (int y = 0; y < config_.ny; ++y) {
        for (int x = 0; x < config_.nx; ++x) {
            if (obstacle_[idx(x, y)]) {
                frame.set(x, y, {55, 60, 72, 255});
                continue;
            }
            const double t = std::clamp(heightAt(x, y) * s, -1.0, 1.0);
            if (t >= 0) { // white -> red for crests
                frame.set(x, y, {channel(235), channel(235 - 160 * t),
                                 channel(235 - 200 * t), 255});
            } else { // white -> blue for troughs
                frame.set(x, y, {channel(235 + 200 * t), channel(235 + 130 * t),
                                 channel(235), 255});
            }
        }
    }
    return frame;
}

WaveSuggestion WaveTank::suggest(double crossingSeconds, double safety) const {
    WaveSuggestion out;
    if (!valid_) {
        out.rationale = "invalid tank; no suggestion";
        return out;
    }
    const double safe = finite(safety) ? std::clamp(safety, 0.05, 1.0) : 0.9;
    out.dt = waveCflLimit(config_.waveSpeed, config_.dx) * safe;
    const double axis = double(std::max(config_.nx, config_.ny)) * config_.dx;
    if (finite(crossingSeconds) && crossingSeconds > 0) {
        out.waveSpeed = axis / crossingSeconds;
        out.confidence = 0.9;
        out.rationale = "dt at CFL limit x safety; speed crosses the long "
                        "axis in the target time (suggest-only)";
    } else {
        out.waveSpeed = config_.waveSpeed;
        out.confidence = 0.5;
        out.rationale = "dt at CFL limit x safety; keep current speed "
                        "(suggest-only)";
    }
    return out;
}

} // namespace lumen::media21

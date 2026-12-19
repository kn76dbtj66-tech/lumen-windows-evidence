// LUMEN viz2 — voxel haze volume. See header. Demo mode only.
#include "lumen/viz2/haze_volume.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::viz2 {
namespace {
using modules::clampd;
bool finite(double v) { return std::isfinite(v); }
double sane(double v, double f) { return finite(v) ? v : f; }
Vec3 saneVec(Vec3 v, Vec3 f) {
    return {sane(v.x, f.x), sane(v.y, f.y), sane(v.z, f.z)};
}
} // namespace

HazeVolume::HazeVolume(Vec3 boundsMin, Vec3 boundsMax, int nx, int ny, int nz)
    : min_(saneVec(boundsMin, {-5, 0, -5})), max_(saneVec(boundsMax, {5, 6, 5})),
      nx_(std::clamp(nx, 1, 512)), ny_(std::clamp(ny, 1, 512)),
      nz_(std::clamp(nz, 1, 512)) {
    // Repair degenerate / inverted bounds to at least a 1 m span per axis.
    if (max_.x - min_.x < 0.1) max_.x = min_.x + 1.0;
    if (max_.y - min_.y < 0.1) max_.y = min_.y + 1.0;
    if (max_.z - min_.z < 0.1) max_.z = min_.z + 1.0;
    cells_.assign(static_cast<std::size_t>(nx_) * ny_ * nz_, 0.0f);
}
HazeVolume HazeVolume::forBudget(Vec3 boundsMin, Vec3 boundsMax,
                                 double targetCellM, std::size_t cellBudget) {
    const Vec3 size{std::max(0.1, boundsMax.x - boundsMin.x),
                    std::max(0.1, boundsMax.y - boundsMin.y),
                    std::max(0.1, boundsMax.z - boundsMin.z)};
    const double cell = clampd(sane(targetCellM, 0.5), 0.02, 10.0);
    const std::size_t budget = std::max<std::size_t>(cellBudget, 1);
    int dims[3] = {std::max(1, static_cast<int>(std::round(size.x / cell))),
                   std::max(1, static_cast<int>(std::round(size.y / cell))),
                   std::max(1, static_cast<int>(std::round(size.z / cell)))};
    auto product = [&]() {
        return static_cast<std::size_t>(dims[0]) * dims[1] * dims[2];
    };
    if (product() > budget) {
        const double scale = std::cbrt(static_cast<double>(budget) /
                                       static_cast<double>(product()));
        for (int& d : dims) d = std::max(1, static_cast<int>(d * scale));
        while (product() > budget) { // shave the largest dimension
            int* big = std::max_element(dims, dims + 3);
            if (*big <= 1) break;
            --*big;
        }
    }
    return HazeVolume(boundsMin, boundsMax, dims[0], dims[1], dims[2]);
}
Vec3 HazeVolume::cellSizeM() const {
    return {(max_.x - min_.x) / nx_, (max_.y - min_.y) / ny_,
            (max_.z - min_.z) / nz_};
}
double HazeVolume::cellVolumeM3() const {
    const Vec3 c = cellSizeM();
    return c.x * c.y * c.z;
}
std::size_t HazeVolume::memoryBytes() const {
    return cells_.size() * sizeof(float) + sizeof(*this);
}
Vec3 HazeVolume::cellCenter(int x, int y, int z) const {
    const Vec3 c = cellSizeM();
    return {min_.x + (x + 0.5) * c.x, min_.y + (y + 0.5) * c.y,
            min_.z + (z + 0.5) * c.z};
}
void HazeVolume::clear() { std::fill(cells_.begin(), cells_.end(), 0.0f); }
void HazeVolume::fillUniform(double density) {
    std::fill(cells_.begin(), cells_.end(),
              static_cast<float>(std::max(0.0, sane(density, 0))));
}
void HazeVolume::setCell(int x, int y, int z, double density) {
    if (x < 0 || y < 0 || z < 0 || x >= nx_ || y >= ny_ || z >= nz_) return;
    cells_[index(x, y, z)] = static_cast<float>(std::max(0.0, sane(density, 0)));
}
double HazeVolume::cellAt(int x, int y, int z) const {
    if (x < 0 || y < 0 || z < 0 || x >= nx_ || y >= ny_ || z >= nz_) return 0;
    return cells_[index(x, y, z)];
}
void HazeVolume::addBlob(Vec3 center, double radiusM, double amount) {
    const double r = clampd(sane(radiusM, 0.5), 0.01, 50);
    const double amt = sane(amount, 0);
    if (amt == 0) return;
    const Vec3 c = cellSizeM();
    const double reach = 3 * r;
    const int x0 = std::max(0, static_cast<int>((center.x - reach - min_.x) / c.x));
    const int x1 = std::min(nx_ - 1, static_cast<int>((center.x + reach - min_.x) / c.x));
    const int y0 = std::max(0, static_cast<int>((center.y - reach - min_.y) / c.y));
    const int y1 = std::min(ny_ - 1, static_cast<int>((center.y + reach - min_.y) / c.y));
    const int z0 = std::max(0, static_cast<int>((center.z - reach - min_.z) / c.z));
    const int z1 = std::min(nz_ - 1, static_cast<int>((center.z + reach - min_.z) / c.z));
    for (int z = z0; z <= z1; ++z)
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) {
                const double d2 = (cellCenter(x, y, z) - center).dot(
                    cellCenter(x, y, z) - center);
                cells_[index(x, y, z)] = static_cast<float>(std::max(
                    0.0, cells_[index(x, y, z)] +
                             amt * std::exp(-d2 / (2 * r * r))));
            }
}
double HazeVolume::sample(Vec3 p) const {
    if (p.x < min_.x || p.x > max_.x || p.y < min_.y || p.y > max_.y ||
        p.z < min_.z || p.z > max_.z)
        return 0;
    const Vec3 c = cellSizeM();
    // Coordinates in cell-centre space.
    const double u = clampd((p.x - min_.x) / c.x - 0.5, 0, nx_ - 1);
    const double v = clampd((p.y - min_.y) / c.y - 0.5, 0, ny_ - 1);
    const double w = clampd((p.z - min_.z) / c.z - 0.5, 0, nz_ - 1);
    const int x0 = static_cast<int>(u), y0 = static_cast<int>(v),
              z0 = static_cast<int>(w);
    const int x1 = std::min(x0 + 1, nx_ - 1), y1 = std::min(y0 + 1, ny_ - 1),
              z1 = std::min(z0 + 1, nz_ - 1);
    const double fx = u - x0, fy = v - y0, fz = w - z0;
    auto at = [&](int x, int y, int z) { return static_cast<double>(cells_[index(x, y, z)]); };
    const double c00 = modules::lerp(at(x0, y0, z0), at(x1, y0, z0), fx);
    const double c10 = modules::lerp(at(x0, y1, z0), at(x1, y1, z0), fx);
    const double c01 = modules::lerp(at(x0, y0, z1), at(x1, y0, z1), fx);
    const double c11 = modules::lerp(at(x0, y1, z1), at(x1, y1, z1), fx);
    return modules::lerp(modules::lerp(c00, c10, fy),
                         modules::lerp(c01, c11, fy), fz);
}
Vec3 HazeVolume::gradient(Vec3 p) const {
    const Vec3 c = cellSizeM();
    return {(sample({p.x + c.x, p.y, p.z}) - sample({p.x - c.x, p.y, p.z})) /
                (2 * c.x),
            (sample({p.x, p.y + c.y, p.z}) - sample({p.x, p.y - c.y, p.z})) /
                (2 * c.y),
            (sample({p.x, p.y, p.z + c.z}) - sample({p.x, p.y, p.z - c.z})) /
                (2 * c.z)};
}

double hazeStableDt(const HazeVolume& v, const HazeParams& p) {
    const Vec3 c = v.cellSizeM();
    const double minCell = std::min({c.x, c.y, c.z});
    double dt = 1.0; // cap: never step more than 1 s at once
    const double wind = std::max({std::abs(p.windMps.x), std::abs(p.windMps.y),
                                  std::abs(p.windMps.z)});
    if (wind > 1e-9) dt = std::min(dt, minCell / wind); // CFL (accuracy)
    if (p.diffusionM2s > 1e-12)
        dt = std::min(dt, minCell * minCell / (6.0 * p.diffusionM2s));
    if (p.decayPerSec > 1e-12) dt = std::min(dt, 0.5 / p.decayPerSec);
    return std::max(dt, 1e-4);
}

HazeStepResult HazeVolume::step(double dtSec,
                                const std::vector<HazeEmitter>& emitters,
                                const HazeParams& params, int maxSubsteps) {
    HazeStepResult res;
    double dt = clampd(sane(dtSec, 0), 0, 10.0);
    if (dt <= 0) { res.activeCells = stats(params.activeEpsilon).activeCells; return res; }
    const double stable = hazeStableDt(*this, params);
    int sub = std::max(1, static_cast<int>(std::ceil(dt / stable)));
    const int cap = std::clamp(maxSubsteps, 1, 4096);
    if (sub > cap) {
        sub = cap;
        dt = stable * cap; // simulate less time rather than go unstable
        res.dtClamped = true;
    }
    res.substeps = sub;
    const double h = dt / sub;
    const Vec3 cell = cellSizeM();
    const double vol = cellVolumeM3();
    const double decayF = std::exp(-std::max(0.0, params.decayPerSec) * h);
    const double maxD = std::max(0.01, sane(params.maxDensity, 3.0));
    const double eps = std::max(0.0, params.activeEpsilon);
    double massBefore = 0;
    for (float v : cells_) massBefore += v;
    massBefore *= vol;

    std::vector<float> next(cells_.size());
    std::vector<char> active(cells_.size());
    for (int s = 0; s < sub; ++s) {
        // Active mask: cells that hold density, dilated by the advection
        // shift + 1 cell, so sparse haze skips the trilinear work elsewhere.
        std::fill(active.begin(), active.end(), 0);
        const int sx = 1 + static_cast<int>(std::ceil(
                               std::abs(params.windMps.x) * h / cell.x));
        const int sy = 1 + static_cast<int>(std::ceil(
                               std::abs(params.windMps.y) * h / cell.y));
        const int sz = 1 + static_cast<int>(std::ceil(
                               std::abs(params.windMps.z) * h / cell.z));
        std::size_t activeCount = 0;
        for (int z = 0; z < nz_; ++z)
            for (int y = 0; y < ny_; ++y)
                for (int x = 0; x < nx_; ++x) {
                    if (cells_[index(x, y, z)] <= eps) continue;
                    for (int dz = -sz; dz <= sz; ++dz)
                        for (int dy = -sy; dy <= sy; ++dy)
                            for (int dx = -sx; dx <= sx; ++dx) {
                                const int ax = x + dx, ay = y + dy, az = z + dz;
                                if (ax < 0 || ay < 0 || az < 0 || ax >= nx_ ||
                                    ay >= ny_ || az >= nz_)
                                    continue;
                                char& a = active[index(ax, ay, az)];
                                if (!a) { a = 1; ++activeCount; }
                            }
                }
        // Emitter neighbourhoods are always active (injection target).
        for (const auto& e : emitters) {
            if (!e.enabled || e.ratePerSec <= 0) continue;
            const double reach = 3 * std::max(0.01, e.radiusM);
            const int x0 = std::max(0, static_cast<int>((e.position.x - reach - min_.x) / cell.x));
            const int x1 = std::min(nx_ - 1, static_cast<int>((e.position.x + reach - min_.x) / cell.x));
            const int y0 = std::max(0, static_cast<int>((e.position.y - reach - min_.y) / cell.y));
            const int y1 = std::min(ny_ - 1, static_cast<int>((e.position.y + reach - min_.y) / cell.y));
            const int z0 = std::max(0, static_cast<int>((e.position.z - reach - min_.z) / cell.z));
            const int z1 = std::min(nz_ - 1, static_cast<int>((e.position.z + reach - min_.z) / cell.z));
            for (int z = z0; z <= z1; ++z)
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x) {
                        char& a = active[index(x, y, z)];
                        if (!a) { a = 1; ++activeCount; }
                    }
        }
        res.activeCells = activeCount;
        std::fill(next.begin(), next.end(), 0.0f);
        const double diff = std::max(0.0, params.diffusionM2s) * h;
        for (int z = 0; z < nz_; ++z)
            for (int y = 0; y < ny_; ++y)
                for (int x = 0; x < nx_; ++x) {
                    const std::size_t i = index(x, y, z);
                    if (!active[i]) continue;
                    const Vec3 center = cellCenter(x, y, z);
                    // Semi-Lagrangian advection: trace back along wind.
                    Vec3 src = center - params.windMps * h;
                    double adv;
                    if (!params.openBoundaries) {
                        src.x = clampd(src.x, min_.x, max_.x);
                        src.y = clampd(src.y, min_.y, max_.y);
                        src.z = clampd(src.z, min_.z, max_.z);
                    }
                    adv = sample(src);
                    // Explicit diffusion (Laplacian of the old field).
                    double lap = 0;
                    if (diff > 0) {
                        auto nb = [&](int ax, int ay, int az) {
                            ax = std::clamp(ax, 0, nx_ - 1);
                            ay = std::clamp(ay, 0, ny_ - 1);
                            az = std::clamp(az, 0, nz_ - 1);
                            return static_cast<double>(cells_[index(ax, ay, az)]);
                        };
                        const double c0 = cells_[i];
                        lap = (nb(x - 1, y, z) + nb(x + 1, y, z) - 2 * c0) /
                                  (cell.x * cell.x) +
                              (nb(x, y - 1, z) + nb(x, y + 1, z) - 2 * c0) /
                                  (cell.y * cell.y) +
                              (nb(x, y, z - 1) + nb(x, y, z + 1) - 2 * c0) /
                                  (cell.z * cell.z);
                    }
                    double v = (adv + diff * lap) * decayF;
                    next[i] = static_cast<float>(clampd(v, 0, maxD));
                }
        cells_.swap(next);
        // Inject emitters (Gaussian), tracking actual added mass.
        for (const auto& e : emitters) {
            if (!e.enabled || e.ratePerSec <= 0) continue;
            const double r = clampd(sane(e.radiusM, 0.8), 0.01, 50);
            const double reach = 3 * r;
            const int x0 = std::max(0, static_cast<int>((e.position.x - reach - min_.x) / cell.x));
            const int x1 = std::min(nx_ - 1, static_cast<int>((e.position.x + reach - min_.x) / cell.x));
            const int y0 = std::max(0, static_cast<int>((e.position.y - reach - min_.y) / cell.y));
            const int y1 = std::min(ny_ - 1, static_cast<int>((e.position.y + reach - min_.y) / cell.y));
            const int z0 = std::max(0, static_cast<int>((e.position.z - reach - min_.z) / cell.z));
            const int z1 = std::min(nz_ - 1, static_cast<int>((e.position.z + reach - min_.z) / cell.z));
            for (int z = z0; z <= z1; ++z)
                for (int y = y0; y <= y1; ++y)
                    for (int x = x0; x <= x1; ++x) {
                        const Vec3 d = cellCenter(x, y, z) - e.position;
                        const double add = e.ratePerSec * h *
                                           std::exp(-d.dot(d) / (2 * r * r));
                        float& c = cells_[index(x, y, z)];
                        const double before = c;
                        c = static_cast<float>(clampd(c + add, 0, maxD));
                        res.injectedMass += (c - before) * vol;
                    }
        }
    }
    double massAfter = 0;
    for (float v : cells_) massAfter += v;
    massAfter *= vol;
    res.lostMass = std::max(0.0, massBefore + res.injectedMass - massAfter);
    return res;
}

HazeStats HazeVolume::stats(double activeEpsilon) const {
    HazeStats s;
    s.totalCells = cells_.size();
    double sum = 0, sumSq = 0;
    for (float v : cells_) {
        sum += v;
        sumSq += static_cast<double>(v) * v;
        s.maxDensity = std::max(s.maxDensity, static_cast<double>(v));
        if (v > activeEpsilon) ++s.activeCells;
    }
    const double n = static_cast<double>(std::max<std::size_t>(s.totalCells, 1));
    s.meanDensity = sum / n;
    s.totalMass = sum * cellVolumeM3();
    s.activeFrac = static_cast<double>(s.activeCells) / n;
    if (s.meanDensity > 1e-12) {
        const double var = std::max(0.0, sumSq / n - s.meanDensity * s.meanDensity);
        s.uniformity01 = clampd(1.0 - std::sqrt(var) / s.meanDensity, 0, 1);
    } else s.uniformity01 = 1.0; // uniformly empty
    return s;
}

double HazeVolume::opticalDepth(Vec3 origin, Vec3 dir, double maxDistM,
                                double sigmaPerUnit) const {
    const Vec3 d = dir.normalized();
    const double dist = clampd(sane(maxDistM, 0), 0, 1000);
    if (d.length() < 0.5 || dist <= 0) return 0;
    const Vec3 c = cellSizeM();
    const double stepM = std::max(0.01, std::min({c.x, c.y, c.z}) * 0.5);
    int steps = static_cast<int>(std::ceil(dist / stepM));
    steps = std::clamp(steps, 1, 8192);
    const double h = dist / steps;
    double integral = 0;
    for (int i = 0; i < steps; ++i)
        integral += sample(origin + d * ((i + 0.5) * h)) * h;
    return integral * std::max(0.0, sane(sigmaPerUnit, 0.12));
}
double HazeVolume::transmittance(Vec3 origin, Vec3 dir, double maxDistM,
                                 double sigmaPerUnit) const {
    return std::exp(-opticalDepth(origin, dir, maxDistM, sigmaPerUnit));
}
HazeVolume::BeamHaze HazeVolume::beamHaze(const render2::BeamCone& beam,
                                          int samples) const {
    BeamHaze out;
    const Vec3 dir = beam.direction.normalized();
    const int n = std::clamp(samples, 1, 1024);
    const double len = clampd(sane(beam.lengthM, 0), 0, 200);
    double sum = 0;
    for (int i = 0; i < n; ++i) {
        const double d = sample(beam.apex + dir * (len * (i + 0.5) / n));
        sum += d;
        out.peakDensity = std::max(out.peakDensity, d);
    }
    out.meanDensity = sum / n;
    out.visibility01 =
        clampd(1.0 - std::exp(-out.meanDensity *
                              std::max(0.0, sane(beam.intensity, 0)) * 1.5),
               0, 1);
    return out;
}

HazeVolume HazeVolume::downsampled() const {
    HazeVolume out(min_, max_, (nx_ + 1) / 2, (ny_ + 1) / 2, (nz_ + 1) / 2);
    for (int z = 0; z < out.nz_; ++z)
        for (int y = 0; y < out.ny_; ++y)
            for (int x = 0; x < out.nx_; ++x) {
                double sum = 0;
                int count = 0;
                for (int dz = 0; dz < 2; ++dz)
                    for (int dy = 0; dy < 2; ++dy)
                        for (int dx = 0; dx < 2; ++dx) {
                            const int sx = 2 * x + dx, sy = 2 * y + dy,
                                      sz = 2 * z + dz;
                            if (sx < nx_ && sy < ny_ && sz < nz_) {
                                sum += cells_[index(sx, sy, sz)];
                                ++count;
                            }
                        }
                out.cells_[out.index(x, y, z)] =
                    static_cast<float>(count ? sum / count : 0);
            }
    return out;
}
HazeVolume HazeVolume::resampled(int nx, int ny, int nz) const {
    HazeVolume out(min_, max_, nx, ny, nz);
    for (int z = 0; z < out.nz_; ++z)
        for (int y = 0; y < out.ny_; ++y)
            for (int x = 0; x < out.nx_; ++x)
                out.cells_[out.index(x, y, z)] =
                    static_cast<float>(sample(out.cellCenter(x, y, z)));
    return out;
}

namespace {
std::uint64_t checksumCells(const std::vector<float>& cells) {
    std::uint64_t hash = 1469598103934665603ull; // FNV-1a
    for (float v : cells) {
        // Quantise to the serialized precision so round-trips verify.
        const auto q = static_cast<std::int64_t>(std::llround(v * 1e6));
        for (int b = 0; b < 8; ++b) {
            hash ^= static_cast<unsigned char>((q >> (8 * b)) & 0xff);
            hash *= 1099511628211ull;
        }
    }
    return hash;
}
} // namespace
std::string HazeVolume::serialize() const {
    std::ostringstream os;
    os << "LUMEN-HAZE2\n";
    os << "dims " << nx_ << ' ' << ny_ << ' ' << nz_ << "\n";
    char buf[256];
    std::snprintf(buf, sizeof buf, "bounds %.6f %.6f %.6f %.6f %.6f %.6f\n",
                  min_.x, min_.y, min_.z, max_.x, max_.y, max_.z);
    os << buf;
    os << "cells";
    for (float v : cells_) {
        std::snprintf(buf, sizeof buf, " %.6f", static_cast<double>(v));
        os << buf;
    }
    os << "\n";
    std::snprintf(buf, sizeof buf, "checksum %016llx\nend\n",
                  static_cast<unsigned long long>(checksumCells(cells_)));
    os << buf;
    return os.str();
}
std::optional<HazeVolume> HazeVolume::parse(const std::string& text,
                                            std::string* error) {
    auto fail = [&](const std::string& e) -> std::optional<HazeVolume> {
        if (error) *error = e;
        return std::nullopt;
    };
    std::istringstream is(text);
    std::string line;
    if (!std::getline(is, line) || line.rfind("LUMEN-HAZE2", 0) != 0)
        return fail("missing LUMEN-HAZE2 header");
    int nx = 0, ny = 0, nz = 0;
    Vec3 mn, mx;
    std::vector<float> cells;
    std::uint64_t wantChecksum = 0;
    bool haveDims = false, haveBounds = false, haveCells = false,
         haveChecksum = false, sawEnd = false;
    while (std::getline(is, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line);
        std::string tag;
        ls >> tag;
        if (tag == "end") { sawEnd = true; break; }
        if (tag == "dims") {
            if (!(ls >> nx >> ny >> nz) || nx < 1 || ny < 1 || nz < 1 ||
                nx > 512 || ny > 512 || nz > 512 ||
                static_cast<std::size_t>(nx) * ny * nz > 64u * 1024 * 1024)
                return fail("bad dims");
            haveDims = true;
        } else if (tag == "bounds") {
            if (!(ls >> mn.x >> mn.y >> mn.z >> mx.x >> mx.y >> mx.z))
                return fail("bad bounds");
            haveBounds = true;
        } else if (tag == "cells") {
            double v;
            while (ls >> v) {
                if (!finite(v) || v < 0) return fail("bad cell value");
                cells.push_back(static_cast<float>(v));
            }
            haveCells = true;
        } else if (tag == "checksum") {
            std::string hex;
            ls >> hex;
            char* endp = nullptr;
            wantChecksum = std::strtoull(hex.c_str(), &endp, 16);
            if (!endp || *endp != '\0') return fail("bad checksum field");
            haveChecksum = true;
        } else return fail("unknown tag: " + tag);
    }
    if (!sawEnd || !haveDims || !haveBounds || !haveCells)
        return fail("incomplete haze volume");
    if (cells.size() != static_cast<std::size_t>(nx) * ny * nz)
        return fail("cell count does not match dims");
    if (haveChecksum && checksumCells(cells) != wantChecksum)
        return fail("checksum mismatch");
    HazeVolume out(mn, mx, nx, ny, nz);
    out.cells_ = std::move(cells);
    return out;
}

} // namespace lumen::viz2

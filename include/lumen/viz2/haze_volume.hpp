#pragma once
// LUMEN viz2 — voxel haze volume model for the visualizer.
// A coarse 3D density grid over the stage volume: hazer emitters inject
// density, semi-Lagrangian advection moves it with the wind, explicit
// diffusion spreads it, decay/vents remove it. Sampling is trilinear;
// ray/beam integrals give optical depth -> Beer-Lambert transmittance so
// beam brightness can follow where the haze actually is. Perf features:
// active-cell sparse stepping, CFL/diffusion substep guards, resolution
// selection under a cell budget, downsample LOD. Visualization model
// only — no photometric or safety claims. Demo mode, CPU only.
#include "lumen/modules/common.hpp"
#include "lumen/render2/volumetric.hpp"
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::viz2 {
using modules::Aabb;
using modules::Vec3;

struct HazeEmitter {
    Vec3 position{};        // hazer outlet, metres
    double ratePerSec = 0.6; // density units injected per second at centre
    double radiusM = 0.8;    // Gaussian falloff radius
    bool enabled = true;
};

struct HazeParams {
    Vec3 windMps{0.05, 0.01, 0.0}; // bulk air movement
    double diffusionM2s = 0.02;    // turbulent diffusion coefficient
    double decayPerSec = 0.01;     // settling / extraction loss rate
    double maxDensity = 3.0;       // clamp (density units, ~1 = thick haze)
    double activeEpsilon = 1e-4;   // below this a cell is "inactive"
    bool openBoundaries = true;    // density advected out of the box is lost
};

struct HazeStats {
    double totalMass = 0;      // sum(density) * cellVolume
    double meanDensity = 0, maxDensity = 0;
    double uniformity01 = 0;   // 1 - coefficient of variation, clamped
    std::size_t activeCells = 0, totalCells = 0;
    double activeFrac = 0;
};

struct HazeStepResult {
    int substeps = 0;          // CFL/diffusion substeps actually taken
    std::size_t activeCells = 0;
    double injectedMass = 0, lostMass = 0; // decay + outflow accounting
    bool dtClamped = false;    // requested dt exceeded the stability cap
};

class HazeVolume {
  public:
    // Grid over [boundsMin, boundsMax] with nx*ny*nz cells. Dimensions are
    // clamped to >=1; degenerate bounds are repaired to a 1 m cube.
    HazeVolume(Vec3 boundsMin, Vec3 boundsMax, int nx, int ny, int nz);
    // Pick dimensions for a target cell size under a hard cell budget
    // (aspect preserved, budget never exceeded).
    static HazeVolume forBudget(Vec3 boundsMin, Vec3 boundsMax,
                                double targetCellM, std::size_t cellBudget);

    [[nodiscard]] int nx() const { return nx_; }
    [[nodiscard]] int ny() const { return ny_; }
    [[nodiscard]] int nz() const { return nz_; }
    [[nodiscard]] std::size_t cellCount() const { return cells_.size(); }
    [[nodiscard]] Vec3 boundsMin() const { return min_; }
    [[nodiscard]] Vec3 boundsMax() const { return max_; }
    [[nodiscard]] Vec3 cellSizeM() const;
    [[nodiscard]] double cellVolumeM3() const;
    [[nodiscard]] std::size_t memoryBytes() const;
    [[nodiscard]] const std::vector<float>& cells() const { return cells_; }

    void clear();
    void fillUniform(double density);
    // Add density in a Gaussian blob (hazer puff / test seeding).
    void addBlob(Vec3 center, double radiusM, double amount);
    void setCell(int x, int y, int z, double density);
    [[nodiscard]] double cellAt(int x, int y, int z) const; // 0 outside

    // Trilinear density at a world point; 0 outside the volume.
    [[nodiscard]] double sample(Vec3 p) const;
    [[nodiscard]] Vec3 gradient(Vec3 p) const; // density per metre

    // Advance the simulation. dt is substepped for CFL (wind) and explicit
    // diffusion stability, capped at maxSubsteps (dtClamped reports a cap).
    HazeStepResult step(double dtSec, const std::vector<HazeEmitter>& emitters,
                        const HazeParams& params = {}, int maxSubsteps = 64);

    [[nodiscard]] HazeStats stats(double activeEpsilon = 1e-4) const;

    // Optical depth along a ray segment: integral of density * sigmaPerUnit
    // (sigma = extinction per metre at density 1). Step = half the smallest
    // cell dimension, capped; empty space still costs samples, so callers
    // should clip maxDistM to the stage. transmittance = exp(-tau).
    [[nodiscard]] double opticalDepth(Vec3 origin, Vec3 dir, double maxDistM,
                                      double sigmaPerUnit = 0.12) const;
    [[nodiscard]] double transmittance(Vec3 origin, Vec3 dir, double maxDistM,
                                       double sigmaPerUnit = 0.12) const;
    // Mean haze density along a beam axis + a 0..1 visibility score
    // (how strongly the beam will read in this haze, saturating).
    struct BeamHaze {
        double meanDensity = 0, peakDensity = 0, visibility01 = 0;
    };
    [[nodiscard]] BeamHaze beamHaze(const render2::BeamCone& beam,
                                    int samples = 24) const;

    // LOD: 2x2x2 box-average downsample (dimensions halve, rounding up).
    [[nodiscard]] HazeVolume downsampled() const;
    // Resample onto new dimensions over the same bounds (trilinear).
    [[nodiscard]] HazeVolume resampled(int nx, int ny, int nz) const;

    // Text round-trip ("LUMEN-HAZE2", dims/bounds + row values + checksum).
    [[nodiscard]] std::string serialize() const;
    static std::optional<HazeVolume> parse(const std::string& text,
                                           std::string* error = nullptr);

  private:
    Vec3 min_, max_;
    int nx_, ny_, nz_;
    std::vector<float> cells_;
    [[nodiscard]] std::size_t index(int x, int y, int z) const {
        return (static_cast<std::size_t>(z) * ny_ + y) * nx_ + x;
    }
    [[nodiscard]] Vec3 cellCenter(int x, int y, int z) const;
};

// Largest stable explicit step for the given grid/params (seconds).
double hazeStableDt(const HazeVolume& v, const HazeParams& p);

} // namespace lumen::viz2

// LUMEN warp — projection mapping & warping (S20.04).
//
// Quad corner-pin homography, mesh warp, edge blending, polygon masking,
// per-output uniformity correction and test patterns over a deterministic
// CPU raster preview. DEMO / VIRTUAL ONLY: nothing drives a projector,
// display, LED sender, DMX or network output. No GPU shader path; the
// raster renderer is a small CPU reference implementation.
#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::warp {

struct Vec2 {
    double x = 0.0, y = 0.0;
    Vec2 operator+(Vec2 o) const { return {x + o.x, y + o.y}; }
    Vec2 operator-(Vec2 o) const { return {x - o.x, y - o.y}; }
    Vec2 operator*(double s) const { return {x * s, y * s}; }
};

struct Color {  // linear-ish 0..1 channels
    double r = 0.0, g = 0.0, b = 0.0;
    Color operator+(Color o) const { return {r + o.r, g + o.g, b + o.b}; }
    Color operator*(double s) const { return {r * s, g * s, b * s}; }
};

enum class Pattern : int { Grid = 0, Crosshatch, White, Gradient, Checker };
const char* patternName(Pattern p);
std::optional<Pattern> patternFromName(const std::string& name);

// Procedural source raster + bilinear sampling (u,v in 0..1, clamped).
struct Raster {
    int width = 0, height = 0;
    std::vector<Color> pixels;  // row-major
    Color at(int x, int y) const;
    Color sampleBilinear(double u, double v) const;
    std::uint32_t checksum() const;  // FNV-1a over quantised pixels
};
Raster makePattern(Pattern p, int width, int height);

// 3x3 projective transform, row-major, m[8] normalised to 1 when possible.
struct Homography {
    std::array<double, 9> m{1, 0, 0, 0, 1, 0, 0, 0, 1};
    std::optional<Vec2> apply(Vec2 p) const;  // nullopt at horizon (w~0)
    std::optional<Homography> inverse() const;
    double determinant() const;
};

// Solve H with H(src[i]) = dst[i] for 4 correspondences (Gaussian
// elimination with partial pivoting on the 8x8 DLT system).
std::optional<Homography> solveHomography(const std::array<Vec2, 4>& src,
                                          const std::array<Vec2, 4>& dst,
                                          std::string* error = nullptr);

// Corner-pin quad in TL,TR,BR,BL order. Valid = finite, simple (no
// bow-tie), convex, every corner triangle area above epsilon.
bool validateQuad(const std::array<Vec2, 4>& quad, std::string* error = nullptr);
double quadArea(const std::array<Vec2, 4>& quad);  // signed shoelace area

// Mesh warp: cols x rows control points in quad-local space (identity =
// regular grid over the unit square). forwardMap: source uv -> warped
// local position (bilinear patch interpolation). inverseMap: warped
// local position -> source uv (patch location + Newton refinement).
struct MeshWarp {
    int cols = 4, rows = 4;
    std::vector<Vec2> points;  // row-major, size cols*rows
    static MeshWarp identity(int cols, int rows);
    bool valid(std::string* error = nullptr) const;
    bool setPoint(int col, int row, Vec2 p, std::string* error = nullptr);
    Vec2 point(int col, int row) const;
    Vec2 forwardMap(double u, double v) const;
    std::optional<Vec2> inverseMap(Vec2 local) const;
};

// Edge blending for multi-projector overlaps. Widths are fractions of
// the surface (0..0.5 per edge); the feather curve is pow(t, gamma) on
// the entering edge and 1-pow(t, gamma) on the leaving edge, so two
// aligned neighbours sharing an overlap sum to exactly 1 for any gamma.
struct EdgeBlend {
    double left = 0.0, right = 0.0, top = 0.0, bottom = 0.0;
    double gamma = 2.2;
    bool valid(std::string* error = nullptr) const;
    double weight(double u, double v) const;  // 0..1
    static double feather(double t, double gamma);
};

// Polygon mask in source uv space with feathered edge (signed distance
// to the polygon boundary) and optional inversion.
struct Mask {
    std::vector<Vec2> polygon;
    bool invert = false;
    double feather = 0.02;  // uv units, 0 = hard edge
    bool enabled = true;
    bool valid(std::string* error = nullptr) const;
    double alpha(double u, double v) const;  // 0..1, 1 = visible
    bool contains(Vec2 p) const;
};

// Per-output brightness / colour uniformity correction.
struct Uniformity {
    double brightness = 1.0;             // 0..2
    double gainR = 1.0, gainG = 1.0, gainB = 1.0;  // 0..2
    double gamma = 1.0;                  // 0.2..4, applied as pow(c, gamma)
    bool valid(std::string* error = nullptr) const;
    Color apply(Color c) const;
};

// One virtual output surface: source pattern -> mesh -> quad corner-pin,
// with blend / masks / uniformity applied in source uv space.
struct Surface {
    std::string name = "Surface";
    std::array<Vec2, 4> quad{Vec2{0.05, 0.05}, Vec2{0.95, 0.05},
                             Vec2{0.95, 0.95}, Vec2{0.05, 0.95}};
    bool meshEnabled = false;
    MeshWarp mesh = MeshWarp::identity(4, 4);
    EdgeBlend blend;
    std::vector<Mask> masks;
    Uniformity uniformity;
    Pattern pattern = Pattern::Grid;
    bool enabled = true;
    bool valid(std::string* error = nullptr) const;
    // Destination (normalised output) point -> source uv, if covered.
    std::optional<Vec2> destToSource(Vec2 dest) const;
};

struct WarpEngine {
    std::vector<Surface> surfaces;
    int active = 0;
    std::string lastError;

    static WarpEngine demo();  // two overlapping blended surfaces
    bool valid(std::string* error = nullptr) const;

    // Deterministic CPU raster render (additive composite, clamped).
    Raster render(int width, int height) const;

    // Validated edits; each pushes an undo snapshot on success only.
    bool setCorner(int surface, int corner, Vec2 p);
    bool resetCorners(int surface);
    bool setPattern(int surface, Pattern p);
    bool setMeshEnabled(int surface, bool enabled, int cols, int rows);
    bool setMeshPoint(int surface, int col, int row, Vec2 p);
    bool setBlend(int surface, EdgeBlend blend);
    bool setMask(int surface, bool enabled, bool invert, double feather);
    bool setUniformity(int surface, Uniformity u);
    bool addSurface();
    bool removeSurface(int surface);
    bool selectSurface(int surface);
    bool undo();
    bool redo();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }

    std::string toJson() const;
    // Atomic: the engine is replaced only if the whole document parses
    // and validates (degenerate / self-intersecting quads rejected).
    bool fromJson(const std::string& json);
    std::string stateJson(int previewW = 96, int previewH = 54) const;

  private:
    std::vector<std::string> undo_, redo_;
    bool commit(Surface next, int surface);  // validate + snapshot + swap
    void snapshot();
};

}  // namespace lumen::warp

// C ABI for the Python/QML bridge (demo/virtual only).
extern "C" {
void* lumen_warp_create_demo();
void lumen_warp_destroy(void* engine);
const char* lumen_warp_state_json(void* engine);
const char* lumen_warp_last_error(void* engine);
const char* lumen_warp_save(void* engine);
int lumen_warp_load(void* engine, const char* json);
int lumen_warp_set_corner(void* engine, int surface, int corner, double x, double y);
int lumen_warp_reset_corners(void* engine, int surface);
int lumen_warp_set_pattern(void* engine, int surface, int pattern);
int lumen_warp_set_mesh(void* engine, int surface, int enabled, int cols, int rows);
int lumen_warp_set_mesh_point(void* engine, int surface, int col, int row, double x, double y);
int lumen_warp_set_blend(void* engine, int surface, double left, double right,
                         double top, double bottom, double gamma);
int lumen_warp_set_mask(void* engine, int surface, int enabled, int invert, double feather);
int lumen_warp_set_uniformity(void* engine, int surface, double brightness,
                              double gainR, double gainG, double gainB, double gamma);
int lumen_warp_add_surface(void* engine);
int lumen_warp_remove_surface(void* engine, int surface);
int lumen_warp_select_surface(void* engine, int surface);
int lumen_warp_undo(void* engine);
int lumen_warp_redo(void* engine);
}

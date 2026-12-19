#pragma once
// Pixel-mapping editor model (S19.02): fixtures as pixels on a grid,
// content generators sampled onto the assigned fixtures and written into
// virtual DMX universe buffers. Demo only: buffers are in-memory bytes,
// nothing is transmitted (no DMX/Art-Net/sACN output).
#include "lumen/led2/pixel_patch.hpp"
#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::led2 {

struct Rgb {
    double r = 0, g = 0, b = 0; // 0..1
    bool operator==(const Rgb&) const = default;
};

enum class Generator { Solid, Gradient, Rainbow, Checker, Plasma, Chase, Bars };
const char* toString(Generator g);
bool generatorFromString(const std::string& s, Generator& out);

struct ContentParams {
    Generator generator = Generator::Plasma;
    Rgb colorA{1.0, 0.15, 0.55};
    Rgb colorB{0.0, 0.75, 1.0};
    double speed = 1.0;      // cycles/sec scale for animated generators
    double scale = 1.0;      // spatial frequency scale (>0)
    double brightness = 1.0; // 0..1 master applied at sampling
    double gamma = 1.0;      // >0, applied at sampling
    bool operator==(const ContentParams&) const = default;
};

// Deterministic content frame, width*height row-major, t in seconds.
std::vector<Rgb> generateContent(int width, int height,
                                 const ContentParams& params, double t);

struct MapFixture {
    std::string id;
    std::string name;
    int universe = 1;  // 1-based virtual universe
    int address = 1;   // 1-based DMX start slot
    ColorFormat format = ColorFormat::RGB;
    bool enabled = true;
    [[nodiscard]] int channels() const { return channelsPerPixel(format); }
    bool operator==(const MapFixture&) const = default;
};

struct PixelMapState {
    int width = 12;
    int height = 6;
    std::vector<MapFixture> fixtures;
    // cells[y*width+x] = fixture id assigned to that pixel, "" = empty.
    // A fixture id appears at most once (enforced by editor ops + load).
    std::vector<std::string> cells;
    ContentParams params;
    bool serpentine = true; // auto-assign wiring order
    bool operator==(const PixelMapState&) const = default;
};

struct FixtureSample {
    std::string fixtureId;
    int cell = -1; // -1 = unassigned
    Rgb color;     // post brightness/gamma
    std::vector<std::uint8_t> bytes; // in fixture channel order
};

struct SampleResult {
    std::vector<Rgb> cellColors; // width*height, content colour per cell
    std::vector<FixtureSample> fixtures;
    std::map<int, std::array<std::uint8_t, 512>> universes; // virtual DMX
    IssueList issues;
    int activeChannels = 0; // non-zero DMX slots written
    std::uint32_t checksum = 0; // FNV-1a over written universe buffers
    [[nodiscard]] bool ok() const { return !hasErrors(issues); }
};

enum class SampleMode { Nearest, Bilinear };

class PixelMapEditor {
  public:
    PixelMapEditor();
    explicit PixelMapEditor(PixelMapState state);

    [[nodiscard]] const PixelMapState& state() const { return state_; }
    [[nodiscard]] const std::string& lastError() const { return lastError_; }
    [[nodiscard]] bool canUndo() const { return !undo_.empty(); }
    [[nodiscard]] bool canRedo() const { return !redo_.empty(); }
    [[nodiscard]] int cellOf(const std::string& fixtureId) const;
    [[nodiscard]] const MapFixture* fixture(const std::string& id) const;

    // Editing ops: each successful op is one undo step; a rejected op
    // changes nothing and sets lastError(). Assign moves the fixture
    // (its old cell empties); an occupant of the target cell becomes
    // unassigned. Fixture ids are unique.
    bool addFixture(MapFixture f);
    bool removeFixture(const std::string& id); // also unassigns it
    bool assign(int x, int y, const std::string& fixtureId);
    bool unassign(int x, int y);
    bool swapCells(int x1, int y1, int x2, int y2);
    bool resize(int width, int height); // keeps in-bounds assignments
    bool autoAssign(bool serpentine);   // fixtures in list order -> chain
    bool clearAssignments();
    bool setParams(ContentParams params);
    bool undo();
    bool redo();

    [[nodiscard]] IssueList validate() const;

    // Content generator -> assigned fixtures -> virtual DMX buffers.
    [[nodiscard]] SampleResult sample(double t) const;
    // Arbitrary source raster sampled at cell centres -> virtual DMX.
    [[nodiscard]] SampleResult sampleSource(const std::vector<Rgb>& source,
                                            int srcW, int srcH,
                                            SampleMode mode) const;

    [[nodiscard]] std::string toJson() const;
    // Replaces state (one undo step); rejects malformed/duplicate data
    // without touching the current state.
    bool fromJson(const std::string& json);

  private:
    bool commit(PixelMapState next, const char* what);
    bool fail(std::string why);
    SampleResult render(const std::vector<Rgb>& cellColors) const;

    PixelMapState state_;
    std::vector<PixelMapState> undo_, redo_;
    std::string lastError_;
};

// Demo rig: 12x6 grid, 60 mixed-format fixtures auto-assigned serpentine
// over universes 1-2, 12 cells left empty for editing. Virtual only.
PixelMapEditor makeDemoPixelMap();

} // namespace lumen::led2

// ---- C ABI for the app bridge (src/app/pixel_map_bridge.py) ----
// Strings returned point to thread-local storage valid until next call.
extern "C" {
void* lumen_pixelmap_create_demo();
void lumen_pixelmap_destroy(void* ed);
const char* lumen_pixelmap_state_json(void* ed);
const char* lumen_pixelmap_sample_json(void* ed, double t);
const char* lumen_pixelmap_last_error(void* ed);
int lumen_pixelmap_assign(void* ed, int cell, int fixtureIndex);
int lumen_pixelmap_unassign(void* ed, int cell);
int lumen_pixelmap_auto_assign(void* ed, int serpentine);
int lumen_pixelmap_clear(void* ed);
int lumen_pixelmap_resize(void* ed, int width, int height);
int lumen_pixelmap_set_generator(void* ed, int generator);
int lumen_pixelmap_set_params(void* ed, double brightness, double speed,
                              double scale);
int lumen_pixelmap_undo(void* ed);
int lumen_pixelmap_redo(void* ed);
const char* lumen_pixelmap_save(void* ed);
int lumen_pixelmap_load(void* ed, const char* json);
}

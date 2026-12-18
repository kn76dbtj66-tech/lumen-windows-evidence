#pragma once
// VideoEngine (mock): source registry, generated test patterns (pixel buffers),
// multi-wall routing, reconnect / resolution-change handling, diagnostics.
// No external SDK, no capture devices, no physical output — synthetic frames.
#include "lumen/modules/common.hpp"
#include "lumen/modules/led_wall.hpp"
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::modules {

enum class SourceKind { TestPattern, SolidColor, Gradient, Checker, Bars, SyntheticCamera, FilePlaceholder };
enum class TestPattern { ColorBars, Checker, Gradient, Grid, Crosshair, MovingBox, RgbSweep };
enum class SourceState { Connected, Disconnected, Reconnecting, Error };

struct VideoSource {
    std::string id, name;
    SourceKind kind = SourceKind::TestPattern;
    TestPattern pattern = TestPattern::ColorBars;
    int width = 1920, height = 1080;
    double fps = 60.0;
    SourceState state = SourceState::Connected;
    ColorRgb solidColor{0.1, 0.1, 0.12};
    std::uint64_t framesGenerated = 0;
    int reconnectCount = 0;
    std::string lastError;
};

struct VideoFrame { // RGBA8
    int width = 0, height = 0;
    std::vector<std::uint8_t> rgba;
    double timeSec = 0;
    std::uint64_t frameNumber = 0;
    [[nodiscard]] std::uint32_t pixel(int x, int y) const;
};

struct VideoDiagnostics {
    int sourceCount = 0, connectedCount = 0, wallCount = 0, routedWallCount = 0;
    std::uint64_t totalFrames = 0;
    std::vector<std::string> warnings;
};

class VideoEngine {
public:
    bool addSource(VideoSource s);
    bool removeSource(const std::string& id);
    [[nodiscard]] const VideoSource* source(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> sourceIds() const;

    // Lifecycle simulation
    bool disconnect(const std::string& id, std::string reason = "signal lost (mock)");
    bool reconnect(const std::string& id);                    // Disconnected/Error -> Connected
    bool changeResolution(const std::string& id, int w, int h); // keeps routing, flags warning
    bool setPattern(const std::string& id, TestPattern p);

    // Generate one synthetic frame. Disconnected sources yield a slate frame
    // (dark + magenta border) so walls never show stale content silently.
    std::optional<VideoFrame> generateFrame(const std::string& id, double timeSec);
    static VideoFrame makeTestPattern(TestPattern p, int w, int h, double timeSec);
    static VideoFrame makeSolid(int w, int h, ColorRgb c);

    // Walls + routing
    bool addWall(LedWall wall);
    bool removeWall(const std::string& id);
    LedWall* wall(const std::string& id);
    [[nodiscard]] const LedWall* wall(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> wallIds() const;
    bool route(const std::string& wallId, const std::string& sourceId,
               LedWall::SourceRect rect = {});
    bool unroute(const std::string& wallId);
    // Render routed source frames into every wall canvas (nearest-neighbour
    // scale of the source rect). Returns walls rendered.
    int renderToWalls(double timeSec);

    [[nodiscard]] VideoDiagnostics diagnostics() const;
private:
    VideoSource* sourceMut(const std::string& id);
    std::vector<VideoSource> sources_;
    std::vector<LedWall> walls_;
    std::vector<std::string> warnings_;
};

} // namespace lumen::modules

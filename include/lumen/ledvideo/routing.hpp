#pragma once
// Video routing registry: sources -> canvases/walls, fallback + stale policy,
// AI content-suggestion hooks (validated, previewable intents only), and the
// pixel-mapping performance benchmark. Virtual/demo only.
#include "lumen/ledvideo/sources.hpp"
#include "lumen/ledvideo/wall.hpp"
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::ledvideo {

struct Route {
    std::string id;
    std::string wallId;
    std::string sourceId;
    std::string fallbackSourceId;   // used when primary missing/stale/disconnected
    RectF srcRect{0, 0, 1, 1};
    FitMode fit = FitMode::Cover;
    SampleMode sample = SampleMode::Bilinear;
    MappingMode mapping = MappingMode::SerpentineRows;
    MappingScope scope = MappingScope::PanelChain;
    ColorAdjust adjust{};
    int priority = 0;               // higher wins when routes target same wall
    bool enabled = true;
    std::int64_t staleThresholdUs = 500'000;
    bool slateOnNoSignal = true;    // magenta slate instead of stale/black
};

struct RouteRenderResult {
    bool ok = false;
    std::string wallId, routeId, usedSourceId;
    bool fallbackUsed = false, slateUsed = false, stale = false;
    Frame canvas;
    std::vector<Pixel> chainOrder;
    MappingDiagnostics mapping;
    std::vector<std::string> warnings;
    std::int64_t renderUs = 0;
};

struct RoutingDiagnostics {
    int walls = 0, routes = 0, enabledRoutes = 0, unroutedWalls = 0;
    std::vector<std::string> warnings;
};

class Router {
public:
    explicit Router(SourceRegistry& sources) : sources_(sources) {}
    // Walls are referenced, not owned; caller keeps them alive.
    bool addWall(WallDesigner& wall, std::string* error = nullptr);
    bool removeWall(const std::string& wallId);
    [[nodiscard]] std::vector<std::string> wallIds() const;

    bool addRoute(Route route, std::string* error = nullptr);
    bool removeRoute(const std::string& routeId);
    bool setRouteEnabled(const std::string& routeId, bool enabled);
    bool setRouteSource(const std::string& routeId, const std::string& sourceId);
    [[nodiscard]] const Route* route(const std::string& routeId) const;
    [[nodiscard]] std::vector<Route> routesForWall(const std::string& wallId) const;
    [[nodiscard]] std::vector<Route> routesForSource(const std::string& sourceId) const;
    // Highest-priority enabled route for a wall (ties: first added).
    [[nodiscard]] const Route* activeRoute(const std::string& wallId) const;

    // Poll sources then render one wall / all walls.
    RouteRenderResult renderWall(const std::string& wallId, std::int64_t nowUs);
    std::vector<RouteRenderResult> renderAll(std::int64_t nowUs);
    [[nodiscard]] RoutingDiagnostics diagnostics() const;
private:
    SourceRegistry& sources_;
    std::map<std::string, WallDesigner*> walls_;
    std::vector<Route> routes_;
    std::map<std::string, PixelMapper> mappers_; // keyed by wall+mode+scope
};

// ---------------- AI content suggestion hooks ----------------
// AI never mutates the show directly: it returns ranked, previewable
// suggestions carrying a validated intent; the operator applies (undoably)
// or teaches via accept/reject/edit feedback that re-weights future ranks.
enum class SuggestionKind { Pattern, GradientWash, LogoSafe, BeatReactive,
                            AmbientSlow, HighContrast, BrandPalette };
struct ContentContext {
    std::string genre = "generic";   // e.g. edm/rock/corporate/wedding
    double energy = 0.5;             // 0..1 from audio analysis
    double bpm = 0;
    double targetBrightness = 0.8;   // 0..1
    double wallAspect = 16.0 / 9.0;
    bool curvedWall = false;
    bool logoSafeAreaRequired = false;
    std::vector<Pixel> brandPalette;
    bool strobeAllowed = false;      // safety: default off
};
struct ContentSuggestion {
    std::string id;
    SuggestionKind kind = SuggestionKind::Pattern;
    std::string title, rationale, explain;
    double confidence = 0;           // 0..1
    PatternKind pattern = PatternKind::GradientH;
    std::vector<Pixel> palette;
    double motionSpeed = 1.0;
    double brightness = 0.8;         // 0..1
    double flashRateHz = 0;          // hard-capped by validation
    FitMode fit = FitMode::Cover;
    double safeMarginFrac = 0.05;
    bool requiresPreview = true;
    std::string intentJson;          // validated apply-intent (no direct mutation)
};
enum class TeachFeedback { Accepted, Rejected, Edited };

class AiContentAdvisor {
public:
    // read + suggest
    [[nodiscard]] std::vector<ContentSuggestion> suggest(const ContentContext& ctx,
                                                         const WallStats* wall = nullptr) const;
    // explain
    [[nodiscard]] std::string explain(const ContentSuggestion& s) const;
    // preview: render the suggestion at thumbnail size (no state change)
    [[nodiscard]] Frame preview(const ContentSuggestion& s, int width = 320,
                                int height = 180, double timeSec = 0) const;
    // teach: adjust kind weights; returns new weight for that kind
    double teach(SuggestionKind kind, TeachFeedback feedback);
    [[nodiscard]] double weight(SuggestionKind kind) const;
    // Safety envelope validation/clamping. Returns issues found (empty=clean);
    // the suggestion is clamped in-place to the envelope either way.
    static std::vector<std::string> validate(ContentSuggestion& s, bool strobeAllowed);
    [[nodiscard]] std::string weightsToJson() const;
    bool weightsFromJson(const std::string& text);
private:
    std::map<SuggestionKind, double> weights_;
};
std::string toString(SuggestionKind k);

// ---------------- benchmark ----------------
struct BenchmarkResult {
    std::string name;
    std::int64_t pixels = 0;
    int iterations = 0;
    double totalMs = 0, avgMs = 0, megaPixelsPerSec = 0;
    double budgetMs = 0;
    bool withinBudget = false;
    std::uint64_t checksum = 0; // prevents dead-code elimination, proves work
};
// Build a cols x rows wall of panelPx-square panels, map a pattern source,
// render `iterations` frames through the full chain-order pipeline.
BenchmarkResult runPixelMappingBenchmark(int cols = 16, int rows = 9, int panelPx = 128,
                                         int iterations = 20,
                                         MappingMode mode = MappingMode::SerpentineRows);
BenchmarkResult runPatternBenchmark(int width = 1920, int height = 1080, int iterations = 20);

} // namespace lumen::ledvideo

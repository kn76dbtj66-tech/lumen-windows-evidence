#include "lumen/ledvideo/routing.hpp"
#include <algorithm>
#include <chrono>
#include <ctime>
#include <cmath>
#include <cstdio>
#include <sstream>

namespace lumen::ledvideo {
namespace {
std::string num(double v) { char b[64]; std::snprintf(b, 64, "%.6g", v); return b; }
double cpuMsSince(std::clock_t t0) {
    return 1000.0 * double(std::clock() - t0) / CLOCKS_PER_SEC;
}
std::int64_t nowSteadyUs() {
    return std::chrono::duration_cast<std::chrono::microseconds>(
               std::chrono::steady_clock::now().time_since_epoch()).count();
}
} // namespace

// ---------------- Router ----------------
bool Router::addWall(WallDesigner& wall, std::string* error) {
    const std::string& id = wall.config().id;
    if (id.empty()) { if (error) *error = "wall id empty"; return false; }
    if (walls_.count(id)) { if (error) *error = "duplicate wall id: " + id; return false; }
    walls_[id] = &wall; return true;
}
bool Router::removeWall(const std::string& wallId) {
    routes_.erase(std::remove_if(routes_.begin(), routes_.end(),
                  [&](const Route& r) { return r.wallId == wallId; }), routes_.end());
    return walls_.erase(wallId) > 0;
}
std::vector<std::string> Router::wallIds() const {
    std::vector<std::string> out;
    for (auto& [id, w] : walls_) out.push_back(id);
    return out;
}
bool Router::addRoute(Route route, std::string* error) {
    auto fail = [&](std::string m) { if (error) *error = std::move(m); return false; };
    if (route.id.empty()) return fail("route id empty");
    if (this->route(route.id)) return fail("duplicate route id: " + route.id);
    if (!walls_.count(route.wallId)) return fail("unknown wall: " + route.wallId);
    if (!sources_.find(route.sourceId)) return fail("unknown source: " + route.sourceId);
    if (!route.fallbackSourceId.empty() && !sources_.find(route.fallbackSourceId))
        return fail("unknown fallback source: " + route.fallbackSourceId);
    if (route.srcRect.u1 <= route.srcRect.u0 || route.srcRect.v1 <= route.srcRect.v0)
        return fail("empty source rect");
    routes_.push_back(std::move(route)); return true;
}
bool Router::removeRoute(const std::string& routeId) {
    auto before = routes_.size();
    routes_.erase(std::remove_if(routes_.begin(), routes_.end(),
                  [&](const Route& r) { return r.id == routeId; }), routes_.end());
    return routes_.size() != before;
}
bool Router::setRouteEnabled(const std::string& routeId, bool enabled) {
    for (auto& r : routes_) if (r.id == routeId) { r.enabled = enabled; return true; }
    return false;
}
bool Router::setRouteSource(const std::string& routeId, const std::string& sourceId) {
    if (!sources_.find(sourceId)) return false;
    for (auto& r : routes_) if (r.id == routeId) { r.sourceId = sourceId; return true; }
    return false;
}
const Route* Router::route(const std::string& routeId) const {
    for (auto& r : routes_) if (r.id == routeId) return &r;
    return nullptr;
}
std::vector<Route> Router::routesForWall(const std::string& wallId) const {
    std::vector<Route> out;
    for (auto& r : routes_) if (r.wallId == wallId) out.push_back(r);
    return out;
}
std::vector<Route> Router::routesForSource(const std::string& sourceId) const {
    std::vector<Route> out;
    for (auto& r : routes_)
        if (r.sourceId == sourceId || r.fallbackSourceId == sourceId) out.push_back(r);
    return out;
}
const Route* Router::activeRoute(const std::string& wallId) const {
    const Route* best = nullptr;
    for (auto& r : routes_)
        if (r.wallId == wallId && r.enabled && (!best || r.priority > best->priority))
            best = &r;
    return best;
}

RouteRenderResult Router::renderWall(const std::string& wallId, std::int64_t nowUs) {
    std::int64_t t0 = nowSteadyUs();
    RouteRenderResult res; res.wallId = wallId;
    auto wit = walls_.find(wallId);
    if (wit == walls_.end()) { res.warnings.push_back("unknown wall: " + wallId); return res; }
    WallDesigner& wall = *wit->second;
    WallStats stats = wall.stats();
    sources_.pollAll(nowUs);
    const Route* route = activeRoute(wallId);
    if (!route) {
        res.warnings.push_back("no enabled route for wall " + wallId);
        res.canvas = Frame(stats.widthPx, stats.heightPx, {0, 0, 0, 255});
        res.renderUs = nowSteadyUs() - t0;
        return res;
    }
    res.routeId = route->id;
    auto usable = [&](const std::string& sourceId) -> const Frame* {
        const IFrameTransport* t = sources_.find(sourceId);
        if (!t) return nullptr;
        if (t->state() == SourceState::Disconnected ||
            t->state() == SourceState::Reconnecting ||
            t->state() == SourceState::Error || t->state() == SourceState::Stopped)
            return nullptr;
        const Frame* f = sources_.latestFrame(sourceId);
        if (!f || !f->valid()) return nullptr;
        if (nowUs - f->timestampUs > route->staleThresholdUs) return nullptr;
        return f;
    };
    const Frame* frame = usable(route->sourceId);
    res.usedSourceId = route->sourceId;
    if (!frame && !route->fallbackSourceId.empty()) {
        frame = usable(route->fallbackSourceId);
        if (frame) {
            res.fallbackUsed = true;
            res.usedSourceId = route->fallbackSourceId;
            res.warnings.push_back("primary source unavailable, fallback in use");
        }
    }
    // Stale-but-present primary is reported even when slate/fallback wins.
    if (const Frame* any = sources_.latestFrame(route->sourceId);
        any && nowUs - any->timestampUs > route->staleThresholdUs)
        res.stale = true;

    std::string key = wallId + "|" + toString(route->mapping) + "|" +
                      std::to_string(int(route->scope)) + "|" +
                      std::to_string(stats.widthPx) + "x" + std::to_string(stats.heightPx) +
                      "|" + std::to_string(stats.panelCount) + "|" +
                      std::to_string(stats.enabledPanels);
    PixelMapper& mapper = mappers_[key];
    if (!mapper.built()) mapper.build(wall, route->mapping, route->scope);

    Frame source;
    if (frame) source = *frame;
    else if (route->slateOnNoSignal) {
        source = makePattern(PatternKind::MagentaSlate,
                             std::max(16, stats.widthPx), std::max(16, stats.heightPx));
        res.slateUsed = true; res.usedSourceId.clear();
        res.warnings.push_back("no signal: slate shown (never stale content)");
    } else {
        source = Frame(std::max(1, stats.widthPx), std::max(1, stats.heightPx),
                       {0, 0, 0, 255});
        res.warnings.push_back("no signal: black");
    }
    RenderedWall rendered = mapper.render(wall, source, route->srcRect, route->fit,
                                          route->sample, route->adjust);
    res.canvas = std::move(rendered.canvas);
    res.chainOrder = std::move(rendered.chainOrder);
    res.mapping = rendered.diagnostics;
    for (auto& w : rendered.diagnostics.warnings) res.warnings.push_back(w);
    res.ok = true;
    res.renderUs = nowSteadyUs() - t0;
    return res;
}
std::vector<RouteRenderResult> Router::renderAll(std::int64_t nowUs) {
    std::vector<RouteRenderResult> out;
    for (auto& [id, w] : walls_) out.push_back(renderWall(id, nowUs));
    return out;
}
RoutingDiagnostics Router::diagnostics() const {
    RoutingDiagnostics d;
    d.walls = int(walls_.size()); d.routes = int(routes_.size());
    for (auto& r : routes_) if (r.enabled) ++d.enabledRoutes;
    for (auto& [id, w] : walls_) {
        if (!activeRoute(id)) {
            ++d.unroutedWalls;
            d.warnings.push_back("wall " + id + " has no enabled route");
        }
        int enabled = 0;
        for (auto& r : routes_) if (r.wallId == id && r.enabled) ++enabled;
        if (enabled > 1)
            d.warnings.push_back("wall " + id + ": " + std::to_string(enabled) +
                                 " enabled routes, highest priority wins");
    }
    for (auto& r : routes_) {
        if (!sources_.find(r.sourceId))
            d.warnings.push_back("route " + r.id + ": source missing " + r.sourceId);
        if (r.fallbackSourceId.empty())
            d.warnings.push_back("route " + r.id + ": no fallback source");
    }
    return d;
}

// ---------------- AI advisor ----------------
double AiContentAdvisor::weight(SuggestionKind kind) const {
    auto it = weights_.find(kind);
    return it == weights_.end() ? 1.0 : it->second;
}
double AiContentAdvisor::teach(SuggestionKind kind, TeachFeedback feedback) {
    double w = weight(kind);
    switch (feedback) {
        case TeachFeedback::Accepted: w *= 1.15; break;
        case TeachFeedback::Rejected: w *= 0.7; break;
        case TeachFeedback::Edited: w *= 1.05; break;
    }
    w = std::clamp(w, 0.1, 3.0);
    weights_[kind] = w;
    return w;
}
std::vector<std::string> AiContentAdvisor::validate(ContentSuggestion& s, bool strobeAllowed) {
    std::vector<std::string> issues;
    if (s.brightness < 0 || s.brightness > 1) {
        issues.push_back("brightness clamped to 0..1");
        s.brightness = std::clamp(s.brightness, 0.0, 1.0);
    }
    double flashCap = strobeAllowed ? 3.0 : 0.0; // photosafety envelope
    if (s.flashRateHz > flashCap) {
        issues.push_back("flash rate capped at " + num(flashCap) + " Hz");
        s.flashRateHz = flashCap;
    }
    if (s.motionSpeed < 0 || s.motionSpeed > 4) {
        issues.push_back("motion speed clamped to 0..4");
        s.motionSpeed = std::clamp(s.motionSpeed, 0.0, 4.0);
    }
    if (s.safeMarginFrac < 0.02) {
        issues.push_back("safe margin raised to 2%");
        s.safeMarginFrac = 0.02;
    }
    s.confidence = std::clamp(s.confidence, 0.0, 1.0);
    s.requiresPreview = true;
    return issues;
}
std::vector<ContentSuggestion> AiContentAdvisor::suggest(const ContentContext& ctx,
                                                         const WallStats* wall) const {
    std::vector<ContentSuggestion> out;
    double aspect = wall && wall->aspect > 0 ? wall->aspect : ctx.wallAspect;
    auto base = [&](SuggestionKind kind, std::string title, PatternKind pattern) {
        ContentSuggestion s;
        s.kind = kind; s.title = std::move(title); s.pattern = pattern;
        s.id = "sug-" + toString(kind);
        s.brightness = std::clamp(ctx.targetBrightness, 0.0, 1.0);
        s.palette = ctx.brandPalette;
        s.fit = aspect > 2.2 ? FitMode::Cover : FitMode::Contain;
        s.safeMarginFrac = ctx.logoSafeAreaRequired ? 0.08 : 0.05;
        if (ctx.curvedWall) s.safeMarginFrac += 0.03; // keep content off tight edges
        return s;
    };
    {   auto s = base(SuggestionKind::GradientWash, "Slow brand gradient wash",
                      PatternKind::GradientH);
        s.confidence = 0.55 + 0.3 * (1 - ctx.energy);
        s.motionSpeed = 0.3 + ctx.energy;
        s.rationale = "Low-risk ambient fill matched to wall aspect " + num(aspect);
        out.push_back(s); }
    if (ctx.energy > 0.55) {
        auto s = base(SuggestionKind::BeatReactive, "Beat-reactive motion",
                      PatternKind::MovingBox);
        s.confidence = 0.45 + 0.45 * ctx.energy;
        s.motionSpeed = ctx.bpm > 0 ? std::clamp(ctx.bpm / 120.0, 0.5, 2.0) : 1.2;
        s.flashRateHz = ctx.strobeAllowed ? 2.0 : 0.0;
        s.rationale = "Energy " + num(ctx.energy) +
                      (ctx.bpm > 0 ? " at " + num(ctx.bpm) + " BPM" : "") +
                      " suits reactive motion";
        out.push_back(s);
    }
    if (ctx.energy <= 0.55) {
        auto s = base(SuggestionKind::AmbientSlow, "Ambient slow drift",
                      PatternKind::GradientV);
        s.confidence = 0.5 + 0.35 * (1 - ctx.energy);
        s.motionSpeed = 0.25;
        s.rationale = "Calm section: slow drift avoids competing with stage focus";
        out.push_back(s);
    }
    if (ctx.logoSafeAreaRequired || ctx.genre == "corporate") {
        auto s = base(SuggestionKind::LogoSafe, "Logo-safe framed content",
                      PatternKind::SafeArea);
        s.confidence = 0.8; s.motionSpeed = 0.1;
        s.rationale = "Keeps logos/text inside title-safe area";
        out.push_back(s);
    }
    if (!ctx.brandPalette.empty()) {
        auto s = base(SuggestionKind::BrandPalette, "Brand palette wash",
                      PatternKind::Solid);
        s.confidence = 0.7; s.motionSpeed = 0.2;
        s.rationale = "Uses supplied brand palette (" +
                      std::to_string(ctx.brandPalette.size()) + " colours)";
        out.push_back(s);
    }
    {   auto s = base(SuggestionKind::HighContrast, "High-contrast graphics",
                      PatternKind::Checker);
        s.confidence = ctx.genre == "edm" ? 0.65 : 0.4;
        s.motionSpeed = 0.8;
        s.rationale = "Maximum legibility at distance / on camera";
        out.push_back(s); }
    {   auto s = base(SuggestionKind::Pattern, "Calibration pattern check",
                      PatternKind::PanelId);
        s.confidence = 0.3; s.motionSpeed = 0;
        s.rationale = "Verify panel order/orientation before show content";
        out.push_back(s); }

    for (auto& s : out) {
        s.confidence = std::clamp(s.confidence * weight(s.kind), 0.0, 1.0);
        validate(s, ctx.strobeAllowed);
        s.explain = explain(s);
        std::ostringstream intent;
        intent << "{\"intent\":\"apply-content\",\"kind\":\"" << toString(s.kind)
               << "\",\"pattern\":\"" << toString(s.pattern)
               << "\",\"brightness\":" << num(s.brightness)
               << ",\"motionSpeed\":" << num(s.motionSpeed)
               << ",\"flashRateHz\":" << num(s.flashRateHz)
               << ",\"fit\":\"" << toString(s.fit)
               << "\",\"safeMarginFrac\":" << num(s.safeMarginFrac)
               << ",\"requiresPreview\":true,\"undoable\":true}";
        s.intentJson = intent.str();
    }
    std::sort(out.begin(), out.end(), [](const ContentSuggestion& a,
                                         const ContentSuggestion& b) {
        return a.confidence > b.confidence; });
    return out;
}
std::string AiContentAdvisor::explain(const ContentSuggestion& s) const {
    std::ostringstream o;
    o << s.title << " (confidence " << num(s.confidence) << "): " << s.rationale
      << ". Pattern " << toString(s.pattern) << ", brightness " << num(s.brightness)
      << ", motion x" << num(s.motionSpeed) << ", flash " << num(s.flashRateHz)
      << " Hz, fit " << toString(s.fit) << ", safe margin "
      << num(s.safeMarginFrac * 100) << "%. Preview required; apply is an "
         "undoable intent, never a direct mutation.";
    return o.str();
}
Frame AiContentAdvisor::preview(const ContentSuggestion& s, int width, int height,
                                double timeSec) const {
    PatternOptions opt;
    opt.speed = s.motionSpeed;
    if (!s.palette.empty()) opt.colorA = s.palette.front();
    Frame f = makePattern(s.pattern, width, height, timeSec, 0, opt);
    ColorAdjust adj; adj.brightness = s.brightness;
    f.applyColor(adj);
    return f;
}
std::string AiContentAdvisor::weightsToJson() const {
    std::ostringstream o; o << "{\"schema\":\"lumen.ledvideo.ai-weights/1\",\"weights\":{";
    bool first = true;
    for (auto& [kind, w] : weights_) {
        o << (first ? "" : ",") << "\"" << toString(kind) << "\":" << num(w);
        first = false;
    }
    o << "}}";
    return o.str();
}
bool AiContentAdvisor::weightsFromJson(const std::string& text) {
    // Tiny tolerant scan for "kind":number pairs inside our own format.
    bool any = false;
    for (int i = 0; i <= int(SuggestionKind::BrandPalette); ++i) {
        auto kind = SuggestionKind(i);
        std::string key = "\"" + toString(kind) + "\":";
        auto pos = text.find(key);
        if (pos == std::string::npos) continue;
        const char* begin = text.c_str() + pos + key.size();
        char* end = nullptr;
        double v = std::strtod(begin, &end);
        if (end != begin) { weights_[kind] = std::clamp(v, 0.1, 3.0); any = true; }
    }
    return any;
}
std::string toString(SuggestionKind k) {
    switch (k) { case SuggestionKind::Pattern: return "pattern";
        case SuggestionKind::GradientWash: return "gradient-wash";
        case SuggestionKind::LogoSafe: return "logo-safe";
        case SuggestionKind::BeatReactive: return "beat-reactive";
        case SuggestionKind::AmbientSlow: return "ambient-slow";
        case SuggestionKind::HighContrast: return "high-contrast";
        case SuggestionKind::BrandPalette: return "brand-palette"; }
    return "?";
}

// ---------------- benchmark ----------------
BenchmarkResult runPixelMappingBenchmark(int cols, int rows, int panelPx,
                                         int iterations, MappingMode mode) {
    BenchmarkResult r;
    r.name = "pixel-mapping " + toString(mode);
    r.iterations = std::max(1, iterations);
    WallConfig cfg; cfg.id = "bench-wall"; cfg.cols = cols; cfg.rows = rows;
    WallDesigner wall(cfg);
    wall.createGrid(PanelSpec::p500x500(panelPx), cols, rows);
    WallStats s = wall.stats();
    r.pixels = s.totalPixels;
    PixelMapper mapper;
    mapper.build(wall, mode, MappingScope::PanelChain);
    Frame source = makePattern(PatternKind::GradientH, s.widthPx, s.heightPx);
    std::uint64_t checksum = 0;
    std::clock_t t0 = std::clock(); // process CPU time, not wall (shared CI)
    for (int i = 0; i < r.iterations; ++i) {
        RenderedWall out = mapper.render(wall, source, {}, FitMode::Stretch,
                                         SampleMode::Nearest);
        checksum ^= out.chainOrder.size() + (out.canvas.valid() ? out.canvas.pixels()[out.canvas.pixelCount()/2].packedRgba() : 0);
        if (!out.chainOrder.empty()) checksum += out.chainOrder.front().packedRgba();
    }
    r.totalMs = cpuMsSince(t0);
    r.avgMs = r.totalMs / r.iterations;
    r.megaPixelsPerSec = r.avgMs > 0 ? (r.pixels / 1e6) / (r.avgMs / 1000.0) : 0;
    r.budgetMs = 16.7; // one 60 fps frame for the whole mapping stage
    r.withinBudget = r.avgMs <= r.budgetMs;
    r.checksum = checksum;
    return r;
}
BenchmarkResult runPatternBenchmark(int width, int height, int iterations) {
    BenchmarkResult r;
    r.name = "test-pattern generation";
    r.iterations = std::max(1, iterations);
    r.pixels = std::int64_t(width) * height;
    std::uint64_t checksum = 0;
    std::clock_t t0 = std::clock();
    for (int i = 0; i < r.iterations; ++i) {
        Frame f = makePattern(PatternKind::ColorBars, width, height, i * 0.016, i);
        checksum ^= f.checksum();
    }
    r.totalMs = cpuMsSince(t0);
    r.avgMs = r.totalMs / r.iterations;
    r.megaPixelsPerSec = r.avgMs > 0 ? (r.pixels / 1e6) / (r.avgMs / 1000.0) : 0;
    r.budgetMs = 16.7;
    r.withinBudget = r.avgMs <= r.budgetMs;
    r.checksum = checksum;
    return r;
}

} // namespace lumen::ledvideo

#include "lumen/modules/video_engine.hpp"
#include <algorithm>
#include <cmath>
#include <map>

namespace lumen::modules {

std::uint32_t VideoFrame::pixel(int x, int y) const {
    if (x < 0 || y < 0 || x >= width || y >= height) return 0;
    std::size_t i = (static_cast<std::size_t>(y) * width + x) * 4;
    if (i + 3 >= rgba.size()) return 0;
    return (static_cast<std::uint32_t>(rgba[i]) << 24) |
           (static_cast<std::uint32_t>(rgba[i + 1]) << 16) |
           (static_cast<std::uint32_t>(rgba[i + 2]) << 8) |
           static_cast<std::uint32_t>(rgba[i + 3]);
}

namespace {
void put(VideoFrame& f, int x, int y, int r, int g, int b) {
    std::size_t i = (static_cast<std::size_t>(y) * f.width + x) * 4;
    f.rgba[i] = static_cast<std::uint8_t>(std::clamp(r, 0, 255));
    f.rgba[i + 1] = static_cast<std::uint8_t>(std::clamp(g, 0, 255));
    f.rgba[i + 2] = static_cast<std::uint8_t>(std::clamp(b, 0, 255));
    f.rgba[i + 3] = 255;
}
} // namespace

VideoFrame VideoEngine::makeSolid(int w, int h, ColorRgb c) {
    VideoFrame f;
    f.width = std::max(1, w); f.height = std::max(1, h);
    f.rgba.assign(static_cast<std::size_t>(f.width) * f.height * 4, 255);
    for (int y = 0; y < f.height; ++y)
        for (int x = 0; x < f.width; ++x)
            put(f, x, y, int(c.r * 255), int(c.g * 255), int(c.b * 255));
    return f;
}

VideoFrame VideoEngine::makeTestPattern(TestPattern p, int w, int h, double timeSec) {
    VideoFrame f;
    f.width = std::max(1, w); f.height = std::max(1, h);
    f.timeSec = timeSec;
    f.rgba.assign(static_cast<std::size_t>(f.width) * f.height * 4, 255);
    static const int bars[7][3] = {{191,191,191},{191,191,0},{0,191,191},{0,191,0},
                                   {191,0,191},{191,0,0},{0,0,191}};
    for (int y = 0; y < f.height; ++y) {
        for (int x = 0; x < f.width; ++x) {
            double u = f.width > 1 ? double(x) / (f.width - 1) : 0;
            double v = f.height > 1 ? double(y) / (f.height - 1) : 0;
            switch (p) {
                case TestPattern::ColorBars: {
                    int idx = std::min(6, x * 7 / f.width);
                    put(f, x, y, bars[idx][0], bars[idx][1], bars[idx][2]);
                    break;
                }
                case TestPattern::Checker: {
                    int cell = std::max(1, f.width / 16);
                    bool on = ((x / cell) + (y / cell)) % 2 == 0;
                    put(f, x, y, on ? 240 : 20, on ? 240 : 20, on ? 240 : 20);
                    break;
                }
                case TestPattern::Gradient:
                    put(f, x, y, int(u * 255), int(v * 255), int((1 - u) * 255));
                    break;
                case TestPattern::Grid: {
                    int step = std::max(1, f.width / 16);
                    bool line = (x % step == 0) || (y % step == 0);
                    put(f, x, y, line ? 34 : 17, line ? 211 : 19, line ? 238 : 24);
                    break;
                }
                case TestPattern::Crosshair: {
                    bool line = std::abs(x - f.width / 2) <= 1 || std::abs(y - f.height / 2) <= 1;
                    bool border = x < 2 || y < 2 || x >= f.width - 2 || y >= f.height - 2;
                    if (line || border) put(f, x, y, 99, 102, 241);
                    else put(f, x, y, 17, 19, 24);
                    break;
                }
                case TestPattern::MovingBox: {
                    double phase = std::fmod(std::max(0.0, timeSec) * 0.25, 1.0);
                    int bw = std::max(2, f.width / 8), bh = std::max(2, f.height / 8);
                    int bx = int(phase * std::max(0, f.width - bw));
                    int by = f.height / 2 - bh / 2;
                    bool in = x >= bx && x < bx + bw && y >= by && y < by + bh;
                    put(f, x, y, in ? 34 : 17, in ? 211 : 19, in ? 238 : 24);
                    break;
                }
                case TestPattern::RgbSweep: {
                    double hue = std::fmod(u + timeSec * 0.1, 1.0) * 6.0;
                    int i = int(std::floor(hue)) % 6;
                    double fr = hue - std::floor(hue);
                    int up = int(fr * 255), down = int((1 - fr) * 255);
                    int rgb[6][3] = {{255,up,0},{down,255,0},{0,255,up},{0,down,255},{up,0,255},{255,0,down}};
                    put(f, x, y, rgb[i][0], rgb[i][1], rgb[i][2]);
                    break;
                }
            }
        }
    }
    return f;
}

bool VideoEngine::addSource(VideoSource s) {
    if (s.id.empty() || source(s.id)) return false;
    if (s.width < 1 || s.height < 1 || s.width > 16384 || s.height > 16384) return false;
    sources_.push_back(std::move(s));
    return true;
}
bool VideoEngine::removeSource(const std::string& id) {
    auto it = std::find_if(sources_.begin(), sources_.end(),
                           [&](const VideoSource& s) { return s.id == id; });
    if (it == sources_.end()) return false;
    sources_.erase(it);
    for (auto& w : walls_) if (w.sourceId() == id) w.setSourceId("");
    return true;
}
const VideoSource* VideoEngine::source(const std::string& id) const {
    for (auto& s : sources_) if (s.id == id) return &s;
    return nullptr;
}
VideoSource* VideoEngine::sourceMut(const std::string& id) {
    for (auto& s : sources_) if (s.id == id) return &s;
    return nullptr;
}
std::vector<std::string> VideoEngine::sourceIds() const {
    std::vector<std::string> out;
    for (auto& s : sources_) out.push_back(s.id);
    return out;
}

bool VideoEngine::disconnect(const std::string& id, std::string reason) {
    auto* s = sourceMut(id);
    if (!s || s->state == SourceState::Disconnected) return false;
    s->state = SourceState::Disconnected;
    s->lastError = std::move(reason);
    warnings_.push_back("source " + id + " disconnected: " + s->lastError);
    return true;
}
bool VideoEngine::reconnect(const std::string& id) {
    auto* s = sourceMut(id);
    if (!s || s->state == SourceState::Connected) return false;
    s->state = SourceState::Connected;
    s->reconnectCount++;
    s->lastError.clear();
    return true;
}
bool VideoEngine::changeResolution(const std::string& id, int w, int h) {
    auto* s = sourceMut(id);
    if (!s || w < 1 || h < 1 || w > 16384 || h > 16384) return false;
    if (s->width == w && s->height == h) return true;
    warnings_.push_back("source " + id + " resolution " + std::to_string(s->width) + "x" +
                        std::to_string(s->height) + " -> " + std::to_string(w) + "x" +
                        std::to_string(h) + " (routing kept, walls rescale)");
    s->width = w; s->height = h;
    return true;
}
bool VideoEngine::setPattern(const std::string& id, TestPattern p) {
    auto* s = sourceMut(id);
    if (!s) return false;
    s->pattern = p;
    if (s->kind != SourceKind::SolidColor) s->kind = SourceKind::TestPattern;
    return true;
}

std::optional<VideoFrame> VideoEngine::generateFrame(const std::string& id, double timeSec) {
    auto* s = sourceMut(id);
    if (!s) return std::nullopt;
    VideoFrame f;
    if (s->state != SourceState::Connected) {
        // Slate: dark with magenta border — visibly "no signal", never stale.
        f = makeSolid(s->width, s->height, {0.05, 0.05, 0.06});
        for (int x = 0; x < f.width; ++x)
            for (int t = 0; t < 3 && t < f.height; ++t) {
                put(f, x, t, 255, 0, 255);
                put(f, x, f.height - 1 - t, 255, 0, 255);
            }
        for (int y = 0; y < f.height; ++y)
            for (int t = 0; t < 3 && t < f.width; ++t) {
                put(f, t, y, 255, 0, 255);
                put(f, f.width - 1 - t, y, 255, 0, 255);
            }
    } else if (s->kind == SourceKind::SolidColor) {
        f = makeSolid(s->width, s->height, s->solidColor);
    } else {
        TestPattern p = s->pattern;
        if (s->kind == SourceKind::Gradient) p = TestPattern::Gradient;
        if (s->kind == SourceKind::Checker) p = TestPattern::Checker;
        if (s->kind == SourceKind::Bars) p = TestPattern::ColorBars;
        f = makeTestPattern(p, s->width, s->height, timeSec);
    }
    f.timeSec = timeSec;
    f.frameNumber = ++s->framesGenerated;
    return f;
}

bool VideoEngine::addWall(LedWall wall) {
    if (wall.id().empty() || this->wall(wall.id())) return false;
    walls_.push_back(std::move(wall));
    return true;
}
bool VideoEngine::removeWall(const std::string& id) {
    auto it = std::find_if(walls_.begin(), walls_.end(),
                           [&](const LedWall& w) { return w.id() == id; });
    if (it == walls_.end()) return false;
    walls_.erase(it);
    return true;
}
LedWall* VideoEngine::wall(const std::string& id) {
    for (auto& w : walls_) if (w.id() == id) return &w;
    return nullptr;
}
const LedWall* VideoEngine::wall(const std::string& id) const {
    for (auto& w : walls_) if (w.id() == id) return &w;
    return nullptr;
}
std::vector<std::string> VideoEngine::wallIds() const {
    std::vector<std::string> out;
    for (auto& w : walls_) out.push_back(w.id());
    return out;
}
bool VideoEngine::route(const std::string& wallId, const std::string& sourceId, LedWall::SourceRect rect) {
    auto* w = wall(wallId);
    if (!w || !source(sourceId)) return false;
    if (rect.u1 <= rect.u0 || rect.v1 <= rect.v0) return false;
    rect.u0 = clamp01(rect.u0); rect.v0 = clamp01(rect.v0);
    rect.u1 = clamp01(rect.u1); rect.v1 = clamp01(rect.v1);
    w->setSourceId(sourceId);
    w->setSourceRect(rect);
    return true;
}
bool VideoEngine::unroute(const std::string& wallId) {
    auto* w = wall(wallId);
    if (!w) return false;
    w->setSourceId("");
    w->clearCanvas();
    return true;
}

int VideoEngine::renderToWalls(double timeSec) {
    int rendered = 0;
    // Cache one frame per source per render pass.
    std::map<std::string, VideoFrame> frames;
    for (auto& w : walls_) {
        if (w.sourceId().empty()) continue;
        auto it = frames.find(w.sourceId());
        if (it == frames.end()) {
            auto f = generateFrame(w.sourceId(), timeSec);
            if (!f) continue;
            it = frames.emplace(w.sourceId(), std::move(*f)).first;
        }
        const VideoFrame& src = it->second;
        auto rect = w.sourceRect();
        for (int y = 0; y < w.heightPx(); ++y) {
            double v = rect.v0 + (rect.v1 - rect.v0) * (y + 0.5) / w.heightPx();
            int sy = std::clamp(int(v * src.height), 0, src.height - 1);
            for (int x = 0; x < w.widthPx(); ++x) {
                double u = rect.u0 + (rect.u1 - rect.u0) * (x + 0.5) / w.widthPx();
                int sx = std::clamp(int(u * src.width), 0, src.width - 1);
                std::uint32_t px = src.pixel(sx, sy);
                w.setCanvasPixel(x, y, std::uint8_t(px >> 24), std::uint8_t(px >> 16),
                                 std::uint8_t(px >> 8), std::uint8_t(px));
            }
        }
        ++rendered;
    }
    return rendered;
}

VideoDiagnostics VideoEngine::diagnostics() const {
    VideoDiagnostics d;
    d.sourceCount = static_cast<int>(sources_.size());
    d.wallCount = static_cast<int>(walls_.size());
    for (auto& s : sources_) {
        if (s.state == SourceState::Connected) d.connectedCount++;
        d.totalFrames += s.framesGenerated;
        if (s.state != SourceState::Connected)
            d.warnings.push_back("source " + s.id + " not connected: " + s.lastError);
    }
    for (auto& w : walls_) {
        if (!w.sourceId().empty()) d.routedWallCount++;
        else d.warnings.push_back("wall " + w.id() + " has no source routed");
    }
    d.warnings.insert(d.warnings.end(), warnings_.begin(), warnings_.end());
    return d;
}

} // namespace lumen::modules

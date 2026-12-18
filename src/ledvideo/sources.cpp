#include "lumen/ledvideo/sources.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>

namespace lumen::ledvideo {
namespace {
std::uint8_t byte(double v) { return std::uint8_t(std::lround(std::clamp(v, 0.0, 255.0))); }
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
const Pixel kBars[7] = {{192,192,192,255},{192,192,0,255},{0,192,192,255},
                        {0,192,0,255},{192,0,192,255},{192,0,0,255},{0,0,192,255}};
} // namespace

Frame makePattern(PatternKind kind, int width, int height, double timeSec,
                  std::uint64_t frameNumber, const PatternOptions& opt) {
    Frame f(width, height, {0, 0, 0, 255});
    if (!f.valid()) return f;
    double t = timeSec * opt.speed;
    switch (kind) {
        case PatternKind::Black: break;
        case PatternKind::White: f.fill({255, 255, 255, 255}); break;
        case PatternKind::Solid: f.fill(opt.colorA); break;
        case PatternKind::MagentaSlate: {
            f.fill({24, 0, 24, 255});
            int b = std::max(2, std::min(width, height) / 32);
            f.fillRect({0, 0, width, b}, {255, 0, 255, 255});
            f.fillRect({0, height - b, width, b}, {255, 0, 255, 255});
            f.fillRect({0, 0, b, height}, {255, 0, 255, 255});
            f.fillRect({width - b, 0, b, height}, {255, 0, 255, 255});
            break;
        }
        case PatternKind::ColorBars: case PatternKind::Bars75: {
            double scale = kind == PatternKind::Bars75 ? 0.75 : 1.0;
            for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
                if (y > height * 3 / 4) { // lower quarter: gray ramp steps
                    int step = std::min(6, x * 7 / width);
                    auto v = byte(255.0 * step / 6);
                    f.set(x, y, {v, v, v, 255});
                } else {
                    Pixel p = kBars[std::min(6, x * 7 / width)];
                    f.set(x, y, {byte(p.r * scale / 0.7529), byte(p.g * scale / 0.7529),
                                 byte(p.b * scale / 0.7529), 255});
                }
            }
            break;
        }
        case PatternKind::Checker: {
            int cell = std::max(1, opt.cellPx);
            for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x)
                f.set(x, y, ((x / cell + y / cell) % 2 == 0) ? opt.colorA : opt.colorB);
            break;
        }
        case PatternKind::GradientH: case PatternKind::GradientV:
        case PatternKind::GrayRamp: {
            for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
                double u = width > 1 ? double(x) / (width - 1) : 0;
                double v = height > 1 ? double(y) / (height - 1) : 0;
                if (kind == PatternKind::GradientH)
                    f.set(x, y, {byte(255 * u), byte(255 * (1 - u)), byte(255 * v), 255});
                else if (kind == PatternKind::GradientV)
                    f.set(x, y, {byte(255 * v), byte(255 * u), byte(255 * (1 - v)), 255});
                else { auto g = byte(255 * u); f.set(x, y, {g, g, g, 255}); }
            }
            break;
        }
        case PatternKind::Grid: case PatternKind::FocusChart: {
            f.fill({16, 16, 20, 255});
            int cell = std::max(4, opt.cellPx), line = std::max(1, opt.linePx);
            for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x)
                if (x % cell < line || y % cell < line) f.set(x, y, opt.colorA);
            if (kind == PatternKind::FocusChart) {
                // Concentric circles + diagonals for focus/geometry checks.
                double cx = width / 2.0, cy = height / 2.0;
                double maxR = std::min(cx, cy);
                for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
                    double d = std::hypot(x - cx, y - cy);
                    if (d < maxR && std::fmod(d, maxR / 4) < line) f.set(x, y, {0, 255, 255, 255});
                    if (std::abs((x - cx) - (y - cy) * (width / double(std::max(1, height)))) < line ||
                        std::abs((x - cx) + (y - cy) * (width / double(std::max(1, height)))) < line)
                        f.set(x, y, {255, 255, 0, 255});
                }
            }
            break;
        }
        case PatternKind::Crosshair: {
            f.fill({10, 10, 12, 255});
            int line = std::max(1, opt.linePx);
            f.fillRect({width / 2 - line / 2, 0, line, height}, opt.colorA);
            f.fillRect({0, height / 2 - line / 2, width, line}, opt.colorA);
            int m = std::min(width, height) / 10;
            f.fillRect({0, 0, m, line}, {255, 0, 0, 255});
            f.fillRect({0, 0, line, m}, {255, 0, 0, 255});
            f.fillRect({width - m, height - line, m, line}, {0, 255, 0, 255});
            f.fillRect({width - line, height - m, line, m}, {0, 255, 0, 255});
            break;
        }
        case PatternKind::PanelId: {
            int cols = std::max(1, opt.panelCols), rows = std::max(1, opt.panelRows);
            for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
                int c = std::min(cols - 1, x * cols / width);
                int r = std::min(rows - 1, y * rows / height);
                int idx = r * cols + c;
                // Encode index in colour (R=idx low, G=idx high, B=checker parity)
                // and draw a 1px white border per panel block.
                int bx = x - c * width / cols, by = y - r * height / rows;
                int bw = (c + 1) * width / cols - c * width / cols;
                int bh = (r + 1) * height / rows - r * height / rows;
                if (bx == 0 || by == 0 || bx == bw - 1 || by == bh - 1)
                    f.set(x, y, {255, 255, 255, 255});
                else
                    f.set(x, y, {std::uint8_t(idx & 0xFF), std::uint8_t((idx >> 8) & 0xFF),
                                 std::uint8_t(((c + r) % 2) ? 160 : 64), 255});
            }
            break;
        }
        case PatternKind::PixelWalk: {
            f.fill({0, 0, 0, 255});
            std::uint64_t total = std::uint64_t(width) * height;
            std::uint64_t idx = total ? frameNumber % total : 0;
            f.set(int(idx % width), int(idx / width), {255, 255, 255, 255});
            // Row/column markers so a dead row is obvious.
            f.fillRect({0, int(idx / width), width, 1}, {40, 40, 40, 255});
            f.set(int(idx % width), int(idx / width), {255, 255, 255, 255});
            break;
        }
        case PatternKind::MovingBox: {
            f.fill({12, 12, 18, 255});
            int bw = std::max(4, width / 8), bh = std::max(4, height / 8);
            double phase = std::fmod(t * 0.25, 1.0); if (phase < 0) phase += 1;
            double tri = phase < 0.5 ? phase * 2 : 2 - phase * 2;
            int x = int(tri * std::max(0, width - bw));
            int y = int((0.5 + 0.4 * std::sin(t * 2)) * std::max(0, height - bh));
            f.fillRect({x, y, bw, bh}, opt.colorA == Pixel{255,255,255,255}
                                           ? Pixel{34, 211, 238, 255} : opt.colorA);
            break;
        }
        case PatternKind::RgbSweep: {
            int phase = int(std::fmod(std::abs(t), 3.0));
            Pixel c = phase == 0 ? Pixel{255, 0, 0, 255}
                    : phase == 1 ? Pixel{0, 255, 0, 255} : Pixel{0, 0, 255, 255};
            f.fill(c);
            break;
        }
        case PatternKind::SafeArea: {
            f.fill({20, 20, 26, 255});
            auto frameRect = [&](double frac, Pixel c) {
                int mx = int(width * frac), my = int(height * frac);
                int line = std::max(1, opt.linePx);
                f.fillRect({mx, my, width - 2 * mx, line}, c);
                f.fillRect({mx, height - my - line, width - 2 * mx, line}, c);
                f.fillRect({mx, my, line, height - 2 * my}, c);
                f.fillRect({width - mx - line, my, line, height - 2 * my}, c);
            };
            frameRect(0.035, {255, 255, 0, 255}); // action safe ~93%
            frameRect(0.05, {0, 255, 255, 255});  // title safe 90%
            f.fillRect({width / 2 - 1, height / 2 - 1, 3, 3}, {255, 255, 255, 255});
            break;
        }
    }
    f.sequence = frameNumber;
    f.timestampUs = std::int64_t(timeSec * 1'000'000);
    return f;
}
std::string toString(PatternKind k) {
    switch (k) {
        case PatternKind::ColorBars: return "color-bars"; case PatternKind::Bars75: return "bars-75";
        case PatternKind::Checker: return "checker"; case PatternKind::GradientH: return "gradient-h";
        case PatternKind::GradientV: return "gradient-v"; case PatternKind::GrayRamp: return "gray-ramp";
        case PatternKind::Grid: return "grid"; case PatternKind::Crosshair: return "crosshair";
        case PatternKind::FocusChart: return "focus-chart"; case PatternKind::PanelId: return "panel-id";
        case PatternKind::PixelWalk: return "pixel-walk"; case PatternKind::MovingBox: return "moving-box";
        case PatternKind::RgbSweep: return "rgb-sweep"; case PatternKind::Solid: return "solid";
        case PatternKind::Black: return "black"; case PatternKind::White: return "white";
        case PatternKind::MagentaSlate: return "slate"; case PatternKind::SafeArea: return "safe-area";
    }
    return "?";
}
std::optional<PatternKind> patternFromString(const std::string& s) {
    for (int i = 0; i <= int(PatternKind::SafeArea); ++i) {
        auto k = PatternKind(i);
        if (toString(k) == lower(s)) return k;
    }
    return std::nullopt;
}

// ---------------- Canvas ----------------
Canvas::Canvas(std::string id, std::string name, int width, int height)
    : id_(std::move(id)), name_(std::move(name)),
      width_(std::max(0, width)), height_(std::max(0, height)) {}
bool Canvas::resize(int w, int h) {
    if (w <= 0 || h <= 0) return false;
    width_ = w; height_ = h; return true;
}
bool Canvas::addLayer(CanvasLayer layer, std::string* error) {
    if (layer.id.empty()) { if (error) *error = "layer id empty"; return false; }
    for (auto& l : layers_) if (l.id == layer.id) {
        if (error) *error = "duplicate layer id";
        return false; }
    layer.opacity = std::clamp(layer.opacity, 0.0, 1.0);
    layers_.push_back(std::move(layer)); return true;
}
bool Canvas::removeLayer(const std::string& id) {
    for (std::size_t i = 0; i < layers_.size(); ++i)
        if (layers_[i].id == id && !layers_[i].locked) {
            layers_.erase(layers_.begin() + i); return true; }
    return false;
}
bool Canvas::moveLayer(const std::string& id, int delta) {
    for (std::size_t i = 0; i < layers_.size(); ++i) if (layers_[i].id == id) {
        long j = long(i) + delta;
        if (j < 0 || j >= long(layers_.size())) return false;
        auto layer = layers_[i];
        layers_.erase(layers_.begin() + i);
        layers_.insert(layers_.begin() + j, std::move(layer));
        return true;
    }
    return false;
}
bool Canvas::setLayerEnabled(const std::string& id, bool enabled) {
    for (auto& l : layers_) if (l.id == id) { l.enabled = enabled; return true; }
    return false;
}
bool Canvas::setLayerOpacity(const std::string& id, double opacity) {
    for (auto& l : layers_) if (l.id == id) {
        l.opacity = std::clamp(opacity, 0.0, 1.0); return true; }
    return false;
}
Frame Canvas::render(const std::map<std::string, Frame>& frames, double timeSec,
                     std::vector<std::string>* missing) const {
    Frame out(width_, height_, {0, 0, 0, 255});
    for (auto& layer : layers_) {
        if (!layer.enabled) continue;
        std::optional<Frame> src;
        if (layer.pattern)
            src = makePattern(*layer.pattern, width_, height_, timeSec);
        else if (auto it = frames.find(layer.sourceId); it != frames.end())
            src = it->second;
        else { if (missing) missing->push_back(layer.sourceId); continue; }
        if (!layer.adjust.isIdentity()) src->applyColor(layer.adjust);
        RectI dst{int(layer.dstRect.u0 * width_), int(layer.dstRect.v0 * height_),
                  int((layer.dstRect.u1 - layer.dstRect.u0) * width_),
                  int((layer.dstRect.v1 - layer.dstRect.v0) * height_)};
        out.blit(*src, dst, layer.srcRect, layer.fit, layer.opacity, layer.blend);
    }
    out.timestampUs = std::int64_t(timeSec * 1'000'000);
    out.sourceId = id_;
    return out;
}

// ---------------- queue / policy ----------------
std::int64_t ReconnectPolicy::delayForAttempt(int attempt) const {
    double d = double(initialDelayUs) * std::pow(multiplier, std::max(0, attempt - 1));
    return std::min<std::int64_t>(maxDelayUs, std::int64_t(d));
}
std::size_t FrameQueue::push(Frame frame) {
    std::size_t dropped = 0;
    if (policy_ == DropPolicy::LatestOnly) {
        dropped = queue_.size(); dropped_ += dropped; queue_.clear();
    } else if (queue_.size() >= capacity_) {
        if (policy_ == DropPolicy::DropNewest) { ++dropped_; return 1; }
        queue_.pop_front(); ++dropped_; dropped = 1;
    }
    queue_.push_back(std::move(frame));
    return dropped;
}
std::optional<Frame> FrameQueue::popOldest() {
    if (queue_.empty()) return std::nullopt;
    Frame f = std::move(queue_.front()); queue_.pop_front(); return f;
}
std::optional<Frame> FrameQueue::popLatest() {
    if (queue_.empty()) return std::nullopt;
    dropped_ += queue_.size() - 1;
    Frame f = std::move(queue_.back()); queue_.clear(); return f;
}

// ---------------- MockTransport ----------------
MockTransport::MockTransport(SourceDescriptor descriptor, PatternKind pattern)
    : desc_(std::move(descriptor)), pattern_(pattern) {
    desc_.mock = true; // this backend is always a mock, whatever the kind
    if (desc_.fps <= 0) desc_.fps = 60;
    if (desc_.width <= 0) desc_.width = 1920;
    if (desc_.height <= 0) desc_.height = 1080;
}
void MockTransport::log(std::int64_t nowUs, std::string kind, std::string detail) {
    events_.push_back({nowUs, std::move(kind), std::move(detail)});
    if (events_.size() > 256) events_.erase(events_.begin());
}
bool MockTransport::open(std::int64_t nowUs) {
    if (state_ == SourceState::Connected) return true;
    state_ = SourceState::Connected;
    openedUs_ = nowUs; nextFrameUs_ = nowUs; attempt_ = 0;
    log(nowUs, "connected", desc_.id + " (" + toString(desc_.kind) + ", mock)");
    return true;
}
void MockTransport::close(std::int64_t nowUs) {
    state_ = SourceState::Stopped; queue_.clear();
    log(nowUs, "stopped", desc_.id);
}
void MockTransport::simulateDisconnect(std::int64_t nowUs, std::string reason) {
    if (state_ != SourceState::Connected && state_ != SourceState::Degraded) return;
    ++stats_.disconnects;
    queue_.clear();
    log(nowUs, "disconnected", std::move(reason));
    if (autoReconnect_) {
        state_ = SourceState::Reconnecting; attempt_ = 1;
        nextReconnectUs_ = nowUs + policy_.delayForAttempt(attempt_);
        log(nowUs, "reconnecting", "attempt 1 in " +
            std::to_string(policy_.delayForAttempt(1) / 1000) + " ms");
    } else state_ = SourceState::Disconnected;
}
bool MockTransport::changeResolution(int width, int height, std::int64_t nowUs) {
    if (width <= 0 || height <= 0 || width > 16384 || height > 16384) return false;
    if (width == desc_.width && height == desc_.height) return true;
    pendingResolution_ = {width, height};
    log(nowUs, "resolution-pending",
        std::to_string(width) + "x" + std::to_string(height));
    return true;
}
std::optional<Frame> MockTransport::poll(std::int64_t nowUs) {
    if (state_ == SourceState::Reconnecting && nowUs >= nextReconnectUs_) {
        if (!policy_.shouldRetry(attempt_)) {
            state_ = SourceState::Error;
            log(nowUs, "error", "reconnect attempts exhausted");
            return std::nullopt;
        }
        if (failReconnects_ > 0) {
            --failReconnects_; ++attempt_;
            if (!policy_.shouldRetry(attempt_)) {
                state_ = SourceState::Error;
                log(nowUs, "error", "reconnect attempts exhausted");
                return std::nullopt;
            }
            nextReconnectUs_ = nowUs + policy_.delayForAttempt(attempt_);
            log(nowUs, "reconnecting", "attempt " + std::to_string(attempt_) + " in " +
                std::to_string(policy_.delayForAttempt(attempt_) / 1000) + " ms");
            return std::nullopt;
        }
        state_ = SourceState::Connected; ++stats_.reconnects; attempt_ = 0;
        nextFrameUs_ = nowUs;
        log(nowUs, "connected", desc_.id + " reconnected (mock)");
    }
    if (state_ != SourceState::Connected && state_ != SourceState::Degraded)
        return std::nullopt;
    if (nowUs < nextFrameUs_) return queue_.popLatest();
    // Generate every due frame into the bounded queue: a slow consumer
    // therefore drops (counted) instead of building unbounded latency.
    std::int64_t interval = std::max<std::int64_t>(1, std::int64_t(1'000'000 / desc_.fps));
    int guard = 0;
    while (nextFrameUs_ <= nowUs && guard++ < 600) {
        if (pendingResolution_) {
            desc_.width = pendingResolution_->first;
            desc_.height = pendingResolution_->second;
            pendingResolution_.reset();
            ++stats_.resolutionChanges;
            log(nowUs, "resolution", std::to_string(desc_.width) + "x" +
                std::to_string(desc_.height));
        }
        ++sequence_;
        bool drop = dropEveryN_ > 0 && (sequence_ % std::uint64_t(dropEveryN_) == 0);
        if (drop) {
            ++stats_.droppedLate;
            state_ = SourceState::Degraded;
        } else {
            if (state_ == SourceState::Degraded) state_ = SourceState::Connected;
            Frame f = makePattern(pattern_, desc_.width, desc_.height,
                                  nextFrameUs_ / 1'000'000.0, sequence_);
            f.sourceId = desc_.id; f.timestampUs = nextFrameUs_;
            ++stats_.framesReceived;
            stats_.droppedOverflow += queue_.push(std::move(f));
            lastFrameUs_ = nextFrameUs_;
        }
        nextFrameUs_ += interval;
    }
    if (nextFrameUs_ <= nowUs) nextFrameUs_ = nowUs + interval; // long stall: resync
    auto frame = queue_.popLatest();
    if (frame) ++stats_.framesDelivered;
    return frame;
}
SourceStats MockTransport::stats(std::int64_t nowUs) const {
    SourceStats s = stats_;
    s.droppedOverflow = std::max(s.droppedOverflow, queue_.dropped());
    s.lastFrameAgeUs = lastFrameUs_ < 0 ? -1 : nowUs - lastFrameUs_;
    double elapsed = (nowUs - openedUs_) / 1'000'000.0;
    s.measuredFps = elapsed > 0 ? double(s.framesReceived) / elapsed : 0;
    return s;
}

// ---------------- registry ----------------
bool SourceRegistry::add(std::unique_ptr<IFrameTransport> transport, std::string* error) {
    if (!transport) { if (error) *error = "null transport"; return false; }
    const std::string& id = transport->descriptor().id;
    if (id.empty()) { if (error) *error = "source id empty"; return false; }
    if (sources_.count(id)) { if (error) *error = "duplicate source id: " + id; return false; }
    sources_[id] = std::move(transport);
    return true;
}
bool SourceRegistry::addMock(SourceDescriptor descriptor, PatternKind pattern,
                             std::string* error) {
    return add(std::make_unique<MockTransport>(std::move(descriptor), pattern), error);
}
bool SourceRegistry::remove(const std::string& id) {
    latest_.erase(id);
    return sources_.erase(id) > 0;
}
IFrameTransport* SourceRegistry::find(const std::string& id) {
    auto it = sources_.find(id); return it == sources_.end() ? nullptr : it->second.get();
}
const IFrameTransport* SourceRegistry::find(const std::string& id) const {
    auto it = sources_.find(id); return it == sources_.end() ? nullptr : it->second.get();
}
std::vector<std::string> SourceRegistry::ids() const {
    std::vector<std::string> out;
    for (auto& [id, t] : sources_) out.push_back(id);
    return out;
}
std::vector<std::string> SourceRegistry::search(const std::string& query) const {
    std::string q = lower(query);
    std::vector<std::string> out;
    for (auto& [id, t] : sources_) {
        auto& d = t->descriptor();
        if (q.empty() || lower(id).find(q) != std::string::npos ||
            lower(d.name).find(q) != std::string::npos ||
            lower(toString(d.kind)).find(q) != std::string::npos)
            out.push_back(id);
    }
    return out;
}
std::vector<std::string> SourceRegistry::byKind(TransportKind kind) const {
    std::vector<std::string> out;
    for (auto& [id, t] : sources_) if (t->descriptor().kind == kind) out.push_back(id);
    return out;
}
int SourceRegistry::openAll(std::int64_t nowUs) {
    int n = 0; for (auto& [id, t] : sources_) if (t->open(nowUs)) ++n; return n;
}
void SourceRegistry::closeAll(std::int64_t nowUs) {
    for (auto& [id, t] : sources_) t->close(nowUs);
}
int SourceRegistry::pollAll(std::int64_t nowUs) {
    int n = 0;
    for (auto& [id, t] : sources_)
        if (auto f = t->poll(nowUs)) { latest_[id] = std::move(*f); ++n; }
    return n;
}
const Frame* SourceRegistry::latestFrame(const std::string& id) const {
    auto it = latest_.find(id); return it == latest_.end() ? nullptr : &it->second;
}
std::int64_t SourceRegistry::frameAgeUs(const std::string& id, std::int64_t nowUs) const {
    const Frame* f = latestFrame(id);
    return f ? nowUs - f->timestampUs : -1;
}
SourceHealth SourceRegistry::health(std::int64_t nowUs, std::int64_t staleThresholdUs) const {
    SourceHealth h; h.total = int(sources_.size());
    for (auto& [id, t] : sources_) {
        switch (t->state()) {
            case SourceState::Connected: ++h.connected; break;
            case SourceState::Degraded: ++h.degraded;
                h.warnings.push_back(id + ": degraded (dropping frames)"); break;
            case SourceState::Error: ++h.error;
                h.warnings.push_back(id + ": error"); break;
            case SourceState::Disconnected: case SourceState::Reconnecting:
                ++h.disconnected;
                h.warnings.push_back(id + ": " + toString(t->state())); break;
            default: break;
        }
        std::int64_t age = frameAgeUs(id, nowUs);
        if (t->state() == SourceState::Connected && age > staleThresholdUs)
            h.warnings.push_back(id + ": stale frame (" +
                                 std::to_string(age / 1000) + " ms)");
        if (t->descriptor().mock)
            h.warnings.push_back(id + ": mock backend (" +
                                 toString(t->descriptor().kind) + ", no real signal)");
    }
    return h;
}

std::string toString(TransportKind k) {
    switch (k) { case TransportKind::Mock: return "mock"; case TransportKind::Spout: return "spout";
        case TransportKind::Ndi: return "ndi"; case TransportKind::Syphon: return "syphon";
        case TransportKind::File: return "file"; case TransportKind::TestPattern: return "test-pattern";
        case TransportKind::Canvas: return "canvas"; }
    return "?";
}
std::string toString(SourceState s) {
    switch (s) { case SourceState::Idle: return "idle"; case SourceState::Connecting: return "connecting";
        case SourceState::Connected: return "connected"; case SourceState::Degraded: return "degraded";
        case SourceState::Disconnected: return "disconnected";
        case SourceState::Reconnecting: return "reconnecting";
        case SourceState::Error: return "error"; case SourceState::Stopped: return "stopped"; }
    return "?";
}
std::string toString(DropPolicy p) {
    switch (p) { case DropPolicy::DropOldest: return "drop-oldest";
        case DropPolicy::DropNewest: return "drop-newest";
        case DropPolicy::LatestOnly: return "latest-only"; }
    return "?";
}

} // namespace lumen::ledvideo

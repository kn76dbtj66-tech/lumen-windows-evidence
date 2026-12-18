// LUMEN media5 — virtual live inputs (see header; no capture hardware).
#include "lumen/media5/inputs.hpp"
#include <algorithm>
#include <cmath>
#include <sstream>

namespace lumen::media5 {
namespace {
double chromaFactor(const std::string& c) {
    if (c == "4:4:4") return 3.0;
    if (c == "4:2:2") return 2.0;
    if (c == "4:2:0") return 1.5;
    if (c == "4:0:0") return 1.0;
    return -1;
}
} // namespace

std::string toString(InputKind k) {
    switch (k) {
    case InputKind::Hdmi: return "hdmi";
    case InputKind::Sdi: return "sdi";
    case InputKind::Ndi: return "ndi";
    case InputKind::UsbCapture: return "usb_capture";
    case InputKind::Screen: return "screen";
    case InputKind::Camera: return "camera";
    case InputKind::FileLoopback: return "file_loopback";
    case InputKind::TestPattern: return "test_pattern";
    }
    return "unknown";
}
std::optional<InputKind> inputKindFromString(const std::string& s) {
    for (auto k : {InputKind::Hdmi, InputKind::Sdi, InputKind::Ndi,
                   InputKind::UsbCapture, InputKind::Screen, InputKind::Camera,
                   InputKind::FileLoopback, InputKind::TestPattern})
        if (toString(k) == s) return k;
    return std::nullopt;
}
std::string toString(SignalHealth h) {
    switch (h) {
    case SignalHealth::Ok: return "ok";
    case SignalHealth::Frozen: return "frozen";
    case SignalHealth::Black: return "black";
    case SignalHealth::NoSignal: return "no_signal";
    case SignalHealth::Unstable: return "unstable";
    }
    return "unknown";
}

std::vector<std::string> VideoFormat::validate() const {
    std::vector<std::string> e;
    if (width <= 0 || height <= 0) e.push_back("resolution must be positive");
    if (width > 15360 || height > 8640) e.push_back("resolution beyond 16K");
    if (!(fps > 0) || fps > 480) e.push_back("fps out of range");
    if (bitDepth != 8 && bitDepth != 10 && bitDepth != 12)
        e.push_back("bit depth must be 8/10/12");
    if (chromaFactor(chroma) < 0) e.push_back("unknown chroma subsampling");
    if (hdr && bitDepth < 10) e.push_back("HDR needs at least 10-bit");
    if (interlaced && int(height) % 2 != 0) e.push_back("interlaced height must be even");
    return e;
}
std::string VideoFormat::name() const {
    std::ostringstream os;
    os << width << 'x' << height << (interlaced ? 'i' : 'p');
    if (std::abs(fps - std::round(fps)) < 1e-9) os << int(std::round(fps));
    else os << fps;
    return os.str();
}
double VideoFormat::pixelRate() const { return double(width) * height * fps; }
double VideoFormat::bandwidthMbps(double compressionRatio) const {
    double cf = chromaFactor(chroma);
    if (cf < 0 || compressionRatio <= 0) return 0;
    return pixelRate() * cf * bitDepth / compressionRatio / 1e6;
}
std::vector<VideoFormat> standardFormats() {
    std::vector<VideoFormat> out;
    auto add = [&](int w, int h, double fps, bool i = false) {
        VideoFormat f; f.width = w; f.height = h; f.fps = fps; f.interlaced = i;
        out.push_back(f);
    };
    add(1280, 720, 25); add(1280, 720, 50); add(1280, 720, 60);
    add(1920, 1080, 25); add(1920, 1080, 50); add(1920, 1080, 60);
    add(1920, 1080, 50, true);
    add(2560, 1440, 60); add(3840, 2160, 25); add(3840, 2160, 50);
    add(3840, 2160, 60); add(7680, 4320, 30);
    return out;
}
std::optional<VideoFormat> parseFormatName(const std::string& s) {
    int w = 0, h = 0; char scan = 0; double fps = 0;
    std::istringstream is(s);
    char x = 0;
    if (!(is >> w >> x >> h >> scan >> fps)) return std::nullopt;
    if (x != 'x' || (scan != 'p' && scan != 'i')) return std::nullopt;
    VideoFormat f; f.width = w; f.height = h; f.fps = fps;
    f.interlaced = scan == 'i';
    if (!f.validate().empty()) return std::nullopt;
    return f;
}
bool formatFitsSink(const VideoFormat& f, const SinkCaps& s) {
    if (!f.validate().empty()) return false;
    if (f.width > s.maxWidth || f.height > s.maxHeight || f.fps > s.maxFps)
        return false;
    if (f.bitDepth > s.maxBitDepth) return false;
    if (f.hdr && !s.hdr) return false;
    if (f.interlaced && !s.interlaced) return false;
    if (s.maxBandwidthMbps > 0 && f.bandwidthMbps() > s.maxBandwidthMbps)
        return false;
    return true;
}
std::optional<VideoFormat> negotiateFormat(const std::vector<VideoFormat>& offered,
                                           const SinkCaps& sink) {
    std::optional<VideoFormat> best;
    auto score = [](const VideoFormat& f) {
        // Progressive first, then pixel rate, fps, bit depth, HDR.
        return (f.interlaced ? 0.0 : 1e15) + f.pixelRate() * 10 + f.fps * 1e6 +
               f.bitDepth * 1e3 + (f.hdr ? 1 : 0);
    };
    for (auto& f : offered)
        if (formatFitsSink(f, sink) && (!best || score(f) > score(*best))) best = f;
    return best;
}

std::vector<std::string> InputSource::validate() const {
    std::vector<std::string> e;
    if (id.empty()) e.push_back("input id is empty");
    if (name.empty()) e.push_back("input name is empty");
    if (latencyMs < 0) e.push_back("latency must be >= 0");
    for (auto& fe : format.validate()) e.push_back("format: " + fe);
    return e;
}

bool InputRegistry::add(InputSource s) {
    if (!s.validate().empty() || find(s.id)) return false;
    sources_.push_back(std::move(s));
    return true;
}
bool InputRegistry::remove(const std::string& id) {
    auto it = std::remove_if(sources_.begin(), sources_.end(),
                             [&](const InputSource& s) { return s.id == id; });
    bool removed = it != sources_.end();
    sources_.erase(it, sources_.end());
    return removed;
}
const InputSource* InputRegistry::find(const std::string& id) const {
    for (auto& s : sources_) if (s.id == id) return &s;
    return nullptr;
}
std::vector<InputSource> InputRegistry::byPriority() const {
    std::vector<InputSource> out;
    for (auto& s : sources_) if (s.enabled) out.push_back(s);
    std::sort(out.begin(), out.end(), [](const InputSource& a, const InputSource& b) {
        return a.priority != b.priority ? a.priority < b.priority : a.id < b.id;
    });
    return out;
}
std::string InputRegistry::serialize() const {
    std::ostringstream os;
    for (auto& s : sources_)
        os << "input " << s.id << ' ' << toString(s.kind) << ' ' << s.format.name()
           << ' ' << s.format.bitDepth << ' ' << s.format.chroma << ' '
           << (s.format.hdr ? 1 : 0) << ' ' << s.latencyMs << ' ' << s.priority
           << ' ' << (s.enabled ? 1 : 0) << ' ' << s.name << "\n";
    return os.str();
}
std::optional<InputRegistry> InputRegistry::parse(const std::string& text) {
    InputRegistry reg;
    std::istringstream is(text); std::string line;
    while (std::getline(is, line)) {
        if (line.empty()) continue;
        std::istringstream ls(line);
        std::string tag, fmtName, kindStr; InputSource s; int hdr = 0, en = 1;
        if (!(ls >> tag >> s.id >> kindStr >> fmtName >> s.format.bitDepth
              >> s.format.chroma >> hdr >> s.latencyMs >> s.priority >> en))
            return std::nullopt;
        if (tag != "input") return std::nullopt;
        auto kind = inputKindFromString(kindStr);
        auto fmt = parseFormatName(fmtName);
        if (!kind || !fmt) return std::nullopt;
        s.kind = *kind;
        int bd = s.format.bitDepth; std::string ch = s.format.chroma;
        s.format = *fmt; s.format.bitDepth = bd; s.format.chroma = ch;
        s.format.hdr = hdr != 0; s.enabled = en != 0;
        std::string rest; std::getline(ls, rest);
        s.name = rest.size() > 1 ? rest.substr(1) : s.id;
        if (!reg.add(s)) return std::nullopt;
    }
    return reg;
}

LatencyReport latencyBudget(const std::vector<LatencyStage>& stages, double fps,
                            double budgetMs) {
    LatencyReport r; r.budgetMs = budgetMs;
    for (auto& s : stages) {
        if (s.ms < 0) r.warnings.push_back("negative latency in stage " + s.name);
        r.totalMs += std::max(0.0, s.ms);
        if (s.ms > r.slowestMs) { r.slowestMs = s.ms; r.slowestStage = s.name; }
    }
    r.totalFrames = fps > 0 ? r.totalMs / 1000.0 * fps : 0;
    r.withinBudget = r.totalMs <= budgetMs;
    if (!r.withinBudget)
        r.warnings.push_back("latency " + std::to_string(int(r.totalMs)) +
                             "ms exceeds budget " + std::to_string(int(budgetMs)) + "ms");
    if (stages.empty()) r.warnings.push_back("no latency stages supplied");
    return r;
}

SignalMonitor::SignalMonitor(double expectedFps) : fps_(expectedFps > 0 ? expectedFps : 50) {}
void SignalMonitor::setThresholds(double freezeSec, double blackLuma01, double lossSec) {
    freezeSec_ = std::max(0.0, freezeSec);
    blackLuma_ = std::clamp(blackLuma01, 0.0, 1.0);
    lossSec_ = std::max(0.0, lossSec);
}
void SignalMonitor::reset() { *this = SignalMonitor(fps_); }
SignalHealth SignalMonitor::observe(std::int64_t tsUs, std::uint64_t seq,
                                    std::uint64_t checksum, double meanLuma01) {
    if (!have_) {
        have_ = true; firstUs_ = tsUs; sameSinceUs_ = tsUs;
        lastSeq_ = seq; lastChecksum_ = checksum;
    } else {
        std::int64_t dt = tsUs - lastUs_;
        double expectedUs = 1e6 / fps_;
        if (dt > 0)
            jitterMs_ = 0.9 * jitterMs_ + 0.1 * std::abs(dt - expectedUs) / 1000.0;
        if (seq == lastSeq_) ++duplicates_;
        else if (seq > lastSeq_ + 1) dropped_ += seq - lastSeq_ - 1;
        if (checksum != lastChecksum_) sameSinceUs_ = tsUs;
        lastSeq_ = seq; lastChecksum_ = checksum;
    }
    lastUs_ = tsUs; lastLuma_ = meanLuma01; ++frames_;
    bool frozen = double(tsUs - sameSinceUs_) / 1e6 >= freezeSec_ && freezeSec_ > 0;
    if (meanLuma01 <= blackLuma_) health_ = SignalHealth::Black;
    else if (frozen) health_ = SignalHealth::Frozen;
    else if (jitterMs_ > 1000.0 / fps_ * 0.5 && frames_ > 10)
        health_ = SignalHealth::Unstable;
    else health_ = SignalHealth::Ok;
    return health_;
}
SignalHealth SignalMonitor::healthAt(std::int64_t nowUs) const {
    if (!have_) return SignalHealth::NoSignal;
    if (double(nowUs - lastUs_) / 1e6 > lossSec_) return SignalHealth::NoSignal;
    return health_;
}
SignalStats SignalMonitor::stats() const {
    SignalStats s;
    s.frames = frames_; s.dropped = dropped_; s.duplicates = duplicates_;
    s.jitterMs = jitterMs_; s.lastLuma01 = lastLuma_; s.health = health_;
    if (frames_ > 1 && lastUs_ > firstUs_)
        s.measuredFps = double(frames_ - 1) / (double(lastUs_ - firstUs_) / 1e6);
    return s;
}

Failover::Failover(std::vector<InputSource> sources) : sources_(std::move(sources)) {
    std::sort(sources_.begin(), sources_.end(),
              [](const InputSource& a, const InputSource& b) {
                  return a.priority != b.priority ? a.priority < b.priority
                                                  : a.id < b.id;
              });
}
bool Failover::usable(const InputSource& s,
                      const std::map<std::string, SignalHealth>& h) const {
    if (!s.enabled) return false;
    auto it = h.find(s.id);
    if (it == h.end()) return false;
    switch (it->second) {
    case SignalHealth::Ok: case SignalHealth::Unstable: return true;
    case SignalHealth::Frozen: return !frozenDown_;
    case SignalHealth::Black: return !blackDown_;
    case SignalHealth::NoSignal: return false;
    }
    return false;
}
std::string Failover::update(const std::map<std::string, SignalHealth>& health,
                             std::int64_t nowMs) {
    for (auto& s : sources_) {
        if (usable(s, health)) {
            if (!healthySince_.count(s.id)) healthySince_[s.id] = nowMs;
        } else healthySince_.erase(s.id);
    }
    std::string best;
    for (auto& s : sources_) if (usable(s, health)) { best = s.id; break; }
    bool activeUsable = false;
    for (auto& s : sources_) if (s.id == active_) activeUsable = usable(s, health);
    if (active_.empty() || !activeUsable) {
        if (best != active_) {
            log_.push_back({active_, best,
                            active_.empty() ? "initial" : "active source unhealthy",
                            nowMs});
            active_ = best; lastSwitchMs_ = nowMs;
        }
        return active_;
    }
    // Active is fine; only switch for a strictly better source (auto-return)
    // that has been healthy through the hold-down.
    if (autoReturn_ && !best.empty() && best != active_ &&
        nowMs - lastSwitchMs_ >= holdMs_ &&
        nowMs - healthySince_[best] >= holdMs_) {
        log_.push_back({active_, best, "better source recovered", nowMs});
        active_ = best; lastSwitchMs_ = nowMs;
    }
    return active_;
}

double phaseErrorUs(double referenceUs, double localUs, double periodUs) {
    if (!(periodUs > 0)) return 0;
    double err = std::fmod(localUs - referenceUs, periodUs);
    if (err >= periodUs / 2) err -= periodUs;
    if (err < -periodUs / 2) err += periodUs;
    return err;
}
ResyncPlan planResync(double referenceUs, double localUs, double fps,
                      double maxSlewPpm, double lockToleranceUs) {
    ResyncPlan p;
    if (!(fps > 0) || !(maxSlewPpm > 0)) { p.advice = "invalid fps/slew"; return p; }
    double periodUs = 1e6 / fps;
    double raw = localUs - referenceUs;
    p.errorUs = phaseErrorUs(referenceUs, localUs, periodUs);
    p.locked = std::abs(p.errorUs) <= lockToleranceUs;
    if (p.locked) { p.advice = "locked"; return p; }
    // Whole-frame slip for the coarse part, slew for the remainder.
    p.framesToSlip = int(std::lround(raw / periodUs));
    double slewRateUsPerSec = maxSlewPpm;  // ppm == us per second
    p.slewPpm = p.errorUs > 0 ? -maxSlewPpm : maxSlewPpm;
    p.secondsToLock = std::abs(p.errorUs) / slewRateUsPerSec;
    p.advice = p.framesToSlip != 0
        ? "slip " + std::to_string(p.framesToSlip) + " frame(s), then slew to lock"
        : "slew clock to lock";
    return p;
}
std::map<std::string, double> alignmentDelaysMs(
    const std::map<std::string, double>& latencyMsById) {
    std::map<std::string, double> out;
    double slowest = 0;
    for (auto& [id, ms] : latencyMsById) slowest = std::max(slowest, ms);
    for (auto& [id, ms] : latencyMsById) out[id] = slowest - ms;
    return out;
}

} // namespace lumen::media5

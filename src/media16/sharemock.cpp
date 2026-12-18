// LUMEN media16 — Spout/NDI mock implementation. In-memory only.
#include "lumen/media16/sharemock.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace lumen::media16 {
namespace {
bool finite(double v) { return std::isfinite(v); }
std::string lower(std::string s) {
    for (char& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
std::string trim(const std::string& s) {
    std::size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return {};
    std::size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}
}  // namespace

std::string shareMockDisclaimer() {
    return "Mock only: no Spout/NDI SDK, shared memory, GPU texture or "
           "network traffic; frames stay inside this process.";
}
std::string toString(ShareProtocol p) {
    return p == ShareProtocol::SpoutMock ? "spout-mock" : "ndi-mock";
}
std::string toString(SharePixelFormat f) {
    switch (f) {
        case SharePixelFormat::Rgba8: return "rgba8";
        case SharePixelFormat::Bgra8: return "bgra8";
        case SharePixelFormat::Rgb8: return "rgb8";
        case SharePixelFormat::Uyvy422: return "uyvy422";
        case SharePixelFormat::Yuyv422: return "yuyv422";
        case SharePixelFormat::Rgba16: return "rgba16";
    }
    return "rgba8";
}
std::string toString(ShareDropPolicy p) {
    switch (p) {
        case ShareDropPolicy::LatestWins: return "latest-wins";
        case ShareDropPolicy::DropOldest: return "drop-oldest";
        case ShareDropPolicy::DropNewest: return "drop-newest";
    }
    return "latest-wins";
}
std::string toString(TallyState t) {
    switch (t) {
        case TallyState::Off: return "off";
        case TallyState::Preview: return "preview";
        case TallyState::Program: return "program";
    }
    return "off";
}
std::optional<ShareProtocol> shareProtocolFromString(const std::string& s) {
    std::string v = lower(trim(s));
    if (v == "spout-mock" || v == "spout") return ShareProtocol::SpoutMock;
    if (v == "ndi-mock" || v == "ndi") return ShareProtocol::NdiMock;
    return std::nullopt;
}
std::optional<SharePixelFormat> sharePixelFormatFromString(const std::string& s) {
    std::string v = lower(trim(s));
    for (auto f : {SharePixelFormat::Rgba8, SharePixelFormat::Bgra8,
                   SharePixelFormat::Rgb8, SharePixelFormat::Uyvy422,
                   SharePixelFormat::Yuyv422, SharePixelFormat::Rgba16})
        if (v == toString(f)) return f;
    return std::nullopt;
}
std::optional<ShareDropPolicy> shareDropPolicyFromString(const std::string& s) {
    std::string v = lower(trim(s));
    for (auto p : {ShareDropPolicy::LatestWins, ShareDropPolicy::DropOldest,
                   ShareDropPolicy::DropNewest})
        if (v == toString(p)) return p;
    return std::nullopt;
}
std::optional<TallyState> tallyStateFromString(const std::string& s) {
    std::string v = lower(trim(s));
    for (auto t : {TallyState::Off, TallyState::Preview, TallyState::Program})
        if (v == toString(t)) return t;
    return std::nullopt;
}
double shareBytesPerPixel(SharePixelFormat f) {
    switch (f) {
        case SharePixelFormat::Rgba8:
        case SharePixelFormat::Bgra8: return 4.0;
        case SharePixelFormat::Rgb8: return 3.0;
        case SharePixelFormat::Uyvy422:
        case SharePixelFormat::Yuyv422: return 2.0;
        case SharePixelFormat::Rgba16: return 8.0;
    }
    return 0;
}
bool shareFormatHasAlpha(SharePixelFormat f) {
    return f == SharePixelFormat::Rgba8 || f == SharePixelFormat::Bgra8 ||
           f == SharePixelFormat::Rgba16;
}
bool shareNameValid(const std::string& name, std::string* reason) {
    auto fail = [&](const char* r) {
        if (reason) *reason = r;
        return false;
    };
    if (name.empty()) return fail("name is empty");
    if (name.size() > 63) return fail("name longer than 63 characters");
    if (name.front() == ' ' || name.back() == ' ')
        return fail("name has leading/trailing space");
    for (unsigned char c : name)
        if (!(std::isalnum(c) || c == ' ' || c == '-' || c == '_' || c == '.'))
            return fail("name has illegal characters");
    std::string v = lower(name);
    for (const char* r : {"none", "null", "default", "localhost", "spout",
                          "ndi", "program", "preview"})
        if (v == r) return fail("name is reserved");
    if (reason) reason->clear();
    return true;
}

std::vector<std::string> ShareFormat::validate() const {
    std::vector<std::string> e;
    if (width < 16 || width > 16384) e.push_back("width out of range 16..16384");
    if (height < 16 || height > 16384) e.push_back("height out of range 16..16384");
    if (!finite(fps) || fps <= 0 || fps > 480) e.push_back("fps out of range");
    if ((pixelFormat == SharePixelFormat::Uyvy422 ||
         pixelFormat == SharePixelFormat::Yuyv422) && (width % 2 != 0))
        e.push_back("4:2:2 formats need an even width");
    return e;
}
std::size_t ShareFormat::bytesPerFrame() const {
    if (width <= 0 || height <= 0) return 0;
    return std::size_t(std::llround(double(width) * height *
                                    shareBytesPerPixel(pixelFormat)));
}
double ShareFormat::rawBitsPerSecond() const {
    return finite(fps) ? double(bytesPerFrame()) * 8.0 * std::max(0.0, fps) : 0;
}
double ShareFormat::aspect() const {
    return height > 0 ? double(width) / height : 0;
}

std::vector<std::string> ShareSourceDesc::validate() const {
    std::vector<std::string> e;
    std::string why;
    if (!shareNameValid(name, &why)) e.push_back("name: " + why);
    if (host.empty() || host.size() > 63) e.push_back("host label invalid");
    for (auto& s : format.validate()) e.push_back(s);
    if (audio) {
        if (audioChannels < 1 || audioChannels > 64)
            e.push_back("audioChannels out of range");
        if (audioSampleRate < 8000 || audioSampleRate > 192000)
            e.push_back("audioSampleRate out of range");
    }
    return e;
}
std::string ShareSourceDesc::displayName() const {
    return host + " (" + name + ")";
}

Negotiation negotiateShareFormat(const ShareFormat& sender,
                                 const ReceiverCaps& caps) {
    Negotiation n;
    n.agreed = sender;
    if (caps.formats.empty() || caps.maxWidth <= 0 || caps.maxHeight <= 0 ||
        !finite(caps.maxFps) || caps.maxFps <= 0 || !sender.validate().empty()) {
        n.notes.push_back("invalid sender format or receiver caps");
        return n;
    }
    // Pixel format: keep sender's if supported (and alpha-compatible).
    bool supported = std::find(caps.formats.begin(), caps.formats.end(),
                               sender.pixelFormat) != caps.formats.end();
    bool alphaOk = !caps.wantsAlpha || shareFormatHasAlpha(sender.pixelFormat);
    if (!supported || !alphaOk) {
        std::optional<SharePixelFormat> pick;
        for (auto f : caps.formats)
            if (!caps.wantsAlpha || shareFormatHasAlpha(f)) { pick = f; break; }
        if (!pick) {
            n.notes.push_back("receiver offers no alpha-capable format");
            return n;
        }
        n.agreed.pixelFormat = *pick;
        n.needsConversion = true;
        n.notes.push_back("convert " + toString(sender.pixelFormat) + " -> " +
                          toString(*pick));
    }
    if (n.agreed.width > caps.maxWidth || n.agreed.height > caps.maxHeight) {
        double scale = std::min(double(caps.maxWidth) / n.agreed.width,
                                double(caps.maxHeight) / n.agreed.height);
        n.agreed.width = std::max(16, int(n.agreed.width * scale));
        n.agreed.height = std::max(16, int(n.agreed.height * scale));
        if (shareBytesPerPixel(n.agreed.pixelFormat) == 2.0 &&
            n.agreed.width % 2) ++n.agreed.width;
        n.needsDownscale = true;
        n.notes.push_back("downscale to receiver caps");
    }
    if (n.agreed.fps > caps.maxFps) {
        n.agreed.fps = caps.maxFps;
        n.needsFpsCap = true;
        n.notes.push_back("cap fps to receiver maximum");
    }
    n.ok = n.agreed.validate().empty();
    if (n.ok && n.notes.empty()) n.notes.push_back("native format, no conversion");
    return n;
}

BandwidthEstimate estimateShareBandwidth(const ShareSourceDesc& desc) {
    BandwidthEstimate b;
    b.rawBitsPerSecond = desc.format.rawBitsPerSecond();
    b.memoryBytesPerSecond = double(desc.format.bytesPerFrame()) *
                             std::max(0.0, desc.format.fps);
    b.networkUsed = false;
    if (desc.protocol == ShareProtocol::SpoutMock) {
        b.wireBitsPerSecond = 0;
        b.note = "spout-mock: local memory copies only, no network";
    } else {
        // Planning factor for compressed mock transport; labelled estimate.
        b.wireBitsPerSecond = b.rawBitsPerSecond * 0.08;
        if (desc.audio)
            b.wireBitsPerSecond += double(desc.audioChannels) *
                                   desc.audioSampleRate * 16.0;
        b.note = "ndi-mock: ~8% of raw as a planning estimate, not measured";
    }
    return b;
}
LatencyBudget estimateShareLatency(const ShareSourceDesc& desc,
                                   ShareDropPolicy policy, int queueDepth) {
    LatencyBudget l;
    double fps = std::max(1.0, desc.format.fps);
    double frameMs = 1000.0 / fps;
    l.captureMs = frameMs * 0.5;
    l.transferMs = desc.protocol == ShareProtocol::SpoutMock ? 0.5 : 8.0;
    int depth = policy == ShareDropPolicy::LatestWins
                    ? 1
                    : std::clamp(queueDepth, 1, 16);
    l.queueMs = frameMs * depth * 0.5;
    l.totalMs = l.captureMs + l.transferMs + l.queueMs;
    l.totalFrames = l.totalMs / frameMs;
    l.note = "mock budget estimate; no real endpoint is involved";
    return l;
}

std::int64_t ShareStats::ageUs(std::int64_t nowUs) const {
    return lastTimestampUs == 0 ? 0 : std::max<std::int64_t>(0, nowUs - lastTimestampUs);
}
double ShareStats::dropRate() const {
    std::uint64_t total = delivered + dropped;
    return total ? double(dropped) / double(total) : 0;
}

// ---- bus ----------------------------------------------------------------------
MockShareBus::Sender* MockShareBus::sender(int id) {
    for (auto& s : senders_) if (s.id == id) return &s;
    return nullptr;
}
const MockShareBus::Sender* MockShareBus::sender(int id) const {
    for (auto& s : senders_) if (s.id == id) return &s;
    return nullptr;
}
MockShareBus::Subscription* MockShareBus::sub(int id) {
    for (auto& s : subs_) if (s.id == id) return &s;
    return nullptr;
}
const MockShareBus::Subscription* MockShareBus::sub(int id) const {
    for (auto& s : subs_) if (s.id == id) return &s;
    return nullptr;
}
int MockShareBus::registerSender(const ShareSourceDesc& desc) {
    auto errs = desc.validate();
    if (!errs.empty()) { lastError_ = errs.front(); return -1; }
    for (auto& s : senders_)
        if (s.desc.protocol == desc.protocol &&
            lower(s.desc.name) == lower(desc.name)) {
            lastError_ = "duplicate sender name for protocol";
            return -1;
        }
    Sender s;
    s.id = nextSenderId_++;
    s.desc = desc;
    senders_.push_back(s);
    lastError_.clear();
    return s.id;
}
bool MockShareBus::unregisterSender(int senderId) {
    auto it = std::find_if(senders_.begin(), senders_.end(),
                           [&](const Sender& s) { return s.id == senderId; });
    if (it == senders_.end()) { lastError_ = "unknown sender"; return false; }
    senders_.erase(it);
    subs_.erase(std::remove_if(subs_.begin(), subs_.end(),
                               [&](const Subscription& s) {
                                   return s.senderId == senderId;
                               }),
                subs_.end());
    return true;
}
std::vector<DiscoveredSource> MockShareBus::discover(
    std::optional<ShareProtocol> protocol) const {
    std::vector<DiscoveredSource> out;
    for (auto& s : senders_) {
        if (protocol && s.desc.protocol != *protocol) continue;
        out.push_back({s.id, s.desc, s.tally, s.stats});
    }
    std::sort(out.begin(), out.end(), [](const DiscoveredSource& a,
                                         const DiscoveredSource& b) {
        return lower(a.desc.displayName()) < lower(b.desc.displayName());
    });
    return out;
}
std::optional<DiscoveredSource> MockShareBus::findByName(
    ShareProtocol protocol, const std::string& name) const {
    for (auto& s : senders_)
        if (s.desc.protocol == protocol && lower(s.desc.name) == lower(name))
            return DiscoveredSource{s.id, s.desc, s.tally, s.stats};
    return std::nullopt;
}
bool MockShareBus::publish(int senderId, const ledvideo::Frame& frame,
                           std::int64_t timestampUs) {
    Sender* s = sender(senderId);
    if (!s) { lastError_ = "unknown sender"; return false; }
    if (!frame.valid() || frame.width() != s->desc.format.width ||
        frame.height() != s->desc.format.height) {
        ++s->stats.rejected;
        lastError_ = "frame size does not match sender format";
        return false;
    }
    ledvideo::Frame copy = frame;
    copy.sequence = s->nextSequence++;
    copy.timestampUs = timestampUs;
    copy.sourceId = s->desc.displayName();
    ++s->stats.published;
    s->stats.lastSequence = copy.sequence;
    s->stats.lastTimestampUs = timestampUs;
    for (auto& sub : subs_) {
        if (sub.senderId != senderId) continue;
        ++sub.stats.published;
        sub.stats.lastSequence = copy.sequence;
        sub.stats.lastTimestampUs = timestampUs;
        std::size_t cap = sub.policy == ShareDropPolicy::LatestWins
                              ? 1
                              : std::size_t(std::clamp(sub.queueDepth, 1, 16));
        if (sub.queue.size() >= cap) {
            if (sub.policy == ShareDropPolicy::DropNewest) {
                ++sub.stats.dropped;
                ++s->stats.dropped;
                continue;
            }
            sub.queue.pop_front();  // LatestWins / DropOldest
            ++sub.stats.dropped;
            ++s->stats.dropped;
        }
        sub.queue.push_back(copy);
        sub.stats.queued = sub.queue.size();
    }
    lastError_.clear();
    return true;
}
int MockShareBus::subscribe(const std::string& receiverName, int senderId,
                            ShareDropPolicy policy, int queueDepth) {
    if (!sender(senderId)) { lastError_ = "unknown sender"; return -1; }
    std::string why;
    if (!shareNameValid(receiverName, &why)) {
        lastError_ = "receiver name: " + why;
        return -1;
    }
    for (auto& s : subs_)
        if (s.senderId == senderId && lower(s.receiverName) == lower(receiverName)) {
            lastError_ = "receiver already subscribed to this sender";
            return -1;
        }
    Subscription sub;
    sub.id = nextSubId_++;
    sub.senderId = senderId;
    sub.receiverName = receiverName;
    sub.policy = policy;
    sub.queueDepth = std::clamp(queueDepth, 1, 16);
    subs_.push_back(std::move(sub));
    return subs_.back().id;
}
bool MockShareBus::unsubscribe(int subscriptionId) {
    auto it = std::find_if(subs_.begin(), subs_.end(),
                           [&](const Subscription& s) { return s.id == subscriptionId; });
    if (it == subs_.end()) return false;
    subs_.erase(it);
    return true;
}
std::optional<ledvideo::Frame> MockShareBus::poll(int subscriptionId) {
    Subscription* s = sub(subscriptionId);
    if (!s || s->queue.empty()) return std::nullopt;
    ledvideo::Frame f = s->queue.front();
    s->queue.pop_front();
    ++s->stats.delivered;
    s->stats.queued = s->queue.size();
    if (Sender* snd = sender(s->senderId)) ++snd->stats.delivered;
    return f;
}
std::optional<ledvideo::Frame> MockShareBus::peek(int subscriptionId) const {
    const Subscription* s = sub(subscriptionId);
    if (!s || s->queue.empty()) return std::nullopt;
    return s->queue.front();
}
std::optional<ShareStats> MockShareBus::subscriptionStats(int id) const {
    const Subscription* s = sub(id);
    if (!s) return std::nullopt;
    ShareStats st = s->stats;
    st.queued = s->queue.size();
    return st;
}
std::optional<ShareStats> MockShareBus::senderStats(int id) const {
    const Sender* s = sender(id);
    if (!s) return std::nullopt;
    ShareStats st = s->stats;
    st.queued = 0;
    for (auto& sub : subs_)
        if (sub.senderId == id) st.queued += sub.queue.size();
    return st;
}
bool MockShareBus::setTally(int senderId, TallyState tally) {
    Sender* s = sender(senderId);
    if (!s) return false;
    // Program tally is exclusive across the bus, like a switcher bus.
    if (tally == TallyState::Program)
        for (auto& o : senders_)
            if (o.id != senderId && o.tally == TallyState::Program)
                o.tally = TallyState::Off;
    s->tally = tally;
    return true;
}
std::optional<TallyState> MockShareBus::tally(int senderId) const {
    const Sender* s = sender(senderId);
    return s ? std::optional<TallyState>(s->tally) : std::nullopt;
}
void MockShareBus::clear() {
    senders_.clear();
    subs_.clear();
    lastError_.clear();
}

// ---- plan ---------------------------------------------------------------------
std::vector<std::string> SharePlan::validate() const {
    std::vector<std::string> e;
    std::string why;
    if (!shareNameValid(name, &why)) e.push_back("name: " + why);
    for (auto& s : format.validate()) e.push_back(s);
    if (queueDepth < 1 || queueDepth > 16) e.push_back("queueDepth 1..16");
    return e;
}
std::string SharePlan::serialize() const {
    std::ostringstream os;
    os << "media16-share-plan/1 protocol=" << toString(protocol)
       << " name=\"" << name << "\" w=" << format.width
       << " h=" << format.height << " fps=" << format.fps
       << " fmt=" << toString(format.pixelFormat)
       << " policy=" << toString(policy) << " depth=" << queueDepth
       << " tally=" << toString(tally);
    return os.str();
}
std::optional<SharePlan> SharePlan::parse(const std::string& text) {
    if (text.rfind("media16-share-plan/1", 0) != 0) return std::nullopt;
    SharePlan p;
    auto field = [&](const std::string& key) -> std::optional<std::string> {
        std::size_t at = text.find(key + "=");
        if (at == std::string::npos) return std::nullopt;
        at += key.size() + 1;
        if (at < text.size() && text[at] == '"') {
            std::size_t end = text.find('"', at + 1);
            if (end == std::string::npos) return std::nullopt;
            return text.substr(at + 1, end - at - 1);
        }
        std::size_t end = text.find(' ', at);
        return text.substr(at, end == std::string::npos ? std::string::npos
                                                        : end - at);
    };
    try {
        if (auto v = field("protocol")) {
            auto x = shareProtocolFromString(*v);
            if (!x) return std::nullopt;
            p.protocol = *x;
        }
        if (auto v = field("name")) p.name = *v;
        if (auto v = field("w")) p.format.width = std::stoi(*v);
        if (auto v = field("h")) p.format.height = std::stoi(*v);
        if (auto v = field("fps")) p.format.fps = std::stod(*v);
        if (auto v = field("fmt")) {
            auto x = sharePixelFormatFromString(*v);
            if (!x) return std::nullopt;
            p.format.pixelFormat = *x;
        }
        if (auto v = field("policy")) {
            auto x = shareDropPolicyFromString(*v);
            if (!x) return std::nullopt;
            p.policy = *x;
        }
        if (auto v = field("depth")) p.queueDepth = std::stoi(*v);
        if (auto v = field("tally")) {
            auto x = tallyStateFromString(*v);
            if (!x) return std::nullopt;
            p.tally = *x;
        }
    } catch (...) {
        return std::nullopt;
    }
    if (!p.validate().empty()) return std::nullopt;
    return p;
}
SharePlan suggestSharePlan(int width, int height, double fps, bool sameMachine,
                           bool alphaNeeded) {
    SharePlan p;
    p.protocol = sameMachine ? ShareProtocol::SpoutMock : ShareProtocol::NdiMock;
    p.format.width = std::clamp(width, 16, 16384);
    p.format.height = std::clamp(height, 16, 16384);
    p.format.fps = finite(fps) ? std::clamp(fps, 1.0, 240.0) : 60.0;
    p.format.pixelFormat = alphaNeeded ? SharePixelFormat::Rgba8
                                       : (sameMachine ? SharePixelFormat::Bgra8
                                                      : SharePixelFormat::Uyvy422);
    if (p.format.pixelFormat == SharePixelFormat::Uyvy422 &&
        p.format.width % 2) ++p.format.width;
    p.policy = ShareDropPolicy::LatestWins;
    p.queueDepth = sameMachine ? 1 : 2;
    p.rationale = sameMachine
        ? "same machine: spout-mock, lowest mock latency, alpha kept local"
        : "cross machine: ndi-mock planning estimate, 4:2:2 halves raw rate";
    if (alphaNeeded) p.rationale += "; alpha forces rgba8";
    return p;
}

}  // namespace lumen::media16

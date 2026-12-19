// vidshare implementation — S20.03 in-memory video-sharing model.
// Demo/virtual only: no sockets, no network, no proprietary SDK, no DMX.
#include "lumen/vidshare/vidshare.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace lumen::vidshare {
namespace {

bool failWhy(std::string* why, const char* msg) {
    if (why) *why = msg;
    return false;
}
std::string fmtNum(double v) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.4g", v);
    return buf;
}
std::string jsonEscape(const std::string& s) {
    std::string out;
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c);
                    out += b;
                } else out += c;
        }
    }
    return out;
}
std::string formatJson(const Format& f) {
    return "{\"width\":" + std::to_string(f.width) +
           ",\"height\":" + std::to_string(f.height) +
           ",\"fps\":" + fmtNum(f.fps) + ",\"pixelFormat\":\"" +
           formatName(f.pixel) + "\",\"alpha\":" + (f.alpha ? "true" : "false") +
           ",\"alphaRequired\":" + (f.alphaRequired ? "true" : "false") +
           ",\"frameBytes\":" + std::to_string(f.frameBytes()) +
           ",\"rawMbps\":" + fmtNum(f.rawMbps()) + "}";
}

// Minimal strict JSON parser for persistence (objects/arrays/strings/
// numbers/bools/null). Rejects trailing garbage and duplicate-free input is
// not required; schema validation happens in Hub::loadJson.
struct Json {
    enum Type { Null, Bool, Num, Str, Arr, Obj } type = Null;
    bool boolean = false;
    double num = 0;
    std::string str;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;
    const Json* get(const char* key) const {
        if (type != Obj) return nullptr;
        for (auto& kv : obj) if (kv.first == key) return &kv.second;
        return nullptr;
    }
};
struct JsonParser {
    const char* p; const char* end; int depth = 0;
    void ws() { while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' ||
                                   *p == '\t')) ++p; }
    bool parse(Json& out) {
        ws(); if (!value(out)) return false; ws(); return p == end;
    }
    bool value(Json& out) {
        if (++depth > 64 || p >= end) return false;
        bool ok = false;
        char c = *p;
        if (c == '{') ok = object(out);
        else if (c == '[') ok = array(out);
        else if (c == '"') { out.type = Json::Str; ok = string(out.str); }
        else if (c == 't' && match("true")) { out.type = Json::Bool; out.boolean = true; ok = true; }
        else if (c == 'f' && match("false")) { out.type = Json::Bool; ok = true; }
        else if (c == 'n' && match("null")) { out.type = Json::Null; ok = true; }
        else ok = number(out);
        --depth; return ok;
    }
    bool match(const char* lit) {
        std::size_t n = std::strlen(lit);
        if (static_cast<std::size_t>(end - p) < n ||
            std::strncmp(p, lit, n) != 0) return false;
        p += n; return true;
    }
    bool number(Json& out) {
        char* stop = nullptr;
        out.num = std::strtod(p, &stop);
        if (stop == p || !std::isfinite(out.num)) return false;
        p = stop; out.type = Json::Num; return true;
    }
    bool string(std::string& out) {
        if (*p != '"') return false;
        ++p; out.clear();
        while (p < end && *p != '"') {
            if (*p == '\\') {
                if (++p >= end) return false;
                switch (*p) {
                    case '"': out += '"'; break;
                    case '\\': out += '\\'; break;
                    case '/': out += '/'; break;
                    case 'n': out += '\n'; break;
                    case 'r': out += '\r'; break;
                    case 't': out += '\t'; break;
                    case 'b': out += '\b'; break;
                    case 'f': out += '\f'; break;
                    case 'u': {
                        if (end - p < 5) return false;
                        unsigned code = 0;
                        for (int i = 1; i <= 4; ++i) {
                            char h = p[i]; code <<= 4;
                            if (h >= '0' && h <= '9') code += h - '0';
                            else if (h >= 'a' && h <= 'f') code += h - 'a' + 10;
                            else if (h >= 'A' && h <= 'F') code += h - 'A' + 10;
                            else return false;
                        }
                        p += 4;
                        if (code < 0x80) out += static_cast<char>(code);
                        else if (code < 0x800) {
                            out += static_cast<char>(0xC0 | (code >> 6));
                            out += static_cast<char>(0x80 | (code & 0x3F));
                        } else {
                            out += static_cast<char>(0xE0 | (code >> 12));
                            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
                            out += static_cast<char>(0x80 | (code & 0x3F));
                        }
                        break;
                    }
                    default: return false;
                }
                ++p;
            } else {
                if (static_cast<unsigned char>(*p) < 0x20) return false;
                out += *p++;
            }
        }
        if (p >= end) return false;
        ++p; return true;
    }
    bool array(Json& out) {
        out.type = Json::Arr; ++p; ws();
        if (p < end && *p == ']') { ++p; return true; }
        while (true) {
            ws(); Json v; if (!value(v)) return false;
            out.arr.push_back(std::move(v)); ws();
            if (p >= end) return false;
            if (*p == ']') { ++p; return true; }
            if (*p != ',') return false;
            ++p;
        }
    }
    bool object(Json& out) {
        out.type = Json::Obj; ++p; ws();
        if (p < end && *p == '}') { ++p; return true; }
        while (true) {
            ws(); std::string key;
            if (p >= end || !string(key)) return false;
            ws(); if (p >= end || *p != ':') return false;
            ++p; ws(); Json v; if (!value(v)) return false;
            out.obj.emplace_back(std::move(key), std::move(v)); ws();
            if (p >= end) return false;
            if (*p == '}') { ++p; return true; }
            if (*p != ',') return false;
            ++p;
        }
    }
};
bool jsonInt(const Json* j, int& out) {
    if (!j || j->type != Json::Num || std::floor(j->num) != j->num ||
        j->num < -2147483648.0 || j->num > 2147483647.0) return false;
    out = static_cast<int>(j->num); return true;
}
bool jsonNum(const Json* j, double& out) {
    if (!j || j->type != Json::Num) return false;
    out = j->num; return true;
}
bool jsonBool(const Json* j, bool& out) {
    if (!j || j->type != Json::Bool) return false;
    out = j->boolean; return true;
}
bool parseFormat(const Json* j, Format& f) {
    if (!j || j->type != Json::Obj) return false;
    const Json* pf = j->get("pixelFormat");
    if (!jsonInt(j->get("width"), f.width) ||
        !jsonInt(j->get("height"), f.height) ||
        !jsonNum(j->get("fps"), f.fps) || !pf || pf->type != Json::Str ||
        !formatFromName(pf->str, f.pixel) ||
        !jsonBool(j->get("alpha"), f.alpha)) return false;
    f.alphaRequired = false;
    if (const Json* ar = j->get("alphaRequired"))
        if (!jsonBool(ar, f.alphaRequired)) return false;
    return f.valid();
}
std::uint32_t lcg(std::uint32_t& s) {  // deterministic, seeded
    s = s * 1664525u + 1013904223u;
    return s >> 8;
}
}  // namespace

int bytesPerPixel(PixelFormat f) {
    switch (f) {
        case PixelFormat::Rgb24: return 3;
        case PixelFormat::Rgba32: case PixelFormat::Bgra32: return 4;
        case PixelFormat::Yuv422: return 2;
        case PixelFormat::Gray8: return 1;
    }
    return 0;
}
bool formatHasAlpha(PixelFormat f) {
    return f == PixelFormat::Rgba32 || f == PixelFormat::Bgra32;
}
const char* formatName(PixelFormat f) {
    switch (f) {
        case PixelFormat::Rgb24: return "RGB24";
        case PixelFormat::Rgba32: return "RGBA32";
        case PixelFormat::Bgra32: return "BGRA32";
        case PixelFormat::Yuv422: return "YUV422";
        case PixelFormat::Gray8: return "GRAY8";
    }
    return "?";
}
bool formatFromName(const std::string& name, PixelFormat& out) {
    for (int i = 0; i <= 4; ++i) {
        auto f = static_cast<PixelFormat>(i);
        if (name == formatName(f)) { out = f; return true; }
    }
    return false;
}

std::size_t Format::frameBytes() const {
    return static_cast<std::size_t>(width) * height * bytesPerPixel(pixel);
}
double Format::rawMbps() const {
    return static_cast<double>(frameBytes()) * fps * 8.0 / 1e6;
}
bool Format::valid(std::string* why) const {
    if (width < 16 || width > 7680 || height < 16 || height > 4320)
        return failWhy(why, "resolution out of range 16x16..7680x4320");
    if (!(fps > 0.0) || fps > 240.0)
        return failWhy(why, "fps out of range (0,240]");
    if (alpha && !formatHasAlpha(pixel))
        return failWhy(why, "alpha requested but pixel format has no alpha");
    if (alphaRequired && !alpha)
        return failWhy(why, "alphaRequired without alpha");
    return true;
}

int Registry::announce(const std::string& name, const std::string& sender,
                       const Format& format, std::int64_t nowMs,
                       std::int64_t ttlMs) {
    std::string why;
    if (name.empty() || name.size() > 64) { error_ = "stream name empty/too long"; return 0; }
    if (!format.valid(&why)) { error_ = why; return 0; }
    if (ttlMs <= 0) { error_ = "ttl must be positive"; return 0; }
    browse(nowMs);  // prune expired before duplicate/capacity checks
    for (auto& s : streams_)
        if (s.name == name) { error_ = "duplicate stream name: " + name; return 0; }
    if (streams_.size() >= kMaxStreams) { error_ = "registry full (16 streams)"; return 0; }
    StreamDesc d;
    d.id = nextId_++; d.name = name; d.sender = sender; d.format = format;
    d.announcedMs = nowMs; d.ttlMs = ttlMs;
    streams_.push_back(d);
    error_.clear();
    return d.id;
}
bool Registry::withdraw(int id) {
    auto it = std::remove_if(streams_.begin(), streams_.end(),
                             [id](const StreamDesc& s) { return s.id == id; });
    if (it == streams_.end()) { error_ = "unknown stream id"; return false; }
    streams_.erase(it, streams_.end());
    return true;
}
bool Registry::heartbeat(int id, std::int64_t nowMs) {
    for (auto& s : streams_)
        if (s.id == id) { s.announcedMs = nowMs; return true; }
    error_ = "unknown stream id"; return false;
}
std::vector<StreamDesc> Registry::browse(std::int64_t nowMs) {
    streams_.erase(std::remove_if(streams_.begin(), streams_.end(),
        [nowMs](const StreamDesc& s) { return nowMs - s.announcedMs > s.ttlMs; }),
        streams_.end());
    return streams_;
}
const StreamDesc* Registry::find(int id) const {
    for (auto& s : streams_) if (s.id == id) return &s;
    return nullptr;
}

bool ReceiverCaps::supports(PixelFormat f) const {
    return std::find(formats.begin(), formats.end(), f) != formats.end();
}

double estimateMbps(const Format& f, int mtuPayload) {
    if (mtuPayload <= 0) return 0.0;
    double chunks = std::ceil(static_cast<double>(f.frameBytes()) / mtuPayload);
    double bytes = f.frameBytes() + chunks * kPacketHeaderBytes;
    return bytes * f.fps * 8.0 / 1e6;
}

Negotiation negotiate(const Format& offer, const ReceiverCaps& caps,
                      int mtuPayload) {
    Negotiation n;
    std::string why;
    if (!offer.valid(&why)) { n.notes.push_back("invalid offer: " + why); return n; }
    if (caps.formats.empty()) { n.notes.push_back("receiver supports no pixel formats"); return n; }
    Format f = offer;
    // Pixel format: keep if supported, else convert to first supported
    // (preferring an alpha-capable one when alpha is carried).
    if (!caps.supports(f.pixel)) {
        PixelFormat pick = caps.formats.front();
        if (f.alpha)
            for (auto c : caps.formats) if (formatHasAlpha(c)) { pick = c; break; }
        n.notes.push_back(std::string("pixel format converted ") +
                          formatName(f.pixel) + " -> " + formatName(pick));
        f.pixel = pick;
    }
    // Alpha: drop when receiver/format cannot carry it, unless required.
    if (f.alpha && (!caps.alphaSupport || !formatHasAlpha(f.pixel))) {
        if (f.alphaRequired) {
            n.notes.push_back("alpha required but receiver cannot carry alpha");
            return n;
        }
        f.alpha = false;
        n.notes.push_back("alpha dropped (receiver/format has no alpha)");
        if (f.pixel == PixelFormat::Rgba32 && caps.supports(PixelFormat::Rgb24))
            f.pixel = PixelFormat::Rgb24;
    }
    // Resolution: downscale to caps keeping aspect, even dimensions.
    if (f.width > caps.maxWidth || f.height > caps.maxHeight) {
        double scale = std::min(static_cast<double>(caps.maxWidth) / f.width,
                                static_cast<double>(caps.maxHeight) / f.height);
        int w = std::max(16, static_cast<int>(f.width * scale) & ~1);
        int h = std::max(16, static_cast<int>(f.height * scale) & ~1);
        n.notes.push_back("downscaled " + std::to_string(f.width) + "x" +
                          std::to_string(f.height) + " -> " +
                          std::to_string(w) + "x" + std::to_string(h));
        f.width = w; f.height = h;
    }
    if (f.fps > caps.maxFps) {
        n.notes.push_back("fps clamped " + fmtNum(f.fps) + " -> " +
                          fmtNum(caps.maxFps));
        f.fps = caps.maxFps;
    }
    n.estMbps = estimateMbps(f, mtuPayload);
    if (n.estMbps > caps.maxMbps) {
        n.notes.push_back("bandwidth " + fmtNum(n.estMbps) +
                          " Mbps exceeds receiver budget " +
                          fmtNum(caps.maxMbps) + " Mbps");
        return n;
    }
    if (n.notes.empty()) n.notes.push_back("accepted as offered");
    n.format = f;
    n.accepted = true;
    return n;
}

std::uint32_t crc32(const std::uint8_t* data, std::size_t n) {
    // Slicing-by-4 CRC32 (IEEE), table generated once.
    static std::uint32_t table[4][256];
    static bool ready = [] {
        for (std::uint32_t i = 0; i < 256; ++i) {
            std::uint32_t c = i;
            for (int k = 0; k < 8; ++k)
                c = (c & 1) ? (0xEDB88320u ^ (c >> 1)) : (c >> 1);
            table[0][i] = c;
        }
        for (int k = 1; k < 4; ++k)
            for (int i = 0; i < 256; ++i)
                table[k][i] = (table[k - 1][i] >> 8) ^
                              table[0][table[k - 1][i] & 0xFF];
        return true;
    }();
    (void)ready;
    std::uint32_t crc = 0xFFFFFFFFu;
    std::size_t i = 0;
    for (; i + 4 <= n; i += 4) {
        std::uint32_t w = crc ^ (static_cast<std::uint32_t>(data[i]) |
            (static_cast<std::uint32_t>(data[i + 1]) << 8) |
            (static_cast<std::uint32_t>(data[i + 2]) << 16) |
            (static_cast<std::uint32_t>(data[i + 3]) << 24));
        crc = table[3][w & 0xFF] ^ table[2][(w >> 8) & 0xFF] ^
              table[1][(w >> 16) & 0xFF] ^ table[0][(w >> 24) & 0xFF];
    }
    for (; i < n; ++i)
        crc = table[0][(crc ^ data[i]) & 0xFF] ^ (crc >> 8);
    return crc ^ 0xFFFFFFFFu;
}

std::vector<Packet> packetize(int streamId, std::uint64_t frameSeq,
                              std::int64_t timestampUs, bool keyframe,
                              const std::vector<std::uint8_t>& frame,
                              int mtuPayload) {
    std::vector<Packet> out;
    if (mtuPayload <= 0 || frame.empty()) return out;
    int chunks = static_cast<int>((frame.size() + mtuPayload - 1) / mtuPayload);
    std::uint32_t fcrc = crc32(frame);
    out.reserve(chunks);
    for (int i = 0; i < chunks; ++i) {
        Packet p;
        p.streamId = streamId; p.frameSeq = frameSeq;
        p.chunkIndex = i; p.chunkCount = chunks;
        p.timestampUs = timestampUs; p.keyframe = keyframe; p.frameCrc = fcrc;
        std::size_t off = static_cast<std::size_t>(i) * mtuPayload;
        std::size_t len = std::min<std::size_t>(mtuPayload, frame.size() - off);
        p.payload.assign(frame.begin() + off, frame.begin() + off + len);
        p.crc = crc32(p.payload);
        out.push_back(std::move(p));
    }
    return out;
}

bool Reassembler::add(const Packet& p) {
    if (p.chunkCount <= 0 || p.chunkIndex < 0 || p.chunkIndex >= p.chunkCount ||
        p.payload.empty())
        return false;
    if (crc32(p.payload) != p.crc) { ++corrupt_; return false; }
    Partial& part = partial_[p.frameSeq];
    if (part.chunkCount == 0) {
        part.chunkCount = p.chunkCount; part.timestampUs = p.timestampUs;
        part.keyframe = p.keyframe; part.frameCrc = p.frameCrc;
    } else if (part.chunkCount != p.chunkCount) { ++corrupt_; return false; }
    if (part.chunks.count(p.chunkIndex)) { ++dup_; return false; }
    part.chunks[p.chunkIndex] = p.payload;
    if (++part.received < part.chunkCount) return false;
    Completed c;
    c.frameSeq = p.frameSeq; c.timestampUs = part.timestampUs;
    c.keyframe = part.keyframe;
    for (auto& kv : part.chunks)
        c.frame.insert(c.frame.end(), kv.second.begin(), kv.second.end());
    c.crcOk = crc32(c.frame) == part.frameCrc;
    partial_.erase(p.frameSeq);
    done_.push_back(std::move(c));
    return true;
}
Reassembler::Completed Reassembler::takeCompleted() {
    Completed c = std::move(done_.front());
    done_.erase(done_.begin());
    return c;
}
std::vector<int> Reassembler::missingChunks(std::uint64_t frameSeq) const {
    std::vector<int> out;
    auto it = partial_.find(frameSeq);
    if (it == partial_.end()) return out;
    for (int i = 0; i < it->second.chunkCount; ++i)
        if (!it->second.chunks.count(i)) out.push_back(i);
    return out;
}
int Reassembler::expire(std::int64_t nowUs, std::int64_t maxAgeUs) {
    int n = 0;
    for (auto it = partial_.begin(); it != partial_.end();) {
        if (nowUs - it->second.timestampUs > maxAgeUs) {
            it = partial_.erase(it); ++n;
        } else ++it;
    }
    return n;
}
void Reassembler::reset() {
    partial_.clear(); done_.clear(); dup_ = corrupt_ = 0;
}

bool JitterBuffer::push(const Frame& f) {
    // Jitter estimate: deviation between arrival spacing and pts spacing.
    if (haveLast_) {
        double dev = std::abs(static_cast<double>(
            (f.arrivalUs - lastArrivalUs_) - (f.ptsUs - lastPtsUs_))) / 1000.0;
        jitterMs_ += (dev - jitterMs_) / 16.0;  // RFC3550-style EWMA
    }
    lastArrivalUs_ = f.arrivalUs; lastPtsUs_ = f.ptsUs; haveLast_ = true;
    if (!haveSeq_) { nextSeq_ = f.seq; haveSeq_ = true; }
    if (f.seq < nextSeq_ && !poppedAny_) nextSeq_ = f.seq;  // early reorder
    if (f.seq < nextSeq_) { ++late_; return false; }  // playout passed it
    if (static_cast<int>(frames_.size()) >= capacity_) {
        ++overflow_;
        frames_.erase(frames_.begin());  // drop oldest to bound latency
    }
    frames_[f.seq] = f;
    return true;
}
std::vector<JitterBuffer::Frame> JitterBuffer::popDue(std::int64_t nowUs) {
    std::vector<Frame> out;
    while (!frames_.empty()) {
        auto it = frames_.begin();
        std::int64_t dueUs = it->second.ptsUs +
                             static_cast<std::int64_t>(targetMs_ * 1000);
        if (dueUs > nowUs) break;
        if (it->first > nextSeq_) late_ += it->first - nextSeq_;  // gaps lost
        nextSeq_ = it->first + 1; poppedAny_ = true;
        out.push_back(it->second);
        frames_.erase(it);
    }
    return out;
}
void JitterBuffer::reset() {
    frames_.clear(); haveSeq_ = haveLast_ = poppedAny_ = false;
    late_ = overflow_ = 0; jitterMs_ = 0;
}

bool ChannelSim::valid(std::string* why) const {
    if (dropPermille < 0 || dropPermille > 1000)
        return failWhy(why, "dropPermille out of range 0..1000");
    if (reorderWindow < 0 || reorderWindow > 1024)
        return failWhy(why, "reorderWindow out of range 0..1024");
    if (!(baseLatencyMs >= 0) || baseLatencyMs > 10000 ||
        !(jitterMs >= 0) || jitterMs > 1000)
        return failWhy(why, "latency/jitter out of range");
    return true;
}

ChannelResult transmitSim(const std::vector<Packet>& packets,
                          const ChannelSim& sim, std::int64_t sendUs) {
    ChannelResult r;
    std::uint32_t rng = sim.seed ? sim.seed : 1;
    std::vector<Packet> kept;
    kept.reserve(packets.size());
    for (auto& p : packets) {
        if (static_cast<int>(lcg(rng) % 1000) < sim.dropPermille) ++r.dropped;
        else kept.push_back(p);
    }
    // Reorder: deterministic shuffle inside consecutive windows.
    if (sim.reorderWindow > 1) {
        for (std::size_t base = 0; base < kept.size();
             base += sim.reorderWindow) {
            std::size_t hi = std::min(kept.size(),
                                      base + static_cast<std::size_t>(sim.reorderWindow));
            for (std::size_t i = hi; i > base + 1; --i) {
                std::size_t j = base + lcg(rng) % (i - base);
                if (j != i - 1) std::swap(kept[i - 1], kept[j]);
            }
        }
    }
    std::map<std::pair<std::uint64_t, int>, std::size_t> originalPos;
    for (std::size_t i = 0; i < packets.size(); ++i)
        originalPos[{packets[i].frameSeq, packets[i].chunkIndex}] = i;
    std::size_t maxSeen = 0; bool first = true;
    for (auto& p : kept) {
        Delivered d;
        double jitter = sim.jitterMs > 0
            ? (static_cast<double>(lcg(rng) % 2001) / 1000.0 - 1.0) * sim.jitterMs
            : 0.0;
        double latMs = std::max(0.0, sim.baseLatencyMs + jitter);
        d.arrivalUs = sendUs + static_cast<std::int64_t>(latMs * 1000);
        d.packet = p;
        std::size_t pos = originalPos[{p.frameSeq, p.chunkIndex}];
        if (!first && pos < maxSeen) { d.reordered = true; ++r.reordered; }
        maxSeen = std::max(maxSeen, pos); first = false;
        r.delivered.push_back(std::move(d));
    }
    std::stable_sort(r.delivered.begin(), r.delivered.end(),
        [](const Delivered& a, const Delivered& b) {
            return a.arrivalUs < b.arrivalUs;
        });
    return r;
}

// ---- Hub -----------------------------------------------------------------
Hub Hub::demo() {
    Hub h;
    Format main; main.width = 1280; main.height = 720; main.fps = 60;
    main.pixel = PixelFormat::Rgba32; main.alpha = true;
    Format key = main; key.fps = 50; key.alphaRequired = true;
    Format cam; cam.width = 1920; cam.height = 1080; cam.fps = 25;
    cam.pixel = PixelFormat::Yuv422; cam.alpha = false;
    int id = h.registry_.announce("Main Mix (loopback)", "LUMEN sender (in-memory)",
                                  main, h.clockMs_);
    h.registry_.announce("Key/Fill Alpha (loopback)", "LUMEN sender (in-memory)",
                         key, h.clockMs_);
    h.registry_.announce("Camera ISO (loopback)", "Virtual camera (in-memory)",
                         cam, h.clockMs_);
    h.sim_.baseLatencyMs = 2.0; h.sim_.jitterMs = 1.0;
    h.connect(id);
    h.runLoopback(6);
    return h;
}
bool Hub::setSim(const ChannelSim& sim) {
    std::string why;
    if (!sim.valid(&why)) return fail(why);
    sim_ = sim; error_.clear(); return true;
}
bool Hub::setMtu(int mtu) {
    if (mtu < 256 || mtu > 65536) return fail("mtu out of range 256..65536");
    mtu_ = mtu;
    if (selectedId_) connect(selectedId_);
    return true;
}
int Hub::announce(const std::string& name, const Format& format) {
    clockMs_ += 1;
    int id = registry_.announce(name, "LUMEN sender (in-memory)", format, clockMs_);
    if (!id) error_ = registry_.lastError();
    else error_.clear();
    return id;
}
bool Hub::withdraw(int id) {
    if (!registry_.withdraw(id)) return fail(registry_.lastError());
    if (selectedId_ == id) { selectedId_ = 0; nego_ = Negotiation{}; }
    error_.clear(); return true;
}
bool Hub::connect(int id) {
    const StreamDesc* s = registry_.find(id);
    if (!s) return fail("unknown stream id (not announced / expired)");
    selectedId_ = id;
    nego_ = negotiate(s->format, caps_, mtu_);
    if (!nego_.accepted) {
        error_ = nego_.notes.empty() ? "negotiation rejected" : nego_.notes.back();
        return false;
    }
    error_.clear();
    return true;
}
bool Hub::setOfferedFormat(const Format& format) {
    if (!selectedId_) return fail("no stream selected");
    std::string why;
    if (!format.valid(&why)) return fail(why);
    // Re-announce under the same identity: withdraw + announce keeps the
    // registry the single source of truth for offered formats.
    const StreamDesc* s = registry_.find(selectedId_);
    if (!s) return fail("selected stream no longer announced");
    std::string name = s->name, sender = s->sender;
    registry_.withdraw(selectedId_);
    clockMs_ += 1;
    int id = registry_.announce(name, sender, format, clockMs_);
    if (!id) return fail(registry_.lastError());
    return connect(id);
}
bool Hub::runLoopback(int frames) {
    if (!selectedId_ || !nego_.accepted)
        return fail("no negotiated stream: connect() first");
    if (frames < 1 || frames > 600) return fail("frames out of range 1..600");
    const Format& f = nego_.format;
    Reassembler rx;
    JitterBuffer jitter(8, 40.0);
    double frameDurUs = 1e6 / f.fps;
    std::int64_t startUs = static_cast<std::int64_t>(nextFrameSeq_ * frameDurUs);
    std::uint64_t bytesOnWire = 0;
    double latencySumMs = 0.0;
    std::uint64_t latencyN = 0, recv0 = stats_.framesReceived;
    for (int i = 0; i < frames; ++i) {
        std::uint64_t seq = nextFrameSeq_++;
        std::int64_t ptsUs = startUs + static_cast<std::int64_t>(i * frameDurUs);
        // Synthetic deterministic frame at the negotiated format size.
        std::vector<std::uint8_t> frame(f.frameBytes());
        for (std::size_t b = 0; b < frame.size(); ++b)
            frame[b] = static_cast<std::uint8_t>((b * 31 + seq * 17 + (b >> 8)) & 0xFF);
        auto packets = packetize(selectedId_, seq, ptsUs, i % 30 == 0, frame, mtu_);
        stats_.framesSent++;
        stats_.packetsSent += packets.size();
        bytesOnWire += frame.size() + packets.size() * kPacketHeaderBytes;
        bool frameDone = false;
        auto deliver = [&](const ChannelResult& ch) {
            stats_.packetsDropped += ch.dropped;
            stats_.packetsReordered += ch.reordered;
            for (auto& d : ch.delivered) {
                if (rx.add(d.packet)) {
                    auto done = rx.takeCompleted();
                    frameDone = true;
                    if (done.crcOk) stats_.checksumOk++;
                    else stats_.checksumFail++;
                    JitterBuffer::Frame jf;
                    jf.seq = done.frameSeq; jf.ptsUs = done.timestampUs;
                    jf.arrivalUs = d.arrivalUs; jf.crcOk = done.crcOk;
                    jf.bytes = done.frame.size();
                    jitter.push(jf);
                    latencySumMs += (d.arrivalUs - done.timestampUs) / 1000.0;
                    ++latencyN;
                }
            }
        };
        deliver(transmitSim(packets, sim_, ptsUs));
        // NACK/retransmit model: receiver asks for missing chunks, sender
        // resends them through the same simulated channel (max 3 rounds,
        // one frame interval of turnaround per round). Still in-memory.
        for (int round = 0; round < 3 && !frameDone; ++round) {
            auto missing = rx.missingChunks(seq);
            if (missing.empty()) break;  // nothing partial to recover
            std::vector<Packet> retry;
            for (int idx : missing) retry.push_back(packets[idx]);
            stats_.packetsRetransmitted += retry.size();
            bytesOnWire += retry.size() *
                (static_cast<std::uint64_t>(mtu_) + kPacketHeaderBytes);
            ChannelSim rs = sim_;
            rs.seed = sim_.seed + static_cast<std::uint32_t>(seq * 7 + round + 1);
            deliver(transmitSim(retry, rs,
                ptsUs + static_cast<std::int64_t>((round + 1) * frameDurUs)));
        }
        // Playout everything due by the next frame's pts + jitter target.
        auto due = jitter.popDue(ptsUs + static_cast<std::int64_t>(frameDurUs) +
                                 40000);
        stats_.framesReceived += due.size();
    }
    // Flush remaining buffered frames at end of run.
    auto rest = jitter.popDue(startUs +
        static_cast<std::int64_t>(frames * frameDurUs) + 10000000);
    stats_.framesReceived += rest.size();
    stats_.framesDropped = stats_.framesSent - stats_.framesReceived;
    if (latencyN) {  // keep last good values when a run completes nothing
        stats_.avgLatencyMs = latencySumMs / latencyN;
        stats_.jitterMs = jitter.jitterMs();
    }
    double seconds = frames / f.fps;
    stats_.measuredMbps = seconds > 0 ? bytesOnWire * 8.0 / seconds / 1e6 : 0;
    stats_.estMbps = estimateMbps(f, mtu_);
    stats_.achievedFps = seconds > 0
        ? std::min<double>(f.fps, (stats_.framesReceived - recv0) / seconds) : 0;
    error_.clear();
    return true;
}

std::string Hub::stateJson() const {
    std::string out = "{\"streams\":[";
    bool first = true;
    for (auto& s : registry_.all()) {
        if (!first) out += ",";
        first = false;
        out += "{\"id\":" + std::to_string(s.id) + ",\"name\":\"" +
               jsonEscape(s.name) + "\",\"sender\":\"" + jsonEscape(s.sender) +
               "\",\"format\":" + formatJson(s.format) +
               ",\"estMbps\":" + fmtNum(estimateMbps(s.format, mtu_)) + "}";
    }
    out += "],\"selectedId\":" + std::to_string(selectedId_) +
           ",\"negotiated\":{\"accepted\":" +
           std::string(nego_.accepted ? "true" : "false") +
           ",\"format\":" + formatJson(nego_.format) +
           ",\"estMbps\":" + fmtNum(nego_.estMbps) + ",\"notes\":[";
    first = true;
    for (auto& n : nego_.notes) {
        if (!first) out += ",";
        first = false;
        out += "\"" + jsonEscape(n) + "\"";
    }
    out += "]},\"caps\":{\"maxWidth\":" + std::to_string(caps_.maxWidth) +
           ",\"maxHeight\":" + std::to_string(caps_.maxHeight) +
           ",\"maxFps\":" + fmtNum(caps_.maxFps) +
           ",\"alphaSupport\":" + (caps_.alphaSupport ? "true" : "false") +
           ",\"maxMbps\":" + fmtNum(caps_.maxMbps) + ",\"formats\":[";
    first = true;
    for (auto pf : caps_.formats) {
        if (!first) out += ",";
        first = false;
        out += "\""; out += formatName(pf); out += "\"";
    }
    out += "]},\"sim\":{\"dropPermille\":" + std::to_string(sim_.dropPermille) +
           ",\"reorderWindow\":" + std::to_string(sim_.reorderWindow) +
           ",\"baseLatencyMs\":" + fmtNum(sim_.baseLatencyMs) +
           ",\"jitterMs\":" + fmtNum(sim_.jitterMs) +
           "},\"mtu\":" + std::to_string(mtu_) +
           ",\"stats\":{\"framesSent\":" + std::to_string(stats_.framesSent) +
           ",\"framesReceived\":" + std::to_string(stats_.framesReceived) +
           ",\"framesDropped\":" + std::to_string(stats_.framesDropped) +
           ",\"packetsSent\":" + std::to_string(stats_.packetsSent) +
           ",\"packetsDropped\":" + std::to_string(stats_.packetsDropped) +
           ",\"packetsReordered\":" + std::to_string(stats_.packetsReordered) +
           ",\"packetsRetransmitted\":" +
           std::to_string(stats_.packetsRetransmitted) +
           ",\"checksumOk\":" + std::to_string(stats_.checksumOk) +
           ",\"checksumFail\":" + std::to_string(stats_.checksumFail) +
           ",\"avgLatencyMs\":" + fmtNum(stats_.avgLatencyMs) +
           ",\"jitterMs\":" + fmtNum(stats_.jitterMs) +
           ",\"measuredMbps\":" + fmtNum(stats_.measuredMbps) +
           ",\"estMbps\":" + fmtNum(stats_.estMbps) +
           ",\"achievedFps\":" + fmtNum(stats_.achievedFps) +
           "},\"limits\":\"DEMO/VIRTUAL: in-memory loopback model only - "
           "no sockets, no network transmission, no Spout/NDI or other "
           "proprietary SDK, no DMX output; discovery/negotiation/"
           "packetization/jitter are simulated locally.\"}";
    return out;
}

std::string Hub::saveJson() const {
    std::string out = "{\"version\":1,\"mtu\":" + std::to_string(mtu_) +
        ",\"selectedId\":" + std::to_string(selectedId_) + ",\"caps\":{"
        "\"maxWidth\":" + std::to_string(caps_.maxWidth) +
        ",\"maxHeight\":" + std::to_string(caps_.maxHeight) +
        ",\"maxFps\":" + fmtNum(caps_.maxFps) +
        ",\"alphaSupport\":" + (caps_.alphaSupport ? "true" : "false") +
        ",\"maxMbps\":" + fmtNum(caps_.maxMbps) + ",\"formats\":[";
    bool first = true;
    for (auto pf : caps_.formats) {
        if (!first) out += ",";
        first = false;
        out += "\""; out += formatName(pf); out += "\"";
    }
    out += "]},\"sim\":{\"dropPermille\":" + std::to_string(sim_.dropPermille) +
           ",\"reorderWindow\":" + std::to_string(sim_.reorderWindow) +
           ",\"baseLatencyMs\":" + fmtNum(sim_.baseLatencyMs) +
           ",\"jitterMs\":" + fmtNum(sim_.jitterMs) +
           ",\"seed\":" + std::to_string(sim_.seed) + "},\"streams\":[";
    first = true;
    for (auto& s : registry_.all()) {
        if (!first) out += ",";
        first = false;
        out += "{\"id\":" + std::to_string(s.id) + ",\"name\":\"" +
               jsonEscape(s.name) + "\",\"sender\":\"" + jsonEscape(s.sender) +
               "\",\"format\":" + formatJson(s.format) + "}";
    }
    out += "]}";
    return out;
}

bool Hub::loadJson(const std::string& json) {
    Json root;
    JsonParser parser{json.data(), json.data() + json.size()};
    if (!parser.parse(root) || root.type != Json::Obj)
        return fail("invalid JSON");
    int version = 0, mtu = 0, selected = 0;
    if (!jsonInt(root.get("version"), version) || version != 1)
        return fail("unsupported version");
    if (!jsonInt(root.get("mtu"), mtu) || mtu < 256 || mtu > 65536)
        return fail("mtu out of range");
    if (!jsonInt(root.get("selectedId"), selected) || selected < 0)
        return fail("selectedId invalid");
    // Caps.
    const Json* caps = root.get("caps");
    ReceiverCaps newCaps;
    if (!caps || caps->type != Json::Obj ||
        !jsonInt(caps->get("maxWidth"), newCaps.maxWidth) ||
        !jsonInt(caps->get("maxHeight"), newCaps.maxHeight) ||
        !jsonNum(caps->get("maxFps"), newCaps.maxFps) ||
        !jsonBool(caps->get("alphaSupport"), newCaps.alphaSupport) ||
        !jsonNum(caps->get("maxMbps"), newCaps.maxMbps))
        return fail("caps invalid");
    if (newCaps.maxWidth < 16 || newCaps.maxWidth > 7680 ||
        newCaps.maxHeight < 16 || newCaps.maxHeight > 4320 ||
        !(newCaps.maxFps > 0) || newCaps.maxFps > 240 ||
        !(newCaps.maxMbps > 0) || newCaps.maxMbps > 100000)
        return fail("caps out of range");
    const Json* fmts = caps->get("formats");
    if (!fmts || fmts->type != Json::Arr || fmts->arr.empty() ||
        fmts->arr.size() > 5)
        return fail("caps.formats invalid");
    newCaps.formats.clear();
    for (auto& e : fmts->arr) {
        PixelFormat pf;
        if (e.type != Json::Str || !formatFromName(e.str, pf) ||
            newCaps.supports(pf))
            return fail("caps.formats entry invalid/duplicate");
        newCaps.formats.push_back(pf);
    }
    // Sim.
    const Json* sim = root.get("sim");
    ChannelSim newSim;
    int seed = 0;
    if (!sim || sim->type != Json::Obj ||
        !jsonInt(sim->get("dropPermille"), newSim.dropPermille) ||
        !jsonInt(sim->get("reorderWindow"), newSim.reorderWindow) ||
        !jsonNum(sim->get("baseLatencyMs"), newSim.baseLatencyMs) ||
        !jsonNum(sim->get("jitterMs"), newSim.jitterMs))
        return fail("sim invalid");
    if (const Json* sd = sim->get("seed")) {
        if (!jsonInt(sd, seed) || seed < 0) return fail("sim.seed invalid");
        newSim.seed = static_cast<std::uint32_t>(seed);
    }
    std::string why;
    if (!newSim.valid(&why)) return fail(why);
    // Streams.
    const Json* streams = root.get("streams");
    if (!streams || streams->type != Json::Arr ||
        streams->arr.size() > Registry::kMaxStreams)
        return fail("streams invalid");
    std::vector<StreamDesc> newStreams;
    int maxId = 0;
    for (auto& e : streams->arr) {
        StreamDesc d;
        const Json* name = e.get("name");
        const Json* sender = e.get("sender");
        if (e.type != Json::Obj || !jsonInt(e.get("id"), d.id) || d.id <= 0 ||
            !name || name->type != Json::Str || name->str.empty() ||
            name->str.size() > 64 || !sender || sender->type != Json::Str ||
            !parseFormat(e.get("format"), d.format))
            return fail("stream entry invalid");
        d.name = name->str; d.sender = sender->str;
        d.announcedMs = clockMs_; d.ttlMs = 30000;
        for (auto& o : newStreams)
            if (o.id == d.id || o.name == d.name)
                return fail("duplicate stream id/name");
        maxId = std::max(maxId, d.id);
        newStreams.push_back(std::move(d));
    }
    if (selected != 0 &&
        std::none_of(newStreams.begin(), newStreams.end(),
                     [selected](const StreamDesc& s) { return s.id == selected; }))
        return fail("selectedId not in streams");
    // All validated: swap atomically.
    registry_.restore(std::move(newStreams), maxId + 1);
    caps_ = newCaps; sim_ = newSim; mtu_ = mtu;
    selectedId_ = 0; nego_ = Negotiation{}; stats_ = LoopbackStats{};
    error_.clear();
    if (selected) connect(selected);  // may reject; state stays consistent
    return true;
}

}  // namespace lumen::vidshare

namespace {
using lumen::vidshare::Hub;
Hub* asHub(void* p) { return static_cast<Hub*>(p); }
thread_local std::string g_buf;
const char* keep(std::string s) { g_buf = std::move(s); return g_buf.c_str(); }
}  // namespace

extern "C" {
void* lumen_vidshare_create_demo() { return new Hub(Hub::demo()); }
void lumen_vidshare_destroy(void* hub) { delete asHub(hub); }
const char* lumen_vidshare_state_json(void* hub) {
    return hub ? keep(asHub(hub)->stateJson()) : "{}";
}
const char* lumen_vidshare_last_error(void* hub) {
    return hub ? keep(asHub(hub)->lastError()) : "no hub";
}
const char* lumen_vidshare_save(void* hub) {
    return hub ? keep(asHub(hub)->saveJson()) : "";
}
int lumen_vidshare_load(void* hub, const char* json) {
    return (hub && json && asHub(hub)->loadJson(json)) ? 1 : 0;
}
int lumen_vidshare_announce(void* hub, const char* name, int width,
                            int height, double fps, int pixelFormat,
                            int alpha) {
    if (!hub || !name || pixelFormat < 0 || pixelFormat > 4) return 0;
    lumen::vidshare::Format f;
    f.width = width; f.height = height; f.fps = fps;
    f.pixel = static_cast<lumen::vidshare::PixelFormat>(pixelFormat);
    f.alpha = alpha != 0;
    return asHub(hub)->announce(name, f);
}
int lumen_vidshare_withdraw(void* hub, int id) {
    return (hub && asHub(hub)->withdraw(id)) ? 1 : 0;
}
int lumen_vidshare_connect(void* hub, int id) {
    return (hub && asHub(hub)->connect(id)) ? 1 : 0;
}
int lumen_vidshare_set_format(void* hub, int width, int height, double fps,
                              int pixelFormat, int alpha) {
    if (!hub || pixelFormat < 0 || pixelFormat > 4) return 0;
    lumen::vidshare::Format f;
    f.width = width; f.height = height; f.fps = fps;
    f.pixel = static_cast<lumen::vidshare::PixelFormat>(pixelFormat);
    f.alpha = alpha != 0;
    return asHub(hub)->setOfferedFormat(f) ? 1 : 0;
}
int lumen_vidshare_set_sim(void* hub, int dropPermille, int reorderWindow,
                           double baseLatencyMs, double jitterMs) {
    if (!hub) return 0;
    lumen::vidshare::ChannelSim sim = asHub(hub)->sim();
    sim.dropPermille = dropPermille; sim.reorderWindow = reorderWindow;
    sim.baseLatencyMs = baseLatencyMs; sim.jitterMs = jitterMs;
    return asHub(hub)->setSim(sim) ? 1 : 0;
}
int lumen_vidshare_run_loopback(void* hub, int frames) {
    return (hub && asHub(hub)->runLoopback(frames)) ? 1 : 0;
}
}  // extern "C"

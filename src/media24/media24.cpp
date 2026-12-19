// S20.02 media24 implementation. Demo/virtual only: procedural frames,
// header sniffing; no decoder, no Spout/NDI, no DMX/network output.
#include "lumen/media24/media24.hpp"
#include <iterator>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <random>
#include <set>

namespace lumen::media24 {
namespace {
std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower((unsigned char)c));
    return s;
}
std::string extOf(const std::string& n) {
    auto p = n.find_last_of('.');
    return p == std::string::npos ? "" : lower(n.substr(p + 1));
}
std::string baseOf(const std::string& n) {
    auto p = n.find_last_of("/\\");
    std::string b = p == std::string::npos ? n : n.substr(p + 1);
    auto d = b.find_last_of('.');
    return d == std::string::npos ? b : b.substr(0, d);
}
std::string slug(const std::string& n) {
    std::string s;
    for (char c : lower(n))
        s += (std::isalnum((unsigned char)c) ? c : '-');
    while (!s.empty() && s.front() == '-') s.erase(s.begin());
    while (!s.empty() && s.back() == '-') s.pop_back();
    return s.empty() ? "asset" : s;
}
uint32_t be32(const uint8_t* p) {
    return (uint32_t(p[0]) << 24) | (p[1] << 16) | (p[2] << 8) | p[3];
}
uint32_t le32(const uint8_t* p) {
    return p[0] | (p[1] << 8) | (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
}
uint16_t le16(const uint8_t* p) { return uint16_t(p[0] | (p[1] << 8)); }
bool tagEq(const uint8_t* p, const char* t) { return std::memcmp(p, t, 4) == 0; }

std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if ((unsigned char)c < 0x20) { char b[8]; std::snprintf(b, 8, "\\u%04x", c); o += b; }
        else o += c;
    }
    return o;
}
std::string num(double v) { char b[40]; std::snprintf(b, 40, "%.4g", v); return b; }

// Minimal JSON value/parser for our own persistence format (validated load).
struct JVal {
    enum T { Null, Bool, Num, Str, Arr, Obj } t = Null;
    bool b = false; double n = 0; std::string s;
    std::vector<JVal> a; std::map<std::string, JVal> o;
    const JVal* get(const char* k) const {
        if (t != Obj) return nullptr;
        auto it = o.find(k); return it == o.end() ? nullptr : &it->second;
    }
};
struct Parser {
    const char* p; const char* end; bool ok = true;
    void ws() { while (p < end && std::isspace((unsigned char)*p)) ++p; }
    JVal value(int depth = 0) {
        JVal v; ws();
        if (depth > 32 || p >= end) { ok = false; return v; }
        if (*p == '{') { v.t = JVal::Obj; ++p; ws();
            if (p < end && *p == '}') { ++p; return v; }
            while (ok) { JVal k = value(depth + 1);
                if (k.t != JVal::Str) { ok = false; break; }
                ws(); if (p >= end || *p++ != ':') { ok = false; break; }
                v.o[k.s] = value(depth + 1); ws();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == '}') { ++p; break; }
                ok = false; }
            return v; }
        if (*p == '[') { v.t = JVal::Arr; ++p; ws();
            if (p < end && *p == ']') { ++p; return v; }
            while (ok) { v.a.push_back(value(depth + 1)); ws();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == ']') { ++p; break; }
                ok = false; }
            return v; }
        if (*p == '"') { v.t = JVal::Str; ++p;
            while (p < end && *p != '"') {
                if (*p == '\\' && p + 1 < end) { ++p;
                    v.s += (*p == 'n' ? '\n' : *p == 't' ? '\t' : *p); ++p; }
                else v.s += *p++; }
            if (p >= end) ok = false; else ++p;
            return v; }
        if (std::strncmp(p, "true", 4) == 0 && p + 4 <= end) { v.t = JVal::Bool; v.b = true; p += 4; return v; }
        if (std::strncmp(p, "false", 5) == 0 && p + 5 <= end) { v.t = JVal::Bool; p += 5; return v; }
        if (std::strncmp(p, "null", 4) == 0 && p + 4 <= end) { p += 4; return v; }
        char* e = nullptr; v.n = std::strtod(p, &e);
        if (e == p) { ok = false; return v; }
        v.t = JVal::Num; p = e; return v;
    }
};
}  // namespace

uint64_t fnv1a(const uint8_t* data, size_t n) {
    uint64_t h = 1469598103934665603ull;
    for (size_t i = 0; i < n; ++i) { h ^= data[i]; h *= 1099511628211ull; }
    return h;
}
std::string checksumHex(uint64_t v) {
    char b[20]; std::snprintf(b, 20, "%016llx", (unsigned long long)v); return b;
}
const char* typeName(AssetType t) {
    return t == AssetType::Image ? "image" : t == AssetType::Video ? "video" : "audio-pattern";
}
const char* loopName(LoopMode m) {
    return m == LoopMode::Once ? "once" : m == LoopMode::Loop ? "loop" : "pingpong";
}
const char* patternName(int p) {
    static const char* n[] = {"gradient","plasma","checker","bars",
                              "rings","noise","waveform","hue-cycle"};
    return n[std::clamp(p, 0, 7)];
}
std::string Frame::hexAt(int x, int y) const {
    if (x < 0 || y < 0 || x >= width || y >= height) return "#000000";
    const uint8_t* c = &rgb[(y * width + x) * 3];
    char b[8]; std::snprintf(b, 8, "#%02x%02x%02x", c[0], c[1], c[2]); return b;
}

Frame renderFrame(const Asset& a, double t, int w, int h) {
    w = std::clamp(w, 1, 320); h = std::clamp(h, 1, 180);
    if (a.type == AssetType::Image) t = 0;
    Frame f; f.width = w; f.height = h; f.rgb.resize(size_t(w) * h * 3);
    auto hsv = [](double hue, double s, double v, uint8_t* c) {
        hue = std::fmod(std::fmod(hue, 1.0) + 1.0, 1.0) * 6;
        int i = int(hue); double fr = hue - i;
        double p = v * (1 - s), q = v * (1 - s * fr), u = v * (1 - s * (1 - fr));
        double r, g, b;
        switch (i % 6) { case 0: r=v;g=u;b=p;break; case 1: r=q;g=v;b=p;break;
            case 2: r=p;g=v;b=u;break; case 3: r=p;g=q;b=v;break;
            case 4: r=u;g=p;b=v;break; default: r=v;g=p;b=q; }
        c[0] = uint8_t(r * 255); c[1] = uint8_t(g * 255); c[2] = uint8_t(b * 255);
    };
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        double u = w > 1 ? double(x) / (w - 1) : 0, v = h > 1 ? double(y) / (h - 1) : 0;
        uint8_t* c = &f.rgb[(y * w + x) * 3];
        switch (std::clamp(a.pattern, 0, 7)) {
            case 0: hsv(u * 0.75 + t * 0.03, 0.85, 0.25 + 0.75 * (1 - v), c); break;
            case 1: { double s = std::sin(u * 9 + t * 1.7) + std::sin(v * 7 - t * 1.3)
                               + std::sin((u + v) * 6 + t);
                      hsv(0.62 + s * 0.09, 0.9, 0.45 + s * 0.16, c); break; }
            case 2: { int cx = int(u * 8 + t * 0.8), cy = int(v * 4.5);
                      bool on = (cx + cy) % 2 == 0;
                      hsv(on ? 0.72 : 0.52, 0.8, on ? 0.95 : 0.22, c); break; }
            case 3: { static const double hues[] = {0,.08,.16,.33,.55,.72,.85};
                      int i = std::min(6, int(u * 7));
                      hsv(hues[i], 0.9, 0.9 - v * 0.45, c); break; }
            case 4: { double d = std::hypot(u - .5, (v - .5) * 16.0 / 9.0);
                      double s = 0.5 + 0.5 * std::sin(d * 42 - t * 4);
                      hsv(0.55 + d * 0.5, 0.9, 0.15 + s * 0.85, c); break; }
            case 5: { uint32_t seed = uint32_t(x * 374761393u + y * 668265263u
                               + int(t * 8) * 2246822519u);
                      seed = (seed ^ (seed >> 13)) * 1274126177u;
                      uint8_t g = uint8_t(seed >> 24);
                      c[0] = g; c[1] = uint8_t(g * 0.75); c[2] = 255 - g; break; }
            case 6: { double wave = 0.5 + 0.32 * std::sin(u * 18 + t * 6)
                                   * std::sin(u * 3.1 - t * 2.2);
                      double d = std::abs(v - wave);
                      hsv(0.52, 0.9, d < 0.035 ? 1.0 : std::max(0.05, 0.4 - d), c);
                      break; }
            default: hsv(t * 0.06 + u * 0.12, 0.85, 0.35 + 0.6 * (1 - v), c);
        }
    }
    return f;
}
Frame thumbnail(const Asset& a, int maxW, int maxH) {
    Frame src = renderFrame(a, 1.25, 48, 27);
    int w = std::clamp(maxW, 1, 48), h = std::clamp(maxH, 1, 27);
    Frame f; f.width = w; f.height = h; f.rgb.assign(size_t(w) * h * 3, 0);
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        int x0 = x * 48 / w, x1 = std::max(x0 + 1, (x + 1) * 48 / w);
        int y0 = y * 27 / h, y1 = std::max(y0 + 1, (y + 1) * 27 / h);
        int sum[3] = {0,0,0}, n = 0;
        for (int yy = y0; yy < y1; ++yy) for (int xx = x0; xx < x1; ++xx) {
            const uint8_t* c = &src.rgb[(yy * 48 + xx) * 3];
            sum[0] += c[0]; sum[1] += c[1]; sum[2] += c[2]; ++n; }
        uint8_t* c = &f.rgb[(y * w + x) * 3];
        for (int k = 0; k < 3; ++k) c[k] = uint8_t(sum[k] / std::max(1, n));
    }
    return f;
}
Frame blendFrames(const Frame& a, const Frame& b, double alpha) {
    if (a.width != b.width || a.height != b.height || a.rgb.empty()) return b;
    alpha = std::clamp(alpha, 0.0, 1.0);
    Frame f = a;
    for (size_t i = 0; i < f.rgb.size(); ++i)
        f.rgb[i] = uint8_t(std::lround(a.rgb[i] * (1 - alpha) + b.rgb[i] * alpha));
    return f;
}

ImportResult validateImport(const std::string& filename,
                            const std::vector<uint8_t>& bytes, uint64_t maxBytes) {
    ImportResult r;
    auto bad = [&](const std::string& e) { r.error = e; return r; };
    if (bytes.empty()) return bad("file vuoto");
    if (bytes.size() > maxBytes) return bad("file troppo grande (limite demo)");
    std::string ext = extOf(filename);
    Asset a; a.name = baseOf(filename); a.id = slug(a.name);
    a.sizeBytes = bytes.size(); a.checksum = fnv1a(bytes.data(), bytes.size());
    const uint8_t* d = bytes.data(); size_t n = bytes.size();
    if (ext == "png") {
        static const uint8_t magic[] = {137,80,78,71,13,10,26,10};
        if (n < 33 || std::memcmp(d, magic, 8) || !tagEq(d + 12, "IHDR"))
            return bad("PNG corrotto: firma/IHDR mancanti");
        a.width = int(be32(d + 16)); a.height = int(be32(d + 20));
        if (a.width <= 0 || a.height <= 0 || a.width > 16384 || a.height > 16384)
            return bad("PNG: dimensioni non valide");
        a.type = AssetType::Image; a.durationSec = 5; a.pattern = 0; a.source = "import:png";
    } else if (ext == "jpg" || ext == "jpeg") {
        if (n < 4 || d[0] != 0xFF || d[1] != 0xD8) return bad("JPEG corrotto: SOI mancante");
        size_t i = 2; bool found = false;
        while (i + 9 < n) {
            if (d[i] != 0xFF) return bad("JPEG corrotto: marker atteso");
            uint8_t m = d[i + 1];
            if (m == 0xC0 || m == 0xC2) {
                a.height = (d[i + 5] << 8) | d[i + 6];
                a.width = (d[i + 7] << 8) | d[i + 8]; found = true; break; }
            size_t len = (d[i + 2] << 8) | d[i + 3];
            if (len < 2 || i + 2 + len > n) return bad("JPEG corrotto: segmento troncato");
            i += 2 + len;
        }
        if (!found || a.width <= 0 || a.height <= 0) return bad("JPEG: SOF/dimensioni mancanti");
        a.type = AssetType::Image; a.durationSec = 5; a.pattern = 7; a.source = "import:jpeg";
    } else if (ext == "wav") {
        if (n < 44 || !tagEq(d, "RIFF") || !tagEq(d + 8, "WAVE"))
            return bad("WAV corrotto: RIFF/WAVE mancanti");
        uint32_t rate = 0, dataBytes = 0; uint16_t ch = 0, bits = 0; bool fmt = false;
        for (size_t i = 12; i + 8 <= n;) {
            uint32_t len = le32(d + i + 4);
            if (i + 8 + len > n) return bad("WAV corrotto: chunk troncato");
            if (tagEq(d + i, "fmt ") && len >= 16) {
                fmt = true; ch = le16(d + i + 10); rate = le32(d + i + 12);
                bits = le16(d + i + 22);
            } else if (tagEq(d + i, "data")) dataBytes = len;
            i += 8 + len + (len & 1);
        }
        if (!fmt || !rate || !ch || !bits || !dataBytes)
            return bad("WAV: fmt/data non validi");
        a.durationSec = double(dataBytes) / (rate * ch * (bits / 8.0));
        if (a.durationSec <= 0 || a.durationSec > 86400) return bad("WAV: durata non valida");
        a.type = AssetType::AudioPattern; a.width = 0; a.height = 0;
        a.pattern = 6; a.source = "import:wav";
    } else if (ext == "mp4" || ext == "m4v") {
        if (n < 16 || !tagEq(d + 4, "ftyp")) return bad("MP4 corrotto: ftyp mancante");
        bool moov = false; double dur = 0; int w = 0, h = 0;
        std::function<void(size_t, size_t, int)> walk = [&](size_t s, size_t e, int depth) {
            for (size_t i = s; i + 8 <= e && depth < 4;) {
                uint64_t len = be32(d + i); size_t hdr = 8;
                if (len == 1 && i + 16 <= e) { len = (uint64_t(be32(d+i+8)) << 32) | be32(d+i+12); hdr = 16; }
                if (len < hdr || i + len > e) { moov = false; return; }
                if (tagEq(d + i + 4, "moov")) { moov = true; walk(i + hdr, i + size_t(len), depth + 1); }
                else if (tagEq(d + i + 4, "trak") || tagEq(d + i + 4, "mdia"))
                    walk(i + hdr, i + size_t(len), depth + 1);
                else if (tagEq(d + i + 4, "mvhd") && len >= hdr + 20 && d[i + hdr] == 0) {
                    uint32_t scale = be32(d + i + hdr + 12), units = be32(d + i + hdr + 16);
                    if (scale) dur = double(units) / scale;
                } else if (tagEq(d + i + 4, "tkhd") && len >= hdr + 8) {
                    w = int(be32(d + i + size_t(len) - 8) >> 16);
                    h = int(be32(d + i + size_t(len) - 4) >> 16);
                }
                i += size_t(len);
            }
        };
        walk(0, n, 0);
        if (!moov) return bad("MP4 corrotto: moov mancante/box troncati");
        a.durationSec = dur > 0 ? dur : 10.0;
        a.width = w > 0 ? w : 1920; a.height = h > 0 ? h : 1080;
        a.type = AssetType::Video; a.pattern = 1; a.source = "import:mp4";
    } else return bad("estensione non supportata (png/jpg/wav/mp4)");
    r.ok = true; r.asset = a; return r;
}

// ---- engine -------------------------------------------------------------
MediaEngine MediaEngine::demo() {
    MediaEngine e;
    struct D { const char* id, *name; AssetType t; int pat; double dur;
               std::vector<std::string> tags; };
    for (auto& d : std::vector<D>{
            {"aurora-gradient","Aurora Gradient",AssetType::Video,0,12,{"loop","intro"}},
            {"plasma-waves","Plasma Waves",AssetType::Video,1,16,{"loop","ambient"}},
            {"checker-run","Checker Run",AssetType::Video,2,8,{"test","loop"}},
            {"smpte-bars","Colour Bars",AssetType::Image,3,5,{"test","still"}},
            {"pulse-rings","Pulse Rings",AssetType::Video,4,10,{"loop","drop"}},
            {"static-noise","Static Noise",AssetType::Video,5,6,{"texture"}},
            {"wave-scope","Wave Scope",AssetType::AudioPattern,6,14,{"audio","scope"}},
            {"hue-wash","Hue Wash",AssetType::Image,7,5,{"still","wash"}}}) {
        Asset a; a.id = d.id; a.name = d.name; a.type = d.t; a.pattern = d.pat;
        a.durationSec = d.dur; a.tags = d.tags; a.source = "demo";
        if (a.type == AssetType::AudioPattern) { a.width = 0; a.height = 0; }
        std::string desc = a.id + patternName(a.pattern) + std::to_string(a.durationSec);
        a.checksum = fnv1a((const uint8_t*)desc.data(), desc.size());
        a.sizeBytes = 0; e.assets_.push_back(a);
    }
    e.playlist_ = {"aurora-gradient","plasma-waves","pulse-rings","wave-scope","checker-run"};
    e.cues_ = {{1,{"aurora-gradient",1.0}},{2,{"pulse-rings",0.5}},
               {3,{"wave-scope",1.5}},{4,{"smpte-bars",0.0}}};
    e.rebuildOrder();
    e.playPlaylistAt(0, 0.0);
    e.pos_ = 2.4;  // lively preview frame for screenshots
    return e;
}
const Asset* MediaEngine::find(const std::string& id) const {
    for (auto& a : assets_) if (a.id == id) return &a;
    return nullptr;
}
std::vector<const Asset*> MediaEngine::search(const std::string& text,
                                              const std::string& tag) const {
    std::vector<const Asset*> out; std::string q = lower(text);
    for (auto& a : assets_) {
        bool tagOk = tag.empty() ||
            std::find(a.tags.begin(), a.tags.end(), tag) != a.tags.end();
        if (tagOk && (q.empty() || lower(a.name).find(q) != std::string::npos ||
                      lower(a.id).find(q) != std::string::npos))
            out.push_back(&a);
    }
    return out;
}
bool MediaEngine::addAsset(Asset a) {
    if (a.id.empty() || a.name.empty()) return fail("asset senza id/nome");
    if (find(a.id)) return fail("id duplicato: " + a.id);
    if (a.durationSec <= 0 || a.durationSec > 86400) return fail("durata non valida");
    if (a.type != AssetType::AudioPattern && (a.width <= 0 || a.height <= 0))
        return fail("risoluzione non valida");
    a.pattern = std::clamp(a.pattern, 0, 7);
    assets_.push_back(std::move(a)); error_.clear(); return true;
}
bool MediaEngine::importBytes(const std::string& filename,
                              const std::vector<uint8_t>& bytes,
                              const std::vector<std::string>& tags, uint64_t maxBytes) {
    auto r = validateImport(filename, bytes, maxBytes);
    if (!r.ok) return fail(r.error);
    for (auto& a : assets_)
        if (a.checksum == r.asset.checksum && a.source == r.asset.source)
            return fail("contenuto già in libreria (checksum duplicato)");
    std::string base = r.asset.id; int k = 2;
    while (find(r.asset.id)) r.asset.id = base + "-" + std::to_string(k++);
    r.asset.tags = tags;
    return addAsset(r.asset);
}
bool MediaEngine::removeAsset(const std::string& id) {
    auto it = std::find_if(assets_.begin(), assets_.end(),
                           [&](const Asset& a) { return a.id == id; });
    if (it == assets_.end()) return fail("asset sconosciuto: " + id);
    assets_.erase(it);
    playlist_.erase(std::remove(playlist_.begin(), playlist_.end(), id), playlist_.end());
    for (auto c = cues_.begin(); c != cues_.end();)
        c = c->second.assetId == id ? cues_.erase(c) : std::next(c);
    if (current_ == id) { current_.clear(); transport_ = Transport::Stopped; pos_ = 0; }
    rebuildOrder(); return true;
}
bool MediaEngine::enqueue(const std::string& id) {
    if (!find(id)) return fail("asset sconosciuto: " + id);
    playlist_.push_back(id); rebuildOrder(); return true;
}
bool MediaEngine::removeFromPlaylist(int i) {
    if (i < 0 || i >= int(playlist_.size())) return fail("indice playlist non valido");
    playlist_.erase(playlist_.begin() + i);
    if (plIndex_ > i) --plIndex_;
    rebuildOrder(); return true;
}
bool MediaEngine::moveInPlaylist(int from, int to) {
    int n = int(playlist_.size());
    if (from < 0 || to < 0 || from >= n || to >= n) return fail("spostamento non valido");
    auto id = playlist_[from];
    playlist_.erase(playlist_.begin() + from);
    playlist_.insert(playlist_.begin() + to, id);
    rebuildOrder(); return true;
}
void MediaEngine::clearPlaylist() { playlist_.clear(); plIndex_ = -1; rebuildOrder(); }
void MediaEngine::rebuildOrder() {
    order_.resize(playlist_.size());
    for (size_t i = 0; i < order_.size(); ++i) order_[i] = int(i);
    if (shuffle_ && order_.size() > 1) {
        std::mt19937 rng(shuffleSeed_);
        std::shuffle(order_.begin(), order_.end(), rng);
    }
}
void MediaEngine::setShuffle(bool on, uint32_t seed) {
    shuffle_ = on; shuffleSeed_ = seed; rebuildOrder();
}
std::vector<int> MediaEngine::playOrder() const { return order_; }

bool MediaEngine::playAsset(const std::string& id, double xf) {
    if (!find(id)) return fail("asset sconosciuto: " + id);
    if (xf < 0 || xf > 30) return fail("crossfade non valido");
    previous_ = current_; prevPos_ = pos_;
    current_ = id; pos_ = 0; direction_ = 1;
    xfTotal_ = previous_.empty() || previous_ == id ? 0 : xf; xfElapsed_ = 0;
    transport_ = Transport::Playing; error_.clear(); return true;
}
bool MediaEngine::playPlaylistAt(int index, double xf) {
    if (index < 0 || index >= int(playlist_.size()))
        return fail("indice playlist non valido");
    plIndex_ = index;
    return playAsset(playlist_[index], xf);
}
void MediaEngine::play() { if (!current_.empty()) transport_ = Transport::Playing; }
void MediaEngine::pause() { if (transport_ == Transport::Playing) transport_ = Transport::Paused; }
void MediaEngine::stop() { transport_ = Transport::Stopped; pos_ = 0; xfTotal_ = 0; }
bool MediaEngine::seek(double sec) {
    const Asset* a = find(current_);
    if (!a) return fail("nessuna clip corrente");
    pos_ = std::clamp(sec, 0.0, a->durationSec); return true;
}
bool MediaEngine::setSpeed(double s) {
    if (s < 0.1 || s > 4) return fail("velocità fuori range 0.1–4×");
    speed_ = s; return true;
}
double MediaEngine::crossfadeAlpha() const {
    return xfTotal_ <= 0 ? 1.0 : std::clamp(xfElapsed_ / xfTotal_, 0.0, 1.0);
}
void MediaEngine::onClipEnded() {
    if (repeat_ == RepeatMode::One) { pos_ = 0; return; }
    if (!playlist_.empty() && plIndex_ >= 0) {
        // advance in play order
        int cur = 0;
        for (size_t i = 0; i < order_.size(); ++i)
            if (order_[i] == plIndex_) cur = int(i);
        if (cur + 1 < int(order_.size())) { playPlaylistAt(order_[cur + 1], 0.5); return; }
        if (repeat_ == RepeatMode::All) { playPlaylistAt(order_[0], 0.5); return; }
    }
    transport_ = Transport::Stopped;
    if (const Asset* a = find(current_)) pos_ = a->durationSec;
}
void MediaEngine::tick(double dt) {
    if (transport_ != Transport::Playing || dt <= 0) return;
    const Asset* a = find(current_);
    if (!a) return;
    if (xfTotal_ > 0) { xfElapsed_ += dt; prevPos_ += dt * speed_; }
    pos_ += dt * speed_ * direction_;
    double dur = a->durationSec;
    if (loop_ == LoopMode::PingPong) {
        if (pos_ >= dur) { pos_ = std::max(0.0, 2 * dur - pos_); direction_ = -1; }
        if (pos_ <= 0 && direction_ < 0) { pos_ = -pos_; direction_ = 1; }
    } else if (pos_ >= dur) {
        if (loop_ == LoopMode::Loop && repeat_ != RepeatMode::One &&
            playlist_.empty()) pos_ = std::fmod(pos_, dur);
        else if (loop_ == LoopMode::Loop && plIndex_ < 0) pos_ = std::fmod(pos_, dur);
        else onClipEnded();
    }
}
bool MediaEngine::next(double xf) {
    if (playlist_.empty()) return fail("playlist vuota");
    int cur = 0;
    for (size_t i = 0; i < order_.size(); ++i)
        if (order_[i] == plIndex_) cur = int(i);
    if (cur + 1 >= int(order_.size())) {
        if (repeat_ != RepeatMode::All) return fail("fine playlist");
        cur = -1;
    }
    return playPlaylistAt(order_[cur + 1], xf);
}
bool MediaEngine::previous(double xf) {
    if (playlist_.empty()) return fail("playlist vuota");
    int cur = 0;
    for (size_t i = 0; i < order_.size(); ++i)
        if (order_[i] == plIndex_) cur = int(i);
    if (cur <= 0) {
        if (repeat_ != RepeatMode::All) return fail("inizio playlist");
        cur = int(order_.size());
    }
    return playPlaylistAt(order_[cur - 1], xf);
}
Frame MediaEngine::currentFrame(int w, int h) const {
    const Asset* cur = find(current_);
    if (!cur) { Frame f; f.width = w; f.height = h; f.rgb.assign(size_t(w)*h*3, 16); return f; }
    Frame f = renderFrame(*cur, pos_, w, h);
    const Asset* prev = find(previous_);
    if (prev && xfTotal_ > 0 && crossfadeAlpha() < 1)
        f = blendFrames(renderFrame(*prev, prevPos_, w, h), f, crossfadeAlpha());
    return f;
}
bool MediaEngine::setCueRecall(int cue, const std::string& id, double xf) {
    if (cue < 0 || cue > 9999) return fail("numero cue non valido");
    if (!find(id)) return fail("asset sconosciuto: " + id);
    if (xf < 0 || xf > 30) return fail("crossfade non valido");
    cues_[cue] = {id, xf}; return true;
}
bool MediaEngine::recallCue(int cue) {
    auto it = cues_.find(cue);
    if (it == cues_.end()) return fail("nessun recall per cue " + std::to_string(cue));
    auto pit = std::find(playlist_.begin(), playlist_.end(), it->second.assetId);
    plIndex_ = pit == playlist_.end() ? -1 : int(pit - playlist_.begin());
    return playAsset(it->second.assetId, it->second.crossfadeSec);
}

std::string MediaEngine::saveJson() const {
    std::string s = "{\"version\":1,\"assets\":[";
    bool first = true;
    for (auto& a : assets_) {
        if (!first) s += ",";
        first = false;
        s += "{\"id\":\"" + esc(a.id) + "\",\"name\":\"" + esc(a.name) +
             "\",\"type\":\"" + typeName(a.type) + "\",\"pattern\":" +
             std::to_string(a.pattern) + ",\"duration\":" + num(a.durationSec) +
             ",\"width\":" + std::to_string(a.width) + ",\"height\":" +
             std::to_string(a.height) + ",\"checksum\":\"" + checksumHex(a.checksum) +
             "\",\"size\":" + std::to_string(a.sizeBytes) + ",\"source\":\"" +
             esc(a.source) + "\",\"tags\":[";
        bool ft = true;
        for (auto& t : a.tags) { if (!ft) s += ","; ft = false; s += "\"" + esc(t) + "\""; }
        s += "]}";
    }
    s += "],\"playlist\":[";
    first = true;
    for (auto& id : playlist_) { if (!first) s += ",";
        first = false; s += "\"" + esc(id) + "\""; }
    s += "],\"cues\":[";
    first = true;
    for (auto& [cue, r] : cues_) {
        if (!first) s += ",";
        first = false;
        s += "{\"cue\":" + std::to_string(cue) + ",\"asset\":\"" + esc(r.assetId) +
             "\",\"xf\":" + num(r.crossfadeSec) + "}";
    }
    s += "],\"repeat\":" + std::to_string(int(repeat_)) +
         ",\"shuffle\":" + (shuffle_ ? "true" : "false") +
         ",\"shuffleSeed\":" + std::to_string(shuffleSeed_) + "}";
    return s;
}
bool MediaEngine::loadJson(const std::string& json) {
    Parser p{json.data(), json.data() + json.size()};
    JVal root = p.value(); p.ws();
    if (!p.ok || p.p != p.end || root.t != JVal::Obj)
        return fail("JSON non valido");
    const JVal* ver = root.get("version");
    if (!ver || ver->t != JVal::Num || ver->n != 1) return fail("versione non supportata");
    const JVal* arr = root.get("assets");
    if (!arr || arr->t != JVal::Arr || arr->a.empty() || arr->a.size() > 10000)
        return fail("assets mancanti/non validi");
    MediaEngine tmp; std::set<std::string> ids;
    for (auto& ja : arr->a) {
        auto gs = [&](const char* k) -> std::string {
            const JVal* v = ja.get(k);
            return v && v->t == JVal::Str ? v->s : std::string("\x01"); };
        auto gn = [&](const char* k, double dflt) {
            const JVal* v = ja.get(k);
            return v && v->t == JVal::Num ? v->n : dflt; };
        Asset a; a.id = gs("id"); a.name = gs("name");
        std::string ty = gs("type");
        if (ty == "image") a.type = AssetType::Image;
        else if (ty == "video") a.type = AssetType::Video;
        else if (ty == "audio-pattern") a.type = AssetType::AudioPattern;
        else return fail("tipo asset non valido: " + ty);
        a.pattern = int(gn("pattern", -1));
        if (a.pattern < 0 || a.pattern > 7) return fail("pattern non valido");
        a.durationSec = gn("duration", 0);
        a.width = int(gn("width", 0)); a.height = int(gn("height", 0));
        a.sizeBytes = uint64_t(gn("size", 0));
        a.source = gs("source");
        std::string cs = gs("checksum");
        if (cs.size() != 16) return fail("checksum non valido");
        char* e = nullptr; a.checksum = std::strtoull(cs.c_str(), &e, 16);
        if (!e || *e) return fail("checksum non valido");
        if (const JVal* tags = ja.get("tags"); tags && tags->t == JVal::Arr)
            for (auto& t : tags->a) if (t.t == JVal::Str) a.tags.push_back(t.s);
        if (!ids.insert(a.id).second) return fail("id duplicato: " + a.id);
        if (!tmp.addAsset(a)) return fail(tmp.error_);
    }
    if (const JVal* pl = root.get("playlist")) {
        if (pl->t != JVal::Arr) return fail("playlist non valida");
        for (auto& id : pl->a) {
            if (id.t != JVal::Str || !tmp.find(id.s))
                return fail("playlist: asset sconosciuto");
            tmp.playlist_.push_back(id.s);
        }
    }
    if (const JVal* cu = root.get("cues")) {
        if (cu->t != JVal::Arr) return fail("cues non validi");
        for (auto& jc : cu->a) {
            const JVal* cue = jc.get("cue"); const JVal* as = jc.get("asset");
            const JVal* xf = jc.get("xf");
            if (!cue || cue->t != JVal::Num || !as || as->t != JVal::Str)
                return fail("cue recall non valido");
            if (!tmp.setCueRecall(int(cue->n), as->s,
                                  xf && xf->t == JVal::Num ? xf->n : 1.0))
                return fail(tmp.error_);
        }
    }
    if (const JVal* r = root.get("repeat"); r && r->t == JVal::Num)
        tmp.repeat_ = RepeatMode(std::clamp(int(r->n), 0, 2));
    if (const JVal* sh = root.get("shuffle"); sh && sh->t == JVal::Bool)
        tmp.shuffle_ = sh->b;
    if (const JVal* sd = root.get("shuffleSeed"); sd && sd->t == JVal::Num)
        tmp.shuffleSeed_ = uint32_t(sd->n);
    tmp.rebuildOrder();
    if (!tmp.playlist_.empty()) tmp.playPlaylistAt(0, 0);
    *this = std::move(tmp); error_.clear(); return true;
}
std::string MediaEngine::stateJson() const {
    std::string s = "{\"assets\":[";
    bool first = true;
    for (auto& a : assets_) {
        if (!first) s += ",";
        first = false;
        Frame th = thumbnail(a);
        s += "{\"id\":\"" + esc(a.id) + "\",\"name\":\"" + esc(a.name) +
             "\",\"type\":\"" + typeName(a.type) + "\",\"pattern\":\"" +
             patternName(a.pattern) + "\",\"duration\":" + num(a.durationSec) +
             ",\"width\":" + std::to_string(a.width) + ",\"height\":" +
             std::to_string(a.height) + ",\"checksum\":\"" +
             checksumHex(a.checksum).substr(0, 8) + "\",\"source\":\"" +
             esc(a.source) + "\",\"tags\":[";
        bool ft = true;
        for (auto& t : a.tags) { if (!ft) s += ","; ft = false; s += "\"" + esc(t) + "\""; }
        s += "],\"thumbW\":" + std::to_string(th.width) + ",\"thumb\":[";
        for (int y = 0; y < th.height; ++y) for (int x = 0; x < th.width; ++x) {
            if (x || y) s += ",";
            s += "\"" + th.hexAt(x, y) + "\"";
        }
        s += "]}";
    }
    s += "],\"playlist\":[";
    first = true;
    for (auto& id : playlist_) { if (!first) s += ",";
        first = false; s += "\"" + esc(id) + "\""; }
    s += "],\"playOrder\":[";
    first = true;
    for (int i : order_) { if (!first) s += ",";
        first = false; s += std::to_string(i); }
    const Asset* cur = find(current_);
    Frame fr = currentFrame();
    s += "],\"playlistIndex\":" + std::to_string(plIndex_) +
         ",\"current\":\"" + esc(current_) + "\",\"currentName\":\"" +
         esc(cur ? cur->name : "") + "\",\"transport\":\"" +
         (transport_ == Transport::Playing ? "playing" :
          transport_ == Transport::Paused ? "paused" : "stopped") +
         "\",\"position\":" + num(pos_) + ",\"duration\":" +
         num(cur ? cur->durationSec : 0) + ",\"speed\":" + num(speed_) +
         ",\"loop\":\"" + loopName(loop_) + "\",\"repeat\":" +
         std::to_string(int(repeat_)) + ",\"shuffle\":" +
         (shuffle_ ? "true" : "false") + ",\"crossfade\":" +
         num(crossfadeAlpha()) + ",\"frameW\":" + std::to_string(fr.width) +
         ",\"frame\":[";
    for (int y = 0; y < fr.height; ++y) for (int x = 0; x < fr.width; ++x) {
        if (x || y) s += ",";
        s += "\"" + fr.hexAt(x, y) + "\"";
    }
    s += "],\"cues\":[";
    first = true;
    for (auto& [cue, r] : cues_) {
        if (!first) s += ",";
        first = false;
        s += "{\"cue\":" + std::to_string(cue) + ",\"asset\":\"" + esc(r.assetId) +
             "\",\"xf\":" + num(r.crossfadeSec) + "}";
    }
    s += "],\"error\":\"" + esc(error_) + "\"}";
    return s;
}
}  // namespace lumen::media24

using namespace lumen::media24;
namespace {
struct Holder { MediaEngine e; std::string buf, err, saved; };
Holder* H(void* p) { return static_cast<Holder*>(p); }
}
extern "C" {
void* lumen_media24_create_demo() { return new Holder{MediaEngine::demo(), "", "", ""}; }
void lumen_media24_destroy(void* p) { delete H(p); }
const char* lumen_media24_state_json(void* p) {
    if (!p) return "{}";
    H(p)->buf = H(p)->e.stateJson(); return H(p)->buf.c_str();
}
const char* lumen_media24_last_error(void* p) {
    if (!p) return "";
    H(p)->err = H(p)->e.lastError(); return H(p)->err.c_str();
}
const char* lumen_media24_save(void* p) {
    if (!p) return "";
    H(p)->saved = H(p)->e.saveJson(); return H(p)->saved.c_str();
}
int lumen_media24_load(void* p, const char* j) { return p && j && H(p)->e.loadJson(j); }
int lumen_media24_play_asset(void* p, const char* id, double xf) {
    return p && id && H(p)->e.playAsset(id, xf);
}
int lumen_media24_play_playlist(void* p, int i) { return p && H(p)->e.playPlaylistAt(i); }
int lumen_media24_transport(void* p, int a) {
    if (!p) return 0;
    if (a == 0) H(p)->e.stop(); else if (a == 1) H(p)->e.play(); else H(p)->e.pause();
    return 1;
}
int lumen_media24_seek(void* p, double s) { return p && H(p)->e.seek(s); }
int lumen_media24_set_speed(void* p, double s) { return p && H(p)->e.setSpeed(s); }
int lumen_media24_set_loop(void* p, int m) {
    if (!p || m < 0 || m > 2) return 0;
    H(p)->e.setLoop(LoopMode(m)); return 1;
}
int lumen_media24_next(void* p) { return p && H(p)->e.next(); }
int lumen_media24_previous(void* p) { return p && H(p)->e.previous(); }
int lumen_media24_enqueue(void* p, const char* id) {
    return p && id && H(p)->e.enqueue(id);
}
int lumen_media24_remove_playlist(void* p, int i) {
    return p && H(p)->e.removeFromPlaylist(i);
}
int lumen_media24_set_shuffle(void* p, int on, int seed) {
    if (!p) return 0;
    H(p)->e.setShuffle(on != 0, uint32_t(seed)); return 1;
}
int lumen_media24_set_repeat(void* p, int m) {
    if (!p || m < 0 || m > 2) return 0;
    H(p)->e.setRepeat(RepeatMode(m)); return 1;
}
int lumen_media24_recall_cue(void* p, int cue) { return p && H(p)->e.recallCue(cue); }
int lumen_media24_import_bytes(void* p, const char* name,
                               const unsigned char* data, int len) {
    if (!p || !name || !data || len <= 0) return 0;
    return H(p)->e.importBytes(name, std::vector<uint8_t>(data, data + len),
                               {"imported"});
}
void lumen_media24_tick(void* p, double dt) { if (p) H(p)->e.tick(dt); }
}

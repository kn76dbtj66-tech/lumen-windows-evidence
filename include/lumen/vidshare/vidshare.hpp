// vidshare — S20.03 video sharing in/out (open-protocol-style model).
//
// Generic sender/receiver model inspired by open video-sharing concepts
// (stream announcement/discovery, format negotiation, packetized frames,
// jitter buffering) WITHOUT any proprietary SDK: no Spout, no NDI, no
// sockets, no network transmission, no DMX output. Everything here is an
// in-memory loopback simulation, clearly labelled demo/virtual. A real
// transport (shared memory / network) is future work behind this model.
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace lumen::vidshare {

enum class PixelFormat : int { Rgb24 = 0, Rgba32 = 1, Bgra32 = 2,
                               Yuv422 = 3, Gray8 = 4 };
int bytesPerPixel(PixelFormat f);
bool formatHasAlpha(PixelFormat f);
const char* formatName(PixelFormat f);
bool formatFromName(const std::string& name, PixelFormat& out);

struct Format {
    int width = 1280, height = 720;
    double fps = 50.0;
    PixelFormat pixel = PixelFormat::Rgba32;
    bool alpha = true;            // alpha channel requested/carried
    bool alphaRequired = false;   // negotiation must fail without alpha
    std::size_t frameBytes() const;
    double rawMbps() const;       // payload only, no packet overhead
    bool valid(std::string* why = nullptr) const;
};

struct StreamDesc {
    int id = 0;
    std::string name;             // announced stream name (discovery)
    std::string sender;           // announcing sender label (in-memory)
    Format format;
    std::int64_t announcedMs = 0;
    std::int64_t ttlMs = 30000;   // discovery lease; browse() prunes expired
};

// In-memory discovery registry: announce / browse / withdraw with TTL lease.
class Registry {
public:
    static constexpr std::size_t kMaxStreams = 16;
    // Returns stream id (>0) or 0 with lastError set. Duplicate live names
    // and invalid formats are rejected.
    int announce(const std::string& name, const std::string& sender,
                 const Format& format, std::int64_t nowMs,
                 std::int64_t ttlMs = 30000);
    bool withdraw(int id);
    bool heartbeat(int id, std::int64_t nowMs);  // renew lease
    std::vector<StreamDesc> browse(std::int64_t nowMs);  // prunes expired
    const StreamDesc* find(int id) const;
    std::size_t size() const { return streams_.size(); }
    const std::string& lastError() const { return error_; }
    void clear() { streams_.clear(); }
    // Persistence helpers (used by Hub JSON).
    void restore(std::vector<StreamDesc> streams, int nextId) {
        streams_ = std::move(streams); nextId_ = nextId;
    }
    int nextId() const { return nextId_; }
    const std::vector<StreamDesc>& all() const { return streams_; }

private:
    std::vector<StreamDesc> streams_;
    int nextId_ = 1;
    std::string error_;
};

struct ReceiverCaps {
    int maxWidth = 1920, maxHeight = 1080;
    double maxFps = 60.0;
    std::vector<PixelFormat> formats{PixelFormat::Rgb24, PixelFormat::Rgba32,
                                     PixelFormat::Bgra32, PixelFormat::Yuv422,
                                     PixelFormat::Gray8};
    bool alphaSupport = true;
    double maxMbps = 4000.0;      // negotiated stream must fit this budget
    bool supports(PixelFormat f) const;
};

struct Negotiation {
    bool accepted = false;
    Format format;                // agreed format when accepted
    std::vector<std::string> notes;   // adaptations applied / rejection why
    double estMbps = 0.0;         // incl. packet overhead estimate
};

// Offer/caps negotiation: downscale (even dims, aspect kept), fps clamp,
// pixel-format conversion to a supported format, alpha drop-or-reject,
// bandwidth budget check. Rejection carries human-readable reasons.
Negotiation negotiate(const Format& offer, const ReceiverCaps& caps,
                      int mtuPayload = 1400);

std::uint32_t crc32(const std::uint8_t* data, std::size_t n);
inline std::uint32_t crc32(const std::vector<std::uint8_t>& v) {
    return crc32(v.data(), v.size());
}

struct Packet {
    int streamId = 0;
    std::uint64_t frameSeq = 0;
    int chunkIndex = 0, chunkCount = 0;
    std::int64_t timestampUs = 0;  // presentation timestamp (sender clock)
    bool keyframe = false;
    std::uint32_t frameCrc = 0;    // crc32 of the whole source frame
    std::vector<std::uint8_t> payload;
    std::uint32_t crc = 0;         // crc32 of this payload chunk
};
constexpr int kPacketHeaderBytes = 32;  // modelled wire header overhead

// Split one frame into MTU-sized chunks (sequence/timestamp/keyframe set).
std::vector<Packet> packetize(int streamId, std::uint64_t frameSeq,
                              std::int64_t timestampUs, bool keyframe,
                              const std::vector<std::uint8_t>& frame,
                              int mtuPayload = 1400);

// Bandwidth estimate incl. per-packet header overhead (Mbps).
double estimateMbps(const Format& f, int mtuPayload = 1400);

// Receiver-side reassembly: tolerates out-of-order + duplicate chunks,
// verifies chunk CRCs, reports completed frames with whole-frame CRC check.
class Reassembler {
public:
    struct Completed {
        std::uint64_t frameSeq = 0;
        std::int64_t timestampUs = 0;
        bool keyframe = false;
        std::vector<std::uint8_t> frame;
        bool crcOk = false;
    };
    // Returns true when this packet completed a frame (see takeCompleted).
    bool add(const Packet& p);
    bool hasCompleted() const { return !done_.empty(); }
    Completed takeCompleted();
    std::size_t pendingFrames() const { return partial_.size(); }
    // Chunk indices still missing for a partial frame (for NACK/retransmit
    // modelling); empty when the frame is unknown or already complete.
    std::vector<int> missingChunks(std::uint64_t frameSeq) const;
    // Drop partial frames older than maxAgeUs relative to nowUs; returns n.
    int expire(std::int64_t nowUs, std::int64_t maxAgeUs);
    std::uint64_t duplicates() const { return dup_; }
    std::uint64_t corrupt() const { return corrupt_; }
    void reset();

private:
    struct Partial {
        int chunkCount = 0, received = 0;
        std::int64_t timestampUs = 0;
        bool keyframe = false;
        std::uint32_t frameCrc = 0;
        std::map<int, std::vector<std::uint8_t>> chunks;
    };
    std::map<std::uint64_t, Partial> partial_;
    std::vector<Completed> done_;
    std::uint64_t dup_ = 0, corrupt_ = 0;
};

// Playout jitter buffer: frames held until pts+target, released in sequence
// order; late/overflow drops counted; jitter estimated EWMA-style.
class JitterBuffer {
public:
    struct Frame {
        std::uint64_t seq = 0;
        std::int64_t ptsUs = 0, arrivalUs = 0;
        bool crcOk = true;
        std::size_t bytes = 0;
    };
    explicit JitterBuffer(int capacityFrames = 8, double targetMs = 40.0)
        : capacity_(capacityFrames), targetMs_(targetMs) {}
    void configure(int capacityFrames, double targetMs) {
        capacity_ = capacityFrames; targetMs_ = targetMs;
    }
    bool push(const Frame& f);            // false = dropped (late/overflow)
    std::vector<Frame> popDue(std::int64_t nowUs);
    std::size_t size() const { return frames_.size(); }
    std::uint64_t droppedLate() const { return late_; }
    std::uint64_t droppedOverflow() const { return overflow_; }
    double jitterMs() const { return jitterMs_; }
    double targetMs() const { return targetMs_; }
    void reset();

private:
    int capacity_;
    double targetMs_;
    std::map<std::uint64_t, Frame> frames_;  // by seq
    std::uint64_t nextSeq_ = 0;
    bool haveSeq_ = false, poppedAny_ = false;
    std::uint64_t late_ = 0, overflow_ = 0;
    double jitterMs_ = 0.0;
    std::int64_t lastArrivalUs_ = 0, lastPtsUs_ = 0;
    bool haveLast_ = false;
};

// Deterministic in-memory channel simulation: loss, reorder, latency+jitter.
// NO sockets — packets are just re-timed/reordered/dropped in a vector.
struct ChannelSim {
    int dropPermille = 0;      // 0..1000 packet loss probability (seeded)
    int reorderWindow = 0;     // shuffle within windows of this many packets
    double baseLatencyMs = 2.0;
    double jitterMs = 1.0;     // +/- uniform jitter
    std::uint32_t seed = 12345;
    bool valid(std::string* why = nullptr) const;
};
struct Delivered {
    Packet packet;
    std::int64_t arrivalUs = 0;
    bool reordered = false;
};
struct ChannelResult {
    std::vector<Delivered> delivered;   // sorted by arrival time
    int dropped = 0, reordered = 0;
};
ChannelResult transmitSim(const std::vector<Packet>& packets,
                          const ChannelSim& sim, std::int64_t sendUs);

struct LoopbackStats {
    std::uint64_t framesSent = 0, framesReceived = 0, framesDropped = 0;
    std::uint64_t packetsSent = 0, packetsDropped = 0, packetsReordered = 0;
    std::uint64_t packetsRetransmitted = 0;
    std::uint64_t checksumOk = 0, checksumFail = 0;
    double avgLatencyMs = 0.0, jitterMs = 0.0;
    double measuredMbps = 0.0, estMbps = 0.0, achievedFps = 0.0;
};

// Hub: registry + receiver caps + per-selection loopback session. This is
// the object behind the C ABI / QML bridge.
class Hub {
public:
    Hub() = default;
    static Hub demo();
    Registry& registry() { return registry_; }
    const Registry& registry() const { return registry_; }
    ReceiverCaps& caps() { return caps_; }
    const ReceiverCaps& caps() const { return caps_; }
    const ChannelSim& sim() const { return sim_; }
    bool setSim(const ChannelSim& sim);
    int mtu() const { return mtu_; }
    bool setMtu(int mtu);
    int selectedId() const { return selectedId_; }
    const Negotiation& negotiation() const { return nego_; }
    const LoopbackStats& stats() const { return stats_; }
    const std::string& lastError() const { return error_; }

    int announce(const std::string& name, const Format& format);
    bool withdraw(int id);
    // Select a discovered stream and negotiate against receiver caps.
    bool connect(int id);
    // Edit the selected stream's offered format and re-negotiate.
    bool setOfferedFormat(const Format& format);
    // Send `frames` synthetic frames sender->channel sim->receiver entirely
    // in memory; verifies checksums; fills stats. Demo/virtual only.
    bool runLoopback(int frames);
    void resetStats() { stats_ = LoopbackStats{}; }

    std::string stateJson() const;
    std::string saveJson() const;
    bool loadJson(const std::string& json);  // atomic: validate, then swap

private:
    Registry registry_;
    ReceiverCaps caps_;
    ChannelSim sim_;
    int mtu_ = 1400;
    int selectedId_ = 0;
    Negotiation nego_;
    LoopbackStats stats_;
    std::uint64_t nextFrameSeq_ = 0;
    std::int64_t clockMs_ = 1000;  // modelled discovery clock
    std::string error_;
    bool fail(const std::string& why) { error_ = why; return false; }
};

}  // namespace lumen::vidshare

// ---- C ABI (bridge surface; strings owned by the hub, valid until next
// call). Demo/virtual only: in-memory loopback, no network/DMX output. ----
extern "C" {
void* lumen_vidshare_create_demo();
void lumen_vidshare_destroy(void* hub);
const char* lumen_vidshare_state_json(void* hub);
const char* lumen_vidshare_last_error(void* hub);
const char* lumen_vidshare_save(void* hub);
int lumen_vidshare_load(void* hub, const char* json);
int lumen_vidshare_announce(void* hub, const char* name, int width,
                            int height, double fps, int pixelFormat,
                            int alpha);
int lumen_vidshare_withdraw(void* hub, int id);
int lumen_vidshare_connect(void* hub, int id);
int lumen_vidshare_set_format(void* hub, int width, int height, double fps,
                              int pixelFormat, int alpha);
int lumen_vidshare_set_sim(void* hub, int dropPermille, int reorderWindow,
                           double baseLatencyMs, double jitterMs);
int lumen_vidshare_run_loopback(void* hub, int frames);
}

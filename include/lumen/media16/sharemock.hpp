#pragma once
// LUMEN media16 — Spout/NDI frame-sharing MOCK. This is an in-memory
// simulation of sender discovery, format negotiation, mailbox delivery,
// tally and bandwidth/latency budgeting so UI and show logic can be built
// and tested offline. It deliberately contains NO Spout/NDI SDK, NO shared
// memory, NO GPU texture sharing, NO sockets and NO network traffic: frames
// are copied between virtual endpoints inside this process only, and
// nothing is ever transmitted or displayed.
#include "lumen/ledvideo/frame.hpp"
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media16 {

inline constexpr bool kShareMockOnly = true;
std::string shareMockDisclaimer();

enum class ShareProtocol { SpoutMock, NdiMock };
enum class SharePixelFormat { Rgba8, Bgra8, Rgb8, Uyvy422, Yuyv422, Rgba16 };
enum class ShareDropPolicy { LatestWins, DropOldest, DropNewest };
enum class TallyState { Off, Preview, Program };
std::string toString(ShareProtocol p);
std::string toString(SharePixelFormat f);
std::string toString(ShareDropPolicy p);
std::string toString(TallyState t);
std::optional<ShareProtocol> shareProtocolFromString(const std::string& s);
std::optional<SharePixelFormat> sharePixelFormatFromString(const std::string& s);
std::optional<ShareDropPolicy> shareDropPolicyFromString(const std::string& s);
std::optional<TallyState> tallyStateFromString(const std::string& s);
// Bytes per pixel (fractional for packed 4:2:2). 0 for unknown.
double shareBytesPerPixel(SharePixelFormat f);
bool shareFormatHasAlpha(SharePixelFormat f);
// Sender names: 1..63 chars, letters/digits/space/-/_/. , no leading or
// trailing space, not a reserved word (case-insensitive).
bool shareNameValid(const std::string& name, std::string* reason = nullptr);

struct ShareFormat {
    int width = 1920, height = 1080;
    double fps = 60.0;
    SharePixelFormat pixelFormat = SharePixelFormat::Rgba8;
    bool operator==(const ShareFormat&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::size_t bytesPerFrame() const;
    [[nodiscard]] double rawBitsPerSecond() const;
    [[nodiscard]] double aspect() const;
};

struct ShareSourceDesc {
    std::string name;                 // sender name, unique per protocol
    std::string host = "localhost";   // label only; never resolved
    ShareProtocol protocol = ShareProtocol::SpoutMock;
    ShareFormat format;
    bool audio = false;               // metadata only; no audio is carried
    int audioChannels = 2;
    int audioSampleRate = 48000;
    bool operator==(const ShareSourceDesc&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string displayName() const;  // "HOST (name)" style
};

struct ReceiverCaps {
    std::vector<SharePixelFormat> formats{SharePixelFormat::Rgba8,
                                          SharePixelFormat::Bgra8};
    int maxWidth = 3840, maxHeight = 2160;
    double maxFps = 60.0;
    bool wantsAlpha = false;
};
struct Negotiation {
    bool ok = false;
    ShareFormat agreed;
    bool needsConversion = false;   // pixel format differs from sender
    bool needsDownscale = false;
    bool needsFpsCap = false;
    std::vector<std::string> notes;
};
// Pick the closest format both sides can carry. Fails (ok=false) only when
// the receiver offers no formats at all or caps are non-positive.
Negotiation negotiateShareFormat(const ShareFormat& sender,
                                 const ReceiverCaps& caps);

struct BandwidthEstimate {
    double rawBitsPerSecond = 0;
    double wireBitsPerSecond = 0;    // mock estimate, not a measurement
    double memoryBytesPerSecond = 0; // local copy traffic estimate
    bool networkUsed = false;        // always false in the mock
    std::string note;
};
// Spout-mock: local memory copies only. NDI-mock: applies a documented
// planning factor (~8% of raw for typical content) — an estimate for
// budgeting, never a claim about a real stream.
BandwidthEstimate estimateShareBandwidth(const ShareSourceDesc& desc);

struct LatencyBudget {
    double captureMs = 0, transferMs = 0, queueMs = 0, totalMs = 0;
    double totalFrames = 0;
    std::string note;
};
LatencyBudget estimateShareLatency(const ShareSourceDesc& desc,
                                   ShareDropPolicy policy, int queueDepth);

struct ShareStats {
    std::uint64_t published = 0, delivered = 0, dropped = 0, rejected = 0;
    std::size_t queued = 0;
    std::uint64_t lastSequence = 0;
    std::int64_t lastTimestampUs = 0;
    [[nodiscard]] std::int64_t ageUs(std::int64_t nowUs) const;
    [[nodiscard]] double dropRate() const;  // dropped / (delivered+dropped)
};

struct DiscoveredSource {
    int id = -1;
    ShareSourceDesc desc;
    TallyState tally = TallyState::Off;
    ShareStats stats;
};

// In-memory virtual bus. All timestamps are caller-supplied microseconds;
// the bus never reads a clock, a socket or shared memory.
class MockShareBus {
public:
    // Returns sender id >= 0, or -1 (see lastError) on invalid/duplicate.
    int registerSender(const ShareSourceDesc& desc);
    bool unregisterSender(int senderId);  // also drops its subscriptions
    [[nodiscard]] std::vector<DiscoveredSource> discover(
        std::optional<ShareProtocol> protocol = std::nullopt) const;
    [[nodiscard]] std::optional<DiscoveredSource> findByName(
        ShareProtocol protocol, const std::string& name) const;
    // Copy a virtual frame to every subscription mailbox of this sender.
    // Frame size must match the sender format. Returns false on mismatch.
    bool publish(int senderId, const ledvideo::Frame& frame,
                 std::int64_t timestampUs);
    // Subscribe a named receiver; returns subscription id or -1.
    int subscribe(const std::string& receiverName, int senderId,
                  ShareDropPolicy policy = ShareDropPolicy::LatestWins,
                  int queueDepth = 2);
    bool unsubscribe(int subscriptionId);
    // Consume the oldest queued frame (LatestWins keeps only the newest).
    std::optional<ledvideo::Frame> poll(int subscriptionId);
    [[nodiscard]] std::optional<ledvideo::Frame> peek(int subscriptionId) const;
    [[nodiscard]] std::optional<ShareStats> subscriptionStats(
        int subscriptionId) const;
    [[nodiscard]] std::optional<ShareStats> senderStats(int senderId) const;
    bool setTally(int senderId, TallyState tally);
    [[nodiscard]] std::optional<TallyState> tally(int senderId) const;
    [[nodiscard]] std::size_t senderCount() const { return senders_.size(); }
    [[nodiscard]] std::size_t subscriptionCount() const { return subs_.size(); }
    [[nodiscard]] const std::string& lastError() const { return lastError_; }
    void clear();

private:
    struct Sender {
        int id = -1;
        ShareSourceDesc desc;
        TallyState tally = TallyState::Off;
        ShareStats stats;
        std::uint64_t nextSequence = 1;
    };
    struct Subscription {
        int id = -1, senderId = -1;
        std::string receiverName;
        ShareDropPolicy policy = ShareDropPolicy::LatestWins;
        int queueDepth = 2;
        std::deque<ledvideo::Frame> queue;
        ShareStats stats;
    };
    std::vector<Sender> senders_;
    std::vector<Subscription> subs_;
    int nextSenderId_ = 1, nextSubId_ = 1;
    std::string lastError_;
    Sender* sender(int id);
    const Sender* sender(int id) const;
    Subscription* sub(int id);
    const Subscription* sub(int id) const;
};

// Suggest-only plan: describes a mock endpoint to create; never applied
// automatically and never opens a real Spout/NDI endpoint.
struct SharePlan {
    ShareProtocol protocol = ShareProtocol::SpoutMock;
    std::string name = "LUMEN Mock";
    ShareFormat format;
    ShareDropPolicy policy = ShareDropPolicy::LatestWins;
    int queueDepth = 2;
    TallyState tally = TallyState::Off;
    std::string rationale;
    bool operator==(const SharePlan&) const = default;
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] std::string serialize() const;
    static std::optional<SharePlan> parse(const std::string& text);
};
// Same-machine sharing suggests the Spout mock; cross-machine suggests the
// NDI mock. Alpha need forces an alpha-capable format.
SharePlan suggestSharePlan(int width, int height, double fps,
                           bool sameMachine, bool alphaNeeded);

}  // namespace lumen::media16

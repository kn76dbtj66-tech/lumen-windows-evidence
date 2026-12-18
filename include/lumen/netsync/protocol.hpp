#pragma once
// Session wire *model*: message envelope + text frame codec.
// Frames are what a future real transport would carry; here they only move
// through the in-memory VirtualBus (no sockets, nothing is transmitted).
// A frame is line-oriented key=value with a CRC32 trailer, so corruption,
// truncation and version skew are all detectable and testable.
#include "lumen/netsync/conflict.hpp"

#include <map>

namespace lumen::netsync {

inline constexpr int kProtocolVersion = 1;
inline constexpr std::size_t kMaxFrameBytes = 1024 * 1024; // 1 MiB cap

enum class MessageType {
    Hello,          // joiner -> session: "I want in" (fields: priority, observer)
    Welcome,        // leader -> joiner: epoch/leader + snapshot payload
    Heartbeat,      // any -> all: role, leader, priority, doc hash, applied seq
    Delta,          // any editor -> all: one key's new VersionedValue
    Snapshot,       // any -> one/all: full document payload (anti-entropy)
    SyncRequest,    // any -> leader/peer: "send me a snapshot"
    Ack,            // receiver -> sender: delta applied (field: ackSeq)
    Nack,           // receiver -> sender: rejected (field: reason)
    ElectionClaim,  // candidate -> all: standing for leader (field: priority)
    LeaderAnnounce, // new leader -> all: epoch + leader (fences old leaders)
    ConflictNotice, // any -> all: a conflict was resolved/queued (diagnostics)
    Goodbye,        // any -> all: graceful leave (allows immediate election)
};
std::string toString(MessageType t);
bool messageTypeFromString(const std::string& s, MessageType& out);

struct Message {
    MessageType type = MessageType::Heartbeat;
    std::string sessionId;
    std::string senderId;
    std::string targetId; // empty = broadcast to the session
    std::uint64_t epoch = 0;    // sender's known leader epoch (fencing token)
    std::uint64_t seq = 0;      // per-sender sequence (dedup / ordering)
    std::int64_t timestampMs = 0;
    std::map<std::string, std::string> fields;
    std::string payload;        // snapshot text for Welcome/Snapshot

    std::string field(const std::string& key, const std::string& fallback = {}) const {
        auto it = fields.find(key);
        return it == fields.end() ? fallback : it->second;
    }
};

// Frame codec. decode rejects: oversized frames, bad magic, unsupported
// version, CRC mismatch, missing/invalid header fields, unknown type.
std::string encodeMessage(const Message& msg);
Result decodeMessage(const std::string& frame, Message& out);

// Delta helpers: a Delta carries key + the full VersionedValue in fields.
Message makeDelta(const std::string& sessionId, const std::string& senderId,
                  std::uint64_t epoch, std::uint64_t seq, std::int64_t nowMs,
                  const std::string& key, const VersionedValue& v);
Result parseDelta(const Message& msg, std::string& keyOut, VersionedValue& valueOut);

} // namespace lumen::netsync

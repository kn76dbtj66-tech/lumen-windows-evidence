#include "lumen/netsync/protocol.hpp"

#include <vector>

namespace lumen::netsync {

std::string toString(MessageType t) {
    switch (t) {
    case MessageType::Hello: return "hello";
    case MessageType::Welcome: return "welcome";
    case MessageType::Heartbeat: return "heartbeat";
    case MessageType::Delta: return "delta";
    case MessageType::Snapshot: return "snapshot";
    case MessageType::SyncRequest: return "sync-request";
    case MessageType::Ack: return "ack";
    case MessageType::Nack: return "nack";
    case MessageType::ElectionClaim: return "election-claim";
    case MessageType::LeaderAnnounce: return "leader-announce";
    case MessageType::ConflictNotice: return "conflict-notice";
    case MessageType::Goodbye: return "goodbye";
    }
    return "unknown";
}
bool messageTypeFromString(const std::string& s, MessageType& out) {
    static const MessageType all[] = {
        MessageType::Hello, MessageType::Welcome, MessageType::Heartbeat,
        MessageType::Delta, MessageType::Snapshot, MessageType::SyncRequest,
        MessageType::Ack, MessageType::Nack, MessageType::ElectionClaim,
        MessageType::LeaderAnnounce, MessageType::ConflictNotice,
        MessageType::Goodbye};
    for (MessageType t : all)
        if (toString(t) == s) {
            out = t;
            return true;
        }
    return false;
}

std::string encodeMessage(const Message& msg) {
    std::string body = "LNS" + std::to_string(kProtocolVersion) + "\n";
    auto line = [&](const std::string& k, const std::string& v) {
        body += k;
        body += '=';
        body += escapeField(v);
        body += '\n';
    };
    line("type", toString(msg.type));
    line("session", msg.sessionId);
    line("sender", msg.senderId);
    line("target", msg.targetId);
    line("epoch", std::to_string(msg.epoch));
    line("seq", std::to_string(msg.seq));
    line("ts", std::to_string(msg.timestampMs));
    for (const auto& [k, v] : msg.fields) line("field." + k, v);
    line("payload", base64Encode(msg.payload));
    return body + "crc=" + hex32(crc32(body)) + "\n";
}

namespace {
bool parseU64(const std::string& s, std::uint64_t& out) {
    if (s.empty() || s.find_first_not_of("0123456789") != std::string::npos)
        return false;
    try {
        out = std::stoull(s);
    } catch (...) {
        return false;
    }
    return true;
}
bool parseI64(const std::string& s, std::int64_t& out) {
    if (s.empty()) return false;
    const std::size_t start = s[0] == '-' ? 1 : 0;
    if (start == s.size() ||
        s.find_first_not_of("0123456789", start) != std::string::npos)
        return false;
    try {
        out = std::stoll(s);
    } catch (...) {
        return false;
    }
    return true;
}
} // namespace

Result decodeMessage(const std::string& frame, Message& out) {
    out = Message{};
    if (frame.size() > kMaxFrameBytes) return Result::fail("frame too large");
    // CRC trailer is the last line; everything before it is covered.
    const std::size_t crcPos = frame.rfind("\ncrc=");
    if (crcPos == std::string::npos) return Result::fail("missing crc trailer");
    const std::string body = frame.substr(0, crcPos + 1);
    std::string crcText = frame.substr(crcPos + 5);
    while (!crcText.empty() && (crcText.back() == '\n' || crcText.back() == '\r'))
        crcText.pop_back();
    if (crcText != hex32(crc32(body))) return Result::fail("crc mismatch");

    std::vector<std::string> lines;
    std::size_t pos = 0;
    while (pos < body.size()) {
        const std::size_t nl = body.find('\n', pos);
        lines.push_back(body.substr(pos, nl == std::string::npos ? nl : nl - pos));
        if (nl == std::string::npos) break;
        pos = nl + 1;
    }
    if (lines.empty() || lines[0].rfind("LNS", 0) != 0)
        return Result::fail("bad frame magic");
    if (lines[0] != "LNS" + std::to_string(kProtocolVersion))
        return Result::fail("unsupported protocol version: " + lines[0]);

    bool haveType = false, haveSession = false, haveSender = false;
    for (std::size_t i = 1; i < lines.size(); ++i) {
        if (lines[i].empty()) continue;
        const std::size_t eq = lines[i].find('=');
        if (eq == std::string::npos) return Result::fail("malformed frame line");
        const std::string key = lines[i].substr(0, eq);
        std::string value;
        if (!unescapeField(lines[i].substr(eq + 1), value))
            return Result::fail("bad escaping in frame");
        if (key == "type") {
            if (!messageTypeFromString(value, out.type))
                return Result::fail("unknown message type: " + value);
            haveType = true;
        } else if (key == "session") {
            out.sessionId = value;
            haveSession = !value.empty();
        } else if (key == "sender") {
            out.senderId = value;
            haveSender = validNodeId(value);
        } else if (key == "target") {
            out.targetId = value;
        } else if (key == "epoch") {
            if (!parseU64(value, out.epoch)) return Result::fail("bad epoch");
        } else if (key == "seq") {
            if (!parseU64(value, out.seq)) return Result::fail("bad seq");
        } else if (key == "ts") {
            if (!parseI64(value, out.timestampMs)) return Result::fail("bad ts");
        } else if (key == "payload") {
            if (!base64Decode(value, out.payload))
                return Result::fail("bad payload encoding");
        } else if (key.rfind("field.", 0) == 0 && key.size() > 6) {
            out.fields[key.substr(6)] = value;
        } else {
            return Result::fail("unknown frame key: " + key);
        }
    }
    if (!haveType || !haveSession || !haveSender)
        return Result::fail("missing required frame fields");
    if (!out.targetId.empty() && !validNodeId(out.targetId))
        return Result::fail("bad target id");
    return Result::success();
}

Message makeDelta(const std::string& sessionId, const std::string& senderId,
                  std::uint64_t epoch, std::uint64_t seq, std::int64_t nowMs,
                  const std::string& key, const VersionedValue& v) {
    Message m;
    m.type = MessageType::Delta;
    m.sessionId = sessionId;
    m.senderId = senderId;
    m.epoch = epoch;
    m.seq = seq;
    m.timestampMs = nowMs;
    m.fields["key"] = key;
    m.fields["value"] = v.value;
    m.fields["lamport"] = std::to_string(v.lamport);
    m.fields["writer"] = v.writer;
    m.fields["valueEpoch"] = std::to_string(v.epoch);
    m.fields["tombstone"] = v.tombstone ? "1" : "0";
    m.fields["clock"] = v.clock.serialize();
    return m;
}

Result parseDelta(const Message& msg, std::string& keyOut, VersionedValue& valueOut) {
    if (msg.type != MessageType::Delta) return Result::fail("not a delta");
    keyOut = msg.field("key");
    if (keyOut.empty()) return Result::fail("delta missing key");
    valueOut = VersionedValue{};
    valueOut.value = msg.field("value");
    valueOut.writer = msg.field("writer", msg.senderId);
    valueOut.tombstone = msg.field("tombstone") == "1";
    if (!parseU64(msg.field("lamport", "0"), valueOut.lamport) ||
        !parseU64(msg.field("valueEpoch", "0"), valueOut.epoch) ||
        !VectorClock::parse(msg.field("clock"), valueOut.clock))
        return Result::fail("delta has malformed version fields");
    return Result::success();
}

} // namespace lumen::netsync

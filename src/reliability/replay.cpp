#include "lumen/reliability/replay.hpp"

#include <sstream>

namespace lumen::reliability {

std::string ReplayEngine::chainFor(std::uint64_t prevChain, std::uint64_t seq,
                                   std::int64_t virtualMs,
                                   const std::string& type,
                                   const std::string& payload) {
    return hex64(fnv1a64(hex64(prevChain) + "|" + std::to_string(seq) + "|" +
                         std::to_string(virtualMs) + "|" + type + "|" + payload));
}

ReplayEntry EventRecorder::record(std::int64_t virtualMs,
                                  const std::string& type,
                                  const std::string& payload,
                                  const std::string& stateHashAfter) {
    ReplayEntry e;
    e.seq = entries_.size() + 1;
    e.virtualMs = virtualMs;
    e.type = type;
    e.payload = payload;
    e.chainHash = ReplayEngine::chainFor(lastChain_, e.seq, virtualMs, type, payload);
    e.stateHashAfter = stateHashAfter;
    lastChain_ = fnv1a64(e.chainHash);
    entries_.push_back(e);
    return e;
}

std::string EventRecorder::finalChainHash() const {
    return entries_.empty() ? hex64(0) : entries_.back().chainHash;
}

std::string EventRecorder::serialize() const {
    std::string out;
    for (const auto& e : entries_)
        out += "LRP1 " + std::to_string(e.seq) + " " +
               std::to_string(e.virtualMs) + " " + base64Encode(e.type) + " " +
               base64Encode(e.payload) + " " + e.chainHash + " " +
               (e.stateHashAfter.empty() ? "-" : e.stateHashAfter) + "\n";
    return out;
}

void EventRecorder::clear() {
    entries_.clear();
    lastChain_ = 0;
}

EventRecorder::ParseResult EventRecorder::parse(const std::string& text) {
    ParseResult r;
    std::uint64_t prevChain = 0;
    std::uint64_t expectSeq = 1;
    for (const auto& line : splitLines(text)) {
        if (trim(line).empty()) continue;
        std::istringstream in(line);
        std::string magic, typeB64, payloadB64, state;
        ReplayEntry e;
        if (!(in >> magic >> e.seq >> e.virtualMs >> typeB64 >> payloadB64 >>
              e.chainHash >> state) || magic != "LRP1") {
            r.error = "malformed replay line: " + line;
            r.badSeq = expectSeq;
            return r;
        }
        if (e.seq != expectSeq) {
            r.error = "seq gap/reorder at " + std::to_string(e.seq);
            r.badSeq = e.seq;
            return r;
        }
        if (!base64Decode(typeB64, e.type) || !base64Decode(payloadB64, e.payload)) {
            r.error = "bad base64 at seq " + std::to_string(e.seq);
            r.badSeq = e.seq;
            return r;
        }
        const std::string expect = ReplayEngine::chainFor(
            prevChain, e.seq, e.virtualMs, e.type, e.payload);
        if (expect != e.chainHash) {
            r.error = "hash chain broken at seq " + std::to_string(e.seq) +
                      " (tampered or corrupted)";
            r.badSeq = e.seq;
            return r;
        }
        e.stateHashAfter = state == "-" ? "" : state;
        prevChain = fnv1a64(e.chainHash);
        ++expectSeq;
        r.entries.push_back(std::move(e));
    }
    r.ok = true;
    return r;
}

ReplayOutcome ReplayEngine::run(const std::vector<ReplayEntry>& entries,
                                const Handler& handler) {
    ReplayOutcome out;
    std::uint64_t prevChain = 0;
    std::int64_t lastVirtual = 0;
    for (const auto& e : entries) {
        if (chainFor(prevChain, e.seq, e.virtualMs, e.type, e.payload) !=
            e.chainHash) {
            out.error = "hash chain broken at seq " + std::to_string(e.seq);
            out.divergenceSeq = e.seq;
            return out;
        }
        if (out.applied > 0 && e.virtualMs < lastVirtual) {
            out.error = "virtual time went backwards at seq " +
                        std::to_string(e.seq);
            out.divergenceSeq = e.seq;
            return out;
        }
        std::string stateHash;
        try {
            stateHash = handler(e);
        } catch (const std::exception& ex) {
            out.error = "handler failed at seq " + std::to_string(e.seq) +
                        ": " + ex.what();
            out.divergenceSeq = e.seq;
            return out;
        }
        ++out.applied;
        lastVirtual = e.virtualMs;
        out.finalStateHash = stateHash;
        if (!e.stateHashAfter.empty() && !stateHash.empty() &&
            e.stateHashAfter != stateHash) {
            out.error = "state diverged at seq " + std::to_string(e.seq) +
                        ": recorded " + e.stateHashAfter + " replayed " + stateHash;
            out.divergenceSeq = e.seq;
            return out;
        }
        prevChain = fnv1a64(e.chainHash);
    }
    out.ok = true;
    out.virtualDurationMs = entries.empty() ? 0 : entries.back().virtualMs;
    return out;
}

} // namespace lumen::reliability

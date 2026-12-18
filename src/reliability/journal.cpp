#include "lumen/reliability/journal.hpp"

#include <sstream>

namespace lumen::reliability {
namespace {

std::vector<std::string> fields(const std::string& line) {
    std::vector<std::string> out;
    std::istringstream in(line);
    for (std::string f; in >> f;) out.push_back(f);
    return out;
}

// Parses the whole journal text. Stops at the first invalid record and
// reports the byte offset where trust ends.
struct Parsed {
    ReplayResult result;
    std::size_t validBytes = 0;
};

Parsed parseJournal(const std::string& text) {
    Parsed p;
    p.result.ok = true;
    std::uint64_t lastSeq = 0;
    std::size_t pos = 0;
    while (pos < text.size()) {
        const std::size_t nl = text.find('\n', pos);
        const std::size_t lineEnd = nl == std::string::npos ? text.size() : nl;
        const std::string line = text.substr(pos, lineEnd - pos);
        const std::size_t nextPos = nl == std::string::npos ? text.size() : nl + 1;
        if (trim(line).empty()) { pos = nextPos; p.validBytes = pos; continue; }

        auto bad = [&](const std::string& why) {
            p.result.corruptTailBytes = text.size() - pos;
            p.result.warnings.push_back("corrupt tail at byte " +
                                        std::to_string(pos) + ": " + why);
        };
        const auto f = fields(line);
        const std::size_t sp = line.rfind(' ');
        if (sp == std::string::npos || f.size() < 4) { bad("malformed record"); break; }
        const std::string body = line.substr(0, sp);
        if (hex32(crc32(body)) != f.back()) { bad("crc mismatch (torn write?)"); break; }

        try {
            if (f[0] == "SNAP" && f.size() == 5) {
                const auto seq = std::stoull(f[1]);
                if (seq <= lastSeq && lastSeq != 0) { bad("seq not increasing"); break; }
                std::string payload;
                if (!base64Decode(f[3], payload)) { bad("bad base64"); break; }
                p.result.hasSnapshot = true;
                p.result.snapshot = payload;
                p.result.snapshotSeq = seq;
                p.result.entries.clear();
                lastSeq = seq;
            } else if (f[0] == "LJR1" && f.size() == 6) {
                JournalEntry e;
                e.seq = std::stoull(f[1]);
                e.tsMs = std::stoll(f[2]);
                if (e.seq <= lastSeq) { bad("seq not increasing"); break; }
                if (lastSeq != 0 && e.seq > lastSeq + 1)
                    p.result.warnings.push_back("seq gap " +
                        std::to_string(lastSeq) + " -> " + std::to_string(e.seq));
                if (!base64Decode(f[3], e.type) || !base64Decode(f[4], e.payload)) {
                    bad("bad base64"); break;
                }
                lastSeq = e.seq;
                p.result.entries.push_back(std::move(e));
            } else { bad("unknown record kind"); break; }
        } catch (...) { bad("unparseable numbers"); break; }
        pos = nextPos;
        p.validBytes = pos;
    }
    p.result.lastSeq = lastSeq;
    return p;
}

std::string withCrc(const std::string& body) {
    return body + " " + hex32(crc32(body)) + "\n";
}

} // namespace

Result AutosaveJournal::open(const std::string& path) {
    path_ = path;
    if (auto r = ensureParentDir(path); !r) return r;
    nextSeq_ = 1;
    corruptTailBytes_ = 0;
    lastCheckpointMs_ = 0;
    entriesSinceCheckpoint_ = 0;
    if (!fileExists(path)) return Result::success();
    std::string text;
    if (auto r = readFile(path, text); !r) return r;
    const Parsed p = parseJournal(text);
    nextSeq_ = p.result.lastSeq + 1;
    corruptTailBytes_ = p.result.corruptTailBytes;
    entriesSinceCheckpoint_ = p.result.entries.size();
    return Result::success();
}

Result AutosaveJournal::appendRecord(const std::string& body) {
    if (path_.empty()) return Result::fail("journal not open");
    if (corruptTailBytes_ > 0)
        return Result::fail("journal has corrupt tail; truncateCorruptTail() "
                            "or compact() before appending");
    return appendFile(path_, withCrc(body));
}

Result AutosaveJournal::append(const std::string& type,
                               const std::string& payload, std::int64_t tsMs) {
    const std::string body = "LJR1 " + std::to_string(nextSeq_) + " " +
        std::to_string(tsMs) + " " + base64Encode(type) + " " +
        base64Encode(payload);
    if (auto r = appendRecord(body); !r) return r;
    ++nextSeq_;
    ++entriesSinceCheckpoint_;
    return Result::success();
}

Result AutosaveJournal::checkpoint(const std::string& snapshotPayload,
                                   std::int64_t tsMs) {
    const std::string body = "SNAP " + std::to_string(nextSeq_) + " " +
        std::to_string(tsMs) + " " + base64Encode(snapshotPayload);
    if (auto r = appendRecord(body); !r) return r;
    ++nextSeq_;
    lastCheckpointMs_ = tsMs;
    entriesSinceCheckpoint_ = 0;
    return Result::success();
}

ReplayResult AutosaveJournal::replay() const {
    ReplayResult r;
    if (path_.empty()) { r.error = "journal not open"; return r; }
    if (!fileExists(path_)) { r.ok = true; return r; } // fresh show: empty
    std::string text;
    if (auto rr = readFile(path_, text); !rr) { r.error = rr.error; return r; }
    return parseJournal(text).result;
}

Result AutosaveJournal::truncateCorruptTail() {
    std::string text;
    if (auto r = readFile(path_, text); !r) return r;
    const Parsed p = parseJournal(text);
    if (p.result.corruptTailBytes == 0) return Result::success();
    if (auto r = atomicWriteFile(path_, text.substr(0, p.validBytes)); !r)
        return r;
    corruptTailBytes_ = 0;
    nextSeq_ = p.result.lastSeq + 1;
    return Result::success();
}

Result AutosaveJournal::compact() {
    const ReplayResult r = replay();
    if (!r.ok) return Result::fail(r.error);
    std::string out;
    if (r.hasSnapshot)
        out += withCrc("SNAP " + std::to_string(r.snapshotSeq) + " 0 " +
                       base64Encode(r.snapshot));
    for (const auto& e : r.entries)
        out += withCrc("LJR1 " + std::to_string(e.seq) + " " +
                       std::to_string(e.tsMs) + " " + base64Encode(e.type) +
                       " " + base64Encode(e.payload));
    if (auto rr = atomicWriteFile(path_, out); !rr) return rr;
    corruptTailBytes_ = 0;
    nextSeq_ = r.lastSeq + 1;
    entriesSinceCheckpoint_ = r.entries.size();
    return Result::success();
}

bool AutosaveJournal::checkpointDue(std::int64_t nowMsValue,
                                    std::int64_t intervalMs,
                                    std::size_t maxEntries) const {
    if (entriesSinceCheckpoint_ >= maxEntries && maxEntries > 0) return true;
    if (lastCheckpointMs_ == 0) return entriesSinceCheckpoint_ > 0;
    return nowMsValue - lastCheckpointMs_ >= intervalMs &&
           entriesSinceCheckpoint_ > 0;
}

} // namespace lumen::reliability

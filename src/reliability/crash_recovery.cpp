#include "lumen/reliability/crash_recovery.hpp"
#include "lumen/reliability/journal.hpp"

#include <algorithm>
#include <filesystem>

namespace lumen::reliability {
namespace fs = std::filesystem;
namespace {

std::map<std::string, std::string> parseKeyValues(const std::string& text) {
    std::map<std::string, std::string> kv;
    for (const auto& line : splitLines(text)) {
        const std::size_t eq = line.find('=');
        if (eq != std::string::npos)
            kv[trim(line.substr(0, eq))] = trim(line.substr(eq + 1));
    }
    return kv;
}
std::int64_t toI64(const std::string& s) {
    try { return std::stoll(s); } catch (...) { return 0; }
}
bool looksLikeJsonObject(const std::string& text) {
    const std::string t = trim(text);
    return t.size() >= 2 && t.front() == '{' && t.back() == '}';
}

} // namespace

Result SessionGuard::writeMarker(std::int64_t tsMs) {
    return atomicWriteFile(markerPath_,
        "session=" + sessionId_ + "\nstarted=" + std::to_string(startedMs_) +
        "\nheartbeat=" + std::to_string(tsMs) + "\nshow=" + showPath_ + "\n");
}

Result SessionGuard::begin(const std::string& stateDir,
                           const std::string& sessionId,
                           const std::string& showPath, std::int64_t tsMs,
                           PreviousSession& previousOut) {
    previousOut = PreviousSession{};
    markerPath_ = (fs::path(stateDir) / "session.running").string();
    if (fileExists(markerPath_)) {
        std::string text;
        if (readFile(markerPath_, text)) {
            const auto kv = parseKeyValues(text);
            previousOut.crashed = true;
            previousOut.sessionId = kv.count("session") ? kv.at("session") : "";
            previousOut.startedMs = toI64(kv.count("started") ? kv.at("started") : "");
            previousOut.lastHeartbeatMs =
                toI64(kv.count("heartbeat") ? kv.at("heartbeat") : "");
            previousOut.showPath = kv.count("show") ? kv.at("show") : "";
        }
    }
    sessionId_ = sessionId;
    showPath_ = showPath;
    startedMs_ = tsMs;
    return writeMarker(tsMs);
}

Result SessionGuard::heartbeat(std::int64_t tsMs) {
    if (!active()) return Result::fail("session guard not begun");
    return writeMarker(tsMs);
}

Result SessionGuard::markCleanShutdown() {
    if (!active()) return Result::success();
    std::error_code ec;
    fs::remove(markerPath_, ec);
    markerPath_.clear();
    return ec ? Result::fail("cannot remove session marker: " + ec.message())
              : Result::success();
}

bool RecoveryManager::validateCandidate(const std::string& path,
                                        CandidateKind kind,
                                        std::string& detailOut) {
    std::string text;
    if (!readFile(path, text)) { detailOut = "unreadable"; return false; }
    if (trim(text).empty()) { detailOut = "empty file"; return false; }
    if (kind == CandidateKind::Journal) {
        AutosaveJournal j;
        if (auto r = j.open(path); !r) { detailOut = r.error; return false; }
        const ReplayResult r = j.replay();
        detailOut = "journal lastSeq=" + std::to_string(r.lastSeq) +
                    " entries=" + std::to_string(r.entries.size()) +
                    (r.corruptTailBytes
                         ? " corruptTail=" + std::to_string(r.corruptTailBytes) + "B"
                         : "");
        return r.ok && (r.hasSnapshot || !r.entries.empty());
    }
    if (!looksLikeJsonObject(text)) {
        detailOut = "not a complete JSON object (truncated/corrupt?)";
        return false;
    }
    detailOut = "complete JSON object, " + std::to_string(text.size()) + " bytes";
    return true;
}

std::vector<RecoveryCandidate> RecoveryManager::scan(const std::string& showPath) {
    const std::vector<std::pair<std::string, CandidateKind>> probes = {
        {showPath + ".autosave", CandidateKind::Autosave},
        {showPath + ".journal", CandidateKind::Journal},
        {showPath + ".bak", CandidateKind::Backup},
        {showPath + ".backup", CandidateKind::Backup},
        {showPath, CandidateKind::Show},
    };
    std::vector<RecoveryCandidate> out;
    for (const auto& [path, kind] : probes) {
        if (!fileExists(path)) continue;
        RecoveryCandidate c;
        c.path = path;
        c.kind = kind;
        c.size = fileSize(path);
        c.modifiedMs = fileModifiedMs(path);
        c.valid = validateCandidate(path, kind, c.detail);
        out.push_back(std::move(c));
    }
    std::sort(out.begin(), out.end(), [](const RecoveryCandidate& a,
                                         const RecoveryCandidate& b) {
        if (a.valid != b.valid) return a.valid > b.valid;
        return a.modifiedMs > b.modifiedMs;
    });
    return out;
}

Result RecoveryManager::restore(const RecoveryCandidate& candidate,
                                const std::string& targetPath) {
    std::string detail;
    if (!validateCandidate(candidate.path, candidate.kind, detail))
        return Result::fail("refusing to restore invalid candidate " +
                            candidate.path + " (" + detail + ")");
    if (candidate.path == targetPath) return Result::success(); // already there
    std::string content;
    if (auto r = readFile(candidate.path, content); !r) return r;
    if (fileExists(targetPath)) { // keep the replaced file: restore is undoable
        std::string old;
        if (auto r = readFile(targetPath, old); !r) return r;
        if (auto r = atomicWriteFile(targetPath + ".pre-recovery", old); !r)
            return r;
    }
    return atomicWriteFile(targetPath, content);
}

Result RecoveryManager::quarantine(const std::string& path, std::int64_t tsMs,
                                   std::string& quarantinedPathOut) {
    if (!fileExists(path)) return Result::fail("nothing to quarantine: " + path);
    std::string dest = path + ".corrupt-" + std::to_string(tsMs);
    for (int i = 1; fileExists(dest); ++i)
        dest = path + ".corrupt-" + std::to_string(tsMs) + "-" + std::to_string(i);
    std::error_code ec;
    fs::rename(path, dest, ec);
    if (ec) return Result::fail("quarantine failed: " + ec.message());
    quarantinedPathOut = dest;
    return Result::success();
}

} // namespace lumen::reliability

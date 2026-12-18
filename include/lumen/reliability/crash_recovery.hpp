#pragma once
// Crash detection + recovery candidates.
//
// SessionGuard writes "<dir>/session.running" at startup and removes it on
// clean shutdown. If the marker is still there at next startup, the previous
// session crashed (or was killed / power-cut) and recovery is offered.
// RecoveryManager scans the artefacts next to a show file (autosave, journal,
// backups), validates each, and restores the newest valid one atomically —
// the file being replaced is first copied to "<show>.pre-recovery" so a
// wrong restore is itself undoable. Originals are never silently destroyed.
#include "lumen/reliability/common.hpp"

namespace lumen::reliability {

struct PreviousSession {
    bool crashed = false;      // marker present at startup
    std::string sessionId;
    std::int64_t startedMs = 0;
    std::int64_t lastHeartbeatMs = 0;
    std::string showPath;      // show that was open, if recorded
};

class SessionGuard {
public:
    // Call once at startup. Returns what the previous session left behind.
    Result begin(const std::string& stateDir, const std::string& sessionId,
                 const std::string& showPath, std::int64_t tsMs,
                 PreviousSession& previousOut);
    Result heartbeat(std::int64_t tsMs); // refresh marker timestamp
    Result markCleanShutdown();          // removes the marker
    [[nodiscard]] bool active() const { return !markerPath_.empty(); }

private:
    std::string markerPath_;
    std::string sessionId_;
    std::string showPath_;
    std::int64_t startedMs_ = 0;
    Result writeMarker(std::int64_t tsMs);
};

enum class CandidateKind { Autosave, Journal, Backup, Show };

struct RecoveryCandidate {
    std::string path;
    CandidateKind kind = CandidateKind::Show;
    std::int64_t size = 0;
    std::int64_t modifiedMs = 0;
    bool valid = false;
    std::string detail; // why valid/invalid, journal lastSeq, ...
};

class RecoveryManager {
public:
    // Candidates next to showPath: "<show>.autosave", "<show>.journal",
    // "<show>.bak"/".backup", and the show itself. Newest valid first.
    static std::vector<RecoveryCandidate> scan(const std::string& showPath);
    static bool validateCandidate(const std::string& path, CandidateKind kind,
                                  std::string& detailOut);
    // Restore candidate over targetPath atomically, backing the current
    // target up to "<target>.pre-recovery" first. Refuses invalid candidates.
    static Result restore(const RecoveryCandidate& candidate,
                          const std::string& targetPath);
    // Move a corrupt file aside to "<path>.corrupt-<tsMs>" (never deletes).
    static Result quarantine(const std::string& path, std::int64_t tsMs,
                             std::string& quarantinedPathOut);
};

} // namespace lumen::reliability

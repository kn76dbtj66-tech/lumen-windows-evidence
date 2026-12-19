#pragma once
// LUMEN media8 — provenance / archive / review depth: SHA-256 + CRC-32
// fixity, content manifests (build/serialize/parse/verify), sidecar
// metadata (escaped key=value, merge with conflict reporting), a version
// graph (ancestors, common ancestor, cycle validation), timecoded review
// annotations with CSV export and an approval gate, and suggest-only
// retention advice. Pure data math: no file, network or output access;
// retention advice never deletes or moves anything.
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media8 {

// ---- hashes ---------------------------------------------------------------------
std::string sha256Hex(const std::vector<std::uint8_t>& data);
std::string sha256Hex(const std::string& text);
std::uint32_t crc32(const std::vector<std::uint8_t>& data);
std::uint32_t crc32(const std::string& text);

// ---- fixity manifest ---------------------------------------------------------------
struct ManifestEntry {
    std::string path;
    std::uint64_t sizeBytes = 0;
    std::string sha256;
    bool operator==(const ManifestEntry&) const = default;
};
struct Manifest {
    std::string label;
    std::vector<ManifestEntry> entries;  // sorted by path
    bool operator==(const Manifest&) const = default;
    [[nodiscard]] std::uint64_t totalBytes() const;
    [[nodiscard]] const ManifestEntry* find(const std::string& path) const;
    // "LUMEN-MANIFEST 1" header, label line, then path<TAB>size<TAB>sha256.
    // Paths/labels containing TAB/newline make serialize() return empty.
    [[nodiscard]] std::string serialize() const;
    static std::optional<Manifest> parse(const std::string& text);
};
Manifest buildManifest(
    const std::string& label,
    const std::map<std::string, std::vector<std::uint8_t>>& files);
struct FixityReport {
    std::vector<std::string> ok, missing, mismatched, extra;
    [[nodiscard]] bool clean() const {
        return missing.empty() && mismatched.empty() && extra.empty();
    }
};
FixityReport verifyManifest(
    const Manifest& manifest,
    const std::map<std::string, std::vector<std::uint8_t>>& files);

// ---- sidecar metadata -----------------------------------------------------------------
using Sidecar = std::map<std::string, std::string>;
// key=value lines; \, =, newline and CR are backslash-escaped in both parts.
std::string serializeSidecar(const Sidecar& sidecar);
std::optional<Sidecar> parseSidecar(const std::string& text);
struct SidecarMerge {
    Sidecar merged;
    std::vector<std::string> conflicts;  // keys present in both, values differ
};
// Overlay wins; identical values are not conflicts.
SidecarMerge mergeSidecars(const Sidecar& base, const Sidecar& overlay);

// ---- version graph ----------------------------------------------------------------------
struct VersionNode {
    std::string id, parentId, label;  // parentId empty = root
    bool operator==(const VersionNode&) const = default;
};
class VersionGraph {
public:
    // False on empty/duplicate id. Parent may be added later (validate flags).
    bool add(VersionNode node);
    [[nodiscard]] const VersionNode* find(const std::string& id) const;
    [[nodiscard]] std::size_t size() const { return nodes_.size(); }
    [[nodiscard]] std::vector<std::string> validate() const;  // missing/cycle
    // Ancestor ids from parent up to root (excludes id itself); stops safely
    // on missing parents / cycles.
    [[nodiscard]] std::vector<std::string> ancestors(const std::string& id) const;
    [[nodiscard]] bool isAncestor(const std::string& anc,
                                  const std::string& id) const;
    [[nodiscard]] std::optional<std::string> commonAncestor(
        const std::string& a, const std::string& b) const;
    [[nodiscard]] std::vector<std::string> children(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> roots() const;
    [[nodiscard]] std::string serialize() const;  // id<TAB>parent<TAB>label
    static std::optional<VersionGraph> parse(const std::string& text);

private:
    std::vector<VersionNode> nodes_;
};

// ---- review annotations --------------------------------------------------------------------
enum class Severity { Note, Minor, Major, Blocker };
std::string toString(Severity s);
std::optional<Severity> severityFromString(const std::string& s);
struct Annotation {
    std::string id;
    double timeSec = 0;
    std::string author, text;
    Severity severity = Severity::Note;
    bool resolved = false;
    bool operator==(const Annotation&) const = default;
};
class ReviewNotes {
public:
    bool add(Annotation note);  // false on empty/duplicate id or timeSec < 0
    bool resolve(const std::string& id, bool resolved = true);
    bool remove(const std::string& id);
    [[nodiscard]] std::size_t size() const { return notes_.size(); }
    [[nodiscard]] std::vector<Annotation> inRange(double beginSec,
                                                  double endSec) const;
    [[nodiscard]] std::size_t openCount(Severity minSeverity) const;
    // Sorted by time then id. CSV with RFC-4180 quoting.
    [[nodiscard]] std::string exportCsv() const;
    [[nodiscard]] std::string serialize() const;
    static std::optional<ReviewNotes> parse(const std::string& text);

private:
    std::vector<Annotation> notes_;
};
struct ApprovalGate {
    bool approved = false;
    std::vector<std::string> blockers;  // reasons, empty when approved
};
// Approved iff no open Major/Blocker notes and every required approver is in
// approvals (case-sensitive, duplicates ignored).
ApprovalGate evaluateApproval(const ReviewNotes& notes,
                              const std::vector<std::string>& requiredApprovers,
                              const std::vector<std::string>& approvals);

// ---- retention (suggest-only) -----------------------------------------------------------------
enum class RetentionAction { Keep, MigrateFormat, ArchiveReview, DeleteReview };
std::string toString(RetentionAction a);
struct AssetInfo {
    double ageDays = 0, lastAccessDaysAgo = 0;
    std::uint64_t sizeBytes = 0;
    bool legalHold = false, formatObsolete = false, hasVerifiedCopy = false;
};
struct RetentionAdvice {
    RetentionAction action = RetentionAction::Keep;
    double confidence01 = 0;
    std::string reason;
};
// Legal hold always wins (Keep). Nothing is ever deleted by this layer.
RetentionAdvice suggestRetention(const AssetInfo& asset);

} // namespace lumen::media8

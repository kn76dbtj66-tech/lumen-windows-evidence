#pragma once
// Line diff, unified-diff patches and three-way merge: the review
// substrate under show-file changes, AI proposals ("show me exactly what
// would change"), Teach corrections and multi-operator edits. Pure logic,
// no I/O, no physical output (demo mode only). Applying a patch verifies
// every context/deleted line and is all-or-nothing: a stale patch throws
// naming the mismatch instead of half-applying.
#include <cstddef>
#include <string>
#include <vector>

namespace lumen::core7 {

using Lines = std::vector<std::string>;

// Split on '\n' (a trailing '\r' per line is stripped, so CRLF files diff
// cleanly); a final newline does not create a phantom empty line, but
// interior blank lines are kept. "" -> {}. joinLines is the inverse for
// text that ended with a newline (the show-file convention).
Lines splitLines(const std::string& text);
std::string joinLines(const Lines& lines, bool trailingNewline = true);

enum class DiffOpKind { Equal, Delete, Insert };
struct DiffOp {
    DiffOpKind kind = DiffOpKind::Equal;
    std::string text;
    // 0-based index into the old / new document, -1 when not applicable.
    long long oldIndex = -1;
    long long newIndex = -1;
    bool operator==(const DiffOp&) const = default;
};

// Minimal edit script (LCS-based; common prefix/suffix trimmed first).
// Deterministic: at a tie, deletions precede insertions. Throws
// std::invalid_argument if the differing middle is so large that the
// quadratic table would exceed the documented cell budget (25M cells) --
// refusing beats exhausting memory on a pathological input.
std::vector<DiffOp> diffLines(const Lines& oldLines, const Lines& newLines);

// Replays ops over oldLines, verifying Equal/Delete lines match exactly
// and every old line is consumed once. Throws on any mismatch.
Lines applyDiff(const Lines& oldLines, const std::vector<DiffOp>& ops);

struct DiffStats {
    std::size_t added = 0, deleted = 0, equal = 0;
    double similarity = 1.0; // 2*equal/(old+new); 1 when both empty
};
DiffStats diffStats(const std::vector<DiffOp>& ops);

struct DiffHunk {
    std::size_t oldStart = 0; // 0-based first old line covered
    std::size_t oldCount = 0;
    std::size_t newStart = 0;
    std::size_t newCount = 0;
    std::vector<DiffOp> lines; // Equal/Delete/Insert, in order
    bool operator==(const DiffHunk&) const = default;
};

// Groups ops into hunks with `context` equal lines around each change;
// changes closer than 2*context merge into one hunk. No changes -> {}.
std::vector<DiffHunk> makeHunks(const std::vector<DiffOp>& ops, std::size_t context = 3);

// Unified diff text ("--- label" / "+++ label" / "@@ -a,b +c,d @@" with
// 1-based starts, counts always written). Identical inputs -> "".
std::string formatUnified(const Lines& oldLines, const Lines& newLines,
                          const std::string& oldLabel = "a",
                          const std::string& newLabel = "b", std::size_t context = 3);
// Strict inverse of formatUnified (labels ignored, "\ No newline" marker
// lines tolerated). Malformed headers/counts/prefixes throw naming the
// offending line.
std::vector<DiffHunk> parseUnified(const std::string& text);
// Verifies hunk positions and context against oldLines, returns the new
// document; throws (changing nothing -- it is a pure function) on a
// stale or overlapping patch.
Lines applyUnified(const Lines& oldLines, const std::vector<DiffHunk>& hunks);
Lines applyUnified(const Lines& oldLines, const std::string& patchText);

struct MergeConflict {
    std::size_t baseStart = 0; // 0-based first base line in conflict
    Lines base, ours, theirs;  // the three versions of the region
    bool operator==(const MergeConflict&) const = default;
};
struct MergeResult {
    Lines lines; // conflicts embedded as <<<<<<< / ======= / >>>>>>> blocks
    std::vector<MergeConflict> conflicts;
    [[nodiscard]] bool clean() const { return conflicts.empty(); }
};

// Three-way merge: non-overlapping edits from both sides combine,
// identical edits apply once, one-sided edits win, overlapping differing
// edits (including edit-vs-delete and rival insertions at one point)
// become conflicts -- never a silent pick.
MergeResult merge3(const Lines& base, const Lines& ours, const Lines& theirs,
                   const std::string& oursLabel = "ours",
                   const std::string& theirsLabel = "theirs");

} // namespace lumen::core7

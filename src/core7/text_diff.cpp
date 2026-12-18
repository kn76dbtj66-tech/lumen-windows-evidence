#include "lumen/core7/text_diff.hpp"

#include <algorithm>
#include <cstdint>
#include <stdexcept>

namespace lumen::core7 {
namespace {

[[noreturn]] void fail(const std::string& msg) { throw std::invalid_argument("diff: " + msg); }

struct Change {
    std::size_t start = 0, end = 0; // base range [start,end); start==end = insertion
    Lines replacement;
};

std::vector<Change> changesOf(const Lines& base, const Lines& side) {
    // Group contiguous non-equal ops into one change over a base range.
    std::vector<Change> out;
    bool open = false;
    Change cur;
    std::size_t basePos = 0;
    for (const DiffOp& op : diffLines(base, side)) {
        if (op.kind == DiffOpKind::Equal) {
            if (open) { out.push_back(std::move(cur)); cur = Change{}; open = false; }
            ++basePos;
        } else if (op.kind == DiffOpKind::Delete) {
            if (!open) { cur = Change{basePos, basePos, {}}; open = true; }
            cur.end = ++basePos;
        } else { // Insert at basePos
            if (!open) { cur = Change{basePos, basePos, {}}; open = true; }
            cur.replacement.push_back(op.text);
        }
    }
    if (open) out.push_back(std::move(cur));
    return out;
}

// Version of base[s,e) after applying `changes` (all inside [s,e], or
// insertions exactly at s when e==s / at the region start).
Lines regionVersion(const Lines& base, std::size_t s, std::size_t e,
                    const std::vector<Change>& changes) {
    Lines out;
    std::size_t pos = s;
    for (const Change& c : changes) {
        while (pos < c.start) out.push_back(base[pos++]);
        out.insert(out.end(), c.replacement.begin(), c.replacement.end());
        pos = std::max(pos, c.end);
    }
    while (pos < e) out.push_back(base[pos++]);
    return out;
}

} // namespace

Lines splitLines(const std::string& text) {
    Lines out;
    std::size_t start = 0;
    while (start < text.size()) {
        const std::size_t nl = text.find('\n', start);
        std::string line = text.substr(start, nl == std::string::npos ? nl : nl - start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        out.push_back(std::move(line));
        if (nl == std::string::npos) break;
        start = nl + 1;
    }
    return out;
}

std::string joinLines(const Lines& lines, bool trailingNewline) {
    std::string out;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i) out += '\n';
        out += lines[i];
    }
    if (trailingNewline && !lines.empty()) out += '\n';
    return out;
}

std::vector<DiffOp> diffLines(const Lines& oldLines, const Lines& newLines) {
    std::size_t prefix = 0;
    while (prefix < oldLines.size() && prefix < newLines.size() &&
           oldLines[prefix] == newLines[prefix])
        ++prefix;
    std::size_t suffix = 0;
    while (suffix < oldLines.size() - prefix && suffix < newLines.size() - prefix &&
           oldLines[oldLines.size() - 1 - suffix] == newLines[newLines.size() - 1 - suffix])
        ++suffix;
    const std::size_t n = oldLines.size() - prefix - suffix;
    const std::size_t m = newLines.size() - prefix - suffix;
    constexpr std::size_t kMaxCells = 25'000'000;
    if (n != 0 && m > kMaxCells / n)
        fail("documents too large to diff (" + std::to_string(n) + "x" + std::to_string(m) +
             " differing lines exceeds cell budget)");

    // LCS lengths over the differing middle, row-major (n+1) x (m+1).
    std::vector<std::uint32_t> dp((n + 1) * (m + 1), 0);
    auto at = [&](std::size_t i, std::size_t j) -> std::uint32_t& { return dp[i * (m + 1) + j]; };
    for (std::size_t i = n; i-- > 0;)
        for (std::size_t j = m; j-- > 0;)
            at(i, j) = oldLines[prefix + i] == newLines[prefix + j]
                           ? at(i + 1, j + 1) + 1
                           : std::max(at(i + 1, j), at(i, j + 1));

    std::vector<DiffOp> ops;
    for (std::size_t i = 0; i < prefix; ++i)
        ops.push_back(DiffOp{DiffOpKind::Equal, oldLines[i], static_cast<long long>(i),
                             static_cast<long long>(i)});
    std::size_t i = 0, j = 0;
    while (i < n || j < m) {
        if (i < n && j < m && oldLines[prefix + i] == newLines[prefix + j]) {
            ops.push_back(DiffOp{DiffOpKind::Equal, oldLines[prefix + i],
                                 static_cast<long long>(prefix + i),
                                 static_cast<long long>(prefix + j)});
            ++i; ++j;
        } else if (j < m && (i == n || at(i, j + 1) > at(i + 1, j))) {
            ops.push_back(DiffOp{DiffOpKind::Insert, newLines[prefix + j], -1,
                                 static_cast<long long>(prefix + j)});
            ++j;
        } else { // delete wins ties: deletions precede insertions
            ops.push_back(DiffOp{DiffOpKind::Delete, oldLines[prefix + i],
                                 static_cast<long long>(prefix + i), -1});
            ++i;
        }
    }
    for (std::size_t s = 0; s < suffix; ++s) {
        const std::size_t oi = oldLines.size() - suffix + s;
        const std::size_t ni = newLines.size() - suffix + s;
        ops.push_back(DiffOp{DiffOpKind::Equal, oldLines[oi], static_cast<long long>(oi),
                             static_cast<long long>(ni)});
    }
    return ops;
}

Lines applyDiff(const Lines& oldLines, const std::vector<DiffOp>& ops) {
    Lines out;
    std::size_t pos = 0;
    for (const DiffOp& op : ops) {
        if (op.kind == DiffOpKind::Insert) {
            out.push_back(op.text);
            continue;
        }
        if (pos >= oldLines.size())
            fail("patch consumes past end of document at '" + op.text + "'");
        if (oldLines[pos] != op.text)
            fail("patch mismatch at old line " + std::to_string(pos + 1) + ": expected '" +
                 op.text + "', found '" + oldLines[pos] + "'");
        if (op.kind == DiffOpKind::Equal) out.push_back(op.text);
        ++pos;
    }
    if (pos != oldLines.size())
        fail("patch leaves " + std::to_string(oldLines.size() - pos) + " old lines unconsumed");
    return out;
}

DiffStats diffStats(const std::vector<DiffOp>& ops) {
    DiffStats s;
    for (const DiffOp& op : ops) {
        if (op.kind == DiffOpKind::Insert) ++s.added;
        else if (op.kind == DiffOpKind::Delete) ++s.deleted;
        else ++s.equal;
    }
    const std::size_t total = 2 * s.equal + s.added + s.deleted;
    s.similarity = total == 0 ? 1.0 : static_cast<double>(2 * s.equal) / static_cast<double>(total);
    return s;
}

std::vector<DiffHunk> makeHunks(const std::vector<DiffOp>& ops, std::size_t context) {
    std::vector<std::size_t> changed;
    for (std::size_t i = 0; i < ops.size(); ++i)
        if (ops[i].kind != DiffOpKind::Equal) changed.push_back(i);
    if (changed.empty()) return {};
    std::vector<DiffHunk> hunks;
    std::size_t groupFirst = changed.front(), groupLast = changed.front();
    auto emit = [&](std::size_t first, std::size_t last) {
        const std::size_t from = first > context ? first - context : 0;
        const std::size_t to = std::min(ops.size(), last + context + 1);
        DiffHunk h;
        // old/new start = count of consuming ops before `from`.
        for (std::size_t i = 0; i < from; ++i) {
            if (ops[i].kind != DiffOpKind::Insert) ++h.oldStart;
            if (ops[i].kind != DiffOpKind::Delete) ++h.newStart;
        }
        for (std::size_t i = from; i < to; ++i) {
            h.lines.push_back(ops[i]);
            if (ops[i].kind != DiffOpKind::Insert) ++h.oldCount;
            if (ops[i].kind != DiffOpKind::Delete) ++h.newCount;
        }
        hunks.push_back(std::move(h));
    };
    for (std::size_t idx = 1; idx < changed.size(); ++idx) {
        if (changed[idx] - groupLast - 1 > 2 * context) {
            emit(groupFirst, groupLast);
            groupFirst = changed[idx];
        }
        groupLast = changed[idx];
    }
    emit(groupFirst, groupLast);
    return hunks;
}

std::string formatUnified(const Lines& oldLines, const Lines& newLines,
                          const std::string& oldLabel, const std::string& newLabel,
                          std::size_t context) {
    const auto hunks = makeHunks(diffLines(oldLines, newLines), context);
    if (hunks.empty()) return {};
    std::string out = "--- " + oldLabel + "\n+++ " + newLabel + "\n";
    for (const DiffHunk& h : hunks) {
        // Unified convention: a zero-count range starts at the line before.
        const std::size_t oStart = h.oldCount == 0 ? h.oldStart : h.oldStart + 1;
        const std::size_t nStart = h.newCount == 0 ? h.newStart : h.newStart + 1;
        out += "@@ -" + std::to_string(oStart) + "," + std::to_string(h.oldCount) + " +" +
               std::to_string(nStart) + "," + std::to_string(h.newCount) + " @@\n";
        for (const DiffOp& op : h.lines) {
            out += op.kind == DiffOpKind::Equal ? ' ' : op.kind == DiffOpKind::Delete ? '-' : '+';
            out += op.text;
            out += '\n';
        }
    }
    return out;
}

std::vector<DiffHunk> parseUnified(const std::string& text) {
    const Lines lines = splitLines(text);
    std::vector<DiffHunk> hunks;
    std::size_t i = 0;
    auto parseRange = [&](const std::string& tok, char sign, std::size_t& start,
                          std::size_t& count) {
        if (tok.empty() || tok[0] != sign) fail("bad hunk range '" + tok + "'");
        const std::size_t comma = tok.find(',');
        try {
            std::size_t used = 0;
            const long long s = std::stoll(tok.substr(1, comma == std::string::npos
                                                             ? std::string::npos
                                                             : comma - 1),
                                           &used);
            if (used != (comma == std::string::npos ? tok.size() - 1 : comma - 1) || s < 0)
                fail("bad hunk range '" + tok + "'");
            long long c = 1;
            if (comma != std::string::npos) {
                c = std::stoll(tok.substr(comma + 1), &used);
                if (used != tok.size() - comma - 1 || c < 0) fail("bad hunk range '" + tok + "'");
            }
            count = static_cast<std::size_t>(c);
            // Invert formatUnified's zero-count convention.
            start = count == 0 ? static_cast<std::size_t>(s)
                               : (s == 0 ? fail("hunk start 0 with nonzero count"), 0
                                         : static_cast<std::size_t>(s - 1));
        } catch (const std::exception&) {
            fail("bad hunk range '" + tok + "'");
        }
    };
    while (i < lines.size()) {
        const std::string& line = lines[i];
        if (line.rfind("--- ", 0) == 0 || line.rfind("+++ ", 0) == 0) { ++i; continue; }
        if (line.rfind("@@ ", 0) != 0)
            fail("expected hunk header at patch line " + std::to_string(i + 1) + ": '" + line + "'");
        // "@@ -a,b +c,d @@" (trailing section heading after second @@ allowed)
        std::vector<std::string> toks;
        std::size_t p = 0;
        while (p < line.size()) {
            const std::size_t sp = line.find(' ', p);
            toks.push_back(line.substr(p, sp == std::string::npos ? sp : sp - p));
            if (sp == std::string::npos) break;
            p = sp + 1;
        }
        if (toks.size() < 4 || toks[0] != "@@" || toks[3] != "@@")
            fail("malformed hunk header: '" + line + "'");
        DiffHunk h;
        parseRange(toks[1], '-', h.oldStart, h.oldCount);
        parseRange(toks[2], '+', h.newStart, h.newCount);
        ++i;
        std::size_t oldSeen = 0, newSeen = 0;
        while (oldSeen < h.oldCount || newSeen < h.newCount) {
            if (i >= lines.size()) fail("patch ends inside hunk");
            const std::string& l = lines[i++];
            if (l.rfind("\\ ", 0) == 0) continue; // "\ No newline at end of file"
            if (l.empty()) fail("blank patch line inside hunk (missing prefix)");
            DiffOp op;
            op.text = l.substr(1);
            if (l[0] == ' ') { op.kind = DiffOpKind::Equal; ++oldSeen; ++newSeen; }
            else if (l[0] == '-') { op.kind = DiffOpKind::Delete; ++oldSeen; }
            else if (l[0] == '+') { op.kind = DiffOpKind::Insert; ++newSeen; }
            else fail("bad patch line prefix in '" + l + "'");
            if (oldSeen > h.oldCount || newSeen > h.newCount)
                fail("hunk body exceeds declared counts");
            op.oldIndex = op.kind == DiffOpKind::Insert
                              ? -1
                              : static_cast<long long>(h.oldStart + oldSeen - 1);
            op.newIndex = op.kind == DiffOpKind::Delete
                              ? -1
                              : static_cast<long long>(h.newStart + newSeen - 1);
            h.lines.push_back(std::move(op));
        }
        hunks.push_back(std::move(h));
    }
    return hunks;
}

Lines applyUnified(const Lines& oldLines, const std::vector<DiffHunk>& hunks) {
    Lines out;
    std::size_t pos = 0;
    for (const DiffHunk& h : hunks) {
        if (h.oldStart < pos) fail("overlapping or out-of-order hunks");
        if (h.oldStart > oldLines.size()) fail("hunk starts past end of document");
        while (pos < h.oldStart) out.push_back(oldLines[pos++]);
        for (const DiffOp& op : h.lines) {
            if (op.kind == DiffOpKind::Insert) { out.push_back(op.text); continue; }
            if (pos >= oldLines.size() || oldLines[pos] != op.text)
                fail("patch mismatch at old line " + std::to_string(pos + 1) + ": expected '" +
                     op.text + "'" +
                     (pos < oldLines.size() ? ", found '" + oldLines[pos] + "'" : " (end of file)"));
            if (op.kind == DiffOpKind::Equal) out.push_back(op.text);
            ++pos;
        }
    }
    while (pos < oldLines.size()) out.push_back(oldLines[pos++]);
    return out;
}

Lines applyUnified(const Lines& oldLines, const std::string& patchText) {
    return applyUnified(oldLines, parseUnified(patchText));
}

MergeResult merge3(const Lines& base, const Lines& ours, const Lines& theirs,
                   const std::string& oursLabel, const std::string& theirsLabel) {
    const std::vector<Change> oc = changesOf(base, ours);
    const std::vector<Change> tc = changesOf(base, theirs);
    MergeResult result;
    std::size_t oi = 0, ti = 0, pos = 0;
    while (oi < oc.size() || ti < tc.size()) {
        std::size_t start = base.size();
        if (oi < oc.size()) start = std::min(start, oc[oi].start);
        if (ti < tc.size()) start = std::min(start, tc[ti].start);
        while (pos < start) result.lines.push_back(base[pos++]);
        // Grow one region: changes starting at `start`, plus any change
        // overlapping the region as it expands.
        std::size_t end = start;
        std::vector<Change> oRegion, tRegion;
        bool grew = true;
        while (grew) {
            grew = false;
            while (oi < oc.size() && (oc[oi].start == start || oc[oi].start < end)) {
                end = std::max(end, oc[oi].end);
                oRegion.push_back(oc[oi++]);
                grew = true;
            }
            while (ti < tc.size() && (tc[ti].start == start || tc[ti].start < end)) {
                end = std::max(end, tc[ti].end);
                tRegion.push_back(tc[ti++]);
                grew = true;
            }
        }
        const Lines baseSlice(base.begin() + static_cast<long>(start),
                              base.begin() + static_cast<long>(end));
        const Lines oVer = regionVersion(base, start, end, oRegion);
        const Lines tVer = regionVersion(base, start, end, tRegion);
        if (oVer == tVer) {
            result.lines.insert(result.lines.end(), oVer.begin(), oVer.end());
        } else if (oVer == baseSlice) {
            result.lines.insert(result.lines.end(), tVer.begin(), tVer.end());
        } else if (tVer == baseSlice) {
            result.lines.insert(result.lines.end(), oVer.begin(), oVer.end());
        } else {
            result.conflicts.push_back(MergeConflict{start, baseSlice, oVer, tVer});
            result.lines.push_back("<<<<<<< " + oursLabel);
            result.lines.insert(result.lines.end(), oVer.begin(), oVer.end());
            result.lines.push_back("=======");
            result.lines.insert(result.lines.end(), tVer.begin(), tVer.end());
            result.lines.push_back(">>>>>>> " + theirsLabel);
        }
        pos = end;
    }
    while (pos < base.size()) result.lines.push_back(base[pos++]);
    return result;
}

} // namespace lumen::core7

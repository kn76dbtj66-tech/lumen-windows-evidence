#pragma once
// Corrupted show repair: tolerant JSON recovery + semantic fixing.
//
// Two layers, both reported issue-by-issue (nothing is silently changed):
//  1. Syntax: BOM, trailing commas/garbage, NaN/Infinity literals, raw
//     control chars in strings, single-quoted strings, unterminated
//     string/array/object (crash mid-save truncation) — repaired by a
//     tolerant parser that recovers every complete value it can.
//  2. Semantics (show-shaped): missing name/version/fixtures/cues filled
//     with defaults, duplicate/missing fixture ids renumbered, universe and
//     DMX address clamped into range, channel values clamped 0..255,
//     negative fade times clamped to 0, wrong-typed fields replaced.
// repairFile never overwrites the input; the original stays for forensics.
#include "lumen/reliability/common.hpp"

namespace lumen::reliability {

enum class Severity { Info, Warning, Error };

struct RepairIssue {
    Severity severity = Severity::Warning;
    std::string code;    // stable machine code, e.g. "truncated", "dup-id"
    std::string message; // human explanation
    std::string action;  // what repair did (empty in analyze-only mode)
};

struct RepairOptions {
    bool fillDefaults = true;
    bool clampRanges = true;
    bool renumberDuplicateIds = true;
    int maxUniverse = 32768;
};

struct RepairResult {
    bool ok = false;          // a usable show object was recovered
    std::string error;        // set when nothing recoverable was found
    std::string repairedText; // pretty JSON (empty when !ok)
    bool changed = false;     // repairedText differs semantically/textually
    std::vector<RepairIssue> issues;
    [[nodiscard]] int count(Severity s) const;
};

RepairResult analyzeShow(const std::string& text); // report only, no output
RepairResult repairShow(const std::string& text,
                        const RepairOptions& options = {});
// Reads inPath, writes repaired JSON to outPath (must differ from inPath).
RepairResult repairShowFile(const std::string& inPath,
                            const std::string& outPath,
                            const RepairOptions& options = {});

} // namespace lumen::reliability

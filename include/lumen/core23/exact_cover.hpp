#pragma once
// LUMEN core23 — exact cover (Algorithm-X style backtracking).
// Substrate under "choose fixture/cue rows so every requirement
// element is covered exactly once — no gaps, no double-cover"
// (e.g. every stage zone lit by exactly one chosen look, every
// channel slot claimed once). core22 budget optimizer selects
// under caps and core19 matching pairs things up; neither can
// state or prove an exact cover, count how many exist, or prove
// none does. Pure logic, no Qt, no I/O, **no physical output**
// (demo mode only): elements/rows are caller planning names.
//
// Honesty rules:
//  * solve() enumerates solutions up to a caller cap and says so:
//    countCapped=true means "at least this many", never a total.
//    Status is NoSolution / Unique / Multiple derived only from
//    a complete search or from finding a second solution — a
//    capped count of 1 with cap 1 is reported Unique only if the
//    search actually exhausted; otherwise status is Multiple is
//    NOT claimed either: see `exhausted`. Precisely: status is
//    exact when exhausted or when >=2 solutions were found.
//  * Mandatory rows are always in; if two mandatory rows overlap
//    (or a mandatory row exists but the rest cannot complete)
//    the answer is NoSolution naming the conflict — mandatory
//    rows are never silently dropped. Blocked rows are what-if
//    exclusions. A row cannot be both.
//  * Empty rows are refused (they can never belong to an exact
//    cover; accepting them would pad solution counts). Unknown /
//    duplicate ids, duplicate elements inside a row, removing an
//    element still referenced by a row, and cap overflows throw
//    atomically. Search past the node cap throws rather than
//    returning a partial count dressed as a total.
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "lumen/core/json.hpp"

namespace lumen::core23 {

struct ExactCoverStats {
    std::uint64_t elementsAdded = 0, elementsRemoved = 0;
    std::uint64_t rowsAdded = 0, rowsRemoved = 0;
    std::uint64_t queries = 0, rejected = 0;
};

struct ExactCoverRow {
    std::string id;
    std::vector<std::string> elements;  // sorted, unique, non-empty
    bool mandatory = false;
    bool blocked = false;
};

enum class CoverStatus { NoSolution, Unique, Multiple, UnknownCapped };

struct ExactCoverResult {
    CoverStatus status = CoverStatus::NoSolution;
    // First solution found (sorted row ids; mandatory included).
    // Empty when no solution was found. Note: an exact cover of
    // zero elements is the empty selection, status Unique.
    std::vector<std::string> firstSolution;
    std::uint64_t solutionsFound = 0;  // <= maxSolutions
    std::uint64_t maxSolutions = 0;
    bool countCapped = false;  // stopped at cap; total may be higher
    bool exhausted = false;    // search space fully explored
    std::uint64_t nodesVisited = 0;
    // Non-empty only when mandatory rows overlap: the sorted ids
    // of mandatory rows sharing at least one element.
    std::vector<std::string> mandatoryConflict;
};

class ExactCover {
public:
    static constexpr std::size_t kMaxElements = 256;
    static constexpr std::size_t kMaxRows = 1024;
    static constexpr std::size_t kMaxIdLen = 128;
    static constexpr std::uint64_t kMaxSolutionsCap = 10000;
    static constexpr std::uint64_t kMaxSearchNodes = 2000000;

    void addElement(const std::string& id);
    void removeElement(const std::string& id);  // throws if referenced
    void addRow(const std::string& id,
                std::vector<std::string> elements,
                bool mandatory = false, bool blocked = false);
    void removeRow(const std::string& id);
    void setMandatory(const std::string& id, bool on);
    void setBlocked(const std::string& id, bool on);
    [[nodiscard]] bool hasElement(const std::string& id) const;
    [[nodiscard]] bool hasRow(const std::string& id) const;
    [[nodiscard]] std::vector<std::string> elements() const;  // sorted
    [[nodiscard]] std::vector<ExactCoverRow> rows() const;    // sorted
    [[nodiscard]] std::size_t elementCount() const { return elements_.size(); }
    [[nodiscard]] std::size_t rowCount() const { return rows_.size(); }

    // Enumerate up to maxSolutions (1..kMaxSolutionsCap) exact
    // covers. Deterministic: MRV element choice (fewest available
    // rows, ties by sorted element id), rows tried in sorted id
    // order, so firstSolution is reproducible.
    [[nodiscard]] ExactCoverResult solve(std::uint64_t maxSolutions = 2) const;
    // Is `selected` an exact cover (every element exactly once,
    // all mandatory rows in, no blocked/unknown/duplicate rows)?
    // Does not claim uniqueness or optimality.
    [[nodiscard]] bool verifySolution(
        const std::vector<std::string>& selected) const;
    // Re-solve with the result's cap and compare every field.
    [[nodiscard]] bool verifyResult(const ExactCoverResult& r) const;

    void clear();
    [[nodiscard]] ExactCoverStats stats() const { return stats_; }
    [[nodiscard]] std::string explain() const;
    [[nodiscard]] core::json::Value toJson() const;
    static ExactCover fromJson(const core::json::Value& v);

private:
    [[noreturn]] void reject(const std::string& msg) const;
    void requireId(const std::string& id, const char* what) const;
    ExactCoverRow& findRow(const std::string& id);
    const ExactCoverRow& findRow(const std::string& id) const;
    std::vector<std::string> elements_;  // sorted
    std::vector<ExactCoverRow> rows_;    // sorted by id
    mutable ExactCoverStats stats_;
};

}  // namespace lumen::core23

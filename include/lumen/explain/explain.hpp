#pragma once
// S29.03 Explainability: Director decision journal, replay & "why".
// Deterministic recorded decisions only. SIM seeds are labelled simulated;
// no AI model is claimed or invoked. Demo/virtual only, no output path.
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <vector>

namespace lumen::explain {

enum class Error { None, InvalidArgument, OutOfRange, Empty, NotFound };
const char* errorName(Error e);

enum class Kind { Intent, Palette, Movement, Intensity, Effect, Safety };
enum class Section { Unknown, Intro, Verse, Build, Drop, Break, Outro };
const char* kindName(Kind k);
const char* sectionName(Section s);
bool kindFromName(const std::string& n, Kind& out);
bool sectionFromName(const std::string& n, Section& out);

struct Inputs {
    double timestampSec = 0.0;
    Section section = Section::Unknown;
    double beatPhase = 0.0;    // 0..1 within the beat
    double bpm = 0.0;          // 0 = unknown, else 20..300
    double energy = 0.0;       // 0..1
    double confidence = 0.0;   // 0..1
};
struct Alternative { std::string intent; double score = 0.0; };  // score 0..1
struct Constraint {
    std::string name;
    std::string detail;
    bool safetyClamp = false;
    bool hasValues = false;
    double before = 0.0, after = 0.0;
};
struct Factor { std::string name; double contribution = 0.0; std::string detail; };

struct Decision {
    std::uint64_t id = 0;              // assigned by Journal::record
    Kind kind = Kind::Intent;
    Inputs inputs;
    std::string chosenIntent;
    double chosenScore = 0.0;          // 0..1
    std::vector<Alternative> alternatives;
    std::vector<Constraint> constraints;
    std::vector<Factor> factors;
    bool simulated = true;             // honest provenance label
    std::string source = "sim";        // e.g. "sim", "director"
};

struct Filter {
    std::optional<Kind> kind;
    std::optional<Section> section;
    double minConfidence = 0.0;        // 0..1
    bool safetyClampsOnly = false;
};

struct Explanation {
    std::uint64_t id = 0;
    std::string summary;
    std::vector<Factor> topFactors;    // |contribution| descending
    std::string runnerUp;              // empty if no alternative recorded
    double margin = 0.0;               // chosen - best alternative
    std::vector<std::string> constraintNotes;
    // Additive-contribution counterfactual: how far the top factor would
    // have to fall (all else equal) for the runner-up to win, plus a
    // linear-proportionality estimate of the matching input change.
    std::string counterfactual;
    double counterfactualFactorDelta = 0.0;
};

struct Stats {
    std::size_t size = 0, dropped = 0, safetyClamps = 0;
    double avgConfidence = 0.0, avgMargin = 0.0;
};

class Journal {
public:
    explicit Journal(std::size_t capacity = 512);
    std::size_t capacity() const { return capacity_; }
    std::size_t size() const { return entries_.size(); }
    std::size_t dropped() const { return dropped_; }
    Error setCapacity(std::size_t capacity);   // evicts oldest beyond cap

    // Validates, assigns the next id, appends; ring-evicts oldest at cap.
    // Timestamps must be non-decreasing. Cursor follows the new entry
    // only if it was already at the newest filtered entry (live tail).
    Error record(Decision d, std::uint64_t& idOut);
    // Deterministic labelled-SIM seed decisions (no model). Appends count.
    Error seedSimulated(std::size_t count = 8);

    const std::deque<Decision>& entries() const { return entries_; }
    Error byId(std::uint64_t id, Decision& out) const;
    void clear();

    // Replay cursor over the filtered view.
    Error setFilter(Filter f);
    const Filter& filter() const { return filter_; }
    std::vector<std::size_t> filteredIndices() const;
    std::size_t filteredCount() const { return filteredIndices().size(); }
    // Position within filtered view, or -1 when nothing matches.
    long cursorPos() const;
    Error current(Decision& out) const;        // Empty if no match
    Error stepForward();                       // OutOfRange at the end
    Error stepBack();                          // OutOfRange at the start
    Error jumpToFiltered(std::size_t pos);     // OutOfRange past the end
    Error jumpToId(std::uint64_t id);          // NotFound / filtered out
    Error jumpToLatest();

    Error explain(std::uint64_t id, Explanation& out) const;
    Error explainCurrent(Explanation& out) const;
    Stats stats() const;
    std::string exportJson() const;
    std::string exportText() const;
    std::string decisionJson(const Decision& d) const;

private:
    std::size_t capacity_;
    std::deque<Decision> entries_;
    std::uint64_t nextId_ = 1;
    std::size_t dropped_ = 0;
    Filter filter_;
    std::optional<std::uint64_t> cursorId_;
    bool matches(const Decision& d) const;
};

}  // namespace lumen::explain

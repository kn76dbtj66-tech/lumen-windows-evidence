#pragma once
// Console slice: programmer, presets, cues/sequences, executors and an
// original command-line language.
//
// ---------------------------------------------------------------------------
// COMMAND-LINE GRAMMAR (original LUMEN syntax, case-insensitive keywords)
// ---------------------------------------------------------------------------
//   command      := selection | store | recall | playback | patch | master
//   selection    := "FIX" fixtureList [ "AT" percent ]
//                 | "GROUP" number [ "AT" percent ]
//                 | "AT" percent                       (DIMMER on selection)
//                 | attribute "AT" percent             (e.g. PAN AT 50)
//                 | "CLEAR"                            (clear programmer)
//   fixtureList  := item { ("+" | "-") item }
//   item         := number [ ".." number ]             (range, inclusive)
//   store        := "STORE" "CUE" number [ "SEQ" number ] [ "FADE" seconds ]
//                 | "STORE" "PRESET" number [ "POOL" word ]
//                 | "STORE" "GROUP" number
//   recall       := "PRESET" number | "RECALL" "PRESET" number
//   playback     := ("GO" | "BACK") [ "EXEC" number | "SEQ" number ]
//                 | "GOTO" "CUE" number [ "SEQ" number ]
//                 | "FLASH" "EXEC" number ("ON" | "OFF")
//                 | "FADER" "EXEC" number percent
//   patch        := "PATCH" "FIX" number "PROFILE" word
//                   [ "MODE" word ] [ "UNIVERSE" number ] [ "ADDRESS" number ]
//                 | "UNPATCH" "FIX" number
//   master       := "BLACKOUT" ("ON" | "OFF") | "GM" percent
//   percent      := number 0..100 ; seconds/number := non-negative number
// Examples:  FIX 1..10 AT 50 | FIX 1 + 3 - 2 | STORE CUE 3 | GO EXEC 2
// ---------------------------------------------------------------------------
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::core {

class PatchManager;
class DmxEngine;

// fixtureId -> attribute -> normalized value
using AttributeValues = std::map<int, std::map<std::string, double>>;

class Programmer {
public:
    void select(const std::vector<int>& fixtureIds, bool append = false);
    void deselect(const std::vector<int>& fixtureIds);
    void clearSelection() { selection_.clear(); }
    [[nodiscard]] const std::vector<int>& selection() const { return selection_; }
    [[nodiscard]] bool isSelected(int fixtureId) const;

    // Set attribute on every selected fixture (no-op if selection empty).
    std::size_t setAttribute(const std::string& attribute, double v01);
    void setAttribute(int fixtureId, const std::string& attribute, double v01);
    void releaseAttribute(int fixtureId, const std::string& attribute);
    void clearValues() { values_.clear(); }
    void clear() { selection_.clear(); values_.clear(); }
    [[nodiscard]] std::optional<double> value(int fixtureId, const std::string& attribute) const;
    [[nodiscard]] const AttributeValues& values() const { return values_; }
    void setValues(AttributeValues v) { values_ = std::move(v); }
    [[nodiscard]] bool empty() const { return values_.empty(); }

private:
    std::vector<int> selection_; // selection order preserved
    AttributeValues values_;
};

enum class PresetScope { Global, Selective, Universal };

struct Preset {
    int id = 0;
    std::string name;
    std::string pool = "GENERAL";   // e.g. COLOR, POSITION, BEAM
    PresetScope scope = PresetScope::Selective;
    AttributeValues values;
};

class PresetManager {
public:
    bool store(Preset preset);                 // replaces same pool+id
    bool remove(const std::string& pool, int id);
    [[nodiscard]] const Preset* find(const std::string& pool, int id) const;
    [[nodiscard]] const Preset* findAnyPool(int id) const;
    [[nodiscard]] std::vector<Preset> presets() const;
    [[nodiscard]] std::vector<Preset> pool(const std::string& name) const;
    [[nodiscard]] std::vector<std::string> poolNames() const;
    void setPresets(std::vector<Preset> p);
    // Recall into programmer. Selective: only fixtures in current selection
    // (if selection non-empty); Global/Universal: all stored fixtures.
    std::size_t recall(const Preset& preset, Programmer& programmer) const;

private:
    std::vector<Preset> presets_;
};

struct Cue {
    int number = 1;
    std::string name;
    double fadeIn = 0.0;     // seconds
    double fadeOut = 0.0;
    double delay = 0.0;      // seconds before fade starts
    bool follow = false;     // auto-advance after followTime
    double followTime = 0.0;
    AttributeValues values;
};

class Sequence {
public:
    int id = 1;
    std::string name;
    bool tracking = true;    // true: values track forward; false: cue-only

    void addCue(Cue cue);    // replaces same number, keeps sorted order
    bool removeCue(int number);
    [[nodiscard]] const std::vector<Cue>& cues() const { return cues_; }
    [[nodiscard]] const Cue* cue(int number) const;
    [[nodiscard]] int currentIndex() const { return current_; }
    [[nodiscard]] const Cue* currentCue() const;

    // Playback against a virtual clock (seconds, caller supplied).
    bool go(double now);             // advance (or start at first cue)
    bool back(double now);
    bool gotoCue(int number, double now);
    void release() { current_ = -1; }
    // Handles follow cues; call regularly with the virtual clock.
    void tick(double now);
    // Interpolated output values at time `now` (delay + fade aware).
    [[nodiscard]] AttributeValues valuesAt(double now) const;
    // Fully faded-in values of the current cue (tracking applied).
    [[nodiscard]] AttributeValues settledValues() const;

private:
    AttributeValues trackedValuesUpTo(int index) const;
    void startTransition(double now);

    std::vector<Cue> cues_;
    int current_ = -1;
    double transitionStart_ = 0.0;
    AttributeValues fromValues_;
};

struct Executor {
    int id = 1;
    int page = 1;
    std::string name;
    int sequenceId = 0;      // 0 = unassigned
    double fader = 0.0;      // 0..1
    bool flash = false;
    [[nodiscard]] double effectiveLevel() const { return flash ? 1.0 : fader; }
};

class ExecutorManager {
public:
    bool assign(Executor executor);            // replaces same page+id
    [[nodiscard]] const Executor* find(int page, int id) const;
    [[nodiscard]] std::vector<Executor> executors() const;
    [[nodiscard]] std::vector<Executor> pageExecutors(int page) const;
    bool setFader(int page, int id, double v01);
    bool setFlash(int page, int id, bool on);
    void setCurrentPage(int page) { currentPage_ = page < 1 ? 1 : page; }
    [[nodiscard]] int currentPage() const { return currentPage_; }
    void setExecutors(std::vector<Executor> e);

private:
    std::vector<Executor> executors_;
    int currentPage_ = 1;
};

// Facade tying the console slice together.
struct Console {
    Programmer programmer;
    PresetManager presets;
    std::map<int, Sequence> sequences;   // by sequence id
    ExecutorManager executors;
    int activeSequenceId = 1;
    Sequence& sequence(int id);          // creates on demand
};

struct CommandResult {
    bool ok = false;
    std::string message;
    std::vector<std::string> diagnostics;
};

// Executes the grammar documented at the top of this header.
// patch/engine may be null; commands needing them then fail with diagnostics.
class CommandLine {
public:
    CommandResult execute(const std::string& line, Console& console,
                          PatchManager* patch = nullptr, DmxEngine* engine = nullptr,
                          double nowSeconds = 0.0);
};

} // namespace lumen::core

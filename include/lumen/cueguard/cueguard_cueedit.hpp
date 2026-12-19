#pragma once
// Cue safety guard over the REAL cue list (lumen::cueedit::CueListEditor),
// replacing the guard's own virtual cue model when attached.
//
// Source of truth split, by design:
//  - cueedit owns cue identity (stable id + operator number), order, label
//    and timing (resolved fade-in/out/follow with inheritance);
//  - the guard owns only what cueedit does not model: per-cue safety
//    attributes (strobe Hz, intensity peak, blackout) keyed by the stable
//    cue id, plus the SafetyProfile. Findings come from the unchanged
//    cueguard::evaluate() rules over the projected list.
// Editing the list (add/erase/move/duplicate/renumber/timing) happens in
// cueedit with its own validated intents; the guard sees it live because
// it projects from the editor on every read. Safety-attribute and profile
// intents are validated here.
//
// Unified chronological undo: while attached, undo()/redo() step through
// list edits and guard edits interleaved in the order they happened. The
// guard coordinates the two native snapshot stacks (editor history +
// attrs/profile snapshots): it observes editor history events, records
// its own intents, and dispatches each unified step to the side that owns
// it. A new edit on either side invalidates redo on both. Undo/redo done
// directly on the editor (bypassing the guard) is reconciled from the
// observer events, but the chronological guarantee is for steps taken
// through undo()/redo() here. Attaching seeds the unified stack from the
// editor's existing history (those entries are all list edits, oldest
// first; only the top label is known). Detaching removes the observer
// and resets attrs/profile/history as before.
// Attributes of an erased cue are kept (orphans, not evaluated) so that
// undoing the erase restores the cue with its safety attributes; a
// duplicated cue gets a new stable id and therefore default attributes.
// Virtual model only: no DMX/network/file I/O, TX OFF.
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "lumen/cueedit/cueedit.hpp"
#include "lumen/cueguard/cueguard.hpp"

namespace lumen::cueguard {

struct SafetyAttrs {
    double strobe_hz{0.0};
    double intensity_peak{1.0};
    bool blackout{false};
    friend bool operator==(const SafetyAttrs&, const SafetyAttrs&) = default;
};

// Operator-facing cue id used in findings: "Q<number>" (number trimmed,
// e.g. Q3, Q3.5). Unique because cueedit numbers are unique.
std::string cue_display_id(const cueedit::Cue& cue);

class CueListGuard {
public:
    CueListGuard() = default;
    // Removes the history observer from the editor (no dangling capture).
    ~CueListGuard();
    CueListGuard(const CueListGuard&) = delete;
    CueListGuard& operator=(const CueListGuard&) = delete;
    CueListGuard(CueListGuard&&) = delete;
    CueListGuard& operator=(CueListGuard&&) = delete;

    // Non-owning attach; the editor must outlive the guard (detach first).
    // The editor is mutable: unified undo/redo dispatch into its history
    // and the guard installs its history observer on it (replacing any
    // previous observer; detach clears it). Attaching a different editor
    // resets attrs/profile/history: stable ids are only meaningful within
    // one list. nullptr detaches.
    void attach(cueedit::CueListEditor* editor);
    void detach() { attach(nullptr); }
    bool attached() const { return editor_ != nullptr; }
    const cueedit::CueListEditor* editor() const { return editor_; }

    // Projected guard list: order/label/resolved timing from cueedit,
    // safety attributes from the overlay. Follow mapping: cueedit follow
    // sits on the cue it triggers, guard interval() reads it from the
    // previous cue, so projected cue i carries editor cue i+1's resolved
    // follow (>0 only; 0 = manual GO, interval falls back to fades).
    // Cueedit delay is not projected (guard hang is a different wait);
    // ignoring it shortens intervals, i.e. errs towards flagging.
    CueList project() const;
    Evaluation evaluate() const;

    const SafetyProfile& profile() const { return profile_; }
    SafetyAttrs attrs_for(std::uint64_t cue_id) const;
    bool has_attrs(std::uint64_t cue_id) const;
    std::size_t orphan_attrs() const;  // attrs whose cue left the list
    bool prune_orphans();              // undoable; false if none

    // Validated intents, addressed by position in the real list and
    // resolved to the stable id at call time. Each success is one
    // unified undo step; failures change nothing (including history).
    bool set_strobe(std::size_t index, double strobe_hz);
    bool set_intensity(std::size_t index, double intensity_peak);
    bool set_blackout(std::size_t index, bool blackout);
    // max_flashes in (0,60]/s, jump threshold in [0,1], high>low in [0,1].
    bool set_profile(const SafetyProfile& profile);

    // Unified chronological undo/redo across list + guard edits (guard
    // edits only while detached, when no intents are accepted anyway).
    bool can_undo() const { return !unified_undo_.empty(); }
    bool can_redo() const { return !unified_redo_.empty(); }
    std::size_t undo_depth() const { return unified_undo_.size(); }
    std::size_t redo_depth() const { return unified_redo_.size(); }
    std::string undo_label() const;
    std::string redo_label() const;
    bool undo();
    bool redo();
    // Clears guard snapshots, the unified stacks and (while attached)
    // the editor history: one history, cleared as one.
    void clear_history();

private:
    struct Snapshot {
        std::map<std::uint64_t, SafetyAttrs> attrs;
        SafetyProfile profile;
    };
    enum class Side { List, Guard };
    struct UnifiedEntry {
        Side side;
        std::string label;
    };
    // Record a guard intent: snapshot pre-state, unified entry, and redo
    // invalidation on both sides. Call only after validation passed.
    void push_guard_undo(std::string label);
    bool undo_guard_snapshot();
    bool redo_guard_snapshot();
    void on_editor_history(cueedit::HistoryEvent event,
                           const std::string& label);
    // Keep unified List-entry counts in step with the editor's native
    // stacks after cap trimming (oldest entries drop first).
    void reconcile_list_counts();
    SafetyAttrs* attrs_at(std::size_t index);  // nullptr if out of range

    cueedit::CueListEditor* editor_{nullptr};
    std::map<std::uint64_t, SafetyAttrs> attrs_{};
    SafetyProfile profile_{};
    std::vector<Snapshot> undo_{}, redo_{};  // guard snapshots only
    std::vector<UnifiedEntry> unified_undo_{}, unified_redo_{};
    bool dispatching_{false};  // suppress observer echo during dispatch
};

}  // namespace lumen::cueguard

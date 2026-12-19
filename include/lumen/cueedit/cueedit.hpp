#pragma once
// M5.07 cue-list editing depth model (virtual only, no output).
// Insert/delete/move/duplicate/renumber, timing inheritance with
// provenance, atomic batch transactions with rollback, undo/redo stack,
// deterministic encode/decode. Pure model: no DMX/network/file I/O.
#include <cstddef>
#include <functional>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::cueedit {

inline constexpr double kMaxCueNumber = 99999.0;
inline constexpr double kMaxTimingSec = 3600.0;
inline constexpr std::size_t kMaxLabelLen = 128;
inline constexpr std::size_t kMaxCues = 10000;
inline constexpr std::size_t kDefaultUndoCap = 64;
// System fallbacks when neither cue, previous cue nor list default set a field.
inline constexpr double kSystemFadeIn = 3.0;
inline constexpr double kSystemFadeOut = 3.0;
inline constexpr double kSystemDelay = 0.0;
inline constexpr double kSystemFollow = 0.0;  // 0 = manual GO

enum class TimingField { FadeIn, FadeOut, Delay, Follow };
enum class Provenance { Explicit, PreviousCue, ListDefault, SystemDefault };

struct Timing {
    std::optional<double> fade_in;
    std::optional<double> fade_out;
    std::optional<double> delay;
    std::optional<double> follow;  // seconds after previous completes; 0=manual
    std::optional<double>& slot(TimingField f);
    const std::optional<double>& slot(TimingField f) const;
    bool operator==(const Timing&) const = default;
};

struct ResolvedField {
    double value = 0.0;
    Provenance provenance = Provenance::SystemDefault;
    std::uint64_t source_id = 0;  // cue id when PreviousCue/Explicit, else 0
};
struct ResolvedTiming {
    ResolvedField fade_in, fade_out, delay, follow;
    const ResolvedField& field(TimingField f) const;
};

struct Cue {
    std::uint64_t id = 0;      // stable identity, 0 = unassigned on insert
    double number = 1.0;       // operator cue number, unique, > 0
    std::string label;
    Timing timing;             // unset fields inherit
    bool operator==(const Cue&) const = default;
};

bool valid_number(double n);
bool valid_timing_value(double v);
bool valid_label(const std::string& s);
bool valid_cue(const Cue& c);  // id may be 0 (draft)

enum class OpKind { Insert, Erase, Move, Duplicate, Renumber,
                    SetNumber, SetLabel, SetTiming, ClearTiming, SetDefaults };
struct EditOp {
    OpKind kind = OpKind::Insert;
    std::size_t index = 0;        // primary position (insert/erase/dup/from)
    std::size_t index2 = 0;       // move destination
    Cue cue;                      // Insert payload
    double number = 0.0;          // SetNumber / Duplicate new number (0=auto)
    double start = 1.0;           // Renumber
    double step = 1.0;            // Renumber
    std::string label;            // SetLabel
    TimingField field = TimingField::FadeIn;
    double value = 0.0;           // SetTiming
    Timing defaults;              // SetDefaults
    static EditOp insert(std::size_t pos, Cue c);
    static EditOp erase(std::size_t pos);
    static EditOp move(std::size_t from, std::size_t to);
    static EditOp duplicate(std::size_t pos, double new_number = 0.0);
    static EditOp renumber(double start, double step);
    static EditOp set_number(std::size_t pos, double n);
    static EditOp set_label(std::size_t pos, std::string s);
    static EditOp set_timing(std::size_t pos, TimingField f, double v);
    static EditOp clear_timing(std::size_t pos, TimingField f);
    static EditOp set_defaults(Timing t);
};

// History events for an external coordinator (e.g. the cue safety guard's
// unified chronological undo across list + guard edits). Edit fires after
// a successful mutation that pushed one undo entry (single op, batch, or
// transaction commit; never for ops inside a transaction or a rollback).
// Undo/Redo/ClearHistory fire after the corresponding history change, so a
// coordinator can reconcile even when undo bypasses it. The observer must
// not mutate the editor re-entrantly.
enum class HistoryEvent { Edit, Undo, Redo, ClearHistory };
using HistoryObserver =
    std::function<void(HistoryEvent event, const std::string& label)>;

class CueListEditor {
public:
    explicit CueListEditor(std::size_t undo_cap = kDefaultUndoCap);
    // Copies/moves carry state + history but never the observer: it is
    // bound to one editor instance (probe copies must stay silent, and a
    // decoded list assigned over an observed editor keeps its observer).
    CueListEditor(const CueListEditor& other);
    CueListEditor& operator=(const CueListEditor& other);
    CueListEditor(CueListEditor&& other) noexcept;
    CueListEditor& operator=(CueListEditor&& other) noexcept;
    ~CueListEditor() = default;

    void set_history_observer(HistoryObserver observer) {
        observer_ = std::move(observer);
    }
    bool has_history_observer() const { return static_cast<bool>(observer_); }

    const std::vector<Cue>& cues() const { return cues_; }
    std::size_t size() const { return cues_.size(); }
    bool empty() const { return cues_.empty(); }
    const Timing& defaults() const { return defaults_; }
    std::uint64_t next_id() const { return next_id_; }
    const Cue* at(std::size_t i) const;
    const Cue* find_id(std::uint64_t id) const;
    const Cue* find_number(double n) const;
    std::optional<std::size_t> index_of_id(std::uint64_t id) const;

    // Single ops: each is one undo step (unless inside a transaction).
    bool insert(std::size_t pos, Cue cue);
    bool append(Cue cue) { return insert(cues_.size(), std::move(cue)); }
    bool erase(std::size_t pos);
    bool erase_id(std::uint64_t id);
    bool move(std::size_t from, std::size_t to);
    // new_number 0 = auto (midpoint to next, else number+1); label + " copy".
    bool duplicate(std::size_t pos, double new_number = 0.0);
    bool renumber(double start = 1.0, double step = 1.0);
    bool set_number(std::size_t pos, double n);
    bool set_label(std::size_t pos, std::string s);
    bool set_timing(std::size_t pos, TimingField f, double v);
    bool clear_timing(std::size_t pos, TimingField f);  // back to inherit
    bool set_defaults(Timing t);
    bool apply(const EditOp& op);

    // Atomic batch: all ops or none; one undo step. On failure the list,
    // defaults, next_id and history are exactly as before the call.
    bool apply_batch(const std::vector<EditOp>& ops, std::string label = "batch");

    // Explicit transaction (no nesting). Ops inside push no undo entries;
    // commit pushes a single entry, rollback restores the begin state.
    bool begin_transaction(std::string label = "transaction");
    bool commit_transaction();
    bool rollback_transaction();
    bool in_transaction() const { return tx_active_; }
    std::size_t transaction_ops() const { return tx_ops_; }

    // Timing inheritance: explicit > nearest previous explicit >
    // list default > system default, with per-field provenance.
    std::optional<ResolvedTiming> resolve(std::size_t pos) const;
    std::optional<ResolvedTiming> resolve_id(std::uint64_t id) const;

    bool can_undo() const { return !undo_.empty(); }
    bool can_redo() const { return !redo_.empty(); }
    std::size_t undo_depth() const { return undo_.size(); }
    std::size_t redo_depth() const { return redo_.size(); }
    std::string undo_label() const;
    std::string redo_label() const;
    bool undo();
    bool redo();
    void clear_history();
    // Drop only the redo stack (a coordinator calls this when a new edit
    // on the other side invalidates redo chronology). No observer event:
    // the coordinator already knows.
    void clear_redo() { redo_.clear(); }
    std::size_t undo_cap() const { return undo_cap_; }
    void set_undo_cap(std::size_t cap);  // trims oldest entries

    bool validate() const;  // unique ids/numbers, all cues valid, caps
    std::string encode() const;
    // Strict, atomic: on failure `out` is untouched. History not encoded.
    static bool decode(const std::string& text, CueListEditor& out);

private:
    struct Snapshot {
        std::vector<Cue> cues;
        Timing defaults;
        std::uint64_t next_id = 1;
        std::string label;
    };
    void notify_history(HistoryEvent event, const std::string& label) const;
    Snapshot snapshot(std::string label) const;
    void restore(const Snapshot& s);
    void push_undo(Snapshot s);       // clears redo, enforces cap
    void before_mutation(const std::string& label);  // undo bookkeeping
    // Raw mutators: validate + mutate, no history. Used by ops/batch/tx.
    bool raw_insert(std::size_t pos, Cue cue);
    bool raw_erase(std::size_t pos);
    bool raw_move(std::size_t from, std::size_t to);
    bool raw_duplicate(std::size_t pos, double new_number);
    bool raw_renumber(double start, double step);
    bool raw_apply(const EditOp& op);
    bool number_taken(double n, std::size_t except) const;

    std::vector<Cue> cues_;
    Timing defaults_;
    std::uint64_t next_id_ = 1;
    std::vector<Snapshot> undo_, redo_;
    std::size_t undo_cap_;
    bool tx_active_ = false;
    std::size_t tx_ops_ = 0;
    Snapshot tx_snapshot_;
    HistoryObserver observer_;
};

const char* op_kind_name(OpKind kind);

const char* provenance_name(Provenance p);
const char* field_name(TimingField f);

}  // namespace lumen::cueedit

#pragma once
// S31.02 Annotation UI for looks/sections depth (Vega).
// Time-ranged annotation model: looks/sections, overlap rules, snap to an
// injected beat/section grid, CRUD+undo/redo, search/filter, JSON/CSV
// import/export, two-annotator merge with agreement statistics.
// C++20 stdlib only. Synthetic/demo data only; no audio, no DMX output.
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::annotate {

enum class Kind { Look = 0, Section = 1 };
enum class OverlapPolicy { Allow = 0, ForbidSameKind = 1, ForbidAll = 2 };
enum class SnapMode { Beat = 0, Section = 1, Both = 2 };
enum class SortBy { Start = 0, RatingDesc = 1, Label = 2 };
enum class MergeStrategy { Consensus = 0, KeepBoth = 1 };

enum class Error {
    None = 0, InvalidRange, EmptyLabel, LabelTooLong, AuthorTooLong,
    TagTooLong, TooManyTags, InvalidRating, InvalidColor, DuplicateId,
    NotFound, OverlapConflict, CapacityExceeded, InvalidGrid, ParseError,
    InvalidArgument, UndoEmpty, RedoEmpty
};
const char* errorName(Error e);

struct Caps {
    std::size_t maxAnnotations = 4096;
    std::size_t maxTags = 16;
    std::size_t maxLabel = 128;
    std::size_t maxAuthor = 64;
    std::size_t maxTag = 32;
    std::size_t maxNote = 512;
    std::size_t maxUndo = 128;
    std::size_t maxGridPoints = 100000;
    double maxTimeSec = 86400.0;  // 24 h timeline cap
};

struct Annotation {
    std::uint64_t id = 0;  // 0 = auto-assign on add
    double startSec = 0.0;
    double endSec = 0.0;   // [start, end); touching ranges do not overlap
    Kind kind = Kind::Look;
    std::string label;
    std::vector<std::string> tags;
    int rating = 0;        // 0 = unrated, 1..5
    std::string author;
    std::string color = "#6366f1";  // #RRGGBB
    std::string note;
    bool operator==(const Annotation&) const = default;
};

struct Grid {  // injected; never derived from real audio here
    std::vector<double> beats;
    std::vector<double> sections;
};

struct Filter {
    std::string text;              // ci substring: label/author/note/tags
    std::string tag;               // ci exact tag
    std::string author;            // ci exact author
    std::optional<Kind> kind;
    int minRating = 0;
    std::optional<double> windowStart;  // overlap window [ws, we)
    std::optional<double> windowEnd;
    SortBy sort = SortBy::Start;
};

struct Stats {
    std::size_t total = 0, looks = 0, sections = 0, authors = 0;
    double meanRating = 0.0;       // over rated only; 0 if none
    double unionDurationSec = 0.0; // merged coverage, overlaps counted once
};

struct Agreement {
    std::size_t matched = 0, onlyA = 0, onlyB = 0;
    double meanIoU = 0.0;          // over matched pairs
    double labelAgreement = 0.0;   // 0..1 ci-equal labels over matched
    double ratingMeanAbsDiff = 0.0;
    double tagJaccard = 0.0;       // mean over matched; both-empty = 1
};

double iou(const Annotation& a, const Annotation& b);
bool overlaps(const Annotation& a, const Annotation& b);

class Store {
public:
    explicit Store(Caps caps = {}, OverlapPolicy policy = OverlapPolicy::Allow)
        : caps_(caps), policy_(policy) {}

    void setPolicy(OverlapPolicy p) { policy_ = p; }
    OverlapPolicy policy() const { return policy_; }
    const Caps& caps() const { return caps_; }
    std::size_t size() const { return items_.size(); }
    bool empty() const { return items_.empty(); }
    const std::vector<Annotation>& items() const { return items_; }  // sorted
    const Annotation* find(std::uint64_t id) const;

    Error validate(const Annotation& a) const;
    // Conflicting existing ids under current policy (excludes excludeId).
    std::vector<std::uint64_t> conflicts(const Annotation& a,
                                         std::uint64_t excludeId = 0) const;

    Error add(Annotation a, std::uint64_t* assignedId = nullptr);
    Error update(std::uint64_t id, Annotation a);  // a.id ignored
    Error remove(std::uint64_t id);
    Error clear();
    bool canUndo() const { return !undo_.empty(); }
    bool canRedo() const { return !redo_.empty(); }
    Error undo();
    Error redo();

    std::vector<Annotation> search(const Filter& f) const;
    Stats stats() const;

    // Snap: nearest grid point within tolerance, else unchanged.
    Error snapTime(double t, const Grid& g, SnapMode mode, double toleranceSec,
                   double& out, bool& snapped) const;
    Error snapAnnotation(std::uint64_t id, const Grid& g, SnapMode mode,
                         double toleranceSec, bool& changed);

    std::string exportJson() const;
    Error importJson(const std::string& text, bool replace = true);
    std::string exportCsv() const;
    Error importCsv(const std::string& text, bool replace = true);

    // Merge `other` into a copy of *this per strategy; agreement always
    // computed on the two inputs. One undo step on `out` (fresh history).
    Error merge(const Store& other, MergeStrategy strategy, double iouThreshold,
                Store& out, Agreement& agreement) const;

private:
    struct Snapshot { std::vector<Annotation> items; std::uint64_t nextId; };
    void pushUndo();
    void sortItems();
    Error loadAll(std::vector<Annotation> v, bool replace);

    Caps caps_;
    OverlapPolicy policy_;
    std::vector<Annotation> items_;
    std::uint64_t nextId_ = 1;
    std::vector<Snapshot> undo_, redo_;
};

// Pure agreement between two annotation sets (greedy best-IoU matching,
// same kind only, IoU >= threshold).
Error agreement(const std::vector<Annotation>& a,
                const std::vector<Annotation>& b, double iouThreshold,
                Agreement& out);

}  // namespace lumen::annotate

#include "lumen/autoconf/autoconf_c.h"
#include "lumen/autoconf/autoconf.hpp"
int lumen_autoconf_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::autoconf;
    Snapshot baseline{true, "cue1 fade 2", "r1"};
    Snapshot mine{true, "cue1 fade 3", "r2"};
    Snapshot theirs{true, "cue1 fade 5", "r3"};
    auto kind = classify_conflict(baseline, mine, theirs);
    auto resolution = resolve_conflict(baseline, mine, theirs, ResolutionStrategy::Backup);
    AutosaveJournal journal;
    (void)journal.append("show", mine);
    (void)journal.append("show", theirs);
    auto change = detect_external_change(baseline, theirs);
    ConflictRecord record; record.document_id = "show";
    record.classification = kind; record.strategy = ResolutionStrategy::Backup;
    record.baseline = baseline; record.mine = mine; record.theirs = theirs;
    auto encoded = encode_conflict_record(record);
    auto decoded = encoded ? decode_conflict_record(*encoded) : std::nullopt;
    out[0] = static_cast<double>(static_cast<int>(kind));
    out[1] = resolution.applied ? 1.0 : 0.0;
    out[2] = resolution.backup.has_value() ? 1.0 : 0.0;
    out[3] = static_cast<double>(journal.size());
    out[4] = static_cast<double>(static_cast<int>(change));
    out[5] = encoded ? static_cast<double>(encoded->size()) : 0;
    out[6] = decoded.has_value() ? 1.0 : 0.0;
    return 7;
}

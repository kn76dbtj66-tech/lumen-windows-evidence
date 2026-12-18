// Coordinator C ABI for Luna Max S03.02 append-only journal.
#include "lumen/appendlog/appendlog.hpp"
using namespace lumen::appendlog;
extern "C" {
int lumen_appendlog_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Journal j;
    j.append(1000, "patch.add", "wash1@1.1");
    j.append(1100, "cue.store", "cue1");
    j.append(1200, "cue.go", "cue1");
    auto sum = j.replay();
    std::string enc = encode(j);
    auto dec = decode(enc);
    auto torn = decode(enc + "partial-record-without-newline");
    auto plan = j.plan_compaction(1);
    out[0] = static_cast<double>(sum.entry_count);
    out[1] = dec.journal.entries().size() == 3 && !dec.recovered ? 1 : 0;
    out[2] = torn.recovered && torn.journal.entries().size() == 3 ? 1 : 0;
    out[3] = static_cast<double>(plan.entries_to_compact);
    out[4] = sum.kind_counts["cue.go"] == 1 ? 1 : 0;
    out[5] = sum.head_checksum != 0 ? 1 : 0;
    out[6] = static_cast<double>(enc.size());
    return 7;
}
}

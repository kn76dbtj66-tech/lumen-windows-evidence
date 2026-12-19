// Coordinator C ABI for Luna Max M10.03 sACN receive (listen-only).
#include "lumen/sacnrx/sacnrx.hpp"
using namespace lumen::sacnrx;
extern "C" {
int lumen_sacnrx_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    std::vector<std::uint8_t> bad(10, 0);
    bool parse_reject = !parse_data_packet(bad).ok();
    Receiver rx;
    DataPacket a; a.universe = 1; a.priority = 100; a.sequence = 1;
    a.cid.fill(1); a.slots = {200, 50};
    DataPacket b; b.universe = 1; b.priority = 150; b.sequence = 1;
    b.cid.fill(2); b.slots = {100, 255};
    auto r1 = rx.ingest(a, 1000);
    auto r2 = rx.ingest(b, 1000);
    auto dup = rx.ingest(b, 1100);
    MergedData m = rx.merged(1);
    Receiver back;
    bool codec = back.decode_state(rx.encode_state()) &&
                 back.source_count() == 2;
    std::size_t expired = rx.expire(5000, 2500);
    out[0] = parse_reject ? 1 : 0;
    out[1] = r1.status == IngestStatus::accepted &&
             r2.status == IngestStatus::accepted ? 1 : 0;
    out[2] = dup.status == IngestStatus::duplicate ? 1 : 0;
    out[3] = m.priority && *m.priority == 150 ? 1 : 0;
    out[4] = m.slots.size() == 2 ? m.slots[1] : -1;
    out[5] = static_cast<double>(expired);
    out[6] = codec ? 1 : 0;
    return 7;
}
}

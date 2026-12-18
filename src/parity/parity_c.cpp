// Coordinator C ABI: S37.04 legacy ABI + M17.05 demo, on Luna Max parity core.
// NOTE CP132: original S37.04 parity core/bridge/panel were overwritten by
// coordinator name collision; this ABI restores the legacy interface on the
// new core (33/33). Declared in ledger/COMPLETIONS.
#include "lumen/parity/parity.hpp"
#include "lumen/parity/parity_c.h"
using namespace lumen::parity;
namespace {
Matrix demo_matrix() {
    Matrix m;
    m.features.push_back({"core", "Core",
        {Status::Implemented, Status::Partial, Status::Verified, Status::Planned}});
    m.features.push_back({"ui", "UI",
        {Status::Implemented, Status::Implemented, Status::Implemented, Status::Partial}});
    return m;
}
}  // namespace
struct lumen_parity { Matrix matrix; };
extern "C" {
lumen_parity* lumen_parity_create(void) { return new lumen_parity{demo_matrix()}; }
void lumen_parity_destroy(lumen_parity* p) { delete p; }
double lumen_parity_demo(lumen_parity* p, int* gaps_out) {
    if (!p) return -1;
    if (gaps_out) *gaps_out = static_cast<int>(gapList(p->matrix).size());
    return computeParityScore(p->matrix);
}
int lumen_parity_demo7(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Matrix m = demo_matrix();
    auto scores = computePlatformScores(m);
    Matrix back;
    bool codec = decode(encode(m), back) && back.features.size() == 2;
    out[0] = scores[0];
    out[1] = scores[2];
    out[2] = computeParityScore(m);
    out[3] = static_cast<double>(gapList(m).size());
    out[4] = validate(m) ? 1 : 0;
    out[5] = codec ? 1 : 0;
    out[6] = static_cast<double>(m.features.size());
    return 7;
}
}

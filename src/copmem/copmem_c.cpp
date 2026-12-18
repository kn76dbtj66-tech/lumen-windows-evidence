// Coordinator C ABI for Luna Max S30.06 copilot memory.
#include "lumen/copmem/copmem.hpp"
using namespace lumen::copmem;
extern "C" {
int lumen_copmem_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Store s;
    auto a = s.remember(Kind::preference, "palette", "violet/cyan",
                        "user", 1000, 0.9);
    auto b = s.remember(Kind::fact, "venue", "theatre 300 seats",
                        "user", 1100, 0.8);
    auto secret = s.remember(Kind::fact, "password", "hunter2",
                             "user", 1200, 1.0);
    bool corr = a && s.correct(*a, "cyan only", "user", 1300, 1.0);
    auto hits = s.recall("palette", "", 1400);
    auto dec = Store::decode(s.encode());
    out[0] = a && b ? 1 : 0;
    out[1] = secret ? 0 : 1;
    out[2] = corr ? 1 : 0;
    out[3] = static_cast<double>(hits.size());
    out[4] = !hits.empty() && hits[0].memory.value == "cyan only" ? 1 : 0;
    out[5] = dec && dec->size() == s.size() ? 1 : 0;
    out[6] = static_cast<double>(s.size());
    return 7;
}
}

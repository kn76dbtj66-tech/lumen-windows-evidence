// Coordinator C ABI for Luna Max S38.92 robustness/fuzz harness model.
#include "lumen/robust/robust.hpp"
using namespace lumen::robust;
extern "C" {
int lumen_robust_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Bytes base{1, 2, 3, 4, 5, 6, 7, 8};
    auto cases = generate_cases(base, 42, 50);
    auto again = generate_cases(base, 42, 50);
    bool deterministic = cases == again && cases.size() == 50;
    auto crash = classify({RunState::Crashed, 10}, 1000);
    auto hang = classify({RunState::StillRunning, 5000}, 1000);
    std::vector<CorpusEntry> corpus;
    for (std::size_t i = 0; i < cases.size() && i < 10; ++i)
        corpus.push_back({cases[i], Coverage{i % 3}, ClassificationKind::Pass});
    auto minimized = minimize_corpus(corpus);
    auto dec = decode_corpus(encode_corpus(corpus));
    RegressionRegistry reg;
    bool added = reg.add({"r1", cases[0], ClassificationKind::Crash, Coverage{1}, "demo"});
    out[0] = deterministic ? 1 : 0;
    out[1] = crash.kind == ClassificationKind::Crash ? 1 : 0;
    out[2] = hang.kind == ClassificationKind::Hang ? 1 : 0;
    out[3] = static_cast<double>(corpus.size());
    out[4] = static_cast<double>(minimized.size());
    out[5] = dec && dec.corpus == corpus ? 1 : 0;
    out[6] = added && reg.find("r1") ? 1 : 0;
    return 7;
}
}

// Coordinator C ABI for Luna Max S31.05 bias/safety audit.
#include "lumen/biasaudit/biasaudit.hpp"
using namespace lumen::biasaudit;
extern "C" {
int lumen_biasaudit_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Dataset ds;
    const char* venues[] = {"theatre", "club", "arena", "wedding"};
    const char* genres[] = {"rock", "pop", "electronic", "classical"};
    const char* sections[] = {"intro", "verse", "chorus", "drop"};
    const char* energy[] = {"low", "mid", "high", "peak"};
    for (int i = 0; i < 64; ++i) {
        Record r; r.id = "r" + std::to_string(i);
        r.venue = venues[i % 4]; r.genre = genres[(i / 4) % 4];
        r.section = sections[(i / 16) % 4]; r.energy_band = energy[i % 4];
        r.intensity = 0.3 + (i % 10) * 0.05;
        r.strobe_heavy = i % 16 == 0;
        r.signature = {r.intensity, static_cast<double>(i % 7)};
        ds.records.push_back(r);
    }
    Policy pol;
    pol.expected_venues = {"theatre", "club", "arena", "wedding"};
    pol.expected_genres = {"rock", "pop", "electronic", "classical"};
    pol.expected_sections = {"intro", "verse", "chorus", "drop"};
    pol.expected_energy_bands = {"low", "mid", "high", "peak"};
    auto rep = audit(ds, pol);
    Dataset skewed = ds;
    for (auto& r : skewed.records) { r.venue = "club"; r.strobe_heavy = true; }
    auto rep2 = audit(skewed, pol);
    out[0] = static_cast<double>(static_cast<int>(rep.overall));
    out[1] = rep.dimensions.empty() ? 0 : rep.dimensions[0].coverage;
    out[2] = rep.dimensions.empty() ? 0 : rep.dimensions[0].normalized_entropy;
    out[3] = rep.safety.strobe_heavy_share;
    out[4] = static_cast<double>(static_cast<int>(rep2.overall));
    out[5] = static_cast<double>(rep.checks.size());
    out[6] = static_cast<double>(rep.dataset_record_count);
    return 7;
}
}

#include "lumen/copdata/copdata_c.h"
#include "lumen/copdata/copdata.hpp"

using namespace lumen::copdata;

extern "C" int lumen_copdata_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    Registry reg = demoRegistry();
    const Stats stats = reg.stats();
    Query q;
    q.text = "patch";
    const std::size_t hits = reg.search(q).size();
    Registry imported = reg;
    const ImportReport imp =
        imported.importEntries(demoImportEntries(), ConflictPolicy::Skip);
    const std::string bundle = encodeBundle(reg);
    const auto restored = decodeBundle(bundle);
    const IntentPreview pv = reg.previewIntent("come faccio il patch");
    const bool codecOk = restored && *restored == reg.entries() &&
                         classify(bundle) == Corruption::Ok &&
                         reg.validateAll().ok() && imp.added == 2 &&
                         imported.size() == reg.size() + 2 && pv.matched &&
                         pv.physicalOutputBlocked && !pv.applied;
    out[0] = static_cast<double>(stats.entries);
    out[1] = static_cast<double>(stats.articles);
    out[2] = static_cast<double>(stats.recipes);
    out[3] = static_cast<double>(hits);
    out[4] = static_cast<double>(imp.added);
    out[5] = static_cast<double>(bundle.size());
    out[6] = codecOk ? 1.0 : 0.0;
    return 7;
}

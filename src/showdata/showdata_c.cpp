#include "lumen/showdata/showdata_c.h"
#include "lumen/showdata/showdata.hpp"

using namespace lumen::showdata;

extern "C" int lumen_showdata_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    Registry reg = demoRegistry();
    const Stats stats = reg.stats();
    Query q;
    q.text = "teatro";
    const std::size_t hits = reg.search(q).size();
    Registry imported = reg;
    const ImportReport imp = imported.importProfiles(demoImportProfiles(), ConflictPolicy::Skip);
    const std::string bundle = encodeBundle(reg);
    const auto restored = decodeBundle(bundle);
    const bool codecOk = restored && *restored == reg.profiles() &&
                         classify(bundle) == Corruption::Ok && reg.validateAll().ok() &&
                         imp.added == 2 && imported.size() == reg.size() + 2;
    out[0] = static_cast<double>(stats.profiles);
    out[1] = static_cast<double>(stats.templates);
    out[2] = static_cast<double>(stats.presets);
    out[3] = static_cast<double>(hits);
    out[4] = static_cast<double>(imp.added);
    out[5] = static_cast<double>(bundle.size());
    out[6] = codecOk ? 1.0 : 0.0;
    return 7;
}

#include "lumen/shelldata/shelldata_c.h"
#include "lumen/shelldata/shelldata.hpp"

using namespace lumen::shelldata;

extern "C" int lumen_shelldata_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    Registry reg;
    reg.loadTemplates(); // 7 Photon factory templates
    Preset show;
    show.id = "show-main";
    show.name = "Show Main | 100%";
    show.group = "Shows";
    show.kind = Kind::Workspace;
    show.tags = {"live", "tour"};
    show.panels = {"playback", "masters", "cue-list", "stage-3d", "monitor"};
    show.columns = 3;
    show.rows = 2;
    show.monitors = 2;
    show.description = "Main touring workspace";
    reg.add(show);
    reg.instantiateTemplate("layout-dual", "booth-layout", "Booth Layout", 10);
    reg.recordUse("show-main", 11);
    reg.recordUse("show-main", 12);

    Filter f;
    f.query = "photon"; // the 3 Photon themes
    const auto matches = reg.search(f);
    const BatchResult batch =
        reg.batchSetFavorite({"ws-live", "show-main", "missing-id"}, true);
    const std::string encoded = reg.encode();
    Registry restored;
    const bool codecOk = restored.decode(encoded) && restored.size() == reg.size() &&
                         restored.ids() == reg.ids() &&
                         restored.report(ReportFormat::Csv) ==
                             reg.report(ReportFormat::Csv) &&
                         restored.find("show-main") != nullptr &&
                         restored.find("show-main")->name == "Show Main | 100%";

    out[0] = static_cast<double>(reg.size());
    out[1] = static_cast<double>(matches.size());
    out[2] = static_cast<double>(batch.changed);
    out[3] = static_cast<double>(batch.missing);
    out[4] = static_cast<double>(reg.stats().templates);
    out[5] = static_cast<double>(encoded.size());
    out[6] = codecOk ? 1.0 : 0.0;
    return 7;
}

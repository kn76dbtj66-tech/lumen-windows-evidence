#include "lumen/filedlg/filedlg_c.h"
#include "lumen/filedlg/filedlg.hpp"

using namespace lumen::filedlg;

extern "C" int lumen_filedlg_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    Registry reg;
    reg.loadTemplates();  // 6 synthetic factory dialog presets + 3 recents
    DialogPreset mine;
    mine.id = "open-show-main";
    mine.name = "Open Show | Main 100%";
    mine.kind = DialogKind::OpenFile;
    mine.platform = Platform::Windows;
    mine.title = "Open show file";
    mine.initialDir = "C:/Users/Demo/Documents/LUMEN";
    mine.filters = {{"LUMEN show", {"lumen", "lshow"}}, {"All files", {"*"}}};
    mine.overwritePrompt = false;
    reg.add(mine);
    reg.instantiateTemplate("tpl-save-show", "save-show-main", "Save Show Main", 10);
    reg.recordUse("open-show-main", 11);
    reg.recordUse("open-show-main", 12);
    // Simulated outcomes only: nothing is opened on disk.
    const DialogOutcome opened =
        reg.simulate("open-show-main", {"C:\\Users\\Demo\\Documents\\LUMEN\\gala.lumen"}, 0);
    const DialogOutcome saved =
        reg.simulate("save-show-main", {"C:/Users/Demo/Documents/LUMEN/gala"}, 0);

    Filter f;
    f.query = "show";  // tpl-open-show, tpl-save-show, open-show-main, save-show-main
    const auto matches = reg.search(f);
    const BatchResult batch =
        reg.batchSetFavorite({"tpl-open-show", "open-show-main", "missing-id"}, true);
    const std::string encoded = reg.encode();
    Registry restored;
    const bool codecOk = opened.accepted && saved.accepted &&
                         saved.paths.size() == 1 &&
                         saved.paths[0] == "C:/Users/Demo/Documents/LUMEN/gala.lumen" &&
                         restored.decode(encoded) && restored.size() == reg.size() &&
                         restored.ids() == reg.ids() &&
                         restored.recentIds() == reg.recentIds() &&
                         restored.report(ReportFormat::Csv) ==
                             reg.report(ReportFormat::Csv) &&
                         restored.find("open-show-main") != nullptr &&
                         restored.find("open-show-main")->name == "Open Show | Main 100%";

    out[0] = static_cast<double>(reg.size());
    out[1] = static_cast<double>(matches.size());
    out[2] = static_cast<double>(batch.changed);
    out[3] = static_cast<double>(batch.missing);
    out[4] = static_cast<double>(reg.stats().templates);
    out[5] = static_cast<double>(encoded.size());
    out[6] = codecOk ? 1.0 : 0.0;
    return 7;
}

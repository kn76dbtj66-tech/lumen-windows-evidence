#include "lumen/updroll/updroll_c.h"
#include "lumen/updroll/updroll.hpp"

using namespace lumen::updroll;

extern "C" int lumen_updroll_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    Registry reg;
    reg.loadTemplates(); // 6 synthetic factory update templates
    Package base;
    base.id = "base-1-0";
    base.name = "Base | Release 100%";
    base.version = "1.0.0";
    base.description = "Synthetic installed release, demo data only";
    base.channel = Channel::Stable;
    base.source = Source::RemovableMedia; // label only, nothing is read
    base.tags = {"pi", "stable"};
    base.sizeMiB = 512;
    base.minFreeMiB = 128;
    base.checksum = "aaaaaaaaaaaaaaaa";
    base.signatureVerified = true;
    base.healthScore = 0.95;
    base.createdDay = 1;
    base.updatedDay = 1;
    reg.add(base);
    reg.installInitial("base-1-0", Slot::A, 1);
    reg.instantiateTemplate("tpl-stable-pi", "upd-1-1", "Update 1.1", "1.1.0", 2);
    reg.stage("upd-1-1", 4096, 2);       // onto inactive slot B (model)
    reg.activateStaged(3);               // B active, A previous
    reg.markBootAttempt(3);
    reg.markBootSuccess(3);
    reg.markBootAttempt(4);
    reg.markBootSuccess(4);              // confirm window reached

    Filter f;
    f.query = "stable";
    const auto matches = reg.search(f);
    const BatchResult batch =
        reg.batchSetFavorite({"tpl-beta-pi", "upd-1-1", "missing-id"}, true);
    const std::string encoded = reg.encode();
    Registry restored;
    const bool codecOk = restored.decode(encoded) && restored.size() == reg.size() &&
                         restored.ids() == reg.ids() &&
                         restored.report(ReportFormat::Csv) ==
                             reg.report(ReportFormat::Csv) &&
                         restored.activeSlot() == Slot::B &&
                         restored.previousSlot() == Slot::A &&
                         restored.activeConfirmed() &&
                         restored.find("base-1-0") != nullptr &&
                         restored.find("base-1-0")->name == "Base | Release 100%";

    out[0] = static_cast<double>(reg.size());
    out[1] = static_cast<double>(matches.size());
    out[2] = static_cast<double>(batch.changed);
    out[3] = static_cast<double>(batch.missing);
    out[4] = static_cast<double>(reg.stats().templates);
    out[5] = static_cast<double>(encoded.size());
    out[6] = codecOk ? 1.0 : 0.0;
    return 7;
}

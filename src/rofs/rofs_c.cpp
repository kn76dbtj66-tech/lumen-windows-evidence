#include "lumen/rofs/rofs_c.h"
#include "lumen/rofs/rofs.hpp"

using namespace lumen::rofs;

extern "C" int lumen_rofs_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    Registry reg;
    reg.loadTemplates(); // 6 synthetic factory presets
    Profile show;
    show.id = "show-pi5-sd";
    show.name = "Show Pi5 | SD 100%";
    show.description = "Synthetic show profile, demo data only";
    show.medium = Medium::SdCard;
    show.mountMode = MountMode::Overlay;
    show.overlay = OverlayKind::TmpfsUpper;
    show.sync = SyncPolicy::OnCommit;
    show.recovery = RecoveryMode::JournalReplay;
    show.paths = {{"/", PathAccess::ReadOnly, 0},
                  {"/var/lib/lumen", PathAccess::Ephemeral, 256},
                  {"/tmp", PathAccess::Ephemeral, 512}};
    show.tags = {"pi5", "sd", "show"};
    show.capacityGiB = 64;
    show.enduranceTbw = 60.0;
    show.dailyWriteMiB = 128;
    show.overlayQuotaMiB = 1024;
    show.journalSizeMiB = 64;
    show.maxBootChecks = 9;
    reg.add(show);
    reg.instantiateTemplate("tpl-pi5-emmc-overlay", "show-pi5-emmc",
                            "Show Pi5 eMMC", 10);
    reg.recordBoot("show-pi5-sd", 11);
    reg.simulatePowerLoss("show-pi5-sd", 12);

    Filter f;
    f.query = "sd"; // tpl-pi5-sd-overlay + tpl-pi5-sd-readonly + show-pi5-sd
    const auto matches = reg.search(f);
    const BatchResult batch =
        reg.batchSetFavorite({"tpl-nvme-readwrite", "show-pi5-sd", "missing-id"}, true);
    const std::string encoded = reg.encode();
    Registry restored;
    const bool codecOk = restored.decode(encoded) && restored.size() == reg.size() &&
                         restored.ids() == reg.ids() &&
                         restored.journal().size() == reg.journal().size() &&
                         restored.report(ReportFormat::Csv) ==
                             reg.report(ReportFormat::Csv) &&
                         restored.find("show-pi5-sd") != nullptr &&
                         restored.find("show-pi5-sd")->name == "Show Pi5 | SD 100%" &&
                         restored.find("show-pi5-sd")->powerLossCount == 1;

    out[0] = static_cast<double>(reg.size());
    out[1] = static_cast<double>(matches.size());
    out[2] = static_cast<double>(batch.changed);
    out[3] = static_cast<double>(batch.missing);
    out[4] = static_cast<double>(reg.stats().templates);
    out[5] = static_cast<double>(encoded.size());
    out[6] = codecOk ? 1.0 : 0.0;
    return 7;
}

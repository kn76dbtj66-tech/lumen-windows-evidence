#include "lumen/pisync/pisync_c.h"
#include "lumen/pisync/pisync.hpp"

using namespace lumen::pisync;

extern "C" int lumen_pisync_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    Registry reg;
    reg.loadTemplates(); // 4 builtin backup templates
    Snapshot main1;
    main1.id = "backup-main"; main1.name = "Show | Backup 100%";
    main1.showId = "main-show"; main1.origin = Origin::Pi; main1.kind = Kind::Full;
    main1.createdDay = 20; main1.revision = 5; main1.sizeKb = 4096; main1.itemCount = 320;
    main1.checksum = "aaaa1111"; main1.tags = {"full", "nightly"};
    main1.notes = "Demo snapshot, model only"; main1.verified = true; main1.pinned = true;
    main1.syncState = SyncState::Pending;
    reg.add(main1);
    Snapshot clash = main1;
    clash.id = "clash-01"; clash.name = "Clashing snapshot"; clash.revision = 3;
    clash.checksum = "bbbb2222"; clash.pinned = false;
    clash.syncState = SyncState::Conflict;
    reg.add(clash);
    reg.instantiateTemplate("tpl-pre-show", "checkpoint-01", "main-show", 21, 5);
    const Snapshot* cp = reg.find("checkpoint-01");

    Filter f; f.query = "backup";
    const auto matches = reg.search(f);
    const SyncPlan plan = reg.planSync({
        {"backup-main", "main-show", "aaaa0000", 4, 4000, 19},   // push
        {"clash-01", "main-show", "bbbb3333", 3, 4096, 20},  // conflict
        {"checkpoint-01", "main-show", cp ? cp->checksum : "", 5, 0, 21}, // skip
        {"desktop-only", "main-show", "cccc4444", 2, 2048, 18},  // pull
    });
    const std::string encoded = reg.encode();
    Registry restored;
    const bool codecOk = restored.decode(encoded) && restored.size() == reg.size() &&
                         restored.ids() == reg.ids() &&
                         restored.report(ReportFormat::Csv) == reg.report(ReportFormat::Csv) &&
                         restored.find("backup-main") != nullptr &&
                         restored.find("backup-main")->name == "Show | Backup 100%";
    out[0] = static_cast<double>(reg.size());
    out[1] = static_cast<double>(matches.size());
    out[2] = static_cast<double>(plan.push + plan.pull);
    out[3] = static_cast<double>(plan.conflicts);
    out[4] = static_cast<double>(reg.stats().templates);
    out[5] = static_cast<double>(encoded.size());
    out[6] = codecOk ? 1.0 : 0.0;
    return 7;
}

#include "lumen/chgdata/chgdata_c.h"
#include "lumen/chgdata/chgdata.hpp"
int lumen_chgdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::chgdata;
    Registry registry; std::string error;
    registry.upsert({"cp267","0.1","2026-12-18",ChangeKind::Added,"Talkdata","Conversational data depth",false,{"ai","ledger"},{}}, &error);
    registry.upsert({"cp268","0.1","2026-12-18",ChangeKind::Added,"Evidata","Evidence audit",false,{"governance"},{}}, &error);
    PresetLibrary presets; Profile profile; profile.name="ledger"; profile.search.query="ledger";
    presets.put(profile);
    TemplateLibrary templates;
    templates.put("checkpoint", {"tpl","0.1","",ChangeKind::Added,"Checkpoint","",false,{"ledger"},{} });
    SearchOptions query; query.query="ledger";
    auto hits = registry.search(query);
    auto encoded = registry.export_data();
    Registry restored;
    bool codec = restored.import_data(encoded, ImportMode::Replace, &error) &&
                 restored.export_data() == encoded;
    out[0]=static_cast<double>(registry.all().size());
    out[1]=static_cast<double>(presets.names().size());
    out[2]=static_cast<double>(templates.names().size());
    out[3]=0.0;
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

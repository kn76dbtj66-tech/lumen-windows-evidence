#include "lumen/licdata/licdata_c.h"
#include "lumen/licdata/licdata.hpp"
int lumen_licdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::licdata;
    Inventory inventory;
    LicenseRecord qt; qt.id="qt"; qt.component="Qt"; qt.version="6"; qt.license="LGPL-3.0";
    qt.copyright="The Qt Company"; qt.source_url="https://qt.io"; qt.attribution="Qt";
    qt.attribution_required=true; qt.notice_required=true;
    inventory.upsert(qt);
    LicenseRecord own; own.id="lumen"; own.component="LUMEN"; own.version="0.1";
    own.license="Proprietary"; own.copyright="Antonio"; own.attribution="LUMEN";
    inventory.upsert(own);
    TemplateRegistry templates;
    RecordTemplate tpl; tpl.id="lgpl"; tpl.name="LGPL component"; tpl.defaults=qt;
    templates.add(tpl);
    ComplianceProfile profile;
    auto issues = check_compliance(inventory, profile);
    SearchRequest request; request.query="qt";
    auto hits = search(inventory, request);
    auto encoded = export_inventory(inventory);
    Inventory restored;
    auto imported = import_inventory(encoded, restored, ImportMode::replace);
    bool codec = imported.ok && export_inventory(restored) == encoded;
    out[0]=static_cast<double>(inventory.records().size());
    out[1]=static_cast<double>(templates.list().size());
    out[2]=2.0;
    out[3]=static_cast<double>(issues.size());
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

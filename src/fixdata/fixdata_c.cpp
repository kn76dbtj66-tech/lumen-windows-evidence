#include "lumen/fixdata/fixdata_c.h"
#include "lumen/fixdata/fixdata.hpp"
int lumen_fixdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::fixdata;
    Profile profile{"standard","2-channel",{{1,"Dimmer","Intensity"},{2,"Color","Color wheel"}}};
    Catalog catalog;
    catalog.add_fixture(Fixture{"aurora","Aster Labs","Beam 200",{"wash","led"},{profile}});
    catalog.add_fixture(Fixture{"zen","Zeta Works","Spot 50",{"spot"},{profile}});
    catalog.add_template(FixtureTemplate{"starter","Starter","Nova","Wash 10",{"wash"},profile});
    catalog.add_preset(Preset{"spots","Spot fixtures",Filter{"spot","",""}});
    Filter query; query.query = "BEAM";
    auto hits = catalog.search(query);
    auto exported = catalog.export_data();
    Catalog restored; bool codec = restored.import_data(exported) && restored.export_data() == exported;
    out[0]=static_cast<double>(catalog.fixture_count());
    out[1]=static_cast<double>(catalog.template_count());
    out[2]=static_cast<double>(catalog.preset_count());
    out[3]=static_cast<double>(hits.size());
    out[4]=static_cast<double>(profile.channels.size());
    out[5]=static_cast<double>(exported.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

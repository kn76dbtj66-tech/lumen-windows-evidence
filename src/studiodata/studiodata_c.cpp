#include "lumen/studiodata/studiodata_c.h"
#include "lumen/studiodata/studiodata.hpp"
int lumen_studiodata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::studiodata;
    StudioData data; std::string error;
    data.add_definition(FixtureDefinition{"rgbw.standard","Lumen Labs","Photon 4","Standard",
        {{"Red",1},{"Green",2},{"Blue",3},{"White",4}}}, &error);
    data.add_fixture(Fixture{"fixture-b","rgbw.standard","Wash Beta",1,10,{10,20,30,40}}, &error);
    data.add_fixture(Fixture{"fixture-a","rgbw.standard","Wash Alpha",2,10,{50,60,70,80}}, &error);
    data.add_preset(ValueSet{"preset-blue","Blue look","rgbw.standard",{0,0,255,20}}, &error);
    data.add_template(ValueSet{"template-stage","Stage wash","rgbw.standard",{1,2,3,4}}, &error);
    data.instantiate_template("template-stage","fixture-c","Wash Gamma",1,30,&error);
    FixtureFilter filter; filter.query = "PHOTON";
    auto hits = data.search_fixtures(filter);
    auto profile = encode_profile(data);
    StudioData restored; bool codec = decode_profile(profile, restored, &error) &&
                                      encode_profile(restored) == profile;
    out[0]=static_cast<double>(data.definitions().size());
    out[1]=static_cast<double>(data.fixtures().size());
    out[2]=static_cast<double>(data.presets().size());
    out[3]=static_cast<double>(data.templates().size());
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(profile.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

#include "lumen/testdata/testdata_c.h"
#include "lumen/testdata/testdata.hpp"
int lumen_testdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::testdata;
    SuiteRegistry suites; TemplateRegistry templates; std::string error;
    TestSuite suite; suite.id="core"; suite.name="Core"; suite.description="Demo suite";
    suite.cases={{"dmx","DMX merge","core",{"dmx"},true},
                 {"cue","Cue tracking","core",{"cue"},true},
                 {"perf","Perf budget","perf",{"perf"},false}};
    suites.add(suite, &error);
    ProfileTemplate tpl; tpl.id="ci"; tpl.name="CI"; tpl.description="CI profile";
    tpl.kind=TemplateKind::preset; tpl.values={{"config","Release"},{"jobs","4"}};
    templates.add(tpl, &error);
    SuiteQuery query; query.text="dmx";
    auto hits = suites.search(query);
    Profile profile{{"config","Release"},{"jobs","4"}};
    auto encoded = export_profile(profile, &error);
    auto decoded = encoded ? import_profile(*encoded, &error) : std::optional<Profile>{};
    bool codec = decoded && *decoded == profile;
    out[0]=static_cast<double>(suites.size());
    out[1]=static_cast<double>(templates.size());
    out[2]=static_cast<double>(suite.cases.size());
    out[3]=2.0;
    out[4]=static_cast<double>(hits.size());
    out[5]=encoded?static_cast<double>(encoded->size()):0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}

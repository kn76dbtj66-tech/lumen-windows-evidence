#include "lumen/stagedata/stagedata_c.h"
#include "lumen/stagedata/stagedata.hpp"
int lumen_stagedata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::stagedata;
    StagePlot plot; plot.id="main-stage"; plot.name="Main Stage";
    plot.width_mm=12000.0; plot.height_mm=8000.0;
    Fixture f1; f1.id="f1"; f1.name="Wash Left"; f1.template_id="wash-template";
    f1.type="LED"; f1.universe=1; f1.address=1; f1.x_mm=10.0; f1.y_mm=250.0;
    Fixture f2=f1; f2.id="f2"; f2.name="Spot Right"; f2.address=20; f2.x_mm=20.0;
    plot.fixtures={f1,f2};
    StagePlotRegistry registry;
    FixtureTemplate tpl; tpl.id="wash-template"; tpl.name="Wash"; tpl.type="LED"; tpl.channels=16;
    registry.set_template(tpl);
    registry.set_preset({"front","Front wash",{f1,f2}});
    registry.set_plot(plot);
    FixtureFilter filter; filter.text="wash";
    auto hits = search(plot, filter);
    auto encoded = export_plot(plot);
    auto restored = encoded ? import_plot(*encoded.value) : Result<StagePlot>{};
    bool codec = restored && *restored.value == plot;
    out[0]=static_cast<double>(registry.templates().size());
    out[1]=static_cast<double>(registry.presets().size());
    out[2]=static_cast<double>(registry.plots().size());
    out[3]=static_cast<double>(plot.fixtures.size());
    out[4]=static_cast<double>(hits.size());
    out[5]=encoded?static_cast<double>(encoded.value->size()):0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}

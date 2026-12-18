#include "lumen/paldata/paldata_c.h"
#include "lumen/paldata/paldata.hpp"
int lumen_paldata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::paldata;
    Palette amber{"amber","Amber Glow",{"evening","warm"},
        {{0,0x241020FFu},{5000,0xD95242FFu},{10000,0xFFE080FFu}},
        {Interpolation::Linear,ColorSpace::SRgb,false}};
    Registry registry; registry.insert(amber);
    auto ocean = instantiate_preset("ocean", "ocean-blue");
    if (ocean) registry.insert(*ocean);
    auto by_text = registry.search(Filter{"GLOW",{},SortBy::Name,false});
    auto by_tag = registry.search(Filter{"",{"WARM"},SortBy::Id,false});
    auto exported = registry.export_data();
    Registry restored; bool codec = exported && restored.import_data(*exported) &&
                                    restored.export_data() == exported;
    out[0]=static_cast<double>(registry.all().size());
    out[1]=static_cast<double>(built_in_presets().size());
    out[2]=static_cast<double>(amber.stops.size());
    out[3]=static_cast<double>(by_text.size());
    out[4]=static_cast<double>(by_tag.size());
    out[5]=exported?static_cast<double>(exported->size()):0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}

#include "lumen/attrdata/attrdata_c.h"
#include "lumen/attrdata/attrdata.hpp"
int lumen_attrdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::attrdata;
    Registry registry;
    registry.set(Attribute{"dimmer","Dimmer","%",0.75});
    registry.set(Attribute{"color","Color mix","",Color{12,34,56,0}});
    registry.set(Attribute{"beam","Beam position","deg",Beam{10.0,-5.0,2.0,1.0,0.5,0.0}});
    ColorRegistry colors; colors.add("Amber", Color{255,96,0,0}); colors.add("Blue", Color{0,32,255,0});
    PresetCatalog presets;
    presets.save(Preset{"stage","Stage look",{Attribute{"dimmer","Dimmer","%",0.5}}});
    TemplateCatalog templates;
    templates.save(AttributeTemplate{"quiet","Quiet template",{Attribute{"dimmer","Dimmer","%",0.1}}});
    SearchQuery query; query.text = "COLOR"; query.kind = Kind::Color;
    auto hits = registry.search(query);
    std::string encoded; bool enc = export_profile(registry, "Studio", encoded);
    Registry imported; bool codec = enc && import_profile(encoded, imported) && imported.all() == registry.all();
    out[0]=static_cast<double>(registry.size());
    out[1]=static_cast<double>(colors.search().size());
    out[2]=static_cast<double>(presets.all().size());
    out[3]=static_cast<double>(templates.all().size());
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

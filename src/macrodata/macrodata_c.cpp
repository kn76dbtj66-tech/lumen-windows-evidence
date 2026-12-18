#include "lumen/macrodata/macrodata_c.h"
#include "lumen/macrodata/macrodata.hpp"
int lumen_macrodata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::macrodata;
    Registry registry; std::string error;
    Macro macro; macro.id="blackout"; macro.name="Blackout"; macro.tags={"safety"};
    macro.triggers={{"t1","button","go",true},{"t2","midi","note36",true}};
    registry.add(macro, &error);
    registry.add_template({"tpl1","Starter",{"tpl-macro","Starter","",{},true,{}}}, &error);
    Profile profile{"show","Demo Show",{macro}};
    registry.add_preset({"preset1","Live",profile}, &error);
    std::string encoded; encode_profile(profile, encoded);
    Profile decoded; bool codec = decode_profile(encoded, decoded).ok && decoded == profile;
    Query q; q.enabled = true;
    out[0]=static_cast<double>(registry.size());
    out[1]=static_cast<double>(registry.templates().size());
    out[2]=static_cast<double>(registry.presets().size());
    out[3]=static_cast<double>(macro.triggers.size());
    out[4]=static_cast<double>(registry.query(q).size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

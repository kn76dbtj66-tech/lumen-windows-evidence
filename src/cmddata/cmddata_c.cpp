#include "lumen/cmddata/cmddata_c.h"
#include "lumen/cmddata/cmddata.hpp"
int lumen_cmddata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::cmddata;
    Registry registry;
    registry.add_command({"echo","write text"});
    registry.add_command({"set","set a value"});
    registry.add_macro({"inner","one step",{"set $1"}});
    registry.add_macro({"outer","nested steps",{"inner $1","echo done"}});
    auto expanded = registry.expand_script("outer \"two words\"");
    Profile profile; profile.name = "demo";
    profile.commands = {{"echo","say text"}};
    profile.macros = {{"run","example",{"echo $1"}}};
    profile.presets = {{"starter","basic",{"echo hello"}}};
    profile.templates = {{"greeting","personalized","echo ${who}"}};
    auto encoded = export_profile(profile);
    bool codec = export_profile(import_profile(encoded)) == encoded;
    out[0]=static_cast<double>(profile.commands.size());
    out[1]=static_cast<double>(profile.macros.size());
    out[2]=static_cast<double>(profile.presets.size());
    out[3]=static_cast<double>(profile.templates.size());
    out[4]=static_cast<double>(expanded.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

#include "lumen/portdata/portdata_c.h"
#include "lumen/portdata/portdata.hpp"
int lumen_portdata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::portdata;
    Profile profile; profile.id="linux-demo"; profile.name="Linux Demo";
    profile.platform=Platform::Linux; profile.settings={{"mode","demo"}};
    Port port; port.id="u1"; port.name="Universo 1"; port.protocol="virtual";
    port.endpoint="demo"; port.universe=1; port.enabled=false; port.tags={"demo"};
    profile.ports={port};
    ProfileRegistry registry; registry.upsert(profile);
    PresetCatalog presets; presets.upsert({"base","Base",profile});
    TemplateCatalog templates; templates.upsert({"port","Porta",port});
    PortFilter filter; filter.text="demo";
    auto hits = searchPorts(profile, filter);
    auto encoded = encodeProfile(profile);
    auto decoded = decodeProfile(encoded);
    bool codec = static_cast<bool>(decoded) && encodeProfile(decoded.profile) == encoded;
    out[0]=static_cast<double>(registry.ids().size());
    out[1]=static_cast<double>(profile.ports.size());
    out[2]=static_cast<double>(presets.ids().size());
    out[3]=static_cast<double>(templates.ids().size());
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

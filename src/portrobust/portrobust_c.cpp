#include "lumen/portrobust/portrobust_c.h"
#include "lumen/portrobust/portrobust.hpp"
int lumen_portrobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::portrobust;
    Registry registry; std::string error;
    Profile profile; profile.id="linux-demo"; profile.name="Linux Demo";
    profile.platform=Platform::linux_os; profile.description="demo robustezza";
    profile.tags={"demo"}; profile.settings={{"mode","demo"}};
    registry.add(profile, &error);
    auto templates = templates_for(Platform::linux_os);
    auto issues = validate(profile);
    auto recovery = registry.recovery_check();
    SearchQuery query; query.text="demo";
    auto hits = registry.search(query);
    auto encoded = encode_profile(profile);
    auto decoded = decode_profile(encoded, &error);
    bool codec = decoded.has_value() && encode_profile(*decoded) == encoded;
    out[0]=static_cast<double>(registry.profiles().size());
    out[1]=static_cast<double>(templates.size());
    out[2]=static_cast<double>(issues.size());
    out[3]=recovery.clean?1.0:0.0;
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

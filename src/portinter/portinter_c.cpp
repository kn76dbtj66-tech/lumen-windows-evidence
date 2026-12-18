#include "lumen/portinter/portinter_c.h"
#include "lumen/portinter/portinter.hpp"
int lumen_portinter_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::portinter;
    auto registry = ProfileRegistry::platform_defaults();
    const Profile* linux_profile = registry.find("default-linux");
    Workspace workspace;
    workspace.add_item({"one", {{"color","blue"}}});
    workspace.add_item({"two", {{"color","red"}}});
    workspace.select_all();
    ProfileQuery query; query.text = "default";
    auto hits = registry.list(query);
    std::string error;
    auto encoded = encode_profile(*linux_profile, &error);
    auto decoded = decode_profile(encoded);
    bool codec = static_cast<bool>(decoded) &&
                 encode_profile(*decoded.profile, &error) == encoded;
    out[0]=static_cast<double>(registry.list().size());
    out[1]=static_cast<double>(linux_profile->bindings.size());
    out[2]=static_cast<double>(workspace.selected_ids().size());
    out[3]=static_cast<double>(workspace.items().size());
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

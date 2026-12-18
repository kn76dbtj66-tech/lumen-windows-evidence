#include "lumen/instgate/instgate_c.h"
#include "lumen/instgate/instgate.hpp"
int lumen_instgate_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::instgate;
    Registry registry;
    Package package;
    package.id = "lumen-win"; package.name = "LUMEN";
    package.version = "1.0.0"; package.publisher = "LUMEN";
    package.install_dir = "C:/Program Files/LUMEN";
    package.uninstall.display_name = "LUMEN";
    package.sections.push_back({"Setup", {"AppName=LUMEN"}});
    package.payloads.push_back({"Lumen.exe", 1024, "sha256:demo"});
    package.shortcuts.push_back({"LUMEN", "{app}/Lumen.exe", ""});
    registry.add_package(package);
    int ready = 0; bool built = false;
    for (const auto& entry : registry.packages()) {
        auto readiness = evaluate(entry);
        if (readiness.ready) ++ready;
        built = built || readiness.installer_built;
    }
    auto hits = registry.search();
    auto encoded = registry.encode();
    std::string error;
    auto decoded = Registry::decode(encoded, &error);
    bool codec = decoded.has_value() && decoded->encode() == encoded;
    out[0]=static_cast<double>(registry.packages().size());
    out[1]=static_cast<double>(registry.presets().size());
    out[2]=static_cast<double>(ready);
    out[3]=static_cast<double>(hits.size());
    out[4]=static_cast<double>(encoded.size());
    out[5]=built?1.0:0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}

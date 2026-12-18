#include "lumen/winstall/winstall_c.h"
#include "lumen/winstall/winstall.hpp"
#include <string>
int lumen_winstall_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::winstall;
    Manifest m; m.product_id = "lumen"; m.product_name = "LUMEN"; m.version = "1.0.0";
    m.install_directory = "C:/Program Files/LUMEN";
    m.components = {{"core", "Core", true}, {"fixtures", "Fixture library", true}};
    m.files = {{"lumen.exe", "lumen.exe", "core", true},
               {"fixtures.db", "data/fixtures.db", "fixtures", false}};
    m.shortcuts = {{"LUMEN", "lumen.exe", "", "", "core"}};
    auto install = make_install_plan(m);
    Manifest newer = m; newer.version = "1.0.1";
    auto upgrade = make_upgrade_plan(m, newer);
    auto uninstall = make_uninstall_plan(m);
    auto checklist = make_signing_checklist();
    auto encoded = encode_manifest(m);
    Manifest decoded; std::string err;
    bool codec_ok = decode_manifest(encoded, decoded, &err) && decoded.files.size() == m.files.size() && decoded.components.size() == m.components.size(); // decode canonicalizes order
    out[0] = static_cast<double>(m.components.size());
    out[1] = static_cast<double>(m.files.size());
    out[2] = static_cast<double>(install.steps.size());
    out[3] = static_cast<double>(upgrade.steps.size());
    out[4] = static_cast<double>(uninstall.steps.size());
    out[5] = static_cast<double>(checklist.tasks.size());
    out[6] = codec_ok ? 1.0 : 0.0;
    return 7;
}

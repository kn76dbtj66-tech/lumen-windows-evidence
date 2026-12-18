#include "lumen/windata/windata_c.h"
#include "lumen/windata/windata.hpp"
int lumen_windata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::windata;
    Profile profile; profile.id="win-demo"; profile.name="Lumen Demo";
    profile.version="0.1"; profile.target="windows-x64"; profile.configuration="Release";
    profile.metadata={{"channel","demo"}};
    profile.artifacts={{"LUMEN.exe",1048576,"demo",true},{"LUMEN.msi",2097152,"demo",true}};
    profile.checklist={{"build","Build exists",true,CheckState::passed,"ci"},
                       {"sig","Signature verified",true,CheckState::pending,""},
                       {"scan","Defender scan",false,CheckState::pending,""}};
    PackagingRegistry registry;
    registry.upsert(profile);
    registry.add_template("Windows Release", profile);
    auto qa = summarize(profile.checklist);
    auto encoded = encode_profile(profile);
    auto decoded = encoded ? decode_profile(*encoded) : std::optional<Profile>{};
    bool codec = decoded && encode_profile(*decoded) == encoded;
    out[0]=1.0;
    out[1]=static_cast<double>(registry.template_names().size());
    out[2]=static_cast<double>(profile.artifacts.size());
    out[3]=static_cast<double>(profile.checklist.size());
    out[4]=static_cast<double>(qa.passed_required);
    out[5]=encoded?static_cast<double>(encoded->size()):0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}

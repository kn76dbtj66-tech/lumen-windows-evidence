#include "lumen/leddata/leddata_c.h"
#include "lumen/leddata/leddata.hpp"
int lumen_leddata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::leddata;
    Wall wall; wall.id="main-wall"; wall.name="Main Wall";
    wall.pixel_width=1920; wall.pixel_height=1080;
    wall.width_mm=6000.0; wall.height_mm=3375.0; wall.processor="demo-processor";
    WallRegistry registry; std::string error; registry.upsert(wall, &error);
    TemplateRegistry templates;
    Profile profile; profile.id="show"; profile.name="Demo Show";
    profile.refresh_hz=60; profile.walls={wall};
    auto encoded = export_profile(profile, &error);
    auto restored = encoded ? import_profile(*encoded, &error) : std::optional<Profile>{};
    bool codec = restored && *restored == profile;
    out[0]=static_cast<double>(registry.list().size());
    out[1]=static_cast<double>(templates.list().size());
    out[2]=static_cast<double>(wall.pixel_width);
    out[3]=static_cast<double>(wall.pixel_height);
    out[4]=static_cast<double>(profile.refresh_hz);
    out[5]=encoded?static_cast<double>(encoded->size()):0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}

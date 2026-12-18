#include "lumen/venuedata/venuedata_c.h"
#include "lumen/venuedata/venuedata.hpp"
int lumen_venuedata_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::venuedata;
    Venue venue; venue.id="hall-a"; venue.name="Grand Chief Hall";
    venue.width_m=24.0; venue.depth_m=18.0; venue.height_m=12.0;
    venue.zones.push_back({"stage-1","Main Stage","performance",4.0,2.0,0.0,16.0,8.0,8.0});
    VenueRegistry registry; std::string error; registry.add(venue, &error);
    TemplateLibrary library;
    for (auto& preset : built_in_presets()) library.add(preset, &error);
    auto encoded = export_venue(venue, &error);
    Venue imported;
    bool codec = encoded && import_venue(*encoded, imported, &error) && imported == venue;
    out[0]=static_cast<double>(registry.size());
    out[1]=static_cast<double>(library.size());
    out[2]=static_cast<double>(venue.zones.size());
    out[3]=venue.width_m; out[4]=venue.depth_m;
    out[5]=encoded?static_cast<double>(encoded->size()):0.0;
    out[6]=codec?1.0:0.0;
    return 7;
}

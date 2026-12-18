#include "lumen/kioskpi/kioskpi_c.h"
#include "lumen/kioskpi/kioskpi.hpp"
int lumen_kioskpi_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::kioskpi;
    KioskPi kiosk;
    kiosk.add_preset(Preset::ticketing);
    kiosk.add_preset(Preset::information);
    kiosk.start("preset-ticketing", 0);
    SearchOptions query; query.query="preset";
    auto hits = kiosk.search_profiles(query);
    const DisplayProfile* active = kiosk.find_profile(kiosk.active_profile_id());
    auto encoded = KioskPi::encode_profile(*active);
    auto decoded = KioskPi::decode_profile(encoded);
    bool codec = decoded.has_value() && KioskPi::encode_profile(*decoded) == encoded;
    out[0]=static_cast<double>(kiosk.profile_count());
    out[1]=active!=nullptr?1.0:0.0;
    out[2]=static_cast<double>(static_cast<int>(kiosk.state()));
    out[3]=static_cast<double>(kiosk.recovery_count());
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

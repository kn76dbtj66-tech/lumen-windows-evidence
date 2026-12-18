#include "lumen/kioskhead/kioskhead_c.h"
#include "lumen/kioskhead/kioskhead.hpp"
int lumen_kioskhead_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::kioskhead;
    ProfileLibrary library;
    Profile profile; profile.id="headless-demo"; profile.name="Headless Demo";
    profile.settings={{"mode","kiosk"}};
    library.add_profile(profile);
    library.add_preset("headless-demo", Preset{"base","Base",{{"mode","kiosk"}}});
    SessionRegistry registry;
    Session session; session.id="s1"; session.label="Sessione demo";
    session.profile_id="headless-demo"; session.last_heartbeat_ms=0;
    registry.add(session);
    Watchdog watchdog;
    auto events = watchdog.poll(registry, 1000);
    ProfileFilter filter; filter.text="headless";
    auto hits = library.search(filter);
    auto encoded = encode_profile(profile);
    Profile decoded; std::string error;
    bool codec = decode_profile(encoded, decoded, &error) &&
                 encode_profile(decoded) == encoded;
    out[0]=static_cast<double>(library.search().size());
    out[1]=static_cast<double>(registry.all().size());
    out[2]=1.0;
    out[3]=static_cast<double>(events.size());
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

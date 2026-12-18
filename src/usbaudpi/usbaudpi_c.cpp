#include "lumen/usbaudpi/usbaudpi_c.h"
#include "lumen/usbaudpi/usbaudpi.hpp"
int lumen_usbaudpi_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::usbaudpi;
    ProfileRegistry registry; std::string error;
    Device device; device.id="usb-demo"; device.name="Interfaccia USB Demo";
    device.vendor_id=0x1234; device.product_id=0x5678;
    registry.upsert_device(device, &error);
    Profile profile; profile.id="director-in"; profile.name="Director Input";
    profile.device_id="usb-demo"; profile.tags={"director"};
    registry.upsert_profile(profile, &error);
    auto issues = validate_profile(profile);
    SearchOptions options; options.query="director";
    auto hits = search_profiles(registry, options);
    auto encoded = encode_profile(profile);
    Profile decoded;
    bool codec = decode_profile(encoded, decoded, &error) &&
                 encode_profile(decoded) == encoded;
    out[0]=static_cast<double>(registry.devices().size());
    out[1]=static_cast<double>(registry.profiles().size());
    out[2]=static_cast<double>(preset_templates().size());
    out[3]=static_cast<double>(issues.size());
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

#include "lumen/usbupd/usbupd_c.h"
#include "lumen/usbupd/usbupd.hpp"
int lumen_usbupd_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::usbupd;
    Package package; package.id="lumen-1.3.0"; package.version={1,3,0};
    package.channel=Channel::stable; package.device_model="Raspberry Pi 5";
    package.checksum_sha256=std::string(64,'a'); package.size_bytes=1048576;
    package.signature={"ed25519","demo-key",package.checksum_sha256,std::string(128,'b')};
    PackageRegistry registry; registry.add(package);
    DeviceProfile profile; profile.installed_version={1,2,0};
    profile.installed_checksum=std::string(64,'c');
    auto check = check_update(profile, package);
    SearchQuery query; query.channel=Channel::stable;
    auto hits = registry.search(query);
    auto encoded = encode_package(package);
    auto decoded = decode_package(encoded);
    bool codec = decoded.has_value() && encode_package(*decoded) == encoded;
    out[0]=static_cast<double>(registry.size());
    out[1]=static_cast<double>(search_presets().size());
    out[2]=static_cast<double>(profile_templates().size());
    out[3]=check.allowed?1.0:0.0;
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

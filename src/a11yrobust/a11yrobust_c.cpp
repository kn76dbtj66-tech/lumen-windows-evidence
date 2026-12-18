#include "lumen/a11yrobust/a11yrobust_c.h"
#include "lumen/a11yrobust/a11yrobust.hpp"
int lumen_a11yrobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::a11yrobust;
    Profile profile; profile.locale="it-IT"; profile.screen_reader=true; profile.text_scale_percent=125;
    auto encoded = encode_profile(profile);
    auto decoded = decode_profile(encoded);
    auto corrupt = encoded; corrupt[corrupt.size()-1] = corrupt.back()=='0' ? '1' : '0';
    auto recovered = recover_profile(corrupt, default_profile());
    HelpCatalog catalog; catalog.locale="it-IT";
    catalog.entries.push_back(HelpEntry{"patch","Patch","Come patchare"});
    int rejected = 0, mutations = 0;
    for (std::size_t i = 0; i < encoded.size(); i += 4) {
        auto bad = encoded; bad[i] ^= 0x20; ++mutations;
        if (!decode_profile(bad).ok) ++rejected;
    }
    out[0] = is_valid_locale(profile.locale) ? 1.0 : 0.0;
    out[1] = validate_profile(profile) == Error::None ? 1.0 : 0.0;
    out[2] = static_cast<double>(encoded.size());
    out[3] = static_cast<double>(rejected);
    out[4] = recovered.used_fallback || recovered.used_safe_default ? 1.0 : 0.0;
    out[5] = validate_catalog(catalog) == Error::None ? 1.0 : 0.0;
    out[6] = decoded.ok && encode_profile(decoded.profile) == encoded ? 1.0 : 0.0;
    (void)mutations;
    return 7;
}

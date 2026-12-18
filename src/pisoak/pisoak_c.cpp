#include "lumen/pisoak/pisoak_c.h"
#include "lumen/pisoak/pisoak.hpp"
int lumen_pisoak_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::pisoak;
    CampaignRegistry registry;
    for (const auto& templ : templates()) {
        auto campaign = create_campaign_from_template("demo-" + templ.id, templ.id);
        if (campaign) registry.upsert(*campaign);
    }
    auto all = registry.search();
    const Campaign& first = all.front();
    auto series = make_thermal_series(first.profile);
    auto report = check_thermal(series, first.profile.thresholds);
    SearchFilter filter; filter.query = first.name;
    auto hits = registry.search(filter);
    auto encoded = encode_profile(first.profile);
    auto decoded = decode_profile(encoded);
    bool codec = decoded.has_value() && encode_profile(*decoded) == encoded;
    out[0]=static_cast<double>(registry.size());
    out[1]=static_cast<double>(templates().size());
    out[2]=report.passed?1.0:0.0;
    out[3]=static_cast<double>(series.size());
    out[4]=static_cast<double>(hits.size());
    out[5]=static_cast<double>(encoded.size());
    out[6]=codec?1.0:0.0;
    return 7;
}

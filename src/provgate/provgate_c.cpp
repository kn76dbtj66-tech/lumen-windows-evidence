#include "lumen/provgate/provgate_c.h"
#include "lumen/provgate/provgate.hpp"
#include <string>
extern "C" int lumen_provgate_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    using namespace lumen::provgate;
    Registry reg;
    auto mk = [](const char* id, const char* cat, double dur, LicenseKind kind, bool verified, bool permitted, bool claimed) {
        Record r; r.id = id; r.source_url = std::string("https://example.org/") + id; r.author = "Demo Author";
        r.exact_license = "CC BY 4.0"; r.license_kind = kind; r.license_verified = verified;
        r.verification_date = "2026-12-18"; r.duration_seconds = dur; r.category = cat;
        r.download_permitted = permitted; r.download_permission_verified = permitted;
        r.authorization_claimed = claimed; r.tags = {"ambient", "pulse"};
        return r;
    };
    reg.insert(mk("cc-concert", "concerti", 3600.0, LicenseKind::cc_by, true, true, false));
    reg.insert(mk("cc-dj", "dj-club", 7200.0, LicenseKind::cc_by_sa, true, true, false));
    reg.insert(mk("claimed-only", "concerti", 5400.0, LicenseKind::unknown, false, false, true));
    reg.insert(mk("restricted", "teatro", 1800.0, LicenseKind::restricted, true, false, false));
    SearchQuery q; q.ingestible = true;
    const auto ok = reg.search(q);
    const auto stats = reg.statistics();
    const auto enc = encode(*reg.find("cc-concert"));
    const auto dec = decode(enc);
    out[0] = static_cast<double>(reg.size());
    out[1] = static_cast<double>(ok.size());
    out[2] = stats.total_hours;
    out[3] = stats.category_hours.count("concerti") ? stats.category_hours.at("concerti") : 0.0;
    out[4] = evaluate(*reg.find("claimed-only")).ingestible ? 1.0 : 0.0;
    out[5] = evaluate(*reg.find("restricted")).ingestible ? 1.0 : 0.0;
    out[6] = (dec && dec->id == "cc-concert") ? 1.0 : 0.0;
    return 7;
}

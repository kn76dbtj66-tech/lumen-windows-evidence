// S03.03 asset registry C ABI (Vega).
#include "lumen/assets/assets_c.h"

#include <algorithm>
#include <cstring>
#include <string>

#include "lumen/assets/assets.hpp"

struct lumen_assets {
    lumen::assets::AssetRegistry reg;
    bool seeded = false;
};

namespace {
int copyOut(const std::string& s, char* buf, int cap) {
    if (buf == nullptr || cap <= 0) return 0;
    const std::size_t n =
        std::min(s.size(), static_cast<std::size_t>(cap - 1));
    std::memcpy(buf, s.data(), n);
    buf[n] = '\0';
    return static_cast<int>(n);
}
}  // namespace

extern "C" {

lumen_assets* lumen_assets_create(void) { return new lumen_assets(); }
void lumen_assets_destroy(lumen_assets* a) { delete a; }

int lumen_assets_seed_demo(lumen_assets* a) {
    if (a == nullptr) return 1;
    a->reg = lumen::assets::makeDemoRegistry();
    a->seeded = true;
    const auto s = a->reg.stats();
    return (s.entries == 6 && s.blobs == 5 && s.dedupHits == 1 &&
            s.ok == 4 && s.missing == 1 && s.corrupt == 1 &&
            s.totalPins == 1)
               ? 0
               : 2;
}
int lumen_assets_entry_count(lumen_assets* a) {
    return a ? static_cast<int>(a->reg.stats().entries) : 0;
}
int lumen_assets_blob_count(lumen_assets* a) {
    return a ? static_cast<int>(a->reg.stats().blobs) : 0;
}
int lumen_assets_dedup_hits(lumen_assets* a) {
    return a ? static_cast<int>(a->reg.stats().dedupHits) : 0;
}
int lumen_assets_ok_count(lumen_assets* a) {
    return a ? static_cast<int>(a->reg.stats().ok) : 0;
}
int lumen_assets_missing_count(lumen_assets* a) {
    return a ? static_cast<int>(a->reg.stats().missing) : 0;
}
int lumen_assets_corrupt_count(lumen_assets* a) {
    return a ? static_cast<int>(a->reg.stats().corrupt) : 0;
}
int lumen_assets_unknown_count(lumen_assets* a) {
    return a ? static_cast<int>(a->reg.stats().unknown) : 0;
}
int lumen_assets_total_pins(lumen_assets* a) {
    return a ? a->reg.stats().totalPins : 0;
}
int lumen_assets_saved_bytes(lumen_assets* a) {
    return a ? static_cast<int>(a->reg.stats().savedBytes) : 0;
}
int lumen_assets_logical_bytes(lumen_assets* a) {
    return a ? static_cast<int>(a->reg.stats().logicalBytes) : 0;
}
int lumen_assets_summary(lumen_assets* a, char* buf, int cap) {
    return a ? copyOut(a->reg.summary(), buf, cap) : 0;
}
int lumen_assets_export_manifest(lumen_assets* a, char* buf, int cap) {
    return a ? copyOut(a->reg.exportManifest(), buf, cap) : 0;
}

}  // extern "C"

// Coordinator C ABI for Luna Max S39.24 driver matrix.
#include "lumen/drvmat/drvmat.hpp"
using namespace lumen::drvmat;
extern "C" {
int lumen_drvmat_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    Matrix m = make_default_matrix();
    auto audit = audit_coverage(m);
    auto win = lookup_compatibility(m, AdapterClass::EnttecPro,
                                    OperatingSystem::Windows);
    auto lin = lookup_compatibility(m, AdapterClass::ArtNet,
                                    OperatingSystem::Linux);
    auto enc = encode_matrix(m);
    auto dec = enc ? decode_matrix(*enc) : std::nullopt;
    out[0] = static_cast<double>(m.size());
    out[1] = audit.complete() ? 1 : 0;
    out[2] = win ? 1 : 0;
    out[3] = lin && lin.entry->driver_model != DriverModel::Vendor ? 1 : 0;
    out[4] = !unknown_device_fallback(Language::Italian).empty() ? 1 : 0;
    out[5] = dec && dec->size() == m.size() ? 1 : 0;
    out[6] = static_cast<double>(audit.expected_cells);
    return 7;
}
}

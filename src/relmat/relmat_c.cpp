// Coordinator C ABI for Luna Max M18.06 release matrix.
#include "lumen/relmat/relmat.hpp"
using namespace lumen::relmat;
extern "C" {
int lumen_relmat_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    ReleaseMatrix m; m.release = "1.0";
    ReleaseTarget win; win.platform = "windows"; win.architecture = "x64";
    win.configuration = "release";
    win.artifacts.push_back({"exe", "LUMEN.exe", Status::implemented, true, "mingw"});
    win.artifacts.push_back({"installer", "Installer", Status::partial, true, ""});
    m.targets.push_back(win);
    m.blockers.push_back({"b1", "", "Windows native run", "antonio", false});
    m.gates.push_back({"g1", "QA sign-off", "", true, false, "", ""});
    bool valid = validate(m).ok;
    unsigned readiness = readiness_percent(m);
    auto enc = encode(m);
    auto dec = enc.ok ? decode(enc.data) : DecodeResult{};
    out[0] = valid ? 1 : 0;
    out[1] = static_cast<double>(readiness);
    out[2] = static_cast<double>(m.targets.size());
    out[3] = static_cast<double>(m.blockers.size());
    out[4] = static_cast<double>(m.gates.size());
    out[5] = dec.ok && dec.matrix.release == "1.0" ? 1 : 0;
    out[6] = static_cast<double>(win.artifacts.size());
    return 7;
}
}

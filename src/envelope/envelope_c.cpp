// Coordinator C ABI for Luna Max M13.01 safety envelope.
#include "lumen/envelope/envelope.hpp"
#include <cstdint>
using namespace lumen::envelope;
extern "C" {
int lumen_envelope_demo(double* out, int cap) {
    if (!out || cap < 8) return -1;
    Director concert(Profile::Concert);
    Decision ok = concert.submit(Intent{0, 0.8, 2.0, 0.0});
    Decision strobe = concert.submit(Intent{0, 0.8, 2.0, 40.0});
    Director theatre(Profile::Theatre);
    Decision t_ok = theatre.submit(Intent{0, 0.5, 0.5, 0.0});
    Decision t_strobe = theatre.submit(Intent{0, 0.5, 0.5, 5.0});
    Director club(Profile::Club);
    Decision c_strobe = club.submit(Intent{0, 0.9, 4.0, 8.0});
    Director unsafe;  // default fail-safe limits
    Decision u = unsafe.submit(Intent{0, 0.5, 1.0, 0.0});
    out[0] = ok.accepted ? 1 : 0;
    out[1] = strobe.accepted ? 1 : 0;
    out[2] = t_ok.accepted ? 1 : 0;
    out[3] = t_strobe.accepted ? 1 : 0;
    out[4] = c_strobe.accepted ? 1 : 0;
    out[5] = u.accepted ? 1 : 0;
    out[6] = static_cast<double>(concert.audit().size());
    out[7] = limits_for(Profile::Theatre).max_strobe_hz;
    return 8;
}
}

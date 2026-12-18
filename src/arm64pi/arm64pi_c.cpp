#include "lumen/arm64pi/arm64pi_c.h"
#include "lumen/arm64pi/arm64pi.hpp"

extern "C" int lumen_arm64pi_demo(double* out, int capacity) {
    if (!out || capacity < 7) return 0;
    auto values = lumen::arm64pi::demoValues();
    if (values.size() != 7) return 0;
    for (int i = 0; i < 7; ++i) out[i] = values[static_cast<std::size_t>(i)];
    return 7;
}

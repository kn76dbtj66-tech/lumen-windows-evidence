#include "lumen/progrobust/progrobust_c.h"
#include "lumen/progrobust/progrobust.hpp"
int lumen_progrobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::progrobust;
    ProgrammerState state{{"fixture_B", "fixture_A"},
                          {{"fixture_B", "dimmer", 100U}, {"fixture_A", "red", 200U}}};
    auto report = validate(state);
    auto encoded = encode_profile(state);
    auto decoded = encoded.ok() ? decode_profile(*encoded.bytes) : DecodeResult{};
    auto corrupt = encoded.bytes.value_or(std::vector<std::uint8_t>{});
    if (!corrupt.empty()) corrupt.back() ^= 0x01U;
    auto bad = decode_profile(corrupt);
    ProgrammerState broken{{"ok", "ok"}, {{"ok", "wide", 70000U}}};
    auto recovered = recover(broken, RecoveryPolicy::ClampAndDrop);
    out[0] = static_cast<double>(state.entries.size());
    out[1] = static_cast<double>(report.issues.size());
    out[2] = static_cast<double>(encoded.bytes ? encoded.bytes->size() : 0);
    out[3] = decoded.ok() ? 1.0 : 0.0;
    out[4] = !bad.ok() ? 1.0 : 0.0;
    out[5] = recovered.accepted ? 1.0 : 0.0;
    out[6] = decoded.ok() && decoded.state->entries.size() == state.entries.size() ? 1.0 : 0.0;
    return 7;
}

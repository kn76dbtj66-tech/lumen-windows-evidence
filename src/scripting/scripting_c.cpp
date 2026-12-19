// Coordinator C ABI for Luna Max S10.04 sandboxed scripting model.
#include "lumen/scripting/scripting.hpp"
using namespace lumen::scripting;
extern "C" {
int lumen_scripting_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    ParseResult parsed = parse_script(
        "let x = 2 + 3 * 4; repeat 2 { x = x + 1; } intent(\"level\", x);");
    ExecutionResult exec = parsed.ok() ? run(parsed.program) : ExecutionResult{};
    ParseResult blocked = parse_script("intent(\"network\", 1);");
    bool blocked_ok = blocked.ok() && !run(blocked.program).ok;
    ParseResult loop = parse_script("let n = 0; repeat 100000 { n = n + 1; }");
    RunOptions tight; tight.step_budget = 50;
    bool budget_ok = loop.ok() && !run(loop.program, tight).ok;
    Permissions perms = Permissions::demo_safe();
    bool caps = !perms.permits(Capability::Transmit) && !perms.permits(Capability::Laser) &&
                !perms.permits(Capability::File) && !perms.permits(Capability::Network);
    std::string src = "intent(\"cue\", \"intro\");";
    CodecResult dec = decode_script(encode_script(src));
    out[0] = parsed.ok() ? 1 : 0;
    out[1] = exec.ok && exec.intents.size() == 1 ? 1 : 0;
    out[2] = exec.ok && std::get<std::int64_t>(exec.intents.front().payload) == 16 ? 1 : 0;
    out[3] = blocked_ok ? 1 : 0;
    out[4] = budget_ok ? 1 : 0;
    out[5] = caps ? 1 : 0;
    out[6] = dec.ok && dec.source == src ? 1 : 0;
    return 7;
}
}

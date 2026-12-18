// Coordinator C ABI for Luna Max M8.09 render export model.
#include "lumen/renexp/renexp.hpp"
using namespace lumen::renexp;
extern "C" {
int lumen_renexp_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    ExportQueue q;
    StillImageSpec still; still.frame = 12;
    bool enq = q.enqueue({"job1", still}).ok;
    std::string started;
    bool run = q.startNext(&started) && started == "job1";
    bool prog = q.updateProgress("job1", 1).ok;
    auto name = renderFilenameTemplate("{project}_{frame:04}.{ext}", "show", 12, ExportFormat::Png);
    ExportPreset preset; preset.name = "hd";
    auto enc = encodePreset(preset);
    auto dec = enc.ok ? decodePreset(enc.data) : PresetDecodeResult{};
    const ExportJob* job = q.find("job1");
    out[0] = enq ? 1 : 0;
    out[1] = run ? 1 : 0;
    out[2] = prog && job ? job->progressFraction() : -1;
    out[3] = name.ok && name.value == "show_0012.png" ? 1 : 0;
    out[4] = dec.ok && dec.preset.name == "hd" ? 1 : 0;
    out[5] = static_cast<double>(q.jobs().size());
    out[6] = validate(preset).ok ? 1 : 0;
    return 7;
}
}

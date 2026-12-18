// Coordinator C ABI for Luna Max M14.07 voice ASR pipeline model.
#include "lumen/asrmodel/asrmodel.hpp"
#include <vector>
using namespace lumen::asrmodel;
extern "C" {
int lumen_asrmodel_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    VoiceAsrPipelineModel pipe;
    std::vector<float> loud(320, 0.5F), quiet(160, 0.0F);
    auto b1 = pipe.push_audio(loud);
    bool vad_speech = !b1.vad.empty() && b1.vad[0].speech;
    auto b2 = pipe.push_audio(quiet);
    bool vad_quiet = !b2.vad.empty() && !b2.vad[0].speech;
    auto no_wake = pipe.submit_hypothesis({"accendi le luci", 0.9F, HypothesisKind::Final});
    auto wake = pipe.submit_hypothesis({"lumen accendi le luci", 0.9F, HypothesisKind::Final});
    std::string enc;
    bool codec = encode_config(pipe.config(), enc) && decode_config(enc).ok;
    out[0] = static_cast<double>(b1.frames.size());
    out[1] = vad_speech ? 1 : 0;
    out[2] = vad_quiet ? 1 : 0;
    out[3] = no_wake.status == HypothesisStatus::RejectedWakeWord ? 1 : 0;
    out[4] = wake.accepted() && wake.transcript.is_final ? 1 : 0;
    out[5] = pipe.wake_gate_open() ? 1 : 0;
    out[6] = codec ? 1 : 0;
    return 7;
}
}

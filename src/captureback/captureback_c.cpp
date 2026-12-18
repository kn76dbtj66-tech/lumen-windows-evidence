// Coordinator C ABI for Luna Max S21.01 capture backends model.
#include "lumen/captureback/captureback.hpp"
using namespace lumen::captureback;
extern "C" {
int lumen_captureback_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    auto backends = backend_descriptors();
    CaptureRequest req{{48000, 44100}, {2, 1}, {SampleFormat::F32, SampleFormat::S16}};
    CaptureCapabilities caps{{44100, 48000}, {1, 2}, {SampleFormat::S16, SampleFormat::F32}};
    NegotiationResult neg = negotiate(req, caps);
    StreamMachine stream;
    bool flow = stream.apply(StreamEvent::Configure).accepted &&
                stream.apply(StreamEvent::Start).accepted &&
                stream.apply(StreamEvent::StartSucceeded).accepted &&
                stream.state() == StreamState::Running;
    RecoveryDecision rec = recovery_for(RecoveryPolicy{}, CaptureError::Transient, 1);
    BackendConfig cfg;
    auto enc = encode_backend_config(cfg);
    auto dec = enc ? decode_backend_config(enc.text) : ConfigDecodeResult{};
    out[0] = static_cast<double>(backends.size());
    out[1] = neg && neg.selected->sample_rate == 48000 ? 1 : 0;
    out[2] = flow ? 1 : 0;
    out[3] = rec.action == RecoveryAction::Retry ? 1 : 0;
    out[4] = static_cast<double>(rec.delay_ms);
    out[5] = dec && *dec.config == cfg ? 1 : 0;
    out[6] = describe(BackendId::Asio) && describe(BackendId::Asio)->model_only ? 1 : 0;
    return 7;
}
}

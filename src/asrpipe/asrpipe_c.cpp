// Coordinator C ABI for Luna Max S30.05 ASR pipeline model.
#include "lumen/asrpipe/asrpipe.hpp"
using namespace lumen::asrpipe;
namespace {
AudioChunk chunk(std::uint64_t seq, std::int16_t amp) {
    AudioChunk c; c.sequence = seq; c.captured_at_ms = seq * 10;
    c.samples = std::vector<std::int16_t>(480, amp);
    return c;
}
}
extern "C" {
int lumen_asrpipe_demo(double* out, int cap) {
    if (!out || cap < 7) return -1;
    PipelineConfig cfg;
    bool cfg_ok = validate_config(cfg).valid;
    AsrPipelineModel pipe(cfg);
    bool enq = pipe.enqueue(chunk(1, 8000)) == QueuePushResult::accepted &&
               pipe.enqueue(chunk(2, 8000)) == QueuePushResult::accepted;
    auto u1 = pipe.process_next();
    auto u2 = pipe.process_next();
    bool vad = u1.has_value() && u2.has_value();
    auto partial = pipe.apply_transcript(TranscriptHypothesis{1, 1, "vai con", 0.8, false});
    auto fin = pipe.apply_transcript(TranscriptHypothesis{1, 2, "vai con il ritornello", 0.95, true});
    auto low = pipe.apply_transcript(TranscriptHypothesis{2, 1, "rumore", 0.3, true});
    pipe.record_latency(LatencyStage::vad, 20);
    pipe.record_latency(LatencyStage::transcript_merge, 30);
    auto enc = encode_pcm16({0, 1000, -1000, 32767}, cfg);
    bool codec = enc && decode_pcm16(*enc, cfg).has_value();
    out[0] = cfg_ok && pipe.valid() ? 1 : 0;
    out[1] = enq ? 1 : 0;
    out[2] = vad ? 1 : 0;
    out[3] = partial == TranscriptApplyResult::accepted &&
             fin == TranscriptApplyResult::accepted ? 1 : 0;
    out[4] = low == TranscriptApplyResult::rejected_confidence ? 1 : 0;
    out[5] = pipe.latency_budget().within_budget() ? 1 : 0;
    out[6] = codec ? 1 : 0;
    return 7;
}
}

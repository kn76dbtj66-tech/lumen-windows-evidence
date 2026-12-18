#include "lumen/vidrobust/vidrobust_c.h"
#include "lumen/vidrobust/vidrobust.hpp"
int lumen_vidrobust_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::vidrobust;
    Clip clip;
    clip.id = "clip-a"; clip.uri = "intro.mp4"; clip.container = Container::mp4;
    clip.video_codec = Codec::h264; clip.audio_codec = Codec::aac;
    clip.width = 1920; clip.height = 1080; clip.duration_ms = 60000;
    clip.encoded_bytes = 50'000'000; clip.audio_channels = 2; clip.audio_sample_rate = 48000;
    Layer layer; layer.id = "layer-1"; layer.clip_id = "clip-a";
    layer.source_in_ms = 0; layer.source_out_ms = 60000;
    EncodeProfile enc; enc.id = "hd"; enc.container = Container::mp4;
    enc.video_codec = Codec::h264; enc.audio_codec = Codec::aac;
    enc.width = 1920; enc.height = 1080; enc.video_bitrate_kbps = 8000;
    enc.audio_channels = 2; enc.audio_sample_rate = 48000;
    DecodeProfile dec; dec.id = "play"; dec.container = Container::mp4;
    auto clip_v = validate_clip(clip);
    auto layer_v = validate_layer(layer, clip);
    auto enc_v = validate_encode_profile(enc);
    auto compat = validate_decode_compatibility(clip, dec);
    Clip broken = clip; broken.checksum_valid = false;
    auto bad = validate_clip(broken);
    auto plan = plan_recovery(ErrorCode::checksum_mismatch);
    out[0] = static_cast<double>(clip_v.errors.size());
    out[1] = static_cast<double>(layer_v.errors.size());
    out[2] = static_cast<double>(enc_v.errors.size());
    out[3] = compat.ok() ? 1.0 : 0.0;
    out[4] = !bad.ok() ? 1.0 : 0.0;
    out[5] = plan.safe ? 1.0 : 0.0;
    out[6] = clip_v.ok() && layer_v.ok() && enc_v.ok() && compat.ok() ? 1.0 : 0.0;
    return 7;
}

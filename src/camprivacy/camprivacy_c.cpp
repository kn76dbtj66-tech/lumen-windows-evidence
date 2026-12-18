#include "lumen/camprivacy/camprivacy_c.h"
#include "lumen/camprivacy/camprivacy.hpp"
int lumen_camprivacy_demo(double* out, int capacity) {
    if (out == nullptr || capacity < 7) return 0;
    using namespace lumen::camprivacy;
    PrivacyModel model;
    bool recording_default_off = !model.recording_enabled();
    (void)model.transition_consent(ConsentState::Granted);
    bool started = model.start_live(true) == LiveStartResult::Started;
    bool indicator = model.should_show_live_indicator();
    auto record = model.consent_record();
    auto encoded = encode_consent_record(record);
    auto decoded = encoded ? decode_consent_record(*encoded) : std::nullopt;
    out[0] = static_cast<double>(static_cast<int>(model.consent_state()));
    out[1] = model.local_only_guaranteed() ? 1.0 : 0.0;
    out[2] = recording_default_off ? 1.0 : 0.0;
    out[3] = started ? 1.0 : 0.0;
    out[4] = indicator ? 1.0 : 0.0;
    out[5] = encoded ? static_cast<double>(encoded->size()) : 0;
    out[6] = decoded.has_value() ? 1.0 : 0.0;
    return 7;
}

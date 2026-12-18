// LUMEN control-surface model. See surface.hpp.
#include "lumen/surface/surface.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace lumen::surface {

double clamp01(double v) {
    if (std::isnan(v)) return 0.0;
    return std::clamp(v, 0.0, 1.0);
}

const char* controlKindName(ControlKind k) {
    switch (k) {
        case ControlKind::Encoder: return "encoder";
        case ControlKind::Fader: return "fader";
        case ControlKind::MotorFader: return "motor-fader";
        case ControlKind::Button: return "button";
        case ControlKind::Display: return "display";
        case ControlKind::Led: return "led";
        case ControlKind::TouchStrip: return "touch-strip";
        case ControlKind::JogWheel: return "jog-wheel";
    }
    return "unknown";
}

bool isInputKind(ControlKind k) {
    return k != ControlKind::Display && k != ControlKind::Led;
}
bool isFeedbackKind(ControlKind k) { return k != ControlKind::TouchStrip; }

const ControlDescriptor* SurfaceDescriptor::find(ControlId id) const {
    for (const auto& c : controls)
        if (c.id == id) return &c;
    return nullptr;
}
std::vector<ControlDescriptor> SurfaceDescriptor::byKind(ControlKind k) const {
    std::vector<ControlDescriptor> out;
    for (const auto& c : controls)
        if (c.kind == k) out.push_back(c);
    return out;
}
std::size_t SurfaceDescriptor::countKind(ControlKind k) const {
    std::size_t n = 0;
    for (const auto& c : controls)
        if (c.kind == k) ++n;
    return n;
}

bool SurfaceDescriptor::validate(std::string* error) const {
    auto fail = [&](const std::string& msg) {
        if (error) *error = msg;
        return false;
    };
    if (model.empty()) return fail("descriptor has no model name");
    if (controls.empty()) return fail("descriptor has no controls");
    std::set<ControlId> seen;
    for (const auto& c : controls) {
        if (c.id == kInvalidControl) return fail("control with id 0");
        if (!seen.insert(c.id).second)
            return fail("duplicate control id " + std::to_string(c.id));
        if (c.name.empty()) return fail("control " + std::to_string(c.id) + " has no name");
        if (c.kind == ControlKind::MotorFader && !c.motorized)
            return fail("motor fader " + c.name + " not flagged motorized");
        if (c.motorized && c.kind != ControlKind::MotorFader)
            return fail("non-fader " + c.name + " flagged motorized");
        if (c.hasRing && c.kind != ControlKind::Encoder)
            return fail("LED ring on non-encoder " + c.name);
        if (c.kind == ControlKind::Display && (c.displayCols <= 0 || c.displayRows <= 0))
            return fail("display " + c.name + " has no geometry");
        if ((c.kind == ControlKind::Fader || c.kind == ControlKind::MotorFader) &&
            (c.resolutionBits < 7 || c.resolutionBits > 16))
            return fail("fader " + c.name + " resolution out of range");
    }
    if (capabilities.motorFaders != (countKind(ControlKind::MotorFader) > 0))
        return fail("motorFaders capability inconsistent with controls");
    if (capabilities.displays != (countKind(ControlKind::Display) > 0))
        return fail("displays capability inconsistent with controls");
    bool anyRing = false, anyTouch = false;
    for (const auto& c : controls) {
        anyRing = anyRing || c.hasRing;
        anyTouch = anyTouch || c.hasTouch;
    }
    if (capabilities.ledRings != anyRing)
        return fail("ledRings capability inconsistent with controls");
    if (capabilities.touchSense != anyTouch)
        return fail("touchSense capability inconsistent with controls");
    if (capabilities.maxBanks < 1) return fail("maxBanks must be >= 1");
    return true;
}

SurfaceDescriptor defaultConsoleDescriptor() {
    SurfaceDescriptor d;
    d.vendor = "LUMEN";
    d.model = "LUMEN One";
    d.serial = "SIM-0001";
    d.firmware = "1.0.0";
    d.capabilities = SurfaceCapabilities{/*usbHid=*/true, /*ethernet=*/true,
                                         /*motorFaders=*/true, /*displays=*/true,
                                         /*ledRings=*/true, /*touchSense=*/true,
                                         /*backlightRgb=*/true, /*maxBanks=*/8};
    auto add = [&](ControlDescriptor c) { d.controls.push_back(std::move(c)); };

    for (int i = 1; i <= 8; ++i) {
        ControlDescriptor f;
        f.id = ControlId(ids::kExecutorFaderFirst + i - 1);
        f.kind = ControlKind::MotorFader;
        f.name = "Fader " + std::to_string(i);
        f.index = i;
        f.hasTouch = true;
        f.hasLed = true;
        f.motorized = true;
        f.resolutionBits = 12;
        add(f);

        ControlDescriptor e;
        e.id = ControlId(ids::kEncoderFirst + i - 1);
        e.kind = ControlKind::Encoder;
        e.name = "Encoder " + std::to_string(i);
        e.index = i;
        e.hasPush = true;
        e.hasTouch = true;
        e.hasRing = true;
        e.detentsPerRev = 24;
        add(e);

        ControlDescriptor go;
        go.id = ControlId(ids::kExecutorGoFirst + i - 1);
        go.kind = ControlKind::Button;
        go.name = "GO " + std::to_string(i);
        go.index = i;
        go.hasLed = true;
        add(go);

        ControlDescriptor flash = go;
        flash.id = ControlId(ids::kExecutorFlashFirst + i - 1);
        flash.name = "FLASH " + std::to_string(i);
        add(flash);

        ControlDescriptor strip;
        strip.id = ControlId(ids::kStripDisplayFirst + i - 1);
        strip.kind = ControlKind::Display;
        strip.name = "Strip " + std::to_string(i);
        strip.index = i;
        strip.displayCols = 16;
        strip.displayRows = 2;
        add(strip);
    }

    ControlDescriptor gm;
    gm.id = ids::kGrandMasterFader;
    gm.kind = ControlKind::MotorFader;
    gm.name = "Grand Master";
    gm.hasTouch = true;
    gm.hasLed = true;
    gm.motorized = true;
    gm.resolutionBits = 12;
    add(gm);

    struct Btn { ControlId id; const char* name; ButtonBehavior b; };
    for (const Btn btn : {Btn{ids::kGo, "GO", ButtonBehavior::Momentary},
                          Btn{ids::kBack, "BACK", ButtonBehavior::Momentary},
                          Btn{ids::kPause, "PAUSE", ButtonBehavior::Toggle},
                          Btn{ids::kBlackout, "BLACKOUT", ButtonBehavior::Toggle},
                          Btn{ids::kPagePrev, "PAGE -", ButtonBehavior::Momentary},
                          Btn{ids::kPageNext, "PAGE +", ButtonBehavior::Momentary},
                          Btn{ids::kClear, "CLEAR", ButtonBehavior::Momentary},
                          Btn{ids::kShift, "SHIFT", ButtonBehavior::Momentary}}) {
        ControlDescriptor c;
        c.id = btn.id;
        c.kind = ControlKind::Button;
        c.name = btn.name;
        c.hasLed = true;
        c.buttonBehavior = btn.b;
        add(c);
    }

    ControlDescriptor jog;
    jog.id = ids::kJogWheel;
    jog.kind = ControlKind::JogWheel;
    jog.name = "Jog Wheel";
    jog.detentsPerRev = 72;
    add(jog);

    ControlDescriptor main;
    main.id = ids::kMainDisplay;
    main.kind = ControlKind::Display;
    main.name = "Main Display";
    main.displayCols = 40;
    main.displayRows = 4;
    add(main);
    return d;
}

const char* eventKindName(EventKind k) {
    switch (k) {
        case EventKind::EncoderTurn: return "encoder-turn";
        case EventKind::EncoderPush: return "encoder-push";
        case EventKind::FaderMove: return "fader-move";
        case EventKind::FaderTouch: return "fader-touch";
        case EventKind::ButtonPress: return "button-press";
        case EventKind::ButtonRelease: return "button-release";
        case EventKind::JogTurn: return "jog-turn";
        case EventKind::TouchStripMove: return "touch-strip-move";
    }
    return "unknown";
}

const char* feedbackKindName(FeedbackKind k) {
    switch (k) {
        case FeedbackKind::LedSet: return "led";
        case FeedbackKind::LedRingSet: return "led-ring";
        case FeedbackKind::DisplayText: return "display-text";
        case FeedbackKind::DisplayClear: return "display-clear";
        case FeedbackKind::MotorMove: return "motor-move";
        case FeedbackKind::BacklightSet: return "backlight";
    }
    return "unknown";
}

FeedbackCommand FeedbackCommand::led(ControlId id, bool on, std::uint8_t r,
                                     std::uint8_t g, std::uint8_t b) {
    FeedbackCommand f;
    f.controlId = id;
    f.kind = FeedbackKind::LedSet;
    f.on = on;
    f.red = r; f.green = g; f.blue = b;
    return f;
}
FeedbackCommand FeedbackCommand::ring(ControlId id, double value01) {
    FeedbackCommand f;
    f.controlId = id;
    f.kind = FeedbackKind::LedRingSet;
    f.value01 = clamp01(value01);
    return f;
}
FeedbackCommand FeedbackCommand::display(ControlId id, std::string text, int line) {
    FeedbackCommand f;
    f.controlId = id;
    f.kind = FeedbackKind::DisplayText;
    f.text = std::move(text);
    f.line = line;
    return f;
}
FeedbackCommand FeedbackCommand::motor(ControlId id, double value01) {
    FeedbackCommand f;
    f.controlId = id;
    f.kind = FeedbackKind::MotorMove;
    f.value01 = clamp01(value01);
    return f;
}

const char* curveName(Curve c) {
    switch (c) {
        case Curve::Linear: return "linear";
        case Curve::Audio: return "audio";
        case Curve::Logarithmic: return "log";
        case Curve::SCurve: return "s";
    }
    return "linear";
}
std::optional<Curve> curveFromName(const std::string& name) {
    if (name == "linear") return Curve::Linear;
    if (name == "audio") return Curve::Audio;
    if (name == "log" || name == "logarithmic") return Curve::Logarithmic;
    if (name == "s" || name == "scurve") return Curve::SCurve;
    return std::nullopt;
}
double applyCurve(Curve c, double v01) {
    const double v = clamp01(v01);
    switch (c) {
        case Curve::Linear: return v;
        case Curve::Audio: return v * v;                       // square law
        case Curve::Logarithmic: return std::sqrt(v);
        case Curve::SCurve: return v * v * (3.0 - 2.0 * v);   // smoothstep
    }
    return v;
}

double encoderAcceleration(std::int32_t delta, double dtMs) {
    if (dtMs <= 0.0 || delta == 0) return 1.0;
    const double detentsPerSec = std::abs(double(delta)) * 1000.0 / dtMs;
    if (detentsPerSec < 20.0) return 1.0;    // deliberate turn: exact
    if (detentsPerSec < 60.0) return 2.0;
    if (detentsPerSec < 150.0) return 4.0;
    return 8.0;                              // flick: cross the range
}

const char* takeoverName(TakeoverMode m) {
    switch (m) {
        case TakeoverMode::Jump: return "jump";
        case TakeoverMode::Pickup: return "pickup";
        case TakeoverMode::Scale: return "scale";
    }
    return "pickup";
}
std::optional<TakeoverMode> takeoverFromName(const std::string& name) {
    if (name == "jump") return TakeoverMode::Jump;
    if (name == "pickup") return TakeoverMode::Pickup;
    if (name == "scale") return TakeoverMode::Scale;
    return std::nullopt;
}

void Takeover::hostValueChanged(double host01) {
    host_ = clamp01(host01);
    if (mode_ == TakeoverMode::Jump) {
        engaged_ = true;
        return;
    }
    engaged_ = false;
    anchorHost_ = host_;
    anchorPhysical_ = haveLast_ ? lastPhysical_ : host_;
}

std::optional<double> Takeover::update(double physical01) {
    const double p = clamp01(physical01);
    const double prev = haveLast_ ? lastPhysical_ : p;
    lastPhysical_ = p;
    haveLast_ = true;
    if (engaged_ || mode_ == TakeoverMode::Jump) {
        engaged_ = true;
        return p;
    }
    if (mode_ == TakeoverMode::Pickup) {
        const bool crossed = (prev - host_) * (p - host_) <= 0.0;
        if (crossed || std::fabs(p - host_) < 1e-9) {
            engaged_ = true;
            return p;
        }
        return std::nullopt;
    }
    // Scale: map remaining physical travel onto remaining host travel, so
    // the value moves immediately but still reaches both endpoints exactly.
    double out;
    if (p >= anchorPhysical_) {
        const double span = 1.0 - anchorPhysical_;
        out = span < 1e-9 ? 1.0 : anchorHost_ + (p - anchorPhysical_) / span * (1.0 - anchorHost_);
    } else {
        const double span = anchorPhysical_;
        out = span < 1e-9 ? 0.0 : anchorHost_ * (p / span);
    }
    if (p <= 0.0 || p >= 1.0) engaged_ = true;  // endpoints re-engage 1:1
    return clamp01(out);
}

}  // namespace lumen::surface

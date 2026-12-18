// MIDI / OSC surface mapping. See midi_osc.hpp.
#include "lumen/surface/midi_osc.hpp"

#include <algorithm>
#include <cmath>

namespace lumen::surface {

double midi7To01(int v) { return std::clamp(v, 0, 127) / 127.0; }
int midi01To7(double v01) { return int(clamp01(v01) * 127.0 + 0.5); }
double midi14To01(int v) { return std::clamp(v, 0, 16383) / 16383.0; }
int midi01To14(double v01) { return int(clamp01(v01) * 16383.0 + 0.5); }

std::int32_t decodeRelativeCc(int value, RelativeMode mode) {
    const int v = std::clamp(value, 0, 127);
    switch (mode) {
        case RelativeMode::TwosComplement:
            return v < 64 ? v : v - 128;
        case RelativeMode::BinaryOffset:
            return v - 64;
        case RelativeMode::SignMagnitude: {
            const int magnitude = v & 0x3F;
            return (v & 0x40) ? -magnitude : magnitude;
        }
    }
    return 0;
}
int encodeRelativeCc(std::int32_t delta, RelativeMode mode) {
    switch (mode) {
        case RelativeMode::TwosComplement:
            return delta >= 0 ? std::min<std::int32_t>(delta, 63)
                              : 128 + std::max<std::int32_t>(delta, -64);
        case RelativeMode::BinaryOffset:
            return std::clamp(64 + delta, 0, 127);
        case RelativeMode::SignMagnitude: {
            const int mag = std::min<std::int32_t>(std::abs(delta), 63);
            return delta < 0 ? 0x40 | mag : mag;
        }
    }
    return 64;
}

bool MidiSurfaceMap::add(MidiSurfaceBinding b) {
    if (b.controlId == kInvalidControl || b.channel < 1 || b.channel > 16) return false;
    if (b.kind != MidiControlKind::PitchBendFader && (b.number < 0 || b.number > 127))
        return false;
    for (const auto& existing : bindings_)
        if (existing.channel == b.channel && existing.kind == b.kind &&
            existing.number == b.number)
            return false;  // one wire address = one control
    bindings_.push_back(b);
    return true;
}
bool MidiSurfaceMap::remove(ControlId id) {
    const auto before = bindings_.size();
    std::erase_if(bindings_, [&](const MidiSurfaceBinding& b) { return b.controlId == id; });
    return bindings_.size() != before;
}

std::optional<ControlEvent> MidiSurfaceMap::process(const show::MidiMessage& m) const {
    for (const auto& b : bindings_) {
        if (b.channel != m.channel) continue;
        ControlEvent e;
        e.controlId = b.controlId;
        switch (b.kind) {
            case MidiControlKind::NoteButton:
                if (m.data1 != b.number) continue;
                if (m.kind == show::MidiKind::NoteOn && m.data2 > 0) {
                    e.kind = EventKind::ButtonPress;
                    e.pressed = true;
                    e.value01 = midi7To01(m.data2);
                    return e;
                }
                if (m.kind == show::MidiKind::NoteOff ||
                    (m.kind == show::MidiKind::NoteOn && m.data2 == 0)) {
                    e.kind = EventKind::ButtonRelease;
                    return e;
                }
                continue;
            case MidiControlKind::CcAbsolute:
                if (m.kind != show::MidiKind::ControlChange || m.data1 != b.number)
                    continue;
                e.kind = EventKind::FaderMove;
                e.value01 = midi7To01(m.data2);
                return e;
            case MidiControlKind::CcRelative:
                if (m.kind != show::MidiKind::ControlChange || m.data1 != b.number)
                    continue;
                e.kind = EventKind::EncoderTurn;
                e.delta = decodeRelativeCc(m.data2, b.relativeMode);
                if (e.delta == 0) return std::nullopt;
                return e;
            case MidiControlKind::PitchBendFader:
                if (m.kind != show::MidiKind::PitchBend) continue;
                e.kind = EventKind::FaderMove;
                e.value01 = midi14To01(m.data2);
                return e;
        }
    }
    return std::nullopt;
}

std::vector<show::MidiMessage> MidiSurfaceMap::feedback(const FeedbackCommand& f) const {
    std::vector<show::MidiMessage> out;
    for (const auto& b : bindings_) {
        if (b.controlId != f.controlId || !b.ledFeedback) continue;
        show::MidiMessage m;
        m.channel = b.channel;
        switch (f.kind) {
            case FeedbackKind::LedSet:
                if (b.kind != MidiControlKind::NoteButton) continue;
                m.kind = show::MidiKind::NoteOn;
                m.data1 = b.number;
                m.data2 = f.on ? 127 : 0;
                out.push_back(m);
                break;
            case FeedbackKind::MotorMove:
                if (b.kind == MidiControlKind::PitchBendFader) {
                    m.kind = show::MidiKind::PitchBend;
                    m.data2 = midi01To14(f.value01);
                    out.push_back(m);
                } else if (b.kind == MidiControlKind::CcAbsolute) {
                    m.kind = show::MidiKind::ControlChange;
                    m.data1 = b.number;
                    m.data2 = midi01To7(f.value01);
                    out.push_back(m);
                }
                break;
            case FeedbackKind::LedRingSet:
                if (b.kind != MidiControlKind::CcRelative &&
                    b.kind != MidiControlKind::CcAbsolute)
                    continue;
                m.kind = show::MidiKind::ControlChange;
                m.data1 = b.number;
                m.data2 = midi01To7(f.value01);
                out.push_back(m);
                break;
            default:
                break;  // displays/backlight have no generic MIDI form
        }
    }
    return out;
}

bool MidiSurfaceMap::learnFrom(const show::MidiMessage& m) {
    if (learnId_ == kInvalidControl) return false;
    MidiSurfaceBinding b;
    b.controlId = learnId_;
    b.channel = m.channel;
    switch (m.kind) {
        case show::MidiKind::NoteOn:
        case show::MidiKind::NoteOff:
            b.kind = MidiControlKind::NoteButton;
            b.number = m.data1;
            break;
        case show::MidiKind::ControlChange:
            b.kind = MidiControlKind::CcAbsolute;
            b.number = m.data1;
            break;
        case show::MidiKind::PitchBend:
            b.kind = MidiControlKind::PitchBendFader;
            break;
        default:
            return false;  // keep learning
    }
    learnId_ = kInvalidControl;
    remove(b.controlId);
    return add(b);
}

// ---------------------------------------------------------------------------
// OSC
// ---------------------------------------------------------------------------
namespace {
std::string lowerNoSpace(std::string s) {
    std::string out;
    for (char ch : s) {
        if (ch == ' ') continue;
        out += char(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}
bool parseTailInt(const std::string& address, const std::string& prefix, int& out) {
    if (address.rfind(prefix, 0) != 0) return false;
    const std::string tail = address.substr(prefix.size());
    if (tail.empty()) return false;
    for (char ch : tail)
        if (ch < '0' || ch > '9') return false;
    out = std::stoi(tail);
    return out >= 1;
}
std::optional<double> floatArg(const show::OscMessage& m) {
    if (m.args.empty()) return std::nullopt;
    if (const auto* f = std::get_if<float>(&m.args[0])) return double(*f);
    if (const auto* i = std::get_if<std::int32_t>(&m.args[0])) return double(*i);
    return std::nullopt;
}
}  // namespace

std::string oscAddressFor(const ControlDescriptor& c) {
    switch (c.kind) {
        case ControlKind::Fader:
        case ControlKind::MotorFader:
            if (c.id == ids::kGrandMasterFader) return "/lumen/surface/grandmaster";
            return "/lumen/surface/fader/" + std::to_string(c.index);
        case ControlKind::Encoder:
            return "/lumen/surface/encoder/" + std::to_string(c.index);
        case ControlKind::Button:
            if (c.id >= ids::kExecutorGoFirst && c.id < ids::kExecutorGoFirst + 8)
                return "/lumen/surface/executor/" + std::to_string(c.index) + "/go";
            if (c.id >= ids::kExecutorFlashFirst && c.id < ids::kExecutorFlashFirst + 8)
                return "/lumen/surface/executor/" + std::to_string(c.index) + "/flash";
            return "/lumen/surface/button/" + lowerNoSpace(c.name);
        case ControlKind::JogWheel:
            return "/lumen/surface/jog";
        case ControlKind::TouchStrip:
            return "/lumen/surface/touchstrip/" + std::to_string(c.index);
        case ControlKind::Display:
            return "/lumen/surface/display/" + std::to_string(c.index);
        case ControlKind::Led:
            return "/lumen/surface/led/" + std::to_string(c.index);
    }
    return "/lumen/surface/unknown";
}

std::optional<show::OscMessage> eventToOsc(const ControlEvent& e,
                                           const SurfaceDescriptor& d) {
    const ControlDescriptor* c = d.find(e.controlId);
    if (!c) return std::nullopt;
    show::OscMessage m;
    m.address = oscAddressFor(*c);
    switch (e.kind) {
        case EventKind::FaderMove:
        case EventKind::TouchStripMove:
            m.args = {float(clamp01(e.value01))};
            break;
        case EventKind::EncoderTurn:
        case EventKind::JogTurn:
            m.args = {std::int32_t(e.delta)};
            break;
        case EventKind::ButtonPress:
        case EventKind::EncoderPush:
            m.args = {std::int32_t(e.pressed || e.kind == EventKind::ButtonPress ? 1 : 0)};
            break;
        case EventKind::ButtonRelease:
            m.args = {std::int32_t(0)};
            break;
        case EventKind::FaderTouch:
            m.address += "/touch";
            m.args = {std::int32_t(e.pressed ? 1 : 0)};
            break;
    }
    return m;
}

std::optional<ControlEvent> oscToEvent(const show::OscMessage& m,
                                       const SurfaceDescriptor& d) {
    // Resolve by matching the canonical address of every control, so the
    // scheme stays descriptor-driven instead of hard-coding ids here.
    for (const auto& c : d.controls) {
        if (oscAddressFor(c) != m.address) continue;
        auto v = floatArg(m);
        if (!v) return std::nullopt;
        ControlEvent e;
        e.controlId = c.id;
        switch (c.kind) {
            case ControlKind::Fader:
            case ControlKind::MotorFader:
                e.kind = EventKind::FaderMove;
                e.value01 = clamp01(*v);
                return e;
            case ControlKind::TouchStrip:
                e.kind = EventKind::TouchStripMove;
                e.value01 = clamp01(*v);
                return e;
            case ControlKind::Encoder:
                e.kind = EventKind::EncoderTurn;
                e.delta = std::int32_t(std::lround(*v));
                return e.delta != 0 ? std::optional<ControlEvent>(e) : std::nullopt;
            case ControlKind::JogWheel:
                e.kind = EventKind::JogTurn;
                e.delta = std::int32_t(std::lround(*v));
                return e.delta != 0 ? std::optional<ControlEvent>(e) : std::nullopt;
            case ControlKind::Button:
                e.pressed = *v > 0.5;
                e.kind = e.pressed ? EventKind::ButtonPress : EventKind::ButtonRelease;
                e.value01 = e.pressed ? 1.0 : 0.0;
                return e;
            default:
                return std::nullopt;
        }
    }
    // Executor fader form: /lumen/surface/executor/<n>/fader
    int n = 0;
    const std::string suffix = "/fader";
    if (m.address.size() > suffix.size() &&
        m.address.compare(m.address.size() - suffix.size(), suffix.size(), suffix) == 0 &&
        parseTailInt(m.address.substr(0, m.address.size() - suffix.size()),
                     "/lumen/surface/executor/", n)) {
        if (n > 8) return std::nullopt;  // beyond the reference surface width
        auto v = floatArg(m);
        if (!v) return std::nullopt;
        ControlEvent e;
        e.controlId = ControlId(ids::kExecutorFaderFirst + n - 1);
        e.kind = EventKind::FaderMove;
        e.value01 = clamp01(*v);
        return e;
    }
    return std::nullopt;
}

std::optional<show::OscMessage> feedbackToOsc(const FeedbackCommand& f,
                                              const SurfaceDescriptor& d) {
    const ControlDescriptor* c = d.find(f.controlId);
    if (!c) return std::nullopt;
    show::OscMessage m;
    m.address = "/lumen/surface/feedback" +
                oscAddressFor(*c).substr(std::string("/lumen/surface").size());
    switch (f.kind) {
        case FeedbackKind::LedSet:
            m.args = {std::int32_t(f.on ? 1 : 0)};
            break;
        case FeedbackKind::LedRingSet:
        case FeedbackKind::MotorMove:
        case FeedbackKind::BacklightSet:
            m.args = {float(clamp01(f.value01))};
            break;
        case FeedbackKind::DisplayText:
            m.args = {std::int32_t(f.line), f.text};
            break;
        case FeedbackKind::DisplayClear:
            m.args = {std::int32_t(0)};
            break;
    }
    return m;
}

bool oscSubscriptionMatches(const std::string& pattern, const std::string& address) {
    return show::oscPatternMatches(pattern, address);
}

}  // namespace lumen::surface

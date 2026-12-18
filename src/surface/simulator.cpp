// Virtual surface simulator + LMSP loopback. See simulator.hpp.
#include "lumen/surface/simulator.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace lumen::surface {

VirtualSurface::VirtualSurface(SurfaceDescriptor descriptor)
    : descriptor_(std::move(descriptor)) {
    reset();
}

void VirtualSurface::reset() {
    states_.clear();
    for (const auto& c : descriptor_.controls) {
        ControlState s;
        if (c.kind == ControlKind::Display)
            s.displayLines.assign(std::size_t(std::max(c.displayRows, 1)), "");
        if (c.id == ids::kGrandMasterFader) {  // consoles boot at full GM
            s.value01 = 1.0;
            s.motorTarget01 = 1.0;
        }
        states_[c.id] = std::move(s);
    }
    queue_.clear();
    eventLog_.clear();
    feedbackLog_.clear();
    clockUs_ = 0;
}

const ControlState* VirtualSurface::state(ControlId id) const {
    const auto it = states_.find(id);
    return it == states_.end() ? nullptr : &it->second;
}

void VirtualSurface::emit(ControlEvent e) {
    e.timestampUs = clockUs_;
    clockUs_ += 1000;  // 1 ms between injected events: deterministic stamps
    queue_.push_back(e);
    eventLog_.push_back(e);
}

bool VirtualSurface::turnEncoder(ControlId id, std::int32_t detents) {
    const auto* c = descriptor_.find(id);
    if (!c || c->kind != ControlKind::Encoder || detents == 0) return false;
    ControlEvent e;
    e.controlId = id;
    e.kind = EventKind::EncoderTurn;
    e.delta = detents;
    emit(e);
    return true;
}
bool VirtualSurface::pushEncoder(ControlId id, bool pressed) {
    const auto* c = descriptor_.find(id);
    if (!c || c->kind != ControlKind::Encoder || !c->hasPush) return false;
    states_[id].pressed = pressed;
    ControlEvent e;
    e.controlId = id;
    e.kind = EventKind::EncoderPush;
    e.pressed = pressed;
    emit(e);
    return true;
}
bool VirtualSurface::moveFader(ControlId id, double value01) {
    const auto* c = descriptor_.find(id);
    if (!c || (c->kind != ControlKind::Fader && c->kind != ControlKind::MotorFader))
        return false;
    auto& s = states_[id];
    s.value01 = clamp01(value01);
    s.motorTarget01 = s.value01;  // hand wins; motor follows the hand
    s.motorActive = false;
    ControlEvent e;
    e.controlId = id;
    e.kind = EventKind::FaderMove;
    e.value01 = s.value01;
    emit(e);
    return true;
}
bool VirtualSurface::touchFader(ControlId id, bool touching) {
    const auto* c = descriptor_.find(id);
    if (!c || !c->hasTouch) return false;
    states_[id].touched = touching;
    ControlEvent e;
    e.controlId = id;
    e.kind = EventKind::FaderTouch;
    e.pressed = touching;
    emit(e);
    return true;
}
bool VirtualSurface::pressButton(ControlId id, bool pressed) {
    const auto* c = descriptor_.find(id);
    if (!c || c->kind != ControlKind::Button) return false;
    states_[id].pressed = pressed;
    ControlEvent e;
    e.controlId = id;
    e.kind = pressed ? EventKind::ButtonPress : EventKind::ButtonRelease;
    e.pressed = pressed;
    e.value01 = pressed ? 1.0 : 0.0;
    emit(e);
    return true;
}
bool VirtualSurface::turnJog(std::int32_t detents) {
    if (!descriptor_.find(ids::kJogWheel) || detents == 0) return false;
    ControlEvent e;
    e.controlId = ids::kJogWheel;
    e.kind = EventKind::JogTurn;
    e.delta = detents;
    emit(e);
    return true;
}
bool VirtualSurface::moveTouchStrip(ControlId id, double value01) {
    const auto* c = descriptor_.find(id);
    if (!c || c->kind != ControlKind::TouchStrip) return false;
    states_[id].value01 = clamp01(value01);
    ControlEvent e;
    e.controlId = id;
    e.kind = EventKind::TouchStripMove;
    e.value01 = states_[id].value01;
    emit(e);
    return true;
}

std::vector<ControlEvent> VirtualSurface::pollEvents() {
    std::vector<ControlEvent> out = std::move(queue_);
    queue_.clear();
    return out;
}

bool VirtualSurface::applyFeedback(const FeedbackCommand& f) {
    const auto* c = descriptor_.find(f.controlId);
    if (!c) return false;
    auto& s = states_[f.controlId];
    bool ok = false;
    switch (f.kind) {
        case FeedbackKind::LedSet:
            if (!c->hasLed && c->kind != ControlKind::Led) break;
            s.ledOn = f.on;
            s.ledR = f.red; s.ledG = f.green; s.ledB = f.blue;
            ok = true;
            break;
        case FeedbackKind::LedRingSet:
            if (!c->hasRing) break;
            s.ring01 = clamp01(f.value01);
            ok = true;
            break;
        case FeedbackKind::DisplayText:
            if (c->kind != ControlKind::Display) break;
            if (f.line < 0 || f.line >= int(s.displayLines.size())) break;
            s.displayLines[std::size_t(f.line)] =
                f.text.substr(0, std::size_t(std::max(c->displayCols, 0)));
            ok = true;
            break;
        case FeedbackKind::DisplayClear:
            if (c->kind != ControlKind::Display) break;
            std::fill(s.displayLines.begin(), s.displayLines.end(), "");
            ok = true;
            break;
        case FeedbackKind::MotorMove:
            if (!c->motorized) break;
            s.motorTarget01 = clamp01(f.value01);
            s.motorActive = std::fabs(s.motorTarget01 - s.value01) > 1e-9;
            ok = true;
            break;
        case FeedbackKind::BacklightSet:
            s.backlight01 = clamp01(f.value01);
            s.ledR = f.red; s.ledG = f.green; s.ledB = f.blue;
            ok = true;
            break;
    }
    if (ok) feedbackLog_.push_back(f);
    return ok;
}
std::size_t VirtualSurface::applyFeedback(const std::vector<FeedbackCommand>& cmds) {
    std::size_t applied = 0;
    for (const auto& f : cmds)
        if (applyFeedback(f)) ++applied;
    return applied;
}

void VirtualSurface::tick(double dtSeconds) {
    if (dtSeconds <= 0.0) return;
    clockUs_ += std::uint64_t(dtSeconds * 1'000'000.0);
    const double maxStep = dtSeconds / kMotorTravelSec;  // fraction of travel
    for (auto& [id, s] : states_) {
        (void)id;
        if (!s.motorActive || s.touched) continue;  // never fight the hand
        const double diff = s.motorTarget01 - s.value01;
        if (std::fabs(diff) <= maxStep) {
            s.value01 = s.motorTarget01;
            s.motorActive = false;
        } else {
            s.value01 += std::copysign(maxStep, diff);
        }
    }
}

std::string VirtualSurface::render() const {
    std::string out = descriptor_.model + " (virtual)\n";
    char buf[160];
    for (int i = 1; i <= 8; ++i) {
        const auto faderId = ControlId(ids::kExecutorFaderFirst + i - 1);
        const auto stripId = ControlId(ids::kStripDisplayFirst + i - 1);
        const ControlState* f = state(faderId);
        const ControlState* strip = state(stripId);
        if (!f) continue;
        const int filled = int(f->value01 * 20.0 + 0.5);
        std::string bar(std::size_t(filled), '#');
        bar += std::string(std::size_t(20 - filled), '-');
        std::snprintf(buf, sizeof(buf), "F%d [%s] %3d%% %s %s\n", i, bar.c_str(),
                      int(f->value01 * 100.0 + 0.5), f->ledOn ? "LED" : "   ",
                      (strip && !strip->displayLines.empty())
                          ? strip->displayLines[0].c_str()
                          : "");
        out += buf;
    }
    if (const ControlState* gm = state(ids::kGrandMasterFader)) {
        std::snprintf(buf, sizeof(buf), "GM %3d%%\n", int(gm->value01 * 100.0 + 0.5));
        out += buf;
    }
    if (const ControlState* main = state(ids::kMainDisplay)) {
        for (const auto& line : main->displayLines)
            if (!line.empty()) out += "| " + line + "\n";
    }
    return out;
}

// ---------------------------------------------------------------------------
namespace {
protocol::HelloPayload hostHello() {
    protocol::HelloPayload h;
    h.role = protocol::Role::Host;
    h.model = "LUMEN";
    h.firmware = "0.1.0";
    return h;
}
protocol::HelloPayload surfaceHello(const SurfaceDescriptor& d) {
    protocol::HelloPayload h;
    h.role = protocol::Role::Surface;
    h.model = d.model;
    h.serial = d.serial;
    h.firmware = d.firmware;
    h.capabilities = d.capabilities;
    return h;
}
}  // namespace

SurfaceLoopback::SurfaceLoopback(LoopbackLink link)
    : link_(link),
      surface_(defaultConsoleDescriptor()),
      mapper_(defaultMapper(surface_.descriptor())),
      hostSession_(protocol::Role::Host, hostHello()),
      surfaceSession_(protocol::Role::Surface, surfaceHello(surface_.descriptor())) {}

bool SurfaceLoopback::connected() const {
    return hostSession_.state() == protocol::SessionState::Ready &&
           surfaceSession_.state() == protocol::SessionState::Ready;
}

std::vector<protocol::Frame> SurfaceLoopback::sendToHost(const protocol::Frame& f) {
    auto bytes = protocol::encodeFrame(f);
    if (!bytes) return {};
    ++stats_.framesToHost;
    if (dropNext_) {
        dropNext_ = false;
        ++stats_.droppedFrames;
        return {};
    }
    if (corruptNext_) {
        corruptNext_ = false;
        ++stats_.corruptedFrames;
        (*bytes)[bytes->size() / 2] ^= 0xFF;  // payload bit-flip -> CRC error
    }
    stats_.bytesOnWire += bytes->size();
    if (link_ == LoopbackLink::HidReports) {
        std::vector<protocol::Frame> out;
        for (const auto& report :
             protocol::hidFragment(*bytes, protocol::kHidReportIdIn)) {
            if (auto whole = hostHid_.feed(report)) {
                auto frames = hostParser_.feed(*whole);
                out.insert(out.end(), frames.begin(), frames.end());
            }
        }
        return out;
    }
    return hostParser_.feed(*bytes);
}

std::vector<protocol::Frame> SurfaceLoopback::sendToSurface(const protocol::Frame& f) {
    auto bytes = protocol::encodeFrame(f);
    if (!bytes) return {};
    ++stats_.framesToSurface;
    stats_.bytesOnWire += bytes->size();
    if (link_ == LoopbackLink::HidReports) {
        std::vector<protocol::Frame> out;
        for (const auto& report :
             protocol::hidFragment(*bytes, protocol::kHidReportIdOut)) {
            if (auto whole = surfaceHid_.feed(report)) {
                auto frames = surfaceParser_.feed(*whole);
                out.insert(out.end(), frames.begin(), frames.end());
            }
        }
        return out;
    }
    return surfaceParser_.feed(*bytes);
}

bool SurfaceLoopback::connect(std::uint64_t nowMs) {
    // Host Hello -> surface session -> HelloAck -> host session.
    for (const auto& f : sendToSurface(hostSession_.startHandshake(nowMs)))
        for (const auto& reply : surfaceSession_.onFrame(f, nowMs))
            for (const auto& ack : sendToHost(reply))
                hostSession_.onFrame(ack, nowMs);
    if (!connected()) return false;
    // Descriptor request/response, validated end to end.
    protocol::Frame req;
    req.type = protocol::MessageType::DescriptorRequest;
    req.sequence = hostSession_.nextSequence();
    for (const auto& f : sendToSurface(req)) {
        surfaceSession_.onFrame(f, nowMs);
        protocol::Frame resp;
        resp.type = protocol::MessageType::Descriptor;
        resp.sequence = surfaceSession_.nextSequence();
        resp.payload = protocol::encodeDescriptor(surface_.descriptor());
        for (const auto& got : sendToHost(resp)) {
            hostSession_.onFrame(got, nowMs);
            auto descriptor = protocol::decodeDescriptor(got.payload);
            if (!descriptor || !(*descriptor == surface_.descriptor())) return false;
        }
    }
    return connected();
}

void SurfaceLoopback::disconnect() {
    sendToSurface(hostSession_.goodbye());
    surfaceSession_.close();
}

std::vector<MappedAction> SurfaceLoopback::pump(double dtMs) {
    std::vector<MappedAction> actions;
    for (const auto& event : surface_.pollEvents()) {
        protocol::Frame f = protocol::eventFrame(event);
        f.sequence = surfaceSession_.nextSequence();
        for (const auto& got : sendToHost(f)) {
            hostSession_.onFrame(got, 0);
            auto decoded = protocol::decodeEvent(got.payload);
            if (!decoded) continue;
            auto mapped = mapper_.process(*decoded, dtMs);
            for (const auto& action : mapped) {
                if (!action.isDelta)
                    mapper_.setHostValue(action.target, action.value01);
                actions.push_back(action);
            }
            // Mirror the new host state back to the surface as feedback.
            for (const auto& action : mapped) {
                if (action.isDelta) continue;
                for (const auto& cmd :
                     mapper_.feedbackFor(action.target, action.value01)) {
                    protocol::Frame fb = protocol::feedbackFrame(cmd);
                    fb.sequence = hostSession_.nextSequence();
                    for (const auto& atSurface : sendToSurface(fb)) {
                        surfaceSession_.onFrame(atSurface, 0);
                        if (auto decodedFb = protocol::decodeFeedback(atSurface.payload))
                            surface_.applyFeedback(*decodedFb);
                    }
                }
            }
        }
    }
    return actions;
}

}  // namespace lumen::surface

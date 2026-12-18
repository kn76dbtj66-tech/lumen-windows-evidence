// LUMEN surface tests: descriptor, curves/takeover, LMSP wire codec,
// HID/Ethernet framing, session handshake, mapping + feedback, MIDI/OSC
// surface mapping, virtual surface simulator and the full loopback.
// In-memory only — no hardware, no sockets (demo mode, SAFETY.md).
#include <cmath>
#include <cstdio>
#include <cstring>

#include "lumen/surface/all.hpp"

using namespace lumen::surface;
namespace proto = lumen::surface::protocol;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) < (eps))

static void testDescriptor() {
    auto d = defaultConsoleDescriptor();
    std::string err;
    CHECK(d.validate(&err));
    CHECK(d.countKind(ControlKind::MotorFader) == 9);   // 8 executors + GM
    CHECK(d.countKind(ControlKind::Encoder) == 8);
    CHECK(d.countKind(ControlKind::Display) == 9);      // 8 strips + main
    CHECK(d.find(ids::kGrandMasterFader)->motorized);
    CHECK(d.find(ids::kEncoderFirst)->hasRing);
    CHECK(d.find(ids::kGo)->name == "GO");
    CHECK(d.find(9999) == nullptr);

    auto dup = d;
    dup.controls.push_back(dup.controls.front());
    CHECK(!dup.validate(&err) && !err.empty());
    auto badCap = d;
    badCap.capabilities.motorFaders = false;
    CHECK(!badCap.validate());
    auto badDisplay = d;
    for (auto& c : badDisplay.controls)
        if (c.kind == ControlKind::Display) c.displayCols = 0;
    CHECK(!badDisplay.validate());
}

static void testCurvesTakeoverAccel() {
    CHECK_NEAR(applyCurve(Curve::Linear, 0.3), 0.3, 1e-9);
    CHECK_NEAR(applyCurve(Curve::Audio, 0.5), 0.25, 1e-9);
    CHECK_NEAR(applyCurve(Curve::Logarithmic, 0.25), 0.5, 1e-9);
    CHECK_NEAR(applyCurve(Curve::SCurve, 0.5), 0.5, 1e-9);
    for (Curve c : {Curve::Linear, Curve::Audio, Curve::Logarithmic, Curve::SCurve}) {
        CHECK_NEAR(applyCurve(c, 0.0), 0.0, 1e-9);
        CHECK_NEAR(applyCurve(c, 1.0), 1.0, 1e-9);
        CHECK(applyCurve(c, 0.7) > applyCurve(c, 0.3));  // monotonic
    }
    CHECK(curveFromName("audio") == Curve::Audio);
    CHECK(!curveFromName("banana"));

    CHECK_NEAR(encoderAcceleration(1, 100.0), 1.0, 1e-9);   // slow: exact
    CHECK_NEAR(encoderAcceleration(10, 50.0), 8.0, 1e-9);   // flick
    CHECK_NEAR(encoderAcceleration(5, 0.0), 1.0, 1e-9);     // unknown dt

    Takeover pickup(TakeoverMode::Pickup);
    (void)pickup.update(0.2);                    // physical rests at 0.2
    pickup.hostValueChanged(0.8);          // bank change: host now 0.8
    CHECK(!pickup.update(0.3));            // not caught yet: silent
    CHECK(!pickup.update(0.6));
    auto caught = pickup.update(0.85);     // crossed 0.8
    CHECK(caught && std::fabs(*caught - 0.85) < 1e-9);
    CHECK(pickup.engaged());
    CHECK_NEAR(*pickup.update(0.4), 0.4, 1e-9);  // 1:1 after pickup

    Takeover scale(TakeoverMode::Scale);
    (void)scale.update(0.2);
    scale.hostValueChanged(0.8);
    auto scaled = scale.update(0.6);       // halfway of remaining travel
    CHECK(scaled && *scaled > 0.8 && *scaled < 1.0);
    CHECK_NEAR(*scale.update(1.0), 1.0, 1e-9);   // endpoint exact
    CHECK(scale.engaged());

    Takeover jump(TakeoverMode::Jump);
    jump.hostValueChanged(0.8);
    CHECK_NEAR(*jump.update(0.1), 0.1, 1e-9);
}

static void testFrameCodec() {
    CHECK(proto::crc16Ccitt(Bytes{'1','2','3','4','5','6','7','8','9'}) == 0x29B1);

    proto::Frame f;
    f.type = proto::MessageType::Ping;
    f.sequence = 42;
    f.payload = proto::encodePing(123456789);
    auto bytes = proto::encodeFrame(f);
    CHECK(bytes && bytes->size() == proto::kHeaderSize + 8 + proto::kCrcSize);
    CHECK(std::memcmp(bytes->data(), "LMSP", 4) == 0);
    auto decoded = proto::decodeFrame(*bytes);
    CHECK(decoded && *decoded == f);
    CHECK(proto::decodePing(decoded->payload) == 123456789);

    std::string err;
    Bytes corrupt = *bytes;
    corrupt[13] ^= 0xFF;
    CHECK(!proto::decodeFrame(corrupt, &err) && err == "crc mismatch");
    corrupt = *bytes;
    corrupt[0] = 'X';
    CHECK(!proto::decodeFrame(corrupt));
    CHECK(!proto::decodeFrame(Bytes{1, 2, 3}));
    Bytes trailing = *bytes;
    trailing.push_back(0);
    CHECK(!proto::decodeFrame(trailing));

    proto::Frame big;
    big.payload.assign(proto::kMaxPayload + 1, 0);
    CHECK(!proto::encodeFrame(big, &err));

    // Version negotiation: same major, min minor; major bump refused.
    CHECK(proto::negotiate({1, 2}, {1, 0}) == proto::Version({1, 0}));
    CHECK(!proto::negotiate({1, 2}, {2, 0}));
    CHECK(!proto::negotiate({0, 1}, {0, 1}));
}

static void testPayloadCodecs() {
    ControlEvent e;
    e.controlId = ids::kExecutorFaderFirst;
    e.kind = EventKind::FaderMove;
    e.value01 = 0.75;
    e.timestampUs = 987654;
    auto e2 = proto::decodeEvent(proto::encodeEvent(e));
    CHECK(e2 && e2->controlId == e.controlId && e2->kind == e.kind);
    CHECK_NEAR(e2->value01, 0.75, 1e-4);
    CHECK(e2->timestampUs == 987654);
    CHECK(!proto::decodeEvent(Bytes{1, 2}));

    auto fb = FeedbackCommand::display(ids::kStripDisplayFirst, "Verse", 1);
    auto fb2 = proto::decodeFeedback(proto::encodeFeedback(fb));
    CHECK(fb2 && fb2->text == "Verse" && fb2->line == 1);
    auto led = FeedbackCommand::led(ids::kGo, true, 34, 211, 238);
    auto led2 = proto::decodeFeedback(proto::encodeFeedback(led));
    CHECK(led2 && led2->on && led2->green == 211);

    proto::HelloPayload h;
    h.role = proto::Role::Surface;
    h.model = "LUMEN One";
    h.serial = "SIM-0001";
    h.firmware = "1.0.0";
    h.capabilities = defaultConsoleDescriptor().capabilities;
    auto h2 = proto::decodeHello(proto::encodeHello(h));
    CHECK(h2 && *h2 == h);

    auto d = defaultConsoleDescriptor();
    auto d2 = proto::decodeDescriptor(proto::encodeDescriptor(d));
    CHECK(d2 && *d2 == d);
    Bytes truncated = proto::encodeDescriptor(d);
    truncated.resize(truncated.size() / 2);
    CHECK(!proto::decodeDescriptor(truncated));
}

static void testStreamParser() {
    auto mk = [](std::uint16_t seq) {
        proto::Frame f;
        f.type = proto::MessageType::Heartbeat;
        f.sequence = seq;
        return *proto::encodeFrame(f);
    };
    proto::StreamParser parser;
    // Garbage + frame + partial frame, then the rest.
    Bytes stream = {0x00, 0xFF, 'L', 'M'};
    Bytes a = mk(1), b = mk(2);
    stream.insert(stream.end(), a.begin(), a.end());
    stream.insert(stream.end(), b.begin(), b.begin() + 5);
    auto frames = parser.feed(stream);
    CHECK(frames.size() == 1 && frames[0].sequence == 1);
    frames = parser.feed(Bytes(b.begin() + 5, b.end()));
    CHECK(frames.size() == 1 && frames[0].sequence == 2);
    CHECK(parser.stats().frames == 2);
    CHECK(parser.stats().bytesDropped >= 2);

    // Corrupt frame is dropped and counted; the next frame still parses.
    Bytes bad = mk(3);
    bad[8] ^= 0xFF;  // sequence byte: CRC now wrong
    Bytes good = mk(4);
    bad.insert(bad.end(), good.begin(), good.end());
    frames = parser.feed(bad);
    CHECK(frames.size() == 1 && frames[0].sequence == 4);
    CHECK(parser.stats().crcErrors == 1);
}

static void testHidAndEthernet() {
    proto::Frame f;
    f.type = proto::MessageType::Descriptor;
    f.payload = proto::encodeDescriptor(defaultConsoleDescriptor());
    auto bytes = proto::encodeFrame(f);
    CHECK(bytes && bytes->size() > proto::kHidFragmentCapacity);  // needs fragments
    auto reports = proto::hidFragment(*bytes, proto::kHidReportIdIn);
    CHECK(reports.size() > 1);
    for (const auto& r : reports) CHECK(r.size() == proto::kHidReportSize);
    proto::HidReassembler re;
    std::optional<Bytes> whole;
    for (const auto& r : reports) whole = re.feed(r);
    CHECK(whole && *whole == *bytes);
    CHECK(proto::decodeFrame(*whole).has_value());

    // Out-of-order fragment: rejected, no corrupt splice.
    proto::HidReassembler re2;
    CHECK(!re2.feed(reports[1]));       // starts mid-frame
    CHECK(re2.rejected() >= 1);
    CHECK(!re2.feed(Bytes(10, 0)));     // wrong report size

    CHECK(proto::fitsUdpDatagram(proto::kMaxUdpDatagram));
    CHECK(!proto::fitsUdpDatagram(proto::kMaxUdpDatagram + 1));

    proto::DiscoveryBeacon beacon;
    beacon.model = "LUMEN One";
    beacon.serial = "SIM-0001";
    auto b2 = proto::decodeDiscovery(proto::encodeDiscovery(beacon));
    CHECK(b2 && *b2 == beacon);
    CHECK(!proto::decodeDiscovery(Bytes{'n', 'o', 'p', 'e'}));
}

static void testSession() {
    proto::HelloPayload hostHello;
    hostHello.model = "LUMEN";
    proto::HelloPayload surfHello;
    surfHello.model = "LUMEN One";
    surfHello.version = {1, 0};  // older minor negotiates down
    proto::SurfaceSession host(proto::Role::Host, hostHello);
    proto::SurfaceSession surf(proto::Role::Surface, surfHello);
    CHECK(host.state() == proto::SessionState::Disconnected);

    auto hello = host.startHandshake(0);
    CHECK(host.state() == proto::SessionState::Handshaking);
    auto replies = surf.onFrame(hello, 10);
    CHECK(replies.size() == 1 && replies[0].type == proto::MessageType::HelloAck);
    CHECK(surf.state() == proto::SessionState::Ready);
    host.onFrame(replies[0], 20);
    CHECK(host.state() == proto::SessionState::Ready);
    CHECK(host.negotiatedVersion() == proto::Version({1, 0}));
    CHECK(host.peerHello() && host.peerHello()->model == "LUMEN One");

    // Ping/pong + ack-requested + heartbeat liveness on a virtual clock.
    proto::Frame ping;
    ping.type = proto::MessageType::Ping;
    ping.payload = proto::encodePing(777);
    ping.flags = proto::kFlagAckRequested;
    ping.sequence = 9;
    replies = surf.onFrame(ping, 100);
    CHECK(replies.size() == 2);  // pong + ack
    CHECK(replies[0].type == proto::MessageType::Pong);
    CHECK(proto::decodePing(replies[0].payload) == 777);
    CHECK(replies[1].type == proto::MessageType::Ack);
    CHECK(surf.peerAlive(100 + proto::SurfaceSession::kTimeoutMs));
    CHECK(!surf.peerAlive(100 + proto::SurfaceSession::kTimeoutMs + 1));
    CHECK(surf.heartbeatDue(100 + proto::SurfaceSession::kHeartbeatMs));

    // Event before handshake -> Nack(NotReady).
    proto::SurfaceSession fresh(proto::Role::Host, hostHello);
    replies = fresh.onFrame(proto::eventFrame(ControlEvent{}), 0);
    CHECK(replies.size() == 1 && replies[0].type == proto::MessageType::Nack);

    // Major version mismatch is refused with an Error frame.
    proto::HelloPayload future;
    future.version = {2, 0};
    proto::SurfaceSession futureSurf(proto::Role::Surface, future);
    replies = futureSurf.onFrame(host.startHandshake(0), 0);
    CHECK(replies.size() == 1 && replies[0].type == proto::MessageType::Error);
    CHECK(futureSurf.state() == proto::SessionState::Disconnected);
}

static void testMapping() {
    auto d = defaultConsoleDescriptor();
    auto m = defaultMapper(d);
    CHECK(m.conflicts().empty());
    CHECK(m.bindingFor(ids::kExecutorFaderFirst)->target.toString() == "executor.fader.1");
    CHECK(m.bindingFor(ids::kGrandMasterFader)->target.kind == TargetKind::GrandMaster);

    // Fader move -> executor action.
    ControlEvent e;
    e.controlId = ids::kExecutorFaderFirst;
    e.kind = EventKind::FaderMove;
    e.value01 = 0.6;
    auto actions = m.process(e);
    CHECK(actions.size() == 1 && !actions[0].isDelta);
    CHECK_NEAR(actions[0].value01, 0.6, 1e-9);

    // Bank change remaps the same physical fader to executor 9.
    m.setBank(1);
    CHECK(m.bindingFor(ids::kExecutorFaderFirst)->target.toString() == "executor.fader.9");
    m.setBank(0);

    // Encoder detents -> relative attribute delta, pan finer than dimmer.
    ControlEvent enc;
    enc.controlId = ids::kEncoderFirst;  // DIMMER, step 0.01
    enc.kind = EventKind::EncoderTurn;
    enc.delta = 3;
    actions = m.process(enc, 300.0);  // slow turn, no acceleration
    CHECK(actions.size() == 1 && actions[0].isDelta);
    CHECK_NEAR(actions[0].delta, 0.03, 1e-9);
    CHECK(actions[0].target.attribute == "DIMMER");

    // GO button press/release.
    ControlEvent go;
    go.controlId = ids::kGo;
    go.kind = EventKind::ButtonPress;
    go.pressed = true;
    actions = m.process(go);
    CHECK(actions.size() == 1 && actions[0].target.kind == TargetKind::CueGo);
    go.kind = EventKind::ButtonRelease;
    go.pressed = false;
    actions = m.process(go);
    CHECK(actions.size() == 1 && !actions[0].pressed);

    // Unbound control: silence, not a crash.
    ControlEvent unknown;
    unknown.controlId = 4242;
    unknown.kind = EventKind::ButtonPress;
    CHECK(m.process(unknown).empty());

    // Conflict: second binding on the same slot rejected, replace works.
    Binding b;
    b.controlId = ids::kGo;
    b.target = Target{TargetKind::Blackout, 0, ""};
    CHECK(!m.bind(b));
    CHECK(m.bind(b, true));
    CHECK(m.bindingFor(ids::kGo)->target.kind == TargetKind::Blackout);

    // Feedback: executor level -> motor + LED + scribble strip.
    auto fb = m.feedbackFor(Target{TargetKind::ExecutorFader, 1, ""}, 0.5, "Verse");
    bool motor = false, led = false, strip = false;
    for (const auto& cmd : fb) {
        motor = motor || cmd.kind == FeedbackKind::MotorMove;
        led = led || (cmd.kind == FeedbackKind::LedSet && cmd.on);
        strip = strip || (cmd.kind == FeedbackKind::DisplayText &&
                          cmd.controlId == ids::kStripDisplayFirst && cmd.text == "Verse");
    }
    CHECK(motor && led && strip);

    // Learn mode binds the next touched control.
    SurfaceMapper learn;
    learn.startLearn(Target{TargetKind::GrandMaster, 0, ""});
    ControlEvent touch;
    touch.controlId = 777;
    touch.kind = EventKind::FaderMove;
    touch.value01 = 0.5;
    CHECK(learn.process(touch).empty());
    CHECK(!learn.learning());
    CHECK(learn.bindingFor(777)->target.kind == TargetKind::GrandMaster);
}

static void testMappingPersistenceAndPickup() {
    auto m = defaultMapper(defaultConsoleDescriptor());
    const std::string text = m.serialize();
    SurfaceMapper restored;
    std::string err;
    CHECK(restored.deserialize(text, &err));
    CHECK(restored.bindings().size() == m.bindings().size());
    CHECK(restored.serialize() == text);
    CHECK(!restored.deserialize("bind 101 nonsense.target\n", &err) && !err.empty());
    CHECK(restored.bindings().size() == m.bindings().size());  // all-or-nothing

    // Target text round-trips.
    for (const char* s : {"executor.fader.3", "executor.go.8", "grandmaster",
                          "blackout", "attribute.PAN", "cue.go", "page.next",
                          "programmer.clear", "custom.my_macro"}) {
        auto t = Target::parse(s);
        CHECK(t && t->toString() == s);
    }
    CHECK(!Target::parse("executor.fader.0"));
    CHECK(!Target::parse("banana"));

    // Pickup through the mapper: host jumps, fader stays silent until caught.
    SurfaceMapper pickup;
    Binding b;
    b.controlId = 101;
    b.target = Target{TargetKind::ExecutorFader, 1, ""};
    b.takeover = TakeoverMode::Pickup;
    pickup.bind(b);
    ControlEvent e;
    e.controlId = 101;
    e.kind = EventKind::FaderMove;
    e.value01 = 0.2;
    CHECK(pickup.process(e).size() == 1);
    pickup.setHostValue(b.target, 0.9);
    e.value01 = 0.4;
    CHECK(pickup.process(e).empty());
    e.value01 = 0.95;
    CHECK(pickup.process(e).size() == 1);
}

static void testMidiSurface() {
    CHECK_NEAR(midi7To01(127), 1.0, 1e-9);
    CHECK(midi01To7(0.0) == 0 && midi01To7(1.0) == 127);
    CHECK(midi01To14(1.0) == 16383);
    CHECK_NEAR(midi14To01(8192), 0.5, 1e-3);

    CHECK(decodeRelativeCc(1, RelativeMode::TwosComplement) == 1);
    CHECK(decodeRelativeCc(127, RelativeMode::TwosComplement) == -1);
    CHECK(decodeRelativeCc(65, RelativeMode::BinaryOffset) == 1);
    CHECK(decodeRelativeCc(0x41, RelativeMode::SignMagnitude) == -1);
    for (auto mode : {RelativeMode::TwosComplement, RelativeMode::BinaryOffset,
                      RelativeMode::SignMagnitude})
        for (int delta : {-5, -1, 1, 5})
            CHECK(decodeRelativeCc(encodeRelativeCc(delta, mode), mode) == delta);

    MidiSurfaceMap map;
    MidiSurfaceBinding fader;
    fader.controlId = ids::kExecutorFaderFirst;
    fader.kind = MidiControlKind::PitchBendFader;
    fader.channel = 1;
    CHECK(map.add(fader));
    MidiSurfaceBinding button;
    button.controlId = ids::kGo;
    button.kind = MidiControlKind::NoteButton;
    button.channel = 1;
    button.number = 60;
    CHECK(map.add(button));
    CHECK(!map.add(button));  // duplicate wire address
    MidiSurfaceBinding enc;
    enc.controlId = ids::kEncoderFirst;
    enc.kind = MidiControlKind::CcRelative;
    enc.channel = 1;
    enc.number = 16;
    CHECK(map.add(enc));

    lumen::show::MidiMessage pb;
    pb.kind = lumen::show::MidiKind::PitchBend;
    pb.channel = 1;
    pb.data2 = 16383;
    auto ev = map.process(pb);
    CHECK(ev && ev->kind == EventKind::FaderMove);
    CHECK_NEAR(ev->value01, 1.0, 1e-9);

    lumen::show::MidiMessage note;
    note.kind = lumen::show::MidiKind::NoteOn;
    note.channel = 1;
    note.data1 = 60;
    note.data2 = 100;
    ev = map.process(note);
    CHECK(ev && ev->kind == EventKind::ButtonPress && ev->pressed);
    note.data2 = 0;  // note-on velocity 0 = release
    ev = map.process(note);
    CHECK(ev && ev->kind == EventKind::ButtonRelease);

    lumen::show::MidiMessage cc;
    cc.kind = lumen::show::MidiKind::ControlChange;
    cc.channel = 1;
    cc.data1 = 16;
    cc.data2 = 127;  // -1 detent, two's complement
    ev = map.process(cc);
    CHECK(ev && ev->kind == EventKind::EncoderTurn && ev->delta == -1);

    // Feedback back out: LED note + motor pitch bend.
    auto out = map.feedback(FeedbackCommand::led(ids::kGo, true));
    CHECK(out.size() == 1 && out[0].data2 == 127);
    out = map.feedback(FeedbackCommand::motor(ids::kExecutorFaderFirst, 0.5));
    CHECK(out.size() == 1 && out[0].kind == lumen::show::MidiKind::PitchBend);
    CHECK(std::abs(out[0].data2 - 8192) <= 1);

    // Learn infers the binding kind from the message.
    MidiSurfaceMap learn;
    learn.startLearn(555);
    CHECK(learn.learnFrom(cc));
    CHECK(learn.bindings().size() == 1);
    CHECK(learn.bindings()[0].kind == MidiControlKind::CcAbsolute);
}

static void testOscSurface() {
    auto d = defaultConsoleDescriptor();
    CHECK(oscAddressFor(*d.find(ids::kExecutorFaderFirst)) == "/lumen/surface/fader/1");
    CHECK(oscAddressFor(*d.find(ids::kGrandMasterFader)) == "/lumen/surface/grandmaster");
    CHECK(oscAddressFor(*d.find(ids::kGo)) == "/lumen/surface/button/go");
    CHECK(oscAddressFor(*d.find(ids::kExecutorGoFirst)) ==
          "/lumen/surface/executor/1/go");

    ControlEvent e;
    e.controlId = ids::kExecutorFaderFirst;
    e.kind = EventKind::FaderMove;
    e.value01 = 0.25;
    auto msg = eventToOsc(e, d);
    CHECK(msg && msg->address == "/lumen/surface/fader/1");
    auto back = oscToEvent(*msg, d);
    CHECK(back && back->controlId == e.controlId);
    CHECK_NEAR(back->value01, 0.25, 1e-6);

    lumen::show::OscMessage exec;
    exec.address = "/lumen/surface/executor/3/fader";
    exec.args = {0.5f};
    auto ev = oscToEvent(exec, d);
    CHECK(ev && ev->controlId == ids::kExecutorFaderFirst + 2);
    exec.address = "/lumen/surface/executor/99/fader";
    CHECK(!oscToEvent(exec, d));
    exec.address = "/somewhere/else";
    CHECK(!oscToEvent(exec, d));

    auto fb = feedbackToOsc(FeedbackCommand::motor(ids::kExecutorFaderFirst, 0.5), d);
    CHECK(fb && fb->address == "/lumen/surface/feedback/fader/1");
    CHECK(oscSubscriptionMatches("/lumen/surface/fader/*", "/lumen/surface/fader/3"));
    CHECK(!oscSubscriptionMatches("/lumen/surface/fader/*", "/lumen/surface/encoder/3"));
}

static void testSimulator() {
    VirtualSurface sim;
    CHECK(sim.state(ids::kGrandMasterFader)->value01 == 1.0);  // boots at full
    CHECK(sim.moveFader(ids::kExecutorFaderFirst, 0.7));
    CHECK(!sim.moveFader(ids::kGo, 0.5));        // button is not a fader
    CHECK(sim.turnEncoder(ids::kEncoderFirst, -2));
    CHECK(sim.pressButton(ids::kGo, true));
    CHECK(sim.pressButton(ids::kGo, false));
    auto events = sim.pollEvents();
    CHECK(events.size() == 4);
    CHECK(events[0].kind == EventKind::FaderMove);
    CHECK(events[1].delta == -2);
    CHECK(sim.pollEvents().empty());

    // Motor slew: full travel in kMotorTravelSec, no instant teleport.
    CHECK(sim.applyFeedback(FeedbackCommand::motor(ids::kExecutorFaderFirst, 0.0)));
    sim.tick(VirtualSurface::kMotorTravelSec / 2);
    const double mid = sim.state(ids::kExecutorFaderFirst)->value01;
    CHECK(mid > 0.0 && mid < 0.7);
    sim.tick(VirtualSurface::kMotorTravelSec);
    CHECK_NEAR(sim.state(ids::kExecutorFaderFirst)->value01, 0.0, 1e-9);

    // A touched fader's motor holds off until the hand lifts.
    CHECK(sim.touchFader(ids::kExecutorFaderFirst, true));
    (void)sim.pollEvents();
    CHECK(sim.applyFeedback(FeedbackCommand::motor(ids::kExecutorFaderFirst, 1.0)));
    sim.tick(1.0);
    CHECK_NEAR(sim.state(ids::kExecutorFaderFirst)->value01, 0.0, 1e-9);
    CHECK(sim.touchFader(ids::kExecutorFaderFirst, false));
    (void)sim.pollEvents();
    sim.tick(1.0);
    CHECK_NEAR(sim.state(ids::kExecutorFaderFirst)->value01, 1.0, 1e-9);

    // Displays truncate to geometry; invalid feedback refused.
    CHECK(sim.applyFeedback(FeedbackCommand::display(
        ids::kStripDisplayFirst, "A very long cue name indeed", 0)));
    CHECK(sim.state(ids::kStripDisplayFirst)->displayLines[0].size() == 16);
    CHECK(!sim.applyFeedback(FeedbackCommand::motor(ids::kGo, 0.5)));
    CHECK(!sim.applyFeedback(FeedbackCommand::display(ids::kGo, "x")));
    CHECK(sim.applyFeedback(FeedbackCommand::ring(ids::kEncoderFirst, 0.4)));
    CHECK_NEAR(sim.state(ids::kEncoderFirst)->ring01, 0.4, 1e-9);

    const std::string view = sim.render();
    CHECK(view.find("LUMEN One") != std::string::npos);
    CHECK(view.find("GM 100%") != std::string::npos);
}

static void testLoopback() {
    for (auto link : {LoopbackLink::RawStream, LoopbackLink::HidReports}) {
        SurfaceLoopback loop(link);
        CHECK(loop.connect());
        CHECK(loop.connected());
        CHECK(loop.negotiatedVersion() == proto::kProtocolVersion);

        loop.surface().moveFader(ids::kExecutorFaderFirst, 0.65);
        loop.surface().pressButton(ids::kGo, true);
        loop.surface().turnEncoder(ids::kEncoderFirst, 2);
        auto actions = loop.pump(200.0);
        CHECK(actions.size() == 3);
        CHECK(actions[0].target.toString() == "executor.fader.1");
        CHECK_NEAR(actions[0].value01, 0.65, 1e-4);  // fixed-point wire value
        CHECK(actions[1].target.kind == TargetKind::CueGo);
        CHECK(actions[2].isDelta && actions[2].target.attribute == "DIMMER");
        // Feedback made the round trip: fader LED lit on the virtual surface.
        CHECK(loop.surface().state(ids::kExecutorFaderFirst)->ledOn);
        CHECK(loop.stats().framesToHost >= 3);
        CHECK(loop.stats().bytesOnWire > 0);

        // Fault injection: a dropped frame loses one event, link survives.
        loop.dropNextFrame();
        loop.surface().pressButton(ids::kBack, true);
        CHECK(loop.pump().empty());
        CHECK(loop.stats().droppedFrames == 1);
        loop.surface().pressButton(ids::kBack, true);
        CHECK(loop.pump().size() == 1);

        // Corrupted frame: CRC rejects it, next frame still flows.
        loop.corruptNextFrame();
        loop.surface().pressButton(ids::kBack, true);
        CHECK(loop.pump().empty());
        CHECK(loop.hostParserStats().crcErrors >= 1);
        loop.surface().pressButton(ids::kBack, true);
        CHECK(loop.pump().size() == 1);

        loop.disconnect();
        CHECK(!loop.connected());
    }
}

int main() {
    testDescriptor();
    testCurvesTakeoverAccel();
    testFrameCodec();
    testPayloadCodecs();
    testStreamParser();
    testHidAndEthernet();
    testSession();
    testMapping();
    testMappingPersistenceAndPickup();
    testMidiSurface();
    testOscSurface();
    testSimulator();
    testLoopback();
    std::printf("surface: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}

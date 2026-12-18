// LUMEN HAL tests: packet vectors, registry, mapping, fail-safe, enable
// gating. Mock transports only — no hardware, no sockets (default build).
#include <cmath>
#include <cstdio>
#include <cstring>

#include "lumen/hal/hal.hpp"

using namespace lumen::hal;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) < (eps))

static DmxFrame frameWith(std::uint8_t v) { DmxFrame f{}; f.fill(v); return f; }

static void testSerialTimingAndOpen() {
    DmxSerialTiming t;
    CHECK(t.validate());
    CHECK(t.bitsPerSlot() == 11);
    CHECK_NEAR(t.slotUs(), 44.0, 1e-9);
    CHECK_NEAR(t.frameDurationUs(), 120 + 16 + 513 * 44.0, 1e-9);
    CHECK(t.refreshHz() > 43.0 && t.refreshHz() < 45.0);
    DmxSerialTiming bad = t; bad.breakUs = 50;
    std::string err;
    CHECK(!bad.validate(&err) && !err.empty());
    bad = t; bad.mabUs = 4; CHECK(!bad.validate());
    bad = t; bad.baud = 115200; CHECK(!bad.validate());

    DmxFrame f = frameWith(0); f[0] = 255; f[511] = 7;
    Bytes wire = enttecOpenFrame(f);
    CHECK(wire.size() == 513);
    CHECK(wire[0] == 0);        // start code
    CHECK(wire[1] == 255 && wire[512] == 7);
    FtdiConfig ftdi;
    CHECK(ftdi.baud == 250000 && ftdi.stopBits == 2 && ftdi.latencyTimerMs == 1);
}

static void testEnttecPro() {
    DmxFrame f = frameWith(0); f[0] = 0xAB;
    Bytes msg = enttecProSendDmx(f);
    CHECK(msg.size() == 5 + 513);
    CHECK(msg[0] == 0x7E && msg[1] == 6);                 // label: send DMX
    CHECK(msg[2] == (513 & 0xFF) && msg[3] == (513 >> 8));  // length LSB/MSB
    CHECK(msg[4] == 0 && msg[5] == 0xAB);                 // start code + ch1
    CHECK(msg.back() == 0xE7);
    auto parsed = enttecProParse(msg);
    CHECK(parsed && parsed->label == EnttecProLabel::SendDmxPacket);
    CHECK(parsed && parsed->data.size() == 513);
    Bytes corrupt = msg; corrupt.back() = 0x00;
    std::string err;
    CHECK(!enttecProParse(corrupt, &err));
    corrupt = msg; corrupt[2] ^= 0xFF;
    CHECK(!enttecProParse(corrupt));
    CHECK(!enttecProParse(Bytes{0x7E, 6}));

    auto get = enttecProParse(enttecProGetParameters());
    CHECK(get && get->label == EnttecProLabel::GetWidgetParameters);
    EnttecProParameters p; p.breakTime = 9; p.mabTime = 1; p.refreshRate = 40;
    CHECK_NEAR(p.breakUs(), 96.03, 0.1);
    auto setMsg = enttecProSetParameters(p);
    CHECK(setMsg.has_value());
    auto setParsed = enttecProParse(*setMsg);
    CHECK(setParsed && setParsed->label == EnttecProLabel::SetWidgetParameters);
    CHECK(setParsed && setParsed->data.size() == 5 && setParsed->data[2] == 9);
    EnttecProParameters tooShort = p; tooShort.breakTime = 2;  // ~21 us break
    CHECK(!enttecProSetParameters(tooShort, 0, &err));
    auto params = enttecProParseParameters(Bytes{0x44, 0x01, 9, 1, 40});
    CHECK(params && params->firmwareVersion == 0x0144 && params->refreshRate == 40);
    auto serial = enttecProParseSerialNumber(Bytes{0x78, 0x56, 0x34, 0x12});
    CHECK(serial && *serial == 0x12345678u);
    auto getSerial = enttecProParse(enttecProGetSerialNumber());
    CHECK(getSerial && getSerial->label == EnttecProLabel::GetWidgetSerialNumber);
    auto rdmMsg = enttecProParse(enttecProSendRdm(Bytes{0xCC, 0x01}));
    CHECK(rdmMsg && rdmMsg->label == EnttecProLabel::SendRdmPacket);
    auto discMsg = enttecProParse(enttecProSendRdmDiscovery(Bytes{0xCC, 0x01}));
    CHECK(discMsg && discMsg->label == EnttecProLabel::SendRdmDiscovery);
}

static void testUdmx() {
    auto single = udmxSetSingleChannel(0, 255);
    CHECK(single && single->requestType == 0x40 && single->request == 1);
    CHECK(single && single->value == 255 && single->index == 0);
    CHECK(!udmxSetSingleChannel(512, 1));
    CHECK(!udmxSetSingleChannel(-1, 1));
    Bytes vals(512, 0x55);
    auto range = udmxSetChannelRange(0, vals);
    CHECK(range && range->request == 2 && range->value == 512 && range->index == 0);
    CHECK(range && range->data.size() == 512);
    CHECK(!udmxSetChannelRange(500, Bytes(20, 0)));
    CHECK(kUdmxVid == 0x16C0 && kUdmxPid == 0x05DC);
}

static void testArtNet() {
    ArtDmx p;
    p.sequence = 7;
    p.portAddress = artNetPortAddress(1, 2, 3);
    CHECK(p.portAddress == 0x0123);
    CHECK(p.net() == 1 && p.subnet() == 2 && p.universe() == 3);
    p.data = {10, 20, 30, 40};
    auto wire = artDmxEncode(p);
    CHECK(wire && wire->size() == 22);
    CHECK(wire && std::memcmp(wire->data(), "Art-Net\0", 8) == 0);
    CHECK(wire && (*wire)[8] == 0x00 && (*wire)[9] == 0x50);   // OpCode LE 0x5000
    CHECK(wire && (*wire)[10] == 0 && (*wire)[11] == 14);      // ProtVer BE
    CHECK(wire && (*wire)[12] == 7 && (*wire)[14] == 0x23 && (*wire)[15] == 0x01);
    CHECK(wire && (*wire)[16] == 0 && (*wire)[17] == 4);       // length BE
    auto back = artDmxDecode(*wire);
    CHECK(back && back->data == p.data && back->portAddress == 0x0123 && back->sequence == 7);
    ArtDmx odd = p; odd.data = {1, 2, 3};
    auto oddWire = artDmxEncode(odd);                           // padded to even
    CHECK(oddWire && oddWire->size() == 22);
    ArtDmx tooBig = p; tooBig.data.assign(513, 0);
    CHECK(!artDmxEncode(tooBig));
    ArtDmx badAddr = p; badAddr.portAddress = 0x8000;
    CHECK(!artDmxEncode(badAddr));
    CHECK(!artDmxDecode(Bytes(20, 0)));
    Bytes truncated = *wire; truncated.pop_back();
    CHECK(!artDmxDecode(truncated));

    Bytes poll = artPollEncode(ArtPoll{0x02, 0x10});
    CHECK(poll.size() == 14);
    CHECK(artNetOpCode(poll) == kArtPollOpCode);
    auto pollBack = artPollDecode(poll);
    CHECK(pollBack && pollBack->talkToMe == 0x02 && pollBack->priority == 0x10);
    CHECK(artNetOpCode(artSyncEncode()) == kArtSyncOpCode);
    CHECK(!artNetOpCode(Bytes{1, 2, 3}));

    ArtPollReply r;
    r.ip = {192, 168, 1, 50};
    r.shortName = "LUMEN node";
    r.longName = "LUMEN virtual Art-Net node";
    r.nodeReport = "#0001 [0000] OK";
    r.numPorts = 2;
    r.portTypes = {0x80, 0x80, 0, 0};
    r.goodOutput = {0x80, 0, 0, 0};
    r.swOut = {0, 1, 0, 0};
    r.mac = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55};
    Bytes reply = artPollReplyEncode(r);
    CHECK(reply.size() == kArtPollReplySize);
    CHECK(artNetOpCode(reply) == kArtPollReplyOpCode);
    auto replyBack = artPollReplyDecode(reply);
    CHECK(replyBack && replyBack->ip == r.ip && replyBack->port == kArtNetPort);
    CHECK(replyBack && replyBack->shortName == "LUMEN node");
    CHECK(replyBack && replyBack->longName == r.longName);
    CHECK(replyBack && replyBack->numPorts == 2 && replyBack->swOut[1] == 1);
    CHECK(replyBack && replyBack->mac == r.mac);
    CHECK(!artPollReplyDecode(poll));
}

static SacnData sampleSacn() {
    SacnData p;
    p.cid = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16};
    p.sourceName = "LUMEN test";
    p.priority = 150;
    p.sequence = 42;
    p.universe = 7;
    p.data = {255, 128, 0, 64};
    return p;
}
static void testSacn() {
    SacnData p = sampleSacn();
    auto wire = sacnEncode(p);
    CHECK(wire && wire->size() == 126 + 4);
    CHECK(wire && (*wire)[0] == 0 && (*wire)[1] == 0x10);       // preamble
    CHECK(wire && std::memcmp(wire->data() + 4, "ASC-E1.17\0\0\0", 12) == 0);
    CHECK(wire && (*wire)[16] == 0x70);                          // flags nibble 0x7
    const int rootLen = (((*wire)[16] & 0x0F) << 8) | (*wire)[17];
    CHECK(rootLen == int(wire->size()) - 16);
    CHECK(wire && (*wire)[108] == 150);                          // priority
    CHECK(wire && (*wire)[111] == 42);                           // sequence
    CHECK(wire && (*wire)[113] == 0 && (*wire)[114] == 7);       // universe BE
    CHECK(wire && (*wire)[125] == 0);                            // start code
    auto back = sacnDecode(*wire);
    CHECK(back && back->data == p.data && back->priority == 150 && back->universe == 7);
    CHECK(back && back->sourceName == "LUMEN test" && back->cid == p.cid);
    SacnData bad = p; bad.priority = 201; CHECK(!sacnEncode(bad));
    bad = p; bad.universe = 0; CHECK(!sacnEncode(bad));
    bad = p; bad.universe = 64000; CHECK(!sacnEncode(bad));
    bad = p; bad.data.clear(); CHECK(!sacnEncode(bad));
    Bytes corrupt = *wire; corrupt[4] = 'X';
    CHECK(!sacnDecode(corrupt));
    CHECK(sacnMulticastAddress(1) == "239.255.0.1");
    CHECK(sacnMulticastAddress(7) == "239.255.0.7");
    CHECK(sacnMulticastAddress(0x1234) == "239.255.18.52");
    CHECK(sacnMulticastAddress(kSacnDiscoveryUniverse) == "239.255.250.214");

    SacnSync sync; sync.cid = p.cid; sync.sequence = 3; sync.syncAddress = 99;
    auto syncWire = sacnSyncEncode(sync);
    CHECK(syncWire && syncWire->size() == 49);
    auto syncBack = sacnSyncDecode(*syncWire);
    CHECK(syncBack && syncBack->syncAddress == 99 && syncBack->sequence == 3);
    CHECK(!sacnSyncDecode(*wire));

    SacnDiscovery disc;
    disc.cid = p.cid; disc.sourceName = "LUMEN test";
    disc.universes = {7, 1, 3};
    auto discWire = sacnDiscoveryEncode(disc);
    CHECK(discWire && discWire->size() == 120 + 6);
    auto discBack = sacnDiscoveryDecode(*discWire);
    CHECK(discBack && discBack->universes == std::vector<std::uint16_t>({1, 3, 7}));
    CHECK(!sacnDiscoveryDecode(*wire));

    // Priority arbitration + sequence + timeout + terminated.
    SacnReceiver rx(7);
    SacnData low = sampleSacn(); low.priority = 100; low.sequence = 1; low.data = {10};
    SacnData high = sampleSacn(); high.cid[0] = 99; high.priority = 180;
    high.sequence = 1; high.data = {20};
    CHECK(rx.accept(low, 0));
    CHECK(rx.output() && (*rx.output())[0] == 10);
    CHECK(rx.accept(high, 10));
    CHECK(rx.output() && (*rx.output())[0] == 20);
    CHECK(rx.activePriority() == 180);
    SacnData dup = high;  // same sequence: rejected
    CHECK(!rx.accept(dup, 20));
    high.sequence = 2; high.data = {21};
    CHECK(rx.accept(high, 30));
    rx.tick(30 + 2501);   // both sources expire
    CHECK(rx.sourceCount() == 0);
    CHECK(!rx.output().has_value());
    CHECK(rx.accept(low, 5000));
    SacnData term = low; term.options = kSacnOptionStreamTerminated; term.sequence = 2;
    CHECK(rx.accept(term, 5010));
    CHECK(rx.sourceCount() == 0);
    SacnData wrongUniverse = sampleSacn(); wrongUniverse.universe = 8;
    CHECK(!rx.accept(wrongUniverse, 5020));
}

static void testRdm() {
    const RdmUid controller{0x4C55, 0x00000001};
    const RdmUid fixture{0x1234, 0x000000AB};
    CHECK(fixture.toString() == "1234:000000AB");
    RdmPacket get = rdmGet(fixture, controller, 5, kRdmPidDmxStartAddress);
    auto wire = rdmEncode(get);
    CHECK(wire && wire->size() == 26);
    CHECK(wire && (*wire)[0] == 0xCC && (*wire)[1] == 0x01 && (*wire)[2] == 24);
    CHECK(wire && (*wire)[20] == 0x20);                          // GET_COMMAND
    CHECK(wire && (*wire)[21] == 0x00 && (*wire)[22] == 0xF0);   // PID BE
    CHECK(wire && (*wire)[23] == 0);                             // PDL
    const std::uint16_t sum = rdmChecksum(std::span<const std::uint8_t>(wire->data(), 24));
    CHECK(wire && (*wire)[24] == (sum >> 8) && (*wire)[25] == (sum & 0xFF));
    auto back = rdmDecode(*wire);
    CHECK(back && back->destination == fixture && back->source == controller);
    CHECK(back && back->pid == kRdmPidDmxStartAddress && back->transaction == 5);
    Bytes corrupt = *wire; corrupt[10] ^= 0xFF;
    std::string err;
    CHECK(!rdmDecode(corrupt, &err));
    CHECK(!rdmDecode(Bytes(10, 0)));

    RdmPacket set = rdmSet(fixture, controller, 6, kRdmPidIdentifyDevice, Bytes{1});
    auto setWire = rdmEncode(set);
    auto setBack = rdmDecode(*setWire);
    CHECK(setBack && setBack->commandClass == RdmCommandClass::SetCommand);
    CHECK(setBack && setBack->parameterData == Bytes{1});
    RdmPacket tooBig = set; tooBig.parameterData.assign(232, 0);
    CHECK(!rdmEncode(tooBig));

    RdmPacket branch = rdmDiscUniqueBranch(controller, 1, RdmUid{0, 0}, kRdmBroadcastUid);
    CHECK(branch.destination.isBroadcast());
    CHECK(branch.pid == kRdmPidDiscUniqueBranch && branch.parameterData.size() == 12);
    auto branchBack = rdmDecode(*rdmEncode(branch));
    CHECK(branchBack && branchBack->commandClass == RdmCommandClass::DiscoveryCommand);
    RdmPacket mute = rdmDiscMute(fixture, controller, 2, true);
    CHECK(mute.pid == kRdmPidDiscMute);
    CHECK(rdmDiscMute(fixture, controller, 2, false).pid == kRdmPidDiscUnMute);

    Bytes resp = rdmDiscoveryResponseEncode(fixture);
    CHECK(resp.size() == 24);
    CHECK(resp[0] == 0xFE && resp[7] == 0xAA);
    auto uidBack = rdmDiscoveryResponseDecode(resp);
    CHECK(uidBack && *uidBack == fixture);
    Bytes badResp = resp; badResp[10] ^= 0x01;
    CHECK(!rdmDiscoveryResponseDecode(badResp));
    CHECK(!rdmDiscoveryResponseDecode(Bytes{0xFE, 0xFE}));

    // Binary-search discovery over a simulated bus, incl. edge UIDs.
    SimulatedRdmBus bus;
    const std::vector<RdmUid> devices{{0x0001, 1}, {0x1234, 0xAB}, {0x1234, 0xAC},
                                      {0x7FFF, 0xFFFFFFFFu}, {0xFFFE, 0xFFFFFFFEu}};
    for (auto d : devices) bus.addDevice(d);
    RdmDiscovery discovery(
        [&](RdmUid lo, RdmUid hi) { return bus.branch(lo, hi); },
        [&](RdmUid uid) { bus.mute(uid); });
    discovery.start();
    int guard = 0;
    while (!discovery.done() && guard++ < 100000) discovery.step();
    CHECK(discovery.done() && !discovery.error());
    CHECK(discovery.found().size() == devices.size());
    for (auto d : devices) {
        bool seen = false;
        for (auto f : discovery.found()) seen = seen || f == d;
        CHECK(seen);
    }
    CHECK(discovery.steps() > 0 && discovery.steps() < 1000);
    // Empty bus terminates immediately.
    SimulatedRdmBus empty;
    RdmDiscovery d2([&](RdmUid lo, RdmUid hi) { return empty.branch(lo, hi); },
                    [&](RdmUid) {});
    d2.start();
    while (!d2.done()) d2.step();
    CHECK(d2.found().empty() && d2.steps() == 1);
}

static void testIdentify() {
    auto udmx = identifyDevice(kUdmxVid, kUdmxPid, "");
    CHECK(udmx.kind == AdapterKind::Udmx && !udmx.requiresManualConfirm);
    auto pro = identifyDevice(kFtdiVid, kFtdiFt232Pid, "ENTTEC DMX USB PRO");
    CHECK(pro.kind == AdapterKind::EnttecPro && !pro.requiresManualConfirm);
    auto mk2 = identifyDevice(kFtdiVid, kFtdiFt232Pid, "Enttec DMX USB Pro Mk2");
    CHECK(mk2.kind == AdapterKind::EnttecProMk2);
    auto open = identifyDevice(kFtdiVid, kFtdiFt232Pid, "ENTTEC Open DMX USB");
    CHECK(open.kind == AdapterKind::EnttecOpen);
    auto ftdi = identifyDevice(kFtdiVid, kFtdiFt232Pid, "FT232R USB UART");
    CHECK(ftdi.kind == AdapterKind::FtdiGeneric && ftdi.requiresManualConfirm);
    auto unknown = identifyDevice(0x1234, 0x5678, "Mystery dongle");
    CHECK(unknown.kind == AdapterKind::GenericSerial && unknown.requiresManualConfirm);
    CHECK(std::string(adapterKindName(AdapterKind::Sacn)).size() > 0);
}

static DeviceDescriptor descFor(AdapterKind kind, const char* id) {
    DeviceDescriptor d;
    d.id = id; d.kind = kind; d.name = id;
    d.universeCount = kind == AdapterKind::EnttecProMk2 ? 2 : 1;
    if (kind == AdapterKind::VirtualDemo) d.universeCount = 256;
    return d;
}

static void testDriversViaMock() {
    const DmxFrame f = frameWith(200);
    struct Case { AdapterKind kind; int address; };
    const Case cases[] = {
        {AdapterKind::VirtualDemo, 0}, {AdapterKind::EnttecOpen, 0},
        {AdapterKind::EnttecPro, 0}, {AdapterKind::EnttecProMk2, 1},
        {AdapterKind::Udmx, 0}, {AdapterKind::GenericSerial, 0},
        {AdapterKind::FtdiGeneric, 0}, {AdapterKind::ArtNet, 0x0123},
        {AdapterKind::Sacn, 7},
    };
    for (const auto& c : cases) {
        MockTransport mock;
        auto adapter = createAdapter(descFor(c.kind, "dev"), mock);
        adapter->guard().feedWatchdog(0);
        // Enable gating: default OFF drops, nothing reaches the transport.
        CHECK(!adapter->outputEnabled());
        CHECK(adapter->sendUniverse(c.address, f, 0) == Adapter::SendResult::DroppedDisabled);
        CHECK(mock.actions().empty());
        CHECK(adapter->diagnostics().framesDroppedDisabled == 1);
        CHECK(adapter->setOutputEnabled(true));
        CHECK(adapter->sendUniverse(c.address, f, 10) == Adapter::SendResult::Sent);
        CHECK(!mock.actions().empty());
        CHECK(adapter->diagnostics().framesSent == 1);
        CHECK(adapter->diagnostics().bytesSent > 0);
    }
    // Per-kind wire shape.
    {
        MockTransport mock;
        auto a = createAdapter(descFor(AdapterKind::EnttecOpen, "open"), mock);
        a->guard().feedWatchdog(0); a->setOutputEnabled(true);
        a->sendUniverse(0, f, 0);
        CHECK(mock.actions().size() == 2);
        CHECK(mock.actions()[0].kind == OutgoingAction::Kind::Break);
        CHECK(mock.actions()[0].breakUs >= 92 && mock.actions()[0].mabUs >= 12);
        CHECK(mock.actions()[1].data.size() == 513 && mock.actions()[1].data[0] == 0);
    }
    {
        MockTransport mock;
        auto a = createAdapter(descFor(AdapterKind::Udmx, "udmx"), mock);
        a->guard().feedWatchdog(0); a->setOutputEnabled(true);
        a->sendUniverse(0, f, 0);
        CHECK(mock.actions().size() == 1);
        CHECK(mock.actions()[0].kind == OutgoingAction::Kind::UsbControl);
        CHECK(mock.actions()[0].control.request == 2);
        CHECK(mock.actions()[0].control.data.size() == 512);
    }
    {
        MockTransport mock;
        auto a = createAdapter(descFor(AdapterKind::ArtNet, "artnet"), mock);
        a->guard().feedWatchdog(0); a->setOutputEnabled(true);
        a->sendUniverse(artNetPortAddress(0, 1, 2), f, 0);
        a->sendUniverse(artNetPortAddress(0, 1, 2), f, 10);
        CHECK(mock.actions().size() == 2);
        CHECK(mock.actions()[0].kind == OutgoingAction::Kind::Udp);
        CHECK(mock.actions()[0].destPort == kArtNetPort);
        auto pkt = artDmxDecode(mock.actions()[0].data);
        CHECK(pkt && pkt->portAddress == artNetPortAddress(0, 1, 2));
        auto pkt2 = artDmxDecode(mock.actions()[1].data);
        CHECK(pkt && pkt2 && pkt2->sequence == pkt->sequence + 1);  // rolling seq
        CHECK(a->sendUniverse(0x8000, f, 20) == Adapter::SendResult::InvalidAddress);
    }
    {
        MockTransport mock;
        auto a = createAdapter(descFor(AdapterKind::Sacn, "sacn"), mock);
        a->guard().feedWatchdog(0); a->setOutputEnabled(true);
        a->sendUniverse(7, f, 0);
        CHECK(mock.actions().size() == 1);
        CHECK(mock.actions()[0].destAddress == "239.255.0.7");
        CHECK(mock.actions()[0].destPort == kSacnPort);
        auto pkt = sacnDecode(mock.actions()[0].data);
        CHECK(pkt && pkt->universe == 7 && pkt->priority == 100);
        CHECK(a->sendUniverse(0, f, 10) == Adapter::SendResult::InvalidAddress);
        CHECK(a->sendUniverse(64000, f, 10) == Adapter::SendResult::InvalidAddress);
    }
    {
        MockTransport mock;
        auto a = createAdapter(descFor(AdapterKind::EnttecPro, "pro"), mock);
        a->guard().feedWatchdog(0); a->setOutputEnabled(true);
        a->sendUniverse(0, f, 0);
        auto msg = enttecProParse(mock.actions()[0].data);
        CHECK(msg && msg->label == EnttecProLabel::SendDmxPacket);
        CHECK(a->sendUniverse(1, f, 10) == Adapter::SendResult::InvalidAddress);
    }
}

static void testSafetyGuard() {
    SafetyGuard g;
    g.feedWatchdog(0);
    DmxFrame f = frameWith(200);
    CHECK(g.apply(f, 0)[0] == 200);
    g.setGrandMaster(0.5);
    CHECK(g.apply(f, 0)[0] == 100);
    g.setGrandMaster(2.0);  // clamped
    CHECK(g.grandMaster() == 1.0);
    g.setBlackout(true);
    CHECK(g.apply(f, 0)[0] == 0);
    g.setBlackout(false);
    CHECK(g.outputAllowed(500));
    CHECK(!g.outputAllowed(1501));        // watchdog timeout 1000 ms
    CHECK(g.apply(f, 1501)[0] == 0);      // fail-safe zeros
    SafetyGuard neverFed;
    CHECK(neverFed.watchdogTripped(0));   // no heartbeat yet: stay dark
}

static void testRegistryMappingAndFailSafe() {
    AdapterRegistry reg;
    MockTransport virtualMock, artMock;
    reg.tick(0);  // arm watchdog
    Adapter* virt = reg.simulatePlug(virtualDemoDescriptor(), virtualMock, 0);
    CHECK(virt != nullptr);
    DeviceDescriptor art = descFor(AdapterKind::ArtNet, "artnet:node1");
    art.ipAddress = "192.168.1.50";
    Adapter* node = reg.simulatePlug(art, artMock, 0);
    CHECK(node != nullptr);
    CHECK(reg.adapterCount() == 2);
    CHECK(!virt->outputEnabled() && !node->outputEnabled());  // default OFF

    std::string err;
    CHECK(reg.addMapping({1, "virtual:demo", 0}, &err));
    CHECK(reg.addMapping({1, "artnet:node1", artNetPortAddress(0, 0, 0)}, &err));
    CHECK(reg.addMapping({2, "artnet:node1", artNetPortAddress(0, 0, 1)}, &err));
    CHECK(!reg.addMapping({1, "virtual:demo", 0}, &err));       // duplicate
    CHECK(!reg.addMapping({1, "nope", 0}, &err));               // unknown adapter
    CHECK(!reg.addMapping({0, "virtual:demo", 0}, &err));       // bad logical
    CHECK(!reg.addMapping({3, "artnet:node1", 0x8000}, &err));  // bad address
    CHECK(reg.mappingsFor(1).size() == 2);

    const DmxFrame f = frameWith(255);
    reg.tick(10);
    CHECK(reg.sendUniverse(1, f, 10) == 0);          // both disabled: gated
    CHECK(virtualMock.actions().empty() && artMock.actions().empty());
    CHECK(reg.setOutputEnabled("virtual:demo", true, 20, &err));
    reg.tick(20);
    CHECK(reg.sendUniverse(1, f, 20) == 1);          // only virtual sends
    CHECK(virtualMock.actions().size() == 1 && artMock.actions().empty());
    CHECK(reg.setOutputEnabled("artnet:node1", true, 30, &err));
    reg.tick(30);
    CHECK(reg.sendUniverse(1, f, 30) == 2);          // fan-out
    CHECK(reg.sendUniverse(99, f, 30) == 0);         // unmapped universe

    // Grand master scales, blackout zeroes (but still transmits zeros).
    reg.guard().setGrandMaster(0.5);
    reg.tick(40);
    reg.sendUniverse(1, f, 40);
    auto scaled = artDmxDecode(artMock.actions().back().data);
    CHECK(scaled && scaled->data[0] == 128);
    reg.guard().setGrandMaster(1.0);
    reg.blackoutAll(50);
    auto dark = artDmxDecode(artMock.actions().back().data);
    CHECK(dark && dark->data[0] == 0);
    CHECK(reg.diagnostics().blackout);
    reg.clearBlackout();

    // Watchdog: stall the loop -> trip, latch, blackout frame, drops.
    const std::size_t beforeTrip = artMock.actions().size();
    CHECK(!reg.tick(50 + 2000));
    CHECK(reg.guard().watchdogLatched());
    CHECK(artMock.actions().size() > beforeTrip);    // fail-safe zeros sent
    auto tripFrame = artDmxDecode(artMock.actions().back().data);
    CHECK(tripFrame && tripFrame->data[0] == 0);
    CHECK(reg.sendUniverse(1, f, 2050) == 0);        // latched: dropped
    reg.guard().resetWatchdog(2100);                 // operator reset
    CHECK(reg.tick(2100));
    CHECK(reg.sendUniverse(1, f, 2100) == 2);

    // Hot-unplug: fail-safe blackout first, output forced OFF, event queued.
    const std::size_t beforeUnplug = artMock.actions().size();
    CHECK(reg.simulateUnplug("artnet:node1", 2200));
    CHECK(artMock.actions().size() > beforeUnplug);
    auto lastFrame = artDmxDecode(artMock.actions().back().data);
    CHECK(lastFrame && lastFrame->data[0] == 0);
    CHECK(!node->connected() && !node->outputEnabled());
    CHECK(node->diagnostics().failSafeBlackouts >= 1);
    CHECK(!reg.setOutputEnabled("artnet:node1", true, 2210, &err));  // disconnected
    // Re-plug: connected again but output stays OFF until explicit enable.
    Adapter* replugged = reg.simulatePlug(art, artMock, 2300);
    CHECK(replugged == node && node->connected() && !node->outputEnabled());
    reg.tick(2300);
    CHECK(reg.sendUniverse(1, f, 2300) == 1);        // only virtual again

    auto events = reg.pollEvents();
    int plugged = 0, unplugged = 0, enabled = 0, watchdog = 0;
    for (const auto& e : events) {
        if (e.type == HotPlugEvent::Type::Plugged) ++plugged;
        if (e.type == HotPlugEvent::Type::Unplugged) ++unplugged;
        if (e.type == HotPlugEvent::Type::OutputEnabled) ++enabled;
        if (e.type == HotPlugEvent::Type::WatchdogTripped) ++watchdog;
    }
    CHECK(plugged == 3 && unplugged == 1 && enabled == 2 && watchdog == 1);
    CHECK(reg.pollEvents().empty());

    auto agg = reg.diagnostics();
    CHECK(agg.adapters == 2 && agg.connected == 2 && agg.outputEnabled == 1);
    CHECK(agg.framesSent > 0 && agg.framesDropped > 0 && agg.failSafeBlackouts >= 1);
    CHECK(reg.removeAdapter("artnet:node1", 2400));
    CHECK(reg.adapterCount() == 1 && reg.mappingsFor(1).size() == 1);
}

static void testTransportFailureFailSafe() {
    AdapterRegistry reg;
    MockTransport mock;
    reg.tick(0);
    reg.simulatePlug(descFor(AdapterKind::EnttecPro, "pro:1"), mock, 0);
    CHECK(reg.addMapping({1, "pro:1", 0}));
    CHECK(reg.setOutputEnabled("pro:1", true, 0));
    reg.tick(10);
    CHECK(reg.sendUniverse(1, frameWith(255), 10) == 1);
    mock.setFailing(true);                            // cable yanked mid-show
    reg.tick(20);
    CHECK(reg.sendUniverse(1, frameWith(255), 20) == 0);
    Adapter* a = reg.find("pro:1");
    CHECK(a && !a->connected() && !a->outputEnabled());  // forced OFF
    CHECK(a && a->diagnostics().transportErrors == 1);
    auto events = reg.pollEvents();
    bool sawError = false;
    for (const auto& e : events) sawError = sawError || e.type == HotPlugEvent::Type::TransportError;
    CHECK(sawError);
}

static void testRealTransportGating() {
    // Default build: real transmit is not compiled in and unconfirmed use
    // is refused either way. Nothing is sent.
    RealUdpTransport unconfirmed(false);
    auto action = OutgoingAction::udp("127.0.0.1", kArtNetPort, artPollEncode());
    CHECK(!unconfirmed.execute(action));
    CHECK(!unconfirmed.error().empty());
    CHECK(unconfirmed.isRealHardware());
#ifndef LUMEN_HAL_ENABLE_REAL_TRANSMIT
    RealUdpTransport confirmed(true);
    CHECK(!RealUdpTransport::compiledIn());
    CHECK(!confirmed.execute(action));   // demo build cannot transmit
    CHECK(confirmed.error().find("not compiled in") != std::string::npos);
#endif
    RealUdpTransport wrongKind(true);
    CHECK(!wrongKind.execute(OutgoingAction::bytes(Bytes{1, 2, 3})));
}

int main() {
    testSerialTimingAndOpen();
    testEnttecPro();
    testUdmx();
    testArtNet();
    testSacn();
    testRdm();
    testIdentify();
    testDriversViaMock();
    testSafetyGuard();
    testRegistryMappingAndFailSafe();
    testTransportFailureFailSafe();
    testRealTransportGating();
    std::printf("hal tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}

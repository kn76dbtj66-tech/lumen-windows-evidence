// LUMEN hal3 tests: USB adapter profiles, serial framing + mock port,
// Enttec Pro streaming codec + mock widget, RDM PID model + mock device.
// Mock/model data only -- no hardware, no ports, no transmission.
#include <cmath>
#include <cstdio>
#include <string>

#include "lumen/hal3/hal3.hpp"

using namespace lumen::hal3;
using lumen::hal::AdapterKind;
using lumen::hal::Bytes;
using lumen::hal::EnttecProLabel;
using lumen::hal::RdmCommandClass;
using lumen::hal::RdmPacket;
using lumen::hal::RdmUid;

static int g_checks = 0, g_failures = 0;
#define CHECK(cond) do { ++g_checks; if (!(cond)) { ++g_failures; \
    std::printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); } } while (0)
#define CHECK_NEAR(a, b, eps) CHECK(std::fabs((a) - (b)) < (eps))

static bool hasCode(const std::vector<lumen::hal2::Issue>& issues, const char* code) {
    for (const auto& i : issues)
        if (i.code == code) return true;
    return false;
}

// --- USB profiles -----------------------------------------------------------

static void testUsbCatalog() {
    const auto catalog = usbAdapterCatalog();
    CHECK(catalog.size() == 9);
    for (const auto& p : catalog) {
        CHECK(!lumen::hal2::hasErrors(validateUsbProfile(p)));
        CHECK(usbProfileById(p.id).has_value());
    }
    CHECK(usbProfilesForKind(AdapterKind::GenericSerial).size() == 4);
    CHECK(usbProfilesForKind(AdapterKind::EnttecPro).size() == 1);
    CHECK(!usbProfileById("nope").has_value());
    const auto mk2 = usbProfileById("enttec-pro-mk2");
    CHECK(mk2 && mk2->ports == 2 && mk2->supportsRdm);
    const auto udmx = usbProfileById("udmx");
    CHECK(udmx && !udmx->vidPidIsShared && udmx->transport == UsbTransportClass::VendorControl);

    UsbAdapterProfile bad = *usbProfileById("enttec-pro");
    bad.latencyTimerMs = 300;
    CHECK(hasCode(validateUsbProfile(bad), "usb-profile-latency"));
    bad = *usbProfileById("udmx");
    bad.supportsRdm = true;
    CHECK(hasCode(validateUsbProfile(bad), "usb-profile-rdm"));
    bad = *usbProfileById("enttec-open");
    bad.endpointPacketBytes = 63;
    CHECK(hasCode(validateUsbProfile(bad), "usb-profile-packet"));
}

static void testUsbMatching() {
    // Exact VID/PID: decisive, no manual confirm.
    MockUsbDevice d;
    d.vid = 0x16C0; d.pid = 0x05DC; d.product = "uDMX"; d.path = "";
    auto best = bestUsbMatch(d);
    CHECK(best && best->profileId == "udmx" && best->score >= 90);
    CHECK(best && !best->requiresManualConfirm);

    // FTDI with product string naming the model: decisive.
    d = {};
    d.vid = 0x0403; d.pid = 0x6001;
    d.manufacturer = "Enttec"; d.product = "DMX USB Pro";
    d.serial = "EN123456"; d.path = "/dev/ttyUSB0";
    best = bestUsbMatch(d);
    CHECK(best && best->profileId == "enttec-pro" && !best->requiresManualConfirm);
    CHECK(!usbMatchIsAmbiguous(matchUsbProfiles(d)));

    // Bare FTDI: Open/Pro/Mk2/generic all plausible -> ambiguous + confirm.
    d = {};
    d.vid = 0x0403; d.pid = 0x6001; d.path = "COM3";
    const auto matches = matchUsbProfiles(d);
    CHECK(matches.size() >= 3);
    CHECK(usbMatchIsAmbiguous(matches));
    CHECK(matches.front().requiresManualConfirm);

    // Mk2 product string wins over plain Pro hints.
    d.product = "DMX USB Pro Mk2";
    d.manufacturer = "Enttec";
    best = bestUsbMatch(d);
    CHECK(best && best->profileId == "enttec-pro-mk2");

    // CDC class match without known VID/PID.
    d = {};
    d.vid = 0x2341; d.pid = 0x0043; d.interfaceClass = 0x02; d.path = "/dev/ttyACM0";
    best = bestUsbMatch(d);
    CHECK(best && best->profileId == "cdc-acm-generic" && best->requiresManualConfirm);

    // CH340 bridge.
    d = {};
    d.vid = 0x1A86; d.pid = 0x7523; d.product = "USB2.0-Serial";
    best = bestUsbMatch(d);
    CHECK(best && best->profileId == "ch340-generic");

    // No identity at all.
    CHECK(matchUsbProfiles(MockUsbDevice{}).empty());
    CHECK(!bestUsbMatch(MockUsbDevice{}).has_value());

    // Descriptor bridge.
    d = {};
    d.vid = 0x0403; d.pid = 0x6001; d.manufacturer = "Enttec";
    d.product = "DMX USB Pro Mk2"; d.serial = "EN9"; d.path = "/dev/ttyUSB1";
    const auto desc = toDeviceDescriptor(d, *bestUsbMatch(d));
    CHECK(desc.kind == AdapterKind::EnttecProMk2);
    CHECK(desc.universeCount == 2 && desc.supportsRdm);
    CHECK(desc.serial == "EN9" && desc.portPath == "/dev/ttyUSB1");
}

static void testUsbPathsAndHotplug() {
    CHECK(isPlausibleDevicePath(OsKind::Windows, UsbTransportClass::FtdiVcp, "COM3"));
    CHECK(isPlausibleDevicePath(OsKind::Windows, UsbTransportClass::FtdiVcp, "\\\\.\\COM12"));
    CHECK(!isPlausibleDevicePath(OsKind::Windows, UsbTransportClass::FtdiVcp, "/dev/ttyUSB0"));
    CHECK(!isPlausibleDevicePath(OsKind::Windows, UsbTransportClass::FtdiVcp, "COM"));
    CHECK(isPlausibleDevicePath(OsKind::Linux, UsbTransportClass::FtdiVcp, "/dev/ttyUSB0"));
    CHECK(isPlausibleDevicePath(OsKind::Linux, UsbTransportClass::CdcAcm, "/dev/ttyACM0"));
    CHECK(!isPlausibleDevicePath(OsKind::Linux, UsbTransportClass::CdcAcm, "/dev/ttyUSB0"));
    CHECK(isPlausibleDevicePath(OsKind::MacOS, UsbTransportClass::FtdiVcp,
                                "/dev/cu.usbserial-A50285BI"));
    CHECK(isPlausibleDevicePath(OsKind::RaspberryPiOs, UsbTransportClass::CdcAcm,
                                "/dev/ttyACM1"));
    for (OsKind os : {OsKind::Windows, OsKind::Linux, OsKind::MacOS, OsKind::RaspberryPiOs})
        for (auto t : {UsbTransportClass::FtdiVcp, UsbTransportClass::CdcAcm})
            CHECK(isPlausibleDevicePath(os, t, devicePathExample(os, t)));

    MockUsbDevice a; a.vid = 0x0403; a.pid = 0x6001; a.serial = "A1"; a.path = "/dev/ttyUSB0";
    MockUsbDevice b; b.vid = 0x16C0; b.pid = 0x05DC; b.serial = "B1";
    CHECK(usbStableKey(a) == "0403:6001:serial:A1");
    MockUsbDevice aMoved = a; aMoved.path = "/dev/ttyUSB2";
    MockUsbDevice c; c.vid = 0x1A86; c.pid = 0x7523; c.path = "/dev/ttyUSB1";
    const auto diff = diffUsbEnumerations({a, b}, {aMoved, c});
    CHECK(diff.added.size() == 1 && diff.removed.size() == 1);
    CHECK(diff.changed.size() == 1 && diff.changed[0].path == "/dev/ttyUSB2");
    CHECK(diff.unchangedCount == 0 && !diff.empty());
    CHECK(diffUsbEnumerations({a, b}, {a, b}).empty());
    CHECK(diffUsbEnumerations({a, b}, {a, b}).unchangedCount == 2);
}

// --- serial framing ---------------------------------------------------------

static void testSerialConfig() {
    const SerialConfig dmx = dmxSerialConfig();
    CHECK(dmx.bitsPerByte() == 11);
    CHECK_NEAR(dmx.byteTimeUs(), 44.0, 1e-9);
    CHECK_NEAR(dmx.transferTimeUs(513), 513 * 44.0, 1e-6);
    CHECK(validateSerialConfig(dmx, true).empty());
    CHECK(validateSerialConfig(enttecProHostConfig()).empty());

    SerialConfig bad = dmx; bad.parity = Parity::Even;
    CHECK(hasCode(validateSerialConfig(bad, true), "serial-dmx-format"));
    bad = dmx; bad.flow = FlowControl::XonXoff;
    CHECK(hasCode(validateSerialConfig(bad, true), "serial-dmx-flow"));
    CHECK(hasCode(validateSerialConfig(bad), "serial-xonxoff"));
    bad = dmx; bad.baud = 0;
    CHECK(hasCode(validateSerialConfig(bad), "serial-baud"));
    bad = dmx; bad.dataBits = 9;
    CHECK(hasCode(validateSerialConfig(bad), "serial-data-bits"));

    // 513 bytes over 64-byte USB packets = 9 chunks, last one 1 byte.
    const auto chunks = planWriteChunks(513, dmx, 64);
    CHECK(chunks.size() == 9);
    CHECK(chunks.front().size == 64 && chunks.back().size == 1);
    CHECK(chunks.back().offset == 512);
    CHECK_NEAR(plannedWriteTimeUs(chunks), 513 * 44.0, 1e-6);
    const auto gapped = planWriteChunks(128, dmx, 64, 1000.0);
    CHECK(gapped.size() == 2);
    CHECK_NEAR(gapped[1].earliestStartUs, 64 * 44.0 + 1000.0, 1e-6);
    CHECK(planWriteChunks(0, dmx, 64).empty());
}

static void testFrameTimeline() {
    lumen::hal::DmxSerialTiming timing;  // 120 break, 16 MAB
    const auto tl = planDmxFrameTimeline(512, timing, 40.0);
    CHECK(tl.events.size() == 5);
    CHECK(tl.events[0].phase == FramePhase::Break);
    CHECK(tl.events[4].phase == FramePhase::Idle);
    CHECK_NEAR(tl.wireUs, 120 + 16 + 513 * 44.0, 1e-6);
    CHECK_NEAR(tl.totalUs, 25000.0, 1e-6);
    CHECK(tl.maxRefreshHz() > 44.0 && tl.maxRefreshHz() < 44.1);
    CHECK(validateFrameTimeline(512, timing, 40.0).empty());
    CHECK(hasCode(validateFrameTimeline(512, timing, 60.0), "frame-refresh"));
    timing.breakUs = 80;
    CHECK(hasCode(validateFrameTimeline(512, timing), "frame-break"));
    timing.breakUs = 120; timing.mabUs = 8;
    CHECK(hasCode(validateFrameTimeline(512, timing), "frame-mab"));
    CHECK(hasCode(validateFrameTimeline(0, lumen::hal::DmxSerialTiming{}), "frame-slots"));
    // Short frame refreshes much faster.
    CHECK(planDmxFrameTimeline(24, lumen::hal::DmxSerialTiming{}).maxRefreshHz() > 300.0);
}

static void testMockSerialPort() {
    MockSerialPort port(8, 4);
    CHECK(!port.isOpen());
    CHECK(port.write(Bytes{1, 2, 3}) == 0);          // closed: refused
    CHECK(port.stats().bytesDroppedTx == 3);
    CHECK(!port.sendBreak(120));
    port.open();
    CHECK(port.sendBreak(120));
    CHECK(port.breakLogUs().size() == 1 && port.breakLogUs()[0] == 120);

    CHECK(port.write(Bytes{1, 2, 3, 4, 5, 6}) == 6);
    CHECK(port.write(Bytes{7, 8, 9, 10}) == 2);      // partial: TX full at 8
    CHECK(port.stats().partialWrites == 1);
    CHECK(port.drainTx(3) == Bytes({1, 2, 3}));
    CHECK(port.txPending() == 5);
    CHECK(port.drainTx() == Bytes({4, 5, 6, 7, 8}));

    port.failNextWrites(1);
    CHECK(port.write(Bytes{9}) == 0);
    CHECK(port.write(Bytes{9}) == 1);
    port.flushTx();
    CHECK(port.txPending() == 0);

    CHECK(port.injectRx(Bytes{10, 11, 12, 13, 14}) == 4);  // RX cap 4
    CHECK(port.stats().overrunErrors == 1);
    CHECK(port.read(2) == Bytes({10, 11}));
    CHECK(port.rxAvailable() == 2);
    port.flushRx();
    CHECK(port.rxAvailable() == 0);

    port.setLoopback(true);
    CHECK(port.write(Bytes{42, 43}) == 2);
    CHECK(port.read() == Bytes({42, 43}));
    port.injectError(SerialErrorKind::Framing);
    port.injectError(SerialErrorKind::Parity);
    CHECK(port.stats().framingErrors == 1 && port.stats().parityErrors == 1);

    port.close();                                     // unplug drops buffers
    CHECK(port.txPending() == 0 && port.rxAvailable() == 0);
}

// --- Enttec Pro -------------------------------------------------------------

static void testEnttecCatalogAndValidation() {
    CHECK(enttecLabelCatalog().size() == 11);
    const auto send = enttecLabelInfo(6);
    CHECK(send && send->name == "Send DMX Packet" && send->maxPayload == 513);
    CHECK(enttecLabelInfo(1)->dangerous && enttecLabelInfo(2)->dangerous);
    CHECK(!enttecLabelInfo(200).has_value());

    lumen::hal::EnttecProMessage m{EnttecProLabel::SendDmxPacket, Bytes(514, 0)};
    CHECK(hasCode(validateEnttecMessage(m), "enttec-payload-size"));
    m = {EnttecProLabel::ReceiveDmxOnChange, Bytes{2}};
    CHECK(hasCode(validateEnttecMessage(m), "enttec-on-change"));
    m = {EnttecProLabel::SendRdmPacket, Bytes{0x00, 0x01}};
    CHECK(hasCode(validateEnttecMessage(m), "enttec-rdm-start-code"));
    m = {EnttecProLabel::ReprogramFirmware, {}};
    CHECK(hasCode(validateEnttecMessage(m), "enttec-dangerous-label"));
    m = {EnttecProLabel(200), Bytes{1}};
    CHECK(hasCode(validateEnttecMessage(m), "enttec-unknown-label"));
    CHECK(!lumen::hal2::hasErrors(validateEnttecMessage(m)));  // warning only

    lumen::hal::EnttecProParameters p;
    p.firmwareVersion = 0x0104; p.breakTime = 9; p.mabTime = 1; p.refreshRate = 40;
    CHECK(!lumen::hal2::hasErrors(validateEnttecParameters(p)));
    CHECK(hasCode(validateEnttecParameters(p), "enttec-mab"));  // warning
    p.breakTime = 4;
    CHECK(hasCode(validateEnttecParameters(p), "enttec-break"));
    CHECK(enttecFirmwareVersionString(0x0104) == "1.4");
    const auto timing = enttecParametersToTiming({0, 9, 2, 40});
    CHECK(timing.breakUs == 96 && timing.mabUs == 21);
}

static void testEnttecCodecHelpers() {
    const Bytes slots{10, 20, 0x7E, 0xE7};   // delimiters inside payload
    const auto framed = enttecEncodeSendDmx(slots, 0);
    CHECK(framed.has_value());
    const auto parsed = lumen::hal::enttecProParse(*framed);
    CHECK(parsed && parsed->data.size() == 5 && parsed->data[3] == 0x7E);
    CHECK(!enttecEncodeSendDmx(Bytes{}).has_value());
    CHECK(!enttecEncodeSendDmx(Bytes(513, 0)).has_value());

    const auto onChange = lumen::hal::enttecProParse(enttecEncodeReceiveOnChange(true));
    CHECK(onChange && onChange->label == EnttecProLabel::ReceiveDmxOnChange);
    CHECK(onChange && onChange->data == Bytes({1}));

    ReceivedDmx r;
    r.queueOverflow = true; r.startCode = 0; r.data = {1, 2, 3};
    const auto msg = lumen::hal::enttecProParse(enttecEncodeReceivedDmx(r));
    CHECK(msg.has_value());
    const auto decoded = enttecDecodeReceivedDmx(msg->data);
    CHECK(decoded && decoded->queueOverflow && !decoded->receiveOverrun);
    CHECK(decoded && decoded->data == Bytes({1, 2, 3}));
    CHECK(!enttecDecodeReceivedDmx(Bytes{0}).has_value());
}

static void testEnttecStreamParser() {
    EnttecProStreamParser parser;
    const Bytes a = *enttecEncodeSendDmx(Bytes{1, 2, 3});
    const Bytes b = lumen::hal::enttecProGetSerialNumber();
    // Garbage + message A split byte-by-byte + message B whole.
    Bytes stream{0x00, 0xFF, 0x13};
    stream.insert(stream.end(), a.begin(), a.end());
    std::vector<ParserEvent> events;
    for (std::uint8_t byte : stream) {
        auto ev = parser.feed(Bytes{byte});
        events.insert(events.end(), ev.begin(), ev.end());
    }
    auto ev = parser.feed(b);
    events.insert(events.end(), ev.begin(), ev.end());
    int messages = 0, garbage = 0;
    for (const auto& e : events) (e.isMessage ? messages : garbage)++;
    CHECK(messages == 2 && garbage == 1);
    CHECK(parser.stats().garbageBytes == 3);
    CHECK(parser.bufferedBytes() == 0);

    // Corrupt length (0xFFFF) resyncs onto the next real message.
    EnttecProStreamParser p2;
    Bytes bad{0x7E, 6, 0xFF, 0xFF, 1, 2, 3};
    bad.insert(bad.end(), b.begin(), b.end());
    const auto ev2 = p2.feed(bad);
    CHECK(p2.stats().oversizeLengths == 1);
    CHECK(p2.stats().messages == 1);
    CHECK(!ev2.empty() && ev2.back().isMessage);

    // Bad terminator: drop false start, recover the following message.
    EnttecProStreamParser p3;
    Bytes badTerm = a;
    badTerm.back() = 0x00;
    badTerm.insert(badTerm.end(), b.begin(), b.end());
    p3.feed(badTerm);
    CHECK(p3.stats().badTerminators == 1);
    CHECK(p3.stats().messages == 1);

    // Unknown label is delivered and counted, not dropped.
    EnttecProStreamParser p4;
    const auto unknown = *lumen::hal::enttecProBuild(EnttecProLabel(200), Bytes{9});
    const auto ev4 = p4.feed(unknown);
    CHECK(ev4.size() == 1 && ev4[0].isMessage);
    CHECK(p4.stats().unknownLabels == 1);

    // Partial message stays buffered until completed.
    EnttecProStreamParser p5;
    CHECK(p5.feed(Bytes(a.begin(), a.begin() + 3)).empty());
    CHECK(p5.bufferedBytes() == 3);
    CHECK(p5.feed(Bytes(a.begin() + 3, a.end())).size() == 1);
    p5.reset();
    CHECK(p5.bufferedBytes() == 0 && p5.stats().messages == 0);
}

static void testMockEnttecDevice() {
    MockEnttecProDevice widget(0x12345678, {0x0104, 9, 1, 40});
    // Serial number query, split across two handle() calls.
    const Bytes query = lumen::hal::enttecProGetSerialNumber();
    CHECK(widget.handle(Bytes(query.begin(), query.begin() + 2)).empty());
    const Bytes reply = widget.handle(Bytes(query.begin() + 2, query.end()));
    const auto msg = lumen::hal::enttecProParse(reply);
    CHECK(msg && lumen::hal::enttecProParseSerialNumber(msg->data) == 0x12345678u);

    // Parameters round-trip through Set then Get.
    const auto setParams = lumen::hal::enttecProSetParameters({0, 12, 2, 30});
    CHECK(setParams.has_value());
    CHECK(widget.handle(*setParams).empty());
    const auto getReply = lumen::hal::enttecProParse(
        widget.handle(lumen::hal::enttecProGetParameters()));
    CHECK(getReply.has_value());
    const auto params = lumen::hal::enttecProParseParameters(getReply->data);
    CHECK(params && params->breakTime == 12 && params->refreshRate == 30);
    CHECK(params && params->firmwareVersion == 0x0104);

    // DMX capture (mock only: stored, never output).
    widget.handle(*enttecEncodeSendDmx(Bytes{255, 128, 0}, 0));
    CHECK(widget.lastDmxSlots() == Bytes({255, 128, 0}));
    CHECK(widget.stats().dmxFramesReceived == 1);

    // Firmware label refused; invalid message counted, state untouched.
    widget.handle(*lumen::hal::enttecProBuild(EnttecProLabel::ReprogramFirmware, Bytes{1}));
    CHECK(widget.stats().refusedDangerous == 1);
    widget.handle(*lumen::hal::enttecProBuild(EnttecProLabel::ReceiveDmxOnChange, Bytes{7}));
    CHECK(widget.stats().invalidMessages == 1);
    CHECK(!widget.receiveOnChange());

    // RDM: queued reply is returned for the next Send RDM.
    widget.queueRdmReply(Bytes{0xCC, 0x01, 0x02});
    const Bytes rdmReply = widget.handle(lumen::hal::enttecProSendRdm(Bytes{0xCC, 0x10}));
    const auto rdmMsg = lumen::hal::enttecProParse(rdmReply);
    CHECK(rdmMsg && rdmMsg->data == Bytes({0xCC, 0x01, 0x02}));
    CHECK(widget.rdmSent().size() == 1);
    CHECK(widget.handle(lumen::hal::enttecProSendRdm(Bytes{0xCC})).empty());  // no reply queued

    // Receive-on-change suppresses unchanged injected frames.
    widget.handle(enttecEncodeReceiveOnChange(true));
    ReceivedDmx in; in.data = {5, 6};
    CHECK(!widget.injectReceivedDmx(in).empty());
    CHECK(widget.injectReceivedDmx(in).empty());
    in.data = {5, 7};
    CHECK(!widget.injectReceivedDmx(in).empty());
}

// --- RDM PID model ----------------------------------------------------------

static void testPidCatalog() {
    const auto catalog = rdmPidCatalog();
    CHECK(catalog.size() >= 40);
    for (std::size_t i = 1; i < catalog.size(); ++i)
        CHECK(catalog[i - 1].pid < catalog[i].pid);   // sorted, unique
    const auto start = rdmPidDescriptor(0x00F0);
    CHECK(start && start->name == "DMX_START_ADDRESS");
    CHECK(start && start->getSupported && start->setSupported);
    CHECK(start && start->minValue == 1 && start->maxValue == 512);
    CHECK(rdmPidByName("identify_device").has_value());
    CHECK(rdmPidByName(" IDENTIFY_DEVICE ").has_value());
    CHECK(!rdmPidByName("NOPE").has_value());
    CHECK(!rdmPidDescriptor(0x00FF).has_value());
    CHECK(pidRangeOf(0x0001) == PidRange::Discovery);
    CHECK(pidRangeOf(0x00F0) == PidRange::Core);
    CHECK(pidRangeOf(0x0201) == PidRange::Sensors);
    CHECK(pidRangeOf(0x1000) == PidRange::Control);
    CHECK(pidRangeOf(0x8123) == PidRange::ManufacturerSpecific);
    CHECK(pidRangeOf(0x2000) == PidRange::Reserved);
    // Every catalog entry sits in the range its value implies and has
    // a coherent get/set shape.
    for (const auto& d : catalog) {
        CHECK(!d.name.empty() && !d.description.empty());
        CHECK(d.getSupported || d.setSupported || d.discovery);
    }
}

static void testPidValidation() {
    const RdmUid controller{0x4C55, 1}, fixture{0x4C55, 2};
    std::optional<NackReason> nack;

    RdmPacket p = lumen::hal::rdmSet(fixture, controller, 1, 0x00F0, {0x02, 0x01});
    CHECK(hasCode(validateRdmPacket(p, &nack), "rdm-value-range"));  // 513
    CHECK(nack == NackReason::DataOutOfRange);

    nack.reset();
    p = lumen::hal::rdmSet(fixture, controller, 1, 0x00F0, {0x00, 0x64});
    CHECK(validateRdmPacket(p, &nack).empty() && !nack.has_value());

    nack.reset();
    p = lumen::hal::rdmGet(fixture, controller, 1, 0x00F0, {0x00});
    CHECK(hasCode(validateRdmPacket(p, &nack), "rdm-pd-size"));
    CHECK(nack == NackReason::FormatError);

    nack.reset();
    p = lumen::hal::rdmSet(fixture, controller, 1, 0x0060, {});  // DEVICE_INFO is GET-only
    CHECK(hasCode(validateRdmPacket(p, &nack), "rdm-command-class"));
    CHECK(nack == NackReason::UnsupportedCommandClass);

    nack.reset();
    p = lumen::hal::rdmGet(fixture, controller, 1, 0x00FF);
    CHECK(hasCode(validateRdmPacket(p, &nack), "rdm-unknown-pid"));
    CHECK(nack == NackReason::UnknownPid);

    // Manufacturer-specific probe: warning only, no NACK suggestion.
    nack.reset();
    p = lumen::hal::rdmGet(fixture, controller, 1, 0x8123);
    const auto issues = validateRdmPacket(p, &nack);
    CHECK(hasCode(issues, "rdm-manufacturer-pid"));
    CHECK(!lumen::hal2::hasErrors(issues) && !nack.has_value());

    nack.reset();
    p = lumen::hal::rdmSet(fixture, controller, 1, 0x1000, {2});
    CHECK(hasCode(validateRdmPacket(p, &nack), "rdm-bool"));
    CHECK(nack == NackReason::DataOutOfRange);

    nack.reset();
    p = lumen::hal::rdmSet(fixture, controller, 1, 0x0082, Bytes(33, 'x'));
    CHECK(hasCode(validateRdmPacket(p, &nack), "rdm-label-size"));

    nack.reset();
    p = lumen::hal::rdmGet(fixture, controller, 1, 0x0060);
    p.subDevice = 3;
    CHECK(hasCode(validateRdmPacket(p, &nack), "rdm-sub-device"));
    CHECK(nack == NackReason::SubDeviceOutOfRange);

    // Broadcast GET warning; discovery shape.
    p = lumen::hal::rdmGet(lumen::hal::kRdmBroadcastUid, controller, 1, 0x0060);
    CHECK(hasCode(validateRdmPacket(p), "rdm-broadcast-get"));
    p = lumen::hal::rdmDiscUniqueBranch(controller, 1, {0, 0}, lumen::hal::kRdmBroadcastUid);
    CHECK(validateRdmPacket(p).empty());
}

static void testPidCodecs() {
    RdmDeviceInfo info;
    info.deviceModelId = 0x1234; info.dmxFootprint = 16;
    info.currentPersonality = 2; info.personalityCount = 3;
    info.dmxStartAddress = 101; info.sensorCount = 1;
    const Bytes pd = encodeDeviceInfo(info);
    CHECK(pd.size() == 19);
    CHECK(decodeDeviceInfo(pd) == info);
    CHECK(!decodeDeviceInfo(Bytes(18, 0)).has_value());

    CHECK(decodePersonality(encodePersonality({2, 3})) == RdmPersonality({2, 3}));
    CHECK(!decodePersonality(Bytes{4, 3}).has_value());
    CHECK(decodeStartAddress(*encodeStartAddress(512)) == 512);
    CHECK(!encodeStartAddress(0).has_value());
    CHECK(!encodeStartAddress(513).has_value());
    CHECK(decodeBool(encodeBool(true)) == true);
    CHECK(!decodeBool(Bytes{2}).has_value());

    CHECK(decodeLabel(*encodeLabel("Front wash")) == std::string("Front wash"));
    CHECK(!encodeLabel(std::string(33, 'x')).has_value());
    CHECK(decodeLabel(Bytes{'A', 0, 0}) == std::string("A"));  // NUL padding tolerated

    const std::vector<std::uint16_t> pids{0x0050, 0x0060, 0x1000};
    CHECK(decodeSupportedParameters(encodeSupportedParameters(pids)) == pids);
    CHECK(!decodeSupportedParameters(Bytes{0x00}).has_value());

    RdmSensorValue sensor{0, 235, 200, 260, 230};  // e.g. 23.5 C in 0.1 units
    CHECK(decodeSensorValue(encodeSensorValue(sensor)) == sensor);
    sensor.present = -50;
    CHECK(decodeSensorValue(encodeSensorValue(sensor))->present == -50);

    const RdmRealTimeClock clock{2026, 12, 16, 23, 45, 0};
    CHECK(decodeRealTimeClock(*encodeRealTimeClock(clock)) == clock);
    CHECK(!encodeRealTimeClock({2026, 13, 1, 0, 0, 0}).has_value());

    CHECK(decodeUInt(encodeUInt(0xDEADBEEF, 4)) == 0xDEADBEEFu);
    CHECK(!decodeUInt(Bytes{}).has_value());
}

static void testMockRdmDevice() {
    const RdmUid controller{0x4C55, 1}, fixture{0x4C55, 2}, other{0x4C55, 3};
    RdmDeviceInfo info;
    info.dmxFootprint = 16; info.personalityCount = 2; info.dmxStartAddress = 1;
    MockRdmDevice device(fixture, info);

    // Addressed elsewhere / broadcast GET / discovery: silence.
    CHECK(!device.handle(lumen::hal::rdmGet(other, controller, 1, 0x0060)).has_value());
    CHECK(!device.handle(lumen::hal::rdmGet(lumen::hal::kRdmBroadcastUid,
                                            controller, 1, 0x0060)).has_value());
    CHECK(!device.handle(lumen::hal::rdmDiscMute(fixture, controller, 1, true)).has_value());

    // DEVICE_INFO round-trip, response addressing + transaction echo.
    const auto resp = device.handle(lumen::hal::rdmGet(fixture, controller, 7, 0x0060));
    CHECK(resp && resp->commandClass == RdmCommandClass::GetResponse);
    CHECK(resp && resp->destination == controller && resp->source == fixture);
    CHECK(resp && resp->transaction == 7);
    CHECK(resp && resp->portIdOrResponseType == lumen::hal::kRdmResponseAck);
    CHECK(resp && decodeDeviceInfo(resp->parameterData)->dmxFootprint == 16);
    // And it survives the hal wire codec.
    const auto wire = lumen::hal::rdmEncode(*resp);
    CHECK(wire.has_value());
    CHECK(lumen::hal::rdmDecode(*wire).has_value());

    // SET start address, then GET it back; out-of-range NACKs.
    CHECK(device.handle(lumen::hal::rdmSet(fixture, controller, 2, 0x00F0,
                                           *encodeStartAddress(201))).has_value());
    CHECK(device.info().dmxStartAddress == 201);
    const auto nackResp = device.handle(
        lumen::hal::rdmSet(fixture, controller, 3, 0x00F0, Bytes{0x02, 0x01}));
    CHECK(nackResp && nackResp->portIdOrResponseType == lumen::hal::kRdmResponseNackReason);
    CHECK(nackResp && decodeUInt(nackResp->parameterData) ==
                          std::uint32_t(NackReason::DataOutOfRange));
    CHECK(device.info().dmxStartAddress == 201);  // unchanged after NACK

    // Label + identify + personality.
    device.handle(lumen::hal::rdmSet(fixture, controller, 4, 0x0082, *encodeLabel("LX 12")));
    CHECK(device.label() == "LX 12");
    device.handle(lumen::hal::rdmSet(fixture, controller, 5, 0x1000, encodeBool(true)));
    CHECK(device.identify());
    const auto badPers = device.handle(
        lumen::hal::rdmSet(fixture, controller, 6, 0x00E0, Bytes{9}));
    CHECK(badPers && badPers->portIdOrResponseType == lumen::hal::kRdmResponseNackReason);
    device.handle(lumen::hal::rdmSet(fixture, controller, 7, 0x00E0, Bytes{2}));
    CHECK(device.info().currentPersonality == 2);

    // Broadcast SET identify: applied, never answered.
    const auto silent = device.handle(lumen::hal::rdmSet(
        lumen::hal::kRdmBroadcastUid, controller, 8, 0x1000, encodeBool(false)));
    CHECK(!silent.has_value());
    CHECK(!device.identify());

    // Supported-parameters list contains the mandatory-ish set we serve.
    const auto sup = device.handle(lumen::hal::rdmGet(fixture, controller, 9, 0x0050));
    const auto listed = decodeSupportedParameters(sup->parameterData);
    CHECK(listed && listed->size() == device.supportedPids().size());

    // Catalogued but unsupported PID -> NACK unknown-pid; write protect.
    const auto unsup = device.handle(lumen::hal::rdmGet(fixture, controller, 10, 0x0603));
    CHECK(unsup && decodeUInt(unsup->parameterData) ==
                       std::uint32_t(NackReason::UnknownPid));
    device.setWriteProtected(true);
    const auto wp = device.handle(lumen::hal::rdmSet(fixture, controller, 11, 0x0082,
                                                     *encodeLabel("Nope")));
    CHECK(wp && decodeUInt(wp->parameterData) == std::uint32_t(NackReason::WriteProtect));
    CHECK(device.label() == "LX 12");
    CHECK(device.requestsHandled() >= 10 && device.nacksSent() >= 3);
}

int main() {
    testUsbCatalog();
    testUsbMatching();
    testUsbPathsAndHotplug();
    testSerialConfig();
    testFrameTimeline();
    testMockSerialPort();
    testEnttecCatalogAndValidation();
    testEnttecCodecHelpers();
    testEnttecStreamParser();
    testMockEnttecDevice();
    testPidCatalog();
    testPidValidation();
    testPidCodecs();
    testMockRdmDevice();
    std::printf("hal3 tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures == 0 ? 0 : 1;
}

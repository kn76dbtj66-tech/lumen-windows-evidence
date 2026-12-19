// vidshare tests — S20.03 in-memory video-sharing model (demo/virtual).
#include "lumen/vidshare/vidshare.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <numeric>

using namespace lumen::vidshare;
static int checks = 0, failures = 0;
#define CHECK(name, cond) do { ++checks; if (!(cond)) { ++failures; \
    std::printf("FAIL %s (line %d)\n", name, __LINE__); } } while (0)
static bool near(double a, double b, double eps = 1e-6) {
    return std::abs(a - b) <= eps;
}
static Format fmt(int w, int h, double fps, PixelFormat p, bool alpha) {
    Format f; f.width = w; f.height = h; f.fps = fps; f.pixel = p;
    f.alpha = alpha; return f;
}
static std::vector<std::uint8_t> frameBytes(std::size_t n, int seed) {
    std::vector<std::uint8_t> v(n);
    for (std::size_t i = 0; i < n; ++i)
        v[i] = static_cast<std::uint8_t>((i * 31 + seed) & 0xFF);
    return v;
}

int main() {
    // CRC32 known vector.
    const char* vec = "123456789";
    CHECK("crc32 vector", crc32(reinterpret_cast<const std::uint8_t*>(vec),
                                9) == 0xCBF43926u);
    // Formats / bandwidth.
    Format hd = fmt(1920, 1080, 60, PixelFormat::Rgba32, true);
    CHECK("frame bytes", hd.frameBytes() == 1920u * 1080u * 4u);
    CHECK("raw mbps", near(hd.rawMbps(), 1920.0 * 1080 * 4 * 60 * 8 / 1e6, 0.01));
    CHECK("est > raw (overhead)", estimateMbps(hd) > hd.rawMbps());
    CHECK("est small mtu more overhead",
          estimateMbps(hd, 512) > estimateMbps(hd, 9000));
    CHECK("invalid alpha format", !fmt(640, 480, 30, PixelFormat::Rgb24, true).valid());
    CHECK("invalid fps", !fmt(640, 480, 0, PixelFormat::Rgb24, false).valid());
    CHECK("invalid res", !fmt(8, 480, 30, PixelFormat::Rgb24, false).valid());
    PixelFormat pf;
    CHECK("format name roundtrip", formatFromName("YUV422", pf) &&
          pf == PixelFormat::Yuv422 && !formatFromName("H265", pf));

    // Registry discovery: announce/browse/duplicate/withdraw/TTL.
    Registry reg;
    int a = reg.announce("Main", "sender-a", hd, 1000, 5000);
    int b = reg.announce("Cam", "sender-b",
                         fmt(1280, 720, 25, PixelFormat::Yuv422, false), 1000, 5000);
    CHECK("announce ids", a > 0 && b > a);
    CHECK("browse lists both", reg.browse(2000).size() == 2);
    CHECK("duplicate name rejected",
          reg.announce("Main", "x", hd, 2000) == 0 && !reg.lastError().empty());
    CHECK("invalid format announce rejected",
          reg.announce("Bad", "x", fmt(640, 480, 30, PixelFormat::Rgb24, true),
                       2000) == 0);
    CHECK("heartbeat renews", reg.heartbeat(a, 5500));
    CHECK("ttl expiry prunes only stale", reg.browse(7000).size() == 1 &&
          reg.find(a) != nullptr);
    CHECK("withdraw", reg.withdraw(a) && reg.browse(7000).empty());
    CHECK("withdraw unknown rejected", !reg.withdraw(999));

    // Negotiation: accept, downscale+clamp, convert, alpha rules, rejects.
    ReceiverCaps caps;
    auto n1 = negotiate(fmt(1280, 720, 50, PixelFormat::Rgba32, true), caps);
    CHECK("negotiate accept as offered", n1.accepted && n1.format.width == 1280 &&
          n1.format.alpha);
    auto n2 = negotiate(fmt(3840, 2160, 120, PixelFormat::Rgb24, false), caps);
    CHECK("negotiate downscale+fps clamp", n2.accepted &&
          n2.format.width == 1920 && n2.format.height == 1080 &&
          near(n2.format.fps, 60) && n2.notes.size() >= 2);
    ReceiverCaps rgbOnly; rgbOnly.formats = {PixelFormat::Rgb24};
    rgbOnly.alphaSupport = false;
    auto n3 = negotiate(fmt(1280, 720, 50, PixelFormat::Rgba32, true), rgbOnly);
    CHECK("negotiate convert+alpha drop", n3.accepted &&
          n3.format.pixel == PixelFormat::Rgb24 && !n3.format.alpha);
    Format needAlpha = fmt(1280, 720, 50, PixelFormat::Rgba32, true);
    needAlpha.alphaRequired = true;
    auto n4 = negotiate(needAlpha, rgbOnly);
    CHECK("negotiate alpha-required rejected", !n4.accepted &&
          !n4.notes.empty());
    ReceiverCaps tiny; tiny.maxMbps = 10;
    auto n5 = negotiate(hd, tiny);
    CHECK("negotiate bandwidth rejected", !n5.accepted &&
          n5.notes.back().find("bandwidth") != std::string::npos);
    ReceiverCaps none; none.formats.clear();
    CHECK("negotiate no formats rejected", !negotiate(hd, none).accepted);
    CHECK("negotiate invalid offer rejected",
          !negotiate(fmt(640, 480, -1, PixelFormat::Rgb24, false), caps).accepted);

    // Packetize + reassemble (in-order, shuffled, duplicate, corrupt).
    auto frame = frameBytes(10000, 7);
    auto pkts = packetize(3, 42, 123456, true, frame, 1400);
    CHECK("packetize chunk count", pkts.size() == 8);
    CHECK("packetize fields", pkts[0].streamId == 3 && pkts[0].frameSeq == 42 &&
          pkts[0].timestampUs == 123456 && pkts[0].keyframe &&
          pkts[0].chunkCount == 8 && pkts[7].payload.size() == 10000 - 7 * 1400);
    CHECK("packetize empty/invalid", packetize(1, 0, 0, false, {}, 1400).empty() &&
          packetize(1, 0, 0, false, frame, 0).empty());
    Reassembler rx;
    bool completed = false;
    for (auto& p : pkts) completed = rx.add(p) || completed;
    CHECK("reassemble in-order", completed && rx.hasCompleted());
    auto done = rx.takeCompleted();
    CHECK("reassemble bytes+crc", done.frame == frame && done.crcOk &&
          done.frameSeq == 42 && done.keyframe);
    Reassembler rx2;
    auto shuffled = pkts;
    std::reverse(shuffled.begin(), shuffled.end());
    completed = false;
    for (auto& p : shuffled) {
        completed = rx2.add(p) || completed;
        rx2.add(p);  // duplicate chunk must be counted, not corrupt state
    }
    CHECK("reassemble out-of-order + duplicates",
          completed && rx2.takeCompleted().frame == frame &&
          rx2.duplicates() >= 7);
    Reassembler rx3;
    auto bad = pkts[0]; bad.payload[0] ^= 0xFF;
    CHECK("corrupt chunk rejected", !rx3.add(bad) && rx3.corrupt() == 1);
    rx3.add(pkts[1]);
    CHECK("expire partial", rx3.pendingFrames() == 1 &&
          rx3.expire(123456 + 200000, 100000) == 1 &&
          rx3.pendingFrames() == 0);

    // Jitter buffer: due ordering, gaps, late, overflow, jitter estimate.
    JitterBuffer jb(4, 40.0);
    auto jf = [](std::uint64_t seq, std::int64_t pts, std::int64_t arr) {
        JitterBuffer::Frame f; f.seq = seq; f.ptsUs = pts; f.arrivalUs = arr;
        f.bytes = 100; return f;
    };
    jb.push(jf(1, 20000, 22000));
    jb.push(jf(0, 0, 2000));
    CHECK("jitter holds until due", jb.popDue(30000).empty());
    auto due = jb.popDue(100000);
    CHECK("jitter releases in seq order", due.size() == 2 && due[0].seq == 0 &&
          due[1].seq == 1);
    CHECK("jitter late drop", !jb.push(jf(1, 20000, 90000)) &&
          jb.droppedLate() >= 1);
    JitterBuffer jb2(2, 40.0);
    jb2.push(jf(0, 0, 0)); jb2.push(jf(1, 20000, 20000));
    jb2.push(jf(2, 40000, 40000));
    CHECK("jitter overflow drops oldest", jb2.droppedOverflow() == 1 &&
          jb2.size() == 2);
    JitterBuffer jb3(8, 40.0);
    for (int i = 0; i < 20; ++i)
        jb3.push(jf(i, i * 20000, i * 20000 + (i % 2 ? 9000 : 1000)));
    CHECK("jitter estimate > 0 under alternating arrival", jb3.jitterMs() > 1.0);

    // Channel simulation: clean, lossy, reorder, deterministic.
    ChannelSim clean; clean.baseLatencyMs = 2; clean.jitterMs = 0;
    auto many = packetize(1, 0, 0, true, frameBytes(140000, 3), 1400);
    auto ch1 = transmitSim(many, clean, 0);
    CHECK("channel clean delivers all", ch1.delivered.size() == many.size() &&
          ch1.dropped == 0);
    CHECK("channel latency applied",
          ch1.delivered[0].arrivalUs == 2000);
    ChannelSim lossy = clean; lossy.dropPermille = 200; lossy.seed = 99;
    auto ch2 = transmitSim(many, lossy, 0);
    auto ch2b = transmitSim(many, lossy, 0);
    CHECK("channel loss drops some", ch2.dropped > 0 &&
          ch2.delivered.size() + ch2.dropped == many.size());
    CHECK("channel deterministic", ch2.dropped == ch2b.dropped &&
          ch2.delivered.size() == ch2b.delivered.size() &&
          ch2.delivered[0].packet.chunkIndex ==
              ch2b.delivered[0].packet.chunkIndex);
    ChannelSim reo = clean; reo.reorderWindow = 16; reo.seed = 5;
    auto ch3 = transmitSim(many, reo, 0);
    CHECK("channel reorder flagged", ch3.reordered > 0 &&
          ch3.delivered.size() == many.size());
    ChannelSim allDrop = clean; allDrop.dropPermille = 1000;
    CHECK("channel 100% loss", transmitSim(many, allDrop, 0).delivered.empty());
    ChannelSim badSim; badSim.dropPermille = 1001;
    CHECK("sim validation", !badSim.valid());

    // Hub demo + loopback checksum (clean = all frames, lossy = drops).
    Hub hub = Hub::demo();
    CHECK("demo streams", hub.registry().size() == 3 && hub.selectedId() > 0);
    CHECK("demo negotiated", hub.negotiation().accepted &&
          hub.negotiation().format.width == 1280);
    const auto& st = hub.stats();
    CHECK("demo loopback all received", st.framesSent == 6 &&
          st.framesReceived == 6 && st.framesDropped == 0);
    CHECK("demo checksum ok", st.checksumOk == 6 && st.checksumFail == 0);
    CHECK("demo stats sane", st.packetsSent > 1000 && st.avgLatencyMs > 0 &&
          st.measuredMbps > 0 && near(st.achievedFps, 60, 0.01));
    CHECK("state json labelled", hub.stateJson().find("in-memory loopback") !=
          std::string::npos &&
          hub.stateJson().find("no Spout/NDI") != std::string::npos);
    // Multiple streams: connect camera, run, stats accumulate.
    int camId = 0;
    for (auto& s : hub.registry().all())
        if (s.name.find("Camera") != std::string::npos) camId = s.id;
    CHECK("connect second stream", camId > 0 && hub.connect(camId) &&
          hub.negotiation().format.pixel == PixelFormat::Yuv422);
    CHECK("loopback second stream", hub.runLoopback(4) &&
          hub.stats().framesSent == 10 && hub.stats().checksumOk == 10);
    // Lossy channel: frames drop, no checksum failures on completed ones.
    Hub lossyHub = Hub::demo();
    ChannelSim ls = lossyHub.sim(); ls.dropPermille = 30; ls.seed = 42;
    CHECK("set sim", lossyHub.setSim(ls));
    CHECK("lossy loopback recovers via retransmit",
          lossyHub.runLoopback(10) &&
          lossyHub.stats().packetsDropped > 0 &&
          lossyHub.stats().packetsRetransmitted > 0 &&
          lossyHub.stats().framesReceived > 6 &&
          lossyHub.stats().checksumFail == 0);
    Hub deadHub = Hub::demo();
    ChannelSim ds = deadHub.sim(); ds.dropPermille = 950; ds.seed = 3;
    deadHub.setSim(ds);
    CHECK("extreme loss drops frames", deadHub.runLoopback(4) &&
          deadHub.stats().framesDropped > 0 &&
          deadHub.stats().checksumFail == 0);
    // Reorder-only channel still reassembles everything.
    Hub reoHub = Hub::demo();
    ChannelSim rs = reoHub.sim(); rs.reorderWindow = 32; rs.seed = 7;
    reoHub.setSim(rs);
    CHECK("reorder loopback complete", reoHub.runLoopback(5) &&
          reoHub.stats().framesReceived == 11 &&
          reoHub.stats().packetsReordered > 0);
    // Format edit re-negotiates; invalid edits rejected.
    CHECK("set offered format", hub.setOfferedFormat(
              fmt(3840, 2160, 120, PixelFormat::Rgb24, false)) &&
          hub.negotiation().format.width == 1920);
    CHECK("invalid format edit rejected",
          !hub.setOfferedFormat(fmt(640, 480, 30, PixelFormat::Rgb24, true)));
    CHECK("announce + withdraw via hub",
          hub.announce("Extra (loopback)",
                       fmt(640, 360, 30, PixelFormat::Rgb24, false)) > 0);
    CHECK("run loopback frame bounds", !hub.runLoopback(0) &&
          !hub.runLoopback(601));

    // Persistence: round-trip + atomic rejection of corrupt documents.
    Hub src = Hub::demo();
    std::string saved = src.saveJson();
    Hub dst;
    CHECK("json round-trip", dst.loadJson(saved) &&
          dst.registry().size() == 3 && dst.selectedId() == src.selectedId() &&
          dst.negotiation().accepted);
    std::string before = dst.saveJson();
    CHECK("json corrupt rejected atomically",
          !dst.loadJson("{\"version\":1,") && dst.saveJson() == before);
    CHECK("json bad version rejected",
          !dst.loadJson("{\"version\":2}") && dst.saveJson() == before);
    std::string tampered = saved;
    auto pos = tampered.find("\"width\":1280");
    tampered.replace(pos, std::strlen("\"width\":1280"), "\"width\":99999");
    CHECK("json out-of-range rejected atomically",
          !dst.loadJson(tampered) && dst.saveJson() == before);
    std::string dup = saved;
    pos = dup.find("Camera ISO (loopback)");
    dup.replace(pos, std::strlen("Camera ISO (loopback)"),
                "Main Mix (loopback)");
    CHECK("json duplicate name rejected",
          !dst.loadJson(dup) && dst.saveJson() == before);

    // C ABI smoke.
    void* c = lumen_vidshare_create_demo();
    CHECK("c abi create/state", c != nullptr &&
          std::strstr(lumen_vidshare_state_json(c), "\"streams\"") != nullptr);
    CHECK("c abi loopback", lumen_vidshare_run_loopback(c, 2) == 1);
    CHECK("c abi set sim + format",
          lumen_vidshare_set_sim(c, 0, 8, 3.0, 0.5) == 1 &&
          lumen_vidshare_set_format(c, 1920, 1080, 30, 0, 0) == 1);
    CHECK("c abi announce/withdraw",
          lumen_vidshare_announce(c, "ABI (loopback)", 640, 360, 30, 0, 0) > 0);
    const char* sv = lumen_vidshare_save(c);
    std::string savedC = sv ? sv : "";
    CHECK("c abi save/load", !savedC.empty() &&
          lumen_vidshare_load(c, savedC.c_str()) == 1 &&
          lumen_vidshare_load(c, "nope") == 0 &&
          std::strlen(lumen_vidshare_last_error(c)) > 0);
    lumen_vidshare_destroy(c);

    std::printf("vidshare: %d checks, %d failures\n", checks, failures);
    return failures ? 1 : 0;
}

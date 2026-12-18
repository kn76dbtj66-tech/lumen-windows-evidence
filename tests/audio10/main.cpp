// LUMEN audio10 tests: fully synthetic. Standalone build:
//   g++ -std=c++20 -O2 -Wall -Wextra -Iinclude src/audio10/*.cpp
//       tests/audio10/main.cpp -o /tmp/audio10_tests
#include "lumen/audio10/audio10.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <vector>

using namespace lumen::audio10;
static int g_pass = 0, g_fail = 0;
#define CHECK(cond, msg) do { if (cond) { ++g_pass; } else { ++g_fail; \
    std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, msg); } } while (0)
static bool near(double a, double b, double tol) { return std::abs(a - b) <= tol; }
static const double PI = 3.141592653589793;
static std::uint32_t g_rng = 24680;
static double noise() {
    g_rng = g_rng * 1664525u + 1013904223u;
    return double(g_rng >> 8) / 8388608.0 - 1.0;
}
static std::vector<float> tone(int sr, double hz, double dur, double amp = 0.5) {
    std::vector<float> x(std::size_t(dur * sr));
    for (std::size_t i = 0; i < x.size(); ++i)
        x[i] = float(amp * std::sin(2 * PI * hz * double(i) / sr));
    return x;
}
static std::vector<float> noiseBuf(int n, double amp = 0.5) {
    std::vector<float> x; x.resize(std::size_t(n));
    for (auto& v : x) v = float(amp * noise());
    return x;
}
static double rmsOf(const std::vector<float>& x, std::size_t a = 0,
                    std::size_t b = std::size_t(-1)) {
    b = std::min(b, x.size());
    double s = 0;
    for (std::size_t i = a; i < b; ++i) s += double(x[i]) * x[i];
    return b > a ? std::sqrt(s / double(b - a)) : 0.0;
}
static double peakOf(const std::vector<float>& x) {
    double p = 0;
    for (float v : x) p = std::max(p, double(std::abs(v)));
    return p;
}
static bool allFinite(const std::vector<float>& x) {
    for (float v : x) if (!std::isfinite(v)) return false;
    return true;
}

int main() {
    const auto t0 = std::chrono::steady_clock::now();
    const int sr = 44100;

    // ---- delay ---------------------------------------------------------------
    {
        std::vector<float> imp(std::size_t(0.05 * sr), 0.0f);
        imp[0] = 1.0f;
        DelaySpec d; d.delayMs = 100; d.feedback01 = 0.5; d.wet01 = 1.0;
        d.damp01 = 0.0;
        auto out = renderDelay(imp, sr, d);
        CHECK(!out.empty() && allFinite(out), "delay renders finite");
        std::size_t at100 = std::size_t(0.1 * sr);
        CHECK(out[at100] > 0.9f, "first echo at delay time, full level");
        CHECK(near(out[2 * at100], 0.5, 0.05), "second echo at feedback level");
        CHECK(near(out[3 * at100], 0.25, 0.05), "third echo decays");
        CHECK(out.size() > 4 * at100, "tail appended");
        // Sanitised runaway feedback stays bounded.
        DelaySpec evil; evil.feedback01 = 5.0; evil.delayMs = 10; evil.wet01 = 1;
        auto bounded = renderDelay(tone(sr, 440, 0.5), sr, evil);
        CHECK(allFinite(bounded) && peakOf(bounded) < 50.0, "feedback clamped");
        CHECK(sanitize(evil).feedback01 <= 0.95, "sanitize feedback");
        // Ping-pong: mono impulse bounces L then R.
        DelaySpec pp; pp.delayMs = 100; pp.feedback01 = 0.6; pp.wet01 = 1;
        pp.pingPong = true; pp.damp01 = 0;
        auto st = renderStereoDelay(imp, imp, sr, pp);
        CHECK(st.valid, "pingpong valid");
        CHECK(st.left[at100] > 0.4f, "pingpong first echo left");
        CHECK(st.right[2 * at100] > 0.15f, "pingpong second echo right");
        CHECK(renderDelay({}, sr, d).empty(), "delay empty invalid");
        CHECK(!renderStereoDelay({}, {}, sr, d).valid, "stereo delay empty");
    }

    // ---- reverb ----------------------------------------------------------------
    {
        auto x = tone(sr, 440, 0.3, 0.6);
        ReverbSpec small; small.roomSize01 = 0.1; small.wet01 = 0.5;
        ReverbSpec big; big.roomSize01 = 0.95; big.wet01 = 0.5;
        auto rs = renderReverb(x, x, sr, small);
        auto rb = renderReverb(x, x, sr, big);
        CHECK(rs.valid && rb.valid, "reverb valid");
        CHECK(rb.left.size() > rs.left.size(), "big room longer tail");
        CHECK(allFinite(rb.left) && peakOf(rb.left) < 4.0, "reverb bounded");
        // Tail energy after input ends: big room sustains more.
        std::size_t tailAt = x.size() + std::size_t(0.4 * sr);
        CHECK(rmsOf(rb.left, tailAt, tailAt + sr / 2) >
              rmsOf(rs.left, tailAt, tailAt + sr / 2),
              "big room tail louder at +0.4 s");
        double rtSmall = estimateReverbRt60Sec(small, sr);
        double rtBig = estimateReverbRt60Sec(big, sr);
        CHECK(rtSmall > 0.05 && rtBig > rtSmall * 1.5, "RT60 grows with room");
        // Stereo decorrelation: L != R in the tail.
        double diff = 0;
        for (std::size_t i = x.size(); i < rb.left.size(); ++i)
            diff += std::abs(rb.left[i] - rb.right[i]);
        CHECK(diff > 0.01, "reverb tail decorrelated");
        // Damping darkens: high damping -> less HF tail energy (proxy: RMS
        // of sample-to-sample difference in tail).
        ReverbSpec bright = big; bright.damping01 = 0.0;
        ReverbSpec dark = big; dark.damping01 = 1.0;
        auto rBright = renderReverb(x, x, sr, bright, 1.0);
        auto rDark = renderReverb(x, x, sr, dark, 1.0);
        auto hf = [&](const std::vector<float>& v) {
            double s = 0;
            for (std::size_t i = x.size() + 1; i < v.size(); ++i)
                s += std::abs(v[i] - v[i - 1]);
            return s;
        };
        CHECK(hf(rDark.left) < hf(rBright.left), "damping darkens tail");
        CHECK(!renderReverb({}, {}, sr, big).valid, "reverb empty invalid");
    }

    // ---- modulation / drive / tremolo ------------------------------------------
    {
        auto x = tone(sr, 1000, 1.0, 0.5);
        for (auto kind : {ModKind::Chorus, ModKind::Flanger, ModKind::Phaser}) {
            ModSpec m; m.kind = kind; m.depth01 = 0.8; m.wet01 = 0.7;
            m.feedback01 = 0.4;
            auto out = renderModulation(x, x, sr, m);
            CHECK(out.valid && allFinite(out.left), "modulation finite");
            CHECK(peakOf(out.left) < 2.5, "modulation bounded");
            double diff = 0;
            for (std::size_t i = 0; i < x.size(); ++i)
                diff += std::abs(out.left[i] - x[i]);
            CHECK(diff / x.size() > 0.01, "modulation changes signal");
            // Stereo LFO phase offset decorrelates channels.
            double lr = 0;
            for (std::size_t i = 0; i < x.size(); ++i)
                lr += std::abs(out.left[i] - out.right[i]);
            CHECK(lr / x.size() > 0.001, "modulation stereo offset");
        }
        DriveSpec soft; soft.kind = DriveKind::SoftClip; soft.driveDb = 24;
        DriveSpec cleanSpec; cleanSpec.kind = DriveKind::SoftClip;
        cleanSpec.driveDb = 0;
        CHECK(driveHarmonicRatio(soft) > driveHarmonicRatio(cleanSpec) + 0.1,
              "more drive = more harmonics");
        CHECK(driveHarmonicRatio(cleanSpec) < 0.15, "low drive fairly clean");
        DriveSpec hard; hard.kind = DriveKind::HardClip; hard.driveDb = 30;
        auto hd = renderDrive(x, hard);
        CHECK(peakOf(hd) <= 0.951, "hard clip ceiling");
        DriveSpec fold; fold.kind = DriveKind::Foldback; fold.driveDb = 24;
        auto fd = renderDrive(x, fold);
        CHECK(allFinite(fd) && peakOf(fd) <= 0.951, "foldback bounded");
        CHECK(driveHarmonicRatio(fold) > 0.3, "foldback rich harmonics");
        DriveSpec crush; crush.kind = DriveKind::BitCrush; crush.bits = 2;
        crush.downsample = 8;
        auto cd = renderDrive(x, crush);
        bool held = true;
        for (std::size_t i = 1; i < cd.size(); ++i)
            if (i % 8 != 0 && cd[i] != cd[i - 1]) held = false;
        CHECK(held, "bitcrush sample-hold");
        CHECK(peakOf(cd) <= 1.0, "bitcrush bounded");

        TremoloSpec tr; tr.rateHz = 5; tr.depth01 = 1.0;
        auto trem = renderTremolo(x, x, sr, tr);
        // Envelope dips near zero somewhere, peaks near input elsewhere.
        double minWin = 1e9, maxWin = 0;
        for (std::size_t s = 0; s + 441 <= x.size(); s += 441) {
            double r = rmsOf(trem.left, s, s + 441);
            minWin = std::min(minWin, r); maxWin = std::max(maxWin, r);
        }
        CHECK(minWin < 0.25 * maxWin, "tremolo depth dips");
        TremoloSpec pan; pan.rateHz = 0.5; pan.depth01 = 1.0; pan.autoPan = true;
        auto ap = renderTremolo(x, x, sr, pan);
        // At t where sin ~ +1 (0.5 s), right louder than left.
        std::size_t at = std::size_t(0.5 * sr);
        CHECK(rmsOf(ap.right, at - 1000, at + 1000) >
              rmsOf(ap.left, at - 1000, at + 1000), "autopan swings right");
    }

    // ---- chain -------------------------------------------------------------------
    {
        auto x = tone(sr, 440, 0.5, 0.9);
        ChainSpec cs;
        cs.useDrive = true; cs.drive.driveDb = 18;
        cs.useDelay = true; cs.useReverb = true;
        cs.ceilingDbFs = -3.0;
        auto r = renderChain(x, x, sr, cs);
        CHECK(r.valid && r.stages.size() == 3, "chain stages applied");
        CHECK(r.stages[0] == "drive" && r.stages[2] == "reverb",
              "chain order drive..reverb");
        CHECK(r.outputPeakDbFs <= -2.9, "chain ceiling respected");
        CHECK(chainJson(r).find("\"stages\"") != std::string::npos, "chain JSON");
        CHECK(explainChain(r).find("chain:") == 0, "chain explain");
        ChainSpec dry; dry.normalizeToCeiling = true; dry.ceilingDbFs = -1;
        auto quiet = tone(sr, 440, 0.2, 0.1);
        auto rn = renderChain(quiet, quiet, sr, dry);
        CHECK(near(rn.outputPeakDbFs, -1.0, 0.2), "normalize to ceiling");
        CHECK(!renderChain({}, {}, sr, cs).valid, "chain empty invalid");
    }

    // ---- VBAP ---------------------------------------------------------------------
    {
        auto layout = layout51();
        CHECK(layout.size() == 5 && layout71().size() == 7, "layouts");
        auto front = vbapGains(layout, 0.0);
        // Centre speaker (index 2) dominates at azimuth 0.
        CHECK(front[2] > 0.9, "VBAP front -> centre");
        auto left = vbapGains(layout, 30.0);
        CHECK(left[0] > 0.9, "VBAP at L speaker -> L");
        auto between = vbapGains(layout, 15.0);
        CHECK(between[0] > 0.3 && between[2] > 0.3, "VBAP pair shares");
        double power = 0;
        for (double g : between) power += g * g;
        CHECK(near(power, 1.0, 1e-9), "VBAP constant power");
        auto back = vbapGains(layout, 180.0);
        CHECK(back[3] > 0.3 && back[4] > 0.3, "VBAP rear pair");
        auto spread = vbapGains(layout, 0.0, 1.0);
        for (double g : spread) CHECK(near(g, 1.0 / std::sqrt(5.0), 1e-9),
                                       "full spread = equal power");
        CHECK(vbapGains({}, 0).empty(), "VBAP empty layout");
        auto ring = layoutRing(8);
        auto g = vbapGains(ring, 22.5);
        CHECK(near(g[0], g[1], 0.05) && g[0] > 0.6, "ring midpoint equal");
    }

    // ---- FOA ----------------------------------------------------------------------
    {
        auto s = foaEncodeSample(1.0, 90.0, 0.0);  // hard left
        CHECK(near(s.w, 1, 1e-9) && near(s.y, 1, 1e-9) && near(s.x, 0, 1e-9),
              "FOA encode left");
        auto up = foaEncodeSample(1.0, 0.0, 90.0);
        CHECK(near(up.z, 1, 1e-9), "FOA encode up");
        // Conversions round-trip.
        auto rt = n3dToSn3d(sn3dToN3d(s));
        CHECK(near(rt.y, s.y, 1e-12), "SN3D/N3D round trip");
        auto rt2 = fuMaToSn3d(sn3dToFuMa(s));
        CHECK(near(rt2.w, s.w, 1e-12), "SN3D/FuMa round trip");
        CHECK(near(sn3dToFuMa(s).w, 1 / std::sqrt(2.0), 1e-12), "FuMa W scale");

        auto x = noiseBuf(sr / 2, 0.5);
        auto field = foaEncode(x, 60.0, 0.0);
        auto doa = foaDirectionOfArrival(field);
        CHECK(doa.valid && near(doa.azimuthDeg, 60.0, 2.0), "DOA azimuth");
        CHECK(doa.diffuseness01 < 0.1, "single source not diffuse");
        // Rotate +30 yaw moves source to 90.
        auto rotated = foaRotate(field, 30.0, 0, 0);
        CHECK(near(foaDirectionOfArrival(rotated).azimuthDeg, 90.0, 2.0),
              "yaw rotation moves DOA");
        // Virtual mic: cardioid on-axis passes, rear null rejects.
        auto onAxis = foaVirtualMic(field, 60.0, 0.0, 0.5);
        auto rear = foaVirtualMic(field, -120.0, 0.0, 0.5);
        CHECK(near(rmsOf(onAxis), rmsOf(x), 0.02 * rmsOf(x)),
              "cardioid on-axis unity");
        CHECK(rmsOf(rear) < 0.05 * rmsOf(x), "cardioid rear null");
        auto omni = foaVirtualMic(field, 0, 0, 0.0);
        CHECK(near(rmsOf(omni), rmsOf(x), 1e-6), "omni = W");
        // Two opposite sources = diffuse-ish, DOA unstable but diffuseness high.
        FoaBuffer two = foaEncode(x, 0.0, 0.0);
        foaAdd(two, noiseBuf(sr / 2, 0.5), 180.0, 0.0);
        CHECK(foaDirectionOfArrival(two).diffuseness01 > 0.5,
              "opposite sources diffuse");
        // Decode to 5.1: frontal source loudest in C.
        auto front = foaEncode(x, 0.0, 0.0);
        auto decoded = foaDecode(front, layout51());
        CHECK(decoded.size() == 5, "decode channel count");
        CHECK(rmsOf(decoded[2]) > rmsOf(decoded[0]) &&
              rmsOf(decoded[2]) > rmsOf(decoded[3]),
              "frontal source -> centre loudest");
        // Silence field.
        FoaBuffer sil = foaEncode(std::vector<float>(1000, 0.0f), 0, 0);
        auto silDoa = foaDirectionOfArrival(sil);
        CHECK(silDoa.valid && silDoa.diffuseness01 == 1.0, "silence diffuse");
        CHECK(doaJson(doa).find("azimuthDeg") != std::string::npos, "DOA JSON");
        CHECK(explainDoa(doa).find("doa:") == 0, "DOA explain");
    }

    // ---- binaural / distance --------------------------------------------------------
    {
        CHECK(near(woodworthItdMicroSec(0), 0, 1e-9), "ITD front zero");
        double itd90 = woodworthItdMicroSec(90);
        CHECK(itd90 > 600 && itd90 < 750, "ITD at 90 deg ~660 us");
        CHECK(near(woodworthItdMicroSec(-90), -itd90, 1e-9), "ITD antisymmetric");
        auto x = noiseBuf(sr / 2, 0.5);
        auto leftSrc = renderBinaural(x, sr, 90.0);
        CHECK(leftSrc.valid && leftSrc.itdMicroSec > 600, "binaural ITD sign");
        CHECK(leftSrc.ildDb > 10, "binaural ILD left louder");
        CHECK(rmsOf(leftSrc.audio.left) > rmsOf(leftSrc.audio.right),
              "left ear louder for left source");
        auto front = renderBinaural(x, sr, 0.0);
        CHECK(near(rmsOf(front.audio.left), rmsOf(front.audio.right),
                   0.05 * rmsOf(front.audio.left)), "front source centred");
        auto far = renderBinaural(x, sr, 0.0, 0.0, 20.0);
        auto nearSrc = renderBinaural(x, sr, 0.0, 0.0, 1.0);
        CHECK(rmsOf(far.audio.left) < 0.2 * rmsOf(nearSrc.audio.left),
              "distance attenuates");
        auto dm = distanceModel(10.0);
        CHECK(near(dm.gainDb, -20.0, 0.01), "distance -20 dB at 10 m");
        CHECK(near(dm.delayMs, 29.15, 0.5), "propagation delay");
        CHECK(distanceModel(100.0).airLowpassHz <
              distanceModel(2.0).airLowpassHz, "air absorption grows");
        CHECK(!renderBinaural({}, sr, 0).valid, "binaural empty invalid");
    }

    // ---- adaptive -------------------------------------------------------------------
    {
        // Known FIR system identification with white noise.
        std::vector<double> truth = {0.8, -0.4, 0.25, 0.1, -0.05};
        auto ref = noiseBuf(sr, 0.7);
        auto desired = convolveFir(ref, truth);
        auto id = identifySystem(ref, desired, 8, 0.7, truth);
        CHECK(id.valid && id.converged, "NLMS identifies system");
        CHECK(id.misalignment >= 0 && id.misalignment < 0.05,
              "NLMS misalignment small");
        CHECK(id.blockErrorDb.size() > 10 &&
              id.blockErrorDb.back() < id.blockErrorDb.front() - 15,
              "error curve falls");
        auto idRls = identifySystem(ref, desired, 8, 0.5, truth, true);
        CHECK(idRls.valid && idRls.misalignment < 0.05, "RLS identifies");
        // RLS converges in far fewer samples: short buffer still good.
        auto shortRef = noiseBuf(2000, 0.7);
        auto shortDes = convolveFir(shortRef, truth);
        auto rlsShort = identifySystem(shortRef, shortDes, 8, 0.5, truth, true);
        auto nlmsShort = identifySystem(shortRef, shortDes, 8, 0.7, truth);
        CHECK(rlsShort.misalignment <= nlmsShort.misalignment + 0.02,
              "RLS at least as fast on short data");
        CHECK(near(misalignment01(truth, truth), 0, 1e-12), "misalignment 0");
        CHECK(identifyJson(id).find("converged") != std::string::npos,
              "identify JSON");
        CHECK(explainIdentify(id).find("identify:") == 0, "identify explain");
        CHECK(!identifySystem({}, {}, 8).valid, "identify empty invalid");

        // Echo cancellation: far -> echo path -> mic, no near-end.
        std::vector<double> echoPath(64, 0.0);
        echoPath[10] = 0.6; echoPath[25] = -0.3; echoPath[50] = 0.15;
        auto far = noiseBuf(2 * sr, 0.6);
        auto mic = convolveFir(far, echoPath);
        auto ec = cancelEcho(far, mic, 128, 0.7);
        CHECK(ec.valid && ec.erleDb > 20.0, "AEC ERLE > 20 dB");
        CHECK(ec.frozenFraction01 < 0.05, "no false double-talk freeze");
        // Double-talk: loud near-end burst in second half; freeze engages
        // and the burst survives in the output.
        auto mic2 = mic;
        auto nearEnd = tone(sr, 300, 1.0, 0.9);
        for (std::size_t i = 0; i < nearEnd.size(); ++i)
            mic2[std::size_t(sr) + i] += nearEnd[i];
        auto ec2 = cancelEcho(far, mic2, 128, 0.7, 1.5);
        CHECK(ec2.frozenFraction01 > 0.05, "double-talk freeze engages");
        CHECK(rmsOf(ec2.cleaned, sr, 2 * sr) > 0.3,
              "near-end survives cancellation");
        CHECK(echoJson(ec).find("erleDb") != std::string::npos, "echo JSON");
        CHECK(explainEcho(ec).find("echo:") == 0, "echo explain");

        // Noise cancelling: primary = tone + filtered noise, ref = noise.
        auto nz = noiseBuf(sr, 0.6);
        std::vector<double> noisePath = {0.7, 0.3, -0.2};
        auto coloured = convolveFir(nz, noisePath);
        auto sig = tone(sr, 500, 1.0, 0.3);
        std::vector<float> primary; primary.resize(std::size_t(sr));
        for (int i = 0; i < sr; ++i)
            primary[std::size_t(i)] = sig[std::size_t(i)] + coloured[std::size_t(i)];
        auto nc = cancelNoise(primary, nz, 16, 0.2);
        CHECK(nc.valid && nc.improvementDb > 2.0, "ANC improves SNR");
        // Cleaned output closer to the tone than primary was.
        auto qBefore = compareSignals(sig, primary, sr, false);
        auto qAfter = compareSignals(sig, nc.cleaned, sr, false);
        CHECK(qAfter.siSdrDb > qBefore.siSdrDb + 3.0, "ANC output nearer tone");

        // Line enhancer: sine in noise -> prediction keeps sine, drops noise.
        auto cleanTone = tone(sr, 800, 1.0, 0.5);
        std::vector<float> noisy; noisy.resize(std::size_t(sr));
        for (int i = 0; i < sr; ++i)
            noisy[std::size_t(i)] = cleanTone[std::size_t(i)] +
                                    float(0.4 * noise());
        auto ale = adaptiveLineEnhancer(noisy, 32, 8, 0.3);
        double errBefore = 0, errAfter = 0;
        for (int i = sr / 2; i < sr; ++i) {
            errBefore += std::pow(noisy[std::size_t(i)] - cleanTone[std::size_t(i)], 2);
            errAfter += std::pow(ale[std::size_t(i)] - cleanTone[std::size_t(i)], 2);
        }
        CHECK(errAfter < 0.5 * errBefore, "ALE rejects broadband noise");
    }

    // ---- quality ---------------------------------------------------------------------
    {
        auto ref = noiseBuf(sr, 0.5);
        // Identical.
        auto same = compareSignals(ref, ref, sr);
        CHECK(same.valid && same.verdict == "excellent", "identical excellent");
        CHECK(same.siSdrDb > 60 && same.correlation01 > 0.999,
              "identical SI-SDR huge");
        CHECK(same.logSpectralDistanceDb < 0.01, "identical LSD ~0");
        CHECK(same.mosProxy > 4.5, "identical MOS proxy high");
        // Pure gain change: SNR suffers, SI-SDR does not.
        std::vector<float> quieter(ref.size());
        for (std::size_t i = 0; i < ref.size(); ++i) quieter[i] = ref[i] * 0.5f;
        auto g = compareSignals(ref, quieter, sr);
        CHECK(g.siSdrDb > 60, "gain change SI-SDR invariant");
        CHECK(near(g.gainErrorDb, -6.02, 0.1), "gain error -6 dB");
        CHECK(g.snrDb < 10, "gain change SNR penalised");
        // Delayed copy: alignment recovers lag.
        std::vector<float> delayed(ref.size() + 441, 0.0f);
        for (std::size_t i = 0; i < ref.size(); ++i) delayed[i + 441] = ref[i];
        auto d = compareSignals(ref, delayed, sr);
        CHECK(d.lagSamples == 441, "lag recovered exactly");
        CHECK(near(d.lagMs, 10.0, 0.1), "lag ms");
        CHECK(d.siSdrDb > 60, "aligned delayed copy excellent");
        auto dNoAlign = compareSignals(ref, delayed, sr, false);
        CHECK(dNoAlign.siSdrDb < d.siSdrDb - 20, "no-align much worse");
        // Noisy copy at ~10 dB SNR.
        std::vector<float> noisy(ref.size());
        for (std::size_t i = 0; i < ref.size(); ++i)
            noisy[i] = ref[i] + float(0.16 * noise());
        auto nzq = compareSignals(ref, noisy, sr);
        CHECK(nzq.snrDb > 5 && nzq.snrDb < 20, "noisy SNR in range");
        CHECK(nzq.logSpectralDistanceDb > same.logSpectralDistanceDb + 0.5,
              "noisy LSD higher");
        CHECK(nzq.mosProxy < same.mosProxy, "noisy MOS lower");
        // Unrelated signal: bad.
        auto other = noiseBuf(sr, 0.5);
        auto bad = compareSignals(ref, other, sr);
        CHECK(bad.verdict == "bad" || bad.verdict == "poor",
              "unrelated verdict poor/bad");
        CHECK(std::abs(bad.correlation01) < 0.1, "unrelated correlation low");
        // Clipping detection.
        auto loud = tone(sr, 440, 0.5, 1.0);
        auto clip = compareSignals(loud, loud, sr);
        CHECK(clip.clippingFraction01 > 0.01, "clipping fraction detected");
        // Silent reference.
        std::vector<float> silence(std::size_t(sr), 0.0f);
        CHECK(compareSignals(silence, ref, sr).verdict == "silent-ref",
              "silent ref verdict");
        CHECK(!compareSignals({}, ref, sr).valid, "quality empty invalid");
        CHECK(qualityJson(same).find("siSdrDb") != std::string::npos,
              "quality JSON");
        CHECK(explainQuality(same).find("quality:") == 0, "quality explain");
    }

    // ---- MUSHRA / ABX ------------------------------------------------------------------
    {
        std::vector<MushraRating> ratings;
        // 4 reliable listeners + 1 who rates hidden ref at 40.
        for (int l = 0; l < 4; ++l) {
            std::string id = "L" + std::to_string(l);
            ratings.push_back({"hidden-ref", id, 98.0 - l});
            ratings.push_back({"codec-a", id, 85.0 - 2 * l});
            ratings.push_back({"anchor", id, 30.0 + l});
        }
        ratings.push_back({"hidden-ref", "bad", 40});
        ratings.push_back({"codec-a", "bad", 10});
        ratings.push_back({"anchor", "bad", 95});
        auto m = analyzeMushra(ratings);
        CHECK(m.valid && m.listeners == 5, "MUSHRA listeners counted");
        CHECK(m.unreliableListeners.size() == 1 &&
              m.unreliableListeners[0] == "bad", "unreliable listener flagged");
        CHECK(m.conditions[0].condition == "hidden-ref", "ref ranked first");
        const MushraCondition* codec = nullptr;
        for (auto& c : m.conditions) if (c.condition == "codec-a") codec = &c;
        CHECK(codec && codec->n == 4, "bad listener excluded from means");
        CHECK(codec && near(codec->mean, 82.0, 0.01), "codec mean");
        CHECK(codec && codec->ci95HalfWidth > 0, "CI computed");
        CHECK(mushraJson(m).find("codec-a") != std::string::npos, "MUSHRA JSON");
        CHECK(!analyzeMushra({}).valid, "MUSHRA empty invalid");

        auto abx = analyzeAbx(16, 14);
        CHECK(abx.valid && abx.significant05, "ABX 14/16 significant");
        CHECK(abx.pValue > 0.001 && abx.pValue < 0.01, "ABX p-value sane");
        CHECK(abx.verdict == "audible-difference", "ABX verdict");
        auto chance = analyzeAbx(16, 8);
        CHECK(!chance.significant05 && chance.verdict == "chance",
              "ABX chance verdict");
        CHECK(near(binomialTailP(10, 10), 1.0 / 1024.0, 1e-12),
              "binomial tail exact");
        CHECK(!analyzeAbx(0, 0).valid, "ABX invalid");
    }

    // ---- session -------------------------------------------------------------------------
    {
        Session10 session;
        auto x = tone(sr, 440, 0.5, 0.5);
        auto snap = session.analyze(x, x, sr);
        CHECK(!snap.silent, "session signal present");
        CHECK(snap.stereoWidth01 < 0.02, "mono width ~0");
        bool hasNarrow = false;
        for (auto& i : snap.intents) {
            CHECK(i.previewOnly, "intents preview-only");
            if (i.kind == "narrow-mono") hasNarrow = true;
        }
        CHECK(hasNarrow, "narrow-mono intent");
        CHECK(near(snap.doa.azimuthDeg, 0.0, 3.0), "session DOA frontal");
        CHECK(session.diagnosticsJson(snap).find("\"intents\"") !=
              std::string::npos, "session JSON");
        CHECK(session.explain(snap).find("session10:") == 0, "session explain");

        std::vector<float> silence(std::size_t(sr / 2), 0.0f);
        auto silSnap = session.analyze(silence, silence, sr);
        CHECK(silSnap.silent && !silSnap.intents.empty() &&
              silSnap.intents[0].kind == "hold-safe", "hold-safe on silence");

        // Quality + echo + effects wired.
        Session10Config cfg;
        cfg.renderEffects = true;
        cfg.chain.useReverb = true;
        Session10 full(cfg);
        auto far = noiseBuf(sr, 0.5);
        std::vector<double> echoPath(32, 0.0);
        echoPath[5] = 0.5;
        auto mic = convolveFir(far, echoPath);
        auto snap2 = full.analyze(mic, mic, sr, noiseBuf(sr, 0.5), far);
        CHECK(snap2.qualityComputed, "session quality computed");
        CHECK(snap2.echoComputed && snap2.echo.erleDb > 10,
              "session echo cancelled");
        CHECK(snap2.chainComputed && !snap2.chain.stages.empty(),
              "session chain rendered");
        bool hasQuality = false, hasFx = false;
        for (auto& i : snap2.intents) {
            if (i.kind == "quality-poor") hasQuality = true;
            if (i.kind == "effects-preview") hasFx = true;
        }
        CHECK(hasQuality, "quality-poor intent vs unrelated reference");
        CHECK(hasFx, "effects-preview intent");
        for (std::size_t i = 1; i < snap2.intents.size(); ++i)
            CHECK(snap2.intents[i - 1].confidence01 >=
                  snap2.intents[i].confidence01, "intents sorted");
        // Clipping intent.
        auto loud = tone(sr, 440, 0.3, 1.0);
        auto snap3 = session.analyze(loud, loud, sr);
        bool hasClip = false;
        for (auto& i : snap3.intents) if (i.kind == "clipping-risk") hasClip = true;
        CHECK(hasClip, "clipping-risk intent");
    }

    double ms = std::chrono::duration<double, std::milli>(
                    std::chrono::steady_clock::now() - t0).count();
    std::printf("audio10: %d passed, %d failed (%.0f ms)\n", g_pass, g_fail, ms);
    return g_fail ? 1 : 0;
}

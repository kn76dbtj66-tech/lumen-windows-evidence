// S21.02 audioroute implementation. See header for honest scope:
// system devices are only enumerated (never opened); SIM/FILE devices
// and synthetic PCM carry the routing. No output of any kind.
#include "lumen/audioroute/audioroute.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace lumen::audioroute {
namespace fs = std::filesystem;

const char* errorName(Error e) {
    switch (e) {
        case Error::Ok: return "ok";
        case Error::UnknownDevice: return "unknown_device";
        case Error::DeviceAbsent: return "device_absent";
        case Error::DeviceNotProbed: return "device_not_probed";
        case Error::InvalidChannel: return "invalid_channel";
        case Error::InvalidBus: return "invalid_bus";
        case Error::InvalidRoute: return "invalid_route";
        case Error::InvalidGain: return "invalid_gain";
        case Error::InvalidRate: return "invalid_rate";
        case Error::SampleRateMismatch: return "sample_rate_mismatch";
        case Error::InvalidPolicy: return "invalid_policy";
        case Error::ParseError: return "parse_error";
        case Error::NoActiveDevice: return "no_active_device";
        case Error::BufferTooSmall: return "buffer_too_small";
        case Error::InvalidArgument: return "invalid_argument";
    }
    return "unknown";
}

static std::string esc(const std::string& s) {
    std::string o;
    for (char c : s) {
        if (c == '"' || c == '\\') { o += '\\'; o += c; }
        else if (c == '\n') o += "\\n";
        else if ((unsigned char)c >= 0x20) o += c;
    }
    return o;
}
static double dbToLin(double db) { return std::pow(10.0, db / 20.0); }

Engine::Engine() {
    buses_ = {{"Main"}, {"Beat"}, {"Spectrum"}, {"Sidechain"}};
    refreshEnumeration();
    // Labelled virtual devices (always present unless simulated-unplug).
    devices_.push_back({"sim:interface-8ch", "SIM Interface 8ch",
                        DeviceKind::Sim, 8, {44100, 48000, 96000}, true, false});
    devices_.push_back({"sim:stereo-2ch", "SIM Stereo 2ch",
                        DeviceKind::Sim, 2, {44100, 48000}, true, false});
    devices_.push_back({"sim:mono-mic", "SIM Mono Mic",
                        DeviceKind::Sim, 1, {48000}, true, false});
    devices_.push_back({"file:wav-player", "FILE WAV Player (declared 48k)",
                        DeviceKind::File, 2, {48000}, true, false});
    preferredId_ = activeId_ = "sim:interface-8ch";
    fallback_ = {"sim:stereo-2ch", "file:wav-player", "sim:mono-mic"};
    routes_ = {
        {0, RouteMode::Stereo, 0, 1, false, 0.0, 0.0, false, false},
        {1, RouteMode::Mono, 2, 2, false, -3.0, 0.0, false, false},
        {2, RouteMode::Stereo, 4, 5, false, -6.0, 0.0, false, false},
        {3, RouteMode::Mix, 6, 7, false, -6.0, 0.0, false, false},
    };
    logEvent("init", enumNote_);
}

void Engine::refreshEnumeration() {
    // Drop previous system entries, keep SIM/FILE (and their presence).
    devices_.erase(std::remove_if(devices_.begin(), devices_.end(),
        [](const Device& d) { return d.kind == DeviceKind::System; }),
        devices_.end());
    std::vector<std::string> found;
    std::error_code ec;
    if (fs::exists("/proc/asound/cards", ec)) {
        std::ifstream in("/proc/asound/cards");
        std::string line;
        while (std::getline(in, line)) {
            // Lines like " 0 [PCH            ]: HDA-Intel - ..."
            auto lb = line.find('['), rb = line.find(']');
            if (lb != std::string::npos && rb > lb) {
                std::string name = line.substr(lb + 1, rb - lb - 1);
                while (!name.empty() && name.back() == ' ') name.pop_back();
                if (!name.empty() && name.find("no soundcards") ==
                        std::string::npos)
                    found.push_back(name);
            }
        }
    }
    int sndNodes = 0;
    if (fs::exists("/dev/snd", ec))
        for (auto& e : fs::directory_iterator("/dev/snd", ec)) {
            (void)e; ++sndNodes;
        }
    for (size_t i = 0; i < found.size(); ++i) {
        Device d;
        d.id = "sys:alsa-" + std::to_string(i);
        d.name = found[i] + " (system, unprobed)";
        d.kind = DeviceKind::System;
        d.channels = 0; d.present = true; d.probeRequired = true;
        devices_.insert(devices_.begin() + (long)i, d);
    }
    std::ostringstream note;
    if (found.empty())
        note << "no system audio devices found (/proc/asound, /dev/snd, "
                "/sys/class/sound absent or empty in this VM); "
                "SIM/FILE devices only";
    else
        note << found.size() << " system device(s) enumerated, caps "
                "unprobed (no ALSA open in this slice)";
    note << "; /dev/snd nodes=" << sndNodes;
    enumNote_ = note.str();
}

int Engine::systemDeviceCount() const {
    int n = 0;
    for (auto& d : devices_) if (d.kind == DeviceKind::System) ++n;
    return n;
}
const Device* Engine::find(const std::string& id) const {
    for (auto& d : devices_) if (d.id == id) return &d;
    return nullptr;
}
void Engine::logEvent(const std::string& type, const std::string& detail) {
    events_.push_back({++eventSeq_, type, detail});
    if (events_.size() > 64) events_.erase(events_.begin());
}

Error Engine::selectDevice(const std::string& id) {
    const Device* d = find(id);
    if (!d) return fail(Error::UnknownDevice);
    if (!d->present) return fail(Error::DeviceAbsent);
    if (d->probeRequired) return fail(Error::DeviceNotProbed);
    preferredId_ = activeId_ = id;
    logEvent("select", id);
    return fail(Error::Ok);
}
Error Engine::setFallbackChain(std::vector<std::string> ids) {
    for (auto& id : ids) if (!find(id)) return fail(Error::UnknownDevice);
    fallback_ = std::move(ids);
    logEvent("fallback_chain", std::to_string(fallback_.size()) + " entries");
    return fail(Error::Ok);
}
Error Engine::setMissingPolicy(MissingPolicy p) {
    if (p < MissingPolicy::FallbackChain || p > MissingPolicy::Reject)
        return fail(Error::InvalidPolicy);
    missingPolicy_ = p; return fail(Error::Ok);
}
Error Engine::setAutoReturn(bool on) { autoReturn_ = on; return fail(Error::Ok); }
Error Engine::setSessionRate(int hz) {
    if (hz != 22050 && hz != 44100 && hz != 48000 && hz != 88200 &&
        hz != 96000 && hz != 192000)
        return fail(Error::InvalidRate);
    sessionRate_ = hz; return fail(Error::Ok);
}
Error Engine::setRatePolicy(RatePolicy p) {
    if (p != RatePolicy::ResampleLinear && p != RatePolicy::Reject)
        return fail(Error::InvalidPolicy);
    ratePolicy_ = p; return fail(Error::Ok);
}

Error Engine::setSimulatedPresent(const std::string& id, bool present) {
    for (auto& d : devices_) if (d.id == id) {
        if (d.kind == DeviceKind::System)
            return fail(Error::InvalidArgument);  // owned by enumeration
        if (d.present == present) return fail(Error::Ok);
        d.present = present;
        logEvent(present ? "arrived_sim" : "removed_sim", id);
        if (!present && id == activeId_) onActiveLost(id);
        if (present) onDeviceArrived(id);
        return fail(Error::Ok);
    }
    return fail(Error::UnknownDevice);
}

void Engine::onActiveLost(const std::string& lostId) {
    if (missingPolicy_ == MissingPolicy::SilenceHold) {
        logEvent("silence_hold", lostId + " lost; holding, output silent");
        return;  // activeId_ kept; process() yields silence
    }
    if (missingPolicy_ == MissingPolicy::Reject) {
        activeId_.clear();
        logEvent("rejected_no_device", lostId + " lost; no fallback (policy)");
        return;
    }
    for (auto& id : fallback_) {
        const Device* d = find(id);
        if (d && d->present && !d->probeRequired && id != lostId) {
            activeId_ = id;
            logEvent("fallback", lostId + " -> " + id);
            return;
        }
    }
    activeId_.clear();
    logEvent("fallback_exhausted", lostId + " lost; chain empty/absent");
}
void Engine::onDeviceArrived(const std::string& id) {
    if (id == preferredId_ && autoReturn_ && activeId_ != id) {
        logEvent("auto_return", activeId_ + " -> " + id);
        activeId_ = id;
    } else if (activeId_.empty() &&
               missingPolicy_ == MissingPolicy::FallbackChain) {
        activeId_ = id;
        logEvent("recovered", "active=" + id);
    }
}

Error Engine::validateRoute(const Route& r) const {
    if (r.bus < 0 || r.bus >= (int)buses_.size()) return Error::InvalidBus;
    if (r.mode < RouteMode::Mono || r.mode > RouteMode::Mix)
        return Error::InvalidRoute;
    // Routes persist across devices: validate against the widest
    // known device; process() silences routes beyond the active one.
    int maxCh = 1;
    for (auto& d : devices_) maxCh = std::max(maxCh, d.channels);
    auto chOk = [&](int c) { return c >= 0 && c < std::max(maxCh, 1); };
    if (!chOk(r.chA)) return Error::InvalidChannel;
    if (r.mode != RouteMode::Mono && !chOk(r.chB))
        return Error::InvalidChannel;
    if (!std::isfinite(r.gainDb) || r.gainDb < -60.0 || r.gainDb > 24.0 ||
        !std::isfinite(r.gainDbR) || r.gainDbR < -60.0 || r.gainDbR > 24.0)
        return Error::InvalidGain;
    return Error::Ok;
}
Error Engine::addRoute(const Route& r, int* indexOut) {
    if (routes_.size() >= 32) return fail(Error::InvalidRoute);
    Error e = validateRoute(r);
    if (e != Error::Ok) return fail(e);
    routes_.push_back(r);
    if (indexOut) *indexOut = (int)routes_.size() - 1;
    return fail(Error::Ok);
}
Error Engine::updateRoute(int idx, const Route& r) {
    if (idx < 0 || idx >= (int)routes_.size())
        return fail(Error::InvalidRoute);
    Error e = validateRoute(r);
    if (e != Error::Ok) return fail(e);
    routes_[idx] = r; return fail(Error::Ok);
}
Error Engine::removeRoute(int idx) {
    if (idx < 0 || idx >= (int)routes_.size())
        return fail(Error::InvalidRoute);
    routes_.erase(routes_.begin() + idx); return fail(Error::Ok);
}
void Engine::clearRoutes() { routes_.clear(); }

ProcessResult Engine::process(const float* in, int frames, int channels,
                              int inputRate, std::vector<float>* out) {
    ProcessResult res;
    res.framesIn = frames;
    if (!in || frames <= 0 || channels <= 0 || channels > 64) {
        res.error = fail(Error::InvalidArgument); return res;
    }
    if (inputRate <= 0) { res.error = fail(Error::InvalidRate); return res; }
    const Device* dev = find(activeId_);
    if (activeId_.empty() || !dev) {
        res.error = fail(Error::NoActiveDevice); return res;
    }
    if (!dev->present) {  // SilenceHold: declared silent output
        res.silentHold = true;
        res.framesOut = (int)std::llround(
            (double)frames * sessionRate_ / inputRate);
        if (out) out->assign((size_t)buses_.size() * 2 * res.framesOut, 0.f);
        for (auto& b : buses_) b.peakL = b.peakR = b.rmsL = b.rmsR = 0;
        return res;
    }
    if (channels != dev->channels) {
        res.error = fail(Error::InvalidChannel); return res;
    }
    // Sample-rate handling: reject typed, or declared linear resample.
    std::vector<float> pcm(in, in + (size_t)frames * channels);
    int outFrames = frames;
    if (inputRate != sessionRate_) {
        if (ratePolicy_ == RatePolicy::Reject) {
            res.error = fail(Error::SampleRateMismatch); return res;
        }
        outFrames = std::max(1, (int)std::llround(
            (double)frames * sessionRate_ / inputRate));
        std::vector<float> rs((size_t)outFrames * channels);
        for (int i = 0; i < outFrames; ++i) {
            double pos = (double)i * inputRate / sessionRate_;
            int i0 = std::min(frames - 1, (int)pos);
            int i1 = std::min(frames - 1, i0 + 1);
            double frac = pos - i0;
            for (int c = 0; c < channels; ++c)
                rs[(size_t)i * channels + c] = (float)(
                    pcm[(size_t)i0 * channels + c] * (1 - frac) +
                    pcm[(size_t)i1 * channels + c] * frac);
        }
        pcm.swap(rs);
        res.resampled = true;
    }
    res.framesOut = outFrames;
    std::vector<float> busBuf((size_t)buses_.size() * 2 * outFrames, 0.f);
    bool anySolo = false;
    for (auto& r : routes_) if (r.solo && !r.mute) anySolo = true;
    for (auto& r : routes_) {
        if (r.mute || (anySolo && !r.solo)) continue;
        if (r.chA >= channels ||
            (r.mode != RouteMode::Mono && r.chB >= channels))
            continue;  // route beyond current device: silent, not crash
        double g = dbToLin(r.gainDb), gR = dbToLin(r.gainDbR);
        for (int i = 0; i < outFrames; ++i) {
            double a = pcm[(size_t)i * channels + r.chA];
            double b = r.mode == RouteMode::Mono
                           ? a : pcm[(size_t)i * channels + r.chB];
            double L = 0, R = 0;
            switch (r.mode) {
                case RouteMode::Mono: L = R = a * g; break;
                case RouteMode::Stereo: L = a * g; R = b * g; break;
                case RouteMode::DualMono: L = a * g; R = b * gR; break;
                case RouteMode::Mix: L = R = (a + b) * 0.5 * g; break;
            }
            if (r.swap && (r.mode == RouteMode::Stereo ||
                           r.mode == RouteMode::DualMono))
                std::swap(L, R);
            busBuf[((size_t)r.bus * 2 + 0) * outFrames + i] += (float)L;
            busBuf[((size_t)r.bus * 2 + 1) * outFrames + i] += (float)R;
        }
    }
    for (size_t bi = 0; bi < buses_.size(); ++bi) {
        double pkL = 0, pkR = 0, ssL = 0, ssR = 0;
        for (int i = 0; i < outFrames; ++i) {
            for (int side = 0; side < 2; ++side) {
                float& v = busBuf[(bi * 2 + side) * outFrames + i];
                if (!std::isfinite(v)) v = 0;
                if (v > 1.f || v < -1.f) { ++buses_[bi].clipped; }
                v = std::clamp(v, -1.f, 1.f);
                double av = std::fabs(v);
                if (side == 0) { pkL = std::max(pkL, av); ssL += v * v; }
                else { pkR = std::max(pkR, av); ssR += v * v; }
            }
        }
        buses_[bi].peakL = pkL; buses_[bi].peakR = pkR;
        buses_[bi].rmsL = std::sqrt(ssL / outFrames);
        buses_[bi].rmsR = std::sqrt(ssR / outFrames);
    }
    if (out) *out = busBuf;
    return res;
}

ProcessResult Engine::processDemo(int frames) {
    const Device* dev = find(activeId_);
    int ch = dev ? std::max(dev->channels, 1) : 2;
    std::vector<float> pcm((size_t)frames * ch);
    for (int i = 0; i < frames; ++i)
        for (int c = 0; c < ch; ++c)
            pcm[(size_t)i * ch + c] = (float)(
                (0.8 - 0.07 * c) *
                std::sin(2 * 3.141592653589793 * (110.0 * (c + 1)) * i /
                         sessionRate_));
    return process(pcm.data(), frames, ch, sessionRate_);
}

// --- minimal JSON (own format; strict enough for atomic reject) ---
static bool jsonStr(const std::string& j, const std::string& key,
                    std::string& out) {
    std::string pat = "\"" + key + "\":\"";
    auto p = j.find(pat);
    if (p == std::string::npos) return false;
    p += pat.size();
    out.clear();
    for (; p < j.size() && j[p] != '"'; ++p) {
        if (j[p] == '\\' && p + 1 < j.size()) ++p;
        out += j[p];
    }
    return p < j.size();
}
static bool jsonNum(const std::string& j, const std::string& key,
                    double& out, size_t from = 0) {
    std::string pat = "\"" + key + "\":";
    auto p = j.find(pat, from);
    if (p == std::string::npos) return false;
    try { out = std::stod(j.substr(p + pat.size())); }
    catch (...) { return false; }
    return std::isfinite(out);
}
static bool jsonBool(const std::string& j, const std::string& key,
                     bool& out, size_t from = 0) {
    std::string pat = "\"" + key + "\":";
    auto p = j.find(pat, from);
    if (p == std::string::npos) return false;
    p += pat.size();
    if (j.compare(p, 4, "true") == 0) { out = true; return true; }
    if (j.compare(p, 5, "false") == 0) { out = false; return true; }
    return false;
}

std::string Engine::saveJson() const {
    std::ostringstream o;
    o << "{\"format\":\"lumen-audioroute\",\"version\":1";
    o << ",\"preferred\":\"" << esc(preferredId_) << "\"";
    o << ",\"missingPolicy\":" << (int)missingPolicy_;
    o << ",\"ratePolicy\":" << (int)ratePolicy_;
    o << ",\"autoReturn\":" << (autoReturn_ ? "true" : "false");
    o << ",\"sessionRate\":" << sessionRate_;
    o << ",\"fallback\":[";
    for (size_t i = 0; i < fallback_.size(); ++i)
        o << (i ? "," : "") << "\"" << esc(fallback_[i]) << "\"";
    o << "],\"routes\":[";
    for (size_t i = 0; i < routes_.size(); ++i) {
        auto& r = routes_[i];
        o << (i ? "," : "") << "{\"bus\":" << r.bus
          << ",\"mode\":" << (int)r.mode << ",\"chA\":" << r.chA
          << ",\"chB\":" << r.chB << ",\"swap\":" << (r.swap ? "true" : "false")
          << ",\"gainDb\":" << r.gainDb << ",\"gainDbR\":" << r.gainDbR
          << ",\"mute\":" << (r.mute ? "true" : "false")
          << ",\"solo\":" << (r.solo ? "true" : "false") << "}";
    }
    o << "]}";
    return o.str();
}

Error Engine::loadJson(const std::string& j) {
    std::string fmt, pref;
    double ver = 0, mp = 0, rp = 0, sr = 0;
    bool ar = true;
    if (!jsonStr(j, "format", fmt) || fmt != "lumen-audioroute" ||
        !jsonNum(j, "version", ver) || ver != 1 ||
        !jsonStr(j, "preferred", pref) || !find(pref) ||
        !jsonNum(j, "missingPolicy", mp) || mp < 0 || mp > 2 ||
        !jsonNum(j, "ratePolicy", rp) || rp < 0 || rp > 1 ||
        !jsonNum(j, "sessionRate", sr) || !jsonBool(j, "autoReturn", ar))
        return fail(Error::ParseError);
    // fallback list
    std::vector<std::string> fb;
    auto fp = j.find("\"fallback\":[");
    if (fp == std::string::npos) return fail(Error::ParseError);
    auto fe = j.find(']', fp);
    if (fe == std::string::npos) return fail(Error::ParseError);
    for (size_t p = fp + 12; p < fe;) {
        auto q1 = j.find('"', p);
        if (q1 == std::string::npos || q1 >= fe) break;
        auto q2 = j.find('"', q1 + 1);
        if (q2 == std::string::npos || q2 > fe) return fail(Error::ParseError);
        std::string id = j.substr(q1 + 1, q2 - q1 - 1);
        if (!find(id)) return fail(Error::UnknownDevice);
        fb.push_back(id);
        p = q2 + 1;
    }
    // routes
    std::vector<Route> rs;
    auto rp0 = j.find("\"routes\":[");
    if (rp0 == std::string::npos) return fail(Error::ParseError);
    for (size_t p = rp0; ; ) {
        auto ob = j.find('{', p);
        auto cb = j.find('}', p);
        if (ob == std::string::npos || cb == std::string::npos) break;
        std::string obj = j.substr(ob, cb - ob + 1);
        Route r; double v;
        bool b;
        if (!jsonNum(obj, "bus", v)) return fail(Error::ParseError);
        r.bus = (int)v;
        if (!jsonNum(obj, "mode", v)) return fail(Error::ParseError);
        r.mode = (RouteMode)(int)v;
        if (!jsonNum(obj, "chA", v)) return fail(Error::ParseError);
        r.chA = (int)v;
        if (!jsonNum(obj, "chB", v)) return fail(Error::ParseError);
        r.chB = (int)v;
        if (!jsonBool(obj, "swap", b)) return fail(Error::ParseError);
        r.swap = b;
        if (!jsonNum(obj, "gainDb", r.gainDb)) return fail(Error::ParseError);
        if (!jsonNum(obj, "gainDbR", r.gainDbR)) r.gainDbR = 0;
        if (!jsonBool(obj, "mute", b)) return fail(Error::ParseError);
        r.mute = b;
        if (!jsonBool(obj, "solo", b)) return fail(Error::ParseError);
        r.solo = b;
        if (validateRoute(r) != Error::Ok) return fail(Error::ParseError);
        rs.push_back(r);
        p = cb + 1;
        if (rs.size() > 32) return fail(Error::ParseError);
    }
    // session rate validity (atomic: check before commit)
    int sri = (int)sr;
    if (sri != 22050 && sri != 44100 && sri != 48000 && sri != 88200 &&
        sri != 96000 && sri != 192000)
        return fail(Error::ParseError);
    preferredId_ = pref;
    const Device* pd = find(pref);
    activeId_ = (pd && pd->present && !pd->probeRequired) ? pref : activeId_;
    fallback_ = fb;
    missingPolicy_ = (MissingPolicy)(int)mp;
    ratePolicy_ = (RatePolicy)(int)rp;
    autoReturn_ = ar; sessionRate_ = sri; routes_ = rs;
    logEvent("load", "routes=" + std::to_string(rs.size()));
    return fail(Error::Ok);
}

std::string Engine::stateJson() const {
    std::ostringstream o;
    o << "{\"systemDeviceCount\":" << systemDeviceCount()
      << ",\"enumerationNote\":\"" << esc(enumNote_) << "\""
      << ",\"active\":\"" << esc(activeId_) << "\""
      << ",\"preferred\":\"" << esc(preferredId_) << "\""
      << ",\"missingPolicy\":" << (int)missingPolicy_
      << ",\"ratePolicy\":" << (int)ratePolicy_
      << ",\"autoReturn\":" << (autoReturn_ ? "true" : "false")
      << ",\"sessionRate\":" << sessionRate_
      << ",\"lastError\":\"" << errorName(lastError_) << "\""
      << ",\"fallback\":[";
    for (size_t i = 0; i < fallback_.size(); ++i)
        o << (i ? "," : "") << "\"" << esc(fallback_[i]) << "\"";
    o << "],\"devices\":[";
    for (size_t i = 0; i < devices_.size(); ++i) {
        auto& d = devices_[i];
        o << (i ? "," : "") << "{\"id\":\"" << esc(d.id)
          << "\",\"name\":\"" << esc(d.name)
          << "\",\"kind\":" << (int)d.kind
          << ",\"kindName\":\""
          << (d.kind == DeviceKind::System ? "SYSTEM"
              : d.kind == DeviceKind::Sim ? "SIM" : "FILE")
          << "\",\"channels\":" << d.channels
          << ",\"present\":" << (d.present ? "true" : "false")
          << ",\"probeRequired\":" << (d.probeRequired ? "true" : "false")
          << ",\"rates\":[";
        for (size_t k = 0; k < d.sampleRates.size(); ++k)
            o << (k ? "," : "") << d.sampleRates[k];
        o << "]}";
    }
    o << "],\"buses\":[";
    for (size_t i = 0; i < buses_.size(); ++i) {
        auto& b = buses_[i];
        o << (i ? "," : "") << "{\"name\":\"" << esc(b.name)
          << "\",\"peakL\":" << b.peakL << ",\"peakR\":" << b.peakR
          << ",\"rmsL\":" << b.rmsL << ",\"rmsR\":" << b.rmsR
          << ",\"clipped\":" << b.clipped << "}";
    }
    o << "],\"routes\":[";
    for (size_t i = 0; i < routes_.size(); ++i) {
        auto& r = routes_[i];
        o << (i ? "," : "") << "{\"bus\":" << r.bus
          << ",\"mode\":" << (int)r.mode << ",\"chA\":" << r.chA
          << ",\"chB\":" << r.chB << ",\"swap\":" << (r.swap ? "true" : "false")
          << ",\"gainDb\":" << r.gainDb << ",\"gainDbR\":" << r.gainDbR
          << ",\"mute\":" << (r.mute ? "true" : "false")
          << ",\"solo\":" << (r.solo ? "true" : "false") << "}";
    }
    o << "],\"events\":[";
    size_t start = events_.size() > 8 ? events_.size() - 8 : 0;
    for (size_t i = start; i < events_.size(); ++i)
        o << (i > start ? "," : "") << "{\"seq\":" << events_[i].seq
          << ",\"type\":\"" << esc(events_[i].type)
          << "\",\"detail\":\"" << esc(events_[i].detail) << "\"}";
    o << "]}";
    return o.str();
}

}  // namespace lumen::audioroute

using namespace lumen::audioroute;
static int writeBuf(const std::string& s, char* buf, int cap) {
    if (!buf || cap <= 0) return -1;
    if ((int)s.size() + 1 > cap) return -(int)s.size() - 1;
    std::memcpy(buf, s.c_str(), s.size() + 1);
    return (int)s.size();
}
extern "C" {
void* lumen_audioroute_create() { return new Engine(); }
void lumen_audioroute_destroy(void* e) { delete (Engine*)e; }
const char* lumen_audioroute_last_error(void* e) {
    return e ? errorName(((Engine*)e)->lastError()) : "no_engine";
}
int lumen_audioroute_state_json(void* e, char* buf, int cap) {
    return e ? writeBuf(((Engine*)e)->stateJson(), buf, cap) : -1;
}
int lumen_audioroute_select(void* e, const char* id) {
    return (e && id) ? (int)((Engine*)e)->selectDevice(id) : -1;
}
int lumen_audioroute_set_present(void* e, const char* id, int present) {
    return (e && id)
        ? (int)((Engine*)e)->setSimulatedPresent(id, present != 0) : -1;
}
int lumen_audioroute_set_policy(void* e, int mp, int rp, int ar) {
    if (!e) return -1;
    auto* eng = (Engine*)e;
    Error a = eng->setMissingPolicy((MissingPolicy)mp);
    if (a != Error::Ok) return (int)a;
    Error b = eng->setRatePolicy((RatePolicy)rp);
    if (b != Error::Ok) return (int)b;
    eng->setAutoReturn(ar != 0);
    return 0;
}
int lumen_audioroute_set_route(void* e, int idx, int bus, int mode,
                               int chA, int chB, int swap, double gainDb,
                               int mute, int solo) {
    if (!e) return -1;
    auto* eng = (Engine*)e;
    Route r = (idx >= 0 && idx < (int)eng->routes().size())
                  ? eng->routes()[idx] : Route{};
    r.bus = bus; r.mode = (RouteMode)mode; r.chA = chA; r.chB = chB;
    r.swap = swap != 0; r.gainDb = gainDb;
    r.mute = mute != 0; r.solo = solo != 0;
    return (int)eng->updateRoute(idx, r);
}
int lumen_audioroute_add_route(void* e, int bus, int mode, int chA,
                               int chB, double gainDb) {
    if (!e) return -1;
    Route r; r.bus = bus; r.mode = (RouteMode)mode;
    r.chA = chA; r.chB = chB; r.gainDb = gainDb;
    int idx = -1;
    Error err = ((Engine*)e)->addRoute(r, &idx);
    return err == Error::Ok ? idx : -(int)err - 100;
}
int lumen_audioroute_process_demo(void* e, int frames) {
    return e ? (int)((Engine*)e)->processDemo(frames).error : -1;
}
int lumen_audioroute_save_json(void* e, char* buf, int cap) {
    return e ? writeBuf(((Engine*)e)->saveJson(), buf, cap) : -1;
}
int lumen_audioroute_load_json(void* e, const char* json) {
    return (e && json) ? (int)((Engine*)e)->loadJson(json) : -1;
}
}

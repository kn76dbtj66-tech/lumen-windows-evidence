// S21.02 device selection & input channel routing (audioroute).
// Honest scope: enumerates REAL system audio devices by reading
// /proc/asound + /dev/snd + /sys/class/sound (no ALSA lib linked, no
// device opened, no capture started). In the dev VM none exist and
// that is reported as-is. Routing runs on labelled SIM/FILE devices
// and synthetic PCM only. No audio output, no DMX/network output
// (TX/RDM/laser BLOCKED). Foundations slice; Director untouched.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace lumen::audioroute {

enum class Error : int {
    Ok = 0, UnknownDevice, DeviceAbsent, DeviceNotProbed,
    InvalidChannel, InvalidBus, InvalidRoute, InvalidGain,
    InvalidRate, SampleRateMismatch, InvalidPolicy, ParseError,
    NoActiveDevice, BufferTooSmall, InvalidArgument
};
const char* errorName(Error e);

enum class DeviceKind : int { System = 0, Sim = 1, File = 2 };
enum class RouteMode : int { Mono = 0, Stereo = 1, DualMono = 2, Mix = 3 };
enum class MissingPolicy : int { FallbackChain = 0, SilenceHold = 1, Reject = 2 };
enum class RatePolicy : int { ResampleLinear = 0, Reject = 1 };

struct Device {
    std::string id, name;
    DeviceKind kind = DeviceKind::Sim;
    int channels = 0;                    // 0 = unknown (system, unprobed)
    std::vector<int> sampleRates;        // empty = unknown
    bool present = false;
    bool probeRequired = false;          // system dev: caps not queried
};

struct Bus { std::string name; double peakL = 0, peakR = 0, rmsL = 0, rmsR = 0;
             long clipped = 0; };

struct Route {
    int bus = 0;
    RouteMode mode = RouteMode::Stereo;
    int chA = 0, chB = 1;                // input channel picks
    bool swap = false;                   // exchange L/R (stereo/dual)
    double gainDb = 0.0, gainDbR = 0.0;  // gainDbR used by DualMono R
    bool mute = false, solo = false;
};

struct Event { long seq = 0; std::string type, detail; };

struct ProcessResult {
    Error error = Error::Ok;
    int framesIn = 0, framesOut = 0;     // out at session rate
    bool resampled = false, silentHold = false;
};

class Engine {
public:
    Engine();                            // enumerates system + SIM/FILE
    // --- enumeration reality ---
    const std::vector<Device>& devices() const { return devices_; }
    int systemDeviceCount() const;
    const std::string& enumerationNote() const { return enumNote_; }
    void refreshEnumeration();           // re-read /proc/asound etc.
    const Device* find(const std::string& id) const;
    // --- selection / hot-swap ---
    Error selectDevice(const std::string& id);       // sets preferred+active
    Error setFallbackChain(std::vector<std::string> ids);
    Error setMissingPolicy(MissingPolicy p);
    Error setAutoReturn(bool on);
    // Simulated hot-swap for SIM/FILE; for system devices presence is
    // owned by refreshEnumeration() and this returns InvalidArgument.
    Error setSimulatedPresent(const std::string& id, bool present);
    const std::string& activeId() const { return activeId_; }
    const std::string& preferredId() const { return preferredId_; }
    const std::vector<std::string>& fallbackChain() const { return fallback_; }
    MissingPolicy missingPolicy() const { return missingPolicy_; }
    bool autoReturn() const { return autoReturn_; }
    const std::vector<Event>& events() const { return events_; }
    // --- sample rate ---
    Error setSessionRate(int hz);
    Error setRatePolicy(RatePolicy p);
    int sessionRate() const { return sessionRate_; }
    RatePolicy ratePolicy() const { return ratePolicy_; }
    // --- routing matrix ---
    const std::vector<Bus>& buses() const { return buses_; }
    const std::vector<Route>& routes() const { return routes_; }
    Error addRoute(const Route& r, int* indexOut = nullptr);
    Error updateRoute(int idx, const Route& r);
    Error removeRoute(int idx);
    void clearRoutes();
    // Route interleaved PCM from the active device into buses.
    // out (optional): buses*2*framesOut interleaved per bus.
    ProcessResult process(const float* interleaved, int frames,
                          int channels, int inputRate,
                          std::vector<float>* out = nullptr);
    // Deterministic synthetic PCM (distinct level per channel) through
    // the same routing path; labelled SIM, never a real device.
    ProcessResult processDemo(int frames = 480);
    // --- persistence (JSON, atomic reject on parse/validation) ---
    std::string saveJson() const;
    Error loadJson(const std::string& json);
    std::string stateJson() const;       // UI/bridge snapshot
    Error lastError() const { return lastError_; }
private:
    Error fail(Error e) { lastError_ = e; return e; }
    void logEvent(const std::string& type, const std::string& detail);
    Error validateRoute(const Route& r) const;
    void onActiveLost(const std::string& lostId);
    void onDeviceArrived(const std::string& id);
    std::vector<Device> devices_;
    std::string enumNote_, activeId_, preferredId_;
    std::vector<std::string> fallback_;
    MissingPolicy missingPolicy_ = MissingPolicy::FallbackChain;
    RatePolicy ratePolicy_ = RatePolicy::ResampleLinear;
    bool autoReturn_ = true;
    int sessionRate_ = 48000;
    std::vector<Bus> buses_;
    std::vector<Route> routes_;
    std::vector<Event> events_;
    long eventSeq_ = 0;
    Error lastError_ = Error::Ok;
};

}  // namespace lumen::audioroute

extern "C" {
void* lumen_audioroute_create();
void lumen_audioroute_destroy(void* eng);
const char* lumen_audioroute_last_error(void* eng);
int lumen_audioroute_state_json(void* eng, char* buf, int cap);
int lumen_audioroute_select(void* eng, const char* deviceId);
int lumen_audioroute_set_present(void* eng, const char* deviceId, int present);
int lumen_audioroute_set_policy(void* eng, int missingPolicy, int ratePolicy,
                                int autoReturn);
int lumen_audioroute_set_route(void* eng, int idx, int bus, int mode,
                               int chA, int chB, int swap, double gainDb,
                               int mute, int solo);
int lumen_audioroute_add_route(void* eng, int bus, int mode, int chA,
                               int chB, double gainDb);
int lumen_audioroute_process_demo(void* eng, int frames);
int lumen_audioroute_save_json(void* eng, char* buf, int cap);
int lumen_audioroute_load_json(void* eng, const char* json);
}

#pragma once
// LUMEN media5 — media-server DMX control personality (decode/encode model).
// Caller supplies universe bytes; nothing here opens a DMX interface,
// transmits Art-Net/sACN or drives physical output (demo/virtual only).
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media5 {

enum class ParamKind {
    Master, Blackout, Strobe, Opacity, ClipBank, ClipIndex, PlayMode,
    Speed, Position, Transition, Red, Green, Blue, ScaleX, ScaleY,
    PosX, PosY, Rotation, Effect, EffectParam1, EffectParam2, Freeze, LoopMode
};
std::string toString(ParamKind k);
std::optional<ParamKind> paramKindFromString(const std::string& s);
bool isDiscrete(ParamKind k);   // snap, never fade (clip select, modes...)
bool isBipolar(ParamKind k);    // centre = neutral (pos/rotation)

struct ParamDef {
    std::string name;
    ParamKind kind = ParamKind::Opacity;
    int channel = 1;        // 1-based offset inside the personality footprint
    int bits = 8;           // 8 or 16 (coarse at channel, fine at channel+1)
    double minValue = 0, maxValue = 1, defaultValue = 0;
    [[nodiscard]] int width() const { return bits == 16 ? 2 : 1; }
    [[nodiscard]] int lastChannel() const { return channel + width() - 1; }
};

struct Personality {
    std::string name;
    std::vector<ParamDef> params;
    [[nodiscard]] int footprint() const;
    [[nodiscard]] const ParamDef* find(ParamKind k) const;
    // Empty = valid. Checks overlaps (incl. 16-bit fine), duplicate kinds,
    // channel range, bits, min<max, default in range, empty name/params.
    [[nodiscard]] std::vector<std::string> validate() const;
    [[nodiscard]] bool fitsAt(int baseAddress) const;  // 1..512, no wrap
};
// Built-in personalities: "compact" (8ch), "standard" (20ch), "extended".
Personality compactPersonality();
Personality standardPersonality();
Personality extendedPersonality();
std::vector<Personality> builtinPersonalities();
std::optional<Personality> personalityByName(const std::string& name);

// Speed is special: DMX norm 0..0.45 = reverse -4x..0, 0.45..0.55 = still
// (deadband so a centred fader holds), 0.55..1 = forward 0..4x.
double speedFromNorm(double norm01);
double normFromSpeed(double speed);  // inverse (still -> 0.5)

struct LayerState {
    double master = 1, opacity = 1, strobeHz = 0, speed = 1, position01 = 0;
    double transitionSec = 0, red = 1, green = 1, blue = 1;
    double scaleX = 1, scaleY = 1, posX = 0, posY = 0, rotationDeg = 0;
    double effectParam1 = 0, effectParam2 = 0;
    int clipBank = 0, clipIndex = 0, playMode = 0, loopMode = 0, effect = 0;
    bool blackout = false, freeze = false;
    bool operator==(const LayerState&) const = default;
    // Effective output level after master/blackout (0 when blacked out).
    [[nodiscard]] double effectiveOpacity() const;
};

struct DecodeResult {
    bool ok = false;
    LayerState state;
    std::vector<std::string> errors;
};
// universe: up to 512 bytes (shorter is zero-padded logically, but a base
// address whose footprint runs past the supplied bytes is an error).
DecodeResult decodeDmx(const Personality& p, const std::vector<std::uint8_t>& universe,
                       int baseAddress);
// Writes state into a 512-byte universe image at baseAddress. False (and
// universe untouched) when the personality does not fit / is invalid.
bool encodeDmx(const Personality& p, const LayerState& s, int baseAddress,
               std::vector<std::uint8_t>& universe);

// Fade continuous params toward target at ratePerSec (full-scale/sec);
// discrete params and blackout/freeze snap. dt<=0 snaps discrete only.
LayerState smoothToward(const LayerState& current, const LayerState& target,
                        double dtSec, double ratePerSec);
// Names of params whose value differs beyond epsilon (discrete: any diff).
std::vector<std::string> changedParams(const LayerState& a, const LayerState& b,
                                       double epsilon = 1e-6);

struct DmxEvent { std::string kind; int value = 0; };  // clip/mode/blackout edges
// Stateful controller: decode + smoothing + edge events + change list.
class DmxController {
public:
    DmxController(Personality p, int baseAddress = 1);
    [[nodiscard]] const Personality& personality() const { return p_; }
    [[nodiscard]] int baseAddress() const { return base_; }
    [[nodiscard]] const LayerState& state() const { return state_; }
    [[nodiscard]] const LayerState& target() const { return target_; }
    void setFadeRate(double ratePerSec);  // <=0 = snap everything
    // Returns edge events fired by this frame. Invalid frames keep state.
    std::vector<DmxEvent> tick(const std::vector<std::uint8_t>& universe, double dtSec);
    [[nodiscard]] std::vector<std::string> lastChanged() const { return changed_; }
    [[nodiscard]] std::string lastError() const { return error_; }
    void reset();
private:
    Personality p_; int base_; double rate_ = 4.0;
    LayerState state_, target_;
    std::vector<std::string> changed_;
    std::string error_;
    bool haveTarget_ = false;
};

// Text form: "personality <name>" then "param <kind> <ch> <bits> <min> <max> <def>".
std::string serializePersonality(const Personality& p);
std::optional<Personality> parsePersonality(const std::string& text);

// Suggest-only AI hook (pure function; caller previews before applying).
struct PersonalitySuggestion {
    Personality personality; int layersPerUniverse = 0;
    std::string rationale; double confidence = 0;
};
PersonalitySuggestion suggestPersonality(int layerCount, bool needsEffects,
                                         bool needsColour);

} // namespace lumen::media5

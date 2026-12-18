#pragma once
// LUMEN media6 — dynamic text depth for the virtual media server:
// proportional metrics + wrapping/layout, a tiny 3x5 bitmap renderer into
// virtual frames, {placeholder} templates (clock/countdown/data), ticker
// (marquee) and lower-third animation models, and SRT/WebVTT captions
// with reading-speed validation. Rendering targets caller-owned virtual
// frames only; no display/projector/LED output.
#include "lumen/ledvideo/frame.hpp"
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace lumen::media6 {

enum class TextAlign { Left, Center, Right };
std::string toString(TextAlign a);
std::optional<TextAlign> textAlignFromString(const std::string& s);

struct TextStyle {
    double fontSizePx = 32;      // glyph cap height reference
    double letterSpacingPx = 0;
    double lineHeight = 1.2;     // x fontSizePx
    TextAlign align = TextAlign::Left;
    ledvideo::Pixel color{255, 255, 255, 255};
    ledvideo::Pixel background{0, 0, 0, 0};  // alpha 0 = transparent
    double paddingPx = 0;
    bool uppercase = false;
    [[nodiscard]] std::vector<std::string> validate() const;
};

// Proportional width model (fractions of fontSizePx per character class).
double charWidthPx(char c, double fontSizePx);
double measureText(const std::string& text, const TextStyle& s);  // widest line
// Greedy word wrap; explicit \n kept, over-long words hard-broken.
std::vector<std::string> wrapText(const std::string& text, double maxWidthPx,
                                  const TextStyle& s);

struct TextLine { std::string text; double x = 0, y = 0, width = 0; };
struct TextLayout {
    std::vector<TextLine> lines;
    double width = 0, height = 0;
    bool overflow = false;  // needed more height than the box
};
TextLayout layoutText(const std::string& text, double boxWidthPx, double boxHeightPx,
                      const TextStyle& s);
// Draw into a virtual frame inside box (clipped). Returns pixels written.
std::size_t renderText(ledvideo::Frame& f, const std::string& text,
                       ledvideo::RectI box, const TextStyle& s);

// ---- templates ---------------------------------------------------------------
struct TemplateResult {
    std::string text;
    std::vector<std::string> missing;  // placeholders with no value
    bool ok = true;
};
// {name} substitution; {{ and }} escape literal braces. Missing values
// are left as {name} (and reported) unless keepMissing=false -> empty.
TemplateResult renderTemplate(const std::string& tpl,
                              const std::map<std::string, std::string>& values,
                              bool keepMissing = true);
std::vector<std::string> templatePlaceholders(const std::string& tpl);
std::string formatClock(double secondsOfDay, bool hour24 = true, bool showSeconds = false);
std::string formatCountdown(double secondsLeft, bool showHours = false);  // -MM:SS overtime
std::string formatDuration(double seconds);  // 1:02:03 / 2:03

// ---- ticker / lower third ------------------------------------------------------
struct Ticker {
    std::string text;
    TextStyle style;
    double viewportWidthPx = 1920;
    double speedPxPerSec = 120;   // >0 scrolls left, <0 right
    double gapPx = 120;           // blank between repetitions
    [[nodiscard]] double textWidthPx() const;
    [[nodiscard]] double cycleWidthPx() const;    // text + gap
    [[nodiscard]] double cycleDurationSec() const;  // inf when speed 0
    // X positions of every copy intersecting the viewport at time t
    // (deterministic; t may be any finite value, wraps by cycle).
    [[nodiscard]] std::vector<double> copyOffsetsAt(double tSec) const;
    [[nodiscard]] std::vector<std::string> validate() const;
};

enum class LowerThirdPhase { Hidden, AnimatingIn, Holding, AnimatingOut };
std::string toString(LowerThirdPhase p);
struct LowerThirdState {
    LowerThirdPhase phase = LowerThirdPhase::Hidden;
    double progress01 = 0;    // eased visibility 0..1
    double xOffset01 = -1;    // -1 = fully off left, 0 = in place
    double opacity01 = 0;
};
struct LowerThird {
    double inSec = 0.6, holdSec = 4.0, outSec = 0.5;
    [[nodiscard]] double totalSec() const { return inSec + holdSec + outSec; }
    [[nodiscard]] LowerThirdState stateAt(double tSec) const;
    [[nodiscard]] std::vector<std::string> validate() const;
};

// ---- captions ------------------------------------------------------------------
struct CaptionCue {
    double startSec = 0, endSec = 0;
    std::string text;
    std::string speaker;  // WebVTT <v Name> / SRT "NAME:" kept verbatim-ish
    bool operator==(const CaptionCue&) const = default;
    [[nodiscard]] double durationSec() const { return endSec - startSec; }
    [[nodiscard]] double charsPerSecond() const;
};
std::optional<std::vector<CaptionCue>> parseSrt(const std::string& text);
std::optional<std::vector<CaptionCue>> parseVtt(const std::string& text);
std::string serializeSrt(const std::vector<CaptionCue>& cues);
std::string serializeVtt(const std::vector<CaptionCue>& cues);
std::vector<CaptionCue> activeCues(const std::vector<CaptionCue>& cues, double tSec);
struct CaptionIssue { int cueIndex = -1; std::string code, message; };
// Overlaps, non-positive durations, out-of-order starts, reading speed
// above maxCps (default 20 chars/s, common broadcast guidance).
std::vector<CaptionIssue> validateCues(const std::vector<CaptionCue>& cues,
                                       double maxCps = 20.0);
std::vector<CaptionCue> shiftCues(std::vector<CaptionCue> cues, double offsetSec);
std::vector<CaptionCue> scaleCues(std::vector<CaptionCue> cues, double factor,
                                  double anchorSec = 0);

} // namespace lumen::media6

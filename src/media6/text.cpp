#include "lumen/media6/text.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <sstream>

namespace lumen::media6 {
namespace {
double clampd(double v, double lo, double hi) { return std::clamp(v, lo, hi); }
std::string upper(std::string s) {
    for (auto& c : s) c = char(std::toupper((unsigned char)c));
    return s;
}
std::string trim(const std::string& s) {
    auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return "";
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}
// 3x5 glyphs, rows top..bottom, '#' = lit. Lowercase maps to uppercase.
const std::map<char, std::array<const char*, 5>>& font() {
    static const std::map<char, std::array<const char*, 5>> f = {
        {'A', {".#.", "#.#", "###", "#.#", "#.#"}},
        {'B', {"##.", "#.#", "##.", "#.#", "##."}},
        {'C', {".##", "#..", "#..", "#..", ".##"}},
        {'D', {"##.", "#.#", "#.#", "#.#", "##."}},
        {'E', {"###", "#..", "##.", "#..", "###"}},
        {'F', {"###", "#..", "##.", "#..", "#.."}},
        {'G', {".##", "#..", "#.#", "#.#", ".#."}},
        {'H', {"#.#", "#.#", "###", "#.#", "#.#"}},
        {'I', {"###", ".#.", ".#.", ".#.", "###"}},
        {'J', {"..#", "..#", "..#", "#.#", ".#."}},
        {'K', {"#.#", "#.#", "##.", "#.#", "#.#"}},
        {'L', {"#..", "#..", "#..", "#..", "###"}},
        {'M', {"#.#", "###", "###", "#.#", "#.#"}},
        {'N', {"#.#", "##.#", "#.##", "#.#", "#.#"}},  // 4-wide rows clipped to 3
        {'O', {".#.", "#.#", "#.#", "#.#", ".#."}},
        {'P', {"##.", "#.#", "##.", "#..", "#.."}},
        {'Q', {".#.", "#.#", "#.#", "##.", ".##"}},
        {'R', {"##.", "#.#", "##.", "#.#", "#.#"}},
        {'S', {".##", "#..", ".#.", "..#", "##."}},
        {'T', {"###", ".#.", ".#.", ".#.", ".#."}},
        {'U', {"#.#", "#.#", "#.#", "#.#", "###"}},
        {'V', {"#.#", "#.#", "#.#", "#.#", ".#."}},
        {'W', {"#.#", "#.#", "###", "###", "#.#"}},
        {'X', {"#.#", "#.#", ".#.", "#.#", "#.#"}},
        {'Y', {"#.#", "#.#", ".#.", ".#.", ".#."}},
        {'Z', {"###", "..#", ".#.", "#..", "###"}},
        {'0', {"###", "#.#", "#.#", "#.#", "###"}},
        {'1', {".#.", "##.", ".#.", ".#.", "###"}},
        {'2', {"##.", "..#", ".#.", "#..", "###"}},
        {'3', {"##.", "..#", ".#.", "..#", "##."}},
        {'4', {"#.#", "#.#", "###", "..#", "..#"}},
        {'5', {"###", "#..", "##.", "..#", "##."}},
        {'6', {".##", "#..", "##.", "#.#", ".#."}},
        {'7', {"###", "..#", ".#.", ".#.", ".#."}},
        {'8', {".#.", "#.#", ".#.", "#.#", ".#."}},
        {'9', {".#.", "#.#", ".##", "..#", "##."}},
        {' ', {"...", "...", "...", "...", "..."}},
        {'.', {"...", "...", "...", "...", ".#."}},
        {',', {"...", "...", "...", ".#.", "#.."}},
        {':', {"...", ".#.", "...", ".#.", "..."}},
        {';', {"...", ".#.", "...", ".#.", "#.."}},
        {'!', {".#.", ".#.", ".#.", "...", ".#."}},
        {'?', {"##.", "..#", ".#.", "...", ".#."}},
        {'-', {"...", "...", "###", "...", "..."}},
        {'+', {"...", ".#.", "###", ".#.", "..."}},
        {'/', {"..#", "..#", ".#.", "#..", "#.."}},
        {'(', {"..#", ".#.", ".#.", ".#.", "..#"}},
        {')', {"#..", ".#.", ".#.", ".#.", "#.."}},
        {'\'', {".#.", ".#.", "...", "...", "..."}},
        {'"', {"#.#", "#.#", "...", "...", "..."}},
        {'%', {"#.#", "..#", ".#.", "#..", "#.#"}},
        {'#', {"#.#", "###", "#.#", "###", "#.#"}},
        {'@', {".#.", "#.#", "#.#", "#..", ".##"}},
        {'&', {".#.", "#.#", ".#.", "#.#", ".##"}},
        {'*', {"...", "#.#", ".#.", "#.#", "..."}},
        {'=', {"...", "###", "...", "###", "..."}},
        {'<', {"..#", ".#.", "#..", ".#.", "..#"}},
        {'>', {"#..", ".#.", "..#", ".#.", "#.."}},
        {'_', {"...", "...", "...", "...", "###"}},
    };
    return f;
}
} // namespace

std::string toString(TextAlign a) {
    switch (a) {
        case TextAlign::Left: return "left";
        case TextAlign::Center: return "center";
        case TextAlign::Right: return "right";
    }
    return "left";
}
std::optional<TextAlign> textAlignFromString(const std::string& s) {
    if (s == "left") return TextAlign::Left;
    if (s == "center") return TextAlign::Center;
    if (s == "right") return TextAlign::Right;
    return std::nullopt;
}
std::vector<std::string> TextStyle::validate() const {
    std::vector<std::string> e;
    if (fontSizePx <= 0 || fontSizePx > 2000) e.push_back("fontSizePx out of range");
    if (lineHeight <= 0 || lineHeight > 4) e.push_back("lineHeight out of range");
    if (paddingPx < 0) e.push_back("paddingPx negative");
    return e;
}
double charWidthPx(char c, double fontSizePx) {
    double f;
    if (c == ' ') f = 0.38;
    else if (std::string("ilj.,:;!|'").find(c) != std::string::npos) f = 0.34;
    else if (std::string("mwMW@%").find(c) != std::string::npos) f = 0.95;
    else if (std::isupper((unsigned char)c) || std::isdigit((unsigned char)c)) f = 0.68;
    else f = 0.56;
    return f * fontSizePx;
}
double measureText(const std::string& text, const TextStyle& s) {
    double best = 0, cur = 0;
    std::size_t n = 0;
    for (char c : text) {
        if (c == '\n') { best = std::max(best, cur); cur = 0; n = 0; continue; }
        cur += charWidthPx(c, s.fontSizePx) + (n ? s.letterSpacingPx : 0);
        ++n;
    }
    return std::max(best, cur);
}
std::vector<std::string> wrapText(const std::string& text, double maxWidthPx,
                                  const TextStyle& s) {
    std::vector<std::string> out;
    if (maxWidthPx <= 0) return out;
    std::istringstream paras(text);
    std::string para;
    bool any = false;
    while (std::getline(paras, para)) {
        any = true;
        std::istringstream ws(para);
        std::string word, line;
        auto flush = [&] { if (!line.empty()) { out.push_back(line); line.clear(); } };
        while (ws >> word) {
            // Hard-break words wider than the box.
            while (measureText(word, s) > maxWidthPx && word.size() > 1) {
                flush();
                std::size_t k = 1;
                while (k < word.size() &&
                       measureText(word.substr(0, k + 1), s) <= maxWidthPx)
                    ++k;
                out.push_back(word.substr(0, k));
                word = word.substr(k);
            }
            std::string cand = line.empty() ? word : line + " " + word;
            if (measureText(cand, s) <= maxWidthPx || line.empty()) line = cand;
            else { flush(); line = word; }
        }
        flush();
        if (para.empty()) out.push_back("");
    }
    if (!any) out.push_back("");
    if (out.empty()) out.push_back("");
    return out;
}
TextLayout layoutText(const std::string& text, double boxWidthPx, double boxHeightPx,
                      const TextStyle& s) {
    TextLayout lay;
    double innerW = std::max(0.0, boxWidthPx - 2 * s.paddingPx);
    std::string t = s.uppercase ? upper(text) : text;
    auto lines = wrapText(t, innerW, s);
    double lh = s.fontSizePx * s.lineHeight;
    double y = s.paddingPx;
    for (auto& ln : lines) {
        double w = measureText(ln, s);
        double x = s.paddingPx;
        if (s.align == TextAlign::Center) x += std::max(0.0, (innerW - w) / 2);
        if (s.align == TextAlign::Right) x += std::max(0.0, innerW - w);
        lay.lines.push_back({ln, x, y, w});
        lay.width = std::max(lay.width, w + 2 * s.paddingPx);
        y += lh;
    }
    lay.height = lines.empty() ? 0 : (y - lh) + s.fontSizePx + 2 * s.paddingPx;
    lay.overflow = boxHeightPx > 0 && lay.height > boxHeightPx + 1e-9;
    return lay;
}
std::size_t renderText(ledvideo::Frame& f, const std::string& text,
                       ledvideo::RectI box, const TextStyle& s) {
    if (!f.valid() || box.w <= 0 || box.h <= 0) return 0;
    std::size_t written = 0;
    if (s.background.a > 0) {
        for (int y = box.y; y < box.y + box.h; ++y)
            for (int x = box.x; x < box.x + box.w; ++x)
                if (f.set(x, y, s.background)) ++written;
    }
    auto lay = layoutText(text, box.w, box.h, s);
    int scale = std::max(1, int(std::lround(s.fontSizePx / 5.0)));
    for (auto& ln : lay.lines) {
        double cx = box.x + ln.x;
        int top = box.y + int(std::lround(ln.y));
        for (char ch : ln.text) {
            char key = char(std::toupper((unsigned char)ch));
            auto it = font().find(key);
            if (it != font().end() && ch != ' ') {
                for (int row = 0; row < 5; ++row)
                    for (int col = 0; col < 3; ++col) {
                        const char* r = it->second[row];
                        if (r[col] != '#') continue;
                        for (int dy = 0; dy < scale; ++dy)
                            for (int dx = 0; dx < scale; ++dx) {
                                int px = int(std::lround(cx)) + col * scale + dx;
                                int py = top + row * scale + dy;
                                if (px >= box.x && px < box.x + box.w &&
                                    py >= box.y && py < box.y + box.h &&
                                    f.set(px, py, s.color))
                                    ++written;
                            }
                    }
            }
            cx += charWidthPx(ch, s.fontSizePx) + s.letterSpacingPx;
        }
    }
    return written;
}

// ---- templates ---------------------------------------------------------------
std::vector<std::string> templatePlaceholders(const std::string& tpl) {
    std::vector<std::string> out;
    for (std::size_t i = 0; i < tpl.size();) {
        if (tpl.compare(i, 2, "{{") == 0 || tpl.compare(i, 2, "}}") == 0) { i += 2; continue; }
        if (tpl[i] == '{') {
            auto j = tpl.find('}', i);
            if (j == std::string::npos) break;
            std::string name = trim(tpl.substr(i + 1, j - i - 1));
            if (!name.empty() &&
                std::find(out.begin(), out.end(), name) == out.end())
                out.push_back(name);
            i = j + 1;
        } else ++i;
    }
    return out;
}
TemplateResult renderTemplate(const std::string& tpl,
                              const std::map<std::string, std::string>& values,
                              bool keepMissing) {
    TemplateResult r;
    for (std::size_t i = 0; i < tpl.size();) {
        if (tpl.compare(i, 2, "{{") == 0) { r.text += '{'; i += 2; continue; }
        if (tpl.compare(i, 2, "}}") == 0) { r.text += '}'; i += 2; continue; }
        if (tpl[i] == '{') {
            auto j = tpl.find('}', i);
            if (j == std::string::npos) { r.ok = false; r.text += tpl.substr(i); break; }
            std::string name = trim(tpl.substr(i + 1, j - i - 1));
            auto it = values.find(name);
            if (it != values.end()) r.text += it->second;
            else {
                if (std::find(r.missing.begin(), r.missing.end(), name) == r.missing.end())
                    r.missing.push_back(name);
                if (keepMissing) r.text += "{" + name + "}";
            }
            i = j + 1;
        } else r.text += tpl[i++];
    }
    if (!r.missing.empty()) r.ok = false;
    return r;
}
std::string formatClock(double secondsOfDay, bool hour24, bool showSeconds) {
    long long total = (long long)std::floor(secondsOfDay);
    total = ((total % 86400) + 86400) % 86400;
    int h = int(total / 3600), m = int(total % 3600 / 60), sec = int(total % 60);
    char buf[32];
    if (hour24) {
        if (showSeconds) std::snprintf(buf, sizeof buf, "%02d:%02d:%02d", h, m, sec);
        else std::snprintf(buf, sizeof buf, "%02d:%02d", h, m);
    } else {
        const char* ap = h < 12 ? "AM" : "PM";
        int h12 = h % 12 ? h % 12 : 12;
        if (showSeconds) std::snprintf(buf, sizeof buf, "%d:%02d:%02d %s", h12, m, sec, ap);
        else std::snprintf(buf, sizeof buf, "%d:%02d %s", h12, m, ap);
    }
    return buf;
}
std::string formatCountdown(double secondsLeft, bool showHours) {
    bool neg = secondsLeft < 0;
    long long total = (long long)std::ceil(std::abs(secondsLeft));
    char buf[32];
    if (showHours || total >= 3600)
        std::snprintf(buf, sizeof buf, "%s%lld:%02lld:%02lld", neg ? "-" : "",
                      total / 3600, total % 3600 / 60, total % 60);
    else
        std::snprintf(buf, sizeof buf, "%s%02lld:%02lld", neg ? "-" : "",
                      total / 60, total % 60);
    return buf;
}
std::string formatDuration(double seconds) {
    long long total = (long long)std::llround(std::abs(seconds));
    char buf[32];
    if (total >= 3600)
        std::snprintf(buf, sizeof buf, "%s%lld:%02lld:%02lld", seconds < 0 ? "-" : "",
                      total / 3600, total % 3600 / 60, total % 60);
    else
        std::snprintf(buf, sizeof buf, "%s%lld:%02lld", seconds < 0 ? "-" : "",
                      total / 60, total % 60);
    return buf;
}

// ---- ticker / lower third -------------------------------------------------------
std::vector<std::string> Ticker::validate() const {
    std::vector<std::string> e = style.validate();
    if (viewportWidthPx <= 0) e.push_back("viewportWidthPx must be > 0");
    if (gapPx < 0) e.push_back("gapPx negative");
    return e;
}
double Ticker::textWidthPx() const { return measureText(text, style); }
double Ticker::cycleWidthPx() const { return textWidthPx() + gapPx; }
double Ticker::cycleDurationSec() const {
    if (speedPxPerSec == 0 || cycleWidthPx() <= 0)
        return std::numeric_limits<double>::infinity();
    return cycleWidthPx() / std::abs(speedPxPerSec);
}
std::vector<double> Ticker::copyOffsetsAt(double tSec) const {
    std::vector<double> out;
    double cycle = cycleWidthPx(), tw = textWidthPx();
    if (cycle <= 0 || viewportWidthPx <= 0) return out;
    double travelled = speedPxPerSec * tSec;
    double phase = std::fmod(travelled, cycle);
    if (phase < 0) phase += cycle;
    // First copy starts at viewport edge minus phase (scrolling left), or
    // mirrored for rightward scroll; then tile by cycle both ways.
    double start = speedPxPerSec >= 0 ? viewportWidthPx - phase
                                      : -tw + phase;
    while (start - cycle + tw > 0) start -= cycle;
    for (double x = start; x < viewportWidthPx; x += cycle)
        if (x + tw > 0) out.push_back(x);
    return out;
}
std::string toString(LowerThirdPhase p) {
    switch (p) {
        case LowerThirdPhase::Hidden: return "hidden";
        case LowerThirdPhase::AnimatingIn: return "in";
        case LowerThirdPhase::Holding: return "hold";
        case LowerThirdPhase::AnimatingOut: return "out";
    }
    return "hidden";
}
std::vector<std::string> LowerThird::validate() const {
    std::vector<std::string> e;
    if (inSec < 0 || holdSec < 0 || outSec < 0) e.push_back("durations must be >= 0");
    if (totalSec() <= 0) e.push_back("total duration must be > 0");
    return e;
}
LowerThirdState LowerThird::stateAt(double tSec) const {
    LowerThirdState s;
    auto smooth = [](double t) { t = clampd(t, 0, 1); return t * t * (3 - 2 * t); };
    if (tSec < 0 || tSec >= totalSec()) return s;
    if (tSec < inSec) {
        s.phase = LowerThirdPhase::AnimatingIn;
        s.progress01 = smooth(inSec > 0 ? tSec / inSec : 1);
    } else if (tSec < inSec + holdSec) {
        s.phase = LowerThirdPhase::Holding;
        s.progress01 = 1;
    } else {
        s.phase = LowerThirdPhase::AnimatingOut;
        double t = outSec > 0 ? (tSec - inSec - holdSec) / outSec : 1;
        s.progress01 = 1 - smooth(t);
    }
    s.xOffset01 = -(1 - s.progress01);
    s.opacity01 = s.progress01;
    return s;
}

// ---- captions ------------------------------------------------------------------
double CaptionCue::charsPerSecond() const {
    return durationSec() > 0 ? double(text.size()) / durationSec() : 0;
}
namespace {
bool parseTimestamp(const std::string& s, double& out) {
    // HH:MM:SS,mmm | MM:SS.mmm (comma or dot)
    std::string t = trim(s);
    for (auto& c : t) if (c == ',') c = '.';
    std::vector<double> parts;
    std::istringstream is(t);
    std::string tok;
    while (std::getline(is, tok, ':')) {
        try { parts.push_back(std::stod(tok)); } catch (...) { return false; }
    }
    if (parts.size() == 3) out = parts[0] * 3600 + parts[1] * 60 + parts[2];
    else if (parts.size() == 2) out = parts[0] * 60 + parts[1];
    else return false;
    return out >= 0;
}
std::string formatTimestamp(double sec, char sep) {
    long long ms = std::llround(std::max(0.0, sec) * 1000);
    char buf[32];
    std::snprintf(buf, sizeof buf, "%02lld:%02lld:%02lld%c%03lld", ms / 3600000,
                  ms % 3600000 / 60000, ms % 60000 / 1000, sep, ms % 1000);
    return buf;
}
std::string stripTags(std::string s, std::string& speaker) {
    // Extract <v Name>...</v>, drop other <...> tags.
    auto v = s.find("<v ");
    if (v != std::string::npos) {
        auto gt = s.find('>', v);
        if (gt != std::string::npos) speaker = trim(s.substr(v + 3, gt - v - 3));
    }
    std::string out;
    bool inTag = false;
    for (char c : s) {
        if (c == '<') inTag = true;
        else if (c == '>') inTag = false;
        else if (!inTag) out += c;
    }
    return trim(out);
}
std::optional<std::vector<CaptionCue>> parseCues(const std::string& text, bool vtt) {
    std::vector<CaptionCue> cues;
    std::istringstream is(text);
    std::string line;
    bool sawHeader = !vtt;
    std::optional<CaptionCue> cur;
    auto flush = [&] {
        if (cur) { cur->text = trim(cur->text); cues.push_back(*cur); cur.reset(); }
    };
    while (std::getline(is, line)) {
        std::string t = trim(line);
        if (vtt && !sawHeader) {
            if (t.rfind("WEBVTT", 0) != 0) return std::nullopt;
            sawHeader = true;
            continue;
        }
        if (t.empty()) { flush(); continue; }
        auto arrow = t.find("-->");
        if (arrow != std::string::npos) {
            flush();
            double a = 0, b = 0;
            std::string rhs = trim(t.substr(arrow + 3));
            std::istringstream rs(rhs);
            std::string endTok;
            rs >> endTok;  // cue settings after end time are ignored
            if (!parseTimestamp(t.substr(0, arrow), a) ||
                !parseTimestamp(endTok, b))
                return std::nullopt;
            cur = CaptionCue{a, b, "", ""};
            continue;
        }
        if (!cur) continue;  // index / NOTE / cue identifier lines
        std::string speaker;
        std::string clean = stripTags(t, speaker);
        if (!speaker.empty()) cur->speaker = speaker;
        if (!cur->text.empty() && !clean.empty()) cur->text += "\n";
        cur->text += clean;
    }
    flush();
    if (!sawHeader) return std::nullopt;
    return cues;
}
} // namespace
std::optional<std::vector<CaptionCue>> parseSrt(const std::string& text) {
    return parseCues(text, false);
}
std::optional<std::vector<CaptionCue>> parseVtt(const std::string& text) {
    return parseCues(text, true);
}
std::string serializeSrt(const std::vector<CaptionCue>& cues) {
    std::ostringstream os;
    for (std::size_t i = 0; i < cues.size(); ++i)
        os << (i + 1) << "\n"
           << formatTimestamp(cues[i].startSec, ',') << " --> "
           << formatTimestamp(cues[i].endSec, ',') << "\n"
           << cues[i].text << "\n\n";
    return os.str();
}
std::string serializeVtt(const std::vector<CaptionCue>& cues) {
    std::ostringstream os;
    os << "WEBVTT\n\n";
    for (auto& c : cues) {
        os << formatTimestamp(c.startSec, '.') << " --> "
           << formatTimestamp(c.endSec, '.') << "\n";
        if (!c.speaker.empty()) os << "<v " << c.speaker << ">" << c.text << "</v>\n\n";
        else os << c.text << "\n\n";
    }
    return os.str();
}
std::vector<CaptionCue> activeCues(const std::vector<CaptionCue>& cues, double tSec) {
    std::vector<CaptionCue> out;
    for (auto& c : cues)
        if (tSec >= c.startSec && tSec < c.endSec) out.push_back(c);
    return out;
}
std::vector<CaptionIssue> validateCues(const std::vector<CaptionCue>& cues,
                                       double maxCps) {
    std::vector<CaptionIssue> issues;
    for (std::size_t i = 0; i < cues.size(); ++i) {
        auto& c = cues[i];
        if (c.durationSec() <= 0)
            issues.push_back({int(i), "duration", "cue end must be after start"});
        if (c.text.empty())
            issues.push_back({int(i), "empty", "cue has no text"});
        if (maxCps > 0 && c.charsPerSecond() > maxCps)
            issues.push_back({int(i), "reading-speed", "chars/sec above limit"});
        if (i > 0) {
            if (c.startSec < cues[i - 1].startSec)
                issues.push_back({int(i), "order", "cue starts before previous cue"});
            else if (c.startSec < cues[i - 1].endSec)
                issues.push_back({int(i), "overlap", "cue overlaps previous cue"});
        }
    }
    return issues;
}
std::vector<CaptionCue> shiftCues(std::vector<CaptionCue> cues, double offsetSec) {
    for (auto& c : cues) { c.startSec += offsetSec; c.endSec += offsetSec; }
    return cues;
}
std::vector<CaptionCue> scaleCues(std::vector<CaptionCue> cues, double factor,
                                  double anchorSec) {
    for (auto& c : cues) {
        c.startSec = anchorSec + (c.startSec - anchorSec) * factor;
        c.endSec = anchorSec + (c.endSec - anchorSec) * factor;
    }
    return cues;
}

} // namespace lumen::media6

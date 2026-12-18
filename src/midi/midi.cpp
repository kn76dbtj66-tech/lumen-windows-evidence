// LUMEN MIDI learn/feedback/surfaces (S24.04) — see midi.hpp.
// Bytes in, bytes out; no OS MIDI backend, no hardware, no transmission.
#include "lumen/midi/midi.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <sstream>

namespace lumen::midi {
namespace {
bool isRealtime(uint8_t b) { return b >= 0xF8 && b != 0xFD; }
int dataBytes(uint8_t status) {
  switch (status & 0xF0) {
    case 0xC0: case 0xD0: return 1;
    default: return status < 0xF0 ? 2 : 0;
  }
}
MsgType voiceType(uint8_t status) {
  switch (status & 0xF0) {
    case 0x80: return MsgType::NoteOff;
    case 0x90: return MsgType::NoteOn;
    case 0xA0: return MsgType::PolyPressure;
    case 0xB0: return MsgType::ControlChange;
    case 0xC0: return MsgType::ProgramChange;
    case 0xD0: return MsgType::ChannelPressure;
    default: return MsgType::PitchBend;
  }
}
double clamp01(double v) { return std::clamp(v, 0.0, 1.0); }
bool validId(const std::string& s) {
  if (s.empty() || s.size() > 64) return false;
  for (char c : s)
    if (!(std::isalnum((unsigned char)c) || c == '_' || c == '-'))
      return false;
  return true;
}
}  // namespace

// ---- Parser -----------------------------------------------------------------
void Parser::reset() { *this = Parser(); }

std::vector<Message> Parser::feed(const uint8_t* bytes, size_t n) {
  std::vector<Message> out;
  auto emit = [&](Message m) { ++stats_.messages; out.push_back(m); };
  for (size_t i = 0; i < n; ++i) {
    const uint8_t b = bytes[i];
    if (isRealtime(b)) {  // may interleave anywhere, even inside SysEx
      ++stats_.realtime;
      emit(Message{MsgType::Realtime, -1, b, 0});
      continue;
    }
    if (inSysex_) {
      if (b == 0xF7) {
        inSysex_ = false;
        emit(Message{MsgType::SysEx, -1, sysexLen_, 0});
        continue;
      }
      if (b < 0x80) { ++sysexLen_; ++stats_.sysexBytes; continue; }
      inSysex_ = false;  // aborted by a new status: fall through, resync
      ++stats_.sysexAborted;
    }
    if (b >= 0x80) {  // status byte
      if (need_ > 0 && have_ < need_) ++stats_.droppedPartial;
      need_ = have_ = 0; status_ = 0;
      if (b < 0xF0) {  // channel voice
        running_ = status_ = b;
        need_ = dataBytes(b);
      } else if (b == 0xF0) {
        inSysex_ = true; sysexLen_ = 0; running_ = 0;
      } else if (b == 0xF1 || b == 0xF3) {  // MTC / song select: 1 data
        running_ = 0; status_ = b; need_ = 1;
      } else if (b == 0xF2) {  // song position: 2 data
        running_ = 0; status_ = b; need_ = 2;
      } else if (b == 0xF6) {  // tune request
        running_ = 0;
        emit(Message{MsgType::TuneRequest, -1, 0, 0});
      } else {  // 0xF4/0xF5 undefined, stray 0xF7
        running_ = 0; ++stats_.undefinedStatus;
      }
      continue;
    }
    // Data byte.
    if (need_ == 0) {
      if (running_ == 0) { ++stats_.droppedData; continue; }  // resync drop
      status_ = running_; need_ = dataBytes(status_); have_ = 0;
    }
    d_[have_++] = b;
    if (have_ < need_) continue;
    Message m;
    if (status_ < 0xF0) {
      m.type = voiceType(status_);
      m.channel = status_ & 0x0F;
      m.data1 = d_[0];
      m.data2 = need_ > 1 ? d_[1] : 0;
      if (m.type == MsgType::NoteOn && m.data2 == 0) m.type = MsgType::NoteOff;
    } else {
      m.type = status_ == 0xF1 ? MsgType::MtcQuarterFrame
               : status_ == 0xF2 ? MsgType::SongPosition
                                 : MsgType::SongSelect;
      m.data1 = d_[0];
      m.data2 = need_ > 1 ? d_[1] : 0;
    }
    emit(m);
    need_ = have_ = 0; status_ = 0;  // running_ persists for voice msgs
  }
  return out;
}

int Cc14::feed(const Message& m, int& ccOut) {
  ccOut = -1;
  if (m.type != MsgType::ControlChange || m.channel < 0) return -1;
  if (m.data1 < 32) { msb[m.channel][m.data1] = m.data2; return -1; }
  if (m.data1 < 64) {
    ccOut = m.data1 - 32;
    const int hi = msb[m.channel][ccOut];
    if (hi < 0) return -1;  // LSB before any MSB: incomplete
    return (hi << 7) | m.data2;
  }
  return -1;
}

std::vector<uint8_t> encodeCc(int ch, int cc, int v) {
  if (ch < 0 || ch > 15 || cc < 0 || cc > 127 || v < 0 || v > 127) return {};
  return {(uint8_t)(0xB0 | ch), (uint8_t)cc, (uint8_t)v};
}
std::vector<uint8_t> encodeCc14(int ch, int cc, int v14) {
  if (cc < 0 || cc > 31 || v14 < 0 || v14 > 16383) return {};
  auto hi = encodeCc(ch, cc, v14 >> 7), lo = encodeCc(ch, cc + 32, v14 & 0x7F);
  if (hi.empty() || lo.empty()) return {};
  hi.insert(hi.end(), lo.begin(), lo.end());
  return hi;
}
std::vector<uint8_t> encodeNote(int ch, int note, int vel) {
  if (ch < 0 || ch > 15 || note < 0 || note > 127 || vel < 0 || vel > 127)
    return {};
  return {(uint8_t)((vel ? 0x90 : 0x80) | ch), (uint8_t)note, (uint8_t)vel};
}
std::vector<uint8_t> encodePitchBend(int ch, int v14) {
  if (ch < 0 || ch > 15 || v14 < 0 || v14 > 16383) return {};
  return {(uint8_t)(0xE0 | ch), (uint8_t)(v14 & 0x7F), (uint8_t)(v14 >> 7)};
}
std::string toHex(const std::vector<uint8_t>& bytes) {
  std::string s;
  char buf[4];
  for (uint8_t b : bytes) {
    std::snprintf(buf, sizeof buf, "%02X", b);
    if (!s.empty()) s += ' ';
    s += buf;
  }
  return s;
}

// ---- Surface ----------------------------------------------------------------
bool Surface::addControl(Control c) {
  if (!validId(c.id) || find(c.id) || !(c.max > c.min) ||
      !std::isfinite(c.min) || !std::isfinite(c.max) ||
      !std::isfinite(c.value)) {
    lastError_ = "invalid or duplicate control '" + c.id + "'";
    return false;
  }
  c.value = std::clamp(c.value, c.min, c.max);
  if (c.name.empty()) c.name = c.id;
  controls_.push_back(std::move(c));
  return true;
}
Control* Surface::find(const std::string& id) {
  for (auto& c : controls_) if (c.id == id) return &c;
  return nullptr;
}
const Control* Surface::control(const std::string& id) const {
  for (auto& c : controls_) if (c.id == id) return &c;
  return nullptr;
}
const Binding* Surface::bindingFor(const std::string& id) const {
  for (auto& b : bindings_) if (b.controlId == id) return &b;
  return nullptr;
}
namespace {
bool bindingsClash(const Binding& a, const Binding& b) {
  if (a.channel != b.channel) return false;
  auto nums = [](const Binding& x, int& lo, int& hi) {
    lo = hi = x.number;
    if (x.type == BindType::Cc14) hi = x.number + 32;
  };
  const bool aCc = a.type == BindType::Cc || a.type == BindType::Cc14;
  const bool bCc = b.type == BindType::Cc || b.type == BindType::Cc14;
  if (aCc && bCc) {
    int alo, ahi, blo, bhi; nums(a, alo, ahi); nums(b, blo, bhi);
    return alo == blo || alo == bhi || ahi == blo || ahi == bhi;
  }
  if (a.type != b.type) return false;
  return a.type == BindType::PitchBend || a.number == b.number;
}
bool validBinding(const Binding& b) {
  if (b.channel < 0 || b.channel > 15) return false;
  switch (b.type) {
    case BindType::Cc: case BindType::Note:
      return b.number >= 0 && b.number <= 127;
    case BindType::Cc14: return b.number >= 0 && b.number <= 31;
    case BindType::PitchBend: return true;
  }
  return false;
}
}  // namespace

bool Surface::bind(Binding b) {
  if (!find(b.controlId) || !validBinding(b)) {
    lastError_ = "invalid binding for '" + b.controlId + "'";
    return false;
  }
  for (auto& o : bindings_)
    if (o.controlId != b.controlId && bindingsClash(o, b)) {
      lastError_ = "binding conflicts with '" + o.controlId + "'";
      return false;
    }
  unbind(b.controlId);
  bindings_.push_back(b);
  auto& p = phys(b.controlId);
  p.caught = false; p.anchored = false; p.lastFeedbackQ = -1;
  return true;
}
bool Surface::unbind(const std::string& id) {
  const size_t n = bindings_.size();
  bindings_.erase(std::remove_if(bindings_.begin(), bindings_.end(),
                                 [&](const Binding& b) {
                                   return b.controlId == id;
                                 }),
                  bindings_.end());
  if (learnId_ == id) cancelLearn();
  return bindings_.size() != n;
}

bool Surface::armLearn(const std::string& id, int64_t nowMs, int64_t timeoutMs,
                       bool fourteenBit) {
  if (!find(id) || timeoutMs <= 0) {
    lastError_ = "cannot arm learn for '" + id + "'";
    return false;
  }
  learnId_ = id;
  learnDeadlineMs_ = nowMs + timeoutMs;
  learn14_ = fourteenBit;
  return true;
}
bool Surface::tick(int64_t nowMs) {
  if (!learnId_.empty() && nowMs > learnDeadlineMs_) {
    learnId_.clear();
    ++stats_.learnTimeouts;
    return true;
  }
  return false;
}

std::vector<uint8_t> Surface::feedbackFor(const Control& c, int64_t nowMs,
                                          bool force) {
  const Binding* b = bindingFor(c.id);
  if (!b) return {};
  const double n = b->invert ? 1.0 - c.norm() : c.norm();
  const int q7 = (int)std::lround(clamp01(n) * 127.0);
  auto& p = phys(c.id);
  if (!force && q7 == p.lastFeedbackQ) return {};  // nothing new to echo
  std::vector<uint8_t> bytes;
  switch (b->type) {
    case BindType::Cc: bytes = encodeCc(b->channel, b->number, q7); break;
    case BindType::Cc14:
      bytes = encodeCc14(b->channel, b->number,
                         (int)std::lround(clamp01(n) * 16383.0));
      break;
    case BindType::Note:  // LED: on/off for buttons, level otherwise
      bytes = encodeNote(b->channel, b->number,
                         c.kind == ControlKind::Button
                             ? (c.norm() > 0.5 ? 127 : 0) : q7);
      break;
    case BindType::PitchBend:
      bytes = encodePitchBend(b->channel,
                              (int)std::lround(clamp01(n) * 16383.0));
      break;
  }
  if (!bytes.empty()) {
    p.lastFeedbackQ = q7;
    p.lastFeedbackMs = nowMs;
    ++stats_.feedbackSent;
  }
  return bytes;
}
std::vector<uint8_t> Surface::feedback(const std::string& id, int64_t nowMs) {
  const Control* c = control(id);
  return c ? feedbackFor(*c, nowMs, true) : std::vector<uint8_t>{};
}
std::vector<uint8_t> Surface::feedbackAll(int64_t nowMs) {
  std::vector<uint8_t> all;
  for (auto& c : controls_) {
    auto b = feedbackFor(c, nowMs, true);
    all.insert(all.end(), b.begin(), b.end());
  }
  return all;
}
std::vector<uint8_t> Surface::setValue(const std::string& id, double value,
                                       int64_t nowMs) {
  Control* c = find(id);
  if (!c || !std::isfinite(value)) return {};
  c->value = std::clamp(value, c->min, c->max);
  auto& p = phys(id);
  p.caught = false;    // physical must re-catch (pickup) / re-anchor (scale)
  p.anchored = false;
  return feedbackFor(*c, nowMs, false);  // motorised-fader echo
}

bool Surface::applyNorm(Control& c, double physNorm, int64_t /*nowMs*/) {
  physNorm = clamp01(physNorm);
  auto& p = phys(c.id);
  const double target = c.norm();
  bool changed = false;
  auto setNorm = [&](double n) {
    const double v = c.min + clamp01(n) * (c.max - c.min);
    changed = std::abs(v - c.value) > 1e-12;
    c.value = v;
  };
  switch (c.takeover) {
    case Takeover::Jump:
      setNorm(physNorm); p.caught = true;
      break;
    case Takeover::Pickup:
      if (!p.caught) {
        const bool crossed = p.lastPhys >= 0 &&
            (p.lastPhys - target) * (physNorm - target) <= 0;
        if (crossed || std::abs(physNorm - target) <= 1.0 / 127.0)
          p.caught = true;
        else break;  // hold value until the physical control catches it
      }
      setNorm(physNorm);
      break;
    case Takeover::Scale:  // soft takeover: endpoints stay reachable
      if (!p.anchored) {
        p.anchorPhys = physNorm; p.anchorVal = target; p.anchored = true;
        break;  // anchor only; first move must not jump
      }
      if (physNorm >= p.anchorPhys) {
        const double span = 1.0 - p.anchorPhys;
        setNorm(span > 1e-9 ? p.anchorVal + (physNorm - p.anchorPhys) *
                                                (1.0 - p.anchorVal) / span
                            : 1.0);
      } else {
        setNorm(p.anchorPhys > 1e-9
                    ? p.anchorVal * physNorm / p.anchorPhys : 0.0);
      }
      break;
  }
  p.lastPhys = physNorm;
  return changed;
}

FeedResult Surface::feed(const Message& m, int64_t nowMs,
                         std::vector<uint8_t>* feedbackOut) {
  if (feedbackOut) feedbackOut->clear();
  const bool expired = tick(nowMs);
  const bool learnable = m.type == MsgType::ControlChange ||
      m.type == MsgType::PitchBend ||
      (m.type == MsgType::NoteOn && m.data2 > 0);
  if (!learnId_.empty() && learnable) {
    Binding b;
    b.controlId = learnId_;
    b.channel = m.channel;
    if (m.type == MsgType::ControlChange) {
      b.type = (learn14_ && m.data1 < 32) ? BindType::Cc14 : BindType::Cc;
      b.number = m.data1;
    } else if (m.type == MsgType::NoteOn) {
      b.type = BindType::Note; b.number = m.data1;
    } else {
      b.type = BindType::PitchBend;
    }
    const std::string target = learnId_;
    if (!bind(b)) {  // conflict: stay armed so the operator can retry
      ++stats_.conflicts;
      return FeedResult::Conflict;
    }
    learnId_.clear();
    ++stats_.learned;
    Control* c = find(target);
    // Record the physical position; only Jump applies the learn value
    // immediately (pickup/scale must not jump on bind).
    if (c && m.type == MsgType::ControlChange && b.type == BindType::Cc &&
        !(c->kind == ControlKind::Encoder && c->relative))
      applyNorm(*c, m.data2 / 127.0, nowMs);
    else if (c && m.type == MsgType::PitchBend)
      applyNorm(*c, m.value14() / 16383.0, nowMs);
    if (feedbackOut && c) *feedbackOut = feedbackFor(*c, nowMs, true);
    return FeedResult::Learned;
  }
  // Find the binding this message addresses.
  const Binding* hit = nullptr;
  double norm = -1;
  int q7 = -1;
  for (auto& b : bindings_) {
    if (b.channel != m.channel) continue;
    if (m.type == MsgType::ControlChange && b.type == BindType::Cc &&
        b.number == m.data1) {
      hit = &b; norm = m.data2 / 127.0; q7 = m.data2;
    } else if (m.type == MsgType::ControlChange &&
               b.type == BindType::Cc14 &&
               (b.number == m.data1 || b.number + 32 == m.data1)) {
      int base = -1;
      const int v14 = cc14_.feed(m, base);
      if (v14 < 0) { ++stats_.ignored; return FeedResult::Ignored; }
      hit = &b; norm = v14 / 16383.0; q7 = (int)std::lround(norm * 127);
    } else if ((m.type == MsgType::NoteOn || m.type == MsgType::NoteOff) &&
               b.type == BindType::Note && b.number == m.data1) {
      hit = &b; norm = m.type == MsgType::NoteOn ? m.data2 / 127.0 : 0.0;
      q7 = m.type == MsgType::NoteOn ? 127 : 0;
    } else if (m.type == MsgType::PitchBend &&
               b.type == BindType::PitchBend) {
      hit = &b; norm = m.value14() / 16383.0;
      q7 = (int)std::lround(norm * 127);
    }
    if (hit) break;
  }
  if (!hit) {
    ++stats_.ignored;
    return expired ? FeedResult::LearnExpired : FeedResult::Ignored;
  }
  Control* c = find(hit->controlId);
  if (!c) { ++stats_.ignored; return FeedResult::Ignored; }
  auto& p = phys(c->id);
  // Anti-feedback-loop: an incoming value identical to the feedback we
  // just sent (within the echo window) is our own echo coming back.
  const int echoQ = hit->invert ? 127 - q7 : q7;
  if (p.lastFeedbackMs >= 0 && nowMs - p.lastFeedbackMs <= echoWindowMs_ &&
      echoQ == p.lastFeedbackQ && c->kind != ControlKind::Button) {
    ++stats_.suppressedEcho;
    return FeedResult::SuppressedEcho;
  }
  if (hit->invert && norm >= 0) norm = 1.0 - norm;
  if (c->kind == ControlKind::Button && hit->type == BindType::Note) {
    const bool press = m.type == MsgType::NoteOn && m.data2 > 0;
    if (c->toggle) {
      if (press) c->value = c->norm() > 0.5 ? c->min : c->max;
    } else {
      c->value = press ? c->max : c->min;
    }
    p.lastPhys = press ? 1 : 0; p.caught = true;
  } else if (c->kind == ControlKind::Encoder && c->relative &&
             hit->type == BindType::Cc) {
    const int v = m.data2;  // offset-binary steps: 1..63 up, 65..127 down
    const int steps = v == 64 ? 0 : (v < 64 ? v : v - 128);
    const double n = clamp01(c->norm() + steps * 0.01);
    c->value = c->min + n * (c->max - c->min);
    p.lastPhys = norm; p.caught = true;
  } else {
    applyNorm(*c, norm, nowMs);
  }
  ++stats_.applied;
  if (feedbackOut) *feedbackOut = feedbackFor(*c, nowMs, false);
  return FeedResult::Applied;
}

// ---- JSON persistence ---------------------------------------------------------
namespace {
std::string esc(const std::string& s) {
  std::string o;
  for (char c : s) {
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if ((unsigned char)c < 0x20) {
      char b[8]; std::snprintf(b, sizeof b, "\\u%04x", c); o += b;
    } else o += c;
  }
  return o;
}
const char* kindName(ControlKind k) {
  return k == ControlKind::Fader ? "fader"
         : k == ControlKind::Encoder ? "encoder" : "button";
}
const char* takeoverName(Takeover t) {
  return t == Takeover::Jump ? "jump" : t == Takeover::Pickup ? "pickup"
                                                               : "scale";
}
const char* bindName(BindType t) {
  return t == BindType::Cc ? "cc" : t == BindType::Cc14 ? "cc14"
         : t == BindType::Note ? "note" : "pitchbend";
}
struct Json {
  enum T { Null, Bool, Num, Str, Arr, Obj } t = Null;
  bool b = false; double num = 0; std::string str;
  std::vector<Json> arr;
  std::vector<std::pair<std::string, Json>> obj;
  const Json* get(const char* k) const {
    if (t != Obj) return nullptr;
    for (auto& kv : obj) if (kv.first == k) return &kv.second;
    return nullptr;
  }
};
struct JsonParser {
  const char* p; const char* end; std::string err;
  void ws() { while (p < end && (*p == ' ' || *p == '\n' || *p == '\t' ||
                                 *p == '\r')) ++p; }
  bool parse(Json& out, int depth = 0) {
    if (depth > 32) { err = "too deep"; return false; }
    ws();
    if (p >= end) { err = "unexpected end"; return false; }
    if (*p == '{') {
      ++p; out.t = Json::Obj; ws();
      if (p < end && *p == '}') { ++p; return true; }
      while (true) {
        Json k;
        if (!parse(k, depth + 1) || k.t != Json::Str) {
          err = "object key"; return false;
        }
        ws();
        if (p >= end || *p != ':') { err = "expected ':'"; return false; }
        ++p;
        Json v;
        if (!parse(v, depth + 1)) return false;
        out.obj.emplace_back(k.str, std::move(v));
        ws();
        if (p < end && *p == ',') { ++p; continue; }
        if (p < end && *p == '}') { ++p; return true; }
        err = "expected ',' or '}'"; return false;
      }
    }
    if (*p == '[') {
      ++p; out.t = Json::Arr; ws();
      if (p < end && *p == ']') { ++p; return true; }
      while (true) {
        Json v;
        if (!parse(v, depth + 1)) return false;
        out.arr.push_back(std::move(v));
        ws();
        if (p < end && *p == ',') { ++p; continue; }
        if (p < end && *p == ']') { ++p; return true; }
        err = "expected ',' or ']'"; return false;
      }
    }
    if (*p == '"') {
      ++p; out.t = Json::Str;
      while (p < end && *p != '"') {
        if (*p == '\\') {
          if (++p >= end) break;
          switch (*p) {
            case 'n': out.str += '\n'; break;
            case 't': out.str += '\t'; break;
            case 'r': out.str += '\r'; break;
            case 'u': {
              if (end - p < 5) { err = "bad \\u"; return false; }
              unsigned cp = 0;
              for (int i = 1; i <= 4; ++i) {
                cp <<= 4;
                char h = p[i];
                cp += std::isdigit((unsigned char)h) ? h - '0'
                      : (h >= 'a' && h <= 'f') ? h - 'a' + 10
                      : (h >= 'A' && h <= 'F') ? h - 'A' + 10 : 0x10000;
              }
              if (cp > 0xFFFF) { err = "bad \\u"; return false; }
              p += 4;
              if (cp < 0x80) out.str += (char)cp;
              else if (cp < 0x800) {
                out.str += (char)(0xC0 | (cp >> 6));
                out.str += (char)(0x80 | (cp & 0x3F));
              } else {
                out.str += (char)(0xE0 | (cp >> 12));
                out.str += (char)(0x80 | ((cp >> 6) & 0x3F));
                out.str += (char)(0x80 | (cp & 0x3F));
              }
              break;
            }
            default: out.str += *p;
          }
          ++p;
        } else out.str += *p++;
      }
      if (p >= end) { err = "unterminated string"; return false; }
      ++p; return true;
    }
    if (std::strncmp(p, "true", 4) == 0) {
      p += 4; out.t = Json::Bool; out.b = true; return true;
    }
    if (std::strncmp(p, "false", 5) == 0) {
      p += 5; out.t = Json::Bool; out.b = false; return true;
    }
    if (std::strncmp(p, "null", 4) == 0) { p += 4; out.t = Json::Null; return true; }
    char* e = nullptr;
    out.num = std::strtod(p, &e);
    if (e == p || !std::isfinite(out.num)) { err = "bad value"; return false; }
    p = e; out.t = Json::Num; return true;
  }
};
bool getStr(const Json& o, const char* k, std::string& v) {
  const Json* j = o.get(k);
  if (!j || j->t != Json::Str) return false;
  v = j->str; return true;
}
bool getNum(const Json& o, const char* k, double& v) {
  const Json* j = o.get(k);
  if (!j || j->t != Json::Num) return false;
  v = j->num; return true;
}
bool getBool(const Json& o, const char* k, bool& v, bool dflt) {
  const Json* j = o.get(k);
  if (!j) { v = dflt; return true; }
  if (j->t != Json::Bool) return false;
  v = j->b; return true;
}
}  // namespace

std::string Surface::toJson() const {
  std::ostringstream o;
  o << "{\"version\":1,\"controls\":[";
  bool first = true;
  char num[96];
  for (auto& c : controls_) {
    if (!first) o << ',';
    first = false;
    std::snprintf(num, sizeof num, "%.17g,%.17g,%.17g", c.min, c.max, c.value);
    o << "{\"id\":\"" << esc(c.id) << "\",\"name\":\"" << esc(c.name)
      << "\",\"kind\":\"" << kindName(c.kind) << "\",\"range\":[" << num
      << "],\"takeover\":\"" << takeoverName(c.takeover)
      << "\",\"toggle\":" << (c.toggle ? "true" : "false")
      << ",\"relative\":" << (c.relative ? "true" : "false") << '}';
  }
  o << "],\"bindings\":[";
  first = true;
  for (auto& b : bindings_) {
    if (!first) o << ',';
    first = false;
    o << "{\"control\":\"" << esc(b.controlId) << "\",\"type\":\""
      << bindName(b.type) << "\",\"channel\":" << b.channel
      << ",\"number\":" << b.number
      << ",\"invert\":" << (b.invert ? "true" : "false") << '}';
  }
  o << "]}";
  return o.str();
}

bool Surface::fromJson(const std::string& json) {
  Json root;
  JsonParser jp{json.data(), json.data() + json.size(), ""};
  if (!jp.parse(root)) { lastError_ = "JSON: " + jp.err; return false; }
  jp.ws();
  if (jp.p != jp.end) { lastError_ = "JSON: trailing data"; return false; }
  double version = 0;
  const Json* controls = root.get("controls");
  const Json* bindings = root.get("bindings");
  if (!getNum(root, "version", version) || version != 1 || !controls ||
      controls->t != Json::Arr || !bindings || bindings->t != Json::Arr ||
      controls->arr.size() > 512 || bindings->arr.size() > 512) {
    lastError_ = "JSON: bad envelope";
    return false;
  }
  Surface tmp;  // atomic: validate everything before touching *this
  for (auto& cj : controls->arr) {
    Control c;
    std::string kind, takeover;
    const Json* range = cj.get("range");
    if (!getStr(cj, "id", c.id) || !getStr(cj, "name", c.name) ||
        !getStr(cj, "kind", kind) || !getStr(cj, "takeover", takeover) ||
        !range || range->t != Json::Arr || range->arr.size() != 3 ||
        !getBool(cj, "toggle", c.toggle, false) ||
        !getBool(cj, "relative", c.relative, false)) {
      lastError_ = "JSON: bad control";
      return false;
    }
    for (int i = 0; i < 3; ++i)
      if (range->arr[i].t != Json::Num) {
        lastError_ = "JSON: bad range"; return false;
      }
    c.min = range->arr[0].num; c.max = range->arr[1].num;
    c.value = range->arr[2].num;
    if (kind == "fader") c.kind = ControlKind::Fader;
    else if (kind == "encoder") c.kind = ControlKind::Encoder;
    else if (kind == "button") c.kind = ControlKind::Button;
    else { lastError_ = "JSON: bad kind"; return false; }
    if (takeover == "jump") c.takeover = Takeover::Jump;
    else if (takeover == "pickup") c.takeover = Takeover::Pickup;
    else if (takeover == "scale") c.takeover = Takeover::Scale;
    else { lastError_ = "JSON: bad takeover"; return false; }
    if (!tmp.addControl(c)) { lastError_ = tmp.lastError_; return false; }
  }
  for (auto& bj : bindings->arr) {
    Binding b;
    std::string type;
    double ch = 0, num = 0;
    if (!getStr(bj, "control", b.controlId) || !getStr(bj, "type", type) ||
        !getNum(bj, "channel", ch) || !getNum(bj, "number", num) ||
        !getBool(bj, "invert", b.invert, false) ||
        ch != (int)ch || num != (int)num) {
      lastError_ = "JSON: bad binding";
      return false;
    }
    b.channel = (int)ch; b.number = (int)num;
    if (type == "cc") b.type = BindType::Cc;
    else if (type == "cc14") b.type = BindType::Cc14;
    else if (type == "note") b.type = BindType::Note;
    else if (type == "pitchbend") b.type = BindType::PitchBend;
    else { lastError_ = "JSON: bad bind type"; return false; }
    if (tmp.bindingFor(b.controlId)) {
      lastError_ = "JSON: duplicate binding";
      return false;
    }
    if (!tmp.bind(b)) { lastError_ = tmp.lastError_; return false; }
  }
  controls_ = std::move(tmp.controls_);
  bindings_ = std::move(tmp.bindings_);
  phys_.clear();
  learnId_.clear();
  return true;
}

bool Surface::saveFile(const std::string& path) const {
  const std::string tmp = path + ".tmp";
  {
    std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
    if (!f) return false;
    f << toJson();
    f.flush();
    if (!f) return false;
  }
  return std::rename(tmp.c_str(), path.c_str()) == 0;  // atomic replace
}
bool Surface::loadFile(const std::string& path) {
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);  // stat BEFORE reading (F1)
  if (ec) { lastError_ = "cannot open " + path; return false; }
  if (size > kMaxSurfaceFileBytes) {
    lastError_ =
        "file too large: " + path + " is " + std::to_string(size) +
                " bytes, cap is " + std::to_string(kMaxSurfaceFileBytes) +
                " bytes (kMaxSurfaceFileBytes)";
    return false;
  }
  std::ifstream f(path, std::ios::binary);
  if (!f) { lastError_ = "cannot open " + path; return false; }
  std::string text(static_cast<std::size_t>(size), '\0');
  if (size > 0) f.read(text.data(), static_cast<std::streamsize>(size));
  if (static_cast<std::uintmax_t>(f.gcount()) != size || f.peek() != EOF) {
    lastError_ = "cannot read " + path;  // truncated or grew after stat
    return false;
  }
  return fromJson(text);
}

}  // namespace lumen::midi

// ---- C ABI --------------------------------------------------------------------
namespace {
struct Handle {
  lumen::midi::Parser parser;
  lumen::midi::Surface surface;
  std::vector<uint8_t> lastFeedback;
  std::string lastMessage = "—", lastResult = "—";
};
Handle* H(void* h) { return static_cast<Handle*>(h); }
std::string describe(const lumen::midi::Message& m) {
  using namespace lumen::midi;
  char buf[96];
  const char* names[] = {"NoteOff", "NoteOn", "PolyPressure", "CC",
                         "Program", "ChanPressure", "PitchBend", "SysEx",
                         "MTC", "SongPos", "SongSel", "Tune", "Realtime"};
  std::snprintf(buf, sizeof buf, "%s ch%d %d %d",
                names[(int)m.type], m.channel + 1, m.data1, m.data2);
  return buf;
}
const char* resultName(lumen::midi::FeedResult r) {
  using namespace lumen::midi;
  switch (r) {
    case FeedResult::Applied: return "applied";
    case FeedResult::Learned: return "learned";
    case FeedResult::Conflict: return "conflict";
    case FeedResult::SuppressedEcho: return "echo-suppressed";
    case FeedResult::LearnExpired: return "learn-expired";
    default: return "ignored";
  }
}
int writeOut(const std::string& s, char* buf, int cap) {
  const int need = (int)s.size() + 1;
  if (buf && cap > 0) {
    const int n = std::min(cap - 1, (int)s.size());
    std::memcpy(buf, s.data(), n);
    buf[n] = '\0';
  }
  return need;
}
}  // namespace

extern "C" {
void* lumen_midi_create() { return new Handle(); }
void lumen_midi_destroy(void* h) { delete H(h); }
int lumen_midi_add_control(void* h, const char* id, const char* name,
                           int kind, double minV, double maxV, double value,
                           int takeover, int toggle, int relative) {
  if (!h || !id) return 0;
  lumen::midi::Control c;
  c.id = id; c.name = name ? name : id;
  c.kind = kind == 1 ? lumen::midi::ControlKind::Encoder
           : kind == 2 ? lumen::midi::ControlKind::Button
                       : lumen::midi::ControlKind::Fader;
  c.min = minV; c.max = maxV; c.value = value;
  c.takeover = takeover == 1 ? lumen::midi::Takeover::Pickup
               : takeover == 2 ? lumen::midi::Takeover::Scale
                               : lumen::midi::Takeover::Jump;
  c.toggle = toggle != 0; c.relative = relative != 0;
  return H(h)->surface.addControl(c) ? 1 : 0;
}
int lumen_midi_arm_learn(void* h, const char* controlId, int64_t nowMs,
                         int fourteenBit) {
  return h && controlId &&
                 H(h)->surface.armLearn(controlId, nowMs, 10000,
                                        fourteenBit != 0)
             ? 1 : 0;
}
int lumen_midi_unbind(void* h, const char* controlId) {
  return h && controlId && H(h)->surface.unbind(controlId) ? 1 : 0;
}
int lumen_midi_feed(void* h, const uint8_t* bytes, int n, int64_t nowMs) {
  if (!h || !bytes || n <= 0) return 0;
  auto* hd = H(h);
  auto msgs = hd->parser.feed(bytes, (size_t)n);
  hd->lastFeedback.clear();
  for (auto& m : msgs) {
    std::vector<uint8_t> fb;
    auto r = hd->surface.feed(m, nowMs, &fb);
    hd->lastMessage = describe(m);
    hd->lastResult = resultName(r);
    hd->lastFeedback.insert(hd->lastFeedback.end(), fb.begin(), fb.end());
  }
  return (int)msgs.size();
}
int lumen_midi_set_value(void* h, const char* controlId, double norm,
                         int64_t nowMs) {
  if (!h || !controlId) return 0;
  auto* hd = H(h);
  const auto* c = hd->surface.control(controlId);
  if (!c) return 0;
  hd->lastFeedback = hd->surface.setValue(
      controlId, c->min + std::clamp(norm, 0.0, 1.0) * (c->max - c->min),
      nowMs);
  hd->lastMessage = "console set (motor echo)";
  hd->lastResult = "set+echo";
  return (int)hd->lastFeedback.size();
}
int lumen_midi_feedback_all(void* h, int64_t nowMs) {
  if (!h) return 0;
  auto* hd = H(h);
  hd->lastFeedback = hd->surface.feedbackAll(nowMs);
  return (int)hd->lastFeedback.size();
}
int lumen_midi_load_json(void* h, const char* json) {
  return h && json && H(h)->surface.fromJson(json) ? 1 : 0;
}
int lumen_midi_mapping_json(void* h, char* buf, int cap) {
  return h ? writeOut(H(h)->surface.toJson(), buf, cap) : 0;
}
int lumen_midi_state_json(void* h, char* buf, int cap) {
  if (!h) return 0;
  auto* hd = H(h);
  const auto& s = hd->surface;
  std::ostringstream o;
  o << "{\"controls\":[";
  bool first = true;
  for (auto& c : s.controls()) {
    if (!first) o << ',';
    first = false;
    const auto* b = s.bindingFor(c.id);
    std::string bindLabel;
    if (b) {
      char lb[48];
      const char* t = b->type == lumen::midi::BindType::Cc ? "CC"
                      : b->type == lumen::midi::BindType::Cc14 ? "CC14"
                      : b->type == lumen::midi::BindType::Note ? "Note"
                                                                : "Bend";
      if (b->type == lumen::midi::BindType::PitchBend)
        std::snprintf(lb, sizeof lb, "%s ch%d", t, b->channel + 1);
      else
        std::snprintf(lb, sizeof lb, "%s %d ch%d", t, b->number,
                      b->channel + 1);
      bindLabel = lb;
    }
    char nb[160];
    std::snprintf(nb, sizeof nb,
                  "\"kind\":%d,\"value\":%.6g,\"norm\":%.6g,\"takeover\":%d",
                  (int)c.kind, c.value, c.norm(), (int)c.takeover);
    o << "{\"id\":\"" << c.id << "\",\"name\":\"" << c.name << "\"," << nb
      << ",\"bound\":" << (b ? "true" : "false") << ",\"binding\":\""
      << bindLabel << "\"}";
  }
  const auto& st = s.stats();
  const auto& ps = hd->parser.stats();
  o << "],\"learnTarget\":\"" << s.learnTarget()
    << "\",\"lastFeedbackHex\":\"" << lumen::midi::toHex(hd->lastFeedback)
    << "\",\"lastMessage\":\"" << hd->lastMessage << "\",\"lastResult\":\""
    << hd->lastResult << "\",\"lastError\":\"" << s.lastError()
    << "\",\"stats\":{\"applied\":" << st.applied
    << ",\"learned\":" << st.learned << ",\"conflicts\":" << st.conflicts
    << ",\"suppressedEcho\":" << st.suppressedEcho
    << ",\"ignored\":" << st.ignored
    << ",\"learnTimeouts\":" << st.learnTimeouts
    << ",\"feedbackSent\":" << st.feedbackSent
    << "},\"parser\":{\"messages\":" << ps.messages
    << ",\"realtime\":" << ps.realtime << ",\"sysexBytes\":" << ps.sysexBytes
    << ",\"droppedData\":" << ps.droppedData
    << ",\"droppedPartial\":" << ps.droppedPartial << "}}";
  return writeOut(o.str(), buf, cap);
}
}  // extern "C"

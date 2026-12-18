// LUMEN MIDI tests (S24.04) — parser edges, learn/conflicts, takeover,
// feedback + anti-echo, JSON persistence, C ABI. Virtual bytes only.
#include "lumen/midi/midi.hpp"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
using namespace lumen::midi;
static int checks = 0, fails = 0;
#define CHECK(c) do { ++checks; if (!(c)) { ++fails; \
  std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); } } while (0)
#define NEAR(a, b, e) CHECK(std::abs((a) - (b)) < (e))

static Control fader(const char* id, Takeover t = Takeover::Jump,
                     double v = 0) {
  Control c; c.id = id; c.name = id; c.value = v; c.takeover = t; return c;
}
static Message cc(int ch, int n, int v) {
  return Message{MsgType::ControlChange, ch, n, v};
}
static Message note(bool on, int ch, int n, int v) {
  return Message{on ? MsgType::NoteOn : MsgType::NoteOff, ch, n, v};
}

int main() {
  // ---- parser: basic voice messages ----
  {
    Parser p;
    auto m = p.feed({0x90, 60, 100, 0x80, 60, 64, 0xB2, 7, 96, 0xC1, 42,
                     0xD0, 77, 0xE0, 0x00, 0x40, 0xA0, 60, 33});
    CHECK(m.size() == 7);
    CHECK(m[0].type == MsgType::NoteOn && m[0].channel == 0 &&
          m[0].data1 == 60 && m[0].data2 == 100);
    CHECK(m[1].type == MsgType::NoteOff);
    CHECK(m[2].type == MsgType::ControlChange && m[2].channel == 2 &&
          m[2].data1 == 7 && m[2].data2 == 96);
    CHECK(m[3].type == MsgType::ProgramChange && m[3].data1 == 42);
    CHECK(m[4].type == MsgType::ChannelPressure && m[4].data1 == 77);
    CHECK(m[5].type == MsgType::PitchBend && m[5].value14() == 8192);
    CHECK(m[6].type == MsgType::PolyPressure && m[6].data2 == 33);
    // NoteOn velocity 0 == NoteOff.
    auto z = p.feed({0x91, 61, 0});
    CHECK(z.size() == 1 && z[0].type == MsgType::NoteOff &&
          z[0].channel == 1);
  }
  // ---- parser: running status + byte-at-a-time chunking ----
  {
    Parser p;
    std::vector<Message> all;
    for (uint8_t b : {0xB0, 7, 10, 7, 20, 11, 30, 0x90, 60, 90, 62, 80}) {
      auto m = p.feed(&b, 1);
      all.insert(all.end(), m.begin(), m.end());
    }
    CHECK(all.size() == 5);
    CHECK(all[1].type == MsgType::ControlChange && all[1].data2 == 20);
    CHECK(all[2].data1 == 11 && all[2].data2 == 30);
    CHECK(all[4].type == MsgType::NoteOn && all[4].data1 == 62);
  }
  // ---- parser: realtime interleaved everywhere ----
  {
    Parser p;
    // Clock between status/data, inside SysEx, start/stop around a CC.
    auto m = p.feed({0xFA, 0xB0, 0xF8, 7, 0xF8, 55, 0xFC,
                     0xF0, 0x7E, 0xF8, 0x01, 0xF7, 7, 56});
    int rt = 0, ccs = 0, sysex = 0;
    for (auto& x : m) {
      if (x.type == MsgType::Realtime) ++rt;
      if (x.type == MsgType::ControlChange) ++ccs;
      if (x.type == MsgType::SysEx) { ++sysex; CHECK(x.data1 == 2); }
    }
    CHECK(rt == 5 && ccs == 1 && sysex == 1);
    CHECK(p.stats().realtime == 5 && p.stats().sysexBytes == 2);
    // Running status was cleared by SysEx: trailing "7,56" data dropped.
    CHECK(p.stats().droppedData == 2);
  }
  // ---- parser: SysEx abort + malformed resync ----
  {
    Parser p;
    auto m = p.feed({0xF0, 1, 2, 3, 0x90, 60, 100});  // status aborts sysex
    CHECK(m.size() == 1 && m[0].type == MsgType::NoteOn);
    CHECK(p.stats().sysexAborted == 1 && !p.inSysEx());
    Parser q;
    auto a = q.feed({10, 20, 0xB0, 7, 1});  // leading garbage data
    CHECK(a.size() == 1 && q.stats().droppedData == 2);
    auto b = q.feed({0x90, 60, 0xB0, 7, 2});  // partial note interrupted
    CHECK(b.size() == 1 && b[0].type == MsgType::ControlChange);
    CHECK(q.stats().droppedPartial == 1);
    auto c = q.feed({0xF4, 0xF5, 0xFD, 0xB0, 7, 3});  // undefined statuses
    CHECK(c.size() == 1 && q.stats().undefinedStatus == 3);
    // System common clears running status; song position is 14-bit.
    auto d = q.feed({0xF2, 0x00, 0x02, 7, 9});
    CHECK(d.size() == 1 && d[0].type == MsgType::SongPosition &&
          d[0].value14() == 256);
    CHECK(q.stats().droppedData == 4);
    auto e = q.feed({0xF1, 0x21, 0xF3, 5, 0xF6});
    CHECK(e.size() == 3 && e[0].type == MsgType::MtcQuarterFrame &&
          e[1].type == MsgType::SongSelect &&
          e[2].type == MsgType::TuneRequest);
  }
  // ---- 14-bit CC assembly + encoders ----
  {
    Cc14 a; int base = -1;
    CHECK(a.feed(cc(0, 39, 5), base) == -1);        // LSB before MSB
    CHECK(a.feed(cc(0, 7, 0x40), base) == -1);      // MSB alone: no emit
    CHECK(a.feed(cc(0, 39, 0x21), base) == (0x40 << 7 | 0x21));
    CHECK(base == 7);
    CHECK(a.feed(cc(1, 39, 1), base) == -1);        // per-channel state
    CHECK(toHex(encodeCc(0, 7, 96)) == "B0 07 60");
    CHECK(toHex(encodeCc14(0, 7, 8192)) == "B0 07 40 B0 27 00");
    CHECK(toHex(encodeNote(0, 36, 127)) == "90 24 7F");
    CHECK(toHex(encodeNote(0, 36, 0)) == "80 24 00");
    CHECK(toHex(encodePitchBend(0, 16383)) == "E0 7F 7F");
    CHECK(encodeCc(16, 7, 1).empty() && encodeCc(0, 128, 1).empty() &&
          encodeCc14(0, 32, 1).empty() && encodeNote(0, 60, 128).empty());
  }
  // ---- surface: bind validation + conflicts ----
  {
    Surface s;
    CHECK(s.addControl(fader("f1")));
    CHECK(!s.addControl(fader("f1")));              // duplicate id
    Control bad = fader("bad id!"); CHECK(!s.addControl(bad));
    Control inv = fader("inv"); inv.min = 1; inv.max = 0;
    CHECK(!s.addControl(inv));
    CHECK(s.addControl(fader("f2")));
    CHECK(s.bind(Binding{"f1", BindType::Cc, 0, 7, false}));
    CHECK(!s.bind(Binding{"f2", BindType::Cc, 0, 7, false}));   // conflict
    CHECK(!s.bind(Binding{"f2", BindType::Cc14, 0, 7, false})); // cc14 clash
    CHECK(s.bind(Binding{"f2", BindType::Cc, 1, 7, false}));    // other ch ok
    CHECK(!s.bind(Binding{"ghost", BindType::Cc, 0, 9, false}));
    CHECK(!s.bind(Binding{"f1", BindType::Cc, 0, 200, false}));
    CHECK(s.unbind("f2") && !s.unbind("f2"));
    // Rebinding own control replaces.
    CHECK(s.bind(Binding{"f1", BindType::Cc, 0, 11, false}));
    CHECK(s.bindings().size() == 1 && s.bindingFor("f1")->number == 11);
  }
  // ---- learn: bind, conflict stays armed, timeout, unbind ----
  {
    Surface s;
    s.addControl(fader("f1")); s.addControl(fader("f2"));
    CHECK(!s.armLearn("ghost", 0));
    CHECK(s.armLearn("f1", 1000, 5000));
    CHECK(s.feed(cc(0, 7, 64), 1100) == FeedResult::Learned);
    CHECK(!s.learnArmed() && s.bindingFor("f1")->number == 7);
    NEAR(s.control("f1")->value, 64 / 127.0, 1e-9);  // jump applies
    CHECK(s.armLearn("f2", 2000, 5000));
    CHECK(s.feed(cc(0, 7, 10), 2100) == FeedResult::Conflict);
    CHECK(s.learnArmed() && s.stats().conflicts == 1);  // still armed
    CHECK(s.feed(note(true, 0, 36, 127), 2200) == FeedResult::Learned);
    CHECK(s.bindingFor("f2")->type == BindType::Note);
    // Timeout via tick and via feed.
    CHECK(s.armLearn("f2", 3000, 1000));
    CHECK(!s.tick(3999) && s.tick(4001) && !s.learnArmed());
    CHECK(s.stats().learnTimeouts == 1);
    CHECK(s.armLearn("f2", 5000, 100));
    CHECK(s.feed(cc(0, 99, 1), 5200) == FeedResult::LearnExpired);
    CHECK(s.bindingFor("f2")->number == 36);  // old binding untouched
    // 14-bit learn.
    Surface s14; s14.addControl(fader("g"));
    CHECK(s14.armLearn("g", 0, 5000, true));
    CHECK(s14.feed(cc(0, 7, 64), 10) == FeedResult::Learned);
    CHECK(s14.bindingFor("g")->type == BindType::Cc14);
  }
  // ---- takeover: jump / pickup / scale ----
  {
    Surface s;
    s.addControl(fader("j", Takeover::Jump, 0.2));
    s.addControl(fader("p", Takeover::Pickup, 0.5));
    s.addControl(fader("sc", Takeover::Scale, 0.5));
    s.bind(Binding{"j", BindType::Cc, 0, 1, false});
    s.bind(Binding{"p", BindType::Cc, 0, 2, false});
    s.bind(Binding{"sc", BindType::Cc, 0, 3, false});
    int64_t t = 0;
    auto send = [&](int n, int v) { return s.feed(cc(0, n, v), t += 1000); };
    send(1, 127); NEAR(s.control("j")->value, 1.0, 1e-9);
    // Pickup: physical below target holds, crossing catches, then follows.
    send(2, 10);  NEAR(s.control("p")->value, 0.5, 1e-9);
    send(2, 40);  NEAR(s.control("p")->value, 0.5, 1e-9);
    send(2, 80);  NEAR(s.control("p")->value, 80 / 127.0, 1e-9);  // crossed
    send(2, 90);  NEAR(s.control("p")->value, 90 / 127.0, 1e-9);
    // Console-side recall re-arms pickup.
    s.setValue("p", 0.1, t += 1000);
    send(2, 90);  NEAR(s.control("p")->value, 0.1, 1e-9);  // not caught yet
    send(2, 5);   NEAR(s.control("p")->value, 5 / 127.0, 1e-9);  // crossed
    // Scale: anchor at first physical, no jump, endpoints reachable.
    send(3, 32);  NEAR(s.control("sc")->value, 0.5, 1e-9);   // anchor only
    send(3, 127); NEAR(s.control("sc")->value, 1.0, 1e-9);   // top reachable
    send(3, 0);   NEAR(s.control("sc")->value, 0.0, 1e-9);   // bottom too
  }
  // ---- encoder relative, button toggle/momentary, invert, ranges ----
  {
    Surface s;
    Control enc; enc.id = "enc"; enc.kind = ControlKind::Encoder;
    enc.relative = true; enc.value = 0.5;
    Control btn; btn.id = "btn"; btn.kind = ControlKind::Button;
    btn.toggle = true;
    Control mom; mom.id = "mom"; mom.kind = ControlKind::Button;
    Control rng = fader("rng"); rng.min = -60; rng.max = 6; rng.value = -60;
    s.addControl(enc); s.addControl(btn); s.addControl(mom);
    s.addControl(rng);
    s.bind(Binding{"enc", BindType::Cc, 0, 16, false});
    s.bind(Binding{"btn", BindType::Note, 0, 36, false});
    s.bind(Binding{"mom", BindType::Note, 0, 37, false});
    s.bind(Binding{"rng", BindType::Cc, 0, 20, true});  // inverted
    int64_t t = 0;
    s.feed(cc(0, 16, 3), t += 1000);    // +3 steps
    NEAR(s.control("enc")->value, 0.53, 1e-9);
    s.feed(cc(0, 16, 125), t += 1000);  // -3 steps
    NEAR(s.control("enc")->value, 0.50, 1e-9);
    s.feed(cc(0, 16, 64), t += 1000);   // no-op step
    NEAR(s.control("enc")->value, 0.50, 1e-9);
    s.feed(note(true, 0, 36, 127), t += 1000);
    CHECK(s.control("btn")->value == 1);
    s.feed(note(false, 0, 36, 0), t += 1000);
    CHECK(s.control("btn")->value == 1);  // toggle holds
    s.feed(note(true, 0, 36, 127), t += 1000);
    CHECK(s.control("btn")->value == 0);
    s.feed(note(true, 0, 37, 127), t += 1000);
    CHECK(s.control("mom")->value == 1);
    s.feed(note(false, 0, 37, 0), t += 1000);
    CHECK(s.control("mom")->value == 0);
    s.feed(cc(0, 20, 0), t += 1000);  // inverted: phys 0 -> max
    NEAR(s.control("rng")->value, 6.0, 1e-9);
    s.feed(cc(0, 20, 127), t += 1000);
    NEAR(s.control("rng")->value, -60.0, 1e-9);
    CHECK(s.feed(cc(0, 99, 1), t += 1000) == FeedResult::Ignored);
  }
  // ---- feedback + anti-echo suppression ----
  {
    Surface s;
    s.addControl(fader("f1"));
    Control btn; btn.id = "b1"; btn.kind = ControlKind::Button;
    btn.toggle = true; btn.value = 1;
    s.addControl(btn);
    s.bind(Binding{"f1", BindType::Cc, 0, 7, false});
    s.bind(Binding{"b1", BindType::Note, 0, 36, false});
    // Motorised echo on console-side set; unchanged quantised = silent.
    auto fb = s.setValue("f1", 96 / 127.0, 1000);
    CHECK(toHex(fb) == "B0 07 60");
    CHECK(s.setValue("f1", 96 / 127.0, 1100).empty());
    // Our echo coming straight back is suppressed, value untouched.
    CHECK(s.feed(cc(0, 7, 96), 1150) == FeedResult::SuppressedEcho);
    CHECK(s.stats().suppressedEcho == 1);
    // A different value inside the window is a real move.
    CHECK(s.feed(cc(0, 7, 90), 1200) == FeedResult::Applied);
    NEAR(s.control("f1")->value, 90 / 127.0, 1e-9);
    // Same value after the echo window applies normally.
    CHECK(s.feed(cc(0, 7, 90), 5000) == FeedResult::Applied);
    // LED feedback + full resync dump.
    CHECK(toHex(s.feedback("b1", 6000)) == "90 24 7F");
    s.setValue("b1", 0, 6100);
    CHECK(toHex(s.feedback("b1", 6200)) == "80 24 00");
    auto all = s.feedbackAll(7000);
    CHECK(all.size() == 6);  // CC fader + note LED
    CHECK(s.feedback("ghost", 7000).empty());
  }
  // ---- 14-bit + pitch-bend bindings end to end ----
  {
    Surface s;
    s.addControl(fader("hi")); s.addControl(fader("bend", Takeover::Jump, 0.5));
    s.bind(Binding{"hi", BindType::Cc14, 0, 7, false});
    s.bind(Binding{"bend", BindType::PitchBend, 0, 0, false});
    int64_t t = 0;
    CHECK(s.feed(cc(0, 7, 0x40), t += 1000) == FeedResult::Ignored);
    CHECK(s.feed(cc(0, 39, 0x00), t += 1000) == FeedResult::Applied);
    NEAR(s.control("hi")->value, 8192 / 16383.0, 1e-9);
    CHECK(toHex(s.feedback("hi", t += 1000)) == "B0 07 40 B0 27 00");
    Message pb{MsgType::PitchBend, 0, 0x7F, 0x7F};
    CHECK(s.feed(pb, t += 1000) == FeedResult::Applied);
    NEAR(s.control("bend")->value, 1.0, 1e-9);
  }
  // ---- JSON round-trip + atomic validation + file ----
  {
    Surface s;
    Control enc; enc.id = "enc"; enc.name = "Pan \"A\"";  // escaping
    enc.kind = ControlKind::Encoder; enc.relative = true; enc.value = 0.25;
    s.addControl(fader("f1", Takeover::Pickup, 0.5));
    s.addControl(enc);
    s.bind(Binding{"f1", BindType::Cc14, 2, 7, true});
    s.bind(Binding{"enc", BindType::Cc, 0, 16, false});
    const std::string json = s.toJson();
    Surface r;
    CHECK(r.fromJson(json));
    CHECK(r.controls().size() == 2 && r.bindings().size() == 2);
    CHECK(r.control("enc")->name == "Pan \"A\"");
    CHECK(r.control("f1")->takeover == Takeover::Pickup);
    CHECK(r.bindingFor("f1")->type == BindType::Cc14 &&
          r.bindingFor("f1")->channel == 2 && r.bindingFor("f1")->invert);
    CHECK(r.toJson() == json);  // stable round-trip
    // Atomic: every bad load leaves the surface untouched.
    const std::string before = r.toJson();
    CHECK(!r.fromJson("{not json"));
    CHECK(!r.fromJson("{\"version\":2,\"controls\":[],\"bindings\":[]}"));
    CHECK(!r.fromJson("{\"version\":1,\"controls\":[{\"id\":\"x\","
                      "\"name\":\"x\",\"kind\":\"fader\",\"range\":[0,1,0],"
                      "\"takeover\":\"jump\"},{\"id\":\"x\",\"name\":\"y\","
                      "\"kind\":\"fader\",\"range\":[0,1,0],"
                      "\"takeover\":\"jump\"}],\"bindings\":[]}"));
    CHECK(!r.fromJson("{\"version\":1,\"controls\":[{\"id\":\"x\","
                      "\"name\":\"x\",\"kind\":\"fader\",\"range\":[0,1,0],"
                      "\"takeover\":\"jump\"}],\"bindings\":[{\"control\":"
                      "\"ghost\",\"type\":\"cc\",\"channel\":0,\"number\":7}]}"));
    CHECK(r.toJson() == before);
    CHECK(!r.lastError().empty());
    // File save/load (atomic tmp+rename).
    const auto path = std::filesystem::temp_directory_path() /
                      "lumen_midi_test.json";
    CHECK(s.saveFile(path.string()));
    Surface f;
    CHECK(f.loadFile(path.string()) && f.toJson() == json);
    CHECK(!f.loadFile(path.string() + ".missing"));
    std::filesystem::remove(path);
  }
  // ---- C ABI smoke ----
  {
    void* h = lumen_midi_create();
    CHECK(h != nullptr);
    CHECK(lumen_midi_add_control(h, "f1", "Fader 1", 0, 0, 100, 50, 0, 0, 0));
    CHECK(!lumen_midi_add_control(h, "f1", "dup", 0, 0, 1, 0, 0, 0, 0));
    CHECK(lumen_midi_arm_learn(h, "f1", 0, 0));
    const uint8_t learn[] = {0xB0, 7, 96};
    CHECK(lumen_midi_feed(h, learn, 3, 100) == 1);
    char buf[4096];
    const int need = lumen_midi_state_json(h, buf, sizeof buf);
    CHECK(need > 0 && need <= (int)sizeof buf);
    CHECK(std::strstr(buf, "\"binding\":\"CC 7 ch1\"") != nullptr);
    CHECK(std::strstr(buf, "\"lastResult\":\"learned\"") != nullptr);
    CHECK(lumen_midi_set_value(h, "f1", 0.25, 5000) == 3);  // echo bytes
    lumen_midi_state_json(h, buf, sizeof buf);
    CHECK(std::strstr(buf, "\"lastFeedbackHex\":\"B0 07 20\"") != nullptr);
    char map[4096];
    CHECK(lumen_midi_mapping_json(h, map, sizeof map) > 0);
    void* h2 = lumen_midi_create();
    CHECK(lumen_midi_load_json(h2, map));
    CHECK(!lumen_midi_load_json(h2, "{bad"));
    CHECK(lumen_midi_unbind(h, "f1"));
    lumen_midi_destroy(h);
    lumen_midi_destroy(h2);
    lumen_midi_destroy(nullptr);
  }
  // F1: oversize sparse surface file rejected by stat cap, named error,
  // in-memory surface untouched; valid file round-trips.
  {
    namespace fs = std::filesystem;
    const std::string okPath = (std::filesystem::temp_directory_path() / "lumen_midi_surface_test.json").string();
    Surface s; CHECK(s.addControl(fader("f1")));
    CHECK(s.saveFile(okPath));
    Surface s2; CHECK(s2.loadFile(okPath));
    CHECK(s2.controls().size() == 1);
    const std::string big = (std::filesystem::temp_directory_path() / "lumen_midi_surface_big.json").string();
    { std::ofstream f(big, std::ios::binary); }
    fs::resize_file(big, kMaxSurfaceFileBytes + 1);
    CHECK(!s2.loadFile(big));
    CHECK(s2.lastError().find("file too large") != std::string::npos);
    CHECK(s2.lastError().find("kMaxSurfaceFileBytes") != std::string::npos);
    CHECK(s2.controls().size() == 1);
    fs::remove(okPath); fs::remove(big);
  }
  std::printf("%s %d/%d checks\n", fails ? "FAIL" : "PASS",
              checks - fails, checks);
  return fails ? 1 : 0;
}

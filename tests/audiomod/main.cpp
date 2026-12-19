// audiomod standalone tests: g++ -std=c++20 -Iinclude src/audiomod/audiomod.cpp tests/audiomod/main.cpp
#include "lumen/audiomod/audiomod.hpp"
#include <cmath>
#include <cstdio>
#include <fstream>
#include <limits>
#include <vector>
using namespace lumen::audiomod;
static int total=0, failed=0;
#define CHECK(name, cond) do{ total++; bool ok=bool(cond); \
  std::printf("%s %s\n", ok?"PASS":"FAIL", name); if(!ok) failed++; }while(0)
static bool near(double a,double b,double e=1e-9){return std::abs(a-b)<e;}
int main(){
  // SIM determinism + ranges
  auto a=simFeatures(1.234), b=simFeatures(1.234);
  CHECK("sim deterministic", a.low==b.low&&a.onset==b.onset&&a.simulated);
  bool range=true; for(int i=0;i<400;i++){auto f=simFeatures(i*0.025);
    range&=f.low>=0&&f.low<=1&&f.high<=1&&f.rms<=1&&f.bpmPhase<1;}
  CHECK("sim ranges 400 steps", range);
  CHECK("sim beat pulse decays", simFeatures(0).beat>simFeatures(0.2).beat);
  // PCM: 60Hz tone -> low>high; silence -> zeros; invalid -> zeros no NaN
  std::vector<float> tone(4096), hi(4096), sil(4096,0.f);
  for(int i=0;i<4096;i++){ tone[i]=0.8f*std::sin(2*3.14159265*60*i/44100);
                           hi[i]=0.8f*std::sin(2*3.14159265*4000*i/44100); }
  auto pf=pcmFeatures(tone.data(),tone.size(),44100,0,0);
  CHECK("pcm low band dominates", pf.low>pf.high && pf.rms>0.3);
  auto hf=pcmFeatures(hi.data(),hi.size(),44100,0,0);
  CHECK("pcm high band dominates", hf.high>hf.low);
  auto sf=pcmFeatures(sil.data(),sil.size(),44100,0,0);
  CHECK("pcm silence zero", sf.rms==0&&sf.low<0.01&&sf.onset==0);
  auto nf=pcmFeatures(nullptr,0,-1,0,0);
  CHECK("pcm invalid safe", nf.rms==0&&std::isfinite(nf.low));
  std::vector<float> nanv(1024,std::numeric_limits<float>::quiet_NaN());
  auto nn=pcmFeatures(nanv.data(),nanv.size(),44100,0,0);
  CHECK("pcm NaN no propagation", std::isfinite(nn.rms)&&nn.rms==0);
  // WAV round-trip
  { std::ofstream o("/tmp/lumen_audiomod_test.wav",std::ios::binary);
    auto w32=[&](std::uint32_t v){o.write((char*)&v,4);};
    auto w16=[&](std::uint16_t v){o.write((char*)&v,2);};
    o.write("RIFF",4); w32(36+8192); o.write("WAVEfmt ",8); w32(16);
    w16(1); w16(1); w32(44100); w32(88200); w16(2); w16(16);
    o.write("data",4); w32(8192);
    for(int i=0;i<4096;i++){ std::int16_t v=std::int16_t(tone[i]*32767);
      o.write((char*)&v,2);} }
  std::vector<float> wav; double sr=0; std::string err;
  CHECK("wav pcm16 load", loadWavPcm16("/tmp/lumen_audiomod_test.wav",wav,sr,err)
        && wav.size()==4096 && sr==44100);
  CHECK("wav missing rejected", !loadWavPcm16("/tmp/nope.wav",wav,sr,err)&&!err.empty());
  // Route validation typed
  Engine e; Route r;
  r.source=Source(99); CHECK("invalid source typed", e.addRoute(r).error==Error::InvalidSource);
  r=Route{}; r.target=Target(9); CHECK("invalid target typed", e.addRoute(r).error==Error::InvalidTarget);
  r=Route{}; r.curve=Curve(7); CHECK("invalid curve typed", e.addRoute(r).error==Error::InvalidCurve);
  r=Route{}; r.amount=2; CHECK("invalid amount typed", e.addRoute(r).error==Error::InvalidAmount);
  r=Route{}; r.amount=std::numeric_limits<double>::quiet_NaN();
  CHECK("NaN amount typed", e.addRoute(r).error==Error::InvalidAmount);
  r=Route{}; r.attackMs=-1; CHECK("invalid timing typed", e.addRoute(r).error==Error::InvalidTiming);
  r=Route{}; r.threshold=1.5; CHECK("invalid threshold typed", e.addRoute(r).error==Error::InvalidThreshold);
  CHECK("no routes after rejects", e.routes().empty());
  // Modulation math: instant attack, exp curve, gate
  Engine m; m.setBase(Base{0.5,1,0.5,350,0});
  Route mr; mr.source=Source::Low; mr.target=Target::Intensity;
  mr.curve=Curve::Exp; mr.amount=0.4; mr.attackMs=0; mr.releaseMs=0;
  auto id=m.addRoute(mr).id;
  Features f; f.low=0.5; auto o=m.evaluate(f,0.025);
  CHECK("exp curve intensity", near(o.intensity,0.5+0.4*0.25,1e-9));
  Route hr; hr.source=Source::High; hr.target=Target::Hue; hr.amount=0.5;
  hr.attackMs=0; hr.releaseMs=0; m.addRoute(hr);
  f.high=1; o=m.evaluate(f,0.025);
  CHECK("hue wraps", near(o.hueDeg,80.0,1e-6));  // 350+90=440->80
  Route gr; gr.source=Source::Onset; gr.target=Target::Size; gr.amount=1;
  gr.attackMs=0; gr.releaseMs=0; gr.threshold=0.5; gr.gate=true; m.addRoute(gr);
  f.onset=0.4; o=m.evaluate(f,0.025);
  CHECK("gate below threshold zero", near(o.size,0.5));
  f.onset=0.75; o=m.evaluate(f,0.025);
  CHECK("gate rescale above threshold", near(o.size,1.0));  // .5+.5 clamped
  // Invert + bypass
  Engine iv; Route ir; ir.source=Source::Mid; ir.target=Target::Speed;
  ir.curve=Curve::Invert; ir.amount=0.4; ir.attackMs=0; ir.releaseMs=0;
  auto iid=iv.addRoute(ir).id; Features f2; f2.mid=0;
  CHECK("invert curve", near(iv.evaluate(f2,0.025).speedHz,1+0.4*5));
  CHECK("bypass zeroes", iv.setBypass(iid,true)==Error::Ok
        && near(iv.evaluate(f2,0.025).speedHz,1.0));
  CHECK("bypass unknown typed", iv.setBypass(999,true)==Error::RouteNotFound);
  CHECK("remove unknown typed", iv.removeRoute(999)==Error::RouteNotFound);
  CHECK("setAmount invalid typed", iv.setAmount(iid,5)==Error::InvalidAmount);
  // Smoothing attack/release asymmetry
  Engine sm; Route srt; srt.amount=1; srt.attackMs=10; srt.releaseMs=1000;
  sm.addRoute(srt); Features f3; f3.low=1;
  double v1=sm.evaluate(f3,0.025).intensity;
  f3.low=0; double v2=sm.evaluate(f3,0.025).intensity;
  CHECK("attack fast release slow", v1>0.85 && v2>v1-0.05);
  // Safety: strobe cap + ceiling + tighten-only
  Engine sf2; sf2.setBase(Base{0.9,1,0.5,0,30});
  Route st; st.source=Source::Beat; st.target=Target::StrobeGate;
  st.amount=1; st.attackMs=0; st.releaseMs=0; sf2.addRoute(st);
  Route it2; it2.amount=1; it2.attackMs=0; it2.releaseMs=0; sf2.addRoute(it2);
  Features f4; f4.beat=1; f4.low=1; auto so=sf2.evaluate(f4,0.025);
  CHECK("strobe hard cap 8Hz", so.strobeHz<=8.0&&so.strobeGate);
  CHECK("intensity ceiling 0.95", so.intensity<=0.95);
  CHECK("loosen rejected typed", sf2.tightenSafety(12,0.95)==Error::SafetyLoosen);
  CHECK("tighten ok", sf2.tightenSafety(4,0.8)==Error::Ok);
  so=sf2.evaluate(f4,0.025);
  CHECK("tightened caps enforced", so.strobeHz<=4.0&&so.intensity<=0.8);
  CHECK("re-loosen after tighten rejected", sf2.tightenSafety(8,0.8)==Error::SafetyLoosen);
  // NaN features / dt never propagate
  Engine ne; ne.resetDemo(); Features nf2;
  nf2.low=nf2.mid=nf2.high=std::numeric_limits<double>::quiet_NaN();
  auto no=ne.evaluate(nf2,std::numeric_limits<double>::quiet_NaN());
  CHECK("NaN features/dt safe output", std::isfinite(no.intensity)
        &&std::isfinite(no.hueDeg)&&std::isfinite(no.strobeHz));
  // Determinism: same sequence -> same hash; different -> different
  auto run=[&]{ Engine d; d.resetDemo(); std::uint64_t h=0;
    for(int i=0;i<200;i++) h=d.stepSim(0.025).hash; return h; };
  CHECK("deterministic hash replay", run()==run());
  Engine d1; d1.resetDemo(); auto h1=d1.stepSim(0.025).hash;
  Engine d2; d2.resetDemo(); d2.setAmount(1,0.1);
  CHECK("hash sensitive to amount", h1!=d2.stepSim(0.025).hash);
  // Demo preset + JSON + PCM feed e2e
  Engine demo; demo.resetDemo();
  CHECK("demo preset 5 routes", demo.routes().size()==5);
  for(int i=0;i<40;i++) demo.stepSim(0.025);
  auto j=demo.stateJson();
  CHECK("json labelled SIM + routes", j.find("\"simulated\":true")!=std::string::npos
        && j.find("strobeGate")!=std::string::npos && j.find("no capture")!=std::string::npos);
  auto po=demo.feedPcm(tone.data(),tone.size(),44100,0.025);
  CHECK("feedPcm e2e finite", std::isfinite(po.intensity)&&demo.lastFeatures().low>0);
  // C ABI
  void* h=lumen_audiomod_create_demo(); char buf[8192];
  CHECK("C ABI create+state", h&&lumen_audiomod_state_json(h,buf,sizeof buf)
        && std::string(buf).find("routes")!=std::string::npos);
  CHECK("C ABI step", lumen_audiomod_step_sim(h,0.025)==1);
  CHECK("C ABI invalid route -1 + error", lumen_audiomod_add_route(h,99,0,0,0.5,0,0,0,0)==-1
        && lumen_audiomod_last_error(h,buf,sizeof buf)
        && std::string(buf)=="invalid_source");
  CHECK("C ABI loosen rejected", lumen_audiomod_tighten_safety(h,20,1)==0);
  lumen_audiomod_destroy(h);
  std::printf("PASS %d/%d\n", total-failed, total);
  return failed?1:0;
}

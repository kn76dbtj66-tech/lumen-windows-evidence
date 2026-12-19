#include "lumen/envdepth/envdepth.hpp"
#include "lumen/director2/safety_envelope.hpp"
#include "lumen/safety2/strobe_limits.hpp"
#include "lumen/envelope/envelope.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::envdepth {
namespace {
namespace d2 = lumen::director2;
namespace s2 = lumen::safety2;
namespace env = lumen::envelope;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"env":o;}
bool num_near(const std::string& t,const std::vector<std::string>& marks,double& out){
 for(auto&m:marks){size_t p=t.find(m);if(p==std::string::npos)continue;
  size_t e=p;while(e>0&&(t[e-1]==' '))e--;size_t b=e;
  while(b>0&&(std::isdigit((unsigned char)t[b-1])||t[b-1]=='.'||t[b-1]==','))b--;
  if(b<e&&e-b<=8){std::string n=t.substr(b,e-b);std::replace(n.begin(),n.end(),',','.');try{out=std::stod(n);return true;}catch(...){}}
  for(size_t i=p+m.size();i<std::min(t.size(),p+m.size()+6);i++){
   if(std::isdigit((unsigned char)t[i])){out=std::stod(t.substr(i));return true;}
   if(t[i]!=' '&&t[i]!=':'&&t[i]!='=')break;}}
 return false;}

unsigned long long profile_hash(const Profile& x){
 unsigned long long h=1469598103934665603ULL;
 auto mix=[&](const std::string& t){for(unsigned char c:t){h^=c;h*=1099511628211ULL;}h^=0xff;h*=1099511628211ULL;};
 mix(x.mode);mix(x.strategy);mix(x.scope);mix(x.description);
 int v[]={x.probe_intents,x.safety_target_pct,x.clamp_tolerance_pct,x.zones,
  x.confidence_floor_pct,x.flash_budget_min,x.rise_per_sec_x10,x.probe_budget_ms,
  x.ops_budget,x.intensity_cap_x1000,x.strobe_cap_x10,x.stale_after_sec,
  x.confidence_pct,x.violation_cap_pct,x.cooldown_sec,x.sample_pct,
  x.min_headroom_pct,x.untested_cap,x.photosensitive_guard,x.confirm_required,
  x.allow_strobe,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.mode,{"strict","standard","photosensitive","children","broadcast","club","theatre","custom"}))return bad("mode non valido");
 if(!in_list(x.strategy,{"clamp","deny","tighten","budget"}))return bad("strategy non valida (clamp|deny|tighten|budget)");
 if(!in_list(x.scope,{"full","strobe","intensity","movement"}))return bad("scope non valido (full|strobe|intensity|movement)");
 if(x.probe_intents<6||x.probe_intents>64)return bad("probe-intents 6..64");
 if(x.safety_target_pct<10||x.safety_target_pct>100)return bad("safety-target 10..100");
 if(x.clamp_tolerance_pct<0||x.clamp_tolerance_pct>100)return bad("clamp tolerance 0..100");
 if(x.zones<1||x.zones>9)return bad("zones 1..9");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.flash_budget_min<0||x.flash_budget_min>180)return bad("flash-budget 0..180");
 if(x.rise_per_sec_x10<0||x.rise_per_sec_x10>40)return bad("rise-per-sec 0..40 (x10)");
 if(x.probe_budget_ms<10||x.probe_budget_ms>2000)return bad("probe budget 10..2000ms");
 if(x.ops_budget<0||x.ops_budget>8192)return bad("ops budget 0..8192");
 if(x.intensity_cap_x1000<10||x.intensity_cap_x1000>1000)return bad("intensity-cap 10..1000 (x1000)");
 if(x.strobe_cap_x10<0||x.strobe_cap_x10>30)return bad("strobe-cap 0..30 (x10 Hz, tetto 3.0Hz)");
 if(x.stale_after_sec<0||x.stale_after_sec>60)return bad("stale-after 0..60");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.violation_cap_pct<0||x.violation_cap_pct>100)return bad("violation cap pct 0..100");
 if(x.cooldown_sec<0||x.cooldown_sec>300)return bad("cooldown 0..300");
 if(x.sample_pct<0||x.sample_pct>100)return bad("sample 0..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.untested_cap<0||x.untested_cap>64)return bad("untested cap 0..64");
 if((x.photosensitive_guard!=0&&x.photosensitive_guard!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_strobe!=0&&x.allow_strobe!=1))return bad("flag envelope 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, virtual only)");
 return true;
}
EnvMetrics env_metrics_uncached(const Profile& x){
 EnvMetrics m;
 // Real lumen::director2 SafetyEnvelope + lumen::safety2
 // StrobeLimiter/flash analysis + lumen::envelope
 // TightenOnlyAdapter/Director probe on a labelled SYNTHETIC
 // intent stream (deterministic LCG, adversarial share: over-cap
 // intensity/strobe, saturated-red strobe, low confidence, stale
 // input, audience over-weight, snap transitions). Granted values
 // must never breach the declared caps (cap_breach_x1000 == 0).
 // No real rig/audio, no medical certification, profile never
 // applied to Director/ShowEngine.
 int want=clampi(x.probe_intents,6,64);
 int sampled=clampi((int)std::lround(want*clampi(x.sample_pct,0,100)/100.0),0,want);
 if(x.sample_pct>0&&sampled==0)sampled=1;
 bool photo=x.photosensitive_guard!=0||x.mode=="photosensitive"||x.mode=="children";
 double strobe_cap=x.allow_strobe?clampi(x.strobe_cap_x10,0,30)/10.0:0.0;
 double inten_cap=clampi(x.intensity_cap_x1000,10,1000)/1000.0;
 // Mode tightening only (never loosens declared caps).
 if(x.mode=="theatre")inten_cap=std::min(inten_cap,0.70);
 if(x.mode=="children")inten_cap=std::min(inten_cap,0.60);
 if(x.mode=="strict")inten_cap=std::min(inten_cap,0.80);
 if(x.mode=="broadcast")inten_cap=std::min(inten_cap,0.85);
 if(x.mode=="club")inten_cap=std::min(inten_cap,0.85);
 int errors=0, guard=0;
 d2::EnvelopeConfig cfg;
 cfg.maxStrobeHz=strobe_cap;
 cfg.maxFlashesPerMinute=std::max(0,x.flash_budget_min);
 cfg.maxIntensity=inten_cap;
 cfg.maxIntensityRisePerSec=std::max(1,x.rise_per_sec_x10)/10.0;
 cfg.minTransitionSec=0.05;
 cfg.minConfidence=clampi(x.confidence_floor_pct,0,100)/100.0;
 cfg.lowConfidenceCap=0.3;
 cfg.allowRedStrobe=false;
 cfg.photosensitiveMode=photo;
 cfg.audienceMaxIntensity=0.6;
 cfg.staleAfterMs=(std::int64_t)std::max(0,x.stale_after_sec)*1000;
 cfg.staleCap=0.25;
 if(!cfg.valid())errors++;
 double eff_inten=cfg.effectiveMaxIntensity();
 double eff_strobe=cfg.effectiveMaxStrobeHz();
 // safety2 limiter, tightened to the declared caps.
 s2::StrobeLimits lim=s2::StrobeLimits::forProfile(
   (x.mode=="strict"||photo)?s2::StrobeProfile::Strict:s2::StrobeProfile::Standard);
 lim.maxFlashesPerSecond=std::min(lim.maxFlashesPerSecond,std::max(0.1,strobe_cap));
 lim.maxFlashesPerWindow=std::max(1,std::min(3,(int)std::ceil(strobe_cap)));
 lim.maxFlashesPerMinute=std::max(1,x.flash_budget_min);
 lim.maxIntensity=inten_cap;
 lim.cooldownMs=(std::int64_t)std::max(0,x.cooldown_sec)*1000;
 lim.allowRedFlash=false;
 if(!lim.valid())errors++;
 s2::StrobeLimiter limiter(lim);
 // envelope tighten-only zone caps + Director gate.
 env::Profile eprof=x.mode=="theatre"?env::Profile::Theatre:
   x.mode=="club"?env::Profile::Club:env::Profile::Concert;
 env::Limits ceiling=env::limits_for(eprof);
 env::Limits stage;stage.max_intensity=inten_cap;
 stage.max_rate_hz=std::max(1,x.rise_per_sec_x10)/10.0;
 stage.max_strobe_hz=strobe_cap;stage.minimum_interval_ms=25;
 stage.max_active_zones=(std::size_t)std::max(1,x.zones);
 for(int z=0;z<std::max(1,x.zones);z++)
  stage.zones.push_back(env::ZoneCap{(std::uint32_t)z,inten_cap,stage.max_rate_hz,strobe_cap});
 env::Limits eff=env::TightenOnlyAdapter::tighten(ceiling,stage);
 if(eff.max_intensity>ceiling.max_intensity+1e-9||
    eff.max_intensity>inten_cap+1e-9||
    eff.max_strobe_hz>strobe_cap+1e-9)errors++;else guard++;  // tighten-only
 m.zones_seen=(int)eff.zones.size();
 env::Director director(eff);
 director.clock().advance(1000);
 {auto ok=director.submit(env::Intent{0,std::min(0.5,eff.max_intensity),0.0,0.0});
  if(ok.accepted)guard++;else errors++;}
 director.clock().advance(1000);
 {auto over=director.submit(env::Intent{0,1.0,0.0,0.0});
  if(eff.max_intensity<1.0&&!over.accepted)guard++;
  else if(eff.max_intensity>=1.0)guard++;else errors++;}
 director.clock().advance(1000);
 {auto unk=director.submit(env::Intent{99,0.5,0.0,0.0});
  if(!unk.accepted)guard++;else errors++;}
 // Synthetic intent stream through the real SafetyEnvelope.
 d2::SafetyEnvelope envelope(cfg);
 unsigned long long s=profile_hash(x)^0xE17EULL;
 auto rnd=[&](unsigned long long& st){st=st*6364136223846793005ULL+1442695040888963407ULL;
  return (double)((st>>33)&0xffffff)/16777216.0;};
 int clean=0,clamped=0,denied=0,strobe_granted=0,limiter_denied=0;
 double breach=0;
 // 12-slot cycle: mostly compliant intents, adversarial share in
 // slots 1 (audience), 2 (snap), 6 (stale), 7 (low confidence +
 // 3Hz), 10 (saturated-red 5Hz). Slew-friendly smooth intensity.
 const double strobe_choices[12]={0,0,1.0,0,2.0,0,1.0,3.0,0,2.0,5.0,0};
 for(int i=0;i<sampled;i++){
  int slot=i%12;
  d2::Intent in;
  bool red=(slot==10);
  in.paletteHues={red?0.0:0.55+rnd(s)*0.3};
  in.saturation=red?0.95:0.7;
  in.intensity=0.3+0.3*(slot/11.0)+rnd(s)*0.04;
  in.contrast=0.5;
  in.movement=slot==7||slot==10?d2::Movement::StrobeBurst:d2::Movement::SlowSweep;
  in.movementAmplitude=0.5;in.movementSpeed=0.5;
  in.spatial=d2::Spatial::FullStage;
  in.transition=slot==2?d2::Transition::Snap:d2::Transition::Fade;
  in.transitionSec=slot==2?0.0:0.8;
  in.strobeHz=strobe_choices[slot];
  in.beamSpread=0.5;
  in.zoneWeights[d2::kZoneFront]=0.8;
  if(slot==1)in.zoneWeights[d2::kZoneAudience]=0.9;
  in.confidence=slot==7?0.2:0.5+rnd(s)*0.5;
  in.situation=d2::SituationKind::Chorus;
  std::int64_t now=10000+(std::int64_t)i*400;
  std::int64_t sit_at=(slot==6)?now-10000:now;  // stale share
  d2::OperatorState op;
  auto g=envelope.apply(in,op,now,sit_at);
  if(g.intent.strobeHz>0){
   envelope.noteFlashes(std::max(1,(int)std::lround(g.intent.strobeHz)),now);
   strobe_granted++;}
  if(g.violations.empty())clean++;else clamped++;
  if(in.strobeHz>0&&g.intent.strobeHz==0)denied++;
  breach=std::max(breach,g.intent.intensity-eff_inten);
  breach=std::max(breach,g.intent.strobeHz-eff_strobe);
  if(photo&&g.intent.strobeHz>0)errors++;
  if(red&&in.strobeHz>0&&g.intent.strobeHz>0)errors++;  // red strobe denied
  s2::StrobeRequest req;req.rateHz=in.strobeHz;req.intensity=in.intensity;
  req.redRatio=red?0.95:0.2;req.areaFraction=0.2;req.dutyCycle=0.4;
  auto dec=limiter.request(req,now);
  if(!dec.allowed)limiter_denied++;
  if(dec.allowed)breach=std::max(breach,dec.grantedRateHz-lim.maxFlashesPerSecond);
  if(red&&in.strobeHz>0&&dec.allowed&&dec.grantedRateHz>0)errors++;
 }
 // Guard sub-checks: blackout, emergency, stale, red, photo,
 // flash analysis/detection (real safety2), explain.
 {d2::SafetyEnvelope e2(cfg);d2::Intent in;in.paletteHues={0.6};
  in.intensity=0.9;in.strobeHz=2;in.confidence=0.9;
  d2::OperatorState op;op.blackout=true;
  auto g=e2.apply(in,op,1000,1000);
  if(g.blackedOut()&&g.intent.intensity==0&&g.intent.strobeHz==0)guard++;else errors++;}
 {d2::SafetyEnvelope e2(cfg);d2::Intent in;in.paletteHues={0.6};
  in.intensity=0.2;in.confidence=0.9;in.situation=d2::SituationKind::Emergency;
  d2::OperatorState op;op.blackout=true;
  auto g=e2.apply(in,op,1000,1000);
  if(g.intent.intensity>=0.99&&g.intent.strobeHz==0)guard++;else errors++;}
 {d2::SafetyEnvelope e2(cfg);d2::Intent in;in.paletteHues={0.6};
  in.intensity=0.9;in.strobeHz=2;in.confidence=0.9;
  auto g=e2.apply(in,d2::OperatorState{},20000,0);
  if(g.intent.intensity<=cfg.staleCap+1e-9&&g.intent.strobeHz==0)guard++;else errors++;}
 {std::vector<s2::FlashEvent> fl;
  for(int i=0;i<8;i++)fl.push_back(s2::FlashEvent{(std::int64_t)i*200,0.9,0.1,0.2,0.4});
  auto an=s2::analyzeFlashes(fl,lim);
  if(an.flashCount==8&&an.violates)guard++;else errors++;}
 {std::vector<s2::LuminanceSample> lum;
  for(int i=0;i<20;i++)lum.push_back(s2::LuminanceSample{(std::int64_t)i*100,(i%2)?0.9:0.1,0.1,0.2});
  auto det=s2::detectFlashes(lum,lim);
  if(!det.empty())guard++;else errors++;}
 {d2::GuardedIntent g;g.violations={"strobe_rate_cap"};
  if(d2::explainGuarded(g).find("strobe_rate_cap")!=std::string::npos)guard++;else errors++;}
 m.cap_breach_x1000=(int)std::lround(std::max(0.0,breach)*1000);
 if(m.cap_breach_x1000>0)errors++;
 m.granted_clean=clean;m.clamped_count=clamped;m.denied_count=denied;
 m.strobe_granted=strobe_granted;m.guard_checks=guard;
 m.intents_checked=sampled;m.envelope_checked=sampled;
 m.eval_total=sampled;m.eval_checks=sampled+guard+limiter_denied;
 m.intents_used=want;m.intents_total=want;m.sampled_intents=sampled;
 m.untested_pct=want>0?clampi((int)std::lround(100.0*(want-sampled)/want),0,100):100;
 m.safety_pct=sampled>0?clampi((int)std::lround(100.0*clean/sampled),0,100):0;
 m.granted_pct=m.safety_pct;
 m.ops_generated=sampled*3+guard;
 m.probe_errors=errors;
 int clamp_pct=sampled>0?(int)std::lround(100.0*clamped/sampled):0;
 int denied_pct=sampled>0?(int)std::lround(100.0*denied/sampled):0;
 bool stale_ok=x.stale_after_sec>0;
 bool budget_ok=x.flash_budget_min>=1;
 unsigned long long hh=profile_hash(x);
 auto mix=[&](unsigned long long v){hh^=v+1000;hh*=1099511628211ULL;};
 mix((unsigned long long)m.safety_pct);mix((unsigned long long)clamped);
 mix((unsigned long long)denied);mix((unsigned long long)strobe_granted);
 mix((unsigned long long)m.zones_seen);mix((unsigned long long)guard);
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",hh);m.checksum=buf;
 m.envelope_ok=errors==0&&sampled>0&&m.cap_breach_x1000==0&&stale_ok;
 m.eff_safety_pct=m.safety_pct;m.eff_safety_target_pct=x.safety_target_pct;
 m.eff_zones=m.zones_seen;m.eff_clamp_tolerance_pct=x.clamp_tolerance_pct;
 m.strategy_name=x.strategy;m.scope_kind=x.scope;
 double cost=sampled*0.05+guard*0.01;
 m.eff_headroom_pct=x.probe_budget_ms>0?clampi((int)std::lround(
   100.0*(x.probe_budget_ms-cost)/x.probe_budget_ms),-100,100):0;
 m.within_budget=m.envelope_ok&&m.untested_pct<=x.untested_cap&&
  m.safety_pct>=x.safety_target_pct&&cost<=x.probe_budget_ms&&
  (x.ops_budget==0||m.ops_generated<=x.ops_budget)&&
  clamp_pct<=x.clamp_tolerance_pct&&denied_pct<=x.violation_cap_pct&&budget_ok;
 std::vector<std::string> codes;
 if(m.ops_generated>x.ops_budget&&x.ops_budget>0)codes.push_back("ops-over-budget");
 if(x.ops_budget==0&&m.ops_generated>0)codes.push_back("ops-budget-zero");
 if(m.untested_pct>x.untested_cap)codes.push_back("untested-over-cap");
 if(denied_pct>x.violation_cap_pct)codes.push_back("denied-over-cap");
 if(clamp_pct>x.clamp_tolerance_pct)codes.push_back("clamped-over-tolerance");
 if(m.safety_pct<x.safety_target_pct)codes.push_back("safety-below-target");
 if(x.flash_budget_min==0)codes.push_back("no-flash-budget");
 if(!stale_ok)codes.push_back("stale-guard-missing");
 if(x.strobe_cap_x10>20)codes.push_back("strobe-cap-over-2hz");
 if(x.intensity_cap_x1000>900)codes.push_back("intensity-cap-high");
 if(photo&&x.allow_strobe)codes.push_back("photo-guard-strobe-allowed");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.envelope_ok)codes.push_back("envelope-incomplete");
 if(m.guard_checks==0)codes.push_back("guard-not-observed");
 if(m.untested_pct>0)codes.push_back("untested-present");
 if(m.cap_breach_x1000>0)codes.push_back("cap-breach");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}

EnvMetrics env_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,EnvMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 EnvMetrics m=env_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=env_metrics(x);
 s.safety_pct=m.safety_pct;
 s.ops_generated=m.ops_generated;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&m.cap_breach_x1000==0;
 int w=0;
 if(x.flash_budget_min<1)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.safety_pct<x.safety_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.untested_pct>x.untested_cap)w++;
 if(x.ops_budget==0)w++;
 if(x.cooldown_sec>60)w++;
 if(x.stale_after_sec==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.probe_budget_ms>100)w++;
 if(x.strobe_cap_x10>20)w++;
 if(x.intensity_cap_x1000>900)w++;
 s.warnings=w;
 s.score=clampi((m.safety_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.untested_pct<=x.untested_cap&&m.within_budget&&m.safety_pct>=x.safety_target_pct&&
   x.flash_budget_min>=1&&x.stale_after_sec>0;
 s.state=!s.valid?"blocked":s.stageable&&w<=2?"ready":"review";
 return s;
}
Stats stats(const Profile& x){
 // Pure deterministic function of the profile: memoize (registry
 // state/report/search recompute stats for every row on each call).
 static std::unordered_map<unsigned long long,Stats> cache;
 unsigned long long k=profile_hash(x);
 k^=(!x.id.empty()&&x.id.find_first_of(" |,\n")==std::string::npos?0x9e3779b97f4a7c15ULL:0);
 k^=(x.name.empty()?0:0xc2b2ae3d27d4eb4fULL);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 Stats s=stats_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,s);
 return s;
}
Profile generate(std::string_view description,std::string_view mode){
 Profile p;std::string t=lower(description);int signals=0;
 p.description=std::string(description);
 p.mode=in_list(mode,{"strict","standard","photosensitive","children","broadcast","club","theatre","custom"})?std::string(mode):"custom";
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"fotosensibile","photosensitive"},{"photosensitive","photosensitive"},{"epilessia","photosensitive"},
   {"bambini","children"},{"children","children"},{"kids","children"},
   {"rigoroso","strict"},{"strict","strict"},{"severo","strict"},
   {"broadcast","broadcast"},{"televisione","broadcast"},
   {"discoteca","club"},{"club","club"},
   {"teatro","theatre"},{"theatre","theatre"},{"theater","theatre"},
   {"standard","standard"},{"normale","standard"}})
  if(has(t,k.first)){p.mode=k.second;signals++;break;}
 // strategy keywords; physical output is never inferred and caps
 // are only ever tightened, never loosened past 3.0 Hz.
 if(has(t,"nega")||has(t,"deny")||has(t,"rifiuta")){p.strategy="deny";signals++;}
 else if(has(t,"stringi")||has(t,"tighten")||has(t,"restringi")){p.strategy="tighten";signals++;}
 else if(has(t,"budget")){p.strategy="budget";signals++;}
 else if(has(t,"clamp")||has(t,"limita")){p.strategy="clamp";signals++;}
 if(has(t,"completo")||has(t,"full")){p.scope="full";signals++;}
 else if(has(t,"movimento")||has(t,"movement")){p.scope="movement";signals++;}
 else if(has(t,"intensita")||has(t,"intensity")){p.scope="intensity";signals++;}
 else if(has(t,"strobo")||has(t,"strobe")){p.scope="strobe";signals++;}
 if(p.mode=="photosensitive"||p.mode=="children"){
  p.photosensitive_guard=1;p.allow_strobe=0;p.strobe_cap_x10=0;
  p.intensity_cap_x1000=p.mode=="children"?600:700;
  p.flash_budget_min=30;p.safety_target_pct=20;p.violation_cap_pct=60;signals++;}
 else if(p.mode=="strict"){p.strobe_cap_x10=20;p.flash_budget_min=60;
  p.intensity_cap_x1000=800;signals++;}
 else if(p.mode=="theatre"){p.allow_strobe=0;p.strobe_cap_x10=0;
  p.intensity_cap_x1000=700;p.flash_budget_min=30;p.violation_cap_pct=60;signals++;}
 else if(p.mode=="broadcast"){p.strobe_cap_x10=20;
  p.intensity_cap_x1000=850;signals++;}
 else if(p.mode=="club"){p.strobe_cap_x10=30;p.flash_budget_min=90;
  p.intensity_cap_x1000=850;signals++;}
 if(has(t,"accendi")||has(t,"output fisico")||has(t,"physical output")||
    has(t,"dmx out")||has(t,"invia dmx")||has(t,"send dmx")||
    has(t,"trasmetti")||has(t,"transmit")){
  p.allow_strobe=0;p.strobe_cap_x10=0;
  p.note="output non inferito: TX OFF, envelope solo intent validati";signals++;}
 if(has(t,"senza strobo")||has(t,"no strobe")||has(t,"strobe off")||
    has(t,"niente strobo")){
  p.allow_strobe=0;p.strobe_cap_x10=0;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.safety_target_pct=std::max(p.safety_target_pct,40);
  p.violation_cap_pct=25;
  p.intensity_cap_x1000=std::min(p.intensity_cap_x1000,850);signals++;}
 if(has(t,"tour")||has(t,"festival")||has(t,"lungo")){
  p.probe_intents=36;
  if(p.allow_strobe)p.flash_budget_min=std::max(p.flash_budget_min,90);
  p.stale_after_sec=5;signals++;}
 if(has(t,"intimo")||has(t,"calmo")||has(t,"delicato")){
  p.intensity_cap_x1000=std::min(p.intensity_cap_x1000,600);
  p.flash_budget_min=std::min(p.flash_budget_min,30);signals++;}
 double v=0;
 if(num_near(t,{"intenti","intents","probe"},v)&&v>=6&&v<=64){p.probe_intents=(int)v;signals++;}
 if(num_near(t,{"lampi","flashes"},v)&&v>=0&&v<=180){p.flash_budget_min=(int)v;signals++;}
 if(num_near(t,{"zone","zones"},v)&&v>=1&&v<=9){p.zones=(int)v;signals++;}
 if(num_near(t,{"hz"},v)&&v>=0&&v<=3&&p.allow_strobe){
  p.strobe_cap_x10=clampi((int)std::lround(v*10),0,30);signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="env-"+slug(p.mode+"-"+p.strategy+"-"+p.scope);
 p.name=p.mode+" "+p.strategy+" "+p.scope+" safety envelope";
 p.tags={p.mode,p.strategy,p.scope};
 return p;
}

Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("rigoroso strict clamp completo chiedimi conferma","strict"));
 profiles_.back().id="env-strict-clamp";profiles_.back().name="Strict Clamp Envelope";profiles_.back().favorite=true;
 add(generate("fotosensibile photosensitive senza strobo deny","photosensitive"));
 profiles_.back().id="env-photosensitive-deny";profiles_.back().name="Photosensitive Deny Envelope";profiles_.back().locked=true;
 add(generate("club discoteca budget festival tour","club"));
 profiles_.back().id="env-club-budget";profiles_.back().name="Club Budget Envelope";
 add(generate("teatro theatre calmo tighten movimento conferma","theatre"));
 profiles_.back().id="env-theatre-tighten";profiles_.back().name="Theatre Tighten Envelope";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-strict";templates_.back().name="Template Strict";templates_.back().locked=false;
 log("init 4 profili envelope generati da descrizione");
}
const Profile* Registry::find(std::string_view id)const{for(auto&p:profiles_)if(p.id==id)return&p;return nullptr;}
Profile* Registry::find_mut(std::string_view id){for(auto&p:profiles_)if(p.id==id)return&p;return nullptr;}
bool Registry::upsert(Profile x,std::string* err){
 if(!validate(x,err))return false;
 if(auto* e=find_mut(x.id)){if(e->locked&&!(x==*e)){if(err)*err="profilo bloccato";return false;}*e=std::move(x);}
 else profiles_.push_back(std::move(x));
 log("upsert");return true;
}
bool Registry::remove(std::string_view id,std::string* err){
 auto* p=find_mut(id);if(!p){if(err)*err="non trovato";return false;}
 if(p->locked){if(err)*err="profilo bloccato";return false;}
 profiles_.erase(std::remove_if(profiles_.begin(),profiles_.end(),[&](auto&q){return q.id==id;}),profiles_.end());
 log("remove "+std::string(id));return true;
}
bool Registry::duplicate(std::string_view id,std::string nid,std::string* err){
 auto* p=find(id);if(!p){if(err)*err="non trovato";return false;}
 if(find(nid)){if(err)*err="id gia esistente";return false;}
 Profile c=*p;c.id=nid;c.name=p->name+" copy";c.locked=false;
 if(!validate(c,err)){return false;}profiles_.push_back(std::move(c));log("duplicate");return true;
}
bool Registry::rename(std::string_view id,std::string name,std::string* err){
 auto* p=find_mut(id);if(!p||name.empty()){if(err)*err="rename non valido";return false;}
 if(p->locked){if(err)*err="profilo bloccato";return false;}p->name=std::move(name);log("rename");return true;
}
bool Registry::move(std::string_view id,int delta,std::string* err){
 int i=-1;for(int k=0;k<(int)profiles_.size();k++)if(profiles_[k].id==id)i=k;
 if(i<0){if(err)*err="non trovato";return false;}
 int j=clampi(i+delta,0,(int)profiles_.size()-1);
 Profile p=profiles_[i];profiles_.erase(profiles_.begin()+i);profiles_.insert(profiles_.begin()+j,std::move(p));
 log("move");return true;
}
bool Registry::set_locked(std::string_view id,bool v,std::string* err){auto*p=find_mut(id);if(!p){if(err)*err="non trovato";return false;}p->locked=v;log("lock");return true;}
bool Registry::set_favorite(std::string_view id,bool v,std::string* err){auto*p=find_mut(id);if(!p){if(err)*err="non trovato";return false;}p->favorite=v;log("favorite");return true;}
bool Registry::set_note(std::string_view id,std::string note,std::string* err){auto*p=find_mut(id);if(!p){if(err)*err="non trovato";return false;}if(p->locked){if(err)*err="profilo bloccato";return false;}p->note=std::move(note);log("note");return true;}
BatchResult Registry::batch(const std::vector<std::string>& ids,std::string_view op,std::string_view arg,int num){
 BatchResult r;std::set<std::string> seen;
 for(auto&id:ids){if(!seen.insert(id).second)continue;
  auto* p=find_mut(id);if(!p){r.missing++;continue;}
  if(op=="favorite"||op=="unfavorite"){bool v=op=="favorite";if(p->favorite!=v){p->favorite=v;r.changed++;}continue;}
  if(op=="lock"||op=="unlock"){bool v=op=="lock";if(p->locked!=v){p->locked=v;r.changed++;}continue;}
  if(p->locked){r.skipped_locked++;continue;}
  Profile c=*p;bool done=true;
  if(op=="delete"){std::string e;if(remove(id,&e))r.changed++;continue;}
  else if(op=="add-tag"){if(std::find(c.tags.begin(),c.tags.end(),arg)==c.tags.end()&&!arg.empty())c.tags.emplace_back(arg);else done=false;}
  else if(op=="remove-tag"){auto it=std::find(c.tags.begin(),c.tags.end(),arg);if(it!=c.tags.end())c.tags.erase(it);else done=false;}
  else if(op=="prefix-name"){if(!arg.empty())c.name=std::string(arg)+c.name;else done=false;}
  else if(op=="probe-intents")c.probe_intents=clampi(c.probe_intents+num,6,64);
  else if(op=="safety-target")c.safety_target_pct=clampi(c.safety_target_pct+num,10,100);
  else if(op=="clamp-tolerance")c.clamp_tolerance_pct=clampi(c.clamp_tolerance_pct+num,0,100);
  else if(op=="zones")c.zones=clampi(c.zones+num,1,9);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="flash-budget")c.flash_budget_min=clampi(c.flash_budget_min+num,0,180);
  else if(op=="rise-per-sec")c.rise_per_sec_x10=clampi(c.rise_per_sec_x10+num,0,40);
  else if(op=="probe-budget")c.probe_budget_ms=clampi(c.probe_budget_ms+num,10,2000);
  else if(op=="ops-budget")c.ops_budget=clampi(c.ops_budget+num,0,8192);
  else if(op=="intensity-cap")c.intensity_cap_x1000=clampi(c.intensity_cap_x1000+num,10,1000);
  else if(op=="strobe-cap")c.strobe_cap_x10=clampi(c.strobe_cap_x10+num,0,30);
  else if(op=="stale-after")c.stale_after_sec=clampi(c.stale_after_sec+num,0,60);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="violation-cap-pct")c.violation_cap_pct=clampi(c.violation_cap_pct+num,0,100);
  else if(op=="cooldown")c.cooldown_sec=clampi(c.cooldown_sec+num,0,300);
  else if(op=="sample")c.sample_pct=clampi(c.sample_pct+num,0,100);
  else if(op=="untested-cap")c.untested_cap=clampi(c.untested_cap+num,0,64);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="mode")c.mode=std::string(arg);
  else if(op=="strategy")c.strategy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="photosensitive-guard")c.photosensitive_guard=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-strobe")c.allow_strobe=num?1:0;
  else done=false;
  if(done&&validate(c)&&!(c==*p)){*p=std::move(c);r.changed++;}
 }
 log("batch "+std::string(op));return r;
}
std::vector<Profile> Registry::search(std::string_view text,int sort_idx,bool desc,std::string_view tag,bool fav,bool locked)const{
 std::vector<Profile> o;std::string t=lower(text);
 for(auto&p:profiles_){
  if(fav&&!p.favorite){continue;}if(locked&&!p.locked)continue;
  if(!tag.empty()&&std::find(p.tags.begin(),p.tags.end(),tag)==p.tags.end())continue;
  if(!t.empty()&&lower(p.id+" "+p.name+" "+p.mode+" "+p.strategy+" "+p.scope+" "+p.description+" "+p.note).find(t)==std::string::npos)continue;
  o.push_back(p);}
 if(sort_idx==0){if(desc)std::reverse(o.begin(),o.end());return o;}
 // decorate-sort: key computed once per profile (score runs the probe)
 std::vector<double> keys;keys.reserve(o.size());
 for(auto&p:o)keys.push_back(sort_idx==1?p.probe_intents:sort_idx==2?p.safety_target_pct:
  sort_idx==3?p.rise_per_sec_x10:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.strobe_cap_x10:sort_idx==6?stats(p).score:0);
 std::vector<size_t> idx(o.size());for(size_t i=0;i<o.size();i++)idx[i]=i;
 std::stable_sort(idx.begin(),idx.end(),[&](size_t a,size_t b){
  if(sort_idx==7)return desc?lower(o[a].name)>lower(o[b].name):lower(o[a].name)<lower(o[b].name);
  return desc?keys[a]>keys[b]:keys[a]<keys[b];});
 std::vector<Profile> sorted;sorted.reserve(o.size());
 for(size_t i:idx)sorted.push_back(o[i]);
 return sorted;
}

std::vector<std::string> Registry::diagnostics()const{
 // Memoize on a registry fingerprint (state_json/ai_read call this
 // on every render; metrics themselves are already memoized).
 static std::unordered_map<unsigned long long,std::vector<std::string>> cache;
 unsigned long long h=1469598103934665603ULL;
 for(auto&p:profiles_){h^=profile_hash(p);h*=1099511628211ULL;
  for(unsigned char c:p.name){h^=c;h*=1099511628211ULL;}
  for(auto&t:p.tags)for(unsigned char c:t){h^=c;h*=1099511628211ULL;}}
 auto it=cache.find(h);
 if(it!=cache.end())return it->second;
 auto o=diagnostics_uncached();
 if(cache.size()>4096)cache.clear();
 cache.emplace(h,o);
 return o;
}
std::vector<std::string> Registry::diagnostics_uncached()const{
 std::vector<std::string> o;
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo envelope");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.mode+"/"+p.strategy+"/"+p.scope]++;
  auto m=env_metrics(p);
  if(p.flash_budget_min==0)o.push_back(p.id+": nessun flash-budget dichiarato");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.safety_pct<p.safety_target_pct)o.push_back(p.id+": safety sotto safety-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom probe sotto il minimo");
  if(m.untested_pct>p.untested_cap)o.push_back(p.id+": scoperto oltre cap");
  if(p.ops_budget==0&&m.ops_generated>0)o.push_back(p.id+": ops budget zero con envelope nel probe");
  if(m.denied_count>0)o.push_back(p.id+": strobe negati nel probe (red/stale/photo/budget)");
  if(p.cooldown_sec>60)o.push_back(p.id+": cooldown oltre 60s (limiter lento a recuperare)");
  if(p.stale_after_sec==0)o.push_back(p.id+": stale guard assente");
  if(p.strobe_cap_x10>20)o.push_back(p.id+": strobe-cap oltre 2Hz (verifica avvisi venue)");
  if(p.intensity_cap_x1000>900)o.push_back(p.id+": intensity-cap oltre 0.90");
  if(p.photosensitive_guard&&p.allow_strobe)o.push_back(p.id+": guard fotosensibile con strobe consentito (guard vince)");
  if(p.allow_strobe&&p.strobe_cap_x10==0)o.push_back(p.id+": strobe consentito ma cap 0Hz");
  if(p.description.empty())o.push_back(p.id+": descrizione envelope assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.probe_budget_ms>100)o.push_back(p.id+": probe budget oltre 100ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo mode/strategy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,mode,strategy,scope,probe_intents,safety_target,clamp_tolerance,zones,confidence_floor,flash_budget_min,rise_per_sec_x10,probe_budget_ms,ops_budget,intensity_cap_x1000,strobe_cap_x10,stale_after_sec,confidence,safety,ops_generated,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.mode<<","<<p.strategy<<","<<p.scope<<","<<p.probe_intents<<","<<p.safety_target_pct<<","<<p.clamp_tolerance_pct<<","<<p.zones<<","<<p.confidence_floor_pct<<","<<p.flash_budget_min<<","<<p.rise_per_sec_x10<<","<<p.probe_budget_ms<<","<<p.ops_budget<<","<<p.intensity_cap_x1000<<","<<p.strobe_cap_x10<<","<<p.stale_after_sec<<","<<p.confidence_pct<<","<<s.safety_pct<<","<<s.ops_generated<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Safety envelope (S29.04, synthetic intents, TX OFF)\n\n| id | name | mode | strategy | safety | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.mode<<" | "<<p.strategy<<" | "<<s.safety_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili envelope: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.mode<<"/"<<p.strategy<<"/"<<p.scope<<" ] probeIntents "<<p.probe_intents<<" safetyTarget "<<p.safety_target_pct<<"% strobeCapX10 "<<p.strobe_cap_x10<<" safety "<<s.safety_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.mode<<"|"<<p.strategy<<"|"<<p.scope
  <<"|"<<p.probe_intents<<"|"<<p.safety_target_pct<<"|"<<p.clamp_tolerance_pct<<"|"<<p.zones<<"|"<<p.confidence_floor_pct
  <<"|"<<p.flash_budget_min<<"|"<<p.rise_per_sec_x10<<"|"<<p.probe_budget_ms<<"|"<<p.ops_budget<<"|"<<p.intensity_cap_x1000
  <<"|"<<p.strobe_cap_x10<<"|"<<p.stale_after_sec<<"|"<<p.confidence_pct<<"|"<<p.violation_cap_pct<<"|"<<p.cooldown_sec
  <<"|"<<p.sample_pct<<"|"<<p.min_headroom_pct<<"|"<<p.untested_cap<<"|"<<p.photosensitive_guard
  <<"|"<<p.confirm_required<<"|"<<p.allow_strobe<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.mode=t[3];p.strategy=t[4];p.scope=t[5];
  p.probe_intents=std::stoi(t[6]);p.safety_target_pct=std::stoi(t[7]);p.clamp_tolerance_pct=std::stoi(t[8]);
  p.zones=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.flash_budget_min=std::stoi(t[11]);
  if(v1){p.rise_per_sec_x10=20;p.probe_budget_ms=16;p.ops_budget=4096;p.intensity_cap_x1000=950;
   p.strobe_cap_x10=30;p.stale_after_sec=3;p.confidence_pct=80;p.violation_cap_pct=40;p.cooldown_sec=5;
   p.sample_pct=100;p.min_headroom_pct=10;p.untested_cap=16;p.photosensitive_guard=0;
   p.confirm_required=1;p.allow_strobe=1;p.output_enabled=0;}
  else{p.rise_per_sec_x10=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);
   p.ops_budget=std::stoi(t[14]);p.intensity_cap_x1000=std::stoi(t[15]);
   p.strobe_cap_x10=std::stoi(t[16]);p.stale_after_sec=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.violation_cap_pct=std::stoi(t[19]);
   p.cooldown_sec=std::stoi(t[20]);p.sample_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.untested_cap=std::stoi(t[23]);
   p.photosensitive_guard=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_strobe=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-ENVDEPTH-2\ntxOff=1\nintentOnly=1\nenvOnly=1\nmodelOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-ENVDEPTH-2"&&lines[0]!="LUMEN-ENVDEPTH-1")){
  if(err){*err="header codec non valido";}return false;}
 bool v1=lines[0]=="LUMEN-ENVDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("envOnly=",0)==0||l.rfind("modelOnly=",0)==0)continue;
  if(l.rfind("P|",0)==0){Profile p;if(!parse_line(l,p,v1)){if(err)*err="riga profilo corrotta";return false;}np.push_back(std::move(p));}
  else if(l.rfind("T|",0)==0){Profile p;if(!parse_line("P"+l.substr(1),p,v1)){if(err)*err="riga template corrotta";return false;}nt.push_back(std::move(p));}
  else if(l.rfind("S|",0)==0){auto t=split_raw(l,'|');if(t.size()<3){if(err)*err="saved search corrotta";return false;}ns.emplace_back(unesc(t[1]),unesc(t[2]));}
  else if(l.rfind("X|",0)==0)nx.push_back(unesc(l.substr(2)));
  else{if(err)*err="riga sconosciuta nel codec";return false;}}
 profiles_=std::move(np);templates_=std::move(nt);saved_=std::move(ns);teach_excluded_=std::move(nx);
 log("decode");return true;
}
bool Registry::import_strategy(std::string_view data,int strategy,std::string* err,BatchResult* counts){
 Registry tmp;if(!tmp.decode(data,err))return false;
 BatchResult r;
 for(auto&p:tmp.profiles_){
  auto* e=find_mut(p.id);
  if(!e){profiles_.push_back(p);r.changed++;continue;}
  if(strategy==0){r.missing++;continue;}               // reject
  if(strategy==1){r.missing++;continue;}               // skip existing
  if(strategy==2){if(e->locked){r.skipped_locked++;continue;}*e=p;r.changed++;}  // replace unlocked
  else if(strategy==3){Profile c=p;c.id=p.id+"-imp";int k=2;while(find(c.id))c.id=p.id+"-imp"+std::to_string(k++);
   c.locked=false;profiles_.push_back(std::move(c));r.changed++;}               // rename incoming
  else{if(err)*err="strategy non valida";return false;}}
 if(counts){*counts=r;}log("import strategy "+std::to_string(strategy));return true;
}
bool Registry::add_template_from(std::string_view pid,std::string tid,std::string name,std::string* err){
 auto*p=find(pid);if(!p){if(err)*err="non trovato";return false;}
 for(auto&t:templates_)if(t.id==tid){if(err)*err="template gia esistente";return false;}
 Profile c=*p;c.id=tid;c.name=name.empty()?p->name:name;c.locked=false;
 if(!validate(c,err)){return false;}templates_.push_back(std::move(c));log("tpl-add");return true;
}
bool Registry::rename_template(std::string_view tid,std::string name,std::string* err){
 for(auto&t:templates_)if(t.id==tid){if(name.empty()){if(err)*err="nome vuoto";return false;}t.name=std::move(name);log("tpl-rename");return true;}
 if(err){*err="template non trovato";}return false;
}
bool Registry::remove_template(std::string_view tid,std::string* err){
 size_t n=templates_.size();
 templates_.erase(std::remove_if(templates_.begin(),templates_.end(),[&](auto&t){return t.id==tid;}),templates_.end());
 if(templates_.size()==n){if(err){*err="template non trovato";}return false;}log("tpl-remove");return true;
}
bool Registry::instantiate_template(std::string_view tid,std::string id,std::string name,std::string* err){
 for(auto&t:templates_)if(t.id==tid){if(find(id)){if(err)*err="id gia esistente";return false;}
  Profile c=t;c.id=id;c.name=name.empty()?t.name:name;c.locked=false;
  if(!validate(c,err)){return false;}profiles_.push_back(std::move(c));log("tpl-inst");return true;}
 if(err){*err="template non trovato";}return false;
}
bool Registry::save_search(std::string name,std::string query,std::string* err){
 if(name.empty()){if(err)*err="nome ricerca vuoto";return false;}
 for(auto&[n,q]:saved_)if(n==name){q=query;log("saved-save");return true;}
 saved_.emplace_back(std::move(name),std::move(query));log("saved-save");return true;
}
std::optional<std::string> Registry::saved_search(std::string_view name)const{
 for(auto&[n,q]:saved_){if(n==name){return q;}}return std::nullopt;}
bool Registry::delete_saved_search(std::string_view name){
 size_t n=saved_.size();saved_.erase(std::remove_if(saved_.begin(),saved_.end(),[&](auto&s){return s.first==name;}),saved_.end());
 return saved_.size()!=n;
}
std::vector<std::string> Registry::saved_search_names()const{
 std::vector<std::string>o;for(auto&[n,q]:saved_)o.push_back(n);return o;}
std::string Registry::ai_read()const{
 std::ostringstream o;o<<"envdepth: "<<profiles_.size()<<" profili envelope (probe director2 SafetyEnvelope + safety2 StrobeLimiter + envelope tighten-only, intenti sintetici), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.mode<<"/"<<p.strategy<<" safetyTarget "<<p.safety_target_pct
  <<"% flashBudget "<<p.flash_budget_min<<" safety "<<s.safety_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view mode,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(mode)+" "+std::string(tags);
 if(energy>=75)desc+=" budget";
 else if(energy>0&&energy<=30)desc+=" preciso conferma";
 Profile g=generate(desc,mode);
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.mode+"/"+p.strategy+"/"+p.scope;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: tighten deterministically, never loosen safety
  g.scope=g.scope=="movement"?"full":"movement";
  g.safety_target_pct=clampi(g.safety_target_pct+10,10,100);
  g.id="env-"+slug(g.mode+"-"+g.strategy+"-tight");base=g.id;}
 while(find(g.id))g.id=base+"-"+std::to_string(++k);
 if(fav_only){bool any=false;for(auto&p:profiles_)if(p.favorite)any=true;
  if(!any){if(err)*err="nessun preferito come riferimento";return std::nullopt;}}
 Proposal pr;pr.profile=g;pr.mode=std::string(mode);
 pr.score=stats(g).score/100.0;
 pr.rationale="generato da descrizione '"+desc+"': mode "+g.mode+", strategy "+g.strategy+
  ", scope "+g.scope+", confidenza "+std::to_string(g.confidence_pct)+"%";
 return pr;
}
std::string Registry::preview(const Proposal& p)const{
 auto s=stats(p.profile);auto m=env_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima envelope "<<p.profile.name<<" ["<<p.profile.mode<<"/"<<p.profile.strategy<<"/"<<p.profile.scope
  <<"] strobeCapX10 "<<p.profile.strobe_cap_x10<<" probeIntents "<<p.profile.probe_intents
  <<" safety "<<m.safety_pct<<"% opsGenerated "<<m.ops_generated
  <<" grantedClean "<<m.granted_clean<<" untested_pct "<<m.untested_pct
  <<" intentsUsed "<<m.intents_used<<" headroom "<<m.eff_headroom_pct
  <<"% strobeGranted "<<m.strobe_granted<<" strategy "<<m.strategy_name
  <<" checksum "<<m.checksum<<" scope "<<m.scope_kind
  <<" violazioni "<<m.violation_count
  <<" ("<<(m.violations.empty()?"nessuna":m.violations)<<")"
  <<" grade "<<s.grade<<" "<<s.state<<" (registry only, TX OFF)";
 return o.str();
}
bool Registry::apply_proposal(const Proposal& p,std::string* err){
 Profile c=p.profile;c.output_enabled=0;
 if(!validate(c,err))return false;
 if(auto*e=find_mut(c.id)){if(e->locked){if(err)*err="profilo bloccato";return false;}*e=c;}
 else profiles_.push_back(std::move(c));
 log("ai-apply");return true;
}
bool Registry::teach(std::string_view verdict,const Proposal& p,std::string* err){
 std::string sig=p.profile.mode+"/"+p.profile.strategy+"/"+p.profile.scope;
 if(verdict=="reject"){if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)==teach_excluded_.end()){
   teach_excluded_.push_back(sig);}log("teach reject");return true;}
 if(verdict=="accept"){teach_excluded_.erase(std::remove(teach_excluded_.begin(),teach_excluded_.end(),sig),teach_excluded_.end());
  log("teach accept");return true;}
 if(verdict=="edit"){ // teach edit: tighten strategy, record as excluded signature variant
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)==teach_excluded_.end()){
   teach_excluded_.push_back(sig);}log("teach edit");return true;}
 if(err){*err="verdict non valido (accept|reject|edit)";}return false;
}
std::string Registry::explain(const Proposal& p)const{
 return "Explain: "+p.rationale+"; score "+std::to_string(p.score)+
  "; probe director2 SafetyEnvelope + safety2 StrobeLimiter + envelope tighten-only su intenti sintetici etichettati (nessuna certificazione medica), profilo mai applicato a Director/ShowEngine, confirm richiesto, output OFF; apply scrive solo nel registry (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=env_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.untested_pct>p->untested_cap){if(err)*err="stage rifiutato: scoperto oltre cap";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/envelope/safety-target";return false;}
 if(m.safety_pct<p->safety_target_pct){if(err)*err="stage rifiutato: safety sotto safety-target";return false;}
 if(p->flash_budget_min<1){if(err)*err="stage rifiutato: nessun flash-budget dichiarato";return false;}
 if(p->stale_after_sec<1){if(err)*err="stage rifiutato: stale guard assente";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:env:"+p->id+":scope"+p->scope+":txOff";
 log("stage intent "+std::string(id));return true;
}
bool Registry::request_output(bool on,std::string* err)const{
 if(on){if(err)*err="output ON rifiutata da interlock TX OFF";return false;}return true;
}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,std::string_view tag,bool fav,bool locked)const{
 std::vector<Profile> owned;
 std::vector<const Profile*> shown;
 if(text.empty()&&tag.empty()&&!fav&&!locked&&sort_idx==0&&!desc){
  shown.reserve(profiles_.size());
  for(auto&p:profiles_)shown.push_back(&p);
 }else{owned=search(text,sort_idx,desc,tag,fav,locked);
  shown.reserve(owned.size());
  for(auto&p:owned)shown.push_back(&p);}
 std::string o;o.reserve(shown.size()*512+1024);
 o+="{\"txOff\":true,\"intentOnly\":true,\"count\":";
 o+=std::to_string(profiles_.size());
 o+=",\"shown\":";o+=std::to_string(shown.size());o+=",\"profiles\":[";
 char buf[1024];
 for(size_t i=0;i<shown.size();i++){auto&p=*shown[i];auto s=stats(p);if(i)o+=',';
  o+="{\"id\":\"";json_esc_into(o,p.id);o+="\",\"name\":\"";json_esc_into(o,p.name);
  o+="\",\"mode\":\"";o+=p.mode;o+="\",\"strategy\":\"";o+=p.strategy;
  o+="\",\"scope\":\"";o+=p.scope;o+="\",\"description\":\"";json_esc_into(o,p.description);
  int n=std::snprintf(buf,sizeof(buf),
   "\",\"probeIntents\":%d,\"safetyTargetPct\":%d,\"clampTolerancePct\":%d,\"zones\":%d,"
   "\"confidenceFloorPct\":%d,\"flashBudgetMin\":%d,\"risePerSecX10\":%d,\"probeBudgetMs\":%d,"
   "\"opsBudget\":%d,\"intensityCapX1000\":%d,\"strobeCapX10\":%d,\"staleAfterSec\":%d,"
   "\"confidencePct\":%d,\"violationCapPct\":%d,\"cooldownSec\":%d,\"samplePct\":%d,"
   "\"minHeadroomPct\":%d,\"untestedCap\":%d,\"photosensitiveGuard\":%d,\"confirmRequired\":%d,"
   "\"allowStrobe\":%d,\"safetyPct\":%d,\"opsGenerated\":%d,\"violations\":%d,",
   p.probe_intents,p.safety_target_pct,p.clamp_tolerance_pct,p.zones,
   p.confidence_floor_pct,p.flash_budget_min,p.rise_per_sec_x10,p.probe_budget_ms,
   p.ops_budget,p.intensity_cap_x1000,p.strobe_cap_x10,p.stale_after_sec,
   p.confidence_pct,p.violation_cap_pct,p.cooldown_sec,p.sample_pct,
   p.min_headroom_pct,p.untested_cap,p.photosensitive_guard,p.confirm_required,
   p.allow_strobe,s.safety_pct,s.ops_generated,s.violations);
  o.append(buf,(size_t)n);
  o+="\"grade\":\"";o+=s.grade;o+="\",\"state\":\"";o+=s.state;
  n=std::snprintf(buf,sizeof(buf),"\",\"score\":%d,\"warnings\":%d,\"locked\":%s,"
   "\"favorite\":%s,\"note\":\"",s.score,s.warnings,
   p.locked?"true":"false",p.favorite?"true":"false");
  o.append(buf,(size_t)n);json_esc_into(o,p.note);o+="\",\"tags\":[";
  for(size_t j=0;j<p.tags.size();j++){if(j)o+=',';o+='"';json_esc_into(o,p.tags[j]);o+='"';}
  o+="]}";}
 o+="],\"templates\":[";
 for(size_t i=0;i<templates_.size();i++){if(i)o+=',';o+="{\"id\":\"";json_esc_into(o,templates_[i].id);o+="\",\"name\":\"";json_esc_into(o,templates_[i].name);o+="\"}";}
 o+="],\"savedSearches\":[";
 auto names=saved_search_names();
 for(size_t i=0;i<names.size();i++){if(i)o+=',';o+='"';json_esc_into(o,names[i]);o+='"';}
 o+="],\"diagnostics\":[";
 auto diag=diagnostics();
 for(size_t i=0;i<diag.size();i++){if(i)o+=',';o+='"';json_esc_into(o,diag[i]);o+='"';}
 o+="],\"audit\":[";
 size_t from=audit_.size()>12?audit_.size()-12:0;
 for(size_t i=from;i<audit_.size();i++){if(i>from)o+=',';o+='"';json_esc_into(o,audit_[i]);o+='"';}
 o+="],\"staged\":\"";json_esc_into(o,staged_);o+="\"}";
 return o;
}
} // namespace lumen::envdepth

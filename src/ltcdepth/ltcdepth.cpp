#include "lumen/ltcdepth/ltcdepth.hpp"
#include "lumen/timecode/timecode.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::ltcdepth {
namespace {
namespace tcx = lumen::timecode;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"ltc":o;}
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
 mix(x.purpose);mix(x.policy);mix(x.scope);mix(x.description);
 int v[]={x.streams,x.lock_target_pct,x.jitter_tolerance_pct,x.event_history,
  x.confidence_floor_pct,x.variants,x.probe_frames,x.decode_budget_ms,
  x.sync_budget,x.sample_rate,x.freewheel_steps,x.history_cache,
  x.confidence_pct,x.error_cap_pct,x.freewheel_frames,x.amplitude_pct,
  x.min_headroom_pct,x.error_cap,x.strict_lock,x.confirm_required,
  x.allow_freewheel,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
const int kRates[]={8000,16000,22050,24000,32000,44100,48000,88200,96000,176400,192000};
bool rate_ok(int r){for(int v:kRates)if(v==r)return true;return false;}
int snap_rate(double v){if(v<1000)v*=1000;int best=kRates[0];
 for(int r:kRates)if(std::abs(r-v)<std::abs(best-v))best=r;return best;}
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}))return bad("purpose non valido");
 if(!in_list(x.policy,{"fps24","fps25","fps2997df","fps30"}))return bad("policy non valida (fps24|fps25|fps2997df|fps30)");
 if(!in_list(x.scope,{"full","chunked","reverse","mixed"}))return bad("scope non valido (full|chunked|reverse|mixed)");
 if(x.streams<1||x.streams>8)return bad("streams 1..8");
 if(x.lock_target_pct<30||x.lock_target_pct>95)return bad("lock-target 30..95");
 if(x.jitter_tolerance_pct<1||x.jitter_tolerance_pct>20)return bad("jitter tolerance 1..20");
 if(x.event_history<1||x.event_history>32)return bad("event history 1..32");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.variants<0||x.variants>8)return bad("variants 0..8");
 if(x.probe_frames<1||x.probe_frames>32)return bad("probe frames 1..32");
 if(x.decode_budget_ms<10||x.decode_budget_ms>2000)return bad("decode budget 10..2000ms");
 if(x.sync_budget<0||x.sync_budget>64)return bad("sync budget 0..64");
 if(!rate_ok(x.sample_rate))return bad("sample rate non standard (8k..192k)");
 if(x.freewheel_steps<0||x.freewheel_steps>3)return bad("freewheel steps 0..3");
 if(x.history_cache<0||x.history_cache>128)return bad("history cache 0..128");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.error_cap_pct<0||x.error_cap_pct>100)return bad("error cap pct 0..100");
 if(x.freewheel_frames<0||x.freewheel_frames>120)return bad("freewheel frames 0..120");
 if(x.amplitude_pct<5||x.amplitude_pct>100)return bad("amplitude 5..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.error_cap<0||x.error_cap>16)return bad("error cap 0..16");
 if((x.strict_lock!=0&&x.strict_lock!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_freewheel!=0&&x.allow_freewheel!=1))return bad("flag decode 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, probe sintetico)");
 return true;
}
namespace {
tcx::Rate rate_of(const Profile& x){
 if(x.policy=="fps24")return tcx::Rate::Fps24;
 if(x.policy=="fps2997df")return tcx::Rate::Fps2997Drop;
 if(x.policy=="fps30")return tcx::Rate::Fps30;
 return tcx::Rate::Fps25;}
} // namespace
LtcMetrics ltc_metrics_uncached(const Profile& x){
 LtcMetrics m;
 // Real timecode probe: synthetic PCM from lumen::timecode::encode
 // (labelled test signal, in-memory only, no audio device/output)
 // decoded by lumen::timecode::Decoder per stream/variant.
 tcx::Rate rate=rate_of(x);
 int want=clampi(x.streams,1,8);
 int used=x.scope=="reverse"?1:x.scope=="mixed"?(want+1)/2:want;
 int kinds=std::max(1,std::min(x.variants,8));
 int frames=std::max(1,x.probe_frames);
 float amp=clampi(x.amplitude_pct,5,100)/100.0f;
 unsigned long long h=1469598103934665603ULL;
 auto mix=[&](unsigned long long v){h^=v;h*=1099511628211ULL;};
 long long samples_total=0;
 double fps_sum=0;int fps_n=0;
 std::set<int> kinds_seen;
 for(int s=0;s<used;s++){
  int kind=s%kinds;kinds_seen.insert(kind);
  int dir=(x.scope=="reverse"||kind==4)?-1:1;
  tcx::Timecode start{1,2,3+s,4,rate};
  std::uint32_t user=0x12340000u|(std::uint32_t(s)<<8)|std::uint32_t(kind);
  float a=kind==2?amp*0.25f:amp;
  tcx::Decoder dec(tcx::Decoder::Config{x.sample_rate,rate,
      x.freewheel_frames,0.01});
  std::vector<tcx::Frame> got;
  if(kind==3){
   auto pcm=tcx::encodeInt16(start,frames,x.sample_rate,a,user,dir);
   samples_total+=(long long)pcm.size();
   got=dec.feedInt16(pcm);
  }else{
   auto pcm=tcx::encode(start,frames,x.sample_rate,a,user,dir,kind==7);
   samples_total+=(long long)pcm.size();
   if(kind==1)for(auto&v:pcm)v=-v;                    // polarity inverted
   if(kind==2)for(auto&v:pcm)v+=0.18f;                // DC offset, low level
   if(kind==6){std::uint32_t lcg=0x9e3779b9u^std::uint32_t(s);  // deterministic noise
    for(auto&v:pcm){lcg=lcg*1664525u+1013904223u;
     v+=((lcg>>24)/255.0f-0.5f)*0.06f;}}
   if(kind==5||x.scope=="chunked"){                   // tiny streaming blocks
    size_t chunk=kind==5?37:113;
    for(size_t i=0;i<pcm.size();i+=chunk){
     size_t n=std::min(chunk,pcm.size()-i);
     auto part=dec.feed(std::span<const float>(pcm.data()+i,n));
     got.insert(got.end(),part.begin(),part.end());}
   }else got=dec.feed(pcm);
  }
  auto tail=dec.flush();
  got.insert(got.end(),tail.begin(),tail.end());
  m.decoded_frames+=(int)got.size();
  std::set<std::int64_t> expected;
  for(int i=0;i<frames;i++)expected.insert(start.addFrames(dir*i).toFrameNumber());
  for(auto&f:got){
   mix((unsigned long long)f.tc.toFrameNumber());mix(f.userBits);
   mix((unsigned long long)(f.direction+2));mix((unsigned long long)s);
   if(expected.count(f.tc.toFrameNumber()))m.exact_frames++;
   if(f.userBits==user)m.userbit_matches++;
   if(f.direction==dir)m.direction_matches++;}
  if(dec.locked())m.locked_streams++;else m.unlocked_streams++;
  if(dec.measuredFps()>0){fps_sum+=dec.measuredFps();fps_n++;}
  m.sync_errors+=(int)dec.syncErrors();
  m.glitches+=(int)dec.glitches();
  // freewheel: injected silence only (no timer/device), extrapolated
  // TC must stay available inside the declared freewheel window.
  if(x.allow_freewheel&&x.freewheel_steps>0){
   std::int64_t per=(std::int64_t)std::llround(
       4.0*x.sample_rate/tcx::exactFps(rate));
   for(int i=0;i<x.freewheel_steps;i++)dec.advanceSilence(per);
   if(dec.state()==tcx::LockState::Freewheel&&dec.currentTc())
    m.freewheel_streams++;}
 }
 m.streams_used=used;
 m.variants_seen=(int)kinds_seen.size();
 m.frames_total=used*frames;
 m.missing_frames=std::max(0,m.frames_total-m.exact_frames);
 m.dropped=m.missing_frames+m.sync_errors+m.glitches;
 m.events=m.decoded_frames+m.dropped;
 m.measured_fps_x100=fps_n?(int)std::lround(100.0*fps_sum/fps_n):0;
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",h);m.checksum=buf;
 bool cache_ok=x.history_cache==0||used<=x.history_cache;
 m.lock_ok=m.locked_streams==used&&m.decoded_frames>0&&cache_ok;
 m.coverage_pct=clampi((int)std::lround(
     100.0*m.exact_frames/std::max(1,m.frames_total)),0,100);
 m.eff_coverage_pct=m.coverage_pct;
 m.eff_lock_target_pct=x.lock_target_pct;m.eff_variants=x.variants;
 m.eff_jitter_tolerance_pct=x.jitter_tolerance_pct;
 m.rate_name=x.policy;m.scope_kind=x.scope;
 // declared cost model: 20ns/sample decode (probe scale, PCM <1s)
 double cost=samples_total*2e-5;
 m.eff_headroom_pct=x.decode_budget_ms>0
  ?clampi((int)std::lround(100.0*(x.decode_budget_ms-cost)/x.decode_budget_ms),-100,100):0;
 double fps_dev=m.measured_fps_x100>0
  ?std::abs(m.measured_fps_x100/100.0-tcx::exactFps(rate))/tcx::exactFps(rate)*100.0:100.0;
 m.within_budget=m.lock_ok&&x.variants>0&&m.dropped<=x.error_cap&&
  m.coverage_pct>=x.lock_target_pct&&cost<=x.decode_budget_ms&&
  (!x.strict_lock||m.exact_frames==m.frames_total);
 std::vector<std::string> codes;
 if(m.sync_errors>x.sync_budget&&x.sync_budget>0)codes.push_back("sync-over-budget");
 if(x.sync_budget==0&&m.sync_errors>0)codes.push_back("sync-budget-zero");
 if(m.dropped>x.error_cap)codes.push_back("errors-over-cap");
 if(m.frames_total>0&&100*m.dropped/m.frames_total>x.error_cap_pct)
  codes.push_back("errors-pct-over-cap");
 if(fps_dev>x.jitter_tolerance_pct)codes.push_back("fps-deviation-over-tolerance");
 if(m.coverage_pct<x.lock_target_pct)codes.push_back("lock-below-target");
 if(m.freewheel_streams>0&&!x.allow_freewheel)codes.push_back("freewheel-not-allowed");
 if(x.variants==0)codes.push_back("no-variant");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.lock_ok)codes.push_back("lock-incomplete");
 if(!cache_ok)codes.push_back("history-cache-over");
 if(x.freewheel_steps>0&&x.allow_freewheel&&m.freewheel_streams==0)
  codes.push_back("freewheel-not-observed");
 if(x.strict_lock&&m.exact_frames<m.frames_total)codes.push_back("strict-lock-missing-frames");
 if(m.dropped>0)codes.push_back("errors-present");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}
LtcMetrics ltc_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,LtcMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 LtcMetrics m=ltc_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=ltc_metrics(x);
 s.coverage_pct=m.coverage_pct;
 s.locked_streams=m.locked_streams;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&(m.freewheel_streams==0||x.allow_freewheel==1);
 int w=0;
 if(x.event_history>x.history_cache&&x.history_cache>0)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.coverage_pct<x.lock_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.dropped>x.error_cap)w++;
 if(x.variants==0)w++;
 if(x.sync_budget==0)w++;
 if(x.freewheel_frames==0&&x.freewheel_steps>0)w++;
 if(x.history_cache==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.decode_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.coverage_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.dropped<=x.error_cap&&m.within_budget&&m.coverage_pct>=x.lock_target_pct&&x.variants>0&&
   (m.freewheel_streams==0||x.allow_freewheel==1);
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
Profile generate(std::string_view description,std::string_view purpose){
 Profile p;std::string t=lower(description);int signals=0;
 p.description=std::string(description);
 p.purpose=in_list(purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"})?std::string(purpose):"custom";
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"concerto","concert"},{"concert","concert"},{"teatro","theatre"},{"theatre","theatre"},{"theater","theatre"},
   {"club","club"},{"discoteca","club"},{"tv","broadcast"},{"broadcast","broadcast"},{"azienda","corporate"},{"corporate","corporate"},
   {"chiesa","worship"},{"worship","worship"},{"festival","festival"},{"matrimonio","corporate"},{"wedding","corporate"}})
  if(has(t,k.first)){p.purpose=k.second;signals++;break;}
 // frame-rate policy keywords; generation/output never inferred
 if(has(t,"29.97")||has(t,"29,97")||has(t,"drop frame")||has(t,"drop-frame")){p.policy="fps2997df";signals++;}
 else if(has(t,"24 fps")||has(t,"24fps")||has(t,"film")||has(t,"cinema")){p.policy="fps24";signals++;}
 else if(has(t,"30 fps")||has(t,"30fps")){p.policy="fps30";signals++;}
 else if(has(t,"25 fps")||has(t,"25fps")||has(t,"pal")||has(t,"ebu")){p.policy="fps25";signals++;}
 if(has(t,"inverso")||has(t,"reverse")||has(t,"indietro")){p.scope="reverse";signals++;}
 else if(has(t,"chunked")||has(t,"blocchi")||has(t,"streaming")){p.scope="chunked";signals++;}
 else if(has(t,"misto")||has(t,"mixed")){p.scope="mixed";signals++;}
 else if(has(t,"completo")||has(t,"full")||has(t,"intero")){p.scope="full";signals++;}
 if(has(t,"genera ltc")||has(t,"generate ltc")||has(t,"output audio")||
    has(t,"physical output")||has(t,"suona")||has(t,"play ltc")||
    has(t,"invia dmx")||has(t,"send dmx")||has(t,"trasmetti")){
  p.note="generazione/output non inferiti: TX OFF, solo decode probe sintetico";signals++;}
 if(has(t,"senza freewheel")||has(t,"no freewheel")){
  p.allow_freewheel=0;p.freewheel_steps=0;signals++;}
 if(has(t,"blocco rigoroso")||has(t,"strict lock")||has(t,"lock rigoroso")){
  p.strict_lock=1;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"leggero")||has(t,"lightweight")||has(t,"rapido")||has(t,"quick")){
  p.streams=2;p.variants=1;p.probe_frames=3;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.lock_target_pct=90;p.jitter_tolerance_pct=5;p.strict_lock=1;signals++;}
 if(has(t,"tour")||has(t,"multi-operatore")||has(t,"multi operator")){
  p.variants=6;p.event_history=12;signals++;}
 double v=0;
 if(num_near(t,{"flussi","streams"},v)&&v>=1&&v<=8){p.streams=(int)v;signals++;}
 if(num_near(t,{"varianti","variants"},v)&&v>=0&&v<=8){p.variants=(int)v;signals++;}
 if(num_near(t,{"khz","hz"},v)&&v>=8&&v<=192000){p.sample_rate=snap_rate(v);signals++;}
 if(num_near(t,{"frame","frames"},v)&&v>=1&&v<=32){p.probe_frames=(int)v;signals++;}
 if(num_near(t,{"ampiezza","amplitude"},v)&&v>=5&&v<=100){p.amplitude_pct=(int)v;signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="ltc-"+slug(p.purpose+"-"+p.policy+"-"+p.scope);
 p.name=p.purpose+" "+p.policy+" "+p.scope+" ltc";
 p.tags={p.purpose,p.policy,p.scope};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto tour ltc 25 fps completo 4 varianti, chiedimi prima","concert"));
 profiles_.back().id="ltc-concert-fps25";profiles_.back().name="Concert LTC 25 Full";profiles_.back().favorite=true;
 add(generate("DJ club ltc 30 fps chunked rapido","club"));
 profiles_.back().id="ltc-club-fps30";profiles_.back().name="Club LTC 30 Chunked";
 add(generate("spettacolo teatrale ltc 24 fps film preciso accurato","theatre"));
 profiles_.back().id="ltc-theatre-fps24";profiles_.back().name="Theatre LTC 24 Film";profiles_.back().locked=true;
 add(generate("broadcast studio ltc 29.97 drop frame misto blocco rigoroso","broadcast"));
 profiles_.back().id="ltc-broadcast-fps2997df";profiles_.back().name="Broadcast LTC 29.97DF Mixed";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert LTC";templates_.back().locked=false;
 log("init 4 profili decode generati da descrizione");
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
 if(!validate(c,err))return false;profiles_.push_back(std::move(c));log("duplicate");return true;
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
  else if(op=="streams")c.streams=clampi(c.streams+num,1,8);
  else if(op=="lock-target")c.lock_target_pct=clampi(c.lock_target_pct+num,30,95);
  else if(op=="jitter-tolerance")c.jitter_tolerance_pct=clampi(c.jitter_tolerance_pct+num,1,20);
  else if(op=="event-history")c.event_history=clampi(c.event_history+num,1,32);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="variants")c.variants=clampi(c.variants+num,0,8);
  else if(op=="probe-frames")c.probe_frames=clampi(c.probe_frames+num,1,32);
  else if(op=="decode-budget")c.decode_budget_ms=clampi(c.decode_budget_ms+num,10,2000);
  else if(op=="sync-budget")c.sync_budget=clampi(c.sync_budget+num,0,64);
  else if(op=="sample-rate"){int idx=0;for(int i=0;i<11;i++)if(kRates[i]==c.sample_rate)idx=i;c.sample_rate=kRates[clampi(idx+num,0,10)];}
  else if(op=="freewheel-steps")c.freewheel_steps=clampi(c.freewheel_steps+num,0,3);
  else if(op=="history-cache")c.history_cache=clampi(c.history_cache+num,0,128);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="error-cap-pct")c.error_cap_pct=clampi(c.error_cap_pct+num,0,100);
  else if(op=="freewheel-frames")c.freewheel_frames=clampi(c.freewheel_frames+num,0,120);
  else if(op=="amplitude")c.amplitude_pct=clampi(c.amplitude_pct+num,5,100);
  else if(op=="error-cap")c.error_cap=clampi(c.error_cap+num,0,16);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="policy")c.policy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="strict-lock")c.strict_lock=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-freewheel")c.allow_freewheel=num?1:0;
  else done=false;
  if(done&&validate(c)&&!(c==*p)){*p=std::move(c);r.changed++;}
 }
 log("batch "+std::string(op));return r;
}
std::vector<Profile> Registry::search(std::string_view text,int sort_idx,bool desc,std::string_view tag,bool fav,bool locked)const{
 std::vector<Profile> o;std::string t=lower(text);
 for(auto&p:profiles_){
  if(fav&&!p.favorite)continue;if(locked&&!p.locked)continue;
  if(!tag.empty()&&std::find(p.tags.begin(),p.tags.end(),tag)==p.tags.end())continue;
  if(!t.empty()&&lower(p.id+" "+p.name+" "+p.purpose+" "+p.policy+" "+p.scope+" "+p.description+" "+p.note).find(t)==std::string::npos)continue;
  o.push_back(p);}
 if(sort_idx==0){if(desc)std::reverse(o.begin(),o.end());return o;}
 // decorate-sort: key computed once per profile (score runs the probe)
 std::vector<double> keys;keys.reserve(o.size());
 for(auto&p:o)keys.push_back(sort_idx==1?p.streams:sort_idx==2?p.lock_target_pct:
  sort_idx==3?p.probe_frames:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.freewheel_steps:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo decode");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.purpose+"/"+p.policy+"/"+p.scope]++;
  auto m=ltc_metrics(p);
  if(p.event_history>p.history_cache&&p.history_cache>0)o.push_back(p.id+": event history oltre history cache");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.coverage_pct<p.lock_target_pct)o.push_back(p.id+": coverage decode sotto lock-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom decode sotto il minimo");
  if(m.dropped>p.error_cap)o.push_back(p.id+": errori decode oltre cap");
  if(p.variants==0)o.push_back(p.id+": nessuna variante dichiarata");
  if(p.sync_budget==0&&m.locked_streams>0)o.push_back(p.id+": sync budget zero con sync error nel probe");
  if(m.unlocked_streams>0)o.push_back(p.id+": stream non locked nel probe sintetico");
  if(m.variants_seen<p.variants)o.push_back(p.id+": varianti dichiarate oltre gli stream usati, non tutte esercitate nel probe");
  if(p.amplitude_pct<20)o.push_back(p.id+": ampiezza PCM bassa nel probe");
  if(p.freewheel_frames==0&&p.freewheel_steps>0)o.push_back(p.id+": freewheel frames zero con silence steps");
  if(p.history_cache==0)o.push_back(p.id+": history cache zero");
  if(p.description.empty())o.push_back(p.id+": descrizione decode assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.decode_budget_ms>100)o.push_back(p.id+": decode budget oltre 100ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo purpose/policy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,purpose,policy,scope,streams,lock_target,jitter_tolerance,event_history,confidence_floor,variants,probe_frames,decode_budget_ms,sync_budget,sample_rate,freewheel_steps,history_cache,confidence,coverage,locked_streams,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.policy<<","<<p.scope<<","<<p.streams<<","<<p.lock_target_pct<<","<<p.jitter_tolerance_pct<<","<<p.event_history<<","<<p.confidence_floor_pct<<","<<p.variants<<","<<p.probe_frames<<","<<p.decode_budget_ms<<","<<p.sync_budget<<","<<p.sample_rate<<","<<p.freewheel_steps<<","<<p.history_cache<<","<<p.confidence_pct<<","<<s.coverage_pct<<","<<s.locked_streams<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# LTC decode (S23.01, TX OFF, probe PCM sintetico)\n\n| id | name | purpose | policy | coverage | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.policy<<" | "<<s.coverage_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili decode: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.policy<<"/"<<p.scope<<" ] streams "<<p.streams<<" lockTarget "<<p.lock_target_pct<<"% probeFrames "<<p.probe_frames<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.policy<<"|"<<p.scope
  <<"|"<<p.streams<<"|"<<p.lock_target_pct<<"|"<<p.jitter_tolerance_pct<<"|"<<p.event_history<<"|"<<p.confidence_floor_pct
  <<"|"<<p.variants<<"|"<<p.probe_frames<<"|"<<p.decode_budget_ms<<"|"<<p.sync_budget<<"|"<<p.sample_rate
  <<"|"<<p.freewheel_steps<<"|"<<p.history_cache<<"|"<<p.confidence_pct<<"|"<<p.error_cap_pct<<"|"<<p.freewheel_frames
  <<"|"<<p.amplitude_pct<<"|"<<p.min_headroom_pct<<"|"<<p.error_cap<<"|"<<p.strict_lock
  <<"|"<<p.confirm_required<<"|"<<p.allow_freewheel<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.policy=t[4];p.scope=t[5];
  p.streams=std::stoi(t[6]);p.lock_target_pct=std::stoi(t[7]);p.jitter_tolerance_pct=std::stoi(t[8]);
  p.event_history=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.variants=std::stoi(t[11]);
  if(v1){p.probe_frames=6;p.decode_budget_ms=16;p.sync_budget=4;p.sample_rate=48000;
   p.freewheel_steps=1;p.history_cache=32;p.confidence_pct=80;p.error_cap_pct=10;p.freewheel_frames=30;
   p.amplitude_pct=80;p.min_headroom_pct=10;p.error_cap=4;p.strict_lock=1;
   p.confirm_required=1;p.allow_freewheel=1;p.output_enabled=0;}
  else{p.probe_frames=std::stoi(t[12]);p.decode_budget_ms=std::stoi(t[13]);
   p.sync_budget=std::stoi(t[14]);p.sample_rate=std::stoi(t[15]);
   p.freewheel_steps=std::stoi(t[16]);p.history_cache=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.error_cap_pct=std::stoi(t[19]);
   p.freewheel_frames=std::stoi(t[20]);p.amplitude_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.error_cap=std::stoi(t[23]);
   p.strict_lock=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_freewheel=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-LTCDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\nprobeOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-LTCDEPTH-2"&&lines[0]!="LUMEN-LTCDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-LTCDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("modelOnly=",0)==0||l.rfind("probeOnly=",0)==0)continue;
  if(l.rfind("P|",0)==0){Profile p;if(!parse_line(l,p,v1)){if(err)*err="riga profilo corrotta";return false;}np.push_back(std::move(p));}
  else if(l.rfind("T|",0)==0){Profile p;if(!parse_line("P"+l.substr(1),p,v1)){if(err)*err="riga template corrotta";return false;}nt.push_back(std::move(p));}
  else if(l.rfind("S|",0)==0){auto t=split_raw(l,'|');if(t.size()<3){if(err)*err="saved search corrotta";return false;}ns.emplace_back(unesc(t[1]),unesc(t[2]));}
  else if(l.rfind("X|",0)==0)nx.push_back(unesc(l.substr(2)));
  else{if(err)*err="riga sconosciuta nel codec";return false;}}
 profiles_=std::move(np);templates_=std::move(nt);saved_=std::move(ns);teach_excluded_=std::move(nx);
 log("decode");return true;
}
bool Registry::import_policy(std::string_view data,int policy,std::string* err,BatchResult* counts){
 Registry tmp;if(!tmp.decode(data,err))return false;
 BatchResult r;
 for(auto&p:tmp.profiles_){
  auto* e=find_mut(p.id);
  if(!e){profiles_.push_back(p);r.changed++;continue;}
  if(policy==0){r.missing++;continue;}               // reject
  if(policy==1){r.missing++;continue;}               // skip existing
  if(policy==2){if(e->locked){r.skipped_locked++;continue;}*e=p;r.changed++;}  // replace unlocked
  else if(policy==3){Profile c=p;c.id=p.id+"-imp";int k=2;while(find(c.id))c.id=p.id+"-imp"+std::to_string(k++);
   c.locked=false;profiles_.push_back(std::move(c));r.changed++;}               // rename incoming
  else{if(err)*err="policy non valida";return false;}}
 if(counts)*counts=r;log("import policy "+std::to_string(policy));return true;
}
bool Registry::add_template_from(std::string_view pid,std::string tid,std::string name,std::string* err){
 auto*p=find(pid);if(!p){if(err)*err="non trovato";return false;}
 for(auto&t:templates_)if(t.id==tid){if(err)*err="template gia esistente";return false;}
 Profile c=*p;c.id=tid;c.name=name.empty()?p->name:name;c.locked=false;
 if(!validate(c,err))return false;templates_.push_back(std::move(c));log("tpl-add");return true;
}
bool Registry::rename_template(std::string_view tid,std::string name,std::string* err){
 for(auto&t:templates_)if(t.id==tid){if(name.empty()){if(err)*err="nome vuoto";return false;}t.name=std::move(name);log("tpl-rename");return true;}
 if(err)*err="template non trovato";return false;
}
bool Registry::remove_template(std::string_view tid,std::string* err){
 size_t n=templates_.size();
 templates_.erase(std::remove_if(templates_.begin(),templates_.end(),[&](auto&t){return t.id==tid;}),templates_.end());
 if(templates_.size()==n){if(err)*err="template non trovato";return false;}log("tpl-remove");return true;
}
bool Registry::instantiate_template(std::string_view tid,std::string id,std::string name,std::string* err){
 for(auto&t:templates_)if(t.id==tid){if(find(id)){if(err)*err="id gia esistente";return false;}
  Profile c=t;c.id=id;c.name=name.empty()?t.name:name;c.locked=false;
  if(!validate(c,err))return false;profiles_.push_back(std::move(c));log("tpl-inst");return true;}
 if(err)*err="template non trovato";return false;
}
bool Registry::save_search(std::string name,std::string query,std::string* err){
 if(name.empty()){if(err)*err="nome ricerca vuoto";return false;}
 for(auto&[n,q]:saved_)if(n==name){q=query;log("saved-save");return true;}
 saved_.emplace_back(std::move(name),std::move(query));log("saved-save");return true;
}
std::optional<std::string> Registry::saved_search(std::string_view name)const{
 for(auto&[n,q]:saved_)if(n==name)return q;return std::nullopt;}
bool Registry::delete_saved_search(std::string_view name){
 size_t n=saved_.size();saved_.erase(std::remove_if(saved_.begin(),saved_.end(),[&](auto&s){return s.first==name;}),saved_.end());
 return saved_.size()!=n;
}
std::vector<std::string> Registry::saved_search_names()const{
 std::vector<std::string>o;for(auto&[n,q]:saved_)o.push_back(n);return o;}
std::string Registry::ai_read()const{
 std::ostringstream o;o<<"ltcdepth: "<<profiles_.size()<<" profili decode (probe PCM sintetico timecode, nessuna sorgente LTC reale), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.purpose<<"/"<<p.policy<<" lockTarget "<<p.lock_target_pct
  <<"% variants "<<p.variants<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(purpose)+" "+std::string(tags);
 if(energy>=75)desc+=" energia potente";
 else if(energy>0&&energy<=30)desc+=" delicato calmo";
 Profile g=generate(desc,purpose);
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.purpose+"/"+p.policy+"/"+p.scope;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: tighten deterministically, never loosen safety
  g.scope=g.scope=="mixed"?"full":"mixed";
  g.lock_target_pct=clampi(g.lock_target_pct+10,30,95);
  g.id="ltc-"+slug(g.purpose+"-"+g.policy+"-tight");base=g.id;}
 while(find(g.id))g.id=base+"-"+std::to_string(++k);
 if(fav_only){bool any=false;for(auto&p:profiles_)if(p.favorite)any=true;
  if(!any){if(err)*err="nessun preferito come riferimento";return std::nullopt;}}
 Proposal pr;pr.profile=g;pr.purpose=std::string(purpose);
 pr.score=stats(g).score/100.0;
 pr.rationale="generato da descrizione '"+desc+"': purpose "+g.purpose+", policy "+g.policy+
  ", scope "+g.scope+", confidenza "+std::to_string(g.confidence_pct)+"%";
 return pr;
}
std::string Registry::preview(const Proposal& p)const{
 auto s=stats(p.profile);auto m=ltc_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima decode "<<p.profile.name<<" ["<<p.profile.purpose<<"/"<<p.profile.policy<<"/"<<p.profile.scope
  <<"] probeFrames "<<p.profile.probe_frames<<" streams "<<p.profile.streams
  <<" coverage "<<m.coverage_pct<<"% lockedStreams "<<m.locked_streams
  <<" exactFrames "<<m.exact_frames<<" dropped "<<m.dropped
  <<" streamsUsed "<<m.streams_used<<" headroom "<<m.eff_headroom_pct
  <<"% syncErrors "<<m.sync_errors<<" policy "<<m.rate_name
  <<" checksum "<<m.checksum<<" policy "<<m.scope_kind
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
 std::string sig=p.profile.purpose+"/"+p.profile.policy+"/"+p.profile.scope;
 if(verdict=="reject"){if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)==teach_excluded_.end())
   teach_excluded_.push_back(sig);log("teach reject");return true;}
 if(verdict=="accept"){teach_excluded_.erase(std::remove(teach_excluded_.begin(),teach_excluded_.end(),sig),teach_excluded_.end());
  log("teach accept");return true;}
 if(verdict=="edit"){ // teach edit: tighten policy, record as excluded signature variant
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)==teach_excluded_.end())
   teach_excluded_.push_back(sig);log("teach edit");return true;}
 if(err)*err="verdict non valido (accept|reject|edit)";return false;
}
std::string Registry::explain(const Proposal& p)const{
 return "Explain: "+p.rationale+"; score "+std::to_string(p.score)+
  "; probe sintetico etichettato, strict lock, confirm richiesto, output OFF; apply scrive solo nel registry, decode solo su PCM sintetico nel probe (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=ltc_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.dropped>p->error_cap){if(err)*err="stage rifiutato: errori decode oltre cap";return false;}
 if(m.freewheel_streams>0&&!p->allow_freewheel){if(err)*err="stage rifiutato: freewheel non consentito";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/lock/lock-target";return false;}
 if(m.coverage_pct<p->lock_target_pct){if(err)*err="stage rifiutato: coverage decode sotto lock-target";return false;}
 if(p->variants==0){if(err)*err="stage rifiutato: nessuna variante dichiarata";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:ltc:"+p->id+":scope"+p->scope+":txOff";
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
  o+="\",\"purpose\":\"";o+=p.purpose;o+="\",\"policy\":\"";o+=p.policy;
  o+="\",\"scope\":\"";o+=p.scope;o+="\",\"description\":\"";json_esc_into(o,p.description);
  int n=std::snprintf(buf,sizeof(buf),
   "\",\"streams\":%d,\"lockTargetPct\":%d,\"jitterTolerancePct\":%d,\"eventHistory\":%d,"
   "\"confidenceFloorPct\":%d,\"variants\":%d,\"probeFrames\":%d,\"decodeBudgetMs\":%d,"
   "\"syncBudget\":%d,\"sampleRate\":%d,\"freewheelSteps\":%d,\"historyCache\":%d,"
   "\"confidencePct\":%d,\"errorCapPct\":%d,\"freewheelFrames\":%d,\"amplitudePct\":%d,"
   "\"minHeadroomPct\":%d,\"errorCap\":%d,\"strictLock\":%d,\"confirmRequired\":%d,"
   "\"allowFreewheel\":%d,\"coveragePct\":%d,\"lockedStreams\":%d,\"violations\":%d,",
   p.streams,p.lock_target_pct,p.jitter_tolerance_pct,p.event_history,
   p.confidence_floor_pct,p.variants,p.probe_frames,p.decode_budget_ms,
   p.sync_budget,p.sample_rate,p.freewheel_steps,p.history_cache,
   p.confidence_pct,p.error_cap_pct,p.freewheel_frames,p.amplitude_pct,
   p.min_headroom_pct,p.error_cap,p.strict_lock,p.confirm_required,
   p.allow_freewheel,s.coverage_pct,s.locked_streams,s.violations);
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
} // namespace lumen::ltcdepth

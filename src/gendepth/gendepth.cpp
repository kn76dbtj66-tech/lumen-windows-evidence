#include "lumen/gendepth/gendepth.hpp"
#include "lumen/genvis/genvis.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::gendepth {
namespace {
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"gen":o;}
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
 int v[]={x.layers,x.energy_target_pct,x.reactivity_pct,x.trail_frames,
  x.confidence_floor_pct,x.bands,x.sim_frames,x.sim_budget_ms,
  x.dark_budget,x.width_px,x.blend_steps,x.frame_cache,
  x.confidence_pct,x.dark_cap_pct,x.hold_seconds,x.brightness_pct,
  x.min_headroom_pct,x.pixel_cap,x.strict_quality,x.confirm_required,
  x.allow_flash,x.height_px,x.fps,x.particle_count,x.beat_required,
  x.palette,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
const int kWidths[]={640,854,1280,1600,1920,2560,3840};
bool width_ok(int r){for(int v:kWidths)if(v==r)return true;return false;}
int snap_width(double v){int best=kWidths[0];
 for(int r:kWidths)if(std::abs(r-v)<std::abs(best-v))best=r;return best;}
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}))return bad("purpose non valido");
 if(!in_list(x.policy,{"particles","ribbon","spectrum","tunnel","plasma"}))return bad("policy non valida (particles|ribbon|spectrum|tunnel|plasma)");
 if(!in_list(x.scope,{"reactive","ambient","beat","monitor"}))return bad("scope non valido (reactive|ambient|beat|monitor)");
 if(x.layers<1||x.layers>8)return bad("layers 1..8");
 if(x.energy_target_pct<5||x.energy_target_pct>95)return bad("energy-target 5..95");
 if(x.reactivity_pct<0||x.reactivity_pct>20)return bad("reactivity 0..20");
 if(x.trail_frames<1||x.trail_frames>32)return bad("trail frames 1..32");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.bands<0||x.bands>8)return bad("bands 0..8");
 if(x.sim_frames<1||x.sim_frames>32)return bad("sim frames 1..32");
 if(x.sim_budget_ms<10||x.sim_budget_ms>2000)return bad("sim budget 10..2000ms");
 if(x.dark_budget<0||x.dark_budget>64)return bad("dark budget 0..64");
 if(!width_ok(x.width_px))return bad("width non standard (640..3840)");
 if(x.blend_steps<0||x.blend_steps>3)return bad("blend steps 0..3");
 if(x.frame_cache<0||x.frame_cache>128)return bad("frame cache 0..128");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.dark_cap_pct<0||x.dark_cap_pct>100)return bad("dark cap pct 0..100");
 if(x.hold_seconds<0||x.hold_seconds>120)return bad("hold seconds 0..120");
 if(x.brightness_pct<5||x.brightness_pct>150)return bad("brightness pct 5..150");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.pixel_cap<0||x.pixel_cap>400000)return bad("pixel cap 0..400000");
 if((x.strict_quality!=0&&x.strict_quality!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_flash!=0&&x.allow_flash!=1))return bad("flag gen 0/1");
 if(x.height_px<240||x.height_px>2160||x.height_px%2)return bad("height 240..2160 pari");
 if(x.fps<1||x.fps>120)return bad("fps 1..120");
 if(x.particle_count<0||x.particle_count>400)return bad("particles 0..400");
 if(x.beat_required!=0&&x.beat_required!=1)return bad("beat-required 0/1");
 if(x.palette<0||x.palette>3)return bad("palette 0..3");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, modello in memoria)");
 return true;
}
GenMetrics gen_metrics_uncached(const Profile& x){
 GenMetrics m;
 // Real lumen::genvis probe: SIM bands (no audio input) -> derive()
 // -> renderScene at bounded 128px width, extra layers blended with
 // blendFrames (next scenes), trail frames re-rendered at lower
 // alpha steps. Metrics are counted from the rendered RGB frames:
 // lit pixels (max channel >24), mean luma, dark frames, and the
 // max frame-to-frame mean-luma delta (flash safety signal).
 namespace vs=lumen::genvis;
 vs::Scene scene=vs::Scene::Spectrum;
 vs::sceneFromName(x.policy,scene);
 int layers=clampi(x.layers,1,8);
 int frames=std::max(1,x.sim_frames);
 int pw=std::min(128,x.width_px);
 int ph=clampi((int)std::lround((double)pw*x.height_px/std::max(1,x.width_px)),16,72);
 vs::Params par;
 par.seed=42u+(unsigned)(profile_hash(x)%100000u);
 par.speed=x.scope=="ambient"?0.5:x.scope=="beat"?1.4:1.0;
 par.scale=0.6+0.2*layers;
 par.hueShift=(x.palette%4)*0.12;
 par.reactivity=x.scope=="ambient"?x.reactivity_pct/40.0:x.reactivity_pct/10.0;
 par.brightness=x.brightness_pct/100.0;
 par.palette=clampi(x.palette,0,3);
 par.particles=x.particle_count;
 std::string why; bool params_ok=par.valid(why);
 long lit=0,total=0; double luma_sum=0,prev_luma=-1,max_delta=0;
 int frames_ok=0,frames_dark=0,blended=0,renders=0;
 unsigned long long h=1469598103934665603ULL;
 for(int i=0;i<frames;i++){
  double tt=i*0.5;
  vs::Bands b{0,0,0,0};
  if(x.bands>0&&x.scope!="monitor")b=vs::simulatedBands(tt,124.0);
  if(x.bands<4){if(x.bands<1)b.bass=0;if(x.bands<2)b.mid=0;
   if(x.bands<3)b.high=0;if(x.bands<4)b.level=b.bass;}
  double pulse=(x.beat_required||x.scope=="beat"||x.scope=="reactive")
   ?(i%2==0?0.8:0.25):0.0;
  if(x.scope=="ambient")pulse*=0.3;
  vs::Frame f=vs::renderScene(scene,par,b,pulse,tt,pw,ph);renders++;
  for(int layer=1;layer<layers;layer++){
   vs::Scene s2=vs::Scene(((int)scene+layer)%vs::kSceneCount);
   vs::Frame g=vs::renderScene(s2,par,b,pulse,tt+0.13*layer,pw,ph);
   renders++;blended++;
   double alpha=x.blend_steps>0?0.25+0.15*x.blend_steps:0.5;
   f=vs::blendFrames(f,g,std::min(0.85,alpha));}
  if(x.trail_frames>1&&x.blend_steps>0){
   vs::Frame g=vs::renderScene(scene,par,b,pulse*0.5,
     tt-0.08*std::min(4,x.trail_frames),pw,ph);
   renders++;f=vs::blendFrames(f,g,0.2);}
  long flit=0;double fluma=0;
  for(size_t k=0;k+2<f.rgb.size();k+=3){
   int mx=std::max({(int)f.rgb[k],(int)f.rgb[k+1],(int)f.rgb[k+2]});
   if(mx>24)flit++;
   fluma+=(f.rgb[k]+f.rgb[k+1]+f.rgb[k+2])/3.0;}
  long ftot=(long)pw*ph;
  lit+=flit;total+=ftot;luma_sum+=fluma;
  double mean=ftot?fluma/ftot:0;
  if(prev_luma>=0)max_delta=std::max(max_delta,std::abs(mean-prev_luma));
  prev_luma=mean;
  if(ftot&&100*flit/ftot>=5)frames_ok++;else frames_dark++;
  h^=f.checksum();h*=1099511628211ULL;}
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",h);m.checksum=buf;
 m.pixels_total=(int)total;m.pixels_lit=(int)lit;
 m.pixels_dark=(int)(total-lit);m.dark_pixels=m.pixels_dark;
 m.frames_ok=frames_ok;m.frames_rendered=frames;m.frames_dark=frames_dark;
 m.blended_frames=blended;m.renders=renders;
 m.renders_ok=params_ok?renders:0;
 m.mean_luma_x100=total?(int)std::lround(100.0*luma_sum/total):0;
 m.coverage_pct=total?clampi((int)std::lround(100.0*lit/total),0,100):0;
 m.layers_used=layers;
 m.bands_seen=std::min(x.bands,4);
 m.missing_bands=x.bands>4?x.bands-4:0;
 m.blend_bands=(layers>1)?std::min(x.bands,4):0;
 m.eff_coverage_pct=m.coverage_pct;
 m.eff_energy_target_pct=x.energy_target_pct;m.eff_bands=x.bands;
 m.eff_reactivity_pct=x.reactivity_pct;
 m.scene_name=vs::sceneName(scene);m.scope_kind=x.scope;
 bool cache_ok=x.frame_cache==0||frames*layers<=x.frame_cache*4;
 bool flash_risk=max_delta>28.0&&m.mean_luma_x100>6000;
 m.events=(int)std::lround(max_delta*10.0);
 m.gen_ok=params_ok&&cache_ok&&frames_ok>0;
 double cost=total/9216.0*0.35+renders*0.04;  // declared CPU cost ms
 m.eff_headroom_pct=x.sim_budget_ms>0
  ?clampi((int)std::lround(100.0*(x.sim_budget_ms-cost)/x.sim_budget_ms),-100,100):0;
 m.within_budget=m.gen_ok&&x.bands>0&&m.dark_pixels<=x.pixel_cap&&
  m.coverage_pct>=x.energy_target_pct&&cost<=x.sim_budget_ms&&
  (!flash_risk||x.allow_flash)&&
  (!x.strict_quality||m.coverage_pct>=std::min(95,x.energy_target_pct+5));
 std::vector<std::string> codes;
 if(frames_dark>x.dark_budget&&x.dark_budget>0)codes.push_back("dark-frames-over-budget");
 if(x.dark_budget==0&&frames_dark>0)codes.push_back("dark-budget-zero");
 if(m.dark_pixels>x.pixel_cap)codes.push_back("dark-pixels-over-cap");
 if(total>0&&100*m.pixels_dark/total>x.dark_cap_pct)codes.push_back("dark-pct-over-cap");
 if(m.coverage_pct<x.energy_target_pct)codes.push_back("coverage-below-target");
 if(flash_risk&&!x.allow_flash)codes.push_back("flash-risk-not-allowed");
 if(x.bands==0)codes.push_back("no-band");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.gen_ok)codes.push_back("gen-incomplete");
 if(!cache_ok)codes.push_back("frame-cache-over");
 if(layers>1&&x.blend_steps==0)codes.push_back("layers-without-blend-steps");
 if(x.strict_quality&&m.coverage_pct<std::min(95,x.energy_target_pct+5))
  codes.push_back("strict-quality-missing");
 if(frames_dark>0)codes.push_back("frames-dark");
 if(!params_ok)codes.push_back("params-invalid");
 if(x.beat_required&&x.scope=="monitor")codes.push_back("beat-required-monitor-scope");
 if(x.particle_count>vs::kMaxParticles)codes.push_back("particles-over-budget");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}

GenMetrics gen_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,GenMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 GenMetrics m=gen_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=gen_metrics(x);
 s.coverage_pct=m.coverage_pct;
 s.frames_ok=m.frames_ok;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&m.violations.find("flash-risk") == std::string::npos;
 int w=0;
 if(x.trail_frames>x.frame_cache&&x.frame_cache>0)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.coverage_pct<x.energy_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.dark_pixels>x.pixel_cap)w++;
 if(x.bands==0)w++;
 if(x.dark_budget==0)w++;
 if(x.hold_seconds==0&&x.blend_steps>0)w++;
 if(x.frame_cache==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.sim_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.coverage_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.dark_pixels<=x.pixel_cap&&m.within_budget&&m.coverage_pct>=x.energy_target_pct&&x.bands>0&&
   m.violations.find("flash-risk") == std::string::npos;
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
 // scene policy keywords; output/start is never inferred
 if(has(t,"plasma")||has(t,"flusso")){p.policy="plasma";signals++;}
 else if(has(t,"tunnel")||has(t,"vortice")){p.policy="tunnel";signals++;}
 else if(has(t,"spettro")||has(t,"spectrum")||has(t,"barre audio")){p.policy="spectrum";signals++;}
 else if(has(t,"nastro")||has(t,"ribbon")||has(t,"onde")){p.policy="ribbon";signals++;}
 else if(has(t,"particelle")||has(t,"particles")||has(t,"stelle")){p.policy="particles";signals++;}
 if(has(t,"ambient")||has(t,"calmo")||has(t,"delicato")||has(t,"lento")){p.scope="ambient";signals++;}
 else if(has(t,"monitor")){p.scope="monitor";signals++;}
 else if(has(t,"beat")||has(t,"battito")||has(t,"cassa")){p.scope="beat";p.beat_required=1;signals++;}
 else if(has(t,"reattiv")||has(t,"reactive")||has(t,"audio")){p.scope="reactive";signals++;}
 if(has(t,"accendi")||has(t,"turn on")||has(t,"avvia output")||has(t,"start output")||
    has(t,"physical output")||has(t,"invia dmx")||has(t,"send dmx")||has(t,"trasmetti ora")){
  p.note="output non inferito: TX OFF, solo raster CPU in memoria";signals++;}
 if(has(t,"senza flash")||has(t,"no flash")||has(t,"no strobe")){
  p.allow_flash=0;signals++;}
 if(has(t,"flash ok")||has(t,"strobe ok")){p.allow_flash=1;signals++;}
 if(has(t,"qualita rigorosa")||has(t,"strict quality")||has(t,"molto affidabile")){
  p.strict_quality=1;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"leggero")||has(t,"lightweight")||has(t,"rapido")||has(t,"quick")){
  p.layers=1;p.sim_frames=3;p.width_px=1280;p.height_px=720;p.particle_count=120;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.strict_quality=1;p.reactivity_pct=12;signals++;}
 if(has(t,"tour")||has(t,"arena")||has(t,"stadio")){
  p.layers=3;p.trail_frames=12;signals++;}
 if(has(t,"energia potente")||has(t,"alta energia")){p.brightness_pct=130;p.reactivity_pct=16;signals++;}
 if(has(t,"delicato")||has(t,"calmo")){p.brightness_pct=70;p.reactivity_pct=5;signals++;}
 if(has(t,"bassa latenza")||has(t,"low latency")){p.trail_frames=2;signals++;}
 if(has(t,"ember")||has(t,"caldo")){p.palette=1;signals++;}
 else if(has(t,"ultraviolet")||has(t,"viola")){p.palette=2;signals++;}
 else if(has(t,"mint")||has(t,"menta")){p.palette=3;signals++;}
 else if(has(t,"photon")){p.palette=0;signals++;}
 if(p.policy=="particles")p.energy_target_pct=8;
 else if(p.policy=="ribbon")p.energy_target_pct=18;
 else if(p.policy=="spectrum")p.energy_target_pct=30;
 else if(p.policy=="tunnel")p.energy_target_pct=38;
 else if(p.policy=="plasma")p.energy_target_pct=80;
 if(has(t,"4k")||has(t,"2160")){p.width_px=3840;p.height_px=2160;signals++;}
 else if(has(t,"1440")||has(t,"qhd")){p.width_px=2560;p.height_px=1440;signals++;}
 else if(has(t,"1080")||has(t,"full hd")){p.width_px=1920;p.height_px=1080;signals++;}
 else if(has(t,"720")){p.width_px=1280;p.height_px=720;signals++;}
 else if(has(t,"480")){p.width_px=854;p.height_px=480;signals++;}
 double v=0;
 if(num_near(t,{"layer","livelli","strati"},v)&&v>=1&&v<=8){p.layers=(int)v;signals++;}
 if(num_near(t,{"bande","bands"},v)&&v>=0&&v<=8){p.bands=(int)v;signals++;}
 if(num_near(t,{"fps"},v)&&v>=1&&v<=120){p.fps=(int)v;signals++;}
 if(num_near(t,{"particelle","particles"},v)&&v>=0&&v<=400){p.particle_count=(int)v;signals++;}
 if(num_near(t,{"frame","fotogrammi"},v)&&v>=1&&v<=32){p.sim_frames=(int)v;signals++;}
 if(num_near(t,{"reattivita","reactivity"},v)&&v>=0&&v<=20){p.reactivity_pct=(int)v;signals++;}
 if(num_near(t,{"larghezza","width"},v)&&v>=640&&v<=3840){p.width_px=snap_width(v);signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="gen-"+slug(p.purpose+"-"+p.policy+"-"+p.scope);
 p.name=p.purpose+" "+p.policy+" "+p.scope+" generative";
 p.tags={p.purpose,p.policy,p.scope};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto tour spectrum reattivo audio 1080p 30 fps, chiedimi prima","concert"));
 profiles_.back().id="gen-concert-spectrum";profiles_.back().name="Concert Spectrum Reactive";profiles_.back().favorite=true;
 add(generate("DJ club tunnel beat cassa rapido 720p","club"));
 profiles_.back().id="gen-club-tunnel";profiles_.back().name="Club Tunnel Beat";
 add(generate("spettacolo teatrale ribbon ambient delicato preciso","theatre"));
 profiles_.back().id="gen-theatre-ribbon";profiles_.back().name="Theatre Ribbon Ambient";profiles_.back().locked=true;
 add(generate("broadcast studio plasma reattivo qualita rigorosa 1080p 1 layer","broadcast"));
 profiles_.back().id="gen-broadcast-plasma";profiles_.back().name="Broadcast Plasma Reactive";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert Generative";templates_.back().locked=false;
 log("init 4 profili generative generati da descrizione");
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
  else if(op=="layers")c.layers=clampi(c.layers+num,1,8);
  else if(op=="energy-target")c.energy_target_pct=clampi(c.energy_target_pct+num,5,95);
  else if(op=="reactivity")c.reactivity_pct=clampi(c.reactivity_pct+num,0,20);
  else if(op=="trail-frames")c.trail_frames=clampi(c.trail_frames+num,1,32);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="bands")c.bands=clampi(c.bands+num,0,8);
  else if(op=="sim-frames")c.sim_frames=clampi(c.sim_frames+num,1,32);
  else if(op=="sim-budget")c.sim_budget_ms=clampi(c.sim_budget_ms+num,10,2000);
  else if(op=="dark-budget")c.dark_budget=clampi(c.dark_budget+num,0,64);
  else if(op=="width-px"){int idx=0;for(int i=0;i<7;i++)if(kWidths[i]==c.width_px)idx=i;c.width_px=kWidths[clampi(idx+num,0,6)];}
  else if(op=="blend-steps")c.blend_steps=clampi(c.blend_steps+num,0,3);
  else if(op=="frame-cache")c.frame_cache=clampi(c.frame_cache+num,0,128);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="dark-cap-pct")c.dark_cap_pct=clampi(c.dark_cap_pct+num,0,100);
  else if(op=="hold-seconds")c.hold_seconds=clampi(c.hold_seconds+num,0,120);
  else if(op=="brightness")c.brightness_pct=clampi(c.brightness_pct+num,5,150);
  else if(op=="pixel-cap")c.pixel_cap=clampi(c.pixel_cap+num,0,400000);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="policy")c.policy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="strict-quality")c.strict_quality=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-flash")c.allow_flash=num?1:0;
  else if(op=="height")c.height_px=clampi(c.height_px+num*2,240,2160);
  else if(op=="fps")c.fps=clampi(c.fps+num,1,120);
  else if(op=="particles")c.particle_count=clampi(c.particle_count+num,0,400);
  else if(op=="beat-required")c.beat_required=num?1:0;
  else if(op=="palette")c.palette=clampi(c.palette+num,0,3);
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
 for(auto&p:o)keys.push_back(sort_idx==1?p.layers:sort_idx==2?p.energy_target_pct:
  sort_idx==3?p.sim_frames:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.blend_steps:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo generative");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.purpose+"/"+p.policy+"/"+p.scope]++;
  auto m=gen_metrics(p);
  if(p.trail_frames>p.frame_cache&&p.frame_cache>0)o.push_back(p.id+": trail frames oltre frame cache");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.coverage_pct<p.energy_target_pct)o.push_back(p.id+": coverage sotto energy-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom CPU sotto il minimo");
  if(m.dark_pixels>p.pixel_cap)o.push_back(p.id+": pixel scuri oltre cap");
  if(p.bands==0)o.push_back(p.id+": nessuna banda SIM dichiarata");
  if(p.dark_budget==0&&m.pixels_dark>0)o.push_back(p.id+": dark budget zero con frame scuri nel probe");
  if(m.missing_bands>0)o.push_back(p.id+": bande oltre le 4 SIM nel probe");
  if(m.bands_seen<p.bands)o.push_back(p.id+": bande dichiarate oltre le 4 SIM, non tutte esercitate nel probe");
  if(p.brightness_pct<40)o.push_back(p.id+": luminosita bassa, coverage a rischio");
  if(p.hold_seconds==0&&p.blend_steps>0)o.push_back(p.id+": hold zero con blend steps");
  if(p.frame_cache==0)o.push_back(p.id+": frame cache zero");
  if(p.description.empty())o.push_back(p.id+": descrizione generative assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.sim_budget_ms>100)o.push_back(p.id+": sim budget oltre 100ms");
  if(m.renders_ok==0)o.push_back(p.id+": render rifiutato nel probe genvis");
  if(p.beat_required&&p.scope=="monitor")o.push_back(p.id+": beat richiesto con scope monitor");
  if(p.fps>60)o.push_back(p.id+": fps oltre 60, probe CPU bounded 128px");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo purpose/policy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,purpose,policy,scope,layers,energy_target,reactivity,trail_frames,confidence_floor,bands,sim_frames,sim_budget_ms,dark_budget,width_px,blend_steps,frame_cache,confidence,coverage,frames_ok,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.policy<<","<<p.scope<<","<<p.layers<<","<<p.energy_target_pct<<","<<p.reactivity_pct<<","<<p.trail_frames<<","<<p.confidence_floor_pct<<","<<p.bands<<","<<p.sim_frames<<","<<p.sim_budget_ms<<","<<p.dark_budget<<","<<p.width_px<<","<<p.blend_steps<<","<<p.frame_cache<<","<<p.confidence_pct<<","<<s.coverage_pct<<","<<s.frames_ok<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Generative visuals (S20.05, TX OFF, raster genvis CPU, SIM bands)\n\n| id | name | purpose | policy | coverage | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.policy<<" | "<<s.coverage_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili generative: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.policy<<"/"<<p.scope<<" ] layers "<<p.layers<<" energyTarget "<<p.energy_target_pct<<"% simFrames "<<p.sim_frames<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.policy<<"|"<<p.scope
  <<"|"<<p.layers<<"|"<<p.energy_target_pct<<"|"<<p.reactivity_pct<<"|"<<p.trail_frames<<"|"<<p.confidence_floor_pct
  <<"|"<<p.bands<<"|"<<p.sim_frames<<"|"<<p.sim_budget_ms<<"|"<<p.dark_budget<<"|"<<p.width_px
  <<"|"<<p.blend_steps<<"|"<<p.frame_cache<<"|"<<p.confidence_pct<<"|"<<p.dark_cap_pct<<"|"<<p.hold_seconds
  <<"|"<<p.brightness_pct<<"|"<<p.min_headroom_pct<<"|"<<p.pixel_cap<<"|"<<p.strict_quality
  <<"|"<<p.confirm_required<<"|"<<p.allow_flash<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0)
  <<"|"<<p.height_px<<"|"<<p.fps<<"|"<<p.particle_count<<"|"<<p.beat_required<<"|"<<p.palette;return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.policy=t[4];p.scope=t[5];
  p.layers=std::stoi(t[6]);p.energy_target_pct=std::stoi(t[7]);p.reactivity_pct=std::stoi(t[8]);
  p.trail_frames=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.bands=std::stoi(t[11]);
  if(v1){p.sim_frames=6;p.sim_budget_ms=16;p.dark_budget=4;p.width_px=1280;
   p.blend_steps=1;p.frame_cache=32;p.confidence_pct=80;p.dark_cap_pct=90;p.hold_seconds=30;
   p.brightness_pct=100;p.min_headroom_pct=10;p.pixel_cap=200000;p.strict_quality=1;
   p.confirm_required=1;p.allow_flash=0;p.output_enabled=0;}
  else{p.sim_frames=std::stoi(t[12]);p.sim_budget_ms=std::stoi(t[13]);
   p.dark_budget=std::stoi(t[14]);p.width_px=std::stoi(t[15]);
   p.blend_steps=std::stoi(t[16]);p.frame_cache=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.dark_cap_pct=std::stoi(t[19]);
   p.hold_seconds=std::stoi(t[20]);p.brightness_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.pixel_cap=std::stoi(t[23]);
   p.strict_quality=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_flash=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";
   if(t.size()>37){p.height_px=std::stoi(t[33]);p.fps=std::stoi(t[34]);
    p.particle_count=std::stoi(t[35]);p.beat_required=std::stoi(t[36]);
    p.palette=std::stoi(t[37]);}}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-GENDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\nprobeOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-GENDEPTH-2"&&lines[0]!="LUMEN-GENDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-GENDEPTH-1";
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
 std::ostringstream o;o<<"gendepth: "<<profiles_.size()<<" profili generative (raster genvis CPU, bande SIM, nessun audio reale), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.purpose<<"/"<<p.policy<<" energyTarget "<<p.energy_target_pct
  <<"% bands "<<p.bands<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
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
  g.scope=g.scope=="monitor"?"ambient":"monitor";
  g.energy_target_pct=clampi(g.energy_target_pct+5,5,95);
  g.id="gen-"+slug(g.purpose+"-"+g.policy+"-tight");base=g.id;}
 while(find(g.id))g.id=base+"-"+std::to_string(++k);
 if(fav_only){bool any=false;for(auto&p:profiles_)if(p.favorite)any=true;
  if(!any){if(err)*err="nessun preferito come riferimento";return std::nullopt;}}
 Proposal pr;pr.profile=g;pr.purpose=std::string(purpose);
 pr.score=stats(g).score/100.0;
 pr.rationale="generato da descrizione '"+desc+"': purpose "+g.purpose+", scene "+g.policy+
  ", scope "+g.scope+", confidenza "+std::to_string(g.confidence_pct)+"%";
 return pr;
}
std::string Registry::preview(const Proposal& p)const{
 auto s=stats(p.profile);auto m=gen_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima generative "<<p.profile.name<<" ["<<p.profile.purpose<<"/"<<p.profile.policy<<"/"<<p.profile.scope
  <<"] simFrames "<<p.profile.sim_frames<<" layers "<<p.profile.layers
  <<" coverage "<<m.coverage_pct<<"% framesOk "<<m.frames_ok
  <<" pixelsLit "<<m.pixels_lit<<" darkPixels "<<m.dark_pixels
  <<" layersUsed "<<m.layers_used<<" headroom "<<m.eff_headroom_pct
  <<"% pixelsDark "<<m.pixels_dark<<" rendersOk "<<m.renders_ok<<"/"<<m.renders<<" meanLumaX100 "<<m.mean_luma_x100<<" scene "<<m.scene_name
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
  "; raster genvis CPU etichettato, bande SIM, strict quality, confirm richiesto, output OFF; apply scrive solo nel registry, probe solo su frame raster bounded 128px (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=gen_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.dark_pixels>p->pixel_cap){if(err)*err="stage rifiutato: pixel scuri oltre cap";return false;}
 if(m.violations.find("flash-risk")!=std::string::npos&&!p->allow_flash){if(err)*err="stage rifiutato: flash risk non consentito";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/energy-target";return false;}
 if(m.coverage_pct<p->energy_target_pct){if(err)*err="stage rifiutato: coverage sotto energy-target";return false;}
 if(p->bands==0){if(err)*err="stage rifiutato: nessuna banda SIM dichiarata";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:gen:"+p->id+":scope"+p->scope+":txOff";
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
   "\",\"layers\":%d,\"energyTargetPct\":%d,\"reactivityPct\":%d,\"trailFrames\":%d,"
   "\"confidenceFloorPct\":%d,\"bands\":%d,\"simFrames\":%d,\"simBudgetMs\":%d,"
   "\"darkBudget\":%d,\"widthPx\":%d,\"blendSteps\":%d,\"frameCache\":%d,"
   "\"confidencePct\":%d,\"darkCapPct\":%d,\"holdSeconds\":%d,\"brightnessPct\":%d,"
   "\"minHeadroomPct\":%d,\"pixelCap\":%d,\"strictQuality\":%d,\"confirmRequired\":%d,"
   "\"allowFlash\":%d,\"heightPx\":%d,\"fps\":%d,\"particleCount\":%d,\"beatRequired\":%d,\"palette\":%d,\"coveragePct\":%d,\"framesOk\":%d,\"violations\":%d,",
   p.layers,p.energy_target_pct,p.reactivity_pct,p.trail_frames,
   p.confidence_floor_pct,p.bands,p.sim_frames,p.sim_budget_ms,
   p.dark_budget,p.width_px,p.blend_steps,p.frame_cache,
   p.confidence_pct,p.dark_cap_pct,p.hold_seconds,p.brightness_pct,
   p.min_headroom_pct,p.pixel_cap,p.strict_quality,p.confirm_required,
   p.allow_flash,p.height_px,p.fps,p.particle_count,p.beat_required,p.palette,s.coverage_pct,s.frames_ok,s.violations);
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
} // namespace lumen::gendepth

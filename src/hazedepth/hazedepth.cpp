#include "lumen/hazedepth/hazedepth.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::hazedepth {
namespace {
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"haze":o;}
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
 int v[]={x.emitters,x.uniformity_target_pct,x.gradient_tolerance_pct,x.fan_history,
  x.confidence_floor_pct,x.zones,x.sim_steps,x.sim_budget_ms,
  x.hotspot_budget,x.grid_cells,x.settle_steps,x.field_cache,
  x.confidence_pct,x.void_cap_pct,x.decay_seconds,x.density_pct,
  x.min_headroom_pct,x.hotspot_cap,x.strict_uniformity,x.confirm_required,
  x.allow_airflow,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
const int kGrids[]={256,512,1024,2048,4096,8192,16384};
bool grid_ok(int r){for(int v:kGrids)if(v==r)return true;return false;}
int snap_grid(double v){int best=kGrids[0];
 for(int r:kGrids)if(std::abs(r-v)<std::abs(best-v))best=r;return best;}
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}))return bad("purpose non valido");
 if(!in_list(x.policy,{"oil","water-glycol","co2","dry-ice"}))return bad("policy non valida (oil|water-glycol|co2|dry-ice)");
 if(!in_list(x.scope,{"even","layered","jets","mixed"}))return bad("scope non valido (even|layered|jets|mixed)");
 if(x.emitters<1||x.emitters>8)return bad("emitters 1..8");
 if(x.uniformity_target_pct<30||x.uniformity_target_pct>95)return bad("uniformity-target 30..95");
 if(x.gradient_tolerance_pct<1||x.gradient_tolerance_pct>20)return bad("jitter tolerance 1..20");
 if(x.fan_history<1||x.fan_history>32)return bad("event history 1..32");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.zones<0||x.zones>8)return bad("zones 0..8");
 if(x.sim_steps<1||x.sim_steps>32)return bad("probe frames 1..32");
 if(x.sim_budget_ms<10||x.sim_budget_ms>2000)return bad("haze budget 10..2000ms");
 if(x.hotspot_budget<0||x.hotspot_budget>64)return bad("sync budget 0..64");
 if(!grid_ok(x.grid_cells))return bad("grid cells non standard (256..16384)");
 if(x.settle_steps<0||x.settle_steps>3)return bad("settle steps 0..3");
 if(x.field_cache<0||x.field_cache>128)return bad("history cache 0..128");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.void_cap_pct<0||x.void_cap_pct>100)return bad("error cap pct 0..100");
 if(x.decay_seconds<0||x.decay_seconds>120)return bad("decay seconds 0..120");
 if(x.density_pct<5||x.density_pct>100)return bad("amplitude 5..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.hotspot_cap<0||x.hotspot_cap>4096)return bad("hotspot cap 0..4096");
 if((x.strict_uniformity!=0&&x.strict_uniformity!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_airflow!=0&&x.allow_airflow!=1))return bad("flag haze 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, simulazione CPU)");
 return true;
}
namespace {
// Declared fluid model constants (diffusion, persistence, extinction):
// model values for the CPU probe, not lab measurements.
struct Fluid { double diffusion, persistence, extinction; };
Fluid fluid_of(const Profile& x){
 if(x.policy=="oil")return {0.10,0.995,1.35};
 if(x.policy=="co2")return {0.22,0.90,1.10};
 if(x.policy=="dry-ice")return {0.16,0.94,0.85};
 return {0.18,0.97,1.0};}  // water-glycol
} // namespace
HazeMetrics haze_metrics_uncached(const Profile& x){
 HazeMetrics m;
 // Real CPU density-field simulation: emitters inject into a 2D grid,
 // then sim_steps of diffusion + decay (+ airflow advection / settle).
 int W=64; int H=std::max(4,x.grid_cells/W); int N=W*H;
 std::vector<double> f(N,0.0), g(N,0.0);
 Fluid fl=fluid_of(x);
 int em=clampi(x.emitters,1,8);
 int zones=std::max(1,std::min(x.zones,8));
 double inject=x.density_pct/100.0;
 int cols=(int)std::ceil(std::sqrt((double)em));
 int rows=(em+cols-1)/cols;
 for(int e=0;e<em;e++){
  int cx=cols>1?clampi((int)std::lround((0.15+0.7*(e%cols)/(cols-1))*(W-1)),0,W-1):W/2;
  int cy=rows>1?clampi((int)std::lround((0.2+0.6*(e/cols)/(rows-1))*(H-1)),0,H-1):H/2;
  if(x.scope=="jets")cy=clampi((int)std::lround(0.85*(H-1)),0,H-1);
  else if(x.scope=="layered")cy=clampi((int)std::lround((0.25+0.25*(e%3))*(H-1)),0,H-1);
  else if(x.scope=="mixed"&&e%2)cy=clampi((int)std::lround(0.7*(H-1)),0,H-1);
  for(int dy=-5;dy<=5;dy++)for(int dx=-5;dx<=5;dx++){
   int xx=cx+dx,yy=cy+dy; if(xx<0||yy<0||xx>=W||yy>=H)continue;
   double d2=dx*dx+dy*dy; f[yy*W+xx]+=inject*std::exp(-d2/12.0);}}
 int steps=std::max(1,x.sim_steps)*24;
 double decay=std::pow(fl.persistence,
     0.05*30.0/std::max(1,x.decay_seconds));
 // fan mixing toward the field mean (declared model term)
 double mix=x.allow_airflow?0.008+0.001*std::min(32,x.fan_history):0.002;
 for(int step=0;step<steps;step++){
  double mean0=0; for(double v:f)mean0+=v; mean0/=std::max(1,N);
  for(int y=0;y<H;y++)for(int xx=0;xx<W;xx++){
   double c=f[y*W+xx];
   double l=f[y*W+std::max(0,xx-1)],r=f[y*W+std::min(W-1,xx+1)];
   double u=f[std::max(0,y-1)*W+xx],d=f[std::min(H-1,y+1)*W+xx];
   double v=c+2*fl.diffusion*((l+r+u+d)*0.25-c);
   v+=mix*(mean0-v);
   if(x.allow_airflow&&x.settle_steps>0&&xx>0)
    v=v*0.98+f[y*W+xx-1]*0.02*std::min(3,x.settle_steps)/3.0;
   g[y*W+xx]=v*decay;}
  f.swap(g);}
 double sum=0,mx=0; for(double v:f){sum+=v;mx=std::max(mx,v);}
 double mean=N?sum/N:0;
 unsigned long long h=1469598103934665603ULL;
 for(int i=0;i<N;i+=7){h^=(unsigned long long)std::llround(f[i]*100000.0);h*=1099511628211ULL;}
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",h);m.checksum=buf;
 int uniform=0,voidc=0,hot=0,lit=0,spikes=0;
 double grad_tol=x.gradient_tolerance_pct/100.0*std::max(mean,1e-9)*8.0;
 for(int y=0;y<H;y++)for(int xx=0;xx<W;xx++){
  double v=f[y*W+xx];
  if(mean>0&&v>=0.45*mean&&v<=1.9*mean)uniform++;
  if(mean>0&&v<0.25*mean)voidc++;
  if(mean>0&&v>2.2*mean)hot++;
  if(v>0.05*std::max(mx,1e-9))lit++;
  if(xx+1<W&&std::abs(f[y*W+xx+1]-v)>grad_tol)spikes++;}
 // Beer-Lambert rays across rows: transmittance exp(-k*sum density*dx)
 int rays=0,visible=0; double tsum=0;
 for(int y=2;y<H;y+=std::max(1,H/8)){
  double path=0; for(int xx=0;xx<W;xx++)path+=f[y*W+xx];
  double t=std::exp(-fl.extinction*path/W*60.0); tsum+=t; rays++;
  if(t>0.15&&t<0.92)visible++;}
 m.cells_total=N; m.uniform_cells=uniform; m.void_cells=voidc;
 m.hotspot_cells=hot; m.lit_cells=lit; m.gradient_spikes=spikes;
 m.bad_cells=voidc+hot; m.events=lit+spikes;
 m.coverage_pct=N?clampi((int)std::lround(100.0*uniform/N),0,100):0;
 m.covered_cells=uniform; m.emitters_used=em; m.zones_seen=std::min(zones,em);
 m.dark_zones=x.zones>em?x.zones-em:0;
 m.airflow_zones=(x.allow_airflow&&x.settle_steps>0)?zones:0;
 m.beam_visible_rays=visible; m.ray_matches=rays;
 m.mean_density_x100=(int)std::lround(mean*100.0);
 m.eff_coverage_pct=m.coverage_pct;
 m.eff_uniformity_target_pct=x.uniformity_target_pct; m.eff_zones=x.zones;
 m.eff_gradient_tolerance_pct=x.gradient_tolerance_pct;
 m.fluid_name=x.policy; m.scope_kind=x.scope;
 bool cache_ok=x.field_cache==0||em<=x.field_cache;
 m.field_ok=mean>0&&cache_ok&&m.coverage_pct>0;
 double cost=(double)N*steps*2e-5;  // declared CPU cost model ms
 m.eff_headroom_pct=x.sim_budget_ms>0
  ?clampi((int)std::lround(100.0*(x.sim_budget_ms-cost)/x.sim_budget_ms),-100,100):0;
 m.within_budget=m.field_ok&&x.zones>0&&m.bad_cells<=x.hotspot_cap&&
  m.coverage_pct>=x.uniformity_target_pct&&cost<=x.sim_budget_ms&&
  (!x.strict_uniformity||m.coverage_pct>=std::min(95,x.uniformity_target_pct+5));
 std::vector<std::string> codes;
 if(hot>x.hotspot_budget&&x.hotspot_budget>0)codes.push_back("hotspots-over-budget");
 if(x.hotspot_budget==0&&hot>0)codes.push_back("hotspot-budget-zero");
 if(m.bad_cells>x.hotspot_cap)codes.push_back("bad-cells-over-cap");
 if(N>0&&100*voidc/N>x.void_cap_pct)codes.push_back("void-pct-over-cap");
 if(spikes>0&&x.gradient_tolerance_pct<3)codes.push_back("gradient-spikes-present");
 if(m.coverage_pct<x.uniformity_target_pct)codes.push_back("uniformity-below-target");
 if(m.airflow_zones>0&&!x.allow_airflow)codes.push_back("airflow-not-allowed");
 if(x.zones==0)codes.push_back("no-zone");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.field_ok)codes.push_back("field-incomplete");
 if(!cache_ok)codes.push_back("field-cache-over");
 if(x.settle_steps>0&&x.allow_airflow&&m.airflow_zones==0)
  codes.push_back("airflow-not-observed");
 if(x.strict_uniformity&&m.coverage_pct<std::min(95,x.uniformity_target_pct+5))
  codes.push_back("strict-uniformity-missing");
 if(voidc>0)codes.push_back("voids-present");
 if(rays>0&&visible==0)codes.push_back("no-beam-visible-ray");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}

HazeMetrics haze_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,HazeMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 HazeMetrics m=haze_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=haze_metrics(x);
 s.coverage_pct=m.coverage_pct;
 s.covered_cells=m.covered_cells;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&(m.airflow_zones==0||x.allow_airflow==1);
 int w=0;
 if(x.fan_history>x.field_cache&&x.field_cache>0)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.coverage_pct<x.uniformity_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.bad_cells>x.hotspot_cap)w++;
 if(x.zones==0)w++;
 if(x.hotspot_budget==0)w++;
 if(x.decay_seconds==0&&x.settle_steps>0)w++;
 if(x.field_cache==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.sim_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.coverage_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.bad_cells<=x.hotspot_cap&&m.within_budget&&m.coverage_pct>=x.uniformity_target_pct&&x.zones>0&&
   (m.airflow_zones==0||x.allow_airflow==1);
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
 // fluid policy keywords; machine output is never inferred
 if(has(t,"ghiaccio secco")||has(t,"dry ice")||has(t,"dry-ice")||has(t,"nebbia bassa")){p.policy="dry-ice";signals++;}
 else if(has(t,"co2")||has(t,"jet")||has(t,"cannone")){p.policy="co2";signals++;}
 else if(has(t,"olio")||has(t,"oil")||has(t,"cracker")){p.policy="oil";signals++;}
 else if(has(t,"glicole")||has(t,"glycol")||has(t,"acqua")||has(t,"water")){p.policy="water-glycol";signals++;}
 if(has(t,"getti")||has(t,"jets")||has(t,"colonne")){p.scope="jets";signals++;}
 else if(has(t,"strati")||has(t,"layered")||has(t,"layer")){p.scope="layered";signals++;}
 else if(has(t,"misto")||has(t,"mixed")){p.scope="mixed";signals++;}
 else if(has(t,"uniforme")||has(t,"even")||has(t,"omogeneo")){p.scope="even";signals++;}
 if(has(t,"accendi")||has(t,"turn on")||has(t,"spara")||has(t,"fire haze")||
    has(t,"physical output")||has(t,"invia dmx")||has(t,"send dmx")||has(t,"trasmetti")){
  p.note="accensione/output non inferiti: TX OFF, solo simulazione campo CPU";signals++;}
 if(has(t,"senza aria")||has(t,"no airflow")||has(t,"no fan")){
  p.allow_airflow=0;p.settle_steps=0;signals++;}
 if(has(t,"uniformita rigorosa")||has(t,"strict uniformity")||has(t,"molto uniforme")){
  p.strict_uniformity=1;p.uniformity_target_pct=85;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"leggero")||has(t,"lightweight")||has(t,"rapido")||has(t,"quick")){
  p.emitters=2;p.zones=1;p.sim_steps=3;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.uniformity_target_pct=85;p.gradient_tolerance_pct=5;p.strict_uniformity=1;signals++;}
 if(has(t,"tour")||has(t,"arena")||has(t,"stadio")){
  p.zones=6;p.fan_history=12;p.emitters=6;signals++;}
 if(has(t,"denso")||has(t,"dense")||has(t,"fitto")){p.density_pct=95;signals++;}
 if(has(t,"delicato")||has(t,"calmo")||has(t,"soft")){p.density_pct=45;signals++;}
 double v=0;
 if(num_near(t,{"emettitori","emitters","macchine"},v)&&v>=1&&v<=8){p.emitters=(int)v;signals++;}
 if(num_near(t,{"zone","zones"},v)&&v>=0&&v<=8){p.zones=(int)v;signals++;}
 if(num_near(t,{"celle","cells"},v)&&v>=256&&v<=16384){p.grid_cells=snap_grid(v);signals++;}
 if(num_near(t,{"passi","steps"},v)&&v>=1&&v<=32){p.sim_steps=(int)v;signals++;}
 if(num_near(t,{"densita","density"},v)&&v>=5&&v<=100){p.density_pct=(int)v;signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="haze-"+slug(p.purpose+"-"+p.policy+"-"+p.scope);
 p.name=p.purpose+" "+p.policy+" "+p.scope+" haze";
 p.tags={p.purpose,p.policy,p.scope};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto tour haze glicole uniforme 4 zone, chiedimi prima","concert"));
 profiles_.back().id="haze-concert-water-glycol";profiles_.back().name="Concert Haze Water-Glycol Even";profiles_.back().favorite=true;
 add(generate("DJ club haze co2 getti rapido","club"));
 profiles_.back().id="haze-club-co2";profiles_.back().name="Club Haze CO2 Jets";
 add(generate("spettacolo teatrale haze olio strati preciso accurato","theatre"));
 profiles_.back().id="haze-theatre-oil";profiles_.back().name="Theatre Haze Oil Layered";profiles_.back().locked=true;
 add(generate("broadcast studio haze ghiaccio secco misto uniformita rigorosa","broadcast"));
 profiles_.back().id="haze-broadcast-dry-ice";profiles_.back().name="Broadcast Haze Dry-Ice Mixed";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert Haze";templates_.back().locked=false;
 log("init 4 profili haze generati da descrizione");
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
  else if(op=="emitters")c.emitters=clampi(c.emitters+num,1,8);
  else if(op=="uniformity-target")c.uniformity_target_pct=clampi(c.uniformity_target_pct+num,30,95);
  else if(op=="gradient-tolerance")c.gradient_tolerance_pct=clampi(c.gradient_tolerance_pct+num,1,20);
  else if(op=="fan-history")c.fan_history=clampi(c.fan_history+num,1,32);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="zones")c.zones=clampi(c.zones+num,0,8);
  else if(op=="sim-steps")c.sim_steps=clampi(c.sim_steps+num,1,32);
  else if(op=="sim-budget")c.sim_budget_ms=clampi(c.sim_budget_ms+num,10,2000);
  else if(op=="hotspot-budget")c.hotspot_budget=clampi(c.hotspot_budget+num,0,64);
  else if(op=="grid-cells"){int idx=0;for(int i=0;i<7;i++)if(kGrids[i]==c.grid_cells)idx=i;c.grid_cells=kGrids[clampi(idx+num,0,6)];}
  else if(op=="settle-steps")c.settle_steps=clampi(c.settle_steps+num,0,3);
  else if(op=="field-cache")c.field_cache=clampi(c.field_cache+num,0,128);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="void-cap-pct")c.void_cap_pct=clampi(c.void_cap_pct+num,0,100);
  else if(op=="decay-seconds")c.decay_seconds=clampi(c.decay_seconds+num,0,120);
  else if(op=="density")c.density_pct=clampi(c.density_pct+num,5,100);
  else if(op=="hotspot-cap")c.hotspot_cap=clampi(c.hotspot_cap+num,0,4096);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="policy")c.policy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="strict-uniformity")c.strict_uniformity=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-airflow")c.allow_airflow=num?1:0;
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
 for(auto&p:o)keys.push_back(sort_idx==1?p.emitters:sort_idx==2?p.uniformity_target_pct:
  sort_idx==3?p.sim_steps:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.settle_steps:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo haze");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.purpose+"/"+p.policy+"/"+p.scope]++;
  auto m=haze_metrics(p);
  if(p.fan_history>p.field_cache&&p.field_cache>0)o.push_back(p.id+": event history oltre history cache");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.coverage_pct<p.uniformity_target_pct)o.push_back(p.id+": coverage haze sotto uniformity-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom haze sotto il minimo");
  if(m.bad_cells>p.hotspot_cap)o.push_back(p.id+": celle void/hotspot oltre cap");
  if(p.zones==0)o.push_back(p.id+": nessuna variante dichiarata");
  if(p.hotspot_budget==0&&m.covered_cells>0)o.push_back(p.id+": sync budget zero con sync error nel probe");
  if(m.dark_zones>0)o.push_back(p.id+": stream non locked nel simulazione CPU");
  if(m.zones_seen<p.zones)o.push_back(p.id+": varianti dichiarate oltre gli stream usati, non tutte esercitate nel probe");
  if(p.density_pct<20)o.push_back(p.id+": ampiezza PCM bassa nel probe");
  if(p.decay_seconds==0&&p.settle_steps>0)o.push_back(p.id+": decay seconds zero con silence steps");
  if(p.field_cache==0)o.push_back(p.id+": history cache zero");
  if(p.description.empty())o.push_back(p.id+": descrizione haze assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.sim_budget_ms>100)o.push_back(p.id+": haze budget oltre 100ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo purpose/policy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,purpose,policy,scope,emitters,lock_target,jitter_tolerance,fan_history,confidence_floor,zones,sim_steps,sim_budget_ms,hotspot_budget,grid_cells,settle_steps,field_cache,confidence,coverage,covered_cells,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.policy<<","<<p.scope<<","<<p.emitters<<","<<p.uniformity_target_pct<<","<<p.gradient_tolerance_pct<<","<<p.fan_history<<","<<p.confidence_floor_pct<<","<<p.zones<<","<<p.sim_steps<<","<<p.sim_budget_ms<<","<<p.hotspot_budget<<","<<p.grid_cells<<","<<p.settle_steps<<","<<p.field_cache<<","<<p.confidence_pct<<","<<s.coverage_pct<<","<<s.covered_cells<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Haze haze (S18.04, TX OFF, simulazione campo densita CPU)\n\n| id | name | purpose | policy | coverage | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.policy<<" | "<<s.coverage_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili haze: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.policy<<"/"<<p.scope<<" ] emitters "<<p.emitters<<" uniformityTarget "<<p.uniformity_target_pct<<"% simSteps "<<p.sim_steps<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.policy<<"|"<<p.scope
  <<"|"<<p.emitters<<"|"<<p.uniformity_target_pct<<"|"<<p.gradient_tolerance_pct<<"|"<<p.fan_history<<"|"<<p.confidence_floor_pct
  <<"|"<<p.zones<<"|"<<p.sim_steps<<"|"<<p.sim_budget_ms<<"|"<<p.hotspot_budget<<"|"<<p.grid_cells
  <<"|"<<p.settle_steps<<"|"<<p.field_cache<<"|"<<p.confidence_pct<<"|"<<p.void_cap_pct<<"|"<<p.decay_seconds
  <<"|"<<p.density_pct<<"|"<<p.min_headroom_pct<<"|"<<p.hotspot_cap<<"|"<<p.strict_uniformity
  <<"|"<<p.confirm_required<<"|"<<p.allow_airflow<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.policy=t[4];p.scope=t[5];
  p.emitters=std::stoi(t[6]);p.uniformity_target_pct=std::stoi(t[7]);p.gradient_tolerance_pct=std::stoi(t[8]);
  p.fan_history=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.zones=std::stoi(t[11]);
  if(v1){p.sim_steps=6;p.sim_budget_ms=16;p.hotspot_budget=4;p.grid_cells=4096;
   p.settle_steps=1;p.field_cache=32;p.confidence_pct=80;p.void_cap_pct=10;p.decay_seconds=30;
   p.density_pct=80;p.min_headroom_pct=10;p.hotspot_cap=512;p.strict_uniformity=1;
   p.confirm_required=1;p.allow_airflow=1;p.output_enabled=0;}
  else{p.sim_steps=std::stoi(t[12]);p.sim_budget_ms=std::stoi(t[13]);
   p.hotspot_budget=std::stoi(t[14]);p.grid_cells=std::stoi(t[15]);
   p.settle_steps=std::stoi(t[16]);p.field_cache=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.void_cap_pct=std::stoi(t[19]);
   p.decay_seconds=std::stoi(t[20]);p.density_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.hotspot_cap=std::stoi(t[23]);
   p.strict_uniformity=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_airflow=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-HAZEDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\nprobeOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-HAZEDEPTH-2"&&lines[0]!="LUMEN-HAZEDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-HAZEDEPTH-1";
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
 std::ostringstream o;o<<"hazedepth: "<<profiles_.size()<<" profili haze (simulazione campo densita CPU, nessuna macchina haze reale), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.purpose<<"/"<<p.policy<<" uniformityTarget "<<p.uniformity_target_pct
  <<"% zones "<<p.zones<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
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
  g.scope=g.scope=="mixed"?"even":"mixed";
  g.uniformity_target_pct=clampi(g.uniformity_target_pct+10,30,95);
  g.id="haze-"+slug(g.purpose+"-"+g.policy+"-tight");base=g.id;}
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
 auto s=stats(p.profile);auto m=haze_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima haze "<<p.profile.name<<" ["<<p.profile.purpose<<"/"<<p.profile.policy<<"/"<<p.profile.scope
  <<"] simSteps "<<p.profile.sim_steps<<" emitters "<<p.profile.emitters
  <<" coverage "<<m.coverage_pct<<"% coveredCells "<<m.covered_cells
  <<" uniformCells "<<m.uniform_cells<<" badCells "<<m.bad_cells
  <<" emittersUsed "<<m.emitters_used<<" headroom "<<m.eff_headroom_pct
  <<"% hotspotCells "<<m.hotspot_cells<<" policy "<<m.fluid_name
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
  "; simulazione CPU etichettata, strict uniformity, confirm richiesto, output OFF; apply scrive solo nel registry, haze solo su campo sintetico nel probe (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=haze_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.bad_cells>p->hotspot_cap){if(err)*err="stage rifiutato: celle void/hotspot oltre cap";return false;}
 if(m.airflow_zones>0&&!p->allow_airflow){if(err)*err="stage rifiutato: airflow non consentito";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/lock/uniformity-target";return false;}
 if(m.coverage_pct<p->uniformity_target_pct){if(err)*err="stage rifiutato: coverage haze sotto uniformity-target";return false;}
 if(p->zones==0){if(err)*err="stage rifiutato: nessuna variante dichiarata";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:haze:"+p->id+":scope"+p->scope+":txOff";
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
   "\",\"emitters\":%d,\"uniformityTargetPct\":%d,\"gradientTolerancePct\":%d,\"fanHistory\":%d,"
   "\"confidenceFloorPct\":%d,\"zones\":%d,\"simSteps\":%d,\"simBudgetMs\":%d,"
   "\"hotspotBudget\":%d,\"gridCells\":%d,\"settleSteps\":%d,\"fieldCache\":%d,"
   "\"confidencePct\":%d,\"voidCapPct\":%d,\"decaySeconds\":%d,\"densityPct\":%d,"
   "\"minHeadroomPct\":%d,\"hotspotCap\":%d,\"strictUniformity\":%d,\"confirmRequired\":%d,"
   "\"allowAirflow\":%d,\"coveragePct\":%d,\"coveredCells\":%d,\"violations\":%d,",
   p.emitters,p.uniformity_target_pct,p.gradient_tolerance_pct,p.fan_history,
   p.confidence_floor_pct,p.zones,p.sim_steps,p.sim_budget_ms,
   p.hotspot_budget,p.grid_cells,p.settle_steps,p.field_cache,
   p.confidence_pct,p.void_cap_pct,p.decay_seconds,p.density_pct,
   p.min_headroom_pct,p.hotspot_cap,p.strict_uniformity,p.confirm_required,
   p.allow_airflow,s.coverage_pct,s.covered_cells,s.violations);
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
} // namespace lumen::hazedepth

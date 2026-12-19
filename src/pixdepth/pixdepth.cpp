#include "lumen/pixdepth/pixdepth.hpp"
#include "lumen/led2/pixel_map.hpp"
#include "lumen/led2/pixel_patch.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::pixdepth {
namespace {
namespace l2 = lumen::led2;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"pix":o;}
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
 int v[]={x.fixtures,x.assigned_target_pct,x.empty_tolerance_pct,x.genCount,
  x.confidence_floor_pct,x.universes,x.probe_steps,x.probe_budget_ms,
  x.channel_budget,x.gamma_x1000,x.swap_steps,x.cell_window,
  x.confidence_pct,x.overlap_cap_pct,x.frame_ms,x.sample_pct,
  x.min_headroom_pct,x.uncovered_cap,x.serpentine,x.confirm_required,
  x.allow_source,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}))return bad("purpose non valido");
 if(!in_list(x.policy,{"nearest","bilinear","serpentine","source"}))return bad("policy non valida (nearest|bilinear|serpentine|source)");
 if(!in_list(x.scope,{"full","grid","content","patch"}))return bad("scope non valido (full|grid|content|patch)");
 if(x.fixtures<4||x.fixtures>240)return bad("fixtures 4..240");
 if(x.assigned_target_pct<30||x.assigned_target_pct>100)return bad("assigned-target 30..100");
 if(x.empty_tolerance_pct<0||x.empty_tolerance_pct>80)return bad("empty tolerance 0..80");
 if(x.genCount<1||x.genCount>7)return bad("genCount 1..7");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.universes<0||x.universes>16)return bad("universes 0..16");
 if(x.probe_steps<1||x.probe_steps>32)return bad("probe steps 1..32");
 if(x.probe_budget_ms<10||x.probe_budget_ms>2000)return bad("probe budget 10..2000ms");
 if(x.channel_budget<0||x.channel_budget>8192)return bad("channel budget 0..8192");
 if(x.gamma_x1000<200||x.gamma_x1000>3000)return bad("gamma 200..3000");
 if(x.swap_steps<0||x.swap_steps>8)return bad("swap steps 0..8");
 if(x.cell_window<0||x.cell_window>4096)return bad("cell window 0..4096");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.overlap_cap_pct<0||x.overlap_cap_pct>100)return bad("overlap cap pct 0..100");
 if(x.frame_ms<10||x.frame_ms>1000)return bad("frame-ms 10..1000");
 if(x.sample_pct<0||x.sample_pct>100)return bad("sample 0..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.uncovered_cap<0||x.uncovered_cap>64)return bad("uncovered cap 0..64");
 if((x.serpentine!=0&&x.serpentine!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_source!=0&&x.allow_source!=1))return bad("flag pix 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, virtual only)");
 return true;
}
PixMetrics pix_metrics_uncached(const Profile& x){
 PixMetrics m;
 // Real lumen::led2 probe on a labelled synthetic grid: fixtures as
 // pixels (mixed colour formats by scope), assigned in serpentine or
 // row-major order to the assigned-target share, content generators
 // + optional synthetic source raster sampled into VIRTUAL universe
 // buffers (in-memory only), editor swap/undo/redo + JSON round-trip,
 // pixel_patch plan/validate. No fixture/processor/ShowEngine/output.
 int want=clampi(x.fixtures,4,240);
 int checked=clampi((int)std::lround(want*clampi(x.sample_pct,0,100)/100.0),0,want);
 if(x.sample_pct>0&&checked==0)checked=1;
 int cols=clampi((int)std::lround(std::sqrt(want*1.8)),4,32);
 int rows=std::max(1,(want+cols-1)/cols);
 bool serp=x.serpentine!=0||x.policy=="serpentine";
 l2::PixelMapState st;st.width=cols;st.height=rows;st.serpentine=serp;
 st.cells.assign((size_t)cols*rows,"");
 const l2::ColorFormat mixed[4]={l2::ColorFormat::RGB,l2::ColorFormat::RGBW,
   l2::ColorFormat::GRB,l2::ColorFormat::RGBWAUV};
 int universe=1,address=1;
 for(int i=0;i<want;i++){
  l2::MapFixture f;f.id="pix-"+std::to_string(i);
  f.name="Pixel fixture "+std::to_string(i);
  f.format=x.scope=="grid"?l2::ColorFormat::RGB
          :x.scope=="content"?l2::ColorFormat::RGBW:mixed[i%4];
  int ch=f.channels();
  if(address+ch-1>512){universe++;address=1;}
  f.universe=universe;f.address=address;address+=ch;
  st.fixtures.push_back(f);}
 int assign_n=clampi((int)std::lround(checked*x.assigned_target_pct/100.0),0,checked);
 std::vector<int> order=l2::gridChainOrder(cols,rows,
   l2::GridOrderOptions{l2::GridStart::TopLeft,serp,false});
 for(int i=0;i<assign_n&&i<(int)order.size();i++)
  st.cells[(size_t)order[(size_t)i]]=st.fixtures[(size_t)i].id;
 st.params.brightness=0.9;st.params.gamma=x.gamma_x1000/1000.0;
 st.params.speed=1.0;st.params.scale=1.0;
 l2::PixelMapEditor ed(st);
 m.cells_total=cols*rows;m.cells_max=m.cells_total;
 m.assigned_cells=assign_n;m.empty_cells=m.cells_total-assign_n;
 m.fixtures_used=want;m.universes_seen=universe;
 m.serpentine_rows=serp?rows/2:0;
 for(int i=0;i<assign_n;i++)m.channels_generated+=st.fixtures[(size_t)i].channels();
 // Editor ops: swaps with undo/redo must restore the exact state.
 for(int s=0;s<clampi(x.swap_steps,0,8)&&assign_n>=2;s++){
  int a=order[0],b=order[(size_t)std::min(assign_n-1,s+1)];
  if(ed.swapCells(a%cols,a/cols,b%cols,b/cols)){
   m.swaps_done++;
   if(!ed.undo()||!(ed.state()==st))m.overlaps++;
   if(!ed.redo())m.overlaps++;
   if(!ed.undo())m.overlaps++;}}
 // JSON round-trip of the real editor state.
 {l2::PixelMapEditor back;
  if(!back.fromJson(ed.toJson())||!(back.state()==ed.state()))
   m.roundtrip_error_x1000=1000;}
 // Content generators cycled, frames sampled (virtual buffers only).
 const l2::Generator gens[7]={l2::Generator::Plasma,l2::Generator::Rainbow,
  l2::Generator::Gradient,l2::Generator::Checker,l2::Generator::Chase,
  l2::Generator::Bars,l2::Generator::Solid};
 int gen_n=clampi(x.genCount,1,7);
 unsigned long long hh=1469598103934665603ULL;
 auto mix=[&](unsigned long long v){hh^=v+1000;hh*=1099511628211ULL;};
 int sample_errors=0;
 for(int g=0;g<gen_n;g++){
  auto p=st.params;p.generator=gens[g%7];
  if(!ed.setParams(p))sample_errors++;
  for(int s=0;s<clampi(x.probe_steps,1,32);s++){
   auto r=ed.sample(s*(x.frame_ms/1000.0));
   m.frames_total++;m.sampled_fixtures+=(int)r.fixtures.size();
   if(!r.ok())sample_errors++;
   mix(r.checksum);mix((unsigned long long)r.activeChannels);}}
 // Synthetic source raster (labelled, no video input) nearest/bilinear.
 if(x.allow_source){
  std::vector<l2::Rgb> src;
  for(int yy=0;yy<9;yy++)for(int xx=0;xx<16;xx++)
   src.push_back(l2::Rgb{xx/15.0,yy/8.0,((xx+yy)%7)/6.0});
  auto mode=x.policy=="bilinear"?l2::SampleMode::Bilinear:l2::SampleMode::Nearest;
  auto r=ed.sampleSource(src,16,9,mode);
  m.source_maps=1;m.source_frames=1;
  if(!r.ok())sample_errors++;
  mix(r.checksum);}
 // Pixel patch plan over the assigned fixtures + independent validate.
 {std::vector<l2::PixelRunSpec> runs;
  l2::PixelRunSpec run;run.id="pix-run";run.name="Assigned pixels";
  run.pixelCount=assign_n;run.format=l2::ColorFormat::RGB;
  runs.push_back(run);
  auto plan=l2::planPixelPatch(runs);
  auto issues=l2::validatePixelSegments(plan.segments,runs);
  if(!plan.ok()||l2::hasErrors(issues))m.overlaps++;
  mix((unsigned long long)plan.totalChannels);}
 m.overlaps+=sample_errors;
 m.changed=m.channels_generated;
 m.uncovered_pct=want>0?clampi((int)std::lround(100.0*(want-checked)/want),0,100):100;
 m.assigned_pct=checked>0?clampi((int)std::lround(100.0*assign_n/checked),0,100):0;
 int empty_pct=m.cells_total>0?(int)std::lround(100.0*m.empty_cells/m.cells_total):100;
 int overlap_pct=assign_n>0?(int)std::lround(100.0*m.overlaps/std::max(1,assign_n)):0;
 m.source_pct=m.frames_total>0?(int)std::lround(100.0*m.source_frames/std::max(1,m.frames_total)):0;
 mix((unsigned long long)m.assigned_cells);mix((unsigned long long)m.channels_generated);
 mix((unsigned long long)m.uncovered_pct);mix((unsigned long long)want);
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",hh);m.checksum=buf;
 bool window_ok=x.cell_window==0||m.cells_max<=x.cell_window;
 bool universe_ok=x.universes>0&&universe<=x.universes;
 m.pix_ok=m.channels_generated>0&&m.overlaps==0&&checked>0&&window_ok&&
   m.roundtrip_error_x1000==0;
 m.eff_assigned_pct=m.assigned_pct;m.eff_assigned_target_pct=x.assigned_target_pct;
 m.eff_universes=universe;m.eff_empty_tolerance_pct=x.empty_tolerance_pct;
 m.policy_name=x.policy;m.scope_kind=x.scope;
 double cost=m.frames_total*0.01+want*0.02;
 m.eff_headroom_pct=x.probe_budget_ms>0?clampi((int)std::lround(
   100.0*(x.probe_budget_ms-cost)/x.probe_budget_ms),-100,100):0;
 m.within_budget=m.pix_ok&&m.uncovered_pct<=x.uncovered_cap&&
  m.assigned_pct>=x.assigned_target_pct&&cost<=x.probe_budget_ms&&
  (x.channel_budget==0||m.channels_generated<=x.channel_budget)&&
  empty_pct<=x.empty_tolerance_pct&&overlap_pct<=x.overlap_cap_pct&&universe_ok;
 std::vector<std::string> codes;
 if(m.channels_generated>x.channel_budget&&x.channel_budget>0)codes.push_back("channel-over-budget");
 if(x.channel_budget==0&&m.channels_generated>0)codes.push_back("channel-budget-zero");
 if(m.uncovered_pct>x.uncovered_cap)codes.push_back("uncovered-over-cap");
 if(overlap_pct>x.overlap_cap_pct)codes.push_back("overlap-pct-over-cap");
 if(empty_pct>x.empty_tolerance_pct)codes.push_back("empty-over-tolerance");
 if(m.assigned_pct<x.assigned_target_pct)codes.push_back("assigned-below-target");
 if(m.source_maps>0&&!x.allow_source)codes.push_back("source-not-allowed");
 if(x.universes==0)codes.push_back("no-universe-cap");
 if(!universe_ok)codes.push_back("universes-over-cap");
 if(x.policy=="source"&&m.source_maps==0)codes.push_back("source-not-observed");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.pix_ok)codes.push_back("pix-incomplete");
 if(!window_ok)codes.push_back("cell-window-over");
 if(x.policy=="serpentine"&&m.serpentine_rows==0)codes.push_back("serpentine-not-observed");
 if(x.swap_steps>0&&m.swaps_done==0)codes.push_back("swap-not-observed");
 if(m.uncovered_pct>0)codes.push_back("uncovered-present");
 if(m.roundtrip_error_x1000>5)codes.push_back("roundtrip-error-high");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}
PixMetrics pix_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,PixMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 PixMetrics m=pix_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=pix_metrics(x);
 s.assigned_pct=m.assigned_pct;
 s.channels_generated=m.channels_generated;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&(m.source_maps==0||x.allow_source==1);
 int w=0;
 if(x.genCount>x.cell_window&&x.cell_window>0)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.assigned_pct<x.assigned_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.uncovered_pct>x.uncovered_cap)w++;
 if(x.universes<1)w++;
 if(x.channel_budget==0)w++;
 if(x.frame_ms<=10)w++;
 if(x.cell_window==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.probe_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.assigned_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.uncovered_pct<=x.uncovered_cap&&m.within_budget&&m.assigned_pct>=x.assigned_target_pct&&x.universes>=1&&
   (m.source_maps==0||x.allow_source==1);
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
 // mapping policy keywords; physical output is never inferred
 if(has(t,"serpentina")||has(t,"serpentine")||has(t,"boustrophedon")){p.policy="serpentine";p.serpentine=1;signals++;}
 else if(has(t,"bilineare")||has(t,"bilinear")){p.policy="bilinear";signals++;}
 else if(has(t,"sorgente")||has(t,"source")||has(t,"video")){p.policy="source";p.allow_source=1;signals++;}
 else if(has(t,"nearest")||has(t,"vicino")||has(t,"pixel")){p.policy="nearest";signals++;}
 if(has(t,"plasma")||has(t,"arcobaleno")||has(t,"rainbow")||has(t,"contenuto")||has(t,"content")){p.scope="content";p.genCount=5;signals++;}
 else if(has(t,"completo")||has(t,"full")||has(t,"intero")){p.scope="full";signals++;}
 else if(has(t,"griglia")||has(t,"grid")||has(t,"matrice")){p.scope="grid";signals++;}
 else if(has(t,"patch")||has(t,"universi")){p.scope="patch";signals++;}
 if(has(t,"accendi")||has(t,"output fisico")||has(t,"physical output")||
    has(t,"dmx out")||has(t,"invia dmx")||has(t,"send dmx")||
    has(t,"accendi i led")||has(t,"light the leds")){
  p.policy="nearest";p.allow_source=0;
  p.note="output non inferito: TX OFF, pixel mapping solo virtuale";signals++;}
 if(has(t,"senza sorgente")||has(t,"no source")||has(t,"niente sorgente")){
  p.allow_source=0;signals++;}
 if(has(t,"automatico")||has(t,"automatic")||has(t,"auto-assign")){
  p.serpentine=1;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.assigned_target_pct=95;p.overlap_cap_pct=5;p.gamma_x1000=2200;signals++;}
 if(has(t,"tour")||has(t,"multi-operatore")||has(t,"multi operator")){
  p.fixtures=120;p.universes=4;p.channel_budget=2048;signals++;}
 double v=0;
 if(num_near(t,{"fixture","pixel","fixtures"},v)&&v>=4&&v<=240){p.fixtures=(int)v;signals++;}
 if(num_near(t,{"universi","universes"},v)&&v>=0&&v<=16){p.universes=(int)v;signals++;}
 if(num_near(t,{"generatori","generators"},v)&&v>=1&&v<=7){p.genCount=(int)v;signals++;}
 if(num_near(t,{"gamma"},v)&&v>=200&&v<=3000){p.gamma_x1000=(int)v;signals++;}
 if(num_near(t,{"passi","steps"},v)&&v>=1&&v<=32){p.probe_steps=(int)v;signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="pix-"+slug(p.purpose+"-"+p.policy+"-"+p.scope);
 p.name=p.purpose+" "+p.policy+" "+p.scope+" pixel map";
 p.tags={p.purpose,p.policy,p.scope};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto tour serpentina completo plasma, chiedimi prima","concert"));
 profiles_.back().id="pix-concert-serpentine";profiles_.back().name="Concert Serpentine Plasma";profiles_.back().favorite=true;
 add(generate("DJ club arcobaleno bilineare contenuto","club"));
 profiles_.back().id="pix-club-bilinear";profiles_.back().name="Club Bilinear Rainbow";
 add(generate("spettacolo teatrale griglia pixel preciso accurato","theatre"));
 profiles_.back().id="pix-theatre-grid";profiles_.back().name="Theatre Pixel Grid";profiles_.back().locked=true;
 add(generate("broadcast studio sorgente video patch automatico","broadcast"));
 profiles_.back().id="pix-broadcast-source";profiles_.back().name="Broadcast Source Patch";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert Serpentine";templates_.back().locked=false;
 log("init 4 profili pix generati da descrizione");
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
  else if(op=="fixtures")c.fixtures=clampi(c.fixtures+num,4,240);
  else if(op=="assigned-target")c.assigned_target_pct=clampi(c.assigned_target_pct+num,30,100);
  else if(op=="empty-tolerance")c.empty_tolerance_pct=clampi(c.empty_tolerance_pct+num,0,80);
  else if(op=="gen-count")c.genCount=clampi(c.genCount+num,1,7);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="universes")c.universes=clampi(c.universes+num,0,16);
  else if(op=="probe-steps")c.probe_steps=clampi(c.probe_steps+num,1,32);
  else if(op=="probe-budget")c.probe_budget_ms=clampi(c.probe_budget_ms+num,10,2000);
  else if(op=="channel-budget")c.channel_budget=clampi(c.channel_budget+num,0,8192);
  else if(op=="gamma")c.gamma_x1000=clampi(c.gamma_x1000+num,200,3000);
  else if(op=="swap-steps")c.swap_steps=clampi(c.swap_steps+num,0,8);
  else if(op=="cell-window")c.cell_window=clampi(c.cell_window+num,0,4096);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="overlap-cap-pct")c.overlap_cap_pct=clampi(c.overlap_cap_pct+num,0,100);
  else if(op=="frame-ms")c.frame_ms=clampi(c.frame_ms+num,10,1000);
  else if(op=="sample")c.sample_pct=clampi(c.sample_pct+num,0,100);
  else if(op=="uncovered-cap")c.uncovered_cap=clampi(c.uncovered_cap+num,0,64);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="policy")c.policy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="serpentine")c.serpentine=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-source")c.allow_source=num?1:0;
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
 for(auto&p:o)keys.push_back(sort_idx==1?p.fixtures:sort_idx==2?p.assigned_target_pct:
  sort_idx==3?p.probe_steps:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.swap_steps:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo pix");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.purpose+"/"+p.policy+"/"+p.scope]++;
  auto m=pix_metrics(p);
  if(p.genCount>p.cell_window&&p.cell_window>0)o.push_back(p.id+": pagine oltre control window");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.assigned_pct<p.assigned_target_pct)o.push_back(p.id+": assigned sotto assigned-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom probe sotto il minimo");
  if(m.uncovered_pct>p.uncovered_cap)o.push_back(p.id+": scoperto oltre cap");
  if(p.universes==0)o.push_back(p.id+": nessun banco dichiarato");
  if(p.channel_budget==0&&m.channels_generated>0)o.push_back(p.id+": source budget zero con decimazione nel probe");
  if(m.empty_cells>0)o.push_back(p.id+": controlli fuori scope non mappati nel probe");
  if(p.frame_ms<=10)o.push_back(p.id+": frame-ms al minimo (frame rate alto)");
  if(p.cell_window==0)o.push_back(p.id+": control window zero");
  if(p.description.empty())o.push_back(p.id+": descrizione superficie assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.probe_budget_ms>100)o.push_back(p.id+": probe budget oltre 100ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo purpose/policy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,purpose,policy,scope,fixtures,assigned_target,empty_tolerance,genCount,confidence_floor,universes,probe_steps,probe_budget_ms,channel_budget,gamma_x1000,swap_steps,cell_window,confidence,assigned,channels_generated,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.policy<<","<<p.scope<<","<<p.fixtures<<","<<p.assigned_target_pct<<","<<p.empty_tolerance_pct<<","<<p.genCount<<","<<p.confidence_floor_pct<<","<<p.universes<<","<<p.probe_steps<<","<<p.probe_budget_ms<<","<<p.channel_budget<<","<<p.gamma_x1000<<","<<p.swap_steps<<","<<p.cell_window<<","<<p.confidence_pct<<","<<s.assigned_pct<<","<<s.channels_generated<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Control-pixelmap mapping (S19.02, synthetic layouts, TX OFF)\n\n| id | name | purpose | policy | valid | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.policy<<" | "<<s.assigned_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili pix: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.policy<<"/"<<p.scope<<" ] fixtures "<<p.fixtures<<" assignedTarget "<<p.assigned_target_pct<<"% probeSteps "<<p.probe_steps<<" assigned "<<s.assigned_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.policy<<"|"<<p.scope
  <<"|"<<p.fixtures<<"|"<<p.assigned_target_pct<<"|"<<p.empty_tolerance_pct<<"|"<<p.genCount<<"|"<<p.confidence_floor_pct
  <<"|"<<p.universes<<"|"<<p.probe_steps<<"|"<<p.probe_budget_ms<<"|"<<p.channel_budget<<"|"<<p.gamma_x1000
  <<"|"<<p.swap_steps<<"|"<<p.cell_window<<"|"<<p.confidence_pct<<"|"<<p.overlap_cap_pct<<"|"<<p.frame_ms
  <<"|"<<p.sample_pct<<"|"<<p.min_headroom_pct<<"|"<<p.uncovered_cap<<"|"<<p.serpentine
  <<"|"<<p.confirm_required<<"|"<<p.allow_source<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.policy=t[4];p.scope=t[5];
  p.fixtures=std::stoi(t[6]);p.assigned_target_pct=std::stoi(t[7]);p.empty_tolerance_pct=std::stoi(t[8]);
  p.genCount=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.universes=std::stoi(t[11]);
  if(v1){p.probe_steps=8;p.probe_budget_ms=16;p.channel_budget=1024;p.gamma_x1000=1000;
   p.swap_steps=1;p.cell_window=512;p.confidence_pct=80;p.overlap_cap_pct=10;p.frame_ms=40;
   p.sample_pct=100;p.min_headroom_pct=10;p.uncovered_cap=16;p.serpentine=1;
   p.confirm_required=1;p.allow_source=1;p.output_enabled=0;}
  else{p.probe_steps=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);
   p.channel_budget=std::stoi(t[14]);p.gamma_x1000=std::stoi(t[15]);
   p.swap_steps=std::stoi(t[16]);p.cell_window=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.overlap_cap_pct=std::stoi(t[19]);
   p.frame_ms=std::stoi(t[20]);p.sample_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.uncovered_cap=std::stoi(t[23]);
   p.serpentine=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_source=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-PIXDEPTH-2\ntxOff=1\nintentOnly=1\npixOnly=1\nsimOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-PIXDEPTH-2"&&lines[0]!="LUMEN-PIXDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-PIXDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("pixOnly=",0)==0||l.rfind("simOnly=",0)==0)continue;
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
 std::ostringstream o;o<<"pixdepth: "<<profiles_.size()<<" profili pix (probe led2 pixel_map+pixel_patch, nessun device), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.purpose<<"/"<<p.policy<<" assignedTarget "<<p.assigned_target_pct
  <<"% universes "<<p.universes<<" assigned "<<s.assigned_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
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
  g.scope=g.scope=="patch"?"full":"patch";
  g.assigned_target_pct=clampi(g.assigned_target_pct+10,30,100);
  g.id="pix-"+slug(g.purpose+"-"+g.policy+"-tight");base=g.id;}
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
 auto s=stats(p.profile);auto m=pix_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima pix "<<p.profile.name<<" ["<<p.profile.purpose<<"/"<<p.profile.policy<<"/"<<p.profile.scope
  <<"] probeSteps "<<p.profile.probe_steps<<" fixtures "<<p.profile.fixtures
  <<" assigned "<<m.assigned_pct<<"% channelsGenerated "<<m.channels_generated
  <<" assignedCells "<<m.assigned_cells<<" uncovered_pct "<<m.uncovered_pct
  <<" fixturesUsed "<<m.fixtures_used<<" headroom "<<m.eff_headroom_pct
  <<"% swapsDone "<<m.swaps_done<<" policy "<<m.policy_name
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
  "; probe led2 pixel_map+pixel_patch su layout sintetici etichettati, serpentine/source modello, confirm richiesto, output OFF; apply scrive solo nel registry, channel nel monitor (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=pix_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.uncovered_pct>p->uncovered_cap){if(err)*err="stage rifiutato: scoperto oltre cap";return false;}
 if(m.source_maps>0&&!p->allow_source){if(err)*err="stage rifiutato: sorgente non consentita";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/pix/assigned-target";return false;}
 if(m.assigned_pct<p->assigned_target_pct){if(err)*err="stage rifiutato: assigned sotto assigned-target";return false;}
 if(p->universes<1){if(err)*err="stage rifiutato: nessun universo dichiarato";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:pix:"+p->id+":scope"+p->scope+":txOff";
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
   "\",\"fixtures\":%d,\"assignedTargetPct\":%d,\"emptyTolerancePct\":%d,\"genCount\":%d,"
   "\"confidenceFloorPct\":%d,\"universes\":%d,\"probeSteps\":%d,\"probeBudgetMs\":%d,"
   "\"channelBudget\":%d,\"gammaX1000\":%d,\"swapSteps\":%d,\"cellWindow\":%d,"
   "\"confidencePct\":%d,\"overlapCapPct\":%d,\"frameMs\":%d,\"samplePct\":%d,"
   "\"minHeadroomPct\":%d,\"uncoveredCap\":%d,\"serpentine\":%d,\"confirmRequired\":%d,"
   "\"allowSource\":%d,\"assignedPct\":%d,\"channelsGenerated\":%d,\"violations\":%d,",
   p.fixtures,p.assigned_target_pct,p.empty_tolerance_pct,p.genCount,
   p.confidence_floor_pct,p.universes,p.probe_steps,p.probe_budget_ms,
   p.channel_budget,p.gamma_x1000,p.swap_steps,p.cell_window,
   p.confidence_pct,p.overlap_cap_pct,p.frame_ms,p.sample_pct,
   p.min_headroom_pct,p.uncovered_cap,p.serpentine,p.confirm_required,
   p.allow_source,s.assigned_pct,s.channels_generated,s.violations);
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
} // namespace lumen::pixdepth

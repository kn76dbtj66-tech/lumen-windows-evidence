#include "lumen/unidepth/unidepth.hpp"
#include "lumen/core/dmx_engine.hpp"
#include "lumen/core3/merge_engine.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::unidepth {
namespace {
namespace c3 = lumen::core3;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"uni":o;}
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
 int v[]={x.probe_frames,x.parity_target_pct,x.changed_tolerance_pct,x.universes_count,
  x.confidence_floor_pct,x.frame_interval_ms,x.ltp_share_x10,x.probe_budget_ms,
  x.channels_budget,x.dirty_threshold,x.htp_share_x10,x.master_pct,
  x.confidence_pct,x.mismatch_cap_pct,x.redundant_share_x10,x.sample_pct,
  x.min_headroom_pct,x.skipped_cap,x.dirty_guard,x.confirm_required,
  x.allow_blackout,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace

bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.mode,{"merge","htp","ltp","priority","master","blackout","dirty","custom"}))return bad("mode non valido");
 if(!in_list(x.strategy,{"htp","ltp","mixed","manual"}))return bad("strategy non valida (htp|ltp|mixed|manual)");
 if(!in_list(x.scope,{"full","universes","layers","channels"}))return bad("scope non valido (full|universes|layers|channels)");
 if(x.probe_frames<16||x.probe_frames>512)return bad("probe-frames 16..512");
 if(x.parity_target_pct<10||x.parity_target_pct>100)return bad("parity-target 10..100");
 if(x.changed_tolerance_pct<0||x.changed_tolerance_pct>100)return bad("changed tolerance 0..100");
 if(x.universes_count<1||x.universes_count>32)return bad("universes 1..32");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.frame_interval_ms<0||x.frame_interval_ms>2000)return bad("frame interval 0..2000ms");
 if(x.ltp_share_x10<0||x.ltp_share_x10>40)return bad("ltp share 0..40 x10 %");
 if(x.probe_budget_ms<10||x.probe_budget_ms>2000)return bad("probe budget 10..2000ms");
 if(x.channels_budget<0||x.channels_budget>8192)return bad("channels budget 0..8192");
 if(x.dirty_threshold<0||x.dirty_threshold>512)return bad("dirty-threshold 0..512");
 if(x.htp_share_x10<0||x.htp_share_x10>40)return bad("htp share 0..40 x10 %");
 if(x.master_pct<0||x.master_pct>100)return bad("master 0..100 %");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.mismatch_cap_pct<0||x.mismatch_cap_pct>100)return bad("mismatch cap pct 0..100");
 if(x.redundant_share_x10<0||x.redundant_share_x10>100)return bad("redundant share 0..100 (x10 %)");
 if(x.sample_pct<0||x.sample_pct>100)return bad("sample 0..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.skipped_cap<0||x.skipped_cap>64)return bad("skipped cap 0..64");
 if((x.dirty_guard!=0&&x.dirty_guard!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_blackout!=0&&x.allow_blackout!=1))return bad("flag universe 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, virtual only)");
 return true;
}
UniMetrics uni_metrics_uncached(const Profile& x){
 UniMetrics m;
 // Real core3 FastMergeEngine vs real core DmxEngine parity probe
 // on a SYNTHETIC deterministic write stream. Virtual frames only:
 // no adapter/network/DMX output, profile never applied live.
 int want=clampi(x.probe_frames,16,512);
 int sampled=clampi((int)std::lround(want*clampi(x.sample_pct,0,100)/100.0),0,want);
 if(x.sample_pct>0&&sampled==0)sampled=1;
 int universes=clampi(x.universes_count,1,32);
 int errors=0,checks=0;
 c3::FastMergeEngine fast; lumen::core::DmxEngine ref;
 for(int u=1;u<=universes;u++){if(fast.addUniverse(u))checks++;else errors++;
  if(ref.addUniverse(u))checks++;else errors++;}
 const char* names[4]={"base","playback","programmer","highlight"};
 int prio[4]={0,10,20,30}; int lid[4]={-1,-1,-1,-1};
 for(int i=0;i<4;i++){lid[i]=fast.addLayer(names[i],prio[i]);
  if(lid[i]>=0&&ref.addLayer(names[i],prio[i]))checks++;else errors++;}
 fast.setFullMergeThreshold(x.dirty_guard?clampi(x.dirty_threshold,0,512):0);
 double gm=clampi(x.master_pct,0,100)/100.0;
 fast.setGrandMaster(gm);ref.setGrandMaster(gm);
 auto mode_for=[&](int layer,int frame)->int{ // 0=HTP 1=LTP
  if(x.mode=="htp"||x.strategy=="htp")return 0;
  if(x.mode=="ltp"||x.strategy=="ltp")return 1;
  if(x.strategy=="manual")return layer>=2?1:0;
  int ltp_pct=clampi(x.ltp_share_x10,0,40); // x10 % -> 0..4 => scale x25
  return ((frame*7+layer*13)%100)<ltp_pct*25/10?1:(layer%2);};
 unsigned rng=2166136261u^(unsigned)(universes*131+sampled*17+x.dirty_threshold);
 auto rnd=[&](){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return rng;};
 long long cells=0,parity_cells=0,mismatches=0;
 int writes=0,ltp_writes=0,blackout_frames=0,parity_frames=0;
 int per_frame=x.scope=="channels"?16:x.scope=="universes"?32:x.scope=="layers"?48:64;
 if(x.mode=="dirty")per_frame=std::min(per_frame,12);
 lumen::core::FrameSnapshot snap;
 struct W{int layer,u,ch,val,mode;}; W last{0,1,1,0,0}; bool have_last=false;
 for(int f=0;f<sampled;f++){
  bool bo=x.allow_blackout&&x.mode=="blackout"&&(f%8==7);
  if(bo)blackout_frames++;
  fast.setBlackout(bo);ref.setBlackout(bo);
  if(x.mode=="priority"&&f==sampled/2){ // mid-probe priority swap
   fast.setLayerPriority(lid[1],25);ref.setLayerPriority(names[1],25);checks++;}
  if(x.mode=="master"&&f==sampled/2){double g2=gm*0.5;
   fast.setGrandMaster(g2);ref.setGrandMaster(g2);checks++;}
  for(int i=0;i<per_frame;i++){
   bool redundant=have_last&&x.redundant_share_x10>0&&
     (int)(rnd()%1000)<x.redundant_share_x10;
   W w=redundant?last:W{(int)(rnd()%4),1+(int)(rnd()%(unsigned)universes),
     1+(int)(rnd()%512),(int)(rnd()%256),0};
   w.mode=mode_for(w.layer,f);
   bool okf=fast.set(lid[w.layer],w.u,w.ch,(std::uint8_t)w.val,
     w.mode?c3::MergeMode::Ltp:c3::MergeMode::Htp);
   bool okr=ref.setChannel(names[w.layer],w.u,w.ch,(std::uint8_t)w.val,
     w.mode?lumen::core::MergeMode::Ltp:lumen::core::MergeMode::Htp);
   if(okf&&okr){writes++;if(w.mode)ltp_writes++;}else errors++;
   last=w;have_last=true;}
  if(f%16==15){ // 16-bit attribute + release, both engines
   int u=1+(f/16)%universes; unsigned v=(unsigned)((f*4099)%65536);
   bool a=fast.setAttribute(lid[2],u,100,16,v);
   bool b=ref.setAttribute(names[2],u,100,16,v);
   bool c=fast.release(lid[0],u,7);
   bool d=ref.releaseChannel(names[0],u,7);
   if(a&&b&&c&&d)checks+=4;else errors++;}
  fast.merge();
  if(!(f%32==31||f==sampled-1))continue; // full parity every 32nd + last frame
  parity_frames++;
  ref.snapshotInto(snap);
  for(int u=1;u<=universes;u++){
   auto eff=fast.effectiveFrame(u);
   auto it=snap.universes.find(u);
   if((int)eff.size()!=512||it==snap.universes.end()){errors++;continue;}
   for(int ch=0;ch<512;ch++){cells++;
    if(eff[ch]==it->second[ch])parity_cells++;else mismatches++;}}
 }
 auto st=fast.stats();
 m.engine_checks=checks;m.probe_errors=errors;
 m.sampled_frames=sampled;m.frames_checked=parity_frames;m.frames_checked2=parity_frames;
 m.frames_seen=sampled;m.universes_seen=universes;
 m.parity_pct=cells>0?(int)std::lround(100.0*(double)parity_cells/(double)cells):0;
 m.parity_pct2=m.parity_pct;
 m.parity_count=(int)std::min<long long>(parity_cells,2000000000LL);
 m.mismatch_count=(int)std::min<long long>(mismatches,2000000000LL);
 m.frames_generated=sampled;
 m.channels_used=(int)std::min<unsigned long long>(st.channelsMerged,2000000000ULL);
 m.channels_total=(int)std::min<long long>(cells,2000000000LL);
 m.changed_channels=(int)std::min<unsigned long long>(st.channelsChanged,2000000000ULL);
 m.redundant_writes=(int)std::min<unsigned long long>(st.redundantWrites,2000000000ULL);
 m.ltp_writes=ltp_writes;
 m.full_merges=(int)std::min<unsigned long long>(st.fullUniverseMerges,2000000000ULL);
 m.incremental_merges=(int)std::min<unsigned long long>(st.incrementalUniverseMerges,2000000000ULL);
 m.skipped_universes=(int)std::min<unsigned long long>(st.skippedUniverses,2000000000ULL);
 m.blackout_frames=blackout_frames;
 long long slots=(long long)sampled*universes;
 m.skipped_pct=slots>0?(int)std::lround(100.0*(double)st.skippedUniverses/(double)slots):0;
 m.eff_parity_target_pct=x.parity_target_pct;m.eff_universes=universes;
 m.eff_changed_tolerance_pct=x.changed_tolerance_pct;
 m.eff_parity_pct=m.parity_pct;
 double merged_per_frame=sampled>0?(double)st.channelsMerged/sampled:0;
 m.eff_headroom_pct=x.channels_budget>0?clampi((int)std::lround(
   100.0-100.0*merged_per_frame/x.channels_budget),0,100):0;
 m.output_granted=0;m.eval_total=sampled;m.eval_checks=checks;
 bool guard_ok=!x.dirty_guard||fast.fullMergeThreshold()==clampi(x.dirty_threshold,0,512);
 m.uni_ok2=errors==0&&sampled>0&&writes>0&&guard_ok&&mismatches==0;
 long long frame_cells=(long long)sampled*universes*512;
 int changed_pct=frame_cells>0?(int)std::lround(100.0*(double)st.channelsChanged/(double)frame_cells):0;
 int mismatch_pct=cells>0?(int)std::lround(100.0*(double)mismatches/(double)cells):100;
 m.within_budget=m.parity_pct>=x.parity_target_pct&&
   changed_pct<=x.changed_tolerance_pct&&mismatch_pct<=x.mismatch_cap_pct&&
   (x.channels_budget==0||merged_per_frame<=x.channels_budget);
 m.strategy_name=x.strategy;m.scope_kind=x.scope;
 unsigned long long hh=1469598103934665603ULL;
 auto mix=[&](unsigned long long v){hh^=v;hh*=1099511628211ULL;};
 mix((unsigned long long)m.parity_pct);mix((unsigned long long)parity_cells);
 mix((unsigned long long)st.channelsMerged);mix((unsigned long long)st.channelsChanged);
 mix((unsigned long long)mismatches);mix((unsigned long long)writes);
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",hh);m.checksum=buf;
 std::vector<std::string> codes;
 if(m.parity_pct<x.parity_target_pct)codes.push_back("parity-below-target");
 if(mismatches>0)codes.push_back("mismatch-present");
 if(changed_pct>x.changed_tolerance_pct)codes.push_back("changed-over-tolerance");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-low");
 if(m.skipped_pct>x.skipped_cap)codes.push_back("skipped-over-cap");
 if(x.channels_budget==0)codes.push_back("channels-budget-zero");
 if(x.master_pct==0)codes.push_back("master-dark");
 if(!x.allow_blackout&&x.mode=="blackout")codes.push_back("blackout-disabled");
 if(!m.uni_ok2)codes.push_back("engine-incomplete");
 if(m.engine_checks==0)codes.push_back("engine-not-observed");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}
UniMetrics uni_metrics(const Profile& x){
 static std::unordered_map<unsigned long long,UniMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 UniMetrics m=uni_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=uni_metrics(x);
 s.parity_pct=m.parity_pct;
 s.frames_generated=m.frames_generated;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.uni_ok=s.valid&&x.output_enabled==0&&m.output_granted==0;
 int w=0;
 if(x.dirty_guard&&x.frame_interval_ms<1)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.parity_pct<x.parity_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.skipped_pct>x.skipped_cap)w++;
 if(x.channels_budget==0)w++;
 if(x.redundant_share_x10>50)w++;
 if(x.master_pct==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.probe_budget_ms>100)w++;
 if(x.htp_share_x10>20)w++;
 if(x.dirty_threshold>256)w++;
 s.warnings=w;
 s.score=clampi((m.parity_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.uni_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.skipped_pct<=x.skipped_cap&&m.within_budget&&
   m.parity_pct>=x.parity_target_pct&&
   x.master_pct>0&&(!x.dirty_guard||x.frame_interval_ms>0);
 s.state=!s.valid?"blocked":s.stageable&&w<=2?"ready":"review";
 return s;
}
Stats stats(const Profile& x){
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
 p.mode=in_list(mode,{"merge","htp","ltp","priority","master","blackout","dirty","custom"})?std::string(mode):"custom";
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"merge","merge"},{"fusione","merge"},
   {"blackout","blackout"},{"buio","blackout"},
   {"priorita","priority"},{"priority","priority"},
   {"grand master","master"},{"master","master"},
   {"dirty","dirty"},{"incrementale","dirty"},{"incremental","dirty"},
   {"htp","htp"},{"ltp","ltp"},{"universi","merge"},{"universes","merge"}})
  if(has(t,k.first)){p.mode=k.second;signals++;break;}
 if(has(t,"htp")&&has(t,"ltp")){p.strategy="mixed";signals++;}
 else if(has(t,"manuale")||has(t,"manual")){p.strategy="manual";signals++;}
 else if(has(t,"ltp")||has(t,"ultimo scrittore")||has(t,"last writer")){p.strategy="ltp";signals++;}
 else if(has(t,"htp")||has(t,"massimo")||has(t,"highest")){p.strategy="htp";signals++;}
 if(has(t,"completo")||has(t,"full")){p.scope="full";signals++;}
 else if(has(t,"canali")||has(t,"channels")){p.scope="channels";signals++;}
 else if(has(t,"livelli")||has(t,"layers")){p.scope="layers";signals++;}
 else if(has(t,"universi")||has(t,"universes")){p.scope="universes";signals++;}
 if(p.mode=="dirty"){p.dirty_guard=1;p.dirty_threshold=64;signals++;}
 else if(p.mode=="blackout"){p.allow_blackout=1;signals++;}
 else if(p.mode=="master"){p.master_pct=80;signals++;}
 else if(p.mode=="priority"){p.universes_count=16;signals++;}
 if(has(t,"accendi")||has(t,"output fisico")||has(t,"physical output")||
    has(t,"dmx out")||has(t,"invia dmx")||has(t,"send dmx")||
    has(t,"trasmetti")||has(t,"transmit")||has(t,"laser")||
    has(t,"rdm")||has(t,"bypass")){
  p.confirm_required=1;
  p.note="output non inferito: TX OFF, solo intent validati";signals++;}
 if(has(t,"senza blackout")||has(t,"no blackout")||has(t,"blackout off")){
  p.allow_blackout=0;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.parity_target_pct=std::max(p.parity_target_pct,99);
  p.redundant_share_x10=2;signals++;}
 if(has(t,"tour")||has(t,"festival")||has(t,"lungo")||has(t,"grande")){
  p.probe_frames=192;p.universes_count=std::max(p.universes_count,16);signals++;}
 if(has(t,"intimo")||has(t,"calmo")||has(t,"piccolo")||has(t,"small")){
  p.probe_frames=48;p.universes_count=std::min(p.universes_count,4);signals++;}
 double v=0;
 if(num_near(t,{"frame","probe"},v)&&v>=16&&v<=512){p.probe_frames=(int)v;signals++;}
 if(num_near(t,{"universi","universes"},v)&&v>=1&&v<=32){p.universes_count=(int)v;signals++;}
 if(num_near(t,{"soglia","threshold"},v)&&v>=0&&v<=512){p.dirty_threshold=(int)v;signals++;}
 if(num_near(t,{"master"},v)&&v>=0&&v<=100){p.master_pct=(int)v;signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="uni-"+slug(p.mode+"-"+p.strategy+"-"+p.scope);
 p.name=p.mode+" "+p.strategy+" "+p.scope+" universe engine";
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("merge htp ltp completo chiedimi conferma preciso","merge"));
 profiles_.back().id="uni-merge-full";profiles_.back().name="Merge Mixed Universe";profiles_.back().favorite=true;
 add(generate("dirty incrementale completo universi","dirty"));
 profiles_.back().id="uni-dirty-incr";profiles_.back().name="Dirty Incremental Universe";profiles_.back().locked=true;
 add(generate("priorita festival tour completo","priority"));
 profiles_.back().id="uni-priority-fest";profiles_.back().name="Priority Festival Universe";
 add(generate("blackout master conferma","blackout"));
 profiles_.back().id="uni-blackout-master";profiles_.back().name="Blackout Master Universe";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-uni";templates_.back().name="Template Universe";templates_.back().locked=false;
 log("init 4 profili universe engine generati da descrizione");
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
  else if(op=="probe-frames")c.probe_frames=clampi(c.probe_frames+num,16,512);
  else if(op=="parity-target")c.parity_target_pct=clampi(c.parity_target_pct+num,10,100);
  else if(op=="changed-tolerance")c.changed_tolerance_pct=clampi(c.changed_tolerance_pct+num,0,100);
  else if(op=="universes")c.universes_count=clampi(c.universes_count+num,1,32);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="frame-interval")c.frame_interval_ms=clampi(c.frame_interval_ms+num,0,2000);
  else if(op=="ltp-share")c.ltp_share_x10=clampi(c.ltp_share_x10+num,0,40);
  else if(op=="probe-budget")c.probe_budget_ms=clampi(c.probe_budget_ms+num,10,2000);
  else if(op=="channels-budget")c.channels_budget=clampi(c.channels_budget+num,0,8192);
  else if(op=="dirty-threshold")c.dirty_threshold=clampi(c.dirty_threshold+num,0,512);
  else if(op=="htp-share")c.htp_share_x10=clampi(c.htp_share_x10+num,0,40);
  else if(op=="master-pct")c.master_pct=clampi(c.master_pct+num,0,100);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="mismatch-cap-pct")c.mismatch_cap_pct=clampi(c.mismatch_cap_pct+num,0,100);
  else if(op=="redundant-share")c.redundant_share_x10=clampi(c.redundant_share_x10+num,0,100);
  else if(op=="sample")c.sample_pct=clampi(c.sample_pct+num,0,100);
  else if(op=="skipped-cap")c.skipped_cap=clampi(c.skipped_cap+num,0,64);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="mode")c.mode=std::string(arg);
  else if(op=="strategy")c.strategy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="dirty-guard")c.dirty_guard=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-blackout")c.allow_blackout=num?1:0;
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
 for(auto&p:o)keys.push_back(sort_idx==1?p.probe_frames:sort_idx==2?p.parity_target_pct:
  sort_idx==3?p.ltp_share_x10:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.htp_share_x10:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo universe engine");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.mode+"/"+p.strategy+"/"+p.scope]++;
  auto m=uni_metrics(p);
  if(p.dirty_guard&&p.frame_interval_ms==0)o.push_back(p.id+": frame interval assente");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.parity_pct<p.parity_target_pct)o.push_back(p.id+": parity sotto parity-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom probe sotto il minimo");
  if(m.skipped_pct>p.skipped_cap)o.push_back(p.id+": skipped oltre cap");
  if(p.channels_budget==0&&m.frames_generated>0)o.push_back(p.id+": channels budget zero con frame nel probe");
  if(m.mismatch_count>0)o.push_back(p.id+": mismatch parity nel probe");
  if(p.redundant_share_x10>50)o.push_back(p.id+": redundant-write oltre 5%");
  if(p.master_pct==0)o.push_back(p.id+": grand master a zero (buio virtuale)");
  if(p.htp_share_x10>20)o.push_back(p.id+": share HTP alta");
  if(p.dirty_threshold>256)o.push_back(p.id+": dirty threshold alta (full merge frequente)");
  if(!p.allow_blackout&&p.mode=="blackout")o.push_back(p.id+": blackout disabilitato");
  if(m.ltp_writes==0&&p.strategy!="htp")o.push_back(p.id+": nessuna scrittura LTP nel probe");
  if(p.description.empty())o.push_back(p.id+": descrizione universe assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.probe_budget_ms>100)o.push_back(p.id+": probe budget oltre 100ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo mode/strategy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,mode,strategy,scope,probe_frames,parity_target,changed_tolerance,universes,confidence_floor,frame_interval_ms,ltp_share_x10,probe_budget_ms,channels_budget,dirty_threshold,htp_share_x10,master_pct,confidence,parity,frames_generated,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.mode<<","<<p.strategy<<","<<p.scope<<","<<p.probe_frames<<","<<p.parity_target_pct<<","<<p.changed_tolerance_pct<<","<<p.universes_count<<","<<p.confidence_floor_pct<<","<<p.frame_interval_ms<<","<<p.ltp_share_x10<<","<<p.probe_budget_ms<<","<<p.channels_budget<<","<<p.dirty_threshold<<","<<p.htp_share_x10<<","<<p.master_pct<<","<<p.confidence_pct<<","<<s.parity_pct<<","<<s.frames_generated<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Universe/channel engine (M3.01, virtual frames only, TX OFF)\n\n| id | name | mode | strategy | parity | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.mode<<" | "<<p.strategy<<" | "<<s.parity_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili universe engine: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.mode<<"/"<<p.strategy<<"/"<<p.scope<<" ] probeFrames "<<p.probe_frames<<" parityTarget "<<p.parity_target_pct<<"% htpShareX10 "<<p.htp_share_x10<<" parity "<<s.parity_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.mode<<"|"<<p.strategy<<"|"<<p.scope
  <<"|"<<p.probe_frames<<"|"<<p.parity_target_pct<<"|"<<p.changed_tolerance_pct<<"|"<<p.universes_count<<"|"<<p.confidence_floor_pct
  <<"|"<<p.frame_interval_ms<<"|"<<p.ltp_share_x10<<"|"<<p.probe_budget_ms<<"|"<<p.channels_budget<<"|"<<p.dirty_threshold
  <<"|"<<p.htp_share_x10<<"|"<<p.master_pct<<"|"<<p.confidence_pct<<"|"<<p.mismatch_cap_pct<<"|"<<p.redundant_share_x10
  <<"|"<<p.sample_pct<<"|"<<p.min_headroom_pct<<"|"<<p.skipped_cap<<"|"<<p.dirty_guard
  <<"|"<<p.confirm_required<<"|"<<p.allow_blackout<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.mode=t[3];p.strategy=t[4];p.scope=t[5];
  p.probe_frames=std::stoi(t[6]);p.parity_target_pct=std::stoi(t[7]);p.changed_tolerance_pct=std::stoi(t[8]);
  p.universes_count=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.frame_interval_ms=std::stoi(t[11]);
  if(v1){p.ltp_share_x10=10;p.probe_budget_ms=16;p.channels_budget=4096;p.dirty_threshold=128;
   p.htp_share_x10=10;p.master_pct=100;p.confidence_pct=80;p.mismatch_cap_pct=20;p.redundant_share_x10=5;
   p.sample_pct=100;p.min_headroom_pct=10;p.skipped_cap=64;p.dirty_guard=1;
   p.confirm_required=1;p.allow_blackout=1;p.output_enabled=0;}
  else{p.ltp_share_x10=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);
   p.channels_budget=std::stoi(t[14]);p.dirty_threshold=std::stoi(t[15]);
   p.htp_share_x10=std::stoi(t[16]);p.master_pct=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.mismatch_cap_pct=std::stoi(t[19]);
   p.redundant_share_x10=std::stoi(t[20]);p.sample_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.skipped_cap=std::stoi(t[23]);
   p.dirty_guard=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_blackout=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-UNIDEPTH-2\ntxOff=1\nintentOnly=1\nvirtualOnly=1\nmodelOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-UNIDEPTH-2"&&lines[0]!="LUMEN-UNIDEPTH-1")){
  if(err){*err="header codec non valido";}return false;}
 bool v1=lines[0]=="LUMEN-UNIDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("virtualOnly=",0)==0||l.rfind("modelOnly=",0)==0)continue;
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
 std::ostringstream o;o<<"unidepth: "<<profiles_.size()<<" profili universe engine (probe FastMergeEngine vs DmxEngine, frame virtuali sintetici), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.mode<<"/"<<p.strategy<<" parityTarget "<<p.parity_target_pct
  <<"% frameIntervalMs "<<p.frame_interval_ms<<" parity "<<s.parity_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view mode,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(mode)+" "+std::string(tags);
 if(energy>=75)desc+=" manuale";
 else if(energy>0&&energy<=30)desc+=" preciso conferma";
 Profile g=generate(desc,mode);
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.mode+"/"+p.strategy+"/"+p.scope;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: tighten deterministically, never loosen safety
  g.scope=g.scope=="universes"?"full":"universes";
  g.parity_target_pct=clampi(g.parity_target_pct+10,10,100);
  g.id="uni-"+slug(g.mode+"-"+g.strategy+"-tight");base=g.id;}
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
 auto s=stats(p.profile);auto m=uni_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima universe engine "<<p.profile.name<<" ["<<p.profile.mode<<"/"<<p.profile.strategy<<"/"<<p.profile.scope
  <<"] htpShareX10 "<<p.profile.htp_share_x10<<" probeFrames "<<p.profile.probe_frames
  <<" parity "<<m.parity_pct<<"% framesGenerated "<<m.frames_generated
  <<" parityCount "<<m.parity_count<<" skipped_pct "<<m.skipped_pct
  <<" requestsUsed "<<m.channels_used<<" headroom "<<m.eff_headroom_pct
  <<"% outputGranted "<<m.output_granted<<" strategy "<<m.strategy_name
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
  "; universe probe FastMergeEngine vs DmxEngine (HTP/LTP/priorita/master/blackout virtuale) su frame virtuali sintetici (nessun output fisico, profilo mai applicato a ShowEngine), confirm richiesto, output OFF; apply scrive solo nel registry (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=uni_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.skipped_pct>p->skipped_cap){if(err)*err="stage rifiutato: scoperto oltre cap";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/parity/changed";return false;}
 if(m.parity_pct<p->parity_target_pct){if(err)*err="stage rifiutato: parity sotto parity-target";return false;}
 if(p->dirty_guard&&p->frame_interval_ms<1){if(err)*err="stage rifiutato: frame interval assente";return false;}
 if(p->master_pct<1){if(err)*err="stage rifiutato: grand master a zero";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:universe:"+p->id+":scope"+p->scope+":txOff";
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
 for(size_t i=0;i<shown.size();i++){auto&p=*shown[i];auto s=stats(p);auto mm=uni_metrics(p);if(i)o+=',';
  o+="{\"id\":\"";json_esc_into(o,p.id);o+="\",\"name\":\"";json_esc_into(o,p.name);
  o+="\",\"mode\":\"";o+=p.mode;o+="\",\"strategy\":\"";o+=p.strategy;
  o+="\",\"scope\":\"";o+=p.scope;o+="\",\"description\":\"";json_esc_into(o,p.description);
  int n=std::snprintf(buf,sizeof(buf),
   "\",\"probeFrames\":%d,\"parityTargetPct\":%d,\"changedTolerancePct\":%d,\"universesCount\":%d,"
   "\"confidenceFloorPct\":%d,\"frameIntervalMs\":%d,\"ltpShareX10\":%d,\"probeBudgetMs\":%d,"
   "\"channelsBudget\":%d,\"dirtyThreshold\":%d,\"htpShareX10\":%d,\"masterPct\":%d,"
   "\"confidencePct\":%d,\"mismatchCapPct\":%d,\"redundantShareX10\":%d,\"samplePct\":%d,"
   "\"minHeadroomPct\":%d,\"skippedCap\":%d,\"dirtyGuard\":%d,\"confirmRequired\":%d,"
   "\"allowBlackout\":%d,\"parityPct\":%d,\"framesGenerated\":%d,\"violations\":%d,",
   p.probe_frames,p.parity_target_pct,p.changed_tolerance_pct,p.universes_count,
   p.confidence_floor_pct,p.frame_interval_ms,p.ltp_share_x10,p.probe_budget_ms,
   p.channels_budget,p.dirty_threshold,p.htp_share_x10,p.master_pct,
   p.confidence_pct,p.mismatch_cap_pct,p.redundant_share_x10,p.sample_pct,
   p.min_headroom_pct,p.skipped_cap,p.dirty_guard,p.confirm_required,
   p.allow_blackout,s.parity_pct,s.frames_generated,s.violations);
  o.append(buf,(size_t)n);
  n=std::snprintf(buf,sizeof(buf),"\"parityCount\":%d,\"fullMerges\":%d,\"ltpWrites\":%d,\"redundantWrites\":%d,\"changedChannels\":%d,\"parsedCount\":%d,",mm.parity_count,mm.full_merges,mm.ltp_writes,mm.redundant_writes,mm.changed_channels,mm.frames_seen);o.append(buf,(size_t)n);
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
} // namespace lumen::unidepth

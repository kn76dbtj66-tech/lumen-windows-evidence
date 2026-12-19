#include "lumen/arcdepth/arcdepth.hpp"
#include "lumen/audio6/setlist.hpp"
#include "lumen/director4/arc.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::arcdepth {
namespace {
namespace a6 = lumen::audio6;
namespace d4 = lumen::director4;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"arc":o;}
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
 int v[]={x.songs,x.adherence_target_pct,x.transition_tolerance_pct,x.acts,
  x.confidence_floor_pct,x.peak_songs,x.twoopt_passes,x.probe_budget_ms,
  x.ops_budget,x.energy_weight_x1000,x.encore_songs,x.duration_target_min,
  x.confidence_pct,x.conflict_cap_pct,x.transition_gap_sec,x.sample_pct,
  x.min_headroom_pct,x.untested_cap,x.fatigue_guard,x.confirm_required,
  x.allow_resequence,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.mode,{"build","peak-middle","build-cooldown","flat","rising","closing","festival","custom"}))return bad("mode non valido");
 if(!in_list(x.strategy,{"greedy","twoopt","peak-budget","dramaturgy"}))return bad("strategy non valida (greedy|twoopt|peak-budget|dramaturgy)");
 if(!in_list(x.scope,{"full","set","act","song"}))return bad("scope non valido (full|set|act|song)");
 if(x.songs<6||x.songs>64)return bad("songs 6..64");
 if(x.adherence_target_pct<30||x.adherence_target_pct>100)return bad("adherence-target 30..100");
 if(x.transition_tolerance_pct<0||x.transition_tolerance_pct>80)return bad("transition tolerance 0..80");
 if(x.acts<1||x.acts>6)return bad("acts 1..6");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.peak_songs<0||x.peak_songs>16)return bad("peak-songs 0..16");
 if(x.twoopt_passes<0||x.twoopt_passes>8)return bad("twoopt-passes 0..8");
 if(x.probe_budget_ms<10||x.probe_budget_ms>2000)return bad("probe budget 10..2000ms");
 if(x.ops_budget<0||x.ops_budget>8192)return bad("ops budget 0..8192");
 if(x.energy_weight_x1000<10||x.energy_weight_x1000>1000)return bad("energy-weight 10..1000 (x1000)");
 if(x.encore_songs<0||x.encore_songs>4)return bad("encore-songs 0..4");
 if(x.encore_songs>=x.songs)return bad("encore-songs deve essere < songs");
 if(x.duration_target_min<0||x.duration_target_min>600)return bad("duration-target 0..600");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.conflict_cap_pct<0||x.conflict_cap_pct>100)return bad("conflict cap pct 0..100");
 if(x.transition_gap_sec<0||x.transition_gap_sec>300)return bad("transition-gap 0..300");
 if(x.sample_pct<0||x.sample_pct>100)return bad("sample 0..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.untested_cap<0||x.untested_cap>64)return bad("untested cap 0..64");
 if((x.fatigue_guard!=0&&x.fatigue_guard!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_resequence!=0&&x.allow_resequence!=1))return bad("flag arc 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, virtual only)");
 return true;
}
ArcMetrics arc_metrics_uncached(const Profile& x){
 ArcMetrics m;
 // Real lumen::audio6 sequenceSetlist + lumen::director4
 // planSetlist/ShowArc probe on labelled SYNTHETIC tracks
 // (deterministic LCG features shaped by the declared arc):
 // greedy/2-opt sequencing, Camelot/tempo/energy transition
 // scoring, mood classification, peak-budget allocation,
 // dramaturgy issues, fatigue/novelty/ceiling tightening,
 // setlist JSON round-trip. No real music/audio, no trained
 // model, plan never applied to Director/ShowEngine.
 int want=clampi(x.songs,6,64);
 int sampled=clampi((int)std::lround(want*clampi(x.sample_pct,0,100)/100.0),0,want);
 if(x.sample_pct>0&&sampled==0)sampled=1;
 unsigned long long seed=profile_hash(x)^0xA2C5ULL;
 auto rnd=[&](unsigned long long& s){s=s*6364136223846793005ULL+1442695040888963407ULL;
  return (double)((s>>33)&0xffffff)/16777216.0;};
 a6::EnergyArc arc=x.mode=="flat"?a6::EnergyArc::Flat:
   x.mode=="build"||x.mode=="rising"?a6::EnergyArc::Build:
   x.mode=="peak-middle"||x.mode=="festival"?a6::EnergyArc::PeakMiddle:
   a6::EnergyArc::BuildThenCooldown;
 std::vector<a6::TrackFeatures6> tracks; unsigned long long s=seed;
 for(int i=0;i<sampled;i++){a6::TrackFeatures6 tr;
  tr.id="synth-song-"+std::to_string(i);tr.title="Synthetic Song "+std::to_string(i);
  double pos=sampled>1?(double)i/(sampled-1):0;
  double target=a6::arcTargetEnergy(arc,pos);
  tr.energy01=std::max(0.05,std::min(0.98,target+(rnd(s)*2-1)*0.28));
  tr.bpm=92+rnd(s)*48;tr.keyRoot=(int)(rnd(s)*12)%12;tr.keyMinor=rnd(s)<0.5;
  tr.brightness01=std::max(0.0,std::min(1.0,tr.energy01+(rnd(s)*2-1)*0.2));
  tr.roughness01=rnd(s)*0.6;tr.vocal01=0.2+rnd(s)*0.6;
  tr.bass01=std::max(0.0,std::min(1.0,tr.energy01*0.8+rnd(s)*0.2));
  tr.durationSec=180+rnd(s)*140;tracks.push_back(tr);}
 int errors=0;
 bool resequence=x.allow_resequence!=0;
 bool two_opt=resequence&&x.twoopt_passes>0&&x.strategy!="greedy";
 a6::SetlistOptions opt;opt.arc=arc;opt.twoOpt=two_opt;
 a6::SetlistPlan plan;
 std::vector<size_t> order;
 if(resequence&&tracks.size()>1){plan=a6::sequenceSetlist(tracks,opt);order=plan.order;}
 else{for(size_t i=0;i<tracks.size();i++)order.push_back(i);
  plan.order=order;plan.totalDurationSec=0;
  double tot=0;int n=0;
  for(size_t i=0;i<tracks.size();i++){plan.totalDurationSec+=tracks[i].durationSec;
   double pos=tracks.size()>1?(double)i/(tracks.size()-1):0;
   tot+=1-std::fabs(tracks[i].energy01-a6::arcTargetEnergy(arc,pos));n++;}
  for(size_t i=1;i<tracks.size();i++){auto ts=a6::transitionScore(tracks[i-1],tracks[i]);
   plan.transitions.push_back(ts);tot+=ts.score01;n++;}
  plan.totalScore01=n?tot/n:0;plan.explain="order kept (resequence not allowed)";}
 if(order.size()!=tracks.size())errors++;
 {std::vector<int> seen(tracks.size(),0);
  for(size_t i:order){if(i>=tracks.size()||seen[i])errors++;else seen[i]=1;}}
 // Transition quality + mood + Camelot (real audio6).
 int good=0,weak=0;double trans_sum=0;
 for(size_t i=1;i<order.size();i++){
  auto ts=a6::transitionScore(tracks[order[i-1]],tracks[order[i]]);
  trans_sum+=ts.score01;if(ts.score01>=0.55)good++;else weak++;
  if(a6::camelotCode(tracks[order[i]].keyRoot,tracks[order[i]].keyMinor).empty())errors++;}
 int mood_ok=0;
 for(auto&tr:tracks){auto mo=a6::classifyMood(tr);
  if(!mo.dominant.empty()&&mo.confidence01>=0&&mo.confidence01<=1)mood_ok++;}
 if(!tracks.empty()&&mood_ok==0)errors++;
 // Director4 dramaturgy: roles from sequenced energy, encore last.
 std::vector<d4::SongSlot> slots;int anthems=0,desired_peaks=0;
 for(auto&tr:tracks)if(tr.energy01>=0.8)desired_peaks++;
 for(size_t i=0;i<order.size();i++){auto&tr=tracks[order[i]];
  d4::SongSlot sl;sl.title=tr.title;sl.durationSec=tr.durationSec;sl.energy=tr.energy01;
  bool encore=x.encore_songs>0&&i>=order.size()-(size_t)std::min(x.encore_songs,(int)order.size());
  if(encore)sl.role=d4::SongRole::EncoreSong;
  else if(i==0)sl.role=d4::SongRole::Opener;
  else if(x.encore_songs>0&&i==order.size()-(size_t)x.encore_songs-1)sl.role=d4::SongRole::Closer;
  else if(tr.energy01>=0.8&&anthems<x.peak_songs){sl.role=d4::SongRole::Anthem;anthems++;}
  else if(tr.energy01<0.35)sl.role=d4::SongRole::Ballad;
  else if(x.acts>1&&i>0&&i%(std::max<size_t>(1,order.size()/x.acts))==0)sl.role=d4::SongRole::Interlude;
  else sl.role=d4::SongRole::Standard;
  slots.push_back(sl);}
 auto dplan=d4::planSetlist(slots);
 double budget_sum=0;for(double b:dplan.peakBudget)budget_sum+=b;
 if(!slots.empty()&&std::fabs(budget_sum-1.0)>0.01)errors++;
 int dram_errors=0;for(auto&is:dplan.issues)if(is.rfind("error:",0)==0)dram_errors++;
 int encores=0;for(auto&sl:slots)if(sl.role==d4::SongRole::EncoreSong)encores++;
 // ShowArc fatigue/novelty/ceiling tightening (real director4).
 m.fatigue_checks=0;double ceiling=1.0,fatigue=0;
 if(x.fatigue_guard&&!order.empty()){
  d4::ArcConfig cfg;cfg.peakReserve=clampi(x.min_headroom_pct,0,100)/100.0;
  if(!cfg.valid())errors++;
  d4::ShowArc show(cfg);std::int64_t now=0;
  for(size_t i=0;i<order.size();i++){auto&tr=tracks[order[i]];
   lumen::director2::Intent in;in.paletteHues={(double)(tr.keyRoot)/12.0};
   in.intensity=tr.energy01;in.confidence=0.8;
   auto kind=tr.energy01>=0.8?d4::d3::Situation19::Chorus:
     tr.energy01<0.35?d4::d3::Situation19::Verse:d4::d3::Situation19::Build;
   double pos=order.size()>1?(double)i/(order.size()-1):0;
   auto guarded=show.applyArc(in,kind,now,pos,pos);
   if(guarded.intent.intensity>in.intensity+1e-9)errors++;  // tighten-only
   ceiling=guarded.ceilingFactor;
   show.noteLook(kind,guarded.intent,now);
   now+=(std::int64_t)((tr.durationSec+x.transition_gap_sec)*1000);}
  fatigue=show.fatigue(now);
  if(show.historySize()!=order.size())errors++;
  m.fatigue_checks=(ceiling>=0.55&&ceiling<=1.0&&fatigue>=0&&fatigue<=1)?1:0;
  if(m.fatigue_checks==0)errors++;}
 // Setlist JSON round-trip (real audio6 serializer).
 std::string js=a6::setlistToJson(tracks,plan);
 m.roundtrip_error_x1000=js.find("synth-song-")!=std::string::npos?0:1000;
 if(m.roundtrip_error_x1000)errors++;
 // Adherence: sequence score blended with energy-weight share.
 double ew=clampi(x.energy_weight_x1000,10,1000)/1000.0;
 double trans_avg=order.size()>1?trans_sum/(order.size()-1):1.0;
 double adherence=plan.totalScore01*(1-ew*0.5)+trans_avg*(ew*0.5);
 m.adherence_pct=clampi((int)std::lround(adherence*100),0,100);
 m.ops_generated=(int)order.size()*(two_opt?x.twoopt_passes:1)+
   (int)std::max<size_t>(0,order.size()-1);
 m.good_transitions=good;m.weak_transitions=weak;
 m.transitions_checked=(int)std::max<size_t>(0,order.size()-1);
 m.eval_total=m.transitions_checked;m.eval_checks=m.transitions_checked+mood_ok;
 m.changed=0;
 for(size_t i=0;i<order.size();i++)if(order[i]!=i)m.changed++;
 m.sequenced_songs=resequence?(int)order.size():0;
 m.encores_placed=encores;
 m.acts_seen=std::min(x.acts,std::max(1,(int)order.size()));
 m.conflicts=errors;
 m.songs_used=want;m.songs_total=want;m.sampled_songs=sampled;
 m.untested_pct=want>0?clampi((int)std::lround(100.0*(want-sampled)/want),0,100):100;
 m.sequence_pct=sampled>0?(int)std::lround(100.0*m.sequenced_songs/sampled):0;
 int weak_pct=m.transitions_checked>0?(int)std::lround(100.0*weak/m.transitions_checked):0;
 int dram_pct=slots.empty()?0:(int)std::lround(100.0*dram_errors/slots.size());
 double total_min=(plan.totalDurationSec+
   x.transition_gap_sec*std::max(0,(int)order.size()-1))/60.0;
 bool duration_ok=x.duration_target_min==0||
   std::fabs(total_min-x.duration_target_min)<=std::max(30.0,x.duration_target_min*0.6);
 unsigned long long hh=seed;
 auto mix=[&](unsigned long long v){hh^=v+1000;hh*=1099511628211ULL;};
 mix((unsigned long long)m.adherence_pct);mix((unsigned long long)m.changed);
 mix((unsigned long long)anthems);mix((unsigned long long)weak);
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",hh);m.checksum=buf;
 bool peak_ok=x.peak_songs>0&&desired_peaks<=x.peak_songs*2;  // cap demotes excess peaks; >2x cap = arc overloaded
 m.arc_ok=m.conflicts==0&&sampled>0&&m.roundtrip_error_x1000==0&&duration_ok;
 m.eff_adherence_pct=m.adherence_pct;m.eff_adherence_target_pct=x.adherence_target_pct;
 m.eff_acts=m.acts_seen;m.eff_transition_tolerance_pct=x.transition_tolerance_pct;
 m.strategy_name=x.strategy;m.scope_kind=x.scope;
 double cost=order.size()*0.05+(two_opt?order.size()*order.size()*0.002:0);
 m.eff_headroom_pct=x.probe_budget_ms>0?clampi((int)std::lround(
   100.0*(x.probe_budget_ms-cost)/x.probe_budget_ms),-100,100):0;
 m.within_budget=m.arc_ok&&m.untested_pct<=x.untested_cap&&
  m.adherence_pct>=x.adherence_target_pct&&cost<=x.probe_budget_ms&&
  (x.ops_budget==0||m.ops_generated<=x.ops_budget)&&
  weak_pct<=x.transition_tolerance_pct&&dram_pct<=x.conflict_cap_pct&&peak_ok;
 std::vector<std::string> codes;
 if(m.ops_generated>x.ops_budget&&x.ops_budget>0)codes.push_back("ops-over-budget");
 if(x.ops_budget==0&&m.ops_generated>0)codes.push_back("ops-budget-zero");
 if(m.untested_pct>x.untested_cap)codes.push_back("untested-over-cap");
 if(dram_pct>x.conflict_cap_pct)codes.push_back("dramaturgy-over-cap");
 if(weak_pct>x.transition_tolerance_pct)codes.push_back("weak-transitions-over-tolerance");
 if(m.adherence_pct<x.adherence_target_pct)codes.push_back("adherence-below-target");
 if(!resequence&&m.changed>0)codes.push_back("resequence-not-allowed");
 if(x.peak_songs==0)codes.push_back("no-peak-song-cap");
 if(!peak_ok&&x.peak_songs>0)codes.push_back("peak-songs-over-cap");
 if(!duration_ok)codes.push_back("duration-off-target");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.arc_ok)codes.push_back("arc-incomplete");
 if(x.fatigue_guard&&m.fatigue_checks==0)codes.push_back("fatigue-not-observed");
 if(x.encore_songs>0&&m.encores_placed==0)codes.push_back("encore-not-placed");
 if(m.untested_pct>0)codes.push_back("untested-present");
 if(m.roundtrip_error_x1000>5)codes.push_back("roundtrip-error-high");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}

ArcMetrics arc_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,ArcMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 ArcMetrics m=arc_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=arc_metrics(x);
 s.adherence_pct=m.adherence_pct;
 s.ops_generated=m.ops_generated;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&(m.changed==0||x.allow_resequence==1);
 int w=0;
 if(x.encore_songs>=x.songs)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.adherence_pct<x.adherence_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.untested_pct>x.untested_cap)w++;
 if(x.peak_songs<1)w++;
 if(x.ops_budget==0)w++;
 if(x.transition_gap_sec>120)w++;
 if(x.duration_target_min==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.probe_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.adherence_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.untested_pct<=x.untested_cap&&m.within_budget&&m.adherence_pct>=x.adherence_target_pct&&x.peak_songs>=1&&
   (m.changed==0||x.allow_resequence==1);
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
 p.mode=in_list(mode,{"build","peak-middle","build-cooldown","flat","rising","closing","festival","custom"})?std::string(mode):"custom";
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"picco centrale","peak-middle"},{"peak-middle","peak-middle"},{"peak middle","peak-middle"},
   {"build-cooldown","build-cooldown"},{"crescita e chiusura","build-cooldown"},{"build then cooldown","build-cooldown"},
   {"festival","festival"},{"piatto","flat"},{"flat","flat"},{"costante","flat"},
   {"in salita","rising"},{"rising","rising"},{"chiusura","closing"},{"closing","closing"},
   {"crescita","build"},{"build","build"},{"arco","build-cooldown"},{"arc","build-cooldown"}})
  if(has(t,k.first)){p.mode=k.second;signals++;break;}
 // strategy keywords; physical output is never inferred
 if(has(t,"drammaturgia")||has(t,"dramaturgy")||has(t,"encore")){p.strategy="dramaturgy";signals++;}
 else if(has(t,"peak-budget")||has(t,"budget picchi")||has(t,"peak budget")){p.strategy="peak-budget";signals++;}
 else if(has(t,"greedy")||has(t,"veloce")||has(t,"quick")){p.strategy="greedy";p.twoopt_passes=0;signals++;}
 else if(has(t,"2-opt")||has(t,"twoopt")||has(t,"setlist")||has(t,"scaletta")){p.strategy="twoopt";signals++;}
 if(has(t,"completo")||has(t,"full")||has(t,"show")){p.scope="full";signals++;}
 else if(has(t,"brano")||has(t,"song")){p.scope="song";signals++;}
 else if(has(t," atto")||has(t," act")){p.scope="act";signals++;}
 else if(has(t," set")||has(t,"scaletta")){p.scope="set";signals++;}
 if(has(t,"accendi")||has(t,"output fisico")||has(t,"physical output")||
    has(t,"dmx out")||has(t,"invia dmx")||has(t,"send dmx")||
    has(t,"trasmetti")||has(t,"transmit")){
  p.allow_resequence=0;
  p.note="output non inferito: TX OFF, setlist solo intent validati";signals++;}
 if(has(t,"senza riordino")||has(t,"no resequence")||has(t,"ordine fisso")||has(t,"fixed order")){
  p.allow_resequence=0;signals++;}
 if(has(t,"automatico")||has(t,"automatic")){p.fatigue_guard=1;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.adherence_target_pct=65;p.conflict_cap_pct=10;p.energy_weight_x1000=700;signals++;}
 if(has(t,"tour")||has(t,"festival")||has(t,"lungo")){
  p.songs=36;p.peak_songs=6;p.duration_target_min=150;signals++;}
 if(has(t,"intimo")||has(t,"teatro")||has(t,"theatre")||has(t,"calmo")){
  p.mode="build-cooldown";p.peak_songs=2;if(p.adherence_target_pct<55)p.adherence_target_pct=50;signals++;}
 double v=0;
 if(num_near(t,{"brani","songs","canzoni"},v)&&v>=6&&v<=64){p.songs=(int)v;signals++;}
 if(num_near(t,{"picchi","peak","anthem"},v)&&v>=0&&v<=16){p.peak_songs=(int)v;signals++;}
 if(num_near(t,{"atti","acts"},v)&&v>=1&&v<=6){p.acts=(int)v;signals++;}
 if(num_near(t,{"encore","bis"},v)&&v>=0&&v<=4){p.encore_songs=(int)v;signals++;}
 if(num_near(t,{"minuti","minutes","durata"},v)&&v>=0&&v<=600){p.duration_target_min=(int)v;signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="arc-"+slug(p.mode+"-"+p.strategy+"-"+p.scope);
 p.name=p.mode+" "+p.strategy+" "+p.scope+" setlist arc";
 p.tags={p.mode,p.strategy,p.scope};
 return p;
}

Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("arco crescita e chiusura setlist completo tour, chiedimi prima","build-cooldown"));
 profiles_.back().id="arc-build-cooldown-twoopt";profiles_.back().name="Build-Cooldown Twoopt Arc";profiles_.back().favorite=true;
 add(generate("picco centrale festival peak-budget budget picchi set","peak-middle"));
 profiles_.back().id="arc-peak-middle-budget";profiles_.back().name="Peak-Middle Peak-Budget Arc";
 add(generate("teatro intimo calmo drammaturgia encore preciso accurato","build-cooldown"));
 profiles_.back().id="arc-theatre-dramaturgy";profiles_.back().name="Theatre Dramaturgy Arc";profiles_.back().locked=true;
 add(generate("crescita build greedy veloce atto automatico conferma","build"));
 profiles_.back().id="arc-build-greedy";profiles_.back().name="Build Greedy Arc";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-build-cooldown";templates_.back().name="Template Build-Cooldown";templates_.back().locked=false;
 log("init 4 profili arc generati da descrizione");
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
  else if(op=="songs")c.songs=clampi(c.songs+num,6,64);
  else if(op=="adherence-target")c.adherence_target_pct=clampi(c.adherence_target_pct+num,30,100);
  else if(op=="transition-tolerance")c.transition_tolerance_pct=clampi(c.transition_tolerance_pct+num,0,80);
  else if(op=="acts")c.acts=clampi(c.acts+num,1,6);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="peak-songs")c.peak_songs=clampi(c.peak_songs+num,0,16);
  else if(op=="twoopt-passes")c.twoopt_passes=clampi(c.twoopt_passes+num,0,8);
  else if(op=="probe-budget")c.probe_budget_ms=clampi(c.probe_budget_ms+num,10,2000);
  else if(op=="ops-budget")c.ops_budget=clampi(c.ops_budget+num,0,8192);
  else if(op=="energy-weight")c.energy_weight_x1000=clampi(c.energy_weight_x1000+num,10,1000);
  else if(op=="encore-songs")c.encore_songs=clampi(c.encore_songs+num,0,4);
  else if(op=="duration-target")c.duration_target_min=clampi(c.duration_target_min+num,0,600);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="conflict-cap-pct")c.conflict_cap_pct=clampi(c.conflict_cap_pct+num,0,100);
  else if(op=="transition-gap")c.transition_gap_sec=clampi(c.transition_gap_sec+num,0,300);
  else if(op=="sample")c.sample_pct=clampi(c.sample_pct+num,0,100);
  else if(op=="untested-cap")c.untested_cap=clampi(c.untested_cap+num,0,64);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="mode")c.mode=std::string(arg);
  else if(op=="strategy")c.strategy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="fatigue-guard")c.fatigue_guard=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-resequence")c.allow_resequence=num?1:0;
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
  if(!t.empty()&&lower(p.id+" "+p.name+" "+p.mode+" "+p.strategy+" "+p.scope+" "+p.description+" "+p.note).find(t)==std::string::npos)continue;
  o.push_back(p);}
 if(sort_idx==0){if(desc)std::reverse(o.begin(),o.end());return o;}
 // decorate-sort: key computed once per profile (score runs the probe)
 std::vector<double> keys;keys.reserve(o.size());
 for(auto&p:o)keys.push_back(sort_idx==1?p.songs:sort_idx==2?p.adherence_target_pct:
  sort_idx==3?p.twoopt_passes:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.encore_songs:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo arc");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.mode+"/"+p.strategy+"/"+p.scope]++;
  auto m=arc_metrics(p);
  if(p.encore_songs>=p.songs)o.push_back(p.id+": encore oltre i brani");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.adherence_pct<p.adherence_target_pct)o.push_back(p.id+": adherence sotto adherence-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom probe sotto il minimo");
  if(m.untested_pct>p.untested_cap)o.push_back(p.id+": scoperto oltre cap");
  if(p.peak_songs==0)o.push_back(p.id+": nessun peak-song dichiarato");
  if(p.ops_budget==0&&m.ops_generated>0)o.push_back(p.id+": ops budget zero con sequencing nel probe");
  if(m.weak_transitions>0)o.push_back(p.id+": transizioni deboli nel probe");
  if(p.transition_gap_sec>120)o.push_back(p.id+": transition-gap oltre 120s (show frammentato)");
  if(p.duration_target_min==0)o.push_back(p.id+": duration target assente");
  if(p.description.empty())o.push_back(p.id+": descrizione setlist assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.probe_budget_ms>100)o.push_back(p.id+": probe budget oltre 100ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo mode/strategy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,mode,strategy,scope,songs,adherence_target,transition_tolerance,acts,confidence_floor,peak_songs,twoopt_passes,probe_budget_ms,ops_budget,energy_weight_x1000,encore_songs,duration_target_min,confidence,adherence,ops_generated,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.mode<<","<<p.strategy<<","<<p.scope<<","<<p.songs<<","<<p.adherence_target_pct<<","<<p.transition_tolerance_pct<<","<<p.acts<<","<<p.confidence_floor_pct<<","<<p.peak_songs<<","<<p.twoopt_passes<<","<<p.probe_budget_ms<<","<<p.ops_budget<<","<<p.energy_weight_x1000<<","<<p.encore_songs<<","<<p.duration_target_min<<","<<p.confidence_pct<<","<<s.adherence_pct<<","<<s.ops_generated<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Setlist / show-arc (S29.06, synthetic tracks, TX OFF)\n\n| id | name | mode | strategy | valid | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.mode<<" | "<<p.strategy<<" | "<<s.adherence_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili arc: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.mode<<"/"<<p.strategy<<"/"<<p.scope<<" ] songs "<<p.songs<<" adherenceTarget "<<p.adherence_target_pct<<"% twooptPasses "<<p.twoopt_passes<<" adherence "<<s.adherence_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.mode<<"|"<<p.strategy<<"|"<<p.scope
  <<"|"<<p.songs<<"|"<<p.adherence_target_pct<<"|"<<p.transition_tolerance_pct<<"|"<<p.acts<<"|"<<p.confidence_floor_pct
  <<"|"<<p.peak_songs<<"|"<<p.twoopt_passes<<"|"<<p.probe_budget_ms<<"|"<<p.ops_budget<<"|"<<p.energy_weight_x1000
  <<"|"<<p.encore_songs<<"|"<<p.duration_target_min<<"|"<<p.confidence_pct<<"|"<<p.conflict_cap_pct<<"|"<<p.transition_gap_sec
  <<"|"<<p.sample_pct<<"|"<<p.min_headroom_pct<<"|"<<p.untested_cap<<"|"<<p.fatigue_guard
  <<"|"<<p.confirm_required<<"|"<<p.allow_resequence<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.mode=t[3];p.strategy=t[4];p.scope=t[5];
  p.songs=std::stoi(t[6]);p.adherence_target_pct=std::stoi(t[7]);p.transition_tolerance_pct=std::stoi(t[8]);
  p.acts=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.peak_songs=std::stoi(t[11]);
  if(v1){p.twoopt_passes=2;p.probe_budget_ms=16;p.ops_budget=4096;p.energy_weight_x1000=500;
   p.encore_songs=1;p.duration_target_min=120;p.confidence_pct=80;p.conflict_cap_pct=25;p.transition_gap_sec=20;
   p.sample_pct=100;p.min_headroom_pct=10;p.untested_cap=16;p.fatigue_guard=1;
   p.confirm_required=1;p.allow_resequence=1;p.output_enabled=0;}
  else{p.twoopt_passes=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);
   p.ops_budget=std::stoi(t[14]);p.energy_weight_x1000=std::stoi(t[15]);
   p.encore_songs=std::stoi(t[16]);p.duration_target_min=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.conflict_cap_pct=std::stoi(t[19]);
   p.transition_gap_sec=std::stoi(t[20]);p.sample_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.untested_cap=std::stoi(t[23]);
   p.fatigue_guard=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_resequence=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-ARCDEPTH-2\ntxOff=1\nintentOnly=1\narcOnly=1\nmodelOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-ARCDEPTH-2"&&lines[0]!="LUMEN-ARCDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-ARCDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("arcOnly=",0)==0||l.rfind("modelOnly=",0)==0)continue;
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
 if(counts)*counts=r;log("import strategy "+std::to_string(strategy));return true;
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
 std::ostringstream o;o<<"arcdepth: "<<profiles_.size()<<" profili arc (probe audio6 sequenceSetlist + director4 planSetlist/ShowArc, tracce sintetiche), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.mode<<"/"<<p.strategy<<" adherenceTarget "<<p.adherence_target_pct
  <<"% peakSongs "<<p.peak_songs<<" adherence "<<s.adherence_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view mode,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(mode)+" "+std::string(tags);
 if(energy>=75)desc+=" energia potente";
 else if(energy>0&&energy<=30)desc+=" delicato calmo";
 Profile g=generate(desc,mode);
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.mode+"/"+p.strategy+"/"+p.scope;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: tighten deterministically, never loosen safety
  g.scope=g.scope=="act"?"full":"act";
  g.adherence_target_pct=clampi(g.adherence_target_pct+10,30,100);
  g.id="arc-"+slug(g.mode+"-"+g.strategy+"-tight");base=g.id;}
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
 auto s=stats(p.profile);auto m=arc_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima arc "<<p.profile.name<<" ["<<p.profile.mode<<"/"<<p.profile.strategy<<"/"<<p.profile.scope
  <<"] twooptPasses "<<p.profile.twoopt_passes<<" songs "<<p.profile.songs
  <<" adherence "<<m.adherence_pct<<"% opsGenerated "<<m.ops_generated
  <<" goodTransitions "<<m.good_transitions<<" untested_pct "<<m.untested_pct
  <<" songsUsed "<<m.songs_used<<" headroom "<<m.eff_headroom_pct
  <<"% encoresPlaced "<<m.encores_placed<<" strategy "<<m.strategy_name
  <<" checksum "<<m.checksum<<" strategy "<<m.scope_kind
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
 if(verdict=="reject"){if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)==teach_excluded_.end())
   teach_excluded_.push_back(sig);log("teach reject");return true;}
 if(verdict=="accept"){teach_excluded_.erase(std::remove(teach_excluded_.begin(),teach_excluded_.end(),sig),teach_excluded_.end());
  log("teach accept");return true;}
 if(verdict=="edit"){ // teach edit: tighten strategy, record as excluded signature variant
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)==teach_excluded_.end())
   teach_excluded_.push_back(sig);log("teach edit");return true;}
 if(err)*err="verdict non valido (accept|reject|edit)";return false;
}
std::string Registry::explain(const Proposal& p)const{
 return "Explain: "+p.rationale+"; score "+std::to_string(p.score)+
  "; probe audio6 sequenceSetlist + director4 planSetlist/ShowArc su tracce sintetiche etichettate, piano mai applicato a Director/ShowEngine, confirm richiesto, output OFF; apply scrive solo nel registry (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=arc_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.untested_pct>p->untested_cap){if(err)*err="stage rifiutato: scoperto oltre cap";return false;}
 if(m.changed>0&&!p->allow_resequence){if(err)*err="stage rifiutato: riordino non consentito";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/arc/adherence-target";return false;}
 if(m.adherence_pct<p->adherence_target_pct){if(err)*err="stage rifiutato: adherence sotto adherence-target";return false;}
 if(p->peak_songs<1){if(err)*err="stage rifiutato: nessun peak-song dichiarato";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:arc:"+p->id+":scope"+p->scope+":txOff";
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
   "\",\"songs\":%d,\"adherenceTargetPct\":%d,\"transitionTolerancePct\":%d,\"acts\":%d,"
   "\"confidenceFloorPct\":%d,\"peakSongs\":%d,\"twooptPasses\":%d,\"probeBudgetMs\":%d,"
   "\"opsBudget\":%d,\"energyWeightX1000\":%d,\"encoreSongs\":%d,\"durationTargetMin\":%d,"
   "\"confidencePct\":%d,\"conflictCapPct\":%d,\"transitionGapSec\":%d,\"samplePct\":%d,"
   "\"minHeadroomPct\":%d,\"untestedCap\":%d,\"fatigueGuard\":%d,\"confirmRequired\":%d,"
   "\"allowResequence\":%d,\"adherencePct\":%d,\"opsGenerated\":%d,\"violations\":%d,",
   p.songs,p.adherence_target_pct,p.transition_tolerance_pct,p.acts,
   p.confidence_floor_pct,p.peak_songs,p.twoopt_passes,p.probe_budget_ms,
   p.ops_budget,p.energy_weight_x1000,p.encore_songs,p.duration_target_min,
   p.confidence_pct,p.conflict_cap_pct,p.transition_gap_sec,p.sample_pct,
   p.min_headroom_pct,p.untested_cap,p.fatigue_guard,p.confirm_required,
   p.allow_resequence,s.adherence_pct,s.ops_generated,s.violations);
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
} // namespace lumen::arcdepth

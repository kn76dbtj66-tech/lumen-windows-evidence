#include "lumen/finedepth/finedepth.hpp"
#include "lumen/teach2/contextual.hpp"
#include "lumen/teach2/quality.hpp"
#include "lumen/teach/teach.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::finedepth {
namespace {
namespace t2 = lumen::teach2;
namespace tc = lumen::teach;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"fine":o;}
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
 int v[]={x.examples,x.accuracy_target_pct,x.contradiction_tolerance_pct,x.sections,
  x.confidence_floor_pct,x.adapters,x.epochs,x.probe_budget_ms,
  x.ops_budget,x.lr_x1000,x.snapshot_cycles,x.audit_window,
  x.confidence_pct,x.conflict_cap_pct,x.cooldown_ms,x.sample_pct,
  x.min_headroom_pct,x.untested_cap,x.drift_guard,x.confirm_required,
  x.allow_training,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.mode,{"online","contextual","batch","hybrid","frozen","audit","readonly","custom"}))return bad("mode non valido");
 if(!in_list(x.strategy,{"sgd","shrinkage","sanitize","drift"}))return bad("strategy non valida (sgd|shrinkage|sanitize|drift)");
 if(!in_list(x.scope,{"full","global","section","profile"}))return bad("scope non valido (full|global|section|profile)");
 if(x.examples<16||x.examples>480)return bad("examples 16..480");
 if(x.accuracy_target_pct<30||x.accuracy_target_pct>100)return bad("accuracy-target 30..100");
 if(x.contradiction_tolerance_pct<0||x.contradiction_tolerance_pct>80)return bad("contradiction tolerance 0..80");
 if(x.sections<1||x.sections>8)return bad("sections 1..8");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.adapters<0||x.adapters>16)return bad("adapters 0..16");
 if(x.epochs<1||x.epochs>8)return bad("epochs 1..8");
 if(x.probe_budget_ms<10||x.probe_budget_ms>2000)return bad("probe budget 10..2000ms");
 if(x.ops_budget<0||x.ops_budget>8192)return bad("ops budget 0..8192");
 if(x.lr_x1000<10||x.lr_x1000>1000)return bad("lr 10..1000 (x1000)");
 if(x.snapshot_cycles<0||x.snapshot_cycles>8)return bad("snapshot cycles 0..8");
 if(x.audit_window<0||x.audit_window>4096)return bad("audit window 0..4096");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.conflict_cap_pct<0||x.conflict_cap_pct>100)return bad("conflict cap pct 0..100");
 if(x.cooldown_ms<10||x.cooldown_ms>1000)return bad("cooldown-ms 10..1000");
 if(x.sample_pct<0||x.sample_pct>100)return bad("sample 0..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.untested_cap<0||x.untested_cap>64)return bad("untested cap 0..64");
 if((x.drift_guard!=0&&x.drift_guard!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_training!=0&&x.allow_training!=1))return bad("flag fine 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, virtual only)");
 return true;
}
FineMetrics fine_metrics_uncached(const Profile& x){
 FineMetrics m;
 // Real lumen::teach2 fine-tuning probe on labelled SYNTHETIC
 // preference examples (virtual-operator taste, deterministic LCG):
 // quality audit/sanitize, ContextualAdapters online SGD with
 // per-section shrinkage, held-out pairwise accuracy, drift guard,
 // frozen/invalid refusal, snapshot restore, serialize + params
 // round-trip, explainScore. No real operator data, no neural
 // fine-tune/LM, weights never applied to Director/ShowEngine.
 int want=clampi(x.examples,16,480);
 int sampled=clampi((int)std::lround(want*clampi(x.sample_pct,0,100)/100.0),0,want);
 if(x.sample_pct>0&&sampled==0)sampled=1;
 int train_n=std::min(sampled,240);  // probe bounded, declared
 unsigned long long seed=profile_hash(x)^0x51ab3ULL;
 auto rnd=[&](unsigned long long& s){s=s*6364136223846793005ULL+1442695040888963407ULL;
  return (double)((s>>33)&0xffffff)/16777216.0;};
 // Virtual-operator true taste (synthetic, from profile hash).
 tc::AdapterWeights truth; {unsigned long long s=seed;
  for(int i=0;i<tc::kSceneDim;i++)truth.scene[i]=(rnd(s)*2-1)*1.6;
  for(int i=0;i<tc::kContextDim;i++)truth.context[i]=(rnd(s)*2-1)*0.5;}
 const char* sec_names[8]={"intro","verse","build","chorus","drop","break","bridge","outro"};
 int nsec=clampi(x.sections,1,8);
 auto make_examples=[&](int n,unsigned long long s0,const char* tag){
  std::vector<tc::PreferenceExample> out; unsigned long long s=s0;
  for(int i=0;i<n;i++){tc::PreferenceExample ex;
   ex.id=std::string("synth-")+tag+"-"+std::to_string(i);
   ex.profileId="finedepth-synthetic";ex.operatorPseudonym="synth-op-"+std::to_string(i%3);
   ex.sessionId="synth-session";ex.source=tc::FeedbackSource::PairwiseChoice;
   ex.provenanceId="synthetic-finedepth";ex.timestamp=1000+i;
   for(int j=0;j<tc::kSceneDim;j++){ex.sceneA.v[j]=rnd(s);}
   tc::SceneFeatures b;for(int j=0;j<tc::kSceneDim;j++)b.v[j]=rnd(s);ex.sceneB=b;
   for(int j=0;j<tc::kContextDim;j++)ex.context.v[j]=rnd(s);
   ex.context.section=sec_names[i%nsec];ex.context.genre="synthetic";
   double d=truth.score(ex.sceneA,ex.context)-truth.score(b,ex.context);
   ex.chosen=(d+(rnd(s)*2-1)*0.35)>=0?0:1;
   if(i%20==19&&!out.empty()){ // injected contradiction (labelled)
    ex.sceneA=out.back().sceneA;ex.sceneB=out.back().sceneB;
    ex.context=out.back().context;ex.chosen=1-out.back().chosen;}
   out.push_back(ex);}
  return out;};
 auto train=make_examples(train_n,seed,"train");
 auto held=make_examples(80,seed^0x9e3779b9ULL,"held");
 int errors=0;
 // Feedback quality audit + sanitize (real teach2::quality).
 int audit_n=std::min<int>((int)train.size(),72);
 std::vector<tc::PreferenceExample> audit_set(train.begin(),train.begin()+audit_n);
 auto quality=t2::auditFeedback(audit_set);
 m.audit_checked=audit_n;
 int contradiction_pct=audit_n>0?(int)std::lround(
   100.0*(double)quality.contradictions.size()/audit_n):0;
 std::vector<tc::PreferenceExample> train_set=train;
 if(x.strategy=="sanitize"||x.mode=="hybrid"){
  auto clean=t2::sanitizeFeedback(audit_set,quality);
  if(clean.examples.empty())errors++;
  train_set=train;  // sanitized audit subset validated; full set trains
  m.changed=(int)clean.droppedIds.size();}
 // Contextual adapters: global + per-section shrinkage specialists.
 tc::AdapterWeights prior;  // zero prior: held-out starts ~50%
 t2::ContextualConfig cfg;
 cfg.shrinkageK=x.strategy=="shrinkage"?10.0:25.0;
 cfg.maxSections=(size_t)clampi(x.sections,1,8);  // adapters = declared cap, checked below
 cfg.online.initialLr=clampi(x.lr_x1000,10,1000)/1000.0;
 cfg.online.driftLambda=x.drift_guard?3.0:1e9;
 if(!cfg.valid())errors++;
 t2::ContextualAdapters adapters(prior,cfg);
 bool training_expected=x.allow_training&&x.mode!="frozen"&&x.mode!="readonly"&&train_n>0;
 int updates=0,rejected=0;
 if(training_expected){
  for(int e=0;e<clampi(x.epochs,1,8);e++)
   for(auto&ex:train_set){auto r=adapters.update(ex);
    if(r.applied)updates++;else rejected++;}}
 else adapters.setFrozen(true);
 m.ops_generated=updates;m.trained_examples=training_expected?train_n:0;
 m.sections_seen=(int)adapters.sections().size();
 // Frozen + invalid refusal (real learner guards).
 {t2::OnlineLearner frozen(prior);frozen.setFrozen(true);
  if(!train.empty()&&frozen.update(train[0]).applied)errors++;
  t2::OnlineLearner live(prior);tc::PreferenceExample bad;
  if(live.update(bad).applied)errors++;}
 // Held-out pairwise accuracy before/after (measured).
 int correct=0,correct_prior=0;
 for(auto&ex:held){
  double pa=adapters.preferenceProbability(ex.sceneA,*ex.sceneB,ex.context);
  if((pa>=0.5?0:1)==ex.chosen)correct++;
  double pp=prior.preferenceProbability(ex.sceneA,*ex.sceneB,ex.context);
  if((pp>=0.5?0:1)==ex.chosen)correct_prior++;}
 m.correct_calls=correct;m.wrong_calls=(int)held.size()-correct;
 m.eval_total=(int)held.size();m.eval_checks=(int)held.size();
 m.accuracy_pct=held.empty()?0:clampi((int)std::lround(
   100.0*correct/(double)held.size()),0,100);
 int prior_pct=held.empty()?0:(int)std::lround(100.0*correct_prior/(double)held.size());
 if(training_expected&&m.accuracy_pct<prior_pct)errors++;
 // Drift guard: shifted-taste stream on a separate learner.
 m.drift_checks=0;
 if(x.drift_guard){
  t2::OnlineConfig dc;dc.driftLambda=1.0;dc.driftDelta=0.0;
  t2::OnlineLearner drift(prior,dc);
  auto shifted=make_examples(60,seed^0x1234ULL,"drift");
  for(auto&ex:shifted){ex.chosen=1-ex.chosen;drift.update(ex);}
  m.drift_checks=drift.stats().driftAlarms>0||drift.driftDetected()?1:0;
  if(m.drift_checks==0&&x.strategy=="drift")errors++;}
 // Snapshot/restore cycles (undoable adaptation).
 m.snapshots_restored=0;
 for(int i=0;i<clampi(x.snapshot_cycles,0,8);i++){
  t2::OnlineLearner snap(prior);
  for(int j=0;j<std::min<int>(20,(int)train.size());j++)snap.update(train[j]);
  auto s0=snap.snapshot();std::string js=s0.toJson();
  auto back=t2::OnlineLearner::Snapshot::fromJson(js);
  if(!back||!snap.restore(*back))errors++;else m.snapshots_restored++;}
 // Serialize/deserialize + params round-trip + explain.
 {t2::ContextualAdapters back(prior,cfg);std::string err;
  if(!back.deserialize(adapters.serialize(),&err))errors++;
  else if(back.sections().size()!=adapters.sections().size())errors++;
  auto w=adapters.weightsFor(sec_names[0]);
  auto rt=t2::paramsFromString(t2::paramsToString(w));
  if(!rt)m.roundtrip_error_x1000=1000;
  else{double d=0;auto a=t2::flatten(w),b=t2::flatten(*rt);
   for(size_t i=0;i<a.size();i++)d=std::max(d,std::fabs(a[i]-b[i]));
   m.roundtrip_error_x1000=(int)std::lround(d*1000);}
  if(!held.empty()){auto ex=tc::explainScore(w,held[0].sceneA,held[0].context);
   if(ex.contributions.empty())errors++;}}
 m.conflicts=errors;
 m.examples_used=want;m.examples_total=want;m.sampled_examples=sampled;
 m.untested_pct=want>0?clampi((int)std::lround(100.0*(want-sampled)/want),0,100):100;
 m.train_pct=train_n>0?(int)std::lround(100.0*m.trained_examples/train_n):0;
 unsigned long long hh=seed;
 auto mix=[&](unsigned long long v){hh^=v+1000;hh*=1099511628211ULL;};
 mix((unsigned long long)correct);mix((unsigned long long)updates);
 mix((unsigned long long)m.sections_seen);mix((unsigned long long)contradiction_pct);
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",hh);m.checksum=buf;
 bool window_ok=x.audit_window==0||m.audit_checked<=x.audit_window;
 bool adapter_ok=x.adapters>0&&m.sections_seen<=x.adapters;
 m.fine_ok=m.conflicts==0&&sampled>0&&window_ok&&m.roundtrip_error_x1000==0;
 m.eff_accuracy_pct=m.accuracy_pct;m.eff_accuracy_target_pct=x.accuracy_target_pct;
 m.eff_sections=m.sections_seen;m.eff_contradiction_tolerance_pct=x.contradiction_tolerance_pct;
 m.strategy_name=x.strategy;m.scope_kind=x.scope;
 double cost=updates*0.002+audit_n*0.01;
 m.eff_headroom_pct=x.probe_budget_ms>0?clampi((int)std::lround(
   100.0*(x.probe_budget_ms-cost)/x.probe_budget_ms),-100,100):0;
 int conflict_pct=sampled>0?(int)std::lround(100.0*m.conflicts/std::max(1,sampled)):0;
 m.within_budget=m.fine_ok&&m.untested_pct<=x.untested_cap&&
  m.accuracy_pct>=x.accuracy_target_pct&&cost<=x.probe_budget_ms&&
  (x.ops_budget==0||updates<=x.ops_budget)&&
  contradiction_pct<=x.contradiction_tolerance_pct&&
  conflict_pct<=x.conflict_cap_pct&&adapter_ok;
 std::vector<std::string> codes;
 if(updates>x.ops_budget&&x.ops_budget>0)codes.push_back("ops-over-budget");
 if(x.ops_budget==0&&updates>0)codes.push_back("ops-budget-zero");
 if(m.untested_pct>x.untested_cap)codes.push_back("untested-over-cap");
 if(conflict_pct>x.conflict_cap_pct)codes.push_back("conflict-pct-over-cap");
 if(contradiction_pct>x.contradiction_tolerance_pct)codes.push_back("contradiction-over-tolerance");
 if(m.accuracy_pct<x.accuracy_target_pct)codes.push_back("accuracy-below-target");
 if(m.trained_examples>0&&!x.allow_training)codes.push_back("training-not-allowed");
 if(x.adapters==0)codes.push_back("no-adapter-cap");
 if(!adapter_ok)codes.push_back("adapters-over-cap");
 if((x.mode=="readonly"||x.mode=="frozen")&&m.trained_examples>0)codes.push_back("frozen-trained");
 if(training_expected&&m.trained_examples==0)codes.push_back("training-not-observed");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.fine_ok)codes.push_back("fine-incomplete");
 if(!window_ok)codes.push_back("audit-window-over");
 if(x.drift_guard&&m.drift_checks==0)codes.push_back("drift-not-observed");
 if(x.snapshot_cycles>0&&m.snapshots_restored==0)codes.push_back("snapshot-not-observed");
 if(m.untested_pct>0)codes.push_back("untested-present");
 if(m.roundtrip_error_x1000>5)codes.push_back("roundtrip-error-high");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}
FineMetrics fine_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,FineMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 FineMetrics m=fine_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=fine_metrics(x);
 s.accuracy_pct=m.accuracy_pct;
 s.ops_generated=m.ops_generated;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&(m.trained_examples==0||x.allow_training==1);
 int w=0;
 if(x.sections>x.audit_window&&x.audit_window>0)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.accuracy_pct<x.accuracy_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.untested_pct>x.untested_cap)w++;
 if(x.adapters<1)w++;
 if(x.ops_budget==0)w++;
 if(x.cooldown_ms<=10)w++;
 if(x.audit_window==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.probe_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.accuracy_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.untested_pct<=x.untested_cap&&m.within_budget&&m.accuracy_pct>=x.accuracy_target_pct&&x.adapters>=1&&
   (m.trained_examples==0||x.allow_training==1);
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
 p.mode=in_list(mode,{"online","contextual","batch","hybrid","frozen","audit","readonly","custom"})?std::string(mode):"custom";
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"contestuale","contextual"},{"contextual","contextual"},{"sezioni","contextual"},{"sections","contextual"},
   {"online","online"},{"streaming","online"},{"batch","batch"},{"ibrido","hybrid"},{"hybrid","hybrid"},
   {"congelato","frozen"},{"frozen","frozen"},{"audit","audit"},
   {"sola lettura","readonly"},{"read-only","readonly"},{"readonly","readonly"}})
  if(has(t,k.first)){p.mode=k.second;signals++;break;}
 // strategy keywords; physical output is never inferred
 if(has(t,"drift")||has(t,"deriva")){p.strategy="drift";p.drift_guard=1;signals++;}
 else if(has(t,"sanitize")||has(t,"pulizia")||has(t,"contraddizioni")){p.strategy="sanitize";signals++;}
 else if(has(t,"shrinkage")||has(t,"adapter")||has(t,"sezioni")){p.strategy="shrinkage";signals++;}
 else if(has(t,"sgd")||has(t,"online")||has(t,"fine-tuning")||has(t,"fine tuning")||has(t,"teach")){p.strategy="sgd";signals++;}
 if(has(t,"profilo")||has(t,"profile")){p.scope="profile";signals++;}
 else if(has(t,"sezione")||has(t,"section")){p.scope="section";signals++;}
 else if(has(t,"globale")||has(t,"global")){p.scope="global";signals++;}
 else if(has(t,"completo")||has(t,"full")){p.scope="full";signals++;}
 if(p.mode=="frozen"||p.mode=="readonly")p.allow_training=0;
 if(has(t,"accendi")||has(t,"output fisico")||has(t,"physical output")||
    has(t,"dmx out")||has(t,"invia dmx")||has(t,"send dmx")||
    has(t,"trasmetti")||has(t,"transmit")){
  p.mode="readonly";p.allow_training=0;
  p.note="output non inferito: TX OFF, fine-tuning solo intent validati";signals++;}
 if(has(t,"senza training")||has(t,"no training")||has(t,"niente training")){
  p.allow_training=0;signals++;}
 if(has(t,"automatico")||has(t,"automatic")){p.drift_guard=1;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.accuracy_target_pct=80;p.conflict_cap_pct=5;p.lr_x1000=250;signals++;}
 if(has(t,"tour")||has(t,"multi-operatore")||has(t,"multi operator")){
  p.examples=360;p.adapters=6;p.ops_budget=4096;signals++;}
 double v=0;
 if(num_near(t,{"esempi","examples","feedback"},v)&&v>=16&&v<=480){p.examples=(int)v;signals++;}
 if(num_near(t,{"adapter","adapters"},v)&&v>=0&&v<=16){p.adapters=(int)v;signals++;}
 if(num_near(t,{"sezioni","sections"},v)&&v>=1&&v<=8){p.sections=(int)v;signals++;}
 if(num_near(t,{"lr","learning rate"},v)&&v>=10&&v<=1000){p.lr_x1000=(int)v;signals++;}
 if(num_near(t,{"epoche","epochs","passi"},v)&&v>=1&&v<=8){p.epochs=(int)v;signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="fine-"+slug(p.mode+"-"+p.strategy+"-"+p.scope);
 p.name=p.mode+" "+p.strategy+" "+p.scope+" fine-tune";
 p.tags={p.mode,p.strategy,p.scope};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("online sgd completo tour, chiedimi prima","online"));
 profiles_.back().id="fine-online-sgd";profiles_.back().name="Online SGD Fine-Tune";profiles_.back().favorite=true;
 add(generate("contestuale sezioni shrinkage adapter sezione","contextual"));
 profiles_.back().id="fine-contextual-shrinkage";profiles_.back().name="Contextual Shrinkage Fine-Tune";
 add(generate("audit sanitize pulizia contraddizioni preciso accurato","audit"));
 profiles_.back().id="fine-audit-sanitize";profiles_.back().name="Audit Sanitize Fine-Tune";profiles_.back().locked=true;
 add(generate("ibrido drift deriva automatico conferma","hybrid"));
 profiles_.back().id="fine-hybrid-drift";profiles_.back().name="Hybrid Drift Fine-Tune";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-online";templates_.back().name="Template Online SGD";templates_.back().locked=false;
 log("init 4 profili fine generati da descrizione");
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
  else if(op=="examples")c.examples=clampi(c.examples+num,16,480);
  else if(op=="accuracy-target")c.accuracy_target_pct=clampi(c.accuracy_target_pct+num,30,100);
  else if(op=="contradiction-tolerance")c.contradiction_tolerance_pct=clampi(c.contradiction_tolerance_pct+num,0,80);
  else if(op=="sections")c.sections=clampi(c.sections+num,1,8);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="adapters")c.adapters=clampi(c.adapters+num,0,16);
  else if(op=="epochs")c.epochs=clampi(c.epochs+num,1,8);
  else if(op=="probe-budget")c.probe_budget_ms=clampi(c.probe_budget_ms+num,10,2000);
  else if(op=="ops-budget")c.ops_budget=clampi(c.ops_budget+num,0,8192);
  else if(op=="lr")c.lr_x1000=clampi(c.lr_x1000+num,10,1000);
  else if(op=="snapshot-cycles")c.snapshot_cycles=clampi(c.snapshot_cycles+num,0,8);
  else if(op=="audit-window")c.audit_window=clampi(c.audit_window+num,0,4096);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="conflict-cap-pct")c.conflict_cap_pct=clampi(c.conflict_cap_pct+num,0,100);
  else if(op=="cooldown-ms")c.cooldown_ms=clampi(c.cooldown_ms+num,10,1000);
  else if(op=="sample")c.sample_pct=clampi(c.sample_pct+num,0,100);
  else if(op=="untested-cap")c.untested_cap=clampi(c.untested_cap+num,0,64);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="mode")c.mode=std::string(arg);
  else if(op=="strategy")c.strategy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="drift-guard")c.drift_guard=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-training")c.allow_training=num?1:0;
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
 for(auto&p:o)keys.push_back(sort_idx==1?p.examples:sort_idx==2?p.accuracy_target_pct:
  sort_idx==3?p.epochs:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.snapshot_cycles:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo fine");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.mode+"/"+p.strategy+"/"+p.scope]++;
  auto m=fine_metrics(p);
  if(p.sections>p.audit_window&&p.audit_window>0)o.push_back(p.id+": sezioni oltre audit window");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.accuracy_pct<p.accuracy_target_pct)o.push_back(p.id+": accuracy sotto accuracy-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom probe sotto il minimo");
  if(m.untested_pct>p.untested_cap)o.push_back(p.id+": scoperto oltre cap");
  if(p.adapters==0)o.push_back(p.id+": nessun adapter dichiarato");
  if(p.ops_budget==0&&m.ops_generated>0)o.push_back(p.id+": ops budget zero con training nel probe");
  if(m.wrong_calls>0)o.push_back(p.id+": esempi held-out errati nel probe");
  if(p.cooldown_ms<=10)o.push_back(p.id+": cooldown-ms al minimo (rate-limit aggressivo)");
  if(p.audit_window==0)o.push_back(p.id+": audit window zero");
  if(p.description.empty())o.push_back(p.id+": descrizione fine-tuning assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.probe_budget_ms>100)o.push_back(p.id+": probe budget oltre 100ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo mode/strategy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,mode,strategy,scope,examples,accuracy_target,contradiction_tolerance,sections,confidence_floor,adapters,epochs,probe_budget_ms,ops_budget,lr_x1000,snapshot_cycles,audit_window,confidence,accuracy,ops_generated,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.mode<<","<<p.strategy<<","<<p.scope<<","<<p.examples<<","<<p.accuracy_target_pct<<","<<p.contradiction_tolerance_pct<<","<<p.sections<<","<<p.confidence_floor_pct<<","<<p.adapters<<","<<p.epochs<<","<<p.probe_budget_ms<<","<<p.ops_budget<<","<<p.lr_x1000<<","<<p.snapshot_cycles<<","<<p.audit_window<<","<<p.confidence_pct<<","<<s.accuracy_pct<<","<<s.ops_generated<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# On-device fine-tuning (S28.06, synthetic feedback, TX OFF)\n\n| id | name | mode | strategy | valid | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.mode<<" | "<<p.strategy<<" | "<<s.accuracy_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili fine: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.mode<<"/"<<p.strategy<<"/"<<p.scope<<" ] examples "<<p.examples<<" accuracyTarget "<<p.accuracy_target_pct<<"% epochs "<<p.epochs<<" accuracy "<<s.accuracy_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.mode<<"|"<<p.strategy<<"|"<<p.scope
  <<"|"<<p.examples<<"|"<<p.accuracy_target_pct<<"|"<<p.contradiction_tolerance_pct<<"|"<<p.sections<<"|"<<p.confidence_floor_pct
  <<"|"<<p.adapters<<"|"<<p.epochs<<"|"<<p.probe_budget_ms<<"|"<<p.ops_budget<<"|"<<p.lr_x1000
  <<"|"<<p.snapshot_cycles<<"|"<<p.audit_window<<"|"<<p.confidence_pct<<"|"<<p.conflict_cap_pct<<"|"<<p.cooldown_ms
  <<"|"<<p.sample_pct<<"|"<<p.min_headroom_pct<<"|"<<p.untested_cap<<"|"<<p.drift_guard
  <<"|"<<p.confirm_required<<"|"<<p.allow_training<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.mode=t[3];p.strategy=t[4];p.scope=t[5];
  p.examples=std::stoi(t[6]);p.accuracy_target_pct=std::stoi(t[7]);p.contradiction_tolerance_pct=std::stoi(t[8]);
  p.sections=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.adapters=std::stoi(t[11]);
  if(v1){p.epochs=3;p.probe_budget_ms=16;p.ops_budget=4096;p.lr_x1000=350;
   p.snapshot_cycles=1;p.audit_window=512;p.confidence_pct=80;p.conflict_cap_pct=10;p.cooldown_ms=40;
   p.sample_pct=100;p.min_headroom_pct=10;p.untested_cap=16;p.drift_guard=1;
   p.confirm_required=1;p.allow_training=1;p.output_enabled=0;}
  else{p.epochs=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);
   p.ops_budget=std::stoi(t[14]);p.lr_x1000=std::stoi(t[15]);
   p.snapshot_cycles=std::stoi(t[16]);p.audit_window=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.conflict_cap_pct=std::stoi(t[19]);
   p.cooldown_ms=std::stoi(t[20]);p.sample_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.untested_cap=std::stoi(t[23]);
   p.drift_guard=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_training=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-FINEDEPTH-2\ntxOff=1\nintentOnly=1\nfineOnly=1\nmodelOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-FINEDEPTH-2"&&lines[0]!="LUMEN-FINEDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-FINEDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("fineOnly=",0)==0||l.rfind("modelOnly=",0)==0)continue;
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
 std::ostringstream o;o<<"finedepth: "<<profiles_.size()<<" profili fine (probe teach2 online/contextual/quality, feedback sintetico), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.mode<<"/"<<p.strategy<<" accuracyTarget "<<p.accuracy_target_pct
  <<"% adapters "<<p.adapters<<" accuracy "<<s.accuracy_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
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
  g.scope=g.scope=="section"?"full":"section";
  g.accuracy_target_pct=clampi(g.accuracy_target_pct+10,30,100);
  g.id="fine-"+slug(g.mode+"-"+g.strategy+"-tight");base=g.id;}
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
 auto s=stats(p.profile);auto m=fine_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima fine "<<p.profile.name<<" ["<<p.profile.mode<<"/"<<p.profile.strategy<<"/"<<p.profile.scope
  <<"] epochs "<<p.profile.epochs<<" examples "<<p.profile.examples
  <<" accuracy "<<m.accuracy_pct<<"% opsGenerated "<<m.ops_generated
  <<" correctCalls "<<m.correct_calls<<" untested_pct "<<m.untested_pct
  <<" examplesUsed "<<m.examples_used<<" headroom "<<m.eff_headroom_pct
  <<"% snapshotsRestored "<<m.snapshots_restored<<" strategy "<<m.strategy_name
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
  "; probe teach2 online/contextual/quality su feedback sintetico etichettato, pesi mai applicati a Director/ShowEngine, confirm richiesto, output OFF; apply scrive solo nel registry (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=fine_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.untested_pct>p->untested_cap){if(err)*err="stage rifiutato: scoperto oltre cap";return false;}
 if(m.trained_examples>0&&!p->allow_training){if(err)*err="stage rifiutato: training non consentito";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/fine/accuracy-target";return false;}
 if(m.accuracy_pct<p->accuracy_target_pct){if(err)*err="stage rifiutato: accuracy sotto accuracy-target";return false;}
 if(p->adapters<1){if(err)*err="stage rifiutato: nessun adapter dichiarato";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:fine:"+p->id+":scope"+p->scope+":txOff";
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
   "\",\"examples\":%d,\"accuracyTargetPct\":%d,\"contradictionTolerancePct\":%d,\"sections\":%d,"
   "\"confidenceFloorPct\":%d,\"adapters\":%d,\"epochs\":%d,\"probeBudgetMs\":%d,"
   "\"opsBudget\":%d,\"lrX1000\":%d,\"snapshotCycles\":%d,\"auditWindow\":%d,"
   "\"confidencePct\":%d,\"conflictCapPct\":%d,\"cooldownMs\":%d,\"samplePct\":%d,"
   "\"minHeadroomPct\":%d,\"untestedCap\":%d,\"driftGuard\":%d,\"confirmRequired\":%d,"
   "\"allowTraining\":%d,\"accuracyPct\":%d,\"opsGenerated\":%d,\"violations\":%d,",
   p.examples,p.accuracy_target_pct,p.contradiction_tolerance_pct,p.sections,
   p.confidence_floor_pct,p.adapters,p.epochs,p.probe_budget_ms,
   p.ops_budget,p.lr_x1000,p.snapshot_cycles,p.audit_window,
   p.confidence_pct,p.conflict_cap_pct,p.cooldown_ms,p.sample_pct,
   p.min_headroom_pct,p.untested_cap,p.drift_guard,p.confirm_required,
   p.allow_training,s.accuracy_pct,s.ops_generated,s.violations);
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
} // namespace lumen::finedepth

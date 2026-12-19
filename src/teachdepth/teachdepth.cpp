#include "lumen/teachdepth/teachdepth.hpp"
#include "lumen/teach/teach.hpp"
#include "lumen/teach2/active.hpp"
#include "lumen/teach2/contextual.hpp"
#include "lumen/teach2/online.hpp"
#include "lumen/teach2/quality.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <charconv>
#include <functional>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::teachdepth {
namespace {
std::string lower(std::string s){for(char&c:s)c=char(std::tolower((unsigned char)c));return s;}
bool has(std::string_view h,std::string_view n){
 if(n.empty())return true;
 if(n.size()>h.size())return false;
 char first=char(std::tolower((unsigned char)n[0]));
 for(size_t i=0;i+n.size()<=h.size();i++){
  if(std::tolower((unsigned char)h[i])!=first)continue;
  bool ok=true;
  for(size_t k=1;k<n.size();k++)
   if(std::tolower((unsigned char)h[i+k])!=std::tolower((unsigned char)n[k])){ok=false;break;}
  if(ok)return true;}
 return false;}
std::string esc(std::string_view s){std::string o;char b[4];for(unsigned char c:s){
 if(std::isalnum(c)||c=='-'||c=='_'||c=='.')o+=char(c);
 else{std::snprintf(b,sizeof b,"%%%02X",c);o+=b;}}return o;}
int hexv(char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;}
std::string unesc(std::string_view s){std::string o;o.reserve(s.size());
 for(size_t i=0;i<s.size();i++){
 if(s[i]=='%'&&i+2<s.size()&&hexv(s[i+1])>=0&&hexv(s[i+2])>=0){
  o+=char(hexv(s[i+1])*16+hexv(s[i+2]));i+=2;}
 else o+=s[i];}return o;}
void esc_into(std::string&o,std::string_view s){
 static const char* hex="0123456789ABCDEF";
 for(unsigned char c:s){if(std::isalnum(c)||c=='-'||c=='_'||c=='.')o+=char(c);
 else{o+='%';o+=hex[c>>4];o+=hex[c&15];}}}
void jesc_into(std::string&o,std::string_view s){char b[8];
 for(unsigned char c:s){if(c=='"'||c=='\\'){o+='\\';o+=char(c);}
 else if(c=='\n')o+="\\n";else if(c=='\t')o+="\\t";else if(c=='\r')o+="\\r";
 else if(c<0x20){std::snprintf(b,sizeof b,"\\u%04x",c);o+=b;}else o+=char(c);}}
std::vector<std::string> split(std::string_view s,char d){std::vector<std::string>o;size_t a=0;
 while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));
 if(p==std::string_view::npos)break;
 a=p+1;}return o;}
std::vector<std::string_view> split_sv(std::string_view s,char d){
 std::vector<std::string_view>o;size_t a=0;
 while(true){size_t p=s.find(d,a);o.push_back(s.substr(a,p==std::string_view::npos?p:p-a));
  if(p==std::string_view::npos)break;
  a=p+1;}return o;}
int stoi_sv(std::string_view v){int out=0;
 auto r=std::from_chars(v.data(),v.data()+v.size(),out);
 if(r.ec!=std::errc())throw std::invalid_argument("int");
 return out;}
std::string tags_str(const Profile&x){std::string o;for(size_t i=0;i<x.tags.size();i++){if(i)o+=",";o+=x.tags[i];}return o;}
bool fail(std::string*e,const char*m){if(e)*e=m;return false;}
bool mode_ok_fn(std::string_view k){return k=="online"||k=="contextual"
 ||k=="batch"||k=="frozen";}
bool policy_ok(std::string_view k){return k=="guarded"||k=="locked-down"
 ||k=="strict-quality"||k=="explore";}
const int kMemoryKb[]={256,512,1024,2048,4096,8192,16384,32768};
bool memory_ok(int r){for(int v:kMemoryKb)if(v==r)return true;return false;}
int snap_memory(int r,int steps){int i=3;for(int k=0;k<8;k++)if(kMemoryKb[k]==r)i=k;
 return kMemoryKb[std::clamp(i+steps,0,7)];}
std::string line_of(const Profile&x){std::string o;o.reserve(160+x.stream.size());
 o+="profile ";esc_into(o,x.id);o+=' ';esc_into(o,x.name);o+=' ';
 esc_into(o,x.mode);o+=' ';esc_into(o,x.policy);
 auto num=[&](int v){o+=' ';o+=std::to_string(v);};
 num(x.example_cap);num(x.memory_kb);num(x.deadline_ms);num(x.operators);
 num(x.contradiction_cap);num(x.context_cap);num(x.query_budget);
 num(x.source_count);num(x.noise_pct);num(x.drift_pct);
 num(x.confidence_pct);num(x.consent_flag);num(x.feedback_present);
 num(x.live_flag);num(x.output_enabled);
 num(x.locked?1:0);num(x.favorite?1:0);
 o+=' ';esc_into(o,tags_str(x));o+=' ';esc_into(o,x.note);
 o+=' ';esc_into(o,x.stream);return o;}
bool parse_line(const std::vector<std::string_view>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:23u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.mode=unesc(t[i++]);
 if(v1){x.example_cap=stoi_sv(t[i++]);x.memory_kb=stoi_sv(t[i++]);
  x.deadline_ms=stoi_sv(t[i++]);x.operators=stoi_sv(t[i++]);return true;}
 x.policy=unesc(t[i++]);x.example_cap=stoi_sv(t[i++]);
 x.memory_kb=stoi_sv(t[i++]);x.deadline_ms=stoi_sv(t[i++]);
 x.operators=stoi_sv(t[i++]);x.contradiction_cap=stoi_sv(t[i++]);
 x.context_cap=stoi_sv(t[i++]);x.query_budget=stoi_sv(t[i++]);
 x.source_count=stoi_sv(t[i++]);x.noise_pct=stoi_sv(t[i++]);
 x.drift_pct=stoi_sv(t[i++]);x.confidence_pct=stoi_sv(t[i++]);
 x.consent_flag=stoi_sv(t[i++]);x.feedback_present=stoi_sv(t[i++]);
 x.live_flag=stoi_sv(t[i++]);x.output_enabled=stoi_sv(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);if(i<t.size())x.stream=unesc(t[i++]);return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.mode+"|"+x.policy
 +"|"+std::to_string(x.example_cap)+"|"+std::to_string(x.memory_kb)
 +"|"+std::to_string(x.deadline_ms)+"|"+std::to_string(x.operators)
 +"|"+std::to_string(x.live_flag)+"|"+x.stream;}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 // Cache key excludes cheap post-adjusted fields (deadline/
 // operators/noise/drift/confidence): derivation is the teach2
 // probe, finish() recomputes est/load/warnings/score/safety.
 std::string key=x.mode+"|"+x.policy+"|"+std::to_string(x.example_cap)
  +"|"+std::to_string(x.memory_kb)
  +"|"+std::to_string(x.contradiction_cap)
  +"|"+std::to_string(x.context_cap)+"|"+std::to_string(x.query_budget)
  +"|"+std::to_string(x.source_count)
  +"|"+std::to_string(x.consent_flag)+"|"+std::to_string(x.feedback_present)
  +"|"+std::to_string(x.live_flag)+"|"+std::to_string(x.output_enabled)
  +"|"+x.stream;
 auto finish=[&](Stats st){
  st.degraded=st.parse_errors>0||st.quality_errors>0||!st.caps_ok
   ||st.budget_pct>80||x.noise_pct>65||st.drift_alarm
   ||(x.mode!="frozen"&&st.example_count==0);
  st.est_update_us=x.mode=="frozen"?50:int(std::lround(
   (60.0+st.example_count*24.0/std::max(1,x.operators))
   *(100+std::clamp(x.noise_pct,0,80)+std::clamp(x.drift_pct,0,100))/100.0));
  st.load_pct=std::clamp(x.noise_pct+st.budget_pct/4
   +(st.est_update_us>10000?10:0),0,100);
  st.valid=st.mode_ok=st.parse_errors==0&&!st.awaiting_feedback
   &&!st.consent_blocked&&st.caps_ok
   &&(x.mode=="frozen"||st.applied_count>0);
  st.safety_ok=st.mode_ok&&x.output_enabled==0&&x.consent_flag!=0
   &&x.source_count>=1&&x.confidence_pct>=50&&st.est_update_us<=10000
   &&x.mode!="frozen"&&x.policy!="locked-down"
   &&st.contradictions==0&&st.quality_errors==0&&!st.abstain;
  if(!st.drift_alarm)st.drift_state=x.drift_pct>70?"drift-watch":"stable";
  st.state=st.consent_blocked?"consent-blocked"
   :st.awaiting_feedback?"awaiting-feedback"
   :st.parse_errors>0?"parse-error"
   :x.mode=="frozen"?"frozen"
   :st.abstain?"abstain"
   :st.degraded?"degraded":"ready";
  st.code=st.awaiting_feedback?"no-feedback"
   :st.consent_blocked?"no-consent"
   :st.parse_errors>0?"parse-error"
   :x.mode=="frozen"?"frozen"
   :st.degraded?"quality-caps":"registry-only";
  st.warnings=st.parse_errors+st.quality_errors;
  if(st.degraded)st.warnings++;
  if(st.budget_pct>80)st.warnings++;
  if(st.est_update_us>10000)st.warnings++;
  if(x.drift_pct>85)st.warnings++;
  if(x.source_count==0)st.warnings++;
  if(x.noise_pct>65)st.warnings++;
  if(x.live_flag==0&&x.mode!="frozen")st.warnings++;
  if(x.policy=="locked-down")st.warnings++;
  if(st.contradictions>0)st.warnings++;
  if(st.example_count==0&&x.mode!="frozen")st.warnings++;
  double sc=100;
  if(st.consent_blocked)sc-=55;
  if(st.awaiting_feedback)sc-=45;
  if(st.parse_errors>0)sc-=40;
  if(st.quality_errors>0)sc-=std::min(30,st.quality_errors*10);
  if(st.degraded)sc-=10;
  if(st.budget_pct>80)sc-=10;else if(st.budget_pct>50)sc-=5;
  if(st.est_update_us>10000)sc-=15;else if(st.est_update_us>5000)sc-=5;
  if(x.confidence_pct<50)sc-=12;
  if(x.drift_pct>85)sc-=10;else if(x.drift_pct>70)sc-=5;
  if(x.source_count==0)sc-=4;
  if(!st.safety_ok)sc-=20;
  sc-=std::min(15,st.warnings*3);
  st.score=int(std::clamp(std::lround(sc),0L,100L));
  st.grade=st.score>=90?"A":st.score>=75?"B":st.score>=60?"C":st.score>=40?"D":"F";
  return st;};
 auto hit=cache.find(key);if(hit!=cache.end())return finish(hit->second);
 Stats st;st.active=x.policy;st.stream_bytes=int(x.stream.size());
 st.awaiting_feedback=x.mode!="frozen"&&x.feedback_present==0;
 // Real teach/teach2 derivation from declared corrections
 // (registry/model only: synthetic/declared, never applied).
 std::vector<teach::PreferenceExample> examples;
 std::set<std::string> kinds,sections;int parse_errors=0;
 auto pct=[&](const std::string&v,int&out){try{out=std::stoi(v);}catch(...){return false;}
  return out>=0&&out<=100;};
 if(!x.stream.empty()){int idx=0;for(auto&tok:split(x.stream,';')){
  if(tok.empty())continue;
  idx++;
  auto f=split(tok,':');int en=0,wa=0,sa=0,in=0,mo=0,sb=0;
  if(f.size()<9||!pct(f[2],en)||!pct(f[3],wa)||!pct(f[4],sa)
     ||!pct(f[5],in)||!pct(f[6],mo)||!pct(f[7],sb)){parse_errors++;continue;}
  teach::PreferenceExample ex;ex.id="ex"+std::to_string(idx);
  ex.profileId="teachdepth";ex.operatorPseudonym=f[8].empty()?"op":f[8];
  ex.sessionId="probe";ex.timestamp=idx;ex.provenanceId="declared";
  ex.context.v={en/100.0,en/200.0,0.5,en/100.0,0.2,0.6};
  ex.context.section=f[1];ex.context.genre="declared";
  ex.sceneA.v.fill(0.5);ex.sceneA.v[0]=wa/100.0;ex.sceneA.v[1]=sa/100.0;
  ex.sceneA.v[2]=in/100.0;ex.sceneA.v[3]=sa/100.0;ex.sceneA.v[4]=mo/100.0;
  ex.sceneA.v[5]=mo/100.0;ex.sceneA.v[7]=sb/100.0;ex.sceneA.v[10]=sa/100.0;
  if(f[0]=="accept"){ex.source=teach::FeedbackSource::ApprovedScene;ex.labelA=1;}
  else if(f[0]=="reject"){ex.source=teach::FeedbackSource::RejectedScene;ex.labelA=0;}
  else if(f[0]=="rating"){ex.source=teach::FeedbackSource::Rating;ex.rating=in/100.0;}
  else if(f[0]=="edit"||f[0]=="pair"){
   auto b=ex.sceneA;
   if(f[0]=="edit"){b.v[1]=std::clamp(b.v[1]+0.15,0.0,1.0);
    b.v[2]=std::clamp(b.v[2]+0.10,0.0,1.0);b.v[7]=std::clamp(b.v[7]-0.20,0.0,1.0);
    ex.source=teach::FeedbackSource::EditDelta;ex.chosen=1;}
   else{b.v[1]=std::clamp(b.v[1]-0.20,0.0,1.0);
    ex.source=teach::FeedbackSource::PairwiseChoice;ex.chosen=0;}
   ex.sceneB=b;}
  else{parse_errors++;continue;}
  std::string verr;if(!ex.valid(&verr)){parse_errors++;continue;}
  kinds.insert(f[0]);sections.insert(f[1]);examples.push_back(ex);}}
 teach::FeedbackCollector collector;int dup_rejected=0;
 for(auto&ex:examples)if(!collector.add(ex))dup_rejected++;
 auto audit=teach2::auditFeedback(collector.examples());
 teach2::SanitizeOptions so;so.dropDuplicates=true;
 so.dropContradictions=(x.policy=="strict-quality");
 so.contradictionWeight=0.25;so.applyTrust=true;
 auto clean=teach2::sanitizeFeedback(collector.examples(),audit,so);
 teach::StyleProfile prior;prior.id="teachdepth-prior";prior.name="Prior";
 prior.weights={0.4,0.3,0.2,0.1,0.1,0.0,0.0,-0.6,0.0,0.0,0.1,0.0};
 prior.constraints.maxStrobe=0.75;prior.constraints.maxIntensity=0.95;
 auto weights0=teach::AdapterWeights::fromProfile(prior);
 teach2::OnlineStats os;bool drift_alarm=false;int applied=0;
 teach::AdapterWeights learned=weights0;
 if(x.mode=="contextual"){
  teach2::ContextualAdapters ca(weights0);
  if(x.policy=="locked-down")ca.setFrozen(true);
  for(auto&ex:clean.examples){auto r=ca.update(ex);
   if(r.applied)applied++;
   drift_alarm=drift_alarm||r.driftAlarm;}
  os=ca.globalStats();learned=ca.weightsFor("chorus");}
 else{
  teach2::OnlineLearner learner(weights0);
  if(x.mode=="frozen"||x.policy=="locked-down")learner.setFrozen(true);
  auto br=learner.updateBatch(clean.examples);
  applied=int(br.applied);drift_alarm=br.driftAlarm;
  os=learner.stats();learned=learner.weights();}
 std::vector<teach::SceneFeatures> labeled;
 for(auto&ex:clean.examples)labeled.push_back(ex.sceneA);
 std::vector<teach2::Candidate> cands;
 for(size_t i=0;i<clean.examples.size()&&i<24;i++){
  teach2::Candidate c;c.id="cand"+std::to_string(i);
  c.scene=clean.examples[i].sceneA;c.context=clean.examples[i].context;
  cands.push_back(c);}
 teach2::QueryConfig qc;qc.budget=size_t(std::clamp(x.query_budget/4,1,10));
 auto picks=teach2::selectQueries(learned,&prior,cands,labeled,qc);
 teach::SceneFeatures probe;probe.v.fill(0.5);
 probe.v[0]=0.8;probe.v[1]=0.7;probe.v[2]=0.65;probe.v[7]=0.1;
 teach::ShowContext pctx;pctx.v={0.7,0.35,0.5,0.7,0.2,0.6};
 pctx.section="chorus";
 auto dec=teach2::decide(learned,&prior,probe,pctx,labeled);
 st.example_count=int(examples.size());
 st.applied_count=applied;
 st.unapplied_count=st.example_count-applied;
 st.clean_count=int(clean.examples.size());
 st.unique_sources=int(kinds.size());
 st.query_picks=int(picks.size());
 st.quality_errors=int(audit.invalid+audit.duplicatePairs.size()
  +audit.contradictions.size())+dup_rejected;
 st.accuracy_pct=int(std::lround(100.0*os.accuracy));
 st.loss_x1000=int(std::lround(1000.0*os.meanLoss));
 st.weight_norm_x100=int(std::lround(100.0*learned.norm()));
 st.decision=teach2::toString(dec.decision);
 st.abstain=(dec.decision==teach2::Decision::Abstain)
  ||x.mode=="frozen"||st.example_count==0;
 st.drift_state=drift_alarm?"drift-alarm":(x.drift_pct>70?"drift-watch":"stable");
 st.memory_used_kb=int(x.stream.size()/1024)+st.example_count*2+16;
 st.parse_errors=parse_errors;
 st.contradictions=int(audit.contradictions.size());
 st.drift_alarm=drift_alarm;
 bool caps_ok=st.example_count<=x.example_cap
  &&int(audit.contradictions.size())<=x.contradiction_cap
  &&(x.source_count==0||st.unique_sources<=x.source_count)
  &&int(sections.size())<=x.context_cap
  &&st.memory_used_kb<=x.memory_kb&&parse_errors==0;
 st.caps_ok=caps_ok;
 st.budget_pct=x.memory_kb>0?int(std::clamp(std::lround(
  100.0*st.memory_used_kb/x.memory_kb),0L,100L)):100;
 st.consent_blocked=st.example_count>0&&x.consent_flag==0;
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,st);return finish(st);}

bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!mode_ok_fn(x.mode))return fail(e,"mode sconosciuto (online/contextual/batch/frozen)");
 if(!policy_ok(x.policy))
  return fail(e,"policy sconosciuta (guarded/strict-quality/explore/locked-down)");
 if(x.example_cap<8||x.example_cap>512)return fail(e,"example cap fuori range 8..512");
 if(!memory_ok(x.memory_kb))
  return fail(e,"memory cap fuori set dichiarato (256,512,1024,2048,4096,8192,16384,32768) KB");
 if(x.deadline_ms<0||x.deadline_ms>30000)
  return fail(e,"deadline fuori range 0..30000 ms");
 if(x.operators<1||x.operators>16)return fail(e,"operators fuori range 1..16");
 if(x.contradiction_cap<0||x.contradiction_cap>7)return fail(e,"contradiction cap fuori range 0..7");
 if(x.context_cap<1||x.context_cap>64
    ||(x.context_cap&(x.context_cap-1))!=0)
  return fail(e,"context cap fuori range 1..64 o non potenza di due");
 if(x.query_budget<1||x.query_budget>60)return fail(e,"query budget fuori range 1..60");
 if(x.source_count<0||x.source_count>8)return fail(e,"source count fuori range 0..8");
 if(x.stream.size()>8192)return fail(e,"stream oltre 8192 caratteri nel modello registry");
 if(x.noise_pct<0||x.noise_pct>80)return fail(e,"noise dichiarato fuori range 0..80");
 if(x.drift_pct<0||x.drift_pct>100)return fail(e,"drift dichiarato fuori range 0..100");
 if(x.confidence_pct<0||x.confidence_pct>100)
  return fail(e,"confidenza dichiarata fuori range 0..100");
 if((x.consent_flag!=0&&x.consent_flag!=1)
    ||(x.feedback_present!=0&&x.feedback_present!=1)
    ||(x.live_flag!=0&&x.live_flag!=1))
  return fail(e,"flag consent/feedback/live devono essere 0|1");
 if(x.mode=="frozen"&&x.live_flag!=0)
  return fail(e,"frozen: live learning deve essere 0 nel modello registry");
 if(x.mode=="contextual"&&x.context_cap<4)
  return fail(e,"contextual richiede context cap >=4 nel modello registry");
 if(x.mode=="batch"&&x.deadline_ms==0)
  return fail(e,"batch: deadline deve essere >0 nel modello registry");
 if(x.policy=="locked-down"&&x.example_cap>64)
  return fail(e,"locked-down: example cap max 64 nel modello registry");
 if(x.live_flag==1&&x.feedback_present==0&&x.mode!="frozen")
  return fail(e,"live learning dichiarato richiede feedback nel modello registry");
 if(x.output_enabled!=0)
  return fail(e,"output_enabled deve restare 0 (TX OFF interlock)");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="teach-online-live";a.name="Live online guardato";
 a.mode="online";a.policy="guarded";a.example_cap=128;a.memory_kb=2048;
 a.deadline_ms=12000;a.operators=4;a.contradiction_cap=2;a.context_cap=8;
 a.query_budget=20;a.source_count=5;a.noise_pct=2;
 a.drift_pct=35;a.confidence_pct=90;
 a.stream="accept:chorus:80:85:75:70:60:10:op1;accept:verse:45:80:60:55:35:5:op1;edit:chorus:85:70:55:60:70:45:op1;reject:drop:95:30:95:90:90:85:op1;accept:bridge:35:90:65:45:25:0:op2;pair:chorus:75:82:72:68:55:12:op2;rating:verse:50:78:62:58:40:8:op2;accept:intro:25:88:58:40:20:0:op1;reject:chorus:80:25:90:85:80:70:op2;edit:drop:90:65:50:65:75:55:op1;accept:chorus:65:68:58:55:40:18:op2;accept:outro:30:84:60:42:22:2:op1";
 a.favorite=true;a.tags={"concert","online"};
 a.note="seed demo, correzioni dichiarate/sintetiche, pesi mai applicati";
 Profile b;b.id="teach-contextual-theatre";b.name="Teatro contextual";
 b.mode="contextual";b.policy="strict-quality";b.example_cap=128;b.memory_kb=1024;
 b.deadline_ms=8000;b.operators=2;b.contradiction_cap=3;b.context_cap=8;
 b.query_budget=12;b.source_count=5;b.noise_pct=3;
 b.drift_pct=45;b.confidence_pct=88;
 b.stream="accept:verse:40:92:45:50:20:0:op1;accept:chorus:60:88:55:60:30:2:op1;edit:bridge:35:75:70:55:40:20:op1;reject:verse:45:30:85:80:70:60:op2;rating:intro:20:90:40:45:15:0:op2;accept:outro:25:94:48:46:18:0:op1;pair:chorus:58:70:40:48:45:15:op2;accept:bridge:38:89:50:52:24:1:op1";
 b.tags={"theatre","contextual"};
 Profile c;c.id="teach-frozen-club";c.name="Club frozen locked";
 c.mode="frozen";c.policy="locked-down";c.example_cap=64;c.memory_kb=256;
 c.deadline_ms=0;c.operators=1;c.contradiction_cap=0;c.context_cap=4;
 c.query_budget=12;c.source_count=3;c.noise_pct=8;
 c.live_flag=0;c.drift_pct=55;c.confidence_pct=70;
 c.stream="accept:drop:95:55:85:80:85:35:op1;reject:drop:95:50:95:95:95:90:op1;edit:chorus:85:60:75:75:80:60:op2;accept:chorus:80:62:78:72:70:25:op2";
 c.tags={"club","frozen"};
 profiles_={a,b,c};
 Profile tt=a;tt.id="tpl-online";tt.name="Online teach";templates_.push_back(tt);
 tt=b;tt.id="tpl-contextual";tt.name="Contextual teach";templates_.push_back(tt);
 tt=c;tt.id="tpl-frozen";tt.name="Frozen teach";templates_.push_back(tt);
 log("seed demo (TX OFF)");}


const Profile* Registry::find(std::string_view id)const{
 for(auto&x:profiles_)if(x.id==id)return &x;
 return nullptr;}
Profile* Registry::find_mut(std::string_view id){
 for(auto&x:profiles_)if(x.id==id)return &x;
 return nullptr;}
bool Registry::upsert(Profile x,std::string*e){if(!validate(x,e))return false;
 if(auto*q=find_mut(x.id)){if(q->locked&&!(x==*q))return fail(e,"profilo bloccato (locked)");
  *q=std::move(x);}else profiles_.push_back(std::move(x));
 log("upsert");return true;}
bool Registry::remove(std::string_view id,std::string*e){auto*q=find_mut(id);
 if(!q)return fail(e,"profilo non trovato");
 if(q->locked)return fail(e,"profilo bloccato (locked)");
 profiles_.erase(std::remove_if(profiles_.begin(),profiles_.end(),
  [&](const Profile&x){return x.id==id;}),profiles_.end());log("remove");return true;}
bool Registry::duplicate(std::string_view id,std::string nid,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(find(nid))return fail(e,"id duplicato");
 Profile x=*q;x.id=nid;x.name+=" copy";x.locked=false;
 return upsert(std::move(x),e);}
bool Registry::rename(std::string_view id,std::string name,std::string*e){
 auto*q=find_mut(id);if(!q)return fail(e,"profilo non trovato");
 if(q->locked)return fail(e,"profilo bloccato (locked)");
 if(name.empty())return fail(e,"nome vuoto");
 q->name=std::move(name);log("rename");return true;}
bool Registry::move(std::string_view id,int delta,std::string*e){
 int i=-1;for(int k=0;k<(int)profiles_.size();k++)if(profiles_[k].id==id)i=k;
 if(i<0)return fail(e,"profilo non trovato");
 int j=std::clamp(i+delta,0,(int)profiles_.size()-1);
 Profile x=profiles_[i];profiles_.erase(profiles_.begin()+i);
 profiles_.insert(profiles_.begin()+j,x);log("move");return true;}
bool Registry::set_locked(std::string_view id,bool v,std::string*e){
 auto*q=find_mut(id);if(!q)return fail(e,"profilo non trovato");q->locked=v;log("lock");return true;}
bool Registry::set_favorite(std::string_view id,bool v,std::string*e){
 auto*q=find_mut(id);if(!q)return fail(e,"profilo non trovato");q->favorite=v;log("favorite");return true;}
bool Registry::set_note(std::string_view id,std::string note,std::string*e){
 auto*q=find_mut(id);if(!q)return fail(e,"profilo non trovato");
 if(q->locked)return fail(e,"profilo bloccato (locked)");
 q->note=std::move(note);log("note");return true;}
BatchResult Registry::batch(const std::vector<std::string>&ids,std::string_view op,
                            std::string_view arg,int num){BatchResult r;
 std::set<std::string> seen;
 for(auto&id:ids){if(!seen.insert(id).second)continue;
  auto*q=find_mut(id);
  if(!q){r.missing++;continue;}
  bool unlock_op=(op=="unlock"||op=="lock"||op=="favorite"||op=="unfavorite");
  if(q->locked&&!unlock_op){r.skipped_locked++;continue;}
  bool ok=true;
  auto delta=[&](int&field,int lo,int hi){int old=field;
      int v=std::clamp(field+num,lo,hi);field=v;
      ok=v!=old&&validate(*q);if(!ok)field=old;};
  if(op=="delete")ok=remove(id);
  else if(op=="favorite")q->favorite=true;
  else if(op=="unfavorite")q->favorite=false;
  else if(op=="lock")q->locked=true;
  else if(op=="unlock")q->locked=false;
  else if(op=="add-tag"){if(std::find(q->tags.begin(),q->tags.end(),arg)==q->tags.end()
      &&q->tags.size()<16)q->tags.emplace_back(arg);else ok=false;}
  else if(op=="remove-tag"){auto it=std::find(q->tags.begin(),q->tags.end(),arg);
      if(it!=q->tags.end())q->tags.erase(it);else ok=false;}
  else if(op=="prefix-name")q->name=std::string(arg)+q->name;
  else if(op=="examplecap")delta(q->example_cap,8,512);
  else if(op=="memorykb"){int old=q->memory_kb;
      int v=snap_memory(old,num);q->memory_kb=v;
      ok=v!=old&&validate(*q);if(!ok)q->memory_kb=old;}
  else if(op=="deadline")delta(q->deadline_ms,0,30000);
  else if(op=="operators")delta(q->operators,1,16);
  else if(op=="contradictioncap")delta(q->contradiction_cap,0,7);
  else if(op=="contextcap"){int old=q->context_cap;int v=old;for(int k=0;k<num;k++)v*=2;for(int k=0;k<-num;k++)v/=2;v=std::clamp(v,1,64);q->context_cap=v;ok=v!=old&&validate(*q);if(!ok)q->context_cap=old;}
  else if(op=="querybudget")delta(q->query_budget,1,60);
  else if(op=="sources")delta(q->source_count,0,8);
  else if(op=="noise")delta(q->noise_pct,0,80);
  else if(op=="drift")delta(q->drift_pct,0,100);
  else if(op=="confidence")delta(q->confidence_pct,0,100);
  else if(op=="mode"){Profile cand=*q;cand.mode=std::string(arg);
      ok=mode_ok_fn(arg)&&q->mode!=arg&&validate(cand);
      if(ok)q->mode=std::string(arg);}
  else if(op=="policy"){Profile cand=*q;cand.policy=std::string(arg);
      ok=policy_ok(arg)&&q->policy!=arg&&validate(cand);
      if(ok)q->policy=std::string(arg);}
  else ok=false;
  if(ok)r.changed++;}
 log("batch "+std::string(op));return r;}
std::vector<Profile> Registry::search(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{std::vector<Profile>o;
 std::string needle=lower(std::string(text));
 for(auto&x:profiles_){if(fav&&!x.favorite)continue;
  if(locked&&!x.locked)continue;
  if(!tag.empty()&&std::find(x.tags.begin(),x.tags.end(),tag)==x.tags.end())continue;
  if(!needle.empty()&&!has(x.id,needle)&&!has(x.name,needle)
     &&!has(x.mode,needle)&&!has(x.policy,needle)
     &&!has(tags_str(x),needle)&&!has(x.note,needle)
     &&!has(x.stream,needle))continue;
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].example_cap;break;case 2:k=st.example_count;break;
    case 3:k=st.score;break;case 4:k=o[i].memory_kb;break;
    case 5:k=st.est_update_us;break;default:k=0;}
   keys.emplace_back(k,i);}
  std::sort(keys.begin(),keys.end(),[&](auto&a,auto&b){
   return desc?a.first>b.first:a.first<b.first;});
  std::vector<Profile> sorted;sorted.reserve(o.size());
  for(auto&k:keys)sorted.push_back(std::move(o[k.second]));
  o=std::move(sorted);}
 else if(desc)std::reverse(o.begin(),o.end());
 return o;}
std::vector<std::string> Registry::diagnostics()const{std::vector<std::string>o;
 std::set<std::string> names;std::set<std::string> combos;
 for(auto&x:profiles_){auto s=stats(x);
  if(s.consent_blocked)o.push_back(x.id+": consenso operatore non dichiarato (intent bloccato)");
  if(s.awaiting_feedback)o.push_back(x.id+": nessun feedback collector dichiarato (awaiting-feedback)");
  if(s.degraded)o.push_back(x.id+": teach degradato (parse/quality/caps/memory)");
  if(s.quality_errors>0)o.push_back(x.id+": feedback duplicato/contraddittorio/invalido (audit teach2)");
  if(x.memory_kb>8192)o.push_back(x.id+": memory cap >8192KB (storico pesante)");
  if(s.abstain&&x.mode!="frozen")o.push_back(x.id+": decide() astensione (poca evidenza o cap violato)");
  if(x.stream.empty())o.push_back(x.id+": stream correzioni vuoto");
  if(s.example_count==0&&x.mode!="frozen")o.push_back(x.id+": nessuna correzione dichiarata per il mode");
  if(s.est_update_us>10000)o.push_back(x.id+": update stimato >10ms (dichiarato, non misurato)");
  if(s.budget_pct>80)o.push_back(x.id+": memory cap usato >80%");
  if(x.drift_pct>85)o.push_back(x.id+": drift dichiarato >85%");
  if(x.source_count==0)o.push_back(x.id+": nessuna sorgente feedback dichiarata");
  if(x.confidence_pct<50)o.push_back(x.id+": confidenza <50% (stage bloccato)");
  if(!s.safety_ok)o.push_back(x.id+": safety gate teach non verificato");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");
  if(!combos.insert(x.mode+"/"+x.policy+"/"+std::to_string(x.example_cap)).second)
   o.push_back(x.id+": combo mode/policy/example-cap duplicata nel registry");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::string o;
 o.reserve(128+profiles_.size()*160);
 if(fmt==1)o+="id,name,mode,policy,example_cap,memory_kb,deadline_ms,operators,contradiction_cap,context_cap,state,active,example_count,degraded,awaiting_feedback,mode_ok,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o+="| id | name | mode | example_cap | state | grade |\n|---|---|---|---|---|---|\n";
 else o+="TEACHDEPTH REPORT (registry, intent only, teach/teach2 collector/audit/online/query/decide reali, no output, TX OFF)\n";
 for(auto&x:profiles_){auto st=stats(x);
  if(fmt==1){o+=x.id;o+=',';o+=x.name;o+=',';o+=x.mode;o+=',';
   o+=x.policy;
   auto num=[&](int v){o+=',';o+=std::to_string(v);};
   num(x.example_cap);num(x.memory_kb);num(x.deadline_ms);num(x.operators);
   num(x.contradiction_cap);num(x.context_cap);
   o+=',';o+=st.state;o+=',';o+=st.active;
   num(st.example_count);num(st.degraded?1:0);num(st.awaiting_feedback?1:0);
   num(st.mode_ok?1:0);num(st.score);
   o+=',';o+=st.grade;num(x.locked?1:0);num(x.favorite?1:0);
   o+=',';o+=tags_str(x);o+='\n';}
  else if(fmt==2){o+="| ";o+=x.id;o+=" | ";o+=x.name;o+=" | ";o+=x.mode;
   o+=" | ";o+=std::to_string(x.example_cap);o+=" | ";o+=st.state;
   o+=" | ";o+=st.grade;o+=" |\n";}
  else{o+=x.id;o+=' ';o+=x.name;o+=" mode=";o+=x.mode;
   o+=" policy=";o+=x.policy;
   o+=" examplecap=";o+=std::to_string(x.example_cap);
   o+=" memorykb=";o+=std::to_string(x.memory_kb);
   o+=" deadline=";o+=std::to_string(x.deadline_ms);
   o+=" operators=";o+=std::to_string(x.operators);
   o+=" contradictioncap=";o+=std::to_string(x.contradiction_cap);
   o+=" contextcap=";o+=std::to_string(x.context_cap);
   o+=" state=";o+=st.state;o+=" active=";o+=st.active;
   o+=" example_count=";o+=std::to_string(st.example_count);
   o+=" degraded=";o+=std::to_string(st.degraded?1:0);
   o+=" awaitingFeedback=";o+=std::to_string(st.awaiting_feedback?1:0);
   o+=" modeOk=";o+=std::to_string(st.mode_ok?1:0);
   o+=" score=";o+=std::to_string(st.score);o+=st.grade;
   if(x.locked)o+=" locked";
   if(st.consent_blocked)o+=" LICENSE-BLOCKED";
   o+='\n';}}
 return o;}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-TEACHDEPTH-2\n";
 o<<"safety txOff=1 intentOnly=1 registryOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-TEACHDEPTH-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split_sv(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-TEACHDEPTH-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-TEACHDEPTH-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-TEACHDEPTH-2"))
  return fail(e,"header codec non riconosciuto");
 i++;Registry tmp;tmp.profiles_.clear();tmp.templates_.clear();tmp.saved_.clear();
 for(;i<lines.size();i++){auto&t=lines[i];
  if(t.empty()||t=="end")continue;
  auto tok=split_sv(t,' ');
  if(tok[0]=="safety")continue;
  if(tok[0]=="profile"||tok[0]=="template"){Profile x;
   if(!parse_line(tok,x,v1)||!validate(x,e))return fail(e,"riga profilo non valida");
   (tok[0]=="profile"?tmp.profiles_:tmp.templates_).push_back(std::move(x));}
  else if(tok[0]=="saved"&&tok.size()>=3)tmp.saved_.emplace_back(unesc(tok[1]),unesc(tok[2]));
  else if(tok[0]=="teach-excluded"&&tok.size()>=2)tmp.teach_excluded_.push_back(unesc(tok[1]));
  else return fail(e,"riga codec sconosciuta");}
 std::set<std::string> ids;for(auto&x:tmp.profiles_)if(!ids.insert(x.id).second)
  return fail(e,"id duplicati nel codec");
 profiles_=std::move(tmp.profiles_);templates_=std::move(tmp.templates_);
 saved_=std::move(tmp.saved_);
 teach_excluded_=std::move(tmp.teach_excluded_);
 staged_.clear();log("decode");return true;}
bool Registry::import_policy(std::string_view data,int policy,std::string*e,BatchResult*counts){
 Registry tmp;if(!tmp.decode(data,e))return false;BatchResult r;
 if(policy==0){for(auto&x:tmp.profiles_)if(find(x.id))return fail(e,"conflitto id (policy reject)");}
 for(auto x:tmp.profiles_){auto*q=find_mut(x.id);
  if(!q){profiles_.push_back(x);r.changed++;continue;}
  if(policy==1){r.missing++;continue;}
  if(policy==2){if(q->locked){r.skipped_locked++;continue;}*q=x;r.changed++;continue;}
  if(policy==3){std::string base=x.id+"-imported";x.id=base;int k=2;
   while(find(x.id))x.id=base+std::to_string(k++);
   x.locked=false;profiles_.push_back(x);r.changed++;continue;}
  r.missing++;}
 if(counts)*counts=r;
 log("import");return true;}
bool Registry::add_template_from(std::string_view pid,std::string tid,std::string name,std::string*e){
 auto*q=find(pid);if(!q)return fail(e,"profilo non trovato");
 for(auto&t:templates_)if(t.id==tid)return fail(e,"template duplicato");
 Profile t=*q;t.id=tid;t.name=name;t.locked=false;templates_.push_back(t);
 log("template-add");return true;}
bool Registry::rename_template(std::string_view tid,std::string name,std::string*e){
 for(auto&t:templates_)if(t.id==tid){if(name.empty())return fail(e,"nome vuoto");
  t.name=std::move(name);return true;}return fail(e,"template non trovato");}
bool Registry::remove_template(std::string_view tid,std::string*e){
 auto n=templates_.size();templates_.erase(std::remove_if(templates_.begin(),templates_.end(),
  [&](const Profile&t){return t.id==tid;}),templates_.end());
 return templates_.size()!=n?true:fail(e,"template non trovato");}
bool Registry::instantiate_template(std::string_view tid,std::string id,std::string name,std::string*e){
 for(auto&t:templates_)if(t.id==tid){Profile x=t;x.id=id;x.name=name;x.locked=false;
  if(find(id))return fail(e,"id duplicato");
  return upsert(std::move(x),e);}
 return fail(e,"template non trovato");}
bool Registry::save_search(std::string name,std::string query,std::string*e){
 if(name.empty())return fail(e,"nome ricerca vuoto");
 for(auto&s:saved_)if(s.first==name){s.second=query;return true;}
 saved_.emplace_back(std::move(name),std::move(query));return true;}
std::optional<std::string> Registry::saved_search(std::string_view name)const{
 for(auto&s:saved_)if(s.first==name)return s.second;
 return std::nullopt;}
bool Registry::delete_saved_search(std::string_view name){auto n=saved_.size();
 saved_.erase(std::remove_if(saved_.begin(),saved_.end(),
  [&](auto&s){return s.first==name;}),saved_.end());return saved_.size()!=n;}
std::vector<std::string> Registry::saved_search_names()const{
 std::vector<std::string>o;for(auto&s:saved_)o.push_back(s.first);return o;}
std::string Registry::ai_read()const{std::ostringstream o;
 o<<"profiles="<<profiles_.size()<<" templates="<<templates_.size()
  <<" registryOnly=1 txOff=1";
 for(auto&x:profiles_){auto s=stats(x);
  o<<"\n"<<x.id<<" mode "<<x.mode<<" examplecap="<<x.example_cap
   <<" state "<<s.state<<" policy "<<s.active
   <<" example_count "<<s.example_count<<" degraded "<<(s.degraded?1:0)
   <<" grade "<<s.grade<<(s.consent_blocked?" consent_blocked":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*mode,*policy;int example_cap,memory,deadline,operators,ctx,query;};
 static const Base bases[]={
  {"concert","online","guarded",128,2048,12000,4,8,20},
  {"theatre","contextual","strict-quality",128,1024,8000,2,8,12},
  {"club","frozen","locked-down",64,256,0,1,4,12},
  {"broadcast","contextual","guarded",256,4096,15000,4,16,32},
  {"corporate","batch","strict-quality",128,1024,8000,2,4,12},
  {"worship","online","guarded",128,2048,12000,4,8,20},
  {"festival","contextual","explore",256,4096,15000,4,16,32},
  {"custom","online","guarded",128,2048,12000,4,8,20}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" teach";x.mode=bs->mode;
  x.policy=bs->policy;x.example_cap=bs->example_cap;
  x.memory_kb=bs->memory;
  x.query_budget=bs->query;x.source_count=5;x.context_cap=bs->ctx;
  x.deadline_ms=bs->deadline==0?0:std::clamp(bs->deadline+(variant%3)*1000,0,30000);
  x.operators=bs->operators;
  x.drift_pct=std::clamp(25+energy/2,0,100);
  x.confidence_pct=std::clamp(50+energy/3,0,100);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  int e0=40+variant*5;
  x.stream="accept:chorus:"+std::to_string(e0+30)+":85:75:70:60:10:op1"
   ";accept:verse:"+std::to_string(e0)+":80:60:55:35:5:op1"
   ";edit:chorus:"+std::to_string(e0+35)+":70:55:60:70:45:op1"
   ";reject:drop:95:30:95:90:90:85:op2"
   ";accept:bridge:35:90:65:45:25:0:op2"
   ";pair:chorus:"+std::to_string(e0+25)+":82:72:68:55:12:op2"
   ";rating:verse:50:78:62:58:40:8:op2"
   ";accept:intro:25:88:58:40:20:0:op1";
  if(x.mode=="frozen")x.stream="accept:drop:95:55:85:80:85:35:op1"
   ";reject:drop:95:50:95:95:95:90:op1";
  x.live_flag=x.mode=="frozen"?0:1;
  x.note="proposta AI deterministica, correzioni dichiarate/sintetiche da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&tg:x.tags)if(std::find(q.tags.begin(),q.tags.end(),tg)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(s.consent_blocked)score-=40;
  if(s.awaiting_feedback)score-=40;
  if(s.degraded)score-=15;
  if(!s.safety_ok)score-=30;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "mode/policy scopo + tag preferiti + fit quality/update stimato"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.consent_blocked?" consent_blocked":"")
  <<" mode "<<p.profile.mode<<" examplecap="<<p.profile.example_cap
  <<" state "<<s.state<<" policy "<<s.active
  <<" example_count "<<s.example_count<<" degraded "<<(s.degraded?1:0)
  <<" mode_ok "<<(s.mode_ok?1:0)
  <<" grade "<<s.grade<<" score "<<p.score
  <<" registryOnly=1 txOff=1";return o.str();}
bool Registry::apply_proposal(const Proposal&p,std::string*e){
 if(find(p.profile.id))return fail(e,"id duplicato");
 if(!validate(p.profile,e))return false;
 profiles_.push_back(p.profile);log("ai-apply");return true;}
bool Registry::teach(std::string_view verdict,const Proposal&p,std::string*e){
 if(verdict=="accept"){log("teach-accept");return true;}
 if(verdict=="reject"){teach_excluded_.push_back(signature(p.profile));
  log("teach-reject");return true;}
 if(verdict=="edit"){log("teach-edit");return true;}
 return fail(e,"verdict teach sconosciuto");}
std::string Registry::explain(const Proposal&p)const{std::ostringstream o;
 o<<"purpose="<<p.purpose<<" score="<<p.score<<" rationale="<<p.rationale
  <<" inputs=registry "<<profiles_.size()<<" profiles, teach-excluded "<<teach_excluded_.size()
  <<" envelope=model cap 1..16, ram budget set dichiarato, deadline 0..30000ms, "
    "collector/audit/sanitize/online-or-contextual/query/decide su teach/teach2 reali, "
    "registry only (correzioni dichiarate/sintetiche, pesi mai applicati a Director/ShowEngine, cap sicurezza mai allentati), "
    "intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(s.consent_blocked)return fail(e,"licenza non dichiarata: intent rifiutato");
 if(s.awaiting_feedback)return fail(e,"nessun feedback collector dichiarato: intent rifiutato");
 if(s.est_update_us>10000)return fail(e,"update stimato >10ms (dichiarato, non misurato): intent rifiutato, correggi profilo");
 if(q->confidence_pct<50)return fail(e,"confidenza <50%: intent rifiutato");
 if(q->mode=="frozen"||s.abstain)return fail(e,"mode frozen/astensione: stage intent teach rifiutato");
 if(s.quality_errors>0)return fail(e,"feedback duplicato/contraddittorio/invalido: intent rifiutato");
 if(!s.safety_ok)return fail(e,"safety gate teach non verificato: intent rifiutato");
 staged_=std::string(id);log("stage-intent");return true;}
bool Registry::request_output(bool on,std::string*e)const{
 if(on)return fail(e,"output bloccato: demo mode, TX OFF (interlock)");
 return true;}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{
 auto rows=search(text,sort_idx,desc,tag,fav,locked);
 std::string o;o.reserve(256+rows.size()*760);
 auto num=[&](long long v){o+=std::to_string(v);};
 auto str=[&](std::string_view v){o+='"';jesc_into(o,v);o+='"';};
 auto boolean=[&](bool v){o+=v?"true":"false";};
 o+="{\"txOff\":true,\"registryOnly\":true,\"count\":";
 num((long long)profiles_.size());o+=",\"shown\":";
 num((long long)rows.size());o+=",\"staged\":";str(staged_);
 o+=",\"profilesReturned\":";num((long long)std::min<size_t>(rows.size(),64));o+=",\"profiles\":[";
 size_t rcap=std::min<size_t>(rows.size(),64);
 for(size_t i=0;i<rcap;i++){auto&x=rows[i];auto st=stats(x);
  if(i)o+=',';
  o+="{\"id\":";str(x.id);o+=",\"name\":";str(x.name);
  o+=",\"kind\":";str(x.mode);o+=",\"mode\":";str(x.mode);
  o+=",\"policy\":";str(x.policy);
  o+=",\"example_cap\":";num(x.example_cap);
  o+=",\"memoryKb\":";num(x.memory_kb);
  o+=",\"deadlineMs\":";num(x.deadline_ms);
  o+=",\"operators\":";num(x.operators);
  o+=",\"contradiction_cap\":";num(x.contradiction_cap);
  o+=",\"contextCap\":";num(x.context_cap);
  o+=",\"queryBudget\":";num(x.query_budget);
  o+=",\"source_count\":";num(x.source_count);
  o+=",\"noisePct\":";num(x.noise_pct);
  o+=",\"driftPct\":";num(x.drift_pct);
  o+=",\"confidencePct\":";num(x.confidence_pct);
  o+=",\"consentFlag\":";num(x.consent_flag);
  o+=",\"feedbackPresent\":";num(x.feedback_present);
  o+=",\"liveFlag\":";num(x.live_flag);
  o+=",\"outputEnabled\":";num(x.output_enabled);
  o+=",\"locked\":";boolean(x.locked);
  o+=",\"favorite\":";boolean(x.favorite);
  o+=",\"note\":";str(x.note);o+=",\"stream\":";str(x.stream);
  o+=",\"tags\":[";
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';str(x.tags[k]);}
  o+="],\"valid\":";boolean(st.valid);
  o+=",\"state\":";str(st.state);o+=",\"active\":";str(st.active);
  o+=",\"code\":";str(st.code);
  o+=",\"example_count\":";num(st.example_count);
  o+=",\"degraded\":";boolean(st.degraded);
  o+=",\"awaitingFeedback\":";boolean(st.awaiting_feedback);
  o+=",\"consentBlocked\":";boolean(st.consent_blocked);
  o+=",\"modeOk\":";boolean(st.mode_ok);
  o+=",\"safetyOk\":";boolean(st.safety_ok);
  o+=",\"memoryUsedKb\":";num(st.memory_used_kb);
  o+=",\"budgetPct\":";num(st.budget_pct);
  o+=",\"loadPct\":";num(st.load_pct);
  o+=",\"estUpdateUs\":";num(st.est_update_us);
  o+=",\"streamBytes\":";num(st.stream_bytes);
  o+=",\"appliedCount\":";num(st.applied_count);
  o+=",\"queryPicks\":";num(st.query_picks);
  o+=",\"uniqueSources\":";num(st.unique_sources);
  o+=",\"unappliedCount\":";num(st.unapplied_count);
  o+=",\"cleanCount\":";num(st.clean_count);
  o+=",\"qualityErrors\":";num(st.quality_errors);
  o+=",\"decision\":";str(st.decision);
  o+=",\"driftState\":";str(st.drift_state);
  o+=",\"abstain\":";boolean(st.abstain);
  o+=",\"lossX1000\":";num(st.loss_x1000);
  o+=",\"weightNormX100\":";num(st.weight_norm_x100);
  o+=",\"accuracyPct\":";num(st.accuracy_pct);
  o+=",\"warnings\":";num(st.warnings);
  o+=",\"score\":";num(st.score);
  o+=",\"grade\":";str(st.grade);o+='}';}
 o+="],\"templates\":[";
 for(size_t i=0;i<templates_.size();i++){if(i)o+=',';
  o+="{\"id\":";str(templates_[i].id);
  o+=",\"name\":";str(templates_[i].name);o+='}';}
 o+="],\"savedSearches\":[";
 for(size_t i=0;i<saved_.size();i++){if(i)o+=',';str(saved_[i].first);}
 auto d=diagnostics();
 o+="],\"diagnosticsTotal\":";num((long long)d.size());
 o+=",\"diagnostics\":[";
 size_t dcap=std::min<size_t>(d.size(),32);
 for(size_t i=0;i<dcap;i++){if(i)o+=',';str(d[i]);}
 o+="],\"audit\":[";
 size_t start=audit_.size()>8?audit_.size()-8:0;
 for(size_t i=start;i<audit_.size();i++){if(i>start)o+=',';str(audit_[i]);}
 o+="]}";return o;}
} // namespace lumen::teachdepth

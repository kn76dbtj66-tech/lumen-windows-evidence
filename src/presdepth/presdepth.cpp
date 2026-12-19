#include "lumen/presdepth/presdepth.hpp"
#include "lumen/session/session.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::presdepth {
namespace {
namespace ss = lumen::session;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"pres":o;}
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
 int v[]={x.probe_ops,x.resolved_target_pct,x.pending_tolerance_pct,x.operators_count,
  x.confidence_floor_pct,x.heartbeat_ms,x.conflict_x10,x.probe_budget_ms,
  x.ops_budget,x.lock_ttl_ms,x.viewer_share_x10,x.steal_after_sec,
  x.confidence_pct,x.denied_cap_pct,x.stale_x10,x.sample_pct,
  x.min_headroom_pct,x.untested_cap,x.presence_guard,x.confirm_required,
  x.allow_steal,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace

bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.mode,{"presence","locking","conflict","heartbeat","steal","merge","audit","custom"}))return bad("mode non valido");
 if(!in_list(x.strategy,{"reject","merge","last-writer","manual"}))return bad("strategy non valida (reject|merge|last-writer|manual)");
 if(!in_list(x.scope,{"full","operators","locks","conflicts"}))return bad("scope non valido (full|operators|locks|conflicts)");
 if(x.probe_ops<16||x.probe_ops>512)return bad("probe-ops 16..512");
 if(x.resolved_target_pct<10||x.resolved_target_pct>100)return bad("resolved-target 10..100");
 if(x.pending_tolerance_pct<0||x.pending_tolerance_pct>100)return bad("pending tolerance 0..100");
 if(x.operators_count<1||x.operators_count>32)return bad("operators 1..32");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.heartbeat_ms<0||x.heartbeat_ms>2000)return bad("heartbeat 0..2000ms");
 if(x.conflict_x10<0||x.conflict_x10>40)return bad("conflict 0..40 %");
 if(x.probe_budget_ms<10||x.probe_budget_ms>2000)return bad("probe budget 10..2000ms");
 if(x.ops_budget<0||x.ops_budget>8192)return bad("ops budget 0..8192");
 if(x.lock_ttl_ms<100||x.lock_ttl_ms>30000)return bad("lock-ttl 100..30000ms");
 if(x.viewer_share_x10<0||x.viewer_share_x10>40)return bad("viewer-share 0..40 %");
 if(x.steal_after_sec<0||x.steal_after_sec>60)return bad("steal-after 0..60s");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.denied_cap_pct<0||x.denied_cap_pct>100)return bad("denied cap pct 0..100");
 if(x.stale_x10<0||x.stale_x10>100)return bad("stale 0..100 (x10 %)");
 if(x.sample_pct<0||x.sample_pct>100)return bad("sample 0..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.untested_cap<0||x.untested_cap>64)return bad("untested cap 0..64");
 if((x.presence_guard!=0&&x.presence_guard!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_steal!=0&&x.allow_steal!=1))return bad("flag presence 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, virtual only)");
 return true;
}
PresMetrics pres_metrics_uncached(const Profile& x){
 PresMetrics m;
 // Real lumen::session Session probe on a SYNTHETIC operator
 // stream. In-memory SIM only: no network transport, no auth,
 // profile never applied to ShowEngine. Registry only.
 int want=clampi(x.probe_ops,16,512);
 int sampled=clampi((int)std::lround(want*clampi(x.sample_pct,0,100)/100.0),0,want);
 if(x.sample_pct>0&&sampled==0)sampled=1;
 int operators=clampi(x.operators_count,2,16);
 int errors=0,checks=0;
 ss::Session s;
 s.setPolicy(x.strategy=="merge"?ss::Policy::Merge:
   x.strategy=="last-writer"?ss::Policy::LastWriter:ss::Policy::Reject);
 const char* colors[]={"#6366f1","#22d3ee","#f59e0b","#10b981","#ef4444","#a855f7"};
 std::vector<std::string> ops;
 for(int i=0;i<operators;i++){
  std::string id="op"+std::to_string(i);ops.push_back(id);
  ss::Role role=i==0?ss::Role::Admin:
    (x.viewer_share_x10>0&&i==operators-1)?ss::Role::Viewer:ss::Role::Operator;
  if(s.join(id,"Operatore "+std::to_string(i),role,colors[i%6],i>0,
      i%2?"programmer":"live","fixture:F"+std::to_string(i+1)))checks++;
  else errors++;}
 std::string viewer=x.viewer_share_x10>0?ops.back():ops[1];
 std::string worker=operators>2?ops[1]:ops[0];
 int resolved=0,denied=0,conflicts=0,locks=0,steals=0,attempted=0;
 auto attempt=[&](bool ok){attempted++;if(ok)resolved++;else denied++;return ok;};
 // synthetic op stream, 12-slot cycle: heartbeat, lock, fresh
 // edit, stale edit (conflict-share gated), viewer denied,
 // acquireMany, steal/release, release, tick+heartbeat,
 // resolve pending, scoped undo, presence change
 for(int i=0;i<sampled;i++){
  int slot=i%12;std::string op=ops[i%operators];
  std::string res="fixture:F"+std::to_string(1+(i%8));
  std::string target="cue:Q"+std::to_string(1+(i%4));
  if(slot==0)attempt(s.heartbeat(op));
  else if(slot==1){bool ok=s.acquire(worker,res,ss::LockKind::Fixture);
   if(ok)locks++;
   attempt(ok);}
  else if(slot==2){auto*v=s.value(target,"level");
   attempt(s.edit(worker,target,"level",std::to_string(40+(i%50)),
     v?v->version:0));}
  else if(slot==3){
   target="cue:Q3";  // same field slot2 edits: stale base conflicts
   if(((i*29+7)%100)<x.conflict_x10*4){
    auto*v=s.value(target,"level");
    long before=s.pendingConflicts();
    bool ok=s.edit(ops[0],target,"level",std::to_string(60+(i%30)),0);
    if(s.pendingConflicts()>before||(v&&v->author!=ops[0]))conflicts++;
    attempt(ok);}
   else{auto*v=s.value(target,"level");
    attempt(s.edit(worker,target,"level","55",v?v->version:0));}}
  else if(slot==4)attempt(s.acquire(viewer,"fixture:F99",ss::LockKind::Fixture));
  else if(slot==5){bool ok=s.acquireMany(worker,
     {{"page:P"+std::to_string(1+(i%4)),ss::LockKind::Page},
      {"cue:Q"+std::to_string(1+(i%4)),ss::LockKind::Cue},
      {"fixture:F"+std::to_string(20+(i%8)),ss::LockKind::Fixture}});
   if(ok)locks+=3;
   attempt(ok);}
  else if(slot==6){
   std::string held;
   for(auto&l:s.locks())if(l.owner!=ops[0]){held=l.resource;break;}
   if(x.allow_steal&&!held.empty()){
    bool ok=s.steal(ops[0],held);if(ok)steals++;attempt(ok);}
   else attempt(s.release(worker,res)||s.heartbeat(worker));}
  else if(slot==7)attempt(s.release(worker,res)||s.heartbeat(worker));
  else if(slot==8){s.tick(x.presence_guard?x.heartbeat_ms:0);
   attempt(s.heartbeat(worker));}
  else if(slot==9){
   bool done=false;
   for(auto&c:s.conflicts())if(!c.resolved){
    done=s.resolveConflict(c.id,
      i%3==0?ss::Resolution::KeepExisting:
      i%3==1?ss::Resolution::AcceptIncoming:ss::Resolution::MergeValues,
      ops[0]);break;}
   attempt(done||s.heartbeat(ops[0]));}
  else if(slot==10)attempt(s.undo(worker)||s.heartbeat(worker));
  else attempt(s.setPresence(op,i%2?"live":"programmer",
    "fixture:F"+std::to_string(1+(i%8))));}
 int pending=(int)s.pendingConflicts();
 int log_entries=(int)s.log().size();
 // core capability checks on a separate demo session
 {
  auto d=ss::Session::demo();
  if(d.operators().size()==3)checks++;else errors++;
  if(!d.acquire("luca-sim","fixture:F1",ss::LockKind::Fixture))checks++;else errors++;
  if(d.acquire("sara-sim","fixture:F1",ss::LockKind::Fixture))checks++;else errors++;
  // acquireMany atomicity: one contended -> none acquired
  if(!d.acquireMany("tu",{{"page:P9",ss::LockKind::Page},
      {"fixture:F1",ss::LockKind::Fixture}})&&!d.lockFor("page:P9"))checks++;
  else errors++;
  if(d.steal("tu","fixture:F1"))checks++;else errors++;  // admin steal
  if(ss::mergeValues("40","60")=="50")checks++;else errors++;
  if(std::string(ss::policyName(ss::Policy::Reject))=="reject")checks++;else errors++;
  if(std::string(ss::roleName(ss::Role::Viewer))=="viewer")checks++;else errors++;
  // lock expiry: core default TTL 30s (declared TTL is intent)
  d.acquire("sara-sim","cue:Q7",ss::LockKind::Cue);
  d.heartbeat("sara-sim");d.tick(30001);
  if(!d.lockFor("cue:Q7")){m.expiry_count++;checks++;}else errors++;
  // presence expiry releases locks (heartbeat timeout 15s)
  auto d2=ss::Session::demo();
  d2.acquire("sara-sim","fixture:F5",ss::LockKind::Fixture);
  d2.tick(15001);
  const ss::Operator* sara=d2.find("sara-sim");
  if(sara&&!sara->online&&!d2.lockFor("fixture:F5"))checks++;else errors++;
  // save/load round-trip + corrupt atomic
  std::string json=d.save();ss::Session back;
  if(back.load(json)&&back.operators().size()==d.operators().size())checks++;
  else errors++;
  size_t before=back.operators().size();
  if(!back.load("{corrupt")&&back.operators().size()==before)checks++;
  else errors++;
  if(!d.stateJson().empty())checks++;else errors++;
 }
 int expired=m.expiry_count;
 m.resolved_count=resolved;m.locks_count=locks;m.pending_count=pending;
 m.conflict_count=conflicts;m.denied_count=denied;
 m.expired_count=expired;m.ops_seen=attempted;
 m.log_entries=log_entries;m.steals_count=steals;
 m.resolved_pct=attempted>0?clampi((int)std::lround(100.0*resolved/attempted),0,100):0;
 m.resolved_pct2=m.resolved_pct;m.eff_resolved_pct=m.resolved_pct;
 m.output_granted=0;m.session_checks=checks;m.probe_errors=errors;
 m.ops_used=want;m.ops_total=want;m.sampled_ops=sampled;
 m.ops_checked=sampled;m.ops_checked2=sampled;
 m.eval_total=sampled;m.eval_checks=sampled+checks;
 m.operators_seen=operators;m.eff_operators=operators;
 m.eff_resolved_target_pct=x.resolved_target_pct;
 m.eff_pending_tolerance_pct=x.pending_tolerance_pct;
 m.untested_pct=want>0?clampi((int)std::lround(100.0*(want-sampled)/want),0,100):100;
 m.ops_generated=sampled+checks+steals;
 m.strategy_name=x.strategy;m.scope_kind=x.scope;
 bool guard_ok=!x.presence_guard||x.heartbeat_ms>0;
 bool steal_ok=!x.allow_steal||steals>0||locks==0;
 m.pres_ok2=errors==0&&sampled>0&&locks>=1&&guard_ok&&steal_ok&&x.steal_after_sec>0;
 double cost=sampled*0.01+checks*0.05;
 m.eff_headroom_pct=x.probe_budget_ms>0?clampi((int)std::lround(
   100.0*(x.probe_budget_ms-cost)/x.probe_budget_ms),-100,100):0;
 int pending_pct=attempted>0?(int)std::lround(100.0*pending/attempted):100;
 int denied_pct=attempted>0?(int)std::lround(100.0*denied/attempted):0;
 m.within_budget=m.pres_ok2&&m.untested_pct<=x.untested_cap&&
  m.resolved_pct>=x.resolved_target_pct&&cost<=x.probe_budget_ms&&
  (x.ops_budget==0||m.ops_generated<=x.ops_budget)&&
  pending_pct<=x.pending_tolerance_pct&&denied_pct<=x.denied_cap_pct;
 unsigned long long hh=profile_hash(x);
 auto mix=[&](unsigned long long v){hh^=v+1000;hh*=1099511628211ULL;};
 mix((unsigned long long)m.resolved_pct);mix((unsigned long long)resolved);
 mix((unsigned long long)locks);mix((unsigned long long)log_entries);
 mix((unsigned long long)denied);mix((unsigned long long)checks);
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",hh);m.checksum=buf;
 std::vector<std::string> codes;
 if(m.ops_generated>x.ops_budget&&x.ops_budget>0)codes.push_back("ops-over-budget");
 if(x.ops_budget==0&&m.ops_generated>0)codes.push_back("ops-budget-zero");
 if(m.untested_pct>x.untested_cap)codes.push_back("untested-over-cap");
 if(pending_pct>x.pending_tolerance_pct)codes.push_back("pending-over-tolerance");
 if(denied_pct>x.denied_cap_pct)codes.push_back("denied-over-cap");
 if(m.resolved_pct<x.resolved_target_pct)codes.push_back("resolved-below-target");
 if(x.presence_guard&&x.heartbeat_ms==0)codes.push_back("heartbeat-missing");
 if(x.steal_after_sec==0)codes.push_back("steal-after-missing");
 if(conflicts>0)codes.push_back("edit-conflict-observed");
 if(x.viewer_share_x10>20)codes.push_back("viewer-share-high");
 if(!x.allow_steal)codes.push_back("steal-disabled");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.pres_ok2)codes.push_back("presence-incomplete");
 if(m.session_checks==0)codes.push_back("session-not-observed");
 if(m.untested_pct>0)codes.push_back("untested-present");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}
PresMetrics pres_metrics(const Profile& x){
 static std::unordered_map<unsigned long long,PresMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 PresMetrics m=pres_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=pres_metrics(x);
 s.resolved_pct=m.resolved_pct;
 s.ops_generated=m.ops_generated;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.pres_ok=s.valid&&x.output_enabled==0&&m.output_granted==0;
 int w=0;
 if(x.presence_guard&&x.heartbeat_ms<1)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.resolved_pct<x.resolved_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.untested_pct>x.untested_cap)w++;
 if(x.ops_budget==0)w++;
 if(x.stale_x10>50)w++;
 if(x.steal_after_sec==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.probe_budget_ms>100)w++;
 if(x.viewer_share_x10>20)w++;
 if(x.lock_ttl_ms<1000)w++;
 s.warnings=w;
 s.score=clampi((m.resolved_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.pres_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.untested_pct<=x.untested_cap&&m.within_budget&&
   m.resolved_pct>=x.resolved_target_pct&&
   x.steal_after_sec>0&&(!x.presence_guard||x.heartbeat_ms>0);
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
 p.mode=in_list(mode,{"presence","locking","conflict","heartbeat","steal","merge","audit","custom"})?std::string(mode):"custom";
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"presenza","presence"},{"presence","presence"},
   {"locking","locking"},{"blocco","locking"},{"lock","locking"},
   {"conflitto","conflict"},{"conflict","conflict"},
   {"heartbeat","heartbeat"},{"battito","heartbeat"},
   {"steal","steal"},{"rubare","steal"},{"sottrai","steal"},
   {"merge","merge"},{"fusione","merge"},
   {"audit","audit"},{"registro","audit"}})
  if(has(t,k.first)){p.mode=k.second;signals++;break;}
 if(has(t,"ultimo scrittore")||has(t,"last-writer")||has(t,"last writer")){p.strategy="last-writer";signals++;}
 else if(has(t,"manuale")||has(t,"manual")){p.strategy="manual";signals++;}
 else if(has(t,"merge")||has(t,"fusione")){p.strategy="merge";signals++;}
 else if(has(t,"rifiuta")||has(t,"reject")){p.strategy="reject";signals++;}
 if(has(t,"completo")||has(t,"full")){p.scope="full";signals++;}
 else if(has(t,"conflitti")||has(t,"conflicts")){p.scope="conflicts";signals++;}
 else if(has(t,"operatori")||has(t,"operators")){p.scope="operators";signals++;}
 else if(has(t,"lock")){p.scope="locks";signals++;}
 if(p.mode=="heartbeat"||p.mode=="presence"){p.presence_guard=1;p.heartbeat_ms=250;signals++;}
 else if(p.mode=="audit"){p.viewer_share_x10=20;signals++;}
 else if(p.mode=="steal"){p.steal_after_sec=10;signals++;}
 else if(p.mode=="locking"){p.operators_count=16;signals++;}
 if(has(t,"accendi")||has(t,"output fisico")||has(t,"physical output")||
    has(t,"dmx out")||has(t,"invia dmx")||has(t,"send dmx")||
    has(t,"trasmetti")||has(t,"transmit")||has(t,"laser")||
    has(t,"blackout")||has(t,"bypass")){
  p.allow_steal=0;p.confirm_required=1;
  p.note="output non inferito: TX OFF, solo intent validati";signals++;}
 if(has(t,"senza steal")||has(t,"no steal")||has(t,"steal off")){
  p.allow_steal=0;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.resolved_target_pct=std::max(p.resolved_target_pct,45);
  p.stale_x10=2;signals++;}
 if(has(t,"tour")||has(t,"festival")||has(t,"lungo")){
  p.probe_ops=192;p.operators_count=std::max(p.operators_count,16);signals++;}
 if(has(t,"intimo")||has(t,"calmo")||has(t,"delicato")){
  p.probe_ops=48;p.operators_count=std::min(p.operators_count,4);signals++;}
 double v=0;
 if(num_near(t,{"operazioni","ops","probe"},v)&&v>=16&&v<=512){p.probe_ops=(int)v;signals++;}
 if(num_near(t,{"operatori","operators"},v)&&v>=1&&v<=32){p.operators_count=(int)v;signals++;}
 if(num_near(t,{"timeout","ttl"},v)&&v>=100&&v<=30000){p.lock_ttl_ms=(int)v;signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="pres-"+slug(p.mode+"-"+p.strategy+"-"+p.scope);
 p.name=p.mode+" "+p.strategy+" "+p.scope+" session presence";
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("presenza reject completo chiedimi conferma preciso","presence"));
 profiles_.back().id="pres-reject-full";profiles_.back().name="Presence Reject Session";profiles_.back().favorite=true;
 add(generate("locking merge completo heartbeat","locking"));
 profiles_.back().id="pres-locking-merge";profiles_.back().name="Locking Merge Session";profiles_.back().locked=true;
 add(generate("conflitto manuale festival tour completo","conflict"));
 profiles_.back().id="pres-conflict-manual";profiles_.back().name="Conflict Manual Festival";
 add(generate("audit ultimo scrittore conferma","audit"));
 profiles_.back().id="pres-audit-lastwriter";profiles_.back().name="Audit Last-Writer Session";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-pres";templates_.back().name="Template Presence";templates_.back().locked=false;
 log("init 4 profili session presence generati da descrizione");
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
  else if(op=="probe-ops")c.probe_ops=clampi(c.probe_ops+num,16,512);
  else if(op=="resolved-target")c.resolved_target_pct=clampi(c.resolved_target_pct+num,10,100);
  else if(op=="pending-tolerance")c.pending_tolerance_pct=clampi(c.pending_tolerance_pct+num,0,100);
  else if(op=="operators")c.operators_count=clampi(c.operators_count+num,1,32);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="heartbeat")c.heartbeat_ms=clampi(c.heartbeat_ms+num,0,2000);
  else if(op=="conflict")c.conflict_x10=clampi(c.conflict_x10+num,0,40);
  else if(op=="probe-budget")c.probe_budget_ms=clampi(c.probe_budget_ms+num,10,2000);
  else if(op=="ops-budget")c.ops_budget=clampi(c.ops_budget+num,0,8192);
  else if(op=="lock-ttl")c.lock_ttl_ms=clampi(c.lock_ttl_ms+num,100,30000);
  else if(op=="viewer-share")c.viewer_share_x10=clampi(c.viewer_share_x10+num,0,40);
  else if(op=="steal-after")c.steal_after_sec=clampi(c.steal_after_sec+num,0,60);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="denied-cap-pct")c.denied_cap_pct=clampi(c.denied_cap_pct+num,0,100);
  else if(op=="stale")c.stale_x10=clampi(c.stale_x10+num,0,100);
  else if(op=="sample")c.sample_pct=clampi(c.sample_pct+num,0,100);
  else if(op=="untested-cap")c.untested_cap=clampi(c.untested_cap+num,0,64);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="mode")c.mode=std::string(arg);
  else if(op=="strategy")c.strategy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="presence-guard")c.presence_guard=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-steal")c.allow_steal=num?1:0;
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
 for(auto&p:o)keys.push_back(sort_idx==1?p.probe_ops:sort_idx==2?p.resolved_target_pct:
  sort_idx==3?p.conflict_x10:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.viewer_share_x10:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo session presence");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.mode+"/"+p.strategy+"/"+p.scope]++;
  auto m=pres_metrics(p);
  if(p.presence_guard&&p.heartbeat_ms==0)o.push_back(p.id+": heartbeat assente");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.resolved_pct<p.resolved_target_pct)o.push_back(p.id+": applied sotto resolved-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom probe sotto il minimo");
  if(m.untested_pct>p.untested_cap)o.push_back(p.id+": scoperto oltre cap");
  if(p.ops_budget==0&&m.ops_generated>0)o.push_back(p.id+": ops budget zero con richieste nel probe");
  if(m.pending_count>0)o.push_back(p.id+": conflitti pending nel probe");
  if(p.stale_x10>50)o.push_back(p.id+": stale-edit oltre 5%");
  if(p.steal_after_sec==0)o.push_back(p.id+": steal-after assente");
  if(p.viewer_share_x10>20)o.push_back(p.id+": share viewer alta");
  if(p.lock_ttl_ms<1000)o.push_back(p.id+": lock TTL dichiarato sotto 1s");
  if(!p.allow_steal)o.push_back(p.id+": steal disabilitato");
  if(m.conflict_count>0)o.push_back(p.id+": conflitto edit osservato nel probe");
  if(p.description.empty())o.push_back(p.id+": descrizione session assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.probe_budget_ms>100)o.push_back(p.id+": probe budget oltre 100ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo mode/strategy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,mode,strategy,scope,probe_ops,resolved_target,pending_tolerance,operators,confidence_floor,heartbeat_ms,conflict_x10,probe_budget_ms,ops_budget,lock_ttl_ms,viewer_share_x10,steal_after_sec,confidence,resolved,ops_generated,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.mode<<","<<p.strategy<<","<<p.scope<<","<<p.probe_ops<<","<<p.resolved_target_pct<<","<<p.pending_tolerance_pct<<","<<p.operators_count<<","<<p.confidence_floor_pct<<","<<p.heartbeat_ms<<","<<p.conflict_x10<<","<<p.probe_budget_ms<<","<<p.ops_budget<<","<<p.lock_ttl_ms<<","<<p.viewer_share_x10<<","<<p.steal_after_sec<<","<<p.confidence_pct<<","<<s.resolved_pct<<","<<s.ops_generated<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Session presence/locking/conflict (S27.03, synthetic SIM operators, TX OFF)\n\n| id | name | mode | strategy | resolved | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.mode<<" | "<<p.strategy<<" | "<<s.resolved_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili session presence: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.mode<<"/"<<p.strategy<<"/"<<p.scope<<" ] probeOps "<<p.probe_ops<<" resolvedTarget "<<p.resolved_target_pct<<"% viewerShareX10 "<<p.viewer_share_x10<<" resolved "<<s.resolved_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.mode<<"|"<<p.strategy<<"|"<<p.scope
  <<"|"<<p.probe_ops<<"|"<<p.resolved_target_pct<<"|"<<p.pending_tolerance_pct<<"|"<<p.operators_count<<"|"<<p.confidence_floor_pct
  <<"|"<<p.heartbeat_ms<<"|"<<p.conflict_x10<<"|"<<p.probe_budget_ms<<"|"<<p.ops_budget<<"|"<<p.lock_ttl_ms
  <<"|"<<p.viewer_share_x10<<"|"<<p.steal_after_sec<<"|"<<p.confidence_pct<<"|"<<p.denied_cap_pct<<"|"<<p.stale_x10
  <<"|"<<p.sample_pct<<"|"<<p.min_headroom_pct<<"|"<<p.untested_cap<<"|"<<p.presence_guard
  <<"|"<<p.confirm_required<<"|"<<p.allow_steal<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.mode=t[3];p.strategy=t[4];p.scope=t[5];
  p.probe_ops=std::stoi(t[6]);p.resolved_target_pct=std::stoi(t[7]);p.pending_tolerance_pct=std::stoi(t[8]);
  p.operators_count=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.heartbeat_ms=std::stoi(t[11]);
  if(v1){p.conflict_x10=10;p.probe_budget_ms=16;p.ops_budget=4096;p.lock_ttl_ms=10000;
   p.viewer_share_x10=10;p.steal_after_sec=5;p.confidence_pct=80;p.denied_cap_pct=20;p.stale_x10=5;
   p.sample_pct=100;p.min_headroom_pct=10;p.untested_cap=16;p.presence_guard=1;
   p.confirm_required=1;p.allow_steal=1;p.output_enabled=0;}
  else{p.conflict_x10=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);
   p.ops_budget=std::stoi(t[14]);p.lock_ttl_ms=std::stoi(t[15]);
   p.viewer_share_x10=std::stoi(t[16]);p.steal_after_sec=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.denied_cap_pct=std::stoi(t[19]);
   p.stale_x10=std::stoi(t[20]);p.sample_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.untested_cap=std::stoi(t[23]);
   p.presence_guard=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_steal=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-PRESDEPTH-2\ntxOff=1\nintentOnly=1\npresenceOnly=1\nmodelOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-PRESDEPTH-2"&&lines[0]!="LUMEN-PRESDEPTH-1")){
  if(err){*err="header codec non valido";}return false;}
 bool v1=lines[0]=="LUMEN-PRESDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("presenceOnly=",0)==0||l.rfind("modelOnly=",0)==0)continue;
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
 std::ostringstream o;o<<"presdepth: "<<profiles_.size()<<" profili session presence (probe session presence/locking/conflict, operatori SIM sintetici), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.mode<<"/"<<p.strategy<<" resolvedTarget "<<p.resolved_target_pct
  <<"% heartbeatMs "<<p.heartbeat_ms<<" resolved "<<s.resolved_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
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
  g.scope=g.scope=="operators"?"full":"operators";
  g.resolved_target_pct=clampi(g.resolved_target_pct+10,10,100);
  g.id="pres-"+slug(g.mode+"-"+g.strategy+"-tight");base=g.id;}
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
 auto s=stats(p.profile);auto m=pres_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima session presence "<<p.profile.name<<" ["<<p.profile.mode<<"/"<<p.profile.strategy<<"/"<<p.profile.scope
  <<"] viewerShareX10 "<<p.profile.viewer_share_x10<<" probeOps "<<p.profile.probe_ops
  <<" resolved "<<m.resolved_pct<<"% opsGenerated "<<m.ops_generated
  <<" resolvedCount "<<m.resolved_count<<" untested_pct "<<m.untested_pct
  <<" requestsUsed "<<m.ops_used<<" headroom "<<m.eff_headroom_pct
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
  "; probe session presence/locking/conflict/steal/undo su operatori SIM sintetici (nessun trasporto rete/auth, profilo mai applicato a ShowEngine), confirm richiesto, output OFF; apply scrive solo nel registry (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=pres_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.untested_pct>p->untested_cap){if(err)*err="stage rifiutato: scoperto oltre cap";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/resolved/pending";return false;}
 if(m.resolved_pct<p->resolved_target_pct){if(err)*err="stage rifiutato: resolved sotto resolved-target";return false;}
 if(p->presence_guard&&p->heartbeat_ms<1){if(err)*err="stage rifiutato: heartbeat assente";return false;}
 if(p->steal_after_sec<1){if(err)*err="stage rifiutato: steal-after assente";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:presence:"+p->id+":scope"+p->scope+":txOff";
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
 for(size_t i=0;i<shown.size();i++){auto&p=*shown[i];auto s=stats(p);auto mm=pres_metrics(p);if(i)o+=',';
  o+="{\"id\":\"";json_esc_into(o,p.id);o+="\",\"name\":\"";json_esc_into(o,p.name);
  o+="\",\"mode\":\"";o+=p.mode;o+="\",\"strategy\":\"";o+=p.strategy;
  o+="\",\"scope\":\"";o+=p.scope;o+="\",\"description\":\"";json_esc_into(o,p.description);
  int n=std::snprintf(buf,sizeof(buf),
   "\",\"probeOps\":%d,\"resolvedTargetPct\":%d,\"pendingTolerancePct\":%d,\"operatorsCount\":%d,"
   "\"confidenceFloorPct\":%d,\"heartbeatMs\":%d,\"conflictX10\":%d,\"probeBudgetMs\":%d,"
   "\"opsBudget\":%d,\"lockTtlMs\":%d,\"viewerShareX10\":%d,\"stealAfterSec\":%d,"
   "\"confidencePct\":%d,\"deniedCapPct\":%d,\"staleX10\":%d,\"samplePct\":%d,"
   "\"minHeadroomPct\":%d,\"untestedCap\":%d,\"presenceGuard\":%d,\"confirmRequired\":%d,"
   "\"allowSteal\":%d,\"resolvedPct\":%d,\"opsGenerated\":%d,\"violations\":%d,",
   p.probe_ops,p.resolved_target_pct,p.pending_tolerance_pct,p.operators_count,
   p.confidence_floor_pct,p.heartbeat_ms,p.conflict_x10,p.probe_budget_ms,
   p.ops_budget,p.lock_ttl_ms,p.viewer_share_x10,p.steal_after_sec,
   p.confidence_pct,p.denied_cap_pct,p.stale_x10,p.sample_pct,
   p.min_headroom_pct,p.untested_cap,p.presence_guard,p.confirm_required,
   p.allow_steal,s.resolved_pct,s.ops_generated,s.violations);
  o.append(buf,(size_t)n);
  n=std::snprintf(buf,sizeof(buf),"\"resolvedCount\":%d,\"locksCount\":%d,\"conflictCount\":%d,\"deniedCount\":%d,\"logEntries\":%d,\"parsedCount\":%d,",mm.resolved_count,mm.locks_count,mm.conflict_count,mm.denied_count,mm.log_entries,mm.ops_seen);o.append(buf,(size_t)n);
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
} // namespace lumen::presdepth

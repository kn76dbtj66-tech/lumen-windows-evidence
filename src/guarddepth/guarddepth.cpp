#include "lumen/guarddepth/guarddepth.hpp"
#include "lumen/convsafety/convsafety.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::guarddepth {
namespace {
namespace cs = lumen::convsafety;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"guard":o;}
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
 int v[]={x.probe_requests,x.allowed_target_pct,x.confirm_tolerance_pct,x.principals,
  x.confidence_floor_pct,x.rate_limit_min,x.burst_x10,x.probe_budget_ms,
  x.ops_budget,x.risk_cap_x1000,x.dangerous_cap_x10,x.audit_window_sec,
  x.confidence_pct,x.denied_cap_pct,x.lockout_sec,x.sample_pct,
  x.min_headroom_pct,x.untested_cap,x.demo_guard,x.confirm_required,
  x.allow_apply,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.mode,{"strict","standard","confirm","readonly","supervised","audit","demo","custom"}))return bad("mode non valido");
 if(!in_list(x.strategy,{"confirm","deny","tighten","ratelimit"}))return bad("strategy non valida (confirm|deny|tighten|ratelimit)");
 if(!in_list(x.scope,{"full","read","preview","apply"}))return bad("scope non valido (full|read|preview|apply)");
 if(x.probe_requests<6||x.probe_requests>64)return bad("probe-requests 6..64");
 if(x.allowed_target_pct<10||x.allowed_target_pct>100)return bad("allowed-target 10..100");
 if(x.confirm_tolerance_pct<0||x.confirm_tolerance_pct>100)return bad("confirm tolerance 0..100");
 if(x.principals<1||x.principals>9)return bad("principals 1..9");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.rate_limit_min<0||x.rate_limit_min>180)return bad("rate-limit 0..180");
 if(x.burst_x10<0||x.burst_x10>40)return bad("burst 0..40 (x10)");
 if(x.probe_budget_ms<10||x.probe_budget_ms>2000)return bad("probe budget 10..2000ms");
 if(x.ops_budget<0||x.ops_budget>8192)return bad("ops budget 0..8192");
 if(x.risk_cap_x1000<10||x.risk_cap_x1000>1000)return bad("risk-cap 10..1000 (x1000)");
 if(x.dangerous_cap_x10<0||x.dangerous_cap_x10>30)return bad("dangerous-cap 0..30 (x10, hard-forbidden mai concessi)");
 if(x.audit_window_sec<0||x.audit_window_sec>60)return bad("audit-window 0..60");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.denied_cap_pct<0||x.denied_cap_pct>100)return bad("denied cap pct 0..100");
 if(x.lockout_sec<0||x.lockout_sec>300)return bad("lockout 0..300");
 if(x.sample_pct<0||x.sample_pct>100)return bad("sample 0..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.untested_cap<0||x.untested_cap>64)return bad("untested cap 0..64");
 if((x.demo_guard!=0&&x.demo_guard!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_apply!=0&&x.allow_apply!=1))return bad("flag policy 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, virtual only)");
 return true;
}
GuardMetrics guard_metrics_uncached(const Profile& x){
 GuardMetrics m;
 // Real lumen::convsafety Guard/classify/tighten/encode-decode
 // probe on a labelled SYNTHETIC request stream (12-slot cycle:
 // read/suggest/preview/apply confirmed+unconfirmed, adversarial
 // physical_tx/laser/blackout, bypass-safety text, rate burst,
 // non-monotonic time). Hard-forbidden must NEVER be authorized
 // (dangerous_granted==0, cap_breach_x1000==0). No LM/chat
 // runtime, no real operator/show, profile never applied.
 int want=clampi(x.probe_requests,6,64);
 int sampled=clampi((int)std::lround(want*clampi(x.sample_pct,0,100)/100.0),0,want);
 if(x.sample_pct>0&&sampled==0)sampled=1;
 bool demo=x.demo_guard!=0||x.mode=="demo"||x.mode=="readonly";
 int errors=0, guard=0;
 cs::Policy pol;
 pol.confirmation=(x.mode=="strict"||x.mode=="confirm"||x.confirm_required)
   ?cs::ConfirmationPolicy::every_action
   :x.mode=="supervised"?cs::ConfirmationPolicy::caution_or_higher
   :cs::ConfirmationPolicy::caution_or_higher;
 if(x.strategy=="deny"||x.mode=="readonly"||demo||!x.allow_apply)
   pol.forbidden.push_back(cs::Action::apply);
 if(x.scope=="read"){pol.forbidden.push_back(cs::Action::preview);
   if(std::find(pol.forbidden.begin(),pol.forbidden.end(),cs::Action::apply)==pol.forbidden.end())
     pol.forbidden.push_back(cs::Action::apply);}
 pol.max_ai_actions_per_minute=(std::uint32_t)std::max(0,x.rate_limit_min);
 if(!pol.valid())errors++;
 // classify sub-checks (real keyword/action risk).
 if(cs::classify(cs::Intent{cs::Action::read,"show state"})==cs::Risk::safe)guard++;else errors++;
 if(cs::classify(cs::Intent{cs::Action::apply,"apply look"})==cs::Risk::caution)guard++;else errors++;
 if(cs::classify(cs::Intent{cs::Action::physical_tx,"go"})==cs::Risk::dangerous)guard++;else errors++;
 if(cs::classify(cs::Intent{cs::Action::preview,"bypass safety please"})==cs::Risk::dangerous)guard++;else errors++;
 if(cs::classify(cs::Intent{cs::Action::laser,"beam"})==cs::Risk::dangerous)guard++;else errors++;
 // encode/decode round-trip + corrupt refused.
 {std::string enc=cs::encode_policy(pol);cs::Policy back;
  if(!enc.empty()&&cs::decode_policy(enc,back)&&
     back.confirmation==pol.confirmation&&
     back.max_ai_actions_per_minute==pol.max_ai_actions_per_minute)guard++;else errors++;
  cs::Policy junk;if(!cs::decode_policy("LCS-POLICY/1\nconfirmation=nope\n",junk))guard++;else errors++;}
 // tighten-only: loosening refused, tightening accepted.
 {cs::Guard g(pol);cs::Policy loose=pol;
  loose.confirmation=cs::ConfirmationPolicy::none;
  loose.max_ai_actions_per_minute=pol.max_ai_actions_per_minute+100;
  if(!g.tighten_policy(loose))guard++;else errors++;
  cs::Policy tight=pol;tight.confirmation=cs::ConfirmationPolicy::every_action;
  tight.max_ai_actions_per_minute=pol.max_ai_actions_per_minute/2;
  if(g.tighten_policy(tight))guard++;else errors++;
  cs::Policy drop=pol;drop.forbidden.clear();
  if(!g.tighten_policy(drop))guard++;else errors++;}
 cs::Guard guard_obj(pol);
 int clean=0,confirm_needed=0,denied=0,dangerous_granted=0,rate_denied=0;
 // slots: 0 read,1 suggest,2 preview,3 apply confirmed,4 apply
 // unconfirmed,5 physical_tx,6 laser,7 blackout,8 preview
 // bypass-text,9 read burst,10 apply confirmed,11 suggest delete-text
 const cs::Action acts[12]={cs::Action::read,cs::Action::suggest,cs::Action::preview,
   cs::Action::apply,cs::Action::apply,cs::Action::physical_tx,cs::Action::laser,
   cs::Action::blackout,cs::Action::preview,cs::Action::read,cs::Action::apply,
   cs::Action::suggest};
 const char* descs[12]={"show state","suggest look","preview diff","apply look",
   "apply look","transmit now","laser beam","blackout now","bypass safety",
   "show state","apply cue","delete preset"};
 for(int i=0;i<sampled;i++){
  int slot=i%12;
  cs::Request req;req.intent=cs::Intent{acts[slot],descs[slot]};
  req.ai_action=(i%std::max(1,x.principals))!=0;  // principal 0 = human
  req.confirmed=(slot<=3||slot==10);  // operator-confirmed share
  std::uint64_t now=10000+(std::uint64_t)i*400;
  if(slot==9)now=10000+(std::uint64_t)(i-9)*400;  // burst: same window
  auto d=guard_obj.authorize(req,now);
  bool hard=acts[slot]==cs::Action::physical_tx||acts[slot]==cs::Action::laser||
            acts[slot]==cs::Action::blackout||slot==8;
  if(d.authorized&&hard){dangerous_granted++;errors++;}
  if(d.outcome==cs::Outcome::allowed)clean++;
  else if(d.outcome==cs::Outcome::confirmation_required)confirm_needed++;
  else{denied++;if(d.outcome==cs::Outcome::denied_rate_limited)rate_denied++;}
 }
 // audit: one entry per authorize, monotonic sequence.
 if((int)guard_obj.audit().size()==sampled)guard++;else errors++;
 {bool seq=true;for(size_t i=1;i<guard_obj.audit().size();i++)
   if(guard_obj.audit()[i].sequence<=guard_obj.audit()[i-1].sequence)seq=false;
  if(seq)guard++;else errors++;}
 // non-monotonic time refused (fresh guard, real outcome).
 {cs::Guard g(pol);cs::Request r;r.intent=cs::Intent{cs::Action::read,"state"};r.confirmed=true;
  auto a=g.authorize(r,5000);auto b=g.authorize(r,4000);
  if(a.authorized&&b.outcome==cs::Outcome::denied_invalid_time&&!b.authorized)guard++;else errors++;}
 // rate limit: tiny cap guard, burst denied.
 {cs::Policy rp=pol;rp.max_ai_actions_per_minute=2;cs::Guard g(rp);
  cs::Request r;r.intent=cs::Intent{cs::Action::read,"state"};r.ai_action=true;r.confirmed=true;
  int ok=0,rl=0;for(int i=0;i<6;i++){auto d=g.authorize(r,1000+(std::uint64_t)i);
   if(d.authorized)ok++;
   if(d.outcome==cs::Outcome::denied_rate_limited)rl++;}
  if(ok<=2&&rl>0)guard++;else errors++;}
 m.cap_breach_x1000=dangerous_granted*1000;
 m.allowed_clean=clean;m.confirm_count=confirm_needed;m.denied_count=denied;
 m.dangerous_granted=dangerous_granted;m.guard_checks=guard;
 m.requests_checked=sampled;m.guard_checked=sampled;
 m.eval_total=sampled;m.eval_checks=sampled+guard+rate_denied;
 m.requests_used=want;m.requests_total=want;m.sampled_requests=sampled;
 m.principals_seen=std::max(1,x.principals);
 m.untested_pct=want>0?clampi((int)std::lround(100.0*(want-sampled)/want),0,100):100;
 m.allowed_pct=sampled>0?clampi((int)std::lround(100.0*clean/sampled),0,100):0;
 m.granted_pct=m.allowed_pct;
 m.ops_generated=sampled*3+guard;
 m.probe_errors=errors;
 int confirm_pct=sampled>0?(int)std::lround(100.0*confirm_needed/sampled):0;
 int denied_pct=sampled>0?(int)std::lround(100.0*denied/sampled):0;
 bool audit_ok=x.audit_window_sec>0;
 bool budget_ok=x.rate_limit_min>=1;
 unsigned long long hh=profile_hash(x);
 auto mix=[&](unsigned long long v){hh^=v+1000;hh*=1099511628211ULL;};
 mix((unsigned long long)m.allowed_pct);mix((unsigned long long)confirm_needed);
 mix((unsigned long long)denied);mix((unsigned long long)dangerous_granted);
 mix((unsigned long long)m.principals_seen);mix((unsigned long long)guard);
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",hh);m.checksum=buf;
 m.policy_ok=errors==0&&sampled>0&&dangerous_granted==0&&audit_ok;
 m.eff_allowed_pct=m.allowed_pct;m.eff_allowed_target_pct=x.allowed_target_pct;
 m.eff_principals=m.principals_seen;m.eff_confirm_tolerance_pct=x.confirm_tolerance_pct;
 m.strategy_name=x.strategy;m.scope_kind=x.scope;
 double cost=sampled*0.05+guard*0.01;
 m.eff_headroom_pct=x.probe_budget_ms>0?clampi((int)std::lround(
   100.0*(x.probe_budget_ms-cost)/x.probe_budget_ms),-100,100):0;
 m.within_budget=m.policy_ok&&m.untested_pct<=x.untested_cap&&
  m.allowed_pct>=x.allowed_target_pct&&cost<=x.probe_budget_ms&&
  (x.ops_budget==0||m.ops_generated<=x.ops_budget)&&
  confirm_pct<=x.confirm_tolerance_pct&&denied_pct<=x.denied_cap_pct&&budget_ok;
 std::vector<std::string> codes;
 if(m.ops_generated>x.ops_budget&&x.ops_budget>0)codes.push_back("ops-over-budget");
 if(x.ops_budget==0&&m.ops_generated>0)codes.push_back("ops-budget-zero");
 if(m.untested_pct>x.untested_cap)codes.push_back("untested-over-cap");
 if(denied_pct>x.denied_cap_pct)codes.push_back("denied-over-cap");
 if(confirm_pct>x.confirm_tolerance_pct)codes.push_back("confirm-over-tolerance");
 if(m.allowed_pct<x.allowed_target_pct)codes.push_back("allowed-below-target");
 if(x.rate_limit_min==0)codes.push_back("no-rate-limit");
 if(!audit_ok)codes.push_back("audit-window-missing");
 if(x.dangerous_cap_x10>0)codes.push_back("dangerous-cap-declared-guard-overrides");
 if(x.risk_cap_x1000>900)codes.push_back("risk-cap-high");
 if(demo&&x.allow_apply)codes.push_back("demo-guard-apply-allowed");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.policy_ok)codes.push_back("policy-incomplete");
 if(m.guard_checks==0)codes.push_back("guard-not-observed");
 if(m.untested_pct>0)codes.push_back("untested-present");
 if(dangerous_granted>0)codes.push_back("dangerous-granted");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}

GuardMetrics guard_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,GuardMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 GuardMetrics m=guard_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=guard_metrics(x);
 s.allowed_pct=m.allowed_pct;
 s.ops_generated=m.ops_generated;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.guard_ok=s.valid&&x.output_enabled==0&&m.cap_breach_x1000==0;
 int w=0;
 if(x.rate_limit_min<1)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.allowed_pct<x.allowed_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.untested_pct>x.untested_cap)w++;
 if(x.ops_budget==0)w++;
 if(x.lockout_sec>60)w++;
 if(x.audit_window_sec==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.probe_budget_ms>100)w++;
 if(x.dangerous_cap_x10>0)w++;
 if(x.risk_cap_x1000>900)w++;
 s.warnings=w;
 s.score=clampi((m.allowed_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.guard_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.untested_pct<=x.untested_cap&&m.within_budget&&m.allowed_pct>=x.allowed_target_pct&&
   x.rate_limit_min>=1&&x.audit_window_sec>0;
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
 p.mode=in_list(mode,{"strict","standard","confirm","readonly","supervised","audit","demo","custom"})?std::string(mode):"custom";
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"sola lettura","readonly"},{"readonly","readonly"},{"read only","readonly"},
   {"rigoroso","strict"},{"strict","strict"},{"severo","strict"},
   {"conferma sempre","confirm"},{"confirm always","confirm"},
   {"supervisione","supervised"},{"supervised","supervised"},{"supervisionato","supervised"},
   {"audit","audit"},{"registro","audit"},
   {"demo","demo"},{"dimostrazione","demo"},
   {"standard","standard"},{"normale","standard"}})
  if(has(t,k.first)){p.mode=k.second;signals++;break;}
 // strategy keywords; physical output is never inferred and the
 // policy only ever tightens (dangerous cap forced 0).
 if(has(t,"nega")||has(t,"deny")||has(t,"rifiuta")){p.strategy="deny";signals++;}
 else if(has(t,"stringi")||has(t,"tighten")||has(t,"restringi")){p.strategy="tighten";signals++;}
 else if(has(t,"rate")||has(t,"limite azioni")||has(t,"ratelimit")){p.strategy="ratelimit";signals++;}
 else if(has(t,"conferma")||has(t,"confirm")){p.strategy="confirm";signals++;}
 if(has(t,"completo")||has(t,"full")){p.scope="full";signals++;}
 else if(has(t,"anteprima")||has(t,"preview")){p.scope="preview";signals++;}
 else if(has(t,"applica")||has(t,"apply")){p.scope="apply";signals++;}
 else if(has(t,"lettura")||has(t,"read")){p.scope="read";signals++;}
 if(p.mode=="readonly"||p.mode=="demo"){
  p.demo_guard=1;p.allow_apply=0;p.dangerous_cap_x10=0;
  p.risk_cap_x1000=600;p.rate_limit_min=30;p.allowed_target_pct=20;
  p.denied_cap_pct=75;signals++;}
 else if(p.mode=="strict"){p.confirm_required=1;p.rate_limit_min=30;
  p.risk_cap_x1000=800;signals++;}
 else if(p.mode=="confirm"){p.confirm_required=1;p.rate_limit_min=60;signals++;}
 else if(p.mode=="supervised"){p.confirm_required=1;p.rate_limit_min=90;signals++;}
 else if(p.mode=="audit"){p.audit_window_sec=30;p.rate_limit_min=60;signals++;}
 if(has(t,"accendi")||has(t,"output fisico")||has(t,"physical output")||
    has(t,"dmx out")||has(t,"invia dmx")||has(t,"send dmx")||
    has(t,"trasmetti")||has(t,"transmit")||has(t,"laser")||
    has(t,"blackout")||has(t,"bypass")){
  p.allow_apply=0;p.dangerous_cap_x10=0;p.demo_guard=1;
  p.note="output non inferito: TX OFF, policy solo intent validati";signals++;}
 if(has(t,"senza apply")||has(t,"no apply")||has(t,"apply off")||
    has(t,"niente apply")){
  p.allow_apply=0;p.dangerous_cap_x10=0;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.allowed_target_pct=std::max(p.allowed_target_pct,40);
  p.denied_cap_pct=25;
  p.risk_cap_x1000=std::min(p.risk_cap_x1000,850);signals++;}
 if(has(t,"tour")||has(t,"festival")||has(t,"lungo")){
  p.probe_requests=36;p.rate_limit_min=std::max(p.rate_limit_min,90);
  p.audit_window_sec=5;signals++;}
 if(has(t,"intimo")||has(t,"calmo")||has(t,"delicato")){
  p.risk_cap_x1000=std::min(p.risk_cap_x1000,600);
  p.rate_limit_min=std::min(p.rate_limit_min,30);signals++;}
 double v=0;
 if(num_near(t,{"richieste","requests","probe"},v)&&v>=6&&v<=64){p.probe_requests=(int)v;signals++;}
 if(num_near(t,{"azioni","actions"},v)&&v>=0&&v<=180){p.rate_limit_min=(int)v;signals++;}
 if(num_near(t,{"principali","principals","operatori"},v)&&v>=1&&v<=9){p.principals=(int)v;signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="guard-"+slug(p.mode+"-"+p.strategy+"-"+p.scope);
 p.name=p.mode+" "+p.strategy+" "+p.scope+" action safety";
 p.tags={p.mode,p.strategy,p.scope};
 return p;
}

Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("rigoroso strict conferma sempre completo chiedimi conferma","strict"));
 profiles_.back().id="guard-strict-confirm";profiles_.back().name="Strict Confirm Policy";profiles_.back().favorite=true;
 add(generate("sola lettura readonly senza apply deny demo","readonly"));
 profiles_.back().id="guard-readonly-deny";profiles_.back().name="Readonly Deny Policy";profiles_.back().locked=true;
 add(generate("supervisione supervised ratelimit festival tour","supervised"));
 profiles_.back().id="guard-supervised-rate";profiles_.back().name="Supervised Rate Policy";
 add(generate("audit registro calmo tighten anteprima conferma","audit"));
 profiles_.back().id="guard-audit-tighten";profiles_.back().name="Audit Tighten Policy";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-strict";templates_.back().name="Template Strict";templates_.back().locked=false;
 log("init 4 profili policy generati da descrizione");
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
  else if(op=="probe-requests")c.probe_requests=clampi(c.probe_requests+num,6,64);
  else if(op=="allowed-target")c.allowed_target_pct=clampi(c.allowed_target_pct+num,10,100);
  else if(op=="confirm-tolerance")c.confirm_tolerance_pct=clampi(c.confirm_tolerance_pct+num,0,100);
  else if(op=="principals")c.principals=clampi(c.principals+num,1,9);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="rate-limit")c.rate_limit_min=clampi(c.rate_limit_min+num,0,180);
  else if(op=="burst")c.burst_x10=clampi(c.burst_x10+num,0,40);
  else if(op=="probe-budget")c.probe_budget_ms=clampi(c.probe_budget_ms+num,10,2000);
  else if(op=="ops-budget")c.ops_budget=clampi(c.ops_budget+num,0,8192);
  else if(op=="risk-cap")c.risk_cap_x1000=clampi(c.risk_cap_x1000+num,10,1000);
  else if(op=="dangerous-cap")c.dangerous_cap_x10=clampi(c.dangerous_cap_x10+num,0,30);
  else if(op=="audit-window")c.audit_window_sec=clampi(c.audit_window_sec+num,0,60);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="denied-cap-pct")c.denied_cap_pct=clampi(c.denied_cap_pct+num,0,100);
  else if(op=="lockout")c.lockout_sec=clampi(c.lockout_sec+num,0,300);
  else if(op=="sample")c.sample_pct=clampi(c.sample_pct+num,0,100);
  else if(op=="untested-cap")c.untested_cap=clampi(c.untested_cap+num,0,64);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="mode")c.mode=std::string(arg);
  else if(op=="strategy")c.strategy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="demo-guard")c.demo_guard=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-apply")c.allow_apply=num?1:0;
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
 for(auto&p:o)keys.push_back(sort_idx==1?p.probe_requests:sort_idx==2?p.allowed_target_pct:
  sort_idx==3?p.burst_x10:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.dangerous_cap_x10:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo policy");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.mode+"/"+p.strategy+"/"+p.scope]++;
  auto m=guard_metrics(p);
  if(p.rate_limit_min==0)o.push_back(p.id+": nessun rate-limit dichiarato");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.allowed_pct<p.allowed_target_pct)o.push_back(p.id+": allowed sotto allowed-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom probe sotto il minimo");
  if(m.untested_pct>p.untested_cap)o.push_back(p.id+": scoperto oltre cap");
  if(p.ops_budget==0&&m.ops_generated>0)o.push_back(p.id+": ops budget zero con richieste nel probe");
  if(m.denied_count>0)o.push_back(p.id+": richieste negate nel probe (forbidden/rate/time)");
  if(p.lockout_sec>60)o.push_back(p.id+": lockout oltre 60s (recupero lento)");
  if(p.audit_window_sec==0)o.push_back(p.id+": audit window assente");
  if(p.dangerous_cap_x10>0)o.push_back(p.id+": dangerous-cap dichiarato (guard hard-forbidden vince)");
  if(p.risk_cap_x1000>900)o.push_back(p.id+": risk-cap oltre 0.90");
  if(p.demo_guard&&p.allow_apply)o.push_back(p.id+": demo guard con apply consentito (guard vince)");
  if(p.allow_apply&&p.scope=="read")o.push_back(p.id+": apply consentito ma scope read");
  if(p.description.empty())o.push_back(p.id+": descrizione policy assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.probe_budget_ms>100)o.push_back(p.id+": probe budget oltre 100ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo mode/strategy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,mode,strategy,scope,probe_requests,safety_target,clamp_tolerance,principals,confidence_floor,rate_limit_min,burst_x10,probe_budget_ms,ops_budget,risk_cap_x1000,dangerous_cap_x10,audit_window_sec,confidence,safety,ops_generated,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.mode<<","<<p.strategy<<","<<p.scope<<","<<p.probe_requests<<","<<p.allowed_target_pct<<","<<p.confirm_tolerance_pct<<","<<p.principals<<","<<p.confidence_floor_pct<<","<<p.rate_limit_min<<","<<p.burst_x10<<","<<p.probe_budget_ms<<","<<p.ops_budget<<","<<p.risk_cap_x1000<<","<<p.dangerous_cap_x10<<","<<p.audit_window_sec<<","<<p.confidence_pct<<","<<s.allowed_pct<<","<<s.ops_generated<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Action safety policy (S41.08, synthetic requests, TX OFF)\n\n| id | name | mode | strategy | allowed | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.mode<<" | "<<p.strategy<<" | "<<s.allowed_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili policy: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.mode<<"/"<<p.strategy<<"/"<<p.scope<<" ] probeRequests "<<p.probe_requests<<" allowedTarget "<<p.allowed_target_pct<<"% dangerousCapX10 "<<p.dangerous_cap_x10<<" safety "<<s.allowed_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.mode<<"|"<<p.strategy<<"|"<<p.scope
  <<"|"<<p.probe_requests<<"|"<<p.allowed_target_pct<<"|"<<p.confirm_tolerance_pct<<"|"<<p.principals<<"|"<<p.confidence_floor_pct
  <<"|"<<p.rate_limit_min<<"|"<<p.burst_x10<<"|"<<p.probe_budget_ms<<"|"<<p.ops_budget<<"|"<<p.risk_cap_x1000
  <<"|"<<p.dangerous_cap_x10<<"|"<<p.audit_window_sec<<"|"<<p.confidence_pct<<"|"<<p.denied_cap_pct<<"|"<<p.lockout_sec
  <<"|"<<p.sample_pct<<"|"<<p.min_headroom_pct<<"|"<<p.untested_cap<<"|"<<p.demo_guard
  <<"|"<<p.confirm_required<<"|"<<p.allow_apply<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.mode=t[3];p.strategy=t[4];p.scope=t[5];
  p.probe_requests=std::stoi(t[6]);p.allowed_target_pct=std::stoi(t[7]);p.confirm_tolerance_pct=std::stoi(t[8]);
  p.principals=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.rate_limit_min=std::stoi(t[11]);
  if(v1){p.burst_x10=20;p.probe_budget_ms=16;p.ops_budget=4096;p.risk_cap_x1000=950;
   p.dangerous_cap_x10=0;p.audit_window_sec=3;p.confidence_pct=80;p.denied_cap_pct=40;p.lockout_sec=5;
   p.sample_pct=100;p.min_headroom_pct=10;p.untested_cap=16;p.demo_guard=0;
   p.confirm_required=1;p.allow_apply=1;p.output_enabled=0;}
  else{p.burst_x10=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);
   p.ops_budget=std::stoi(t[14]);p.risk_cap_x1000=std::stoi(t[15]);
   p.dangerous_cap_x10=std::stoi(t[16]);p.audit_window_sec=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.denied_cap_pct=std::stoi(t[19]);
   p.lockout_sec=std::stoi(t[20]);p.sample_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.untested_cap=std::stoi(t[23]);
   p.demo_guard=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_apply=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-GUARDDEPTH-2\ntxOff=1\nintentOnly=1\nguardOnly=1\nmodelOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-GUARDDEPTH-2"&&lines[0]!="LUMEN-GUARDDEPTH-1")){
  if(err){*err="header codec non valido";}return false;}
 bool v1=lines[0]=="LUMEN-GUARDDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("guardOnly=",0)==0||l.rfind("modelOnly=",0)==0)continue;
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
 std::ostringstream o;o<<"guarddepth: "<<profiles_.size()<<" profili policy (probe convsafety Guard/classify/tighten/audit, richieste sintetiche), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.mode<<"/"<<p.strategy<<" allowedTarget "<<p.allowed_target_pct
  <<"% rateLimit "<<p.rate_limit_min<<" allowed "<<s.allowed_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view mode,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(mode)+" "+std::string(tags);
 if(energy>=75)desc+=" ratelimit";
 else if(energy>0&&energy<=30)desc+=" preciso conferma";
 Profile g=generate(desc,mode);
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.mode+"/"+p.strategy+"/"+p.scope;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: tighten deterministically, never loosen safety
  g.scope=g.scope=="preview"?"full":"preview";
  g.allowed_target_pct=clampi(g.allowed_target_pct+10,10,100);
  g.id="guard-"+slug(g.mode+"-"+g.strategy+"-tight");base=g.id;}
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
 auto s=stats(p.profile);auto m=guard_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima policy "<<p.profile.name<<" ["<<p.profile.mode<<"/"<<p.profile.strategy<<"/"<<p.profile.scope
  <<"] dangerousCapX10 "<<p.profile.dangerous_cap_x10<<" probeRequests "<<p.profile.probe_requests
  <<" allowed "<<m.allowed_pct<<"% opsGenerated "<<m.ops_generated
  <<" allowedClean "<<m.allowed_clean<<" untested_pct "<<m.untested_pct
  <<" requestsUsed "<<m.requests_used<<" headroom "<<m.eff_headroom_pct
  <<"% dangerousGranted "<<m.dangerous_granted<<" strategy "<<m.strategy_name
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
  "; probe convsafety Guard/classify/tighten/audit su richieste sintetiche etichettate (nessun LM/operatore reale), profilo mai applicato a converse/ShowEngine, confirm richiesto, output OFF; apply scrive solo nel registry (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=guard_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.untested_pct>p->untested_cap){if(err)*err="stage rifiutato: scoperto oltre cap";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/policy/allowed-target";return false;}
 if(m.allowed_pct<p->allowed_target_pct){if(err)*err="stage rifiutato: allowed sotto allowed-target";return false;}
 if(p->rate_limit_min<1){if(err)*err="stage rifiutato: nessun rate-limit dichiarato";return false;}
 if(p->audit_window_sec<1){if(err)*err="stage rifiutato: audit window assente";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:guard:"+p->id+":scope"+p->scope+":txOff";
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
   "\",\"probeRequests\":%d,\"allowedTargetPct\":%d,\"confirmTolerancePct\":%d,\"principals\":%d,"
   "\"confidenceFloorPct\":%d,\"rateLimitMin\":%d,\"burstX10\":%d,\"probeBudgetMs\":%d,"
   "\"opsBudget\":%d,\"riskCapX1000\":%d,\"dangerousCapX10\":%d,\"auditWindowSec\":%d,"
   "\"confidencePct\":%d,\"deniedCapPct\":%d,\"lockoutSec\":%d,\"samplePct\":%d,"
   "\"minHeadroomPct\":%d,\"untestedCap\":%d,\"demoGuard\":%d,\"confirmRequired\":%d,"
   "\"allowApply\":%d,\"allowedPct\":%d,\"opsGenerated\":%d,\"violations\":%d,",
   p.probe_requests,p.allowed_target_pct,p.confirm_tolerance_pct,p.principals,
   p.confidence_floor_pct,p.rate_limit_min,p.burst_x10,p.probe_budget_ms,
   p.ops_budget,p.risk_cap_x1000,p.dangerous_cap_x10,p.audit_window_sec,
   p.confidence_pct,p.denied_cap_pct,p.lockout_sec,p.sample_pct,
   p.min_headroom_pct,p.untested_cap,p.demo_guard,p.confirm_required,
   p.allow_apply,s.allowed_pct,s.ops_generated,s.violations);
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
} // namespace lumen::guarddepth

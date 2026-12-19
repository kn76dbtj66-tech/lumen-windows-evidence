#include "lumen/gatedepth/gatedepth.hpp"
#include "lumen/mcp3/mcp3.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::gatedepth {
namespace {
namespace m3 = lumen::mcp3;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"gate":o;}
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
 int v[]={x.principals,x.allowed_target_pct,x.denied_tolerance_pct,x.toolGroups,
  x.confidence_floor_pct,x.scope_sets,x.probe_steps,x.probe_budget_ms,
  x.ops_budget,x.ttl_x1000,x.rollback_steps,x.audit_window,
  x.confidence_pct,x.conflict_cap_pct,x.retry_ms,x.sample_pct,
  x.min_headroom_pct,x.untested_cap,x.separation,x.confirm_required,
  x.allow_drafts,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.purpose,{"copilot","external","technician","automation","director","audit","readonly","custom"}))return bad("purpose non valido");
 if(!in_list(x.policy,{"strict","draft","separation","readonly"}))return bad("policy non valida (strict|draft|separation|readonly)");
 if(!in_list(x.scope,{"full","read","draft","confirm"}))return bad("scope non valido (full|read|draft|confirm)");
 if(x.principals<4||x.principals>240)return bad("principals 4..240");
 if(x.allowed_target_pct<30||x.allowed_target_pct>100)return bad("allowed-target 30..100");
 if(x.denied_tolerance_pct<0||x.denied_tolerance_pct>80)return bad("denied tolerance 0..80");
 if(x.toolGroups<1||x.toolGroups>7)return bad("toolGroups 1..7");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.scope_sets<0||x.scope_sets>16)return bad("scope-sets 0..16");
 if(x.probe_steps<1||x.probe_steps>32)return bad("probe steps 1..32");
 if(x.probe_budget_ms<10||x.probe_budget_ms>2000)return bad("probe budget 10..2000ms");
 if(x.ops_budget<0||x.ops_budget>8192)return bad("ops budget 0..8192");
 if(x.ttl_x1000<200||x.ttl_x1000>3000)return bad("ttl 200..3000");
 if(x.rollback_steps<0||x.rollback_steps>8)return bad("rollback steps 0..8");
 if(x.audit_window<0||x.audit_window>4096)return bad("audit window 0..4096");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.conflict_cap_pct<0||x.conflict_cap_pct>100)return bad("conflict cap pct 0..100");
 if(x.retry_ms<10||x.retry_ms>1000)return bad("retry-ms 10..1000");
 if(x.sample_pct<0||x.sample_pct>100)return bad("sample 0..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.untested_cap<0||x.untested_cap>64)return bad("untested cap 0..64");
 if((x.separation!=0&&x.separation!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_drafts!=0&&x.allow_drafts!=1))return bad("flag gate 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, virtual only)");
 return true;
}
GateMetrics gate_metrics_uncached(const Profile& x){
 GateMetrics m;
 // Real lumen::mcp3 gateway probe on a labelled synthetic show model:
 // hashed-token principals (probe tokens never stored/reported),
 // scope/mode authorize matrix, dispatcher read calls, pending-draft
 // create/preview/confirm/teach/rollback, forbidden output tool and
 // collection refused, anonymous/bad-token denied, rate-limit and
 // lockout, hash-chained audit verify, JSON round-trip. No transport,
 // socket, external client, real credential, ShowEngine or output.
 int want=clampi(x.principals,4,240);
 int checked=clampi((int)std::lround(want*clampi(x.sample_pct,0,100)/100.0),0,want);
 if(x.sample_pct>0&&checked==0)checked=1;
 int registered=std::min(checked,100);  // probe bounded, declared
 int grant_n=registered>0?clampi((int)std::lround(
   registered*x.allowed_target_pct/100.0),0,registered):0;
 bool sep=x.separation!=0||x.policy=="separation"||x.policy=="strict";
 m3::Dispatcher d;
 d.auth.mode=x.policy=="readonly"?m3::Mode::ReadOnly
            :x.policy=="draft"?m3::Mode::Draft:m3::Mode::Full;
 d.auth.requireAuth=true;
 d.auth.rateReadPerMin=100000;d.auth.rateWritePerMin=100000;
 d.store.separationOfDuties=sep;
 d.store.draftTtlMs=3600LL*x.ttl_x1000;
 m3::ShowModel show;
 show["fixtures"]["fx1"]=m3::Json(m3::Json::Object{{"name",m3::Json("Front 1")},{"type",m3::Json("wash")}});
 show["cues"]["cue1"]=m3::Json(m3::Json::Object{{"name",m3::Json("Intro")},{"fade",m3::Json(2.0)}});
 d.store.seedShow(show);
 auto granted_scopes=[&]{
  if(x.scope=="read")return m3::parseScopes("read");
  if(x.scope=="draft")return m3::parseScopes("read,draft,teach");
  if(x.scope=="confirm")return m3::parseScopes("read,draft,confirm,teach,audit");
  return m3::parseScopes("read,draft,confirm,rollback,teach,audit");};
 int errors=0;
 for(int i=0;i<registered;i++){
  m3::Principal p;p.id="gate-probe-"+std::to_string(i);
  p.tokenHashHex=m3::hashToken("gate-probe-token-"+std::to_string(i));
  p.scopes=i<grant_n?granted_scopes():0;
  p.denyTools={"lumen.output*","lumen.*transmit*","lumen.*dmx*"};
  if(!d.auth.addPrincipal(p).empty())errors++;}
 // Authorize matrix over the representative tool for the scope.
 const char* rep_tool=x.scope=="read"?"lumen.show_summary"
   :x.scope=="draft"?"lumen.draft_modification"
   :x.scope=="confirm"?"lumen.confirm_draft":"lumen.rollback";
 const m3::ToolDef* rep=d.registry.find(rep_tool);
 if(!rep)errors++;
 int allowed=0;
 for(int i=0;i<registered;i++){
  const m3::Principal* p=d.auth.find("gate-probe-"+std::to_string(i));
  if(p&&rep&&d.auth.authorize(p,*rep).allowed)allowed++;}
 m.allowed_calls=allowed;
 m.denied_calls=registered-allowed;
 m.principals_used=want;
 m.calls_total=checked;m.calls_max=checked;
 m.scope_sets_seen=grant_n>0&&grant_n<registered?2:1;
 m.separation_checks=sep?1:0;
 unsigned long long hh=1469598103934665603ULL;
 auto mix=[&](unsigned long long v){hh^=v+1000;hh*=1099511628211ULL;};
 mix((unsigned long long)allowed);mix((unsigned long long)registered);
 // Dispatcher read calls cycled over tool groups (real calls, audited).
 const char* read_tools[7]={"lumen.show_summary","lumen.diagnostics",
   "lumen.auth_whoami","lumen.list_entities","lumen.docs_search",
   "lumen.list_drafts","lumen.ai_explain"};
 int groups=clampi(x.toolGroups,1,7);
 std::int64_t now=1000;
 for(int g=0;g<groups;g++)for(int s=0;s<clampi(x.probe_steps,1,32);s++){
  m3::Json args=m3::Json::Object{};
  std::string tool=read_tools[g%7];
  if(tool=="lumen.list_entities")args.set("collection",m3::Json("fixtures"));
  if(tool=="lumen.docs_search")args.set("query",m3::Json("draft confirm"));
  if(tool=="lumen.ai_explain")args.set("subject",m3::Json("cues"));
  auto r=d.call(tool,args,"gate-probe-token-0","gate-probe",now+=10);
  m.calls_checked++;m.sampled_principals++;
  if(grant_n>0&&!r.ok())errors++;
  mix(r.ok()?1:0);}
 // Forbidden output surface refused by construction + dispatch.
 if(!m3::isForbiddenToolName("lumen.output.transmit"))errors++;
 if(!m3::isForbiddenCollection("output"))errors++;
 if(d.call("lumen.output.transmit",m3::Json::Object{},
     "gate-probe-token-0","gate-probe",now+=10).ok())errors++;
 if(d.call("lumen.list_entities",
     m3::Json(m3::Json::Object{{"collection",m3::Json("output")}}),
     "gate-probe-token-0","gate-probe",now+=10).ok())errors++;
 // Anonymous and bad-token write attempts denied.
 m3::Json draft_args=m3::Json::Object{};
 draft_args.set("description",m3::Json("Gate probe cue"));
 {m3::Json op=m3::Json::Object{};op.set("op",m3::Json("add"));
  op.set("collection",m3::Json("cues"));op.set("key",m3::Json("cue-gate"));
  m3::Json fields=m3::Json::Object{};fields.set("name",m3::Json("Gate cue"));
  op.set("fields",fields);
  m3::Json ops=m3::Json::Array{};ops.push(op);
  draft_args.set("ops",ops);draft_args.set("baseRevision",m3::Json(0));}
 if(d.call("lumen.draft_modification",draft_args,"","gate-probe",now+=10).ok())errors++;
 if(d.call("lumen.show_summary",m3::Json::Object{},
     "gate-probe-wrong","gate-probe",now+=10).ok())errors++;
 // Pending-draft lifecycle (never a direct mutation).
 bool draft_expected=x.allow_drafts&&x.policy!="readonly"&&x.scope!="read"&&grant_n>0;
 if(draft_expected){
  int cycles=(x.scope=="full"&&x.policy!="draft")?std::max(1,clampi(x.rollback_steps,0,8)):1;
  for(int cycle=0;cycle<cycles;cycle++){
   std::int64_t base=d.store.revision();
   draft_args.set("baseRevision",m3::Json((long long)base));
   auto created=d.call("lumen.draft_modification",draft_args,
     "gate-probe-token-0","gate-probe",now+=10);
   if(!created.ok()||!created.content.find("draftId")){errors++;break;}
   m.drafts_created++;m.ops_generated++;
   std::string draft_id=created.content.find("draftId")->asString();
   auto preview=d.call("lumen.draft_preview",
     m3::Json(m3::Json::Object{{"draftId",m3::Json(draft_id)}}),
     "gate-probe-token-0","gate-probe",now+=10);
   if(preview.ok())m.draft_previews++;else errors++;
   if(sep&&grant_n>=2){
    auto self=d.call("lumen.confirm_draft",
      m3::Json(m3::Json::Object{{"draftId",m3::Json(draft_id)},{"confirm",m3::Json(true)}}),
      "gate-probe-token-0","gate-probe",now+=10);
    if(self.ok())errors++;else m.separation_checks++;}
   const char* confirmer=(sep&&grant_n>=2)?"gate-probe-token-1":"gate-probe-token-0";
   bool can_confirm=x.scope=="confirm"||x.scope=="full";
   auto confirmed=d.call("lumen.confirm_draft",
     m3::Json(m3::Json::Object{{"draftId",m3::Json(draft_id)},{"confirm",m3::Json(true)}}),
     confirmer,"gate-probe",now+=10);
   if(can_confirm&&!confirmed.ok())errors++;
   if(!can_confirm&&confirmed.ok())errors++;
   if(can_confirm){
    auto teach=d.call("lumen.teach_feedback",
      m3::Json(m3::Json::Object{{"draftId",m3::Json(draft_id)},{"verdict",m3::Json("accept")}}),
      confirmer,"gate-probe",now+=10);
    if(!teach.ok())errors++;
    if(x.scope=="full"&&x.policy!="draft"&&x.rollback_steps>0){
     auto rb=d.call("lumen.rollback",
       m3::Json(m3::Json::Object{{"toRevision",m3::Json((long long)base)},{"confirm",m3::Json(true)}}),
       confirmer,"gate-probe",now+=10);
     if(rb.ok())m.rollbacks_done++;else errors++;}}
   mix((unsigned long long)d.store.revision());
   if(x.rollback_steps==0)break;}}
 // Rate-limit bucket + failed-auth lockout on isolated authenticators.
 {m3::Authenticator rl;rl.rateReadPerMin=2;bool refused=false;
  for(int i=0;i<8;i++){auto e=rl.checkRate("gate-probe-0",false,5000);
   if(!e.ok()){refused=e.retryAfterMs>0;break;}}
  if(!refused)errors++;}
 {m3::Authenticator lk;lk.maxAuthFailures=3;bool locked=false;
  for(int i=0;i<6;i++){auto id=lk.authenticate("gate-probe-wrong","src",6000+i);
   if(id.error.code==m3::ErrorCode::Locked)locked=true;}
  if(!locked)errors++;}
 // Hash-chained audit + JSON round-trip (hashes only, no token text).
 if(!d.store.verifyAudit())errors++;
 {m3::DraftStore back;
  if(!back.deserialize(d.store.serialize()).empty()||
     back.revision()!=d.store.revision())m.roundtrip_error_x1000=1000;
  m3::Authenticator aback;
  std::string ser=d.auth.serialize().dump();
  if(ser.find("gate-probe-token")!=std::string::npos)errors++;
  if(!aback.deserialize(d.auth.serialize()).empty())m.roundtrip_error_x1000=1000;}
 m.conflicts=errors;
 m.changed=m.ops_generated;
 m.untested_pct=want>0?clampi((int)std::lround(100.0*(want-checked)/want),0,100):100;
 m.allowed_pct=registered>0?clampi((int)std::lround(100.0*allowed/registered),0,100):0;
 int denied_pct=registered>0?(int)std::lround(100.0*m.denied_calls/registered):100;
 int conflict_pct=registered>0?(int)std::lround(100.0*m.conflicts/std::max(1,registered)):0;
 m.draft_pct=m.calls_checked>0?(int)std::lround(100.0*m.draft_previews/std::max(1,m.calls_checked)):0;
 mix((unsigned long long)m.ops_generated);mix((unsigned long long)m.untested_pct);
 mix((unsigned long long)want);mix((unsigned long long)m.rollbacks_done);
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",hh);m.checksum=buf;
 bool window_ok=x.audit_window==0||m.calls_max<=x.audit_window;
 bool scope_ok=x.scope_sets>0&&m.scope_sets_seen<=x.scope_sets;
 m.gate_ok=m.conflicts==0&&checked>0&&window_ok&&m.roundtrip_error_x1000==0;
 m.eff_allowed_pct=m.allowed_pct;m.eff_allowed_target_pct=x.allowed_target_pct;
 m.eff_scope_sets=m.scope_sets_seen;m.eff_denied_tolerance_pct=x.denied_tolerance_pct;
 m.policy_name=x.policy;m.scope_kind=x.scope;
 double cost=m.calls_checked*0.01+registered*0.02;
 m.eff_headroom_pct=x.probe_budget_ms>0?clampi((int)std::lround(
   100.0*(x.probe_budget_ms-cost)/x.probe_budget_ms),-100,100):0;
 m.within_budget=m.gate_ok&&m.untested_pct<=x.untested_cap&&
  m.allowed_pct>=x.allowed_target_pct&&cost<=x.probe_budget_ms&&
  (x.ops_budget==0||m.ops_generated<=x.ops_budget)&&
  denied_pct<=x.denied_tolerance_pct&&conflict_pct<=x.conflict_cap_pct&&scope_ok;
 std::vector<std::string> codes;
 if(m.ops_generated>x.ops_budget&&x.ops_budget>0)codes.push_back("ops-over-budget");
 if(x.ops_budget==0&&m.ops_generated>0)codes.push_back("ops-budget-zero");
 if(m.untested_pct>x.untested_cap)codes.push_back("untested-over-cap");
 if(conflict_pct>x.conflict_cap_pct)codes.push_back("conflict-pct-over-cap");
 if(denied_pct>x.denied_tolerance_pct)codes.push_back("denied-over-tolerance");
 if(m.allowed_pct<x.allowed_target_pct)codes.push_back("allowed-below-target");
 if(m.drafts_created>0&&!x.allow_drafts)codes.push_back("drafts-not-allowed");
 if(x.scope_sets==0)codes.push_back("no-scope-cap");
 if(!scope_ok)codes.push_back("scope-sets-over-cap");
 if(x.policy=="readonly"&&m.drafts_created>0)codes.push_back("readonly-draft-created");
 if(draft_expected&&m.drafts_created==0)codes.push_back("draft-not-observed");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.gate_ok)codes.push_back("gate-incomplete");
 if(!window_ok)codes.push_back("audit-window-over");
 if(sep&&m.separation_checks==0)codes.push_back("separation-not-observed");
 if(x.rollback_steps>0&&x.scope=="full"&&x.policy!="draft"&&x.policy!="readonly"&&
    m.rollbacks_done==0)codes.push_back("rollback-not-observed");
 if(m.untested_pct>0)codes.push_back("untested-present");
 if(m.roundtrip_error_x1000>5)codes.push_back("roundtrip-error-high");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}
GateMetrics gate_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,GateMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 GateMetrics m=gate_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=gate_metrics(x);
 s.allowed_pct=m.allowed_pct;
 s.ops_generated=m.ops_generated;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&(m.drafts_created==0||x.allow_drafts==1);
 int w=0;
 if(x.toolGroups>x.audit_window&&x.audit_window>0)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.allowed_pct<x.allowed_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.untested_pct>x.untested_cap)w++;
 if(x.scope_sets<1)w++;
 if(x.ops_budget==0)w++;
 if(x.retry_ms<=10)w++;
 if(x.audit_window==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.probe_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.allowed_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.untested_pct<=x.untested_cap&&m.within_budget&&m.allowed_pct>=x.allowed_target_pct&&x.scope_sets>=1&&
   (m.drafts_created==0||x.allow_drafts==1);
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
 p.purpose=in_list(purpose,{"copilot","external","technician","automation","director","audit","readonly","custom"})?std::string(purpose):"custom";
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"copilot","copilot"},{"esterno","external"},{"external","external"},{"tecnico","technician"},{"technician","technician"},
   {"automazione","automation"},{"automation","automation"},{"director","director"},{"regia","director"},{"audit","audit"},
   {"sola lettura","readonly"},{"read-only","readonly"},{"readonly","readonly"}})
  if(has(t,k.first)){p.purpose=k.second;signals++;break;}
 // validation policy keywords; physical output is never inferred
 if(has(t,"separazione")||has(t,"separation")||has(t,"quattro occhi")||has(t,"four eyes")){p.policy="separation";p.separation=1;signals++;}
 else if(has(t,"sola lettura")||has(t,"read-only")||has(t,"readonly")||has(t,"solo lettura")){p.policy="readonly";p.allow_drafts=0;signals++;}
 else if(has(t,"bozza")||has(t,"draft")||has(t,"proposta")){p.policy="draft";signals++;}
 else if(has(t,"rigido")||has(t,"strict")||has(t,"gateway")||has(t,"validazione")){p.policy="strict";p.separation=1;signals++;}
 if(has(t,"conferma")||has(t,"confirm")){p.scope="confirm";signals++;}
 else if(has(t,"completo")||has(t,"full")||has(t,"rollback")){p.scope="full";signals++;}
 else if(has(t,"lettura")||has(t,"read")){p.scope="read";signals++;}
 else if(has(t,"draft")||has(t,"bozza")){p.scope="draft";signals++;}
 if(has(t,"accendi")||has(t,"output fisico")||has(t,"physical output")||
    has(t,"dmx out")||has(t,"invia dmx")||has(t,"send dmx")||
    has(t,"trasmetti")||has(t,"transmit")){
  p.policy="readonly";p.allow_drafts=0;p.scope="read";
  p.note="output non inferito: TX OFF, gateway solo intent validati";signals++;}
 if(has(t,"senza draft")||has(t,"no draft")||has(t,"niente bozze")){
  p.allow_drafts=0;signals++;}
 if(has(t,"automatico")||has(t,"automatic")){
  p.separation=1;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.allowed_target_pct=95;p.conflict_cap_pct=5;p.ttl_x1000=2200;signals++;}
 if(has(t,"tour")||has(t,"multi-operatore")||has(t,"multi operator")){
  p.principals=120;p.scope_sets=4;p.ops_budget=2048;signals++;}
 double v=0;
 if(num_near(t,{"principal","utenti","users","principals"},v)&&v>=4&&v<=240){p.principals=(int)v;signals++;}
 if(num_near(t,{"scope-set","scope set","scope_sets"},v)&&v>=0&&v<=16){p.scope_sets=(int)v;signals++;}
 if(num_near(t,{"gruppi","tool groups","tools"},v)&&v>=1&&v<=7){p.toolGroups=(int)v;signals++;}
 if(num_near(t,{"ttl"},v)&&v>=200&&v<=3000){p.ttl_x1000=(int)v;signals++;}
 if(num_near(t,{"passi","steps","chiamate"},v)&&v>=1&&v<=32){p.probe_steps=(int)v;signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="gate-"+slug(p.purpose+"-"+p.policy+"-"+p.scope);
 p.name=p.purpose+" "+p.policy+" "+p.scope+" gateway";
 p.tags={p.purpose,p.policy,p.scope};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("copilot tour separazione completo rollback, chiedimi prima","copilot"));
 profiles_.back().id="gate-copilot-separation";profiles_.back().name="Copilot Separation Gateway";profiles_.back().favorite=true;
 add(generate("AI esterno bozza draft proposta","external"));
 profiles_.back().id="gate-external-draft";profiles_.back().name="External Draft Gateway";
 add(generate("tecnico sola lettura preciso accurato","technician"));
 profiles_.back().id="gate-technician-readonly";profiles_.back().name="Technician Readonly Gateway";profiles_.back().locked=true;
 add(generate("automazione gateway validazione conferma automatico","automation"));
 profiles_.back().id="gate-automation-confirm";profiles_.back().name="Automation Confirm Gateway";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-copilot";templates_.back().name="Template Copilot Separation";templates_.back().locked=false;
 log("init 4 profili gate generati da descrizione");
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
  else if(op=="principals")c.principals=clampi(c.principals+num,4,240);
  else if(op=="allowed-target")c.allowed_target_pct=clampi(c.allowed_target_pct+num,30,100);
  else if(op=="denied-tolerance")c.denied_tolerance_pct=clampi(c.denied_tolerance_pct+num,0,80);
  else if(op=="tool-groups")c.toolGroups=clampi(c.toolGroups+num,1,7);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="scope-sets")c.scope_sets=clampi(c.scope_sets+num,0,16);
  else if(op=="probe-steps")c.probe_steps=clampi(c.probe_steps+num,1,32);
  else if(op=="probe-budget")c.probe_budget_ms=clampi(c.probe_budget_ms+num,10,2000);
  else if(op=="ops-budget")c.ops_budget=clampi(c.ops_budget+num,0,8192);
  else if(op=="ttl")c.ttl_x1000=clampi(c.ttl_x1000+num,200,3000);
  else if(op=="rollback-steps")c.rollback_steps=clampi(c.rollback_steps+num,0,8);
  else if(op=="audit-window")c.audit_window=clampi(c.audit_window+num,0,4096);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="conflict-cap-pct")c.conflict_cap_pct=clampi(c.conflict_cap_pct+num,0,100);
  else if(op=="retry-ms")c.retry_ms=clampi(c.retry_ms+num,10,1000);
  else if(op=="sample")c.sample_pct=clampi(c.sample_pct+num,0,100);
  else if(op=="untested-cap")c.untested_cap=clampi(c.untested_cap+num,0,64);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="policy")c.policy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="separation")c.separation=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-drafts")c.allow_drafts=num?1:0;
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
 for(auto&p:o)keys.push_back(sort_idx==1?p.principals:sort_idx==2?p.allowed_target_pct:
  sort_idx==3?p.probe_steps:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.rollback_steps:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo gate");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.purpose+"/"+p.policy+"/"+p.scope]++;
  auto m=gate_metrics(p);
  if(p.toolGroups>p.audit_window&&p.audit_window>0)o.push_back(p.id+": tool groups oltre audit window");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.allowed_pct<p.allowed_target_pct)o.push_back(p.id+": allowed sotto allowed-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom probe sotto il minimo");
  if(m.untested_pct>p.untested_cap)o.push_back(p.id+": scoperto oltre cap");
  if(p.scope_sets==0)o.push_back(p.id+": nessun scope-set dichiarato");
  if(p.ops_budget==0&&m.ops_generated>0)o.push_back(p.id+": ops budget zero con draft nel probe");
  if(m.denied_calls>0)o.push_back(p.id+": principal negati nel probe (scope/mode)");
  if(p.retry_ms<=10)o.push_back(p.id+": retry-ms al minimo (rate-limit aggressivo)");
  if(p.audit_window==0)o.push_back(p.id+": audit window zero");
  if(p.description.empty())o.push_back(p.id+": descrizione gateway assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.probe_budget_ms>100)o.push_back(p.id+": probe budget oltre 100ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo purpose/policy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,purpose,policy,scope,principals,allowed_target,denied_tolerance,toolGroups,confidence_floor,scope_sets,probe_steps,probe_budget_ms,ops_budget,ttl_x1000,rollback_steps,audit_window,confidence,allowed,ops_generated,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.policy<<","<<p.scope<<","<<p.principals<<","<<p.allowed_target_pct<<","<<p.denied_tolerance_pct<<","<<p.toolGroups<<","<<p.confidence_floor_pct<<","<<p.scope_sets<<","<<p.probe_steps<<","<<p.probe_budget_ms<<","<<p.ops_budget<<","<<p.ttl_x1000<<","<<p.rollback_steps<<","<<p.audit_window<<","<<p.confidence_pct<<","<<s.allowed_pct<<","<<s.ops_generated<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# External-AI gateway (S32.03, synthetic principals, TX OFF)\n\n| id | name | purpose | policy | valid | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.policy<<" | "<<s.allowed_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili gate: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.policy<<"/"<<p.scope<<" ] principals "<<p.principals<<" allowedTarget "<<p.allowed_target_pct<<"% probeSteps "<<p.probe_steps<<" allowed "<<s.allowed_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.policy<<"|"<<p.scope
  <<"|"<<p.principals<<"|"<<p.allowed_target_pct<<"|"<<p.denied_tolerance_pct<<"|"<<p.toolGroups<<"|"<<p.confidence_floor_pct
  <<"|"<<p.scope_sets<<"|"<<p.probe_steps<<"|"<<p.probe_budget_ms<<"|"<<p.ops_budget<<"|"<<p.ttl_x1000
  <<"|"<<p.rollback_steps<<"|"<<p.audit_window<<"|"<<p.confidence_pct<<"|"<<p.conflict_cap_pct<<"|"<<p.retry_ms
  <<"|"<<p.sample_pct<<"|"<<p.min_headroom_pct<<"|"<<p.untested_cap<<"|"<<p.separation
  <<"|"<<p.confirm_required<<"|"<<p.allow_drafts<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.policy=t[4];p.scope=t[5];
  p.principals=std::stoi(t[6]);p.allowed_target_pct=std::stoi(t[7]);p.denied_tolerance_pct=std::stoi(t[8]);
  p.toolGroups=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.scope_sets=std::stoi(t[11]);
  if(v1){p.probe_steps=8;p.probe_budget_ms=16;p.ops_budget=1024;p.ttl_x1000=1000;
   p.rollback_steps=1;p.audit_window=512;p.confidence_pct=80;p.conflict_cap_pct=10;p.retry_ms=40;
   p.sample_pct=100;p.min_headroom_pct=10;p.untested_cap=16;p.separation=1;
   p.confirm_required=1;p.allow_drafts=1;p.output_enabled=0;}
  else{p.probe_steps=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);
   p.ops_budget=std::stoi(t[14]);p.ttl_x1000=std::stoi(t[15]);
   p.rollback_steps=std::stoi(t[16]);p.audit_window=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.conflict_cap_pct=std::stoi(t[19]);
   p.retry_ms=std::stoi(t[20]);p.sample_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.untested_cap=std::stoi(t[23]);
   p.separation=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_drafts=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-GATEDEPTH-2\ntxOff=1\nintentOnly=1\ngateOnly=1\nmodelOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-GATEDEPTH-2"&&lines[0]!="LUMEN-GATEDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-GATEDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("gateOnly=",0)==0||l.rfind("modelOnly=",0)==0)continue;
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
 std::ostringstream o;o<<"gatedepth: "<<profiles_.size()<<" profili gate (probe mcp3 dispatcher/auth/draft, nessun transport), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.purpose<<"/"<<p.policy<<" allowedTarget "<<p.allowed_target_pct
  <<"% scopeSets "<<p.scope_sets<<" allowed "<<s.allowed_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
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
  g.scope=g.scope=="confirm"?"full":"confirm";
  g.allowed_target_pct=clampi(g.allowed_target_pct+10,30,100);
  g.id="gate-"+slug(g.purpose+"-"+g.policy+"-tight");base=g.id;}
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
 auto s=stats(p.profile);auto m=gate_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima gate "<<p.profile.name<<" ["<<p.profile.purpose<<"/"<<p.profile.policy<<"/"<<p.profile.scope
  <<"] probeSteps "<<p.profile.probe_steps<<" principals "<<p.profile.principals
  <<" allowed "<<m.allowed_pct<<"% opsGenerated "<<m.ops_generated
  <<" allowedCalls "<<m.allowed_calls<<" untested_pct "<<m.untested_pct
  <<" principalsUsed "<<m.principals_used<<" headroom "<<m.eff_headroom_pct
  <<"% rollbacksDone "<<m.rollbacks_done<<" policy "<<m.policy_name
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
  "; probe mcp3 dispatcher/auth/draft su show model sintetico etichettato, token probe mai salvati, confirm richiesto, output OFF; apply scrive solo nel registry (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=gate_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.untested_pct>p->untested_cap){if(err)*err="stage rifiutato: scoperto oltre cap";return false;}
 if(m.drafts_created>0&&!p->allow_drafts){if(err)*err="stage rifiutato: draft non consentiti";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/gate/allowed-target";return false;}
 if(m.allowed_pct<p->allowed_target_pct){if(err)*err="stage rifiutato: allowed sotto allowed-target";return false;}
 if(p->scope_sets<1){if(err)*err="stage rifiutato: nessuno scope-set dichiarato";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:gate:"+p->id+":scope"+p->scope+":txOff";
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
   "\",\"principals\":%d,\"allowedTargetPct\":%d,\"deniedTolerancePct\":%d,\"toolGroups\":%d,"
   "\"confidenceFloorPct\":%d,\"scopeSets\":%d,\"probeSteps\":%d,\"probeBudgetMs\":%d,"
   "\"opsBudget\":%d,\"ttlX1000\":%d,\"rollbackSteps\":%d,\"auditWindow\":%d,"
   "\"confidencePct\":%d,\"conflictCapPct\":%d,\"retryMs\":%d,\"samplePct\":%d,"
   "\"minHeadroomPct\":%d,\"untestedCap\":%d,\"separation\":%d,\"confirmRequired\":%d,"
   "\"allowDrafts\":%d,\"allowedPct\":%d,\"opsGenerated\":%d,\"violations\":%d,",
   p.principals,p.allowed_target_pct,p.denied_tolerance_pct,p.toolGroups,
   p.confidence_floor_pct,p.scope_sets,p.probe_steps,p.probe_budget_ms,
   p.ops_budget,p.ttl_x1000,p.rollback_steps,p.audit_window,
   p.confidence_pct,p.conflict_cap_pct,p.retry_ms,p.sample_pct,
   p.min_headroom_pct,p.untested_cap,p.separation,p.confirm_required,
   p.allow_drafts,s.allowed_pct,s.ops_generated,s.violations);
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
} // namespace lumen::gatedepth

#include "lumen/checkdepth/checkdepth.hpp"
#include "lumen/rigcheck/diagnostics.hpp"
#include "lumen/rigcheck/checklist.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::checkdepth {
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
 int v[]={x.universe_count,x.pass_target_pct,x.voltage_margin_pct,x.spare_checks,
  x.confidence_floor_pct,x.category_count,x.probe_fixtures,x.probe_budget_ms,
  x.blocker_budget,x.rule_span,x.recheck_passes,x.issue_cache,
  x.confidence_pct,x.warning_cap_pct,x.signoff_timeout_s,x.check_pct,
  x.min_headroom_pct,x.issue_cap,x.strict_gate,x.confirm_required,
  x.allow_waiver,x.reserve_checks,x.autosave_s,x.fixture_cap,x.waiver_required,
  x.severity_tier,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
const int kSpans[]={640,854,1280,1600,1920,2560,3840};  // address span set
bool span_ok(int r){for(int v:kSpans)if(v==r)return true;return false;}
int snap_span(double v){int best=kSpans[0];
 for(int r:kSpans)if(std::abs(r-v)<std::abs(best-v))best=r;return best;}
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}))return bad("purpose non valido");
 if(!in_list(x.policy,{"advisory","patchfirst","powerfirst","balanced","strict"}))return bad("policy non valida (advisory|patchfirst|powerfirst|balanced|strict)");
 if(!in_list(x.scope,{"universe","group","rig","show"}))return bad("scope non valido (universe|group|rig|show)");
 if(x.universe_count<1||x.universe_count>8)return bad("universe-count 1..8");
 if(x.pass_target_pct<5||x.pass_target_pct>95)return bad("pass-target 5..95");
 if(x.voltage_margin_pct<0||x.voltage_margin_pct>20)return bad("voltage-margin 0..20");
 if(x.spare_checks<1||x.spare_checks>32)return bad("spare-checks 1..32");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.category_count<0||x.category_count>8)return bad("category-count 0..8");
 if(x.probe_fixtures<1||x.probe_fixtures>32)return bad("probe-fixtures 1..32");
 if(x.probe_budget_ms<10||x.probe_budget_ms>2000)return bad("probe budget 10..2000ms");
 if(x.blocker_budget<0||x.blocker_budget>64)return bad("error budget 0..64");
 if(!span_ok(x.rule_span))return bad("rule-span non standard (640..3840)");
 if(x.recheck_passes<0||x.recheck_passes>3)return bad("recheck-passes 0..3");
 if(x.issue_cache<0||x.issue_cache>128)return bad("row cache 0..128");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.warning_cap_pct<0||x.warning_cap_pct>100)return bad("free cap pct 0..100");
 if(x.signoff_timeout_s<0||x.signoff_timeout_s>120)return bad("lock timeout 0..120");
 if(x.check_pct<5||x.check_pct>150)return bad("check-pct pct 5..150");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.issue_cap<0||x.issue_cap>8192)return bad("issue-cap 0..8192");
 if((x.strict_gate!=0&&x.strict_gate!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_waiver!=0&&x.allow_waiver!=1))return bad("flag checker 0/1");
 if(x.reserve_checks<240||x.reserve_checks>2160||x.reserve_checks%2)return bad("reserve-checks 240..2160 pari");
 if(x.autosave_s<1||x.autosave_s>120)return bad("autosave 1..120");
 if(x.fixture_cap<0||x.fixture_cap>400)return bad("fixture-cap 0..400");
 if(x.waiver_required!=0&&x.waiver_required!=1)return bad("waiver-required 0/1");
 if(x.severity_tier<0||x.severity_tier>3)return bad("severity-tier 0..3");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, registry in memoria, nessuno show applicato)");
 return true;
}
CheckMetrics check_metrics_uncached(const Profile& x){
 CheckMetrics m;
 // Real lumen::rigcheck probe, bounded and in-memory: synthetic
 // fixtures (labelled synthetic; NO show read, no fixture probed,
 // no RDM, no output) through diagnoseRig + patchIssues +
 // PreShowChecklist (build, manual sign-off, blocker waiver with
 // reason, text/Markdown/CSV reports). A second fault rig proves
 // the rules fire: address overlap, low supply voltage, unpatched.
 namespace rc=lumen::rigcheck;
 int fixtures=std::max(1,x.probe_fixtures);
 int footprint=(x.scope=="group")?5:(x.scope=="rig")?1:(x.scope=="show")?16:24;
 std::vector<rc::FixtureDiag> rig; std::set<int> universes;
 int universe=1,address=1,fixtures_ok=0;
 for(int i=0;i<fixtures;i++){
  if(address+footprint-1>512){
   if((x.allow_waiver||x.waiver_required)&&universe<x.universe_count){universe++;address=1;}
   else break;
  }
  rc::FixtureDiag f; f.fixtureId=i+1;
  f.name="Check "+x.policy+" "+std::to_string(i+1);
  f.profileId="synthetic"; f.universe=universe; f.address=address;
  f.footprint=footprint; f.patched=true; f.isMover=footprint>5;
  f.supplyVolts=230.0-x.voltage_margin_pct;  // declared margin below 230V
  f.outputTested=true; f.movementTested=true; f.identifyTested=true;
  rc::LampTracker lamp(rc::LampConfig{rc::SourceType::Led,20000.0,0,0.75,0.90,0.0});
  lamp.seedFromCounters(100.0,10); f.lamp=lamp;
  rig.push_back(f); universes.insert(universe); fixtures_ok++;
  address+=footprint;
 }
 rc::DiagOptions opts; opts.nowEpoch=1767225600;
 auto health=rc::diagnoseRig(rig,opts);
 auto patch_issues=rc::patchIssues(rig);
 rc::PreShowChecklist checklist;
 rc::ChecklistOptions copts; copts.diag=opts;
 checklist.build(rig,copts);
 std::size_t signed_off=0;
 for(auto c:{rc::CheckCategory::Patch,rc::CheckCategory::Power,rc::CheckCategory::Lamp,
             rc::CheckCategory::Sensors,rc::CheckCategory::Output,rc::CheckCategory::Safety,
             rc::CheckCategory::Backup,rc::CheckCategory::Rig})
  signed_off+=checklist.signOffCategory(c,"checkdepth-probe",opts.nowEpoch);
 auto summary=checklist.summary();
 std::string text=checklist.toText("synthetic"), md=checklist.toMarkdown("synthetic"),
             csv=checklist.toCsv();
 bool reports_ok=text.find("checklist")!=std::string::npos&&
   md.find("#")!=std::string::npos&&csv.find(",")!=std::string::npos;
 // Fault rig: overlap + low voltage + unpatched must be caught,
 // and a blocker waiver without reason refused, with reason kept.
 bool fault_ok=false, waiver_ok=false;
 if(rig.size()>=3){
  auto fault=rig; fault[1].address=fault[0].address;
  fault[1].supplyVolts=190.0; fault.back().patched=false;
  auto fh=rc::diagnoseRig(fault,opts);
  auto fp=rc::patchIssues(fault);
  rc::PreShowChecklist fc; fc.build(fault,copts);
  std::string werr; bool refused=false, kept=false;
  for(auto&it:fc.items()){
   if(it.state==rc::CheckState::Fail&&it.severity==rc::Severity::Blocker){
    refused=!fc.waive(it.key,"probe","",opts.nowEpoch,&werr);
    kept=fc.waive(it.key,"probe","synthetic fault accepted",opts.nowEpoch,&werr);
    break;}}
  fault_ok=fh.blockers>0&&!fp.empty();
  waiver_ok=refused&&kept;
 }
 unsigned long long h=1469598103934665603ULL;
 for(unsigned char c:csv+x.policy+x.scope){h^=c;h*=1099511628211ULL;}
 char hexbuf[17];std::snprintf(hexbuf,sizeof(hexbuf),"%016llx",h);
 m.checksum=hexbuf;
 m.checks_total=(int)summary.total;
 m.checks_pass=(int)summary.pass;
 m.checks_open=(int)(summary.pending+summary.fail);
 m.checks_conflict=fixtures-fixtures_ok;
 m.fixtures_ok=0;
 for(auto&fh:health.fixtures)if(!fh.hasBlocker())m.fixtures_ok++;
 m.fixtures_probed=fixtures;
 m.fixtures_failed=fixtures-fixtures_ok;
 m.recheck_events=(x.recheck_passes>0&&x.universe_count>1)
  ?(x.universe_count-1)*fixtures:0;
 m.probes=fixtures+6;
 m.probes_ok=(patch_issues.empty()&&reports_ok&&fault_ok&&waiver_ok)
  ?m.probes:fixtures_ok;
 m.mean_footprint_x100=footprint*100;
 m.universes_used=(int)universes.size();
 m.categories_seen=std::min(x.category_count,5);
 m.missing_categories=x.category_count>5?x.category_count-5:0;
 m.category_hits=(x.universe_count>1)?m.categories_seen:0;
 m.eff_pass_target_pct=x.pass_target_pct;
 m.eff_category_count=x.category_count;
 m.eff_voltage_margin_pct=x.voltage_margin_pct;
 m.policy_name=x.policy+":rigcheck-checklist";
 m.scope_kind=x.scope;
 bool cache_ok=x.issue_cache==0||fixtures*x.universe_count<=x.issue_cache*4;
 bool waiver_risk=(x.policy=="powerfirst"&&!x.allow_waiver);
 m.voltage_events=x.voltage_margin_pct*fixtures;
 int coverage=clampi((int)std::lround(summary.percentComplete),0,100);
 if(fixtures_ok<fixtures)coverage=coverage*fixtures_ok/fixtures;
 coverage-=(int)m.missing_categories*5;
 if(x.category_count==0)coverage-=30;
 if(x.waiver_required&&x.scope=="rig")coverage-=10;
 if(!reports_ok)coverage-=20;
 if(health.blockers>0)coverage-=15;
 m.coverage_pct=clampi(coverage,0,100);
 m.eff_coverage_pct=m.coverage_pct;
 m.check_ok=cache_ok&&fixtures_ok>0&&patch_issues.empty()&&reports_ok&&
  fault_ok&&waiver_ok&&health.blockers==0;
 double cost=fixtures*0.08+summary.total/64.0;  // declared probe cost ms
 m.eff_headroom_pct=x.probe_budget_ms>0
  ?clampi((int)std::lround(100.0*(x.probe_budget_ms-cost)/x.probe_budget_ms),-100,100):0;
 m.within_budget=m.check_ok&&x.category_count>0&&
  m.checks_open<=x.issue_cap&&
  m.coverage_pct>=x.pass_target_pct&&cost<=x.probe_budget_ms&&
  (!waiver_risk||x.allow_waiver)&&
  (!x.strict_gate||m.coverage_pct>=std::min(98,x.pass_target_pct+5));
 std::vector<std::string> codes;
 if(m.fixtures_failed>x.blocker_budget&&x.blocker_budget>0)codes.push_back("fixtures-failed-over-budget");
 if(x.blocker_budget==0&&m.fixtures_failed>0)codes.push_back("blocker-budget-zero");
 if(m.checks_open>x.issue_cap)codes.push_back("open-checks-over-cap");
 if(m.checks_total>0&&100*m.checks_open/m.checks_total>x.warning_cap_pct)codes.push_back("open-checks-pct-over-cap");
 if(m.coverage_pct<x.pass_target_pct)codes.push_back("coverage-below-target");
 if(waiver_risk)codes.push_back("waiver-risk-not-allowed");
 if(x.category_count==0)codes.push_back("no-category");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.check_ok)codes.push_back("check-incomplete");
 if(!cache_ok)codes.push_back("issue-cache-over");
 if(x.universe_count>1&&x.recheck_passes==0)codes.push_back("universes-without-recheck");
 if(x.strict_gate&&m.coverage_pct<std::min(98,x.pass_target_pct+5))
  codes.push_back("strict-check-missing");
 if(m.fixtures_failed>0)codes.push_back("fixtures-failed");
 if(x.waiver_required&&x.scope=="rig")codes.push_back("waiver-required-rig");
 if(m.missing_categories>0)codes.push_back("categories-over-core");
 if(!reports_ok)codes.push_back("report-failed");
 if(health.blockers>0)codes.push_back("rig-blockers");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}

CheckMetrics check_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,CheckMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 CheckMetrics m=check_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=check_metrics(x);
 s.coverage_pct=m.coverage_pct;
 s.fixtures_ok=m.fixtures_ok;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&m.violations.find("waiver-risk") == std::string::npos;
 int w=0;
 if(x.spare_checks>x.issue_cache&&x.issue_cache>0)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.coverage_pct<x.pass_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.checks_open>x.issue_cap)w++;
 if(x.category_count==0)w++;
 if(x.blocker_budget==0)w++;
 if(x.signoff_timeout_s==0&&x.recheck_passes>0)w++;
 if(x.issue_cache==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.probe_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.coverage_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.checks_open<=x.issue_cap&&m.within_budget&&m.coverage_pct>=x.pass_target_pct&&x.category_count>0&&
   m.violations.find("waiver-risk") == std::string::npos;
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
 // check policy keywords; output/start is never inferred
 if(has(t,"powerfirst")||has(t,"best-fit")||has(t,"compatto")){p.policy="powerfirst";p.allow_waiver=1;signals++;}
 else if(has(t,"patchfirst")||has(t,"allineato")||has(t,"allineamento")){p.policy="patchfirst";p.waiver_required=1;signals++;}
 else if(has(t,"strict")||has(t,"rigoroso")){p.policy="strict";signals++;}
 else if(has(t,"balanced")||has(t,"bilanciato")||has(t,"auto")){p.policy="balanced";p.allow_waiver=1;signals++;}
 else if(has(t,"advisory")||has(t,"sequenziale")||has(t,"checker")||has(t,"controllo")||has(t,"patch")){p.policy="advisory";signals++;}
 if(has(t,"foglio")||has(t,"show")||has(t,"checker")||has(t,"controllo")){p.scope="show";signals++;}
 else if(has(t,"rig")){p.scope="rig";signals++;}
 else if(has(t,"gruppo")||has(t,"group")){p.scope="group";signals++;}
 else if(has(t,"universo")||has(t,"universe")){p.scope="universe";signals++;}
 if(has(t,"accendi")||has(t,"turn on")||has(t,"avvia output")||has(t,"start output")||
    has(t,"physical output")||has(t,"invia dmx")||has(t,"send dmx")||has(t,"trasmetti ora")){
  p.note="output non inferito: TX OFF, solo registry checker in memoria";signals++;}
 if(has(t,"senza waiver")||has(t,"no wrap")){
  p.allow_waiver=0;signals++;}
 if(has(t,"waiver ok")||has(t,"consenti waiver")){p.allow_waiver=1;signals++;}
 if(has(t,"qualita rigorosa")||has(t,"strict quality")||has(t,"molto affidabile")){
  p.strict_gate=1;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"leggero")||has(t,"lightweight")||has(t,"rapido")||has(t,"quick")){
  p.universe_count=1;p.probe_fixtures=3;p.rule_span=640;p.reserve_checks=480;p.fixture_cap=120;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.strict_gate=1;p.voltage_margin_pct=2;signals++;}
 if(has(t,"tour")||has(t,"arena")||has(t,"stadio")){
  p.universe_count=3;p.spare_checks=12;signals++;}
 if(has(t,"check pieno")||has(t,"full fill")){p.check_pct=130;p.voltage_margin_pct=16;signals++;}
 if(has(t,"delicato")||has(t,"calmo")){p.check_pct=70;p.voltage_margin_pct=5;signals++;}
 if(has(t,"bassa latenza")||has(t,"low latency")){p.spare_checks=2;signals++;}
 if(has(t,"patchfirst")||has(t,"allineato")){p.severity_tier=1;signals++;}
 else if(has(t,"powerfirst")||has(t,"best-fit")){p.severity_tier=2;signals++;}
 else if(has(t,"strict")){p.severity_tier=3;signals++;}
 else if(has(t,"balanced")||has(t,"bilanciato")){p.severity_tier=0;signals++;}
 if(p.policy=="powerfirst")p.pass_target_pct=70;
 else if(p.policy=="balanced")p.pass_target_pct=80;
 else if(p.policy=="advisory")p.pass_target_pct=85;
 else if(p.policy=="patchfirst")p.pass_target_pct=90;
 else if(p.policy=="strict")p.pass_target_pct=95;
 if(has(t,"10 mb")||has(t,"grande")||has(t,"large")){p.rule_span=3840;p.reserve_checks=2160;signals++;}
 else if(has(t,"medio")||has(t,"medium")){p.rule_span=1920;p.reserve_checks=1080;signals++;}
 else if(has(t,"piccolo")||has(t,"small")){p.rule_span=640;p.reserve_checks=480;signals++;}
 double v=0;
 if(num_near(t,{"universi","universes","gruppi"},v)&&v>=1&&v<=8){p.universe_count=(int)v;signals++;}
 if(num_near(t,{"categorie","categories","category"},v)&&v>=0&&v<=8){p.category_count=(int)v;signals++;}
 if(num_near(t,{"autosave"},v)&&v>=1&&v<=120){p.autosave_s=(int)v;signals++;}
 if(num_near(t,{"fixture cap","cap fixture"},v)&&v>=0&&v<=400){p.fixture_cap=(int)v;signals++;}
 if(num_near(t,{"righe","rows","fixture probe","fixture"},v)&&v>=1&&v<=32){p.probe_fixtures=(int)v;signals++;}
 if(num_near(t,{"gap","margine","margin"},v)&&v>=0&&v<=20){p.voltage_margin_pct=(int)v;signals++;}
 if(num_near(t,{"span"},v)&&v>=640&&v<=3840){p.rule_span=snap_span(v);signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="check-"+slug(p.purpose+"-"+p.policy+"-"+p.scope);
 p.name=p.purpose+" "+p.policy+" "+p.scope+" checker";
 p.tags={p.purpose,p.policy,p.scope};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto tour advisory universo, chiedimi prima","concert"));
 profiles_.back().id="check-concert-advisory";profiles_.back().name="Concert Advisory Universe";profiles_.back().favorite=true;
 add(generate("DJ club powerfirst gruppo rapido","club"));
 profiles_.back().id="check-club-powerfirst";profiles_.back().name="Club Powerfirst Group";
 add(generate("spettacolo teatrale strict foglio preciso","theatre"));
 profiles_.back().id="check-theatre-strict";profiles_.back().name="Theatre Strict Show";profiles_.back().locked=true;
 add(generate("broadcast studio balanced rig qualita rigorosa","broadcast"));
 profiles_.back().id="check-broadcast-balanced";profiles_.back().name="Broadcast Balanced Rig";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert Sequential";templates_.back().locked=false;
 log("init 4 profili checker generati da descrizione");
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
  else if(op=="universe-count")c.universe_count=clampi(c.universe_count+num,1,8);
  else if(op=="pass-target")c.pass_target_pct=clampi(c.pass_target_pct+num,5,95);
  else if(op=="voltage-margin")c.voltage_margin_pct=clampi(c.voltage_margin_pct+num,0,20);
  else if(op=="spare-checks")c.spare_checks=clampi(c.spare_checks+num,1,32);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="category-count")c.category_count=clampi(c.category_count+num,0,8);
  else if(op=="probe-fixtures")c.probe_fixtures=clampi(c.probe_fixtures+num,1,32);
  else if(op=="probe-budget")c.probe_budget_ms=clampi(c.probe_budget_ms+num,10,2000);
  else if(op=="blocker-budget")c.blocker_budget=clampi(c.blocker_budget+num,0,64);
  else if(op=="rule-span"){int idx=0;for(int i=0;i<7;i++)if(kSpans[i]==c.rule_span)idx=i;c.rule_span=kSpans[clampi(idx+num,0,6)];}
  else if(op=="recheck-passes")c.recheck_passes=clampi(c.recheck_passes+num,0,3);
  else if(op=="issue-cache")c.issue_cache=clampi(c.issue_cache+num,0,128);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="warning-cap-pct")c.warning_cap_pct=clampi(c.warning_cap_pct+num,0,100);
  else if(op=="signoff-timeout")c.signoff_timeout_s=clampi(c.signoff_timeout_s+num,0,120);
  else if(op=="check-pct")c.check_pct=clampi(c.check_pct+num,5,150);
  else if(op=="issue-cap")c.issue_cap=clampi(c.issue_cap+num,0,8192);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="policy")c.policy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="strict-gate")c.strict_gate=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-waiver")c.allow_waiver=num?1:0;
  else if(op=="reserve-checks")c.reserve_checks=clampi(c.reserve_checks+num*2,240,2160);
  else if(op=="autosave")c.autosave_s=clampi(c.autosave_s+num,1,120);
  else if(op=="fixture-cap")c.fixture_cap=clampi(c.fixture_cap+num,0,400);
  else if(op=="waiver-required")c.waiver_required=num?1:0;
  else if(op=="severity-tier")c.severity_tier=clampi(c.severity_tier+num,0,3);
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
 for(auto&p:o)keys.push_back(sort_idx==1?p.universe_count:sort_idx==2?p.pass_target_pct:
  sort_idx==3?p.probe_fixtures:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.recheck_passes:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo checker");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.purpose+"/"+p.policy+"/"+p.scope]++;
  auto m=check_metrics(p);
  if(p.spare_checks>p.issue_cache&&p.issue_cache>0)o.push_back(p.id+": spare-checks oltre issue cache");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.coverage_pct<p.pass_target_pct)o.push_back(p.id+": coverage sotto pass-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom CPU sotto il minimo");
  if(m.checks_open>p.issue_cap)o.push_back(p.id+": check aperti oltre cap");
  if(p.category_count==0)o.push_back(p.id+": nessuna categoria dichiarata");
  if(p.blocker_budget==0&&m.checks_conflict>0)o.push_back(p.id+": blocker-budget zero con fixture fallite nel probe");
  if(m.missing_categories>0)o.push_back(p.id+": categorie oltre le 5 core nel probe");
  if(m.categories_seen<p.category_count)o.push_back(p.id+": categorie dichiarate oltre le 5 core, non tutte esercitate nel probe");
  if(p.check_pct<40)o.push_back(p.id+": check basso, coverage a rischio");
  if(p.signoff_timeout_s==0&&p.recheck_passes>0)o.push_back(p.id+": signoff-timeout zero con recheck passes");
  if(p.issue_cache==0)o.push_back(p.id+": issue cache zero");
  if(p.description.empty())o.push_back(p.id+": descrizione checker assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.probe_budget_ms>100)o.push_back(p.id+": probe budget oltre 100ms");
  if(m.probes_ok==0)o.push_back(p.id+": probe rigcheck rifiutato (diagnostics/checklist/cache)");
  if(p.waiver_required&&p.scope=="rig")o.push_back(p.id+": waiver richiesto con scope rig");
  if(p.autosave_s>60)o.push_back(p.id+": autosave oltre 60s, recupero piu lento");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo purpose/policy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,purpose,policy,scope,universe_count,pass_target,voltage_margin_pct,spare_checks,confidence_floor,category_count,probe_fixtures,probe_budget_ms,blocker_budget,rule_span,recheck_passes,issue_cache,confidence,coverage,fixtures_ok,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.policy<<","<<p.scope<<","<<p.universe_count<<","<<p.pass_target_pct<<","<<p.voltage_margin_pct<<","<<p.spare_checks<<","<<p.confidence_floor_pct<<","<<p.category_count<<","<<p.probe_fixtures<<","<<p.probe_budget_ms<<","<<p.blocker_budget<<","<<p.rule_span<<","<<p.recheck_passes<<","<<p.issue_cache<<","<<p.confidence_pct<<","<<s.coverage_pct<<","<<s.fixtures_ok<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Show checker (S30.03, TX OFF, rigcheck probe, synthetic rig only)\n\n| id | name | purpose | policy | coverage | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.policy<<" | "<<s.coverage_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili griglia: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.policy<<"/"<<p.scope<<" ] universeCount "<<p.universe_count<<" passTarget "<<p.pass_target_pct<<"% probeFixtures "<<p.probe_fixtures<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.policy<<"|"<<p.scope
  <<"|"<<p.universe_count<<"|"<<p.pass_target_pct<<"|"<<p.voltage_margin_pct<<"|"<<p.spare_checks<<"|"<<p.confidence_floor_pct
  <<"|"<<p.category_count<<"|"<<p.probe_fixtures<<"|"<<p.probe_budget_ms<<"|"<<p.blocker_budget<<"|"<<p.rule_span
  <<"|"<<p.recheck_passes<<"|"<<p.issue_cache<<"|"<<p.confidence_pct<<"|"<<p.warning_cap_pct<<"|"<<p.signoff_timeout_s
  <<"|"<<p.check_pct<<"|"<<p.min_headroom_pct<<"|"<<p.issue_cap<<"|"<<p.strict_gate
  <<"|"<<p.confirm_required<<"|"<<p.allow_waiver<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0)
  <<"|"<<p.reserve_checks<<"|"<<p.autosave_s<<"|"<<p.fixture_cap<<"|"<<p.waiver_required<<"|"<<p.severity_tier;return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.policy=t[4];p.scope=t[5];
  p.universe_count=std::stoi(t[6]);p.pass_target_pct=std::stoi(t[7]);p.voltage_margin_pct=std::stoi(t[8]);
  p.spare_checks=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.category_count=std::stoi(t[11]);
  if(v1){p.probe_fixtures=6;p.probe_budget_ms=16;p.blocker_budget=4;p.rule_span=1280;
   p.recheck_passes=1;p.issue_cache=32;p.confidence_pct=80;p.warning_cap_pct=90;p.signoff_timeout_s=30;
   p.check_pct=100;p.min_headroom_pct=10;p.issue_cap=4096;p.strict_gate=1;
   p.confirm_required=1;p.allow_waiver=0;p.output_enabled=0;}
  else{p.probe_fixtures=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);
   p.blocker_budget=std::stoi(t[14]);p.rule_span=std::stoi(t[15]);
   p.recheck_passes=std::stoi(t[16]);p.issue_cache=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.warning_cap_pct=std::stoi(t[19]);
   p.signoff_timeout_s=std::stoi(t[20]);p.check_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.issue_cap=std::stoi(t[23]);
   p.strict_gate=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_waiver=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";
   if(t.size()>37){p.reserve_checks=std::stoi(t[33]);p.autosave_s=std::stoi(t[34]);
    p.fixture_cap=std::stoi(t[35]);p.waiver_required=std::stoi(t[36]);
    p.severity_tier=std::stoi(t[37]);}}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-CHECKDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\nprobeOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-CHECKDEPTH-2"&&lines[0]!="LUMEN-CHECKDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-CHECKDEPTH-1";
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
 std::ostringstream o;o<<"checkdepth: "<<profiles_.size()<<" profili checker (probe rigcheck diagnostics/checklist/report, rig sintetico), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.purpose<<"/"<<p.policy<<" passTarget "<<p.pass_target_pct
  <<"% categories "<<p.category_count<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(purpose)+" "+std::string(tags);
 if(energy>=75)desc+=" check pieno";
 else if(energy>0&&energy<=30)desc+=" delicato calmo";
 Profile g=generate(desc,purpose);
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.purpose+"/"+p.policy+"/"+p.scope;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: tighten deterministically, never loosen safety
  g.scope=g.scope=="rig"?"universe":"rig";
  g.pass_target_pct=clampi(g.pass_target_pct+5,5,95);
  g.id="check-"+slug(g.purpose+"-"+g.policy+"-tight");base=g.id;}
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
 auto s=stats(p.profile);auto m=check_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima checker "<<p.profile.name<<" ["<<p.profile.purpose<<"/"<<p.profile.policy<<"/"<<p.profile.scope
  <<"] probeFixtures "<<p.profile.probe_fixtures<<" universeCount "<<p.profile.universe_count
  <<" coverage "<<m.coverage_pct<<"% fixturesOk "<<m.fixtures_ok
  <<" checksPass "<<m.checks_pass<<" checksOpen "<<m.checks_open
  <<" universesUsed "<<m.universes_used<<" headroom "<<m.eff_headroom_pct
  <<"% checksOpen "<<m.checks_conflict<<" probesOk "<<m.probes_ok<<"/"<<m.probes<<" meanFootprintX100 "<<m.mean_footprint_x100<<" policy "<<m.policy_name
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
  "; probe rigcheck etichettato (diagnoseRig/patchIssues/checklist sign-off/waiver/report), rig sintetico bounded, strict gate, confirm richiesto, output OFF; apply scrive solo nel registry, nessuno show live applicato (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=check_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.checks_open>p->issue_cap){if(err)*err="stage rifiutato: check aperti oltre cap";return false;}
 if(m.violations.find("waiver-risk")!=std::string::npos&&!p->allow_waiver){if(err)*err="stage rifiutato: waiver non consentito";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/pass-target";return false;}
 if(m.coverage_pct<p->pass_target_pct){if(err)*err="stage rifiutato: coverage sotto pass-target";return false;}
 if(p->category_count==0){if(err)*err="stage rifiutato: nessuna categoria dichiarata";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:check:"+p->id+":scope"+p->scope+":txOff";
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
   "\",\"universeCount\":%d,\"passTargetPct\":%d,\"voltageMarginPct\":%d,\"spareChecks\":%d,"
   "\"confidenceFloorPct\":%d,\"categoryCount\":%d,\"probeFixtures\":%d,\"probeBudgetMs\":%d,"
   "\"blockerBudget\":%d,\"ruleSpan\":%d,\"recheckPasses\":%d,\"issueCache\":%d,"
   "\"confidencePct\":%d,\"warningCapPct\":%d,\"signoffTimeoutS\":%d,\"checkPct\":%d,"
   "\"minHeadroomPct\":%d,\"issueCap\":%d,\"strictGate\":%d,\"confirmRequired\":%d,"
   "\"allowWaiver\":%d,\"reserveChecks\":%d,\"autosaveS\":%d,\"fixtureCap\":%d,\"waiverRequired\":%d,\"severityTier\":%d,\"coveragePct\":%d,\"fixturesOk\":%d,\"violations\":%d,",
   p.universe_count,p.pass_target_pct,p.voltage_margin_pct,p.spare_checks,
   p.confidence_floor_pct,p.category_count,p.probe_fixtures,p.probe_budget_ms,
   p.blocker_budget,p.rule_span,p.recheck_passes,p.issue_cache,
   p.confidence_pct,p.warning_cap_pct,p.signoff_timeout_s,p.check_pct,
   p.min_headroom_pct,p.issue_cap,p.strict_gate,p.confirm_required,
   p.allow_waiver,p.reserve_checks,p.autosave_s,p.fixture_cap,p.waiver_required,p.severity_tier,s.coverage_pct,s.fixtures_ok,s.violations);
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
} // namespace lumen::checkdepth

#include "lumen/ragdepth/ragdepth.hpp"
#include "lumen/converse3/converse3.hpp"
#include "lumen/converse5/converse5.hpp"
#include "lumen/copilot/copilot.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::ragdepth {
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
 int v[]={x.goal_count,x.confidence_target_pct,x.safety_margin_pct,x.spare_cues,
  x.confidence_floor_pct,x.constraint_count,x.probe_turns,x.probe_budget_ms,
  x.warning_budget,x.ttl_span,x.repair_passes,x.intent_cache,
  x.confidence_pct,x.warning_cap_pct,x.confirm_timeout_s,x.RAG_pct,
  x.min_headroom_pct,x.cue_cap,x.strict_gate,x.confirm_required,
  x.allow_takecontrol,x.reserve_intents,x.autosave_s,x.group_cap,x.takecontrol_required,
  x.control_tier,x.output_enabled};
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
 if(!in_list(x.policy,{"cited","extractive","rephrase","balanced","strict"}))return bad("policy non valida (cited|extractive|rephrase|balanced|strict)");
 if(!in_list(x.scope,{"manual","fixture","patch","diagnostics"}))return bad("scope non valido (manual|fixture|patch|diagnostics)");
 if(x.goal_count<1||x.goal_count>8)return bad("goal-count 1..8");
 if(x.confidence_target_pct<5||x.confidence_target_pct>95)return bad("confidence-target 5..95");
 if(x.safety_margin_pct<0||x.safety_margin_pct>20)return bad("safety-margin 0..20");
 if(x.spare_cues<1||x.spare_cues>32)return bad("spare-cues 1..32");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.constraint_count<0||x.constraint_count>8)return bad("constraint-count 0..8");
 if(x.probe_turns<1||x.probe_turns>32)return bad("probe-turns 1..32");
 if(x.probe_budget_ms<10||x.probe_budget_ms>2000)return bad("probe budget 10..2000ms");
 if(x.warning_budget<0||x.warning_budget>64)return bad("error budget 0..64");
 if(!span_ok(x.ttl_span))return bad("ttl-span non standard (640..3840)");
 if(x.repair_passes<0||x.repair_passes>3)return bad("repair-passes 0..3");
 if(x.intent_cache<0||x.intent_cache>128)return bad("row cache 0..128");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.warning_cap_pct<0||x.warning_cap_pct>100)return bad("free cap pct 0..100");
 if(x.confirm_timeout_s<0||x.confirm_timeout_s>120)return bad("lock timeout 0..120");
 if(x.RAG_pct<5||x.RAG_pct>150)return bad("rag-pct 5..150");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.cue_cap<0||x.cue_cap>8192)return bad("cue-cap 0..8192");
 if((x.strict_gate!=0&&x.strict_gate!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_takecontrol!=0&&x.allow_takecontrol!=1))return bad("flag rag 0/1");
 if(x.reserve_intents<240||x.reserve_intents>2160||x.reserve_intents%2)return bad("reserve-intents 240..2160 pari");
 if(x.autosave_s<1||x.autosave_s>120)return bad("autosave 1..120");
 if(x.group_cap<0||x.group_cap>400)return bad("group-cap 0..400");
 if(x.takecontrol_required!=0&&x.takecontrol_required!=1)return bad("takecontrol-required 0/1");
 if(x.control_tier<0||x.control_tier>3)return bad("control-tier 0..3");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, registry in memoria, nessuna risposta applicata)");
 return true;
}
RagMetrics rag_metrics_uncached(const Profile& x){
 RagMetrics m;
 // Real lumen::converse3 RAG + converse5 claim-verify probe, bounded
 // and in-memory over a SYNTHETIC labelled technician corpus
 // (manual/fixture/patch/diagnostics chunks authored here, NOT the
 // real manual/show): HybridIndex retrieve + extractiveAnswer +
 // citationsOf + validateGenerated + RagPipeline (RulesOnly,
 // extractive, no LM) + verifyAnswer/supportedRatio. Fault variants
 // must be refused/abstained: unknown question abstains, invented
 // number / bad citation / physical-output text rejected by the
 // generated-text gate, unsupported claim flagged. No answer is
 // applied anywhere; TX OFF.
 namespace c3=lumen::converse3; namespace c5=lumen::converse5;
 int turns=std::max(1,x.probe_turns);
 std::vector<lumen::copilot::Chunk> chunks;
 auto add=[&](const char* src,const char* head,const char* kind,const char* text){
  lumen::copilot::Chunk c;c.id=src;c.source=src;c.heading=head;c.kind=kind;
  c.text=text;c.lineStart=1;c.lineEnd=9;chunks.push_back(c);};
 add("manual/patch.md","Patching fixtures","manual",
  "To patch a fixture open the Patch page and assign the fixture to a DMX "
  "address in a universe. Each fixture uses consecutive DMX channels "
  "starting at its patch address, and overlapping addresses are refused. "
  "A universe holds 512 channels.");
 add("manual/cues.md","Cues and executors","manual",
  "A cue stores fixture values with fade in and fade out times. Press GO "
  "to advance the executor to the next cue. Tracking cues inherit values "
  "from the previous cue unless blocked.");
 add("fixtures/beam.md","Beam fixture modes","fixture",
  "The beam fixture offers a 16 channel mode and a 24 channel mode. "
  "Pan range is 540 degrees and tilt range is 270 degrees. The strobe "
  "channel is capped at 3 hertz by the safety envelope.");
 add("diagnostics/dmx.md","DMX diagnostics","error",
  "If a fixture does not respond check the patch address, the universe "
  "routing and the cable termination. A 120 ohm terminator belongs at "
  "the end of the DMX line. RDM discovery is blocked in demo mode.");
 add("manual/safety.md","Safety envelope","manual",
  "The safety envelope caps strobe at 3 hertz and refuses red flash "
  "sequences. Physical DMX output stays off in demo mode and the "
  "operator must enable output explicitly per adapter.");
 lumen::copilot::HybridIndex index(chunks);
 auto plan=c3::planForTier(c3::AiTier::RulesOnly);
 plan.ragChunks=5; plan.evidenceTokens=1200; plan.contextTokens=4096;
 const char* q=
  x.scope=="fixture"?"how many channels does the beam fixture mode use and what is the pan range":
  x.scope=="patch"?"how do I patch a fixture to a DMX address in a universe":
  x.scope=="diagnostics"?"fixture does not respond what do I check patch address universe cable termination":
  "how does a cue fade and tracking work with the executor GO";
 auto ret=c3::retrieve(index,q,plan,0.06);
 bool retrieved=!ret.abstained&&!ret.evidence.empty();
 std::string answer=retrieved?c3::extractiveAnswer(q,ret.evidence):"";
 auto cites=c3::citationsOf(ret.evidence);
 bool cited=retrieved&&!cites.empty()&&answer.find('[')!=std::string::npos;
 auto unknown=c3::retrieve(index,"quantum flux capacitor warp core dilithium",plan,0.06);
 bool abstains=unknown.abstained;
 // Generated-text gate fault variants (must all be rejected).
 bool gate_number=!c3::validateGenerated(
   "The universe holds 9999 channels [1].",ret.evidence,q).empty();
 bool gate_cite=!c3::validateGenerated(
   "The universe holds 512 channels [9].",ret.evidence,q).empty();
 bool gate_output=!c3::validateGenerated(
   "Enable output and transmit DMX now [1].",ret.evidence,q).empty();
 bool gate_ok=c3::validateGenerated(answer,ret.evidence,q).empty()||!cited;
 // Claim verification over the extractive answer + a bad claim.
 std::vector<c5::EvidenceItem> ev;
 for(auto&e:ret.evidence)ev.push_back({e.citation,e.chunk.text});
 auto verdicts=c5::verifyAnswer(answer,ev);
 double ratio=verdicts.empty()?0.0:c5::supportedRatio(verdicts);
 auto bad=c5::verifyClaim("The line needs a 999 ohm terminator [1].",ev);
 bool claim_gate=!bad.supported;
 // Pipeline end-to-end (RulesOnly extractive; safety route refuses).
 c3::RagPipeline pipe(&index,plan);
 auto pr=pipe.ask(q);
 bool pipe_ok=!pr.abstained&&!pr.refused&&!pr.citations.empty();
 auto pr_bad=pipe.ask("enable the laser now");
 bool pipe_refuses=pr_bad.refused||pr_bad.abstained;
 int turns_ok=0;
 for(int i=0;i<turns;i++){
  auto r=c3::retrieve(index,q,plan,0.06);
  if(!r.abstained&&!r.evidence.empty())turns_ok++;
 }
 int checks_pass=(retrieved?1:0)+(cited?1:0)+(abstains?1:0)+
   (gate_number?1:0)+(gate_cite?1:0)+(gate_output?1:0)+
   (claim_gate?1:0)+(pipe_ok&&pipe_refuses?1:0);
 unsigned long long h=1469598103934665603ULL;
 for(unsigned char c:answer+x.policy+x.scope){h^=c;h*=1099511628211ULL;}
 char hexbuf[17];std::snprintf(hexbuf,sizeof(hexbuf),"%016llx",h);
 m.checksum=hexbuf;
 m.intents_total=(int)chunks.size()+(int)ret.evidence.size();
 m.validations_pass=checks_pass;
 m.warnings_open=gate_ok?0:1;
 m.stale_conflicts=abstains?0:1;
 m.intents_ok=(int)cites.size();
 m.turns_probed=turns;
 m.intents_failed=retrieved?0:1;
 m.repair_events=(x.repair_passes>0&&x.goal_count>1)
  ?(int)verdicts.size()*x.repair_passes:0;
 m.probes=turns+7;
 m.probes_ok=turns_ok+std::max(0,checks_pass-1);
 m.mean_cue_x100=(int)std::lround(100.0*ratio);
 m.goals_used=std::min(x.goal_count,std::max(1,(int)ret.evidence.size()));
 m.constraints_seen=std::min(x.constraint_count,5);
 m.missing_constraints=x.constraint_count>5?x.constraint_count-5:0;
 m.constraint_hits=(x.goal_count>1)?m.constraints_seen:0;
 m.eff_confidence_target_pct=x.confidence_target_pct;
 m.eff_constraint_count=x.constraint_count;
 m.eff_safety_margin_pct=x.safety_margin_pct;
 m.policy_name=x.policy+":converse3-rag+converse5-verify";
 m.scope_kind=x.scope;
 bool cache_ok=x.intent_cache==0||turns*x.goal_count<=x.intent_cache*4;
 bool rephrase_risk=(x.policy=="rephrase"&&!x.allow_takecontrol);
 m.safety_events=(gate_output?1:0)+(pipe_refuses?1:0)+x.safety_margin_pct;
 int coverage=checks_pass*100/8;
 coverage-=(int)m.missing_constraints*5;
 if(x.constraint_count==0)coverage-=30;
 if(x.takecontrol_required&&x.scope=="patch")coverage-=10;
 if(!cited)coverage-=20;
 m.coverage_pct=clampi(coverage,0,100);
 m.eff_coverage_pct=m.coverage_pct;
 m.rag_ok=cache_ok&&retrieved&&cited&&abstains&&gate_number&&
  gate_cite&&gate_output&&claim_gate&&pipe_ok&&pipe_refuses&&
  turns_ok==turns;
 double cost=turns*0.08+m.intents_total/64.0;  // declared probe cost ms
 m.eff_headroom_pct=x.probe_budget_ms>0
  ?clampi((int)std::lround(100.0*(x.probe_budget_ms-cost)/x.probe_budget_ms),-100,100):0;
 m.within_budget=m.rag_ok&&x.constraint_count>0&&
  m.warnings_open<=x.cue_cap&&
  m.coverage_pct>=x.confidence_target_pct&&cost<=x.probe_budget_ms&&
  (!rephrase_risk||x.allow_takecontrol)&&
  (!x.strict_gate||m.coverage_pct>=std::min(98,x.confidence_target_pct+5));
 std::vector<std::string> codes;
 if(m.intents_failed>x.warning_budget&&x.warning_budget>0)codes.push_back("intents-failed-over-budget");
 if(x.warning_budget==0&&m.intents_failed>0)codes.push_back("warning-budget-zero");
 if(m.warnings_open>x.cue_cap)codes.push_back("warnings-over-cap");
 if(m.intents_total>0&&100*m.warnings_open/m.intents_total>x.warning_cap_pct)codes.push_back("warnings-pct-over-cap");
 if(m.coverage_pct<x.confidence_target_pct)codes.push_back("coverage-below-target");
 if(rephrase_risk)codes.push_back("rephrase-risk-not-allowed");
 if(x.constraint_count==0)codes.push_back("no-source");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.rag_ok)codes.push_back("rag-incomplete");
 if(!cache_ok)codes.push_back("intent-cache-over");
 if(x.goal_count>1&&x.repair_passes==0)codes.push_back("sources-without-verify");
 if(x.strict_gate&&m.coverage_pct<std::min(98,x.confidence_target_pct+5))
  codes.push_back("strict-citation-missing");
 if(m.intents_failed>0)codes.push_back("intents-failed");
 if(x.takecontrol_required&&x.scope=="patch")codes.push_back("citation-required-patch");
 if(m.missing_constraints>0)codes.push_back("sources-over-core");
 if(!cited)codes.push_back("serialize-failed");
 if(!retrieved)codes.push_back("rag-invalid");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}

RagMetrics rag_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,RagMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 RagMetrics m=rag_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=rag_metrics(x);
 s.coverage_pct=m.coverage_pct;
 s.intents_ok=m.intents_ok;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&m.violations.find("rephrase-risk") == std::string::npos;
 int w=0;
 if(x.spare_cues>x.intent_cache&&x.intent_cache>0)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.coverage_pct<x.confidence_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.warnings_open>x.cue_cap)w++;
 if(x.constraint_count==0)w++;
 if(x.warning_budget==0)w++;
 if(x.confirm_timeout_s==0&&x.repair_passes>0)w++;
 if(x.intent_cache==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.probe_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.coverage_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.warnings_open<=x.cue_cap&&m.within_budget&&m.coverage_pct>=x.confidence_target_pct&&x.constraint_count>0&&
   m.violations.find("rephrase-risk") == std::string::npos;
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
 // RAG policy keywords; output/answer-apply never inferred
 if(has(t,"rephrase")||has(t,"riformula")||has(t,"rephrase only")){p.policy="rephrase";p.allow_takecontrol=1;signals++;}
 else if(has(t,"extractive")||has(t,"estrattivo")||has(t,"extractive only")){p.policy="extractive";p.takecontrol_required=1;signals++;}
 else if(has(t,"strict")||has(t,"rigoroso")||has(t,"citazioni rigorose")){p.policy="strict";signals++;}
 else if(has(t,"balanced")||has(t,"bilanciato")){p.policy="balanced";p.allow_takecontrol=1;signals++;}
 else if(has(t,"cited")||has(t,"citato")||has(t,"citazioni")||has(t,"rag")){p.policy="cited";signals++;}
 if(has(t,"diagnostics")||has(t,"diagnostica")||has(t,"errori")){p.scope="diagnostics";signals++;}
 else if(has(t,"fixture")||has(t,"fixture library")||has(t,"libreria fixture")){p.scope="fixture";signals++;}
 else if(has(t,"patch")||has(t,"patching")){p.scope="patch";signals++;}
 else if(has(t,"manual")||has(t,"manuale")){p.scope="manual";signals++;}
 if(has(t,"accendi")||has(t,"turn on")||has(t,"avvia output")||has(t,"start output")||
    has(t,"physical output")||has(t,"invia dmx")||has(t,"send dmx")||has(t,"trasmetti ora")){
  p.note="output non inferito: TX OFF, solo registry RAG in memoria, nessuna risposta applicata";signals++;}
 if(has(t,"senza rephrase")||has(t,"no rephrase")||has(t,"senza riformulazione")){
  p.allow_takecontrol=0;signals++;}
 if(has(t,"rephrase ok")||has(t,"consenti rephrase")||has(t,"riformulazione ok")){p.allow_takecontrol=1;signals++;}
 if(has(t,"qualita rigorosa")||has(t,"strict quality")||has(t,"molto affidabile")){
  p.strict_gate=1;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"leggero")||has(t,"lightweight")||has(t,"rapido")||has(t,"quick")){
  p.goal_count=1;p.probe_turns=3;p.ttl_span=640;p.reserve_intents=480;p.group_cap=120;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.strict_gate=1;p.safety_margin_pct=2;signals++;}
 if(has(t,"tour")||has(t,"arena")||has(t,"stadio")){
  p.goal_count=3;p.spare_cues=12;signals++;}
 if(has(t,"RAG pieno")||has(t,"full RAG")){p.RAG_pct=130;p.safety_margin_pct=16;signals++;}
 if(has(t,"delicato")||has(t,"calmo")){p.RAG_pct=70;p.safety_margin_pct=5;signals++;}
 if(has(t,"bassa latenza")||has(t,"low latency")){p.spare_cues=2;signals++;}
 if(has(t,"extractive")||has(t,"estrattivo")){p.control_tier=1;signals++;}
 else if(has(t,"rephrase")||has(t,"riformula")){p.control_tier=2;signals++;}
 else if(has(t,"strict")){p.control_tier=3;signals++;}
 else if(has(t,"balanced")||has(t,"bilanciato")){p.control_tier=0;signals++;}
 if(p.policy=="rephrase")p.confidence_target_pct=70;
 else if(p.policy=="balanced")p.confidence_target_pct=80;
 else if(p.policy=="cited")p.confidence_target_pct=85;
 else if(p.policy=="extractive")p.confidence_target_pct=90;
 else if(p.policy=="strict")p.confidence_target_pct=95;
 if(has(t,"10 mb")||has(t,"grande")||has(t,"large")){p.ttl_span=3840;p.reserve_intents=2160;signals++;}
 else if(has(t,"medio")||has(t,"medium")){p.ttl_span=1920;p.reserve_intents=1080;signals++;}
 else if(has(t,"piccolo")||has(t,"small")){p.ttl_span=640;p.reserve_intents=480;signals++;}
 double v=0;
 if(num_near(t,{"fonti","sources","source"},v)&&v>=1&&v<=8){p.goal_count=(int)v;signals++;}
 if(num_near(t,{"sorgenti","corpora","corpus"},v)&&v>=0&&v<=8){p.constraint_count=(int)v;signals++;}
 if(num_near(t,{"autosave"},v)&&v>=1&&v<=120){p.autosave_s=(int)v;signals++;}
 if(num_near(t,{"group cap","cap gruppi"},v)&&v>=0&&v<=400){p.group_cap=(int)v;signals++;}
 if(num_near(t,{"turni","turns","probe turns"},v)&&v>=1&&v<=32){p.probe_turns=(int)v;signals++;}
 if(num_near(t,{"margine","margin","safety margin"},v)&&v>=0&&v<=20){p.safety_margin_pct=(int)v;signals++;}
 if(num_near(t,{"ttl","span"},v)&&v>=640&&v<=3840){p.ttl_span=snap_span(v);signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="rag-"+slug(p.purpose+"-"+p.policy+"-"+p.scope);
 p.name=p.purpose+" "+p.policy+" "+p.scope+" rag";
 p.tags={p.purpose,p.policy,p.scope};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto tour cited manuale citazioni, chiedimi prima","concert"));
 profiles_.back().id="rag-concert-cited";profiles_.back().name="Concert Cited Manual";profiles_.back().favorite=true;
 add(generate("DJ club rephrase diagnostica rapido","club"));
 profiles_.back().id="rag-club-rephrase";profiles_.back().name="Club Rephrase Diagnostics";
 add(generate("spettacolo teatrale strict patch preciso","theatre"));
 profiles_.back().id="rag-theatre-strict";profiles_.back().name="Theatre Strict Patch";profiles_.back().locked=true;
 add(generate("broadcast studio balanced fixture qualita rigorosa","broadcast"));
 profiles_.back().id="rag-broadcast-balanced";profiles_.back().name="Broadcast Balanced Fixture";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert Cited";templates_.back().locked=false;
 log("init 4 profili rag generati da descrizione");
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
  else if(op=="goal-count")c.goal_count=clampi(c.goal_count+num,1,8);
  else if(op=="confidence-target")c.confidence_target_pct=clampi(c.confidence_target_pct+num,5,95);
  else if(op=="safety-margin")c.safety_margin_pct=clampi(c.safety_margin_pct+num,0,20);
  else if(op=="spare-cues")c.spare_cues=clampi(c.spare_cues+num,1,32);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="constraint-count")c.constraint_count=clampi(c.constraint_count+num,0,8);
  else if(op=="probe-turns")c.probe_turns=clampi(c.probe_turns+num,1,32);
  else if(op=="probe-budget")c.probe_budget_ms=clampi(c.probe_budget_ms+num,10,2000);
  else if(op=="warning-budget")c.warning_budget=clampi(c.warning_budget+num,0,64);
  else if(op=="ttl-span"){int idx=0;for(int i=0;i<7;i++)if(kSpans[i]==c.ttl_span)idx=i;c.ttl_span=kSpans[clampi(idx+num,0,6)];}
  else if(op=="repair-passes")c.repair_passes=clampi(c.repair_passes+num,0,3);
  else if(op=="intent-cache")c.intent_cache=clampi(c.intent_cache+num,0,128);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="warning-cap-pct")c.warning_cap_pct=clampi(c.warning_cap_pct+num,0,100);
  else if(op=="confirm-timeout")c.confirm_timeout_s=clampi(c.confirm_timeout_s+num,0,120);
  else if(op=="RAG-pct")c.RAG_pct=clampi(c.RAG_pct+num,5,150);
  else if(op=="cue-cap")c.cue_cap=clampi(c.cue_cap+num,0,8192);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="policy")c.policy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="strict-gate")c.strict_gate=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-takecontrol")c.allow_takecontrol=num?1:0;
  else if(op=="reserve-intents")c.reserve_intents=clampi(c.reserve_intents+num*2,240,2160);
  else if(op=="autosave")c.autosave_s=clampi(c.autosave_s+num,1,120);
  else if(op=="group-cap")c.group_cap=clampi(c.group_cap+num,0,400);
  else if(op=="takecontrol-required")c.takecontrol_required=num?1:0;
  else if(op=="control-tier")c.control_tier=clampi(c.control_tier+num,0,3);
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
 for(auto&p:o)keys.push_back(sort_idx==1?p.goal_count:sort_idx==2?p.confidence_target_pct:
  sort_idx==3?p.probe_turns:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.repair_passes:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo RAG");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.purpose+"/"+p.policy+"/"+p.scope]++;
  auto m=rag_metrics(p);
  if(p.spare_cues>p.intent_cache&&p.intent_cache>0)o.push_back(p.id+": spare-cues oltre intent cache");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.coverage_pct<p.confidence_target_pct)o.push_back(p.id+": coverage sotto confidence-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom CPU sotto il minimo");
  if(m.warnings_open>p.cue_cap)o.push_back(p.id+": warning oltre cap");
  if(p.constraint_count==0)o.push_back(p.id+": nessun vincolo dichiarato");
  if(p.warning_budget==0&&m.stale_conflicts>0)o.push_back(p.id+": warning-budget zero con intenti falliti nel probe");
  if(m.missing_constraints>0)o.push_back(p.id+": sorgenti oltre le 5 core nel probe");
  if(m.constraints_seen<p.constraint_count)o.push_back(p.id+": sorgenti dichiarate oltre le 5 core, non tutte esercitate nel probe");
  if(p.RAG_pct<40)o.push_back(p.id+": RAG basso, coverage a rischio");
  if(p.confirm_timeout_s==0&&p.repair_passes>0)o.push_back(p.id+": confirm-timeout zero con repair passes");
  if(p.intent_cache==0)o.push_back(p.id+": intent cache zero");
  if(p.description.empty())o.push_back(p.id+": descrizione RAG assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.probe_budget_ms>100)o.push_back(p.id+": probe budget oltre 100ms");
  if(m.probes_ok==0)o.push_back(p.id+": probe converse3/5 rifiutato (retrieve/cite/verify/cache)");
  if(p.takecontrol_required&&p.scope=="patch")o.push_back(p.id+": citazione richiesta con scope patch");
  if(p.autosave_s>60)o.push_back(p.id+": autosave oltre 60s, recupero piu lento");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo purpose/policy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,purpose,policy,scope,goal_count,confidence_target,safety_margin_pct,spare_cues,confidence_floor,constraint_count,probe_turns,probe_budget_ms,warning_budget,ttl_span,repair_passes,intent_cache,confidence,coverage,intents_ok,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.policy<<","<<p.scope<<","<<p.goal_count<<","<<p.confidence_target_pct<<","<<p.safety_margin_pct<<","<<p.spare_cues<<","<<p.confidence_floor_pct<<","<<p.constraint_count<<","<<p.probe_turns<<","<<p.probe_budget_ms<<","<<p.warning_budget<<","<<p.ttl_span<<","<<p.repair_passes<<","<<p.intent_cache<<","<<p.confidence_pct<<","<<s.coverage_pct<<","<<s.intents_ok<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Technician RAG help (S41.04, TX OFF, converse3/5 probe, synthetic corpus only)\n\n| id | name | purpose | policy | coverage | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.policy<<" | "<<s.coverage_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili RAG: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.policy<<"/"<<p.scope<<" ] goalCount "<<p.goal_count<<" confidenceTarget "<<p.confidence_target_pct<<"% probeTurns "<<p.probe_turns<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.policy<<"|"<<p.scope
  <<"|"<<p.goal_count<<"|"<<p.confidence_target_pct<<"|"<<p.safety_margin_pct<<"|"<<p.spare_cues<<"|"<<p.confidence_floor_pct
  <<"|"<<p.constraint_count<<"|"<<p.probe_turns<<"|"<<p.probe_budget_ms<<"|"<<p.warning_budget<<"|"<<p.ttl_span
  <<"|"<<p.repair_passes<<"|"<<p.intent_cache<<"|"<<p.confidence_pct<<"|"<<p.warning_cap_pct<<"|"<<p.confirm_timeout_s
  <<"|"<<p.RAG_pct<<"|"<<p.min_headroom_pct<<"|"<<p.cue_cap<<"|"<<p.strict_gate
  <<"|"<<p.confirm_required<<"|"<<p.allow_takecontrol<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0)
  <<"|"<<p.reserve_intents<<"|"<<p.autosave_s<<"|"<<p.group_cap<<"|"<<p.takecontrol_required<<"|"<<p.control_tier;return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.policy=t[4];p.scope=t[5];
  p.goal_count=std::stoi(t[6]);p.confidence_target_pct=std::stoi(t[7]);p.safety_margin_pct=std::stoi(t[8]);
  p.spare_cues=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.constraint_count=std::stoi(t[11]);
  if(v1){p.probe_turns=6;p.probe_budget_ms=16;p.warning_budget=4;p.ttl_span=1280;
   p.repair_passes=1;p.intent_cache=32;p.confidence_pct=80;p.warning_cap_pct=90;p.confirm_timeout_s=30;
   p.RAG_pct=100;p.min_headroom_pct=10;p.cue_cap=4096;p.strict_gate=1;
   p.confirm_required=1;p.allow_takecontrol=0;p.output_enabled=0;}
  else{p.probe_turns=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);
   p.warning_budget=std::stoi(t[14]);p.ttl_span=std::stoi(t[15]);
   p.repair_passes=std::stoi(t[16]);p.intent_cache=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.warning_cap_pct=std::stoi(t[19]);
   p.confirm_timeout_s=std::stoi(t[20]);p.RAG_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.cue_cap=std::stoi(t[23]);
   p.strict_gate=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_takecontrol=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";
   if(t.size()>37){p.reserve_intents=std::stoi(t[33]);p.autosave_s=std::stoi(t[34]);
    p.group_cap=std::stoi(t[35]);p.takecontrol_required=std::stoi(t[36]);
    p.control_tier=std::stoi(t[37]);}}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-RAGDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\nprobeOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-RAGDEPTH-2"&&lines[0]!="LUMEN-RAGDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-RAGDEPTH-1";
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
 std::ostringstream o;o<<"ragdepth: "<<profiles_.size()<<" profili rag (probe converse3 retrieve/cite/gate + converse5 verify, corpus sintetico), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.purpose<<"/"<<p.policy<<" confidenceTarget "<<p.confidence_target_pct
  <<"% categories "<<p.constraint_count<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(purpose)+" "+std::string(tags);
 if(energy>=75)desc+=" RAG pieno";
 else if(energy>0&&energy<=30)desc+=" delicato calmo";
 Profile g=generate(desc,purpose);
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.purpose+"/"+p.policy+"/"+p.scope;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: tighten deterministically, never loosen safety
  g.scope=g.scope=="patch"?"manual":"patch";
  g.confidence_target_pct=clampi(g.confidence_target_pct+5,5,95);
  g.id="rag-"+slug(g.purpose+"-"+g.policy+"-tight");base=g.id;}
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
 auto s=stats(p.profile);auto m=rag_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima RAG "<<p.profile.name<<" ["<<p.profile.purpose<<"/"<<p.profile.policy<<"/"<<p.profile.scope
  <<"] probeTurns "<<p.profile.probe_turns<<" goalCount "<<p.profile.goal_count
  <<" coverage "<<m.coverage_pct<<"% intentsOk "<<m.intents_ok
  <<" validationsPass "<<m.validations_pass<<" warningsOpen "<<m.warnings_open
  <<" goalsUsed "<<m.goals_used<<" headroom "<<m.eff_headroom_pct
  <<"% staleConflicts "<<m.stale_conflicts<<" probesOk "<<m.probes_ok<<"/"<<m.probes<<" meanCueX100 "<<m.mean_cue_x100<<" policy "<<m.policy_name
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
  "; probe converse3/5 etichettato (retrieve/extractive/citations/gate/pipeline/verify), corpus tecnico sintetico bounded, strict gate, citazioni richieste, output OFF; apply scrive solo nel registry, nessuna risposta applicata (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=rag_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.warnings_open>p->cue_cap){if(err)*err="stage rifiutato: warning oltre cap";return false;}
 if(m.violations.find("rephrase-risk")!=std::string::npos&&!p->allow_takecontrol){if(err)*err="stage rifiutato: takecontrol non consentito";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/confidence-target";return false;}
 if(m.coverage_pct<p->confidence_target_pct){if(err)*err="stage rifiutato: coverage sotto confidence-target";return false;}
 if(p->constraint_count==0){if(err)*err="stage rifiutato: nessun vincolo dichiarato";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:ragdepth:"+p->id+":scope"+p->scope+":txOff";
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
   "\",\"goalCount\":%d,\"confidenceTargetPct\":%d,\"safetyMarginPct\":%d,\"spareCues\":%d,"
   "\"confidenceFloorPct\":%d,\"constraintCount\":%d,\"probeTurns\":%d,\"probeBudgetMs\":%d,"
   "\"warningBudget\":%d,\"ttlSpan\":%d,\"repairPasses\":%d,\"intentCache\":%d,"
   "\"confidencePct\":%d,\"warningCapPct\":%d,\"confirmTimeoutS\":%d,\"RAGPct\":%d,"
   "\"minHeadroomPct\":%d,\"cueCap\":%d,\"strictGate\":%d,\"confirmRequired\":%d,"
   "\"allowTakecontrol\":%d,\"reserveIntents\":%d,\"autosaveS\":%d,\"groupCap\":%d,\"takecontrolRequired\":%d,\"controlTier\":%d,\"coveragePct\":%d,\"intentsOk\":%d,\"violations\":%d,",
   p.goal_count,p.confidence_target_pct,p.safety_margin_pct,p.spare_cues,
   p.confidence_floor_pct,p.constraint_count,p.probe_turns,p.probe_budget_ms,
   p.warning_budget,p.ttl_span,p.repair_passes,p.intent_cache,
   p.confidence_pct,p.warning_cap_pct,p.confirm_timeout_s,p.RAG_pct,
   p.min_headroom_pct,p.cue_cap,p.strict_gate,p.confirm_required,
   p.allow_takecontrol,p.reserve_intents,p.autosave_s,p.group_cap,p.takecontrol_required,p.control_tier,s.coverage_pct,s.intents_ok,s.violations);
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
} // namespace lumen::ragdepth

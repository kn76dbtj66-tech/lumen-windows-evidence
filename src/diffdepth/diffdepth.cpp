#include "lumen/diffdepth/diffdepth.hpp"
#include "lumen/showdiff/showdiff.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::diffdepth {
namespace {
namespace sd = lumen::showdiff;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"diff":o;}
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
 int v[]={x.sections,x.auto_target_pct,x.conflict_tolerance_pct,x.history_depth,
  x.confidence_floor_pct,x.reviewers,x.probe_entities,x.merge_budget_ms,
  x.conflict_budget,x.ours_bias_pct,x.retries,x.snapshot_cache,
  x.confidence_pct,x.unresolved_cap_pct,x.cache_ttl_s,x.sample_pct,
  x.min_headroom_pct,x.unresolved_cap,x.strict_refs,x.confirm_required,
  x.allow_addadd,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}))return bad("purpose non valido");
 if(!in_list(x.policy,{"manual","ours","theirs","assisted","strict"}))return bad("policy non valida (manual|ours|theirs|assisted|strict)");
 if(!in_list(x.scope,{"full","patch","conflicts","mixed"}))return bad("scope non valido (full|patch|conflicts|mixed)");
 if(x.sections<1||x.sections>16)return bad("sections 1..16");
 if(x.auto_target_pct<30||x.auto_target_pct>95)return bad("auto-target 30..95");
 if(x.conflict_tolerance_pct<5||x.conflict_tolerance_pct>60)return bad("conflict tolerance 5..60");
 if(x.history_depth<1||x.history_depth>32)return bad("history depth 1..32");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.reviewers<0||x.reviewers>8)return bad("reviewers 0..8");
 if(x.probe_entities<1||x.probe_entities>32)return bad("probe entities 1..32");
 if(x.merge_budget_ms<10||x.merge_budget_ms>2000)return bad("merge budget 10..2000ms");
 if(x.conflict_budget<0||x.conflict_budget>64)return bad("conflict budget 0..64");
 if(x.ours_bias_pct<0||x.ours_bias_pct>100)return bad("ours bias 0..100");
 if(x.retries<0||x.retries>3)return bad("retries 0..3");
 if(x.snapshot_cache<0||x.snapshot_cache>128)return bad("snapshot cache 0..128");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.unresolved_cap_pct<0||x.unresolved_cap_pct>100)return bad("drop cap pct 0..100");
 if(x.cache_ttl_s<0||x.cache_ttl_s>86400)return bad("cache TTL 0..86400s");
 if(x.sample_pct<0||x.sample_pct>100)return bad("sample 0..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.unresolved_cap<0||x.unresolved_cap>16)return bad("drop cap 0..16");
 if((x.strict_refs!=0&&x.strict_refs!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_addadd!=0&&x.allow_addadd!=1))return bad("flag merge 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF)");
 return true;
}
MergeMetrics merge_metrics_uncached(const Profile& x){
 MergeMetrics m;
 // Real showdiff probe: synthetic base/ours/theirs documents (labelled,
 // no file read) -> diffShows + merge3 + patch round-trip + validation.
 static const char* kSections[]={"fixtures","groups","presets","cues",
  "sequences","executors","effects","macros","media","layouts","users",
  "timecode","stageObjects","profiles","customA","customB"};
 int want=clampi(x.sections,1,16);
 int used=x.scope=="patch"?(want+1)/2:x.scope=="conflicts"?std::max(1,want/3):want;
 int per=std::max(1,x.probe_entities*clampi(x.sample_pct,0,100)/100);
 auto ent=[&](const std::string& sec,const std::string& id,int value,int fade){
  sd::Entity e;e.section=sec;e.id=id;
  e.fields["id"]=sd::JsonValue(id);
  e.fields["name"]=sd::JsonValue(sec+" "+id);
  e.fields["value"]=sd::JsonValue(value);
  e.fields["fade"]=sd::JsonValue(fade);return e;};
 sd::ShowDocument base,ours,theirs;
 for(auto* d:{&base,&ours,&theirs}){
  d->settings["name"]=sd::JsonValue("probe-show");
  d->settings["version"]=sd::JsonValue(1);
  d->settings["mode"]=sd::JsonValue("base");}
 for(int s=0;s<used;s++){
  std::string sec=kSections[s];
  for(int i=0;i<per;i++)
   base.sections[sec].push_back(ent(sec,"e"+std::to_string(i+1),(s+1)*100+i*10,i%5));}
 ours=base;theirs=base;
 ours.settings["name"]=sd::JsonValue("probe-show-ours");
 ours.settings["mode"]=sd::JsonValue("ours");
 theirs.settings["version"]=sd::JsonValue(2);
 theirs.settings["mode"]=sd::JsonValue("theirs");
 for(int s=0;s<used;s++){
  std::string sec=kSections[s];
  auto& ov=ours.sections[sec];auto& tv=theirs.sections[sec];
  for(int i=0;i<per;i++){
   if(i%3==0)ov[i].fields["value"]=sd::JsonValue((s+1)*100+i*10+1);
   if(i%3==0)tv[i].fields["value"]=sd::JsonValue((s+1)*100+i*10+5);
   if(i%3==1)tv[i].fields["fade"]=sd::JsonValue((i%5)+1);}
  ov.erase(std::remove_if(ov.begin(),ov.end(),[&](const sd::Entity& e){
   return e.id=="e7"||e.id=="e14"||e.id=="e21"||e.id=="e28";}),ov.end());
  tv.erase(std::remove_if(tv.begin(),tv.end(),[&](const sd::Entity& e){
   return e.id=="e11"||e.id=="e22";}),tv.end());
  ov.push_back(ent(sec,"ours-new",700+s,1));
  tv.push_back(ent(sec,"theirs-new",800+s,2));
  ov.push_back(ent(sec,"both-new",100+x.ours_bias_pct,1));
  tv.push_back(ent(sec,"both-new",200,2));}
 base.canonicalize();ours.canonicalize();theirs.canonicalize();
 auto diff=sd::diffShows(base,ours);
 m.changed=diff.ok()?(int)diff.value->entries.size():0;
 sd::MergeOptions opt;
 opt.policy=x.policy=="theirs"?sd::MergePolicy::Theirs
  :(x.policy=="manual"||x.policy=="strict"||x.policy=="assisted")
   ?sd::MergePolicy::Manual:sd::MergePolicy::Ours;
 auto out=sd::merge3(base,ours,theirs,opt);
 if(x.policy=="assisted"&&out.ok()){
  for(auto& c:out.value->conflicts)
   opt.manual[sd::conflictKey(c.section,c.id,c.field)]=
    {x.ours_bias_pct>=50?sd::ManualResolution::Choice::Ours
                        :sd::ManualResolution::Choice::Theirs,{}};
  out=sd::merge3(base,ours,theirs,opt);}
 m.sections_used=used;
 m.entities_total=(int)base.entityCount();
 m.eff_auto_target_pct=x.auto_target_pct;m.eff_reviewers=x.reviewers;
 m.eff_conflict_tolerance_pct=x.conflict_tolerance_pct;
 m.policy_name=x.policy;m.scope_kind=x.scope;
 std::vector<std::string> codes;
 if(!out.ok()){codes.push_back("merge-invalid");}
 else{
  auto& o=*out.value;
  m.entities=(int)o.document.entityCount();
  m.conflicts=(int)o.stats.conflicts;
  m.unresolved=(int)o.stats.unresolved;
  m.auto_merged=(int)(o.stats.autoMergedFields+o.stats.autoMergedEntities);
  m.patch_ops=(int)o.forward.ops.size();
  for(auto& c:o.conflicts)if(c.kind==sd::ConflictKind::AddAdd)m.addadd_conflicts++;
  m.validation_issues=(int)sd::validateShow(o.document,x.strict_refs!=0).issues.size();
  auto inv=sd::applyPatch(o.document,o.inverse);
  auto fwd=sd::applyPatch(ours,o.forward);
  m.roundtrip_ok=inv.ok()&&fwd.ok()&&*inv.value==ours&&*fwd.value==o.document;
  std::string ser=sd::serializeShow(o.document);
  unsigned long long h=1469598103934665603ULL;
  for(unsigned char c:ser){h^=c;h*=1099511628211ULL;}
  char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",h);m.checksum=buf;}
 int denom=std::max(1,m.conflicts+m.auto_merged);
 m.coverage_pct=clampi((int)std::lround(100.0*(1.0-(double)m.unresolved/denom)),0,100);
 m.eff_coverage_pct=m.coverage_pct;
 // declared cost model: 0.02ms/entity + 0.05ms/conflict (probe scale)
 double cost=m.entities_total*0.02+m.conflicts*0.05;
 m.eff_headroom_pct=x.merge_budget_ms>0
  ?clampi((int)std::lround(100.0*(x.merge_budget_ms-cost)/x.merge_budget_ms),-100,100):0;
 m.within_budget=m.roundtrip_ok&&m.validation_issues==0&&
  m.unresolved<=x.unresolved_cap&&x.reviewers>0&&cost<=x.merge_budget_ms;
 if(m.conflicts>x.conflict_budget&&x.conflict_budget>0)codes.push_back("conflicts-over-budget");
 if(x.conflict_budget==0&&m.conflicts>0)codes.push_back("conflict-budget-zero");
 if(m.unresolved>x.unresolved_cap)codes.push_back("unresolved-over-cap");
 if(m.conflicts>0&&100*m.unresolved/std::max(1,m.conflicts)>x.unresolved_cap_pct)
  codes.push_back("unresolved-pct-over-cap");
 if(m.conflicts>0&&100*m.conflicts/std::max(1,m.entities_total)>x.conflict_tolerance_pct)
  codes.push_back("conflict-pct-over-tolerance");
 if(m.addadd_conflicts>0&&!x.allow_addadd)codes.push_back("addadd-not-allowed");
 if(x.reviewers==0)codes.push_back("no-reviewer");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(m.coverage_pct<10)codes.push_back("coverage-low");
 if(m.validation_issues>0)codes.push_back("validation-issues");
 if(!m.roundtrip_ok)codes.push_back("roundtrip-failed");
 if(m.unresolved>0)codes.push_back("unresolved-present");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}
MergeMetrics merge_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,MergeMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 MergeMetrics m=merge_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=merge_metrics(x);
 s.coverage_pct=m.coverage_pct;
 s.entities=m.entities;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&(m.addadd_conflicts==0||x.allow_addadd==1);
 int w=0;
 if(x.history_depth>x.snapshot_cache&&x.snapshot_cache>0)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.coverage_pct<10)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.unresolved>x.unresolved_cap)w++;
 if(x.reviewers==0)w++;
 if(x.conflict_budget==0)w++;
 if(x.cache_ttl_s==0)w++;
 if(x.snapshot_cache==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.merge_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.coverage_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.unresolved<=x.unresolved_cap&&m.within_budget&&m.coverage_pct>=10&&
   (m.addadd_conflicts==0||x.allow_addadd==1);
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
 // merge policy keywords; physical output is never inferred
 if(has(t,"assistito")||has(t,"assisted")||has(t,"guidato")){p.policy="assisted";signals++;}
 else if(has(t,"rigoroso")||has(t,"strict")||has(t,"severo")){p.policy="strict";signals++;}
 else if(has(t,"manuale")||has(t,"manual")||has(t,"a mano")){p.policy="manual";signals++;}
 else if(has(t,"loro")||has(t,"theirs")||has(t,"remoto")){p.policy="theirs";signals++;}
 else if(has(t,"nostro")||has(t,"ours")||has(t,"locale")){p.policy="ours";signals++;}
 if(has(t,"conflitti")||has(t,"conflicts")){p.scope="conflicts";signals++;}
 else if(has(t,"patch")){p.scope="patch";signals++;}
 else if(has(t,"misto")||has(t,"mixed")){p.scope="mixed";signals++;}
 else if(has(t,"completo")||has(t,"full")||has(t,"intero")){p.scope="full";signals++;}
 if(has(t,"accendi")||has(t,"trasmetti")||has(t,"output fisico")||
    has(t,"physical output")||has(t,"dmx out")||has(t,"applica allo show")||
    has(t,"apply to show")){
  p.scope="full";p.note="output fisico non inferito: TX OFF, merge mai applicato allo show";signals++;}
 if(has(t,"senza add-add")||has(t,"no add-add")||has(t,"niente add-add")){
  p.allow_addadd=0;signals++;}
 if(has(t,"riferimenti rigorosi")||has(t,"strict refs")||has(t,"controllo riferimenti")){
  p.strict_refs=1;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"leggero")||has(t,"lightweight")||has(t,"rapido")||has(t,"quick")){
  p.sections=2;p.reviewers=1;p.probe_entities=3;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.auto_target_pct=90;p.conflict_tolerance_pct=10;p.strict_refs=1;signals++;}
 if(has(t,"tour")||has(t,"multi-operatore")||has(t,"multi operator")){
  p.reviewers=3;p.history_depth=12;signals++;}
 double v=0;
 if(num_near(t,{"sezioni","sections"},v)&&v>=1&&v<=16){p.sections=(int)v;signals++;}
 if(num_near(t,{"revisori","reviewers"},v)&&v>=0&&v<=8){p.reviewers=(int)v;signals++;}
 if(num_near(t,{"entita","entities"},v)&&v>=1&&v<=32){p.probe_entities=(int)v;signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="diff-"+slug(p.purpose+"-"+p.policy+"-"+p.scope);
 p.name=p.purpose+" "+p.policy+" "+p.scope+" merge";
 p.tags={p.purpose,p.policy,p.scope};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto tour merge assistito guidato completo 3 revisori, chiedimi prima","concert"));
 profiles_.back().id="diff-concert-assisted";profiles_.back().name="Concert Assisted Merge";profiles_.back().favorite=true;
 add(generate("DJ club merge nostro locale patch rapido","club"));
 profiles_.back().id="diff-club-ours";profiles_.back().name="Club Ours Patch";
 add(generate("spettacolo teatrale merge loro remoto preciso accurato","theatre"));
 profiles_.back().id="diff-theatre-theirs";profiles_.back().name="Theatre Theirs Merge";profiles_.back().locked=true;
 add(generate("broadcast studio merge rigoroso strict conflitti controllo riferimenti","broadcast"));
 profiles_.back().id="diff-broadcast-strict";profiles_.back().name="Broadcast Strict Conflicts";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert Merge";templates_.back().locked=false;
 log("init 4 profili merge generati da descrizione");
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
  else if(op=="sections")c.sections=clampi(c.sections+num,1,16);
  else if(op=="auto-target")c.auto_target_pct=clampi(c.auto_target_pct+num,30,95);
  else if(op=="conflict-tolerance")c.conflict_tolerance_pct=clampi(c.conflict_tolerance_pct+num,5,60);
  else if(op=="history")c.history_depth=clampi(c.history_depth+num,1,32);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="reviewers")c.reviewers=clampi(c.reviewers+num,0,8);
  else if(op=="probe-entities")c.probe_entities=clampi(c.probe_entities+num,1,32);
  else if(op=="merge-budget")c.merge_budget_ms=clampi(c.merge_budget_ms+num,10,2000);
  else if(op=="conflict-budget")c.conflict_budget=clampi(c.conflict_budget+num,0,64);
  else if(op=="ours-bias")c.ours_bias_pct=clampi(c.ours_bias_pct+num,0,100);
  else if(op=="retries")c.retries=clampi(c.retries+num,0,3);
  else if(op=="snapshot-cache")c.snapshot_cache=clampi(c.snapshot_cache+num,0,128);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="unresolved-cap-pct")c.unresolved_cap_pct=clampi(c.unresolved_cap_pct+num,0,100);
  else if(op=="cache-ttl")c.cache_ttl_s=clampi(c.cache_ttl_s+num,0,86400);
  else if(op=="sample")c.sample_pct=clampi(c.sample_pct+num,0,100);
  else if(op=="unresolved-cap")c.unresolved_cap=clampi(c.unresolved_cap+num,0,16);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="policy")c.policy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="strict-refs")c.strict_refs=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-addadd")c.allow_addadd=num?1:0;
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
 for(auto&p:o)keys.push_back(sort_idx==1?p.sections:sort_idx==2?p.auto_target_pct:
  sort_idx==3?p.probe_entities:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.retries:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo merge");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.purpose+"/"+p.policy+"/"+p.scope]++;
  auto m=merge_metrics(p);
  if(p.history_depth>p.snapshot_cache&&p.snapshot_cache>0)o.push_back(p.id+": history oltre snapshot cache");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.coverage_pct<10)o.push_back(p.id+": coverage merge bassa (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom budget sotto il minimo");
  if(m.unresolved>p.unresolved_cap)o.push_back(p.id+": conflitti irrisolti oltre cap");
  if(p.reviewers==0)o.push_back(p.id+": nessun revisore umano");
  if(p.conflict_budget==0&&m.entities>0)o.push_back(p.id+": conflict budget zero con conflitti nel probe");
  if(m.addadd_conflicts>0)o.push_back(p.id+": conflitti add/add nel probe sintetico");
  if(p.cache_ttl_s==0)o.push_back(p.id+": cache TTL zero (cache effimera)");
  if(p.snapshot_cache==0)o.push_back(p.id+": snapshot cache zero");
  if(p.description.empty())o.push_back(p.id+": descrizione sorgente assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.merge_budget_ms>100)o.push_back(p.id+": merge budget oltre 100ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo purpose/policy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,purpose,policy,scope,sections,auto_target,conflict_tolerance,history,confidence_floor,reviewers,probe_entities,merge_budget_ms,conflict_budget,ours_bias,retries,snapshot_cache,confidence,coverage,entities,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.policy<<","<<p.scope<<","<<p.sections<<","<<p.auto_target_pct<<","<<p.conflict_tolerance_pct<<","<<p.history_depth<<","<<p.confidence_floor_pct<<","<<p.reviewers<<","<<p.probe_entities<<","<<p.merge_budget_ms<<","<<p.conflict_budget<<","<<p.ours_bias_pct<<","<<p.retries<<","<<p.snapshot_cache<<","<<p.confidence_pct<<","<<s.coverage_pct<<","<<s.entities<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Show diff/merge (S27.05, TX OFF, probe sintetico)\n\n| id | name | purpose | policy | coverage | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.policy<<" | "<<s.coverage_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili merge: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.policy<<"/"<<p.scope<<" ] sections "<<p.sections<<" autoTarget "<<p.auto_target_pct<<"% probeEntities "<<p.probe_entities<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.policy<<"|"<<p.scope
  <<"|"<<p.sections<<"|"<<p.auto_target_pct<<"|"<<p.conflict_tolerance_pct<<"|"<<p.history_depth<<"|"<<p.confidence_floor_pct
  <<"|"<<p.reviewers<<"|"<<p.probe_entities<<"|"<<p.merge_budget_ms<<"|"<<p.conflict_budget<<"|"<<p.ours_bias_pct
  <<"|"<<p.retries<<"|"<<p.snapshot_cache<<"|"<<p.confidence_pct<<"|"<<p.unresolved_cap_pct<<"|"<<p.cache_ttl_s
  <<"|"<<p.sample_pct<<"|"<<p.min_headroom_pct<<"|"<<p.unresolved_cap<<"|"<<p.strict_refs
  <<"|"<<p.confirm_required<<"|"<<p.allow_addadd<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.policy=t[4];p.scope=t[5];
  p.sections=std::stoi(t[6]);p.auto_target_pct=std::stoi(t[7]);p.conflict_tolerance_pct=std::stoi(t[8]);
  p.history_depth=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.reviewers=std::stoi(t[11]);
  if(v1){p.probe_entities=6;p.merge_budget_ms=16;p.conflict_budget=24;p.ours_bias_pct=55;
   p.retries=1;p.snapshot_cache=32;p.confidence_pct=80;p.unresolved_cap_pct=10;p.cache_ttl_s=3600;
   p.sample_pct=100;p.min_headroom_pct=10;p.unresolved_cap=4;p.strict_refs=1;
   p.confirm_required=1;p.allow_addadd=1;p.output_enabled=0;}
  else{p.probe_entities=std::stoi(t[12]);p.merge_budget_ms=std::stoi(t[13]);
   p.conflict_budget=std::stoi(t[14]);p.ours_bias_pct=std::stoi(t[15]);
   p.retries=std::stoi(t[16]);p.snapshot_cache=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.unresolved_cap_pct=std::stoi(t[19]);
   p.cache_ttl_s=std::stoi(t[20]);p.sample_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.unresolved_cap=std::stoi(t[23]);
   p.strict_refs=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_addadd=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-DIFFDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-DIFFDEPTH-2"&&lines[0]!="LUMEN-DIFFDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-DIFFDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("modelOnly=",0)==0)continue;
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
 std::ostringstream o;o<<"diffdepth: "<<profiles_.size()<<" profili merge (probe sintetico showdiff, nessuno show reale applicato), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.purpose<<"/"<<p.policy<<" autoTarget "<<p.auto_target_pct
  <<"% reviewers "<<p.reviewers<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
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
  g.scope=g.scope=="mixed"?"full":"mixed";
  g.auto_target_pct=clampi(g.auto_target_pct+10,30,95);
  g.id="diff-"+slug(g.purpose+"-"+g.policy+"-tight");base=g.id;}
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
 auto s=stats(p.profile);auto m=merge_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima merge "<<p.profile.name<<" ["<<p.profile.purpose<<"/"<<p.profile.policy<<"/"<<p.profile.scope
  <<"] probeEntities "<<p.profile.probe_entities<<" sections "<<p.profile.sections
  <<" coverage "<<m.coverage_pct<<"% entities "<<m.entities
  <<" addAdd "<<m.addadd_conflicts<<" unresolved "<<m.unresolved
  <<" sectionsUsed "<<m.sections_used<<" headroom "<<m.eff_headroom_pct
  <<"% validationIssues "<<m.validation_issues<<" policy "<<m.policy_name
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
  "; probe sintetico etichettato, strict refs, confirm richiesto, output OFF; apply scrive solo nel registry, merge mai applicato allo show (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=merge_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.unresolved>p->unresolved_cap){if(err)*err="stage rifiutato: conflitti irrisolti oltre cap";return false;}
 if(m.addadd_conflicts>0&&!p->allow_addadd){if(err)*err="stage rifiutato: add/add non consentiti";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/round-trip/validazione";return false;}
 if(m.coverage_pct<10){if(err)*err="stage rifiutato: coverage merge sotto 10%";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:diff:"+p->id+":scope"+p->scope+":txOff";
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
   "\",\"sections\":%d,\"autoTargetPct\":%d,\"conflictTolerancePct\":%d,\"historyDepth\":%d,"
   "\"confidenceFloorPct\":%d,\"reviewers\":%d,\"probeEntities\":%d,\"mergeBudgetMs\":%d,"
   "\"conflictBudget\":%d,\"oursBiasPct\":%d,\"retries\":%d,\"snapshotCache\":%d,"
   "\"confidencePct\":%d,\"unresolvedCapPct\":%d,\"cacheTtlS\":%d,\"samplePct\":%d,"
   "\"minHeadroomPct\":%d,\"unresolvedCap\":%d,\"strict_refs\":%d,\"confirmRequired\":%d,"
   "\"allowAddadd\":%d,\"coveragePct\":%d,\"entities\":%d,\"violations\":%d,",
   p.sections,p.auto_target_pct,p.conflict_tolerance_pct,p.history_depth,
   p.confidence_floor_pct,p.reviewers,p.probe_entities,p.merge_budget_ms,
   p.conflict_budget,p.ours_bias_pct,p.retries,p.snapshot_cache,
   p.confidence_pct,p.unresolved_cap_pct,p.cache_ttl_s,p.sample_pct,
   p.min_headroom_pct,p.unresolved_cap,p.strict_refs,p.confirm_required,
   p.allow_addadd,s.coverage_pct,s.entities,s.violations);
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
} // namespace lumen::diffdepth

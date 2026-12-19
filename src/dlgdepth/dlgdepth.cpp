#include "lumen/dlgdepth/dlgdepth.hpp"
#include "lumen/converse2/converse2.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::dlgdepth {
namespace {
namespace c2 = lumen::converse2;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"dlg":o;}
bool num_near(const std::string& t,const std::vector<std::string>& marks,double& out){
 for(auto&m:marks){size_t p=t.find(m);if(p==std::string::npos)continue;
  size_t e=p;while(e>0&&(t[e-1]==' '))e--;size_t b=e;
  while(b>0&&(std::isdigit((unsigned char)t[b-1])||t[b-1]=='.'||t[b-1]==','))b--;
  if(b<e&&e-b<=8){std::string n=t.substr(b,e-b);std::replace(n.begin(),n.end(),',','.');try{out=std::stod(n);return true;}catch(...){}}
  for(size_t i=p+m.size();i<std::min(t.size(),p+m.size()+6);i++){
   if(std::isdigit((unsigned char)t[i])){out=std::stod(t.substr(i));return true;}
   if(t[i]!=' '&&t[i]!=':'&&t[i]!='=')break;}}
 return false;}

std::string purpose_turn(const Profile& x,bool en){
 if(en){
  if(x.purpose=="club")return "DJ club night indoors, 300 people, stage 6 metres, 16 fixtures, haze allowed";
  if(x.purpose=="theatre")return "theatre drama indoors, 200 people, stage 10 metres, 32 fixtures, no strobe";
  if(x.purpose=="broadcast")return "broadcast studio show, 80 people, stage 8 metres, cameras and livestream, no strobe";
  if(x.purpose=="corporate")return "corporate conference indoors, 150 people, stage 8 metres, 20 fixtures";
  if(x.purpose=="worship")return "worship service in church, 250 people, stage 9 metres, 18 fixtures, children present";
  if(x.purpose=="festival")return "outdoor festival, 2000 people, stage 14 metres, 48 fixtures, haze allowed";
  return "rock concert outdoors, 500 people, stage 8 metres, 24 fixtures, moving heads, haze allowed";}
 if(x.purpose=="club")return "serata DJ in discoteca al chiuso, 300 persone, palco 6 metri, 16 fixture, fumo consentito";
 if(x.purpose=="theatre")return "spettacolo teatrale al chiuso, 200 persone, palco 10 metri, 32 fixture, niente strobo";
 if(x.purpose=="broadcast")return "show broadcast in studio, 80 persone, palco 8 metri, telecamere e livestream, niente strobo";
 if(x.purpose=="corporate")return "conferenza aziendale al chiuso, 150 persone, palco 8 metri, 20 fixture";
 if(x.purpose=="worship")return "celebrazione in chiesa, 250 persone, palco 9 metri, 18 fixture, bambini presenti";
 if(x.purpose=="festival")return "festival all'aperto, 2000 persone, palco 14 metri, 48 fixture, fumo consentito";
 return "concerto rock all'aperto, 500 persone, palco 8 metri, 24 fixture, teste mobili, fumo consentito";}
std::vector<std::string> script_turns(const Profile& x){
 bool en=x.language=="en"||(x.language=="auto"&&
   c2::detectLanguage(x.description)==c2::Lang::En);
 std::vector<std::string> t;
 t.push_back(x.description.empty()?purpose_turn(x,en):x.description);
 if(x.topic=="tech-help"){
  t.push_back(en?"the fixtures are dark, how do I check the patch?":"i fixture sono bui, come controllo il patch?");
  t.push_back(en?"it still does not work after that, what else can I check?":"non funziona ancora dopo quello, cosa altro controllo?");
 }else if(x.topic=="live-control"){
  t.push_back(en?"make it warmer and lower the intensity a little":"rendilo piu caldo e abbassa un po' l'intensita");
  t.push_back(en?"now bring it back up for the chorus":"ora rialzalo per il ritornello");
 }else{
  // coreference turn: "it/rendilo" refers to the look from turn 1
  t.push_back(en?"make it warmer and a bit more intimate":"rendilo piu caldo e un po' piu intimo");
  // clarification answer turn
  t.push_back(en?"the stage is 6 metres deep, ceiling 5 metres, budget is standard":
                 "il palco e profondo 6 metri, soffitto 5 metri, budget standard");
 }
 // topic switch turn
 t.push_back(en?"and how do I set up the fixture patch?":"e il patch dei fixture come lo imposto?");
 // correction turn (retracts/overrides earlier slots)
 t.push_back(en?"actually it is indoors and no haze allowed":"anzi, e al chiuso e niente fumo");
 // defaults turn
 t.push_back(x.allow_defaults?(en?"just do it, you decide":"fai tu, decidi tu")
                             :(en?"ask me before assuming anything":"chiedimi prima di assumere qualsiasi cosa"));
 std::vector<std::string> o;
 int n=clampi(x.probe_turns,1,32);
 for(int i=0;i<n;i++)o.push_back(t[std::min<size_t>(i,t.size()-1)]);
 return o;}
c2::ClarificationPlanner::Config planner_cfg(const Profile& x){
 c2::ClarificationPlanner::Config c;
 c.maxQuestionsPerTurn=(size_t)clampi(x.max_questions,0,8);
 c.readyCompleteness=clampi(x.ready_pct,30,95)/100.0;
 c.ambiguityMargin=clampi(x.ambiguity_pct,5,60)/100.0;
 return c;}


unsigned long long profile_hash(const Profile& x){
 unsigned long long h=1469598103934665603ULL;
 auto mix=[&](const std::string& t){for(unsigned char c:t){h^=c;h*=1099511628211ULL;}h^=0xff;h*=1099511628211ULL;};
 mix(x.purpose);mix(x.language);mix(x.topic);mix(x.description);
 int v[]={x.context_turns,x.ready_pct,x.ambiguity_pct,x.coref_window,
  x.confidence_floor_pct,x.max_questions,x.probe_turns,x.turn_budget_ms,
  x.clarify_budget,x.switch_threshold_pct,x.max_reask,x.memory_slots,
  x.confidence_pct,x.assumptions_cap_pct,x.context_ttl_s,x.defaults_pct,
  x.min_margin_pct,x.contradiction_cap,x.safety_first,x.confirm_required,
  x.allow_defaults,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}))return bad("purpose non valido");
 if(!in_list(x.language,{"it","en","mixed","auto"}))return bad("lingua non valida (it|en|mixed|auto)");
 if(!in_list(x.topic,{"setup","tech-help","live-control","mixed"}))return bad("topic non valido");
 if(x.context_turns<1||x.context_turns>64)return bad("context turns 1..64");
 if(x.ready_pct<30||x.ready_pct>95)return bad("ready completeness 30..95");
 if(x.ambiguity_pct<5||x.ambiguity_pct>60)return bad("ambiguity margin 5..60");
 if(x.coref_window<1||x.coref_window>32)return bad("coref window 1..32");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.max_questions<0||x.max_questions>8)return bad("max questions 0..8");
 if(x.probe_turns<1||x.probe_turns>32)return bad("probe turns 1..32");
 if(x.turn_budget_ms<10||x.turn_budget_ms>2000)return bad("turn budget 10..2000ms");
 if(x.clarify_budget<0||x.clarify_budget>64)return bad("clarify budget 0..64");
 if(x.switch_threshold_pct<0||x.switch_threshold_pct>100)return bad("switch threshold 0..100");
 if(x.max_reask<0||x.max_reask>3)return bad("max reask 0..3");
 if(x.memory_slots<0||x.memory_slots>128)return bad("memory slots 0..128");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.assumptions_cap_pct<0||x.assumptions_cap_pct>100)return bad("assumptions cap 0..100");
 if(x.context_ttl_s<0||x.context_ttl_s>86400)return bad("context TTL 0..86400s");
 if(x.defaults_pct<0||x.defaults_pct>100)return bad("defaults cap 0..100");
 if(x.min_margin_pct<0||x.min_margin_pct>100)return bad("min margin 0..100");
 if(x.contradiction_cap<0||x.contradiction_cap>16)return bad("contradiction cap 0..16");
 if((x.safety_first!=0&&x.safety_first!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_defaults!=0&&x.allow_defaults!=1))return bad("flag dialogo 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF)");
 // cross-check against the real converse2 planner config
 auto cfg=planner_cfg(x);
 if(cfg.maxQuestionsPerTurn>8||cfg.readyCompleteness<0.30||cfg.readyCompleteness>0.95||
    cfg.ambiguityMargin<0.05||cfg.ambiguityMargin>0.60)
  return bad("ClarificationPlanner converse2 rifiuta la policy");
 return true;
}
DialogueMetrics dialogue_metrics_uncached(const Profile& x){
 DialogueMetrics m;
 auto turns=script_turns(x);
 c2::ExtendedSituation ext;
 c2::ClarificationPlanner planner(planner_cfg(x));
 c2::ClarificationPlan plan;
 std::vector<std::string> codes;
 for(size_t i=0;i<turns.size();i++){
  c2::extractExtended(turns[i],ext);
  plan=planner.plan(ext,turns[i]);
  m.turns_run=(int)i+1;}
 m.route="abstain";double best_route=0;
 for(auto&turn:turns)for(auto&rd:c2::routeTechHelpMulti(turn))
  if(rd.confidence>best_route){best_route=rd.confidence;m.route=c2::toString(rd.route);}
 m.detected_language=c2::toString(c2::detectLanguage(turns.front()));
 m.category=lumen::converse::toString(ext.base.category);
 m.completeness_pct=clampi((int)std::lround(ext.completeness()*100),0,100);
 m.eff_completeness_pct=m.completeness_pct;
 m.questions=(int)plan.questions.size();
 m.safety_questions=0;
 for(auto&q:plan.questions)if(q.safety)m.safety_questions++;
 m.contradictions=(int)ext.contradictions.size();
 m.provenance=(int)ext.provenance.size();
 m.assumptions=(int)plan.assumptions.size();
 m.ready=plan.readyToPropose;
 m.eff_ready_pct=x.ready_pct;
 m.eff_max_questions=x.max_questions;
 m.eff_ambiguity_pct=x.ambiguity_pct;
 m.eff_margin_pct=clampi((int)std::lround(ext.categoryMargin*100),0,100);
 if(ext.categoryAmbiguous)codes.push_back("category-ambiguous");
 if(m.contradictions>x.contradiction_cap)codes.push_back("contradictions-over-cap");
 if(m.safety_questions>0&&x.clarify_budget==0)codes.push_back("safety-question-no-budget");
 if(m.questions>x.clarify_budget&&x.clarify_budget>0)codes.push_back("questions-over-budget");
 if(!m.ready&&m.completeness_pct<x.ready_pct&&!x.allow_defaults)
  codes.push_back("not-ready-no-defaults");
 if(m.route=="safety_refusal"||m.route=="SafetyRefusal")codes.push_back("route-safety-refusal");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}
DialogueMetrics dialogue_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,DialogueMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 DialogueMetrics m=dialogue_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=dialogue_metrics(x);
 s.completeness_pct=m.completeness_pct;
 s.questions=m.questions;
 s.violations=m.violation_count;
 s.headroom_pct=clampi(m.completeness_pct-x.ready_pct,-100,100);
 s.safety_ok=s.valid&&(m.safety_questions==0||x.clarify_budget>0)&&x.safety_first==1;
 int w=0;
 if(x.coref_window>x.context_turns)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.completeness_pct<x.ready_pct&&!x.allow_defaults)w++;
 if(m.eff_margin_pct<x.min_margin_pct)w++;
 if(m.contradictions>x.contradiction_cap)w++;
 if(x.max_questions==0&&!m.ready)w++;
 if(x.clarify_budget==0&&m.questions>0)w++;
 if(x.context_ttl_s==0)w++;
 if(x.memory_slots==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.turn_budget_ms>500)w++;
 s.warnings=w;
 s.score=clampi((m.completeness_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.ready?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.contradictions<=x.contradiction_cap&&
   (m.ready||m.completeness_pct>=x.ready_pct||x.allow_defaults)&&
   (m.safety_questions==0||x.clarify_budget>0);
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
 // language from the real converse2 detector (mixed stays mixed)
 auto lang=c2::detectLanguage(p.description);
 p.language=lang==c2::Lang::It?"it":lang==c2::Lang::En?"en":
            lang==c2::Lang::Mixed?"mixed":"auto";
 if(lang!=c2::Lang::Unknown)signals++;
 // topic keywords; physical output never becomes a topic
 if(has(t,"patch")||has(t,"errore")||has(t,"error")||has(t,"non funziona")||
    has(t,"does not work")||has(t,"aiuto tecnico")||has(t,"tech help")){
  p.topic="tech-help";signals++;}
 else if(has(t,"blackout")||has(t,"intensita")||has(t,"intensity")||
    has(t,"live")||has(t,"dal vivo")){p.topic="live-control";signals++;}
 else if(has(t,"misto")||has(t,"mixed")){p.topic="mixed";signals++;}
 if(has(t,"accendi")||has(t,"trasmetti")||has(t,"output fisico")||
    has(t,"physical output")||has(t,"dmx out")){
  // never a live topic: stays setup, operator intent refused at stage
  p.topic="setup";p.note="output fisico non inferito: TX OFF, intent rifiutato";}
 if(has(t,"fai tu")||has(t,"just do it")||has(t,"decidi tu")){
  p.allow_defaults=1;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;p.allow_defaults=0;signals++;}
 if(has(t,"sicurezza")||has(t,"safety")||has(t,"bambini")||has(t,"children")||
    has(t,"fotosensibile")||has(t,"photosensitive")){
  p.safety_first=1;p.max_reask=2;p.confidence_floor_pct=50;signals++;}
 if(has(t,"lungo")||has(t,"long")||has(t,"contesto ampio")||has(t,"long context")){
  p.context_turns=32;p.coref_window=16;p.memory_slots=64;signals++;}
 if(has(t,"breve")||has(t,"short")||has(t,"rapido")||has(t,"quick")){
  p.context_turns=8;p.coref_window=4;p.max_questions=1;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"dettagliato")||has(t,"detailed")){
  p.ready_pct=80;p.ambiguity_pct=15;p.max_questions=3;signals++;}
 double v=0;
 if(num_near(t,{"turni","turns"},v)&&v>=1&&v<=64){p.context_turns=(int)v;signals++;}
 if(num_near(t,{"domande","questions"},v)&&v>=0&&v<=8){p.max_questions=(int)v;signals++;}
 if(num_near(t,{"contesto","context"},v)&&v>=1&&v<=64){p.context_turns=(int)v;signals++;}
 if(num_near(t,{"confidenza","confidence"},v)){p.confidence_pct=clampi((int)std::lround(v),0,100);signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="dlg-"+slug(p.purpose+"-"+p.language+"-"+p.topic);
 p.name=p.purpose+" "+p.language+" "+p.topic+" dialogue";
 p.tags={p.purpose,p.language,p.topic};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto rock all'aperto, 500 persone, palco 8 metri, 24 fixture, fumo consentito, chiedimi prima di assumere","concert"));
 profiles_.back().id="dlg-concert-it";profiles_.back().name="Concert IT Dialogue";profiles_.back().favorite=true;
 add(generate("DJ club night indoors, 300 people, stage 6 metres, 16 fixtures, just do it","club"));
 profiles_.back().id="dlg-club-en";profiles_.back().name="Club EN Dialogue";
 add(generate("spettacolo teatrale al chiuso, 200 persone, palco 10 metri, niente strobo, bambini presenti, sicurezza","theatre"));
 profiles_.back().id="dlg-theatre-it";profiles_.back().name="Theatre IT Dialogue";profiles_.back().locked=true;
 add(generate("broadcast studio show, cameras and livestream, patch error help, precise and detailed","broadcast"));
 profiles_.back().id="dlg-broadcast-en";profiles_.back().name="Broadcast EN Tech-Help";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert Dialogue";templates_.back().locked=false;
 log("init 4 profili dialogo generati da descrizione");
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
  else if(op=="context")c.context_turns=clampi(c.context_turns+num,1,64);
  else if(op=="ready")c.ready_pct=clampi(c.ready_pct+num,30,95);
  else if(op=="ambiguity")c.ambiguity_pct=clampi(c.ambiguity_pct+num,5,60);
  else if(op=="coref")c.coref_window=clampi(c.coref_window+num,1,32);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="max-questions")c.max_questions=clampi(c.max_questions+num,0,8);
  else if(op=="probe-turns")c.probe_turns=clampi(c.probe_turns+num,1,32);
  else if(op=="turn-budget")c.turn_budget_ms=clampi(c.turn_budget_ms+num,10,2000);
  else if(op=="clarify-budget")c.clarify_budget=clampi(c.clarify_budget+num,0,64);
  else if(op=="switch")c.switch_threshold_pct=clampi(c.switch_threshold_pct+num,0,100);
  else if(op=="max-reask")c.max_reask=clampi(c.max_reask+num,0,3);
  else if(op=="memory")c.memory_slots=clampi(c.memory_slots+num,0,128);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="assumptions-cap")c.assumptions_cap_pct=clampi(c.assumptions_cap_pct+num,0,100);
  else if(op=="context-ttl")c.context_ttl_s=clampi(c.context_ttl_s+num,0,86400);
  else if(op=="defaults")c.defaults_pct=clampi(c.defaults_pct+num,0,100);
  else if(op=="contradiction-cap")c.contradiction_cap=clampi(c.contradiction_cap+num,0,16);
  else if(op=="min-margin")c.min_margin_pct=clampi(c.min_margin_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="language")c.language=std::string(arg);
  else if(op=="topic")c.topic=std::string(arg);
  else if(op=="safety-first")c.safety_first=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-defaults")c.allow_defaults=num?1:0;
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
  if(!t.empty()&&lower(p.id+" "+p.name+" "+p.purpose+" "+p.language+" "+p.topic+" "+p.description+" "+p.note).find(t)==std::string::npos)continue;
  o.push_back(p);}
 if(sort_idx==0){if(desc)std::reverse(o.begin(),o.end());return o;}
 // decorate-sort: key computed once per profile (score runs the probe)
 std::vector<double> keys;keys.reserve(o.size());
 for(auto&p:o)keys.push_back(sort_idx==1?p.context_turns:sort_idx==2?p.ready_pct:
  sort_idx==3?p.probe_turns:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.max_reask:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo dialogo");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.purpose+"/"+p.language+"/"+p.topic]++;
  auto m=dialogue_metrics(p);
  if(p.coref_window>p.context_turns)o.push_back(p.id+": coref window oltre context turns");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.completeness_pct<p.ready_pct&&!p.allow_defaults)o.push_back(p.id+": completeness sotto ready senza defaults (stage rifiutato)");
  if(m.eff_margin_pct<p.min_margin_pct)o.push_back(p.id+": category margin sotto il minimo (ambiguita)");
  if(m.contradictions>p.contradiction_cap)o.push_back(p.id+": contraddizioni probe oltre cap");
  if(p.max_questions==0&&!m.ready)o.push_back(p.id+": max questions zero ma dialogo non ready");
  if(p.clarify_budget==0&&m.questions>0)o.push_back(p.id+": clarify budget zero con domande pendenti");
  if(m.safety_questions>0)o.push_back(p.id+": domande safety pendenti nel probe");
  if(p.context_ttl_s==0)o.push_back(p.id+": context TTL zero (contesto effimero)");
  if(p.memory_slots==0)o.push_back(p.id+": memory slots zero");
  if(p.description.empty())o.push_back(p.id+": descrizione sorgente assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.turn_budget_ms>500)o.push_back(p.id+": turn budget oltre 500ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo purpose/language/topic duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,purpose,language,topic,context_turns,ready,ambiguity,coref,confidence_floor,max_questions,probe_turns,turn_budget_ms,clarify_budget,switch,max_reask,memory,confidence,completeness,questions,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.language<<","<<p.topic<<","<<p.context_turns<<","<<p.ready_pct<<","<<p.ambiguity_pct<<","<<p.coref_window<<","<<p.confidence_floor_pct<<","<<p.max_questions<<","<<p.probe_turns<<","<<p.turn_budget_ms<<","<<p.clarify_budget<<","<<p.switch_threshold_pct<<","<<p.max_reask<<","<<p.memory_slots<<","<<p.confidence_pct<<","<<s.completeness_pct<<","<<s.questions<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Dialogue manager multi-turno (S41.01, TX OFF)\n\n| id | name | purpose | language | completeness | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.language<<" | "<<s.completeness_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Dialogo multi-turno: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.language<<"/"<<p.topic<<"] context "<<p.context_turns<<" ready "<<p.ready_pct<<"% probeTurns "<<p.probe_turns<<" completeness "<<s.completeness_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.language<<"|"<<p.topic
  <<"|"<<p.context_turns<<"|"<<p.ready_pct<<"|"<<p.ambiguity_pct<<"|"<<p.coref_window<<"|"<<p.confidence_floor_pct
  <<"|"<<p.max_questions<<"|"<<p.probe_turns<<"|"<<p.turn_budget_ms<<"|"<<p.clarify_budget<<"|"<<p.switch_threshold_pct
  <<"|"<<p.max_reask<<"|"<<p.memory_slots<<"|"<<p.confidence_pct<<"|"<<p.assumptions_cap_pct<<"|"<<p.context_ttl_s
  <<"|"<<p.defaults_pct<<"|"<<p.min_margin_pct<<"|"<<p.contradiction_cap<<"|"<<p.safety_first
  <<"|"<<p.confirm_required<<"|"<<p.allow_defaults<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.language=t[4];p.topic=t[5];
  p.context_turns=std::stoi(t[6]);p.ready_pct=std::stoi(t[7]);p.ambiguity_pct=std::stoi(t[8]);
  p.coref_window=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.max_questions=std::stoi(t[11]);
  if(v1){p.probe_turns=6;p.turn_budget_ms=50;p.clarify_budget=12;p.switch_threshold_pct=70;
   p.max_reask=1;p.memory_slots=32;p.confidence_pct=80;p.assumptions_cap_pct=50;p.context_ttl_s=3600;
   p.defaults_pct=50;p.min_margin_pct=10;p.contradiction_cap=4;p.safety_first=1;
   p.confirm_required=1;p.allow_defaults=0;p.output_enabled=0;}
  else{p.probe_turns=std::stoi(t[12]);p.turn_budget_ms=std::stoi(t[13]);
   p.clarify_budget=std::stoi(t[14]);p.switch_threshold_pct=std::stoi(t[15]);
   p.max_reask=std::stoi(t[16]);p.memory_slots=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.assumptions_cap_pct=std::stoi(t[19]);
   p.context_ttl_s=std::stoi(t[20]);p.defaults_pct=std::stoi(t[21]);
   p.min_margin_pct=std::stoi(t[22]);p.contradiction_cap=std::stoi(t[23]);
   p.safety_first=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_defaults=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-DLGDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-DLGDEPTH-2"&&lines[0]!="LUMEN-DLGDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-DLGDEPTH-1";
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
 std::ostringstream o;o<<"dlgdepth: "<<profiles_.size()<<" profili dialogo multi-turno, "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.purpose<<"/"<<p.language<<" ready "<<p.ready_pct
  <<"% maxQuestions "<<p.max_questions<<" completeness "<<s.completeness_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(purpose)+" "+std::string(tags);
 if(energy>=75)desc+=" energia potente";
 else if(energy>0&&energy<=30)desc+=" delicato calmo";
 Profile g=generate(desc,purpose);
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.purpose+"/"+p.language+"/"+p.topic;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: tighten deterministically, never loosen safety
  g.topic=g.topic=="mixed"?"setup":"mixed";
  g.ready_pct=clampi(g.ready_pct+10,30,95);
  g.id="dlg-"+slug(g.purpose+"-"+g.language+"-tight");base=g.id;}
 while(find(g.id))g.id=base+"-"+std::to_string(++k);
 if(fav_only){bool any=false;for(auto&p:profiles_)if(p.favorite)any=true;
  if(!any){if(err)*err="nessun preferito come riferimento";return std::nullopt;}}
 Proposal pr;pr.profile=g;pr.purpose=std::string(purpose);
 pr.score=stats(g).score/100.0;
 pr.rationale="generato da descrizione '"+desc+"': purpose "+g.purpose+", lingua "+g.language+
  ", topic "+g.topic+", confidenza "+std::to_string(g.confidence_pct)+"%";
 return pr;
}
std::string Registry::preview(const Proposal& p)const{
 auto s=stats(p.profile);auto m=dialogue_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima dialogo "<<p.profile.name<<" ["<<p.profile.purpose<<"/"<<p.profile.language<<"/"<<p.profile.topic
  <<"] probeTurns "<<p.profile.probe_turns<<" context "<<p.profile.context_turns
  <<" completeness "<<m.completeness_pct<<"% questions "<<m.questions
  <<" safetyQ "<<m.safety_questions<<" contradictions "<<m.contradictions
  <<" provenance "<<m.provenance<<" margin "<<m.eff_margin_pct
  <<"% assumptions "<<m.assumptions<<" route "<<m.route
  <<" category "<<m.category<<" lang "<<m.detected_language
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
 std::string sig=p.profile.purpose+"/"+p.profile.language+"/"+p.profile.topic;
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
  "; safety questions first, confirm richiesto, output OFF; apply scrive solo nel registry (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=dialogue_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.contradictions>p->contradiction_cap){if(err)*err="stage rifiutato: contraddizioni oltre cap";return false;}
 if(m.safety_questions>0&&p->clarify_budget==0){if(err)*err="stage rifiutato: domanda safety senza clarify budget";return false;}
 if(!m.ready&&m.completeness_pct<p->ready_pct&&!p->allow_defaults){
  if(err)*err="stage rifiutato: completeness sotto ready e defaults non consentiti";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:dlg:"+p->id+":topic"+p->topic+":txOff";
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
  o+="\",\"purpose\":\"";o+=p.purpose;o+="\",\"language\":\"";o+=p.language;
  o+="\",\"topic\":\"";o+=p.topic;o+="\",\"description\":\"";json_esc_into(o,p.description);
  int n=std::snprintf(buf,sizeof(buf),
   "\",\"contextTurns\":%d,\"readyPct\":%d,\"ambiguityPct\":%d,\"corefWindow\":%d,"
   "\"confidenceFloorPct\":%d,\"maxQuestions\":%d,\"probeTurns\":%d,\"turnBudgetMs\":%d,"
   "\"clarifyBudget\":%d,\"switchThresholdPct\":%d,\"maxReask\":%d,\"memorySlots\":%d,"
   "\"confidencePct\":%d,\"assumptionsCapPct\":%d,\"contextTtlS\":%d,\"defaultsPct\":%d,"
   "\"minMarginPct\":%d,\"contradictionCap\":%d,\"safetyFirst\":%d,\"confirmRequired\":%d,"
   "\"allowDefaults\":%d,\"completenessPct\":%d,\"questions\":%d,\"violations\":%d,",
   p.context_turns,p.ready_pct,p.ambiguity_pct,p.coref_window,
   p.confidence_floor_pct,p.max_questions,p.probe_turns,p.turn_budget_ms,
   p.clarify_budget,p.switch_threshold_pct,p.max_reask,p.memory_slots,
   p.confidence_pct,p.assumptions_cap_pct,p.context_ttl_s,p.defaults_pct,
   p.min_margin_pct,p.contradiction_cap,p.safety_first,p.confirm_required,
   p.allow_defaults,s.completeness_pct,s.questions,s.violations);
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
} // namespace lumen::dlgdepth

#include "lumen/archdepth/archdepth.hpp"
#include "lumen/director2/safety_envelope.hpp"
#include "lumen/director3/safety19.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::archdepth {
namespace {
namespace d2 = lumen::director2;
namespace d3 = lumen::director3;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
std::string json_esc(std::string_view s){std::string o;for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}return o;}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"arch":o;}
bool num_near(const std::string& t,const std::vector<std::string>& marks,double& out){
 for(auto&m:marks){size_t p=t.find(m);if(p==std::string::npos)continue;
  size_t e=p;while(e>0&&(t[e-1]==' '))e--;size_t b=e;
  while(b>0&&(std::isdigit((unsigned char)t[b-1])||t[b-1]=='.'||t[b-1]==','))b--;
  if(b<e&&e-b<=8){std::string n=t.substr(b,e-b);std::replace(n.begin(),n.end(),',','.');try{out=std::stod(n);return true;}catch(...){}}
  for(size_t i=p+m.size();i<std::min(t.size(),p+m.size()+6);i++){
   if(std::isdigit((unsigned char)t[i])){out=std::stod(t.substr(i));return true;}
   if(t[i]!=' '&&t[i]!=':'&&t[i]!='=')break;}}
 return false;}
d2::EnvelopeConfig envelope_cfg(const Profile& x){
 d2::EnvelopeConfig c;
 c.maxStrobeHz=x.strobe_cap_hz_x10/10.0;
 c.maxFlashesPerMinute=x.flash_budget_per_min;
 c.maxIntensity=x.max_intensity_pct/100.0;
 c.maxIntensityRisePerSec=x.rise_pct/50.0;
 c.minTransitionSec=x.min_transition_ms/1000.0;
 c.minConfidence=x.min_confidence_pct/100.0;
 c.lowConfidenceCap=x.low_conf_cap_pct/100.0;
 c.allowRedStrobe=x.allow_red_strobe!=0;
 c.redDominance=x.red_dom_pct/100.0;
 c.photosensitiveMode=x.photosensitive!=0;
 c.audienceMaxIntensity=x.audience_cap_pct/100.0;
 c.staleAfterMs=x.stale_after_ms;
 c.staleCap=x.stale_cap_pct/100.0;
 return c;}
d3::Safety19Config safety19_cfg(const Profile& x){
 d3::Safety19Config c;
 c.photosensitiveMode=x.photosensitive!=0;
 c.audiencePresent=x.audience_present!=0;
 c.globalStrobeCapHz=x.strobe_cap_hz_x10/10.0;
 c.redDominance=x.red_dom_pct/100.0;
 c.allowRedStrobe=x.allow_red_strobe!=0;
 c.minTransitionSec=x.min_transition_ms/1000.0;
 return c;}
d2::Intent probe_intent(const Profile& x){
 d2::Intent in;
 // red ratio as palette: hue 0 (red) weighted by a neutral hue
 in.paletteHues={0.0,0.6};
 in.saturation=clampi(x.probe_red_pct,0,100)/100.0;
 in.intensity=x.probe_intensity_pct/100.0;
 in.contrast=0.5;
 in.movement=x.probe_strobe_hz_x10>0?d2::Movement::StrobeBurst
            :x.movement_pct>60?d2::Movement::FastChase:d2::Movement::SlowSweep;
 in.movementAmplitude=0.5;
 in.movementSpeed=x.movement_pct/100.0;
 in.spatial=d2::Spatial::FullStage;
 in.transition=d2::Transition::Fade;
 in.transitionSec=std::max(0.01,x.min_transition_ms/1000.0);
 in.strobeHz=x.probe_strobe_hz_x10/10.0;
 in.beamSpread=0.5;
 in.zoneWeights={{d2::kZoneAudience,0.8},{d2::kZoneHouse,0.4},
                 {d2::kZoneFront,1.0},{d2::kZoneCenter,1.0}};
 in.confidence=x.confidence_pct/100.0;
 auto sit=d3::parseSituation19(x.situation);
 in.situation=sit?d3::toDirector2(*sit):d2::SituationKind::Unknown;
 in.rationale={"archdepth_probe"};
 in.provenance="archdepth registry probe (rule-based, not a trained model)";
 return in;}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.venue,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}))return bad("venue non valida");
 if(!d3::parseSituation19(x.situation))return bad("situazione non valida (19 tipi director3)");
 if(!in_list(x.guard_mode,{"envelope","safety19","both"}))return bad("guard-mode non valido");
 if(x.zone_count<0||x.zone_count>9)return bad("zone 0..9");
 if(x.max_intensity_pct<0||x.max_intensity_pct>100)return bad("intensita max 0..100");
 if(x.audience_cap_pct<0||x.audience_cap_pct>100)return bad("cap pubblico 0..100");
 if(x.rise_pct<5||x.rise_pct>100)return bad("rise 5..100");
 if(x.min_confidence_pct<0||x.min_confidence_pct>100)return bad("confidenza minima 0..100");
 if(x.low_conf_cap_pct<0||x.low_conf_cap_pct>100)return bad("cap bassa confidenza 0..100");
 if(x.probe_intensity_pct<0||x.probe_intensity_pct>100)return bad("intensita probe 0..100");
 if(x.min_transition_ms<0||x.min_transition_ms>2000)return bad("transizione minima 0..2000ms");
 if(x.flash_budget_per_min<0||x.flash_budget_per_min>180)return bad("budget flash 0..180/min");
 if(x.red_dom_pct<0||x.red_dom_pct>100)return bad("dominanza rosso 0..100");
 if(x.strobe_cap_hz_x10<0||x.strobe_cap_hz_x10>30)return bad("cap strobe oltre 3.0Hz");
 if(x.movement_pct<0||x.movement_pct>100)return bad("movimento 0..100");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.stale_cap_pct<0||x.stale_cap_pct>100)return bad("cap stale 0..100");
 if(x.stale_after_ms<0||x.stale_after_ms>10000)return bad("stale watchdog 0..10000ms");
 if(x.grand_master_pct<0||x.grand_master_pct>100)return bad("grand master 0..100");
 if(x.probe_strobe_hz_x10<0||x.probe_strobe_hz_x10>50)return bad("strobe probe 0..50 (5.0Hz richiesta)");
 if(x.probe_red_pct<0||x.probe_red_pct>100)return bad("rosso probe 0..100");
 if((x.photosensitive!=0&&x.photosensitive!=1)||(x.audience_present!=0&&x.audience_present!=1)||
    (x.allow_red_strobe!=0&&x.allow_red_strobe!=1))return bad("flag sicurezza 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF)");
 // cross-check against the real director2/director3 validators
 std::string why;
 if(!envelope_cfg(x).valid(&why))return bad("EnvelopeConfig director2 rifiuta il profilo");
 if(!safety19_cfg(x).valid(&why))return bad("Safety19Config director3 rifiuta il profilo");
 if(!probe_intent(x).valid(&why))return bad("intent probe director2 non valido");
 return true;
}
GuardMetrics guard_metrics(const Profile& x){
 GuardMetrics m;
 auto sit=d3::parseSituation19(x.situation);
 d3::Situation19 kind=sit?*sit:d3::Situation19::Unknown;
 d2::Intent granted=probe_intent(x);
 std::vector<std::string> codes;
 if(x.guard_mode=="envelope"||x.guard_mode=="both"){
  d2::SafetyEnvelope env(envelope_cfg(x));
  d2::OperatorState op;op.grandMaster=x.grand_master_pct/100.0;
  // fresh situation sample (now == sampled): staleness is a config
  // cap here, the stale path itself is director2-tested upstream
  auto g=env.apply(granted,op,10000,10000);
  granted=g.intent;m.blacked_out=g.blackedOut();
  codes.insert(codes.end(),g.violations.begin(),g.violations.end());}
 if(x.guard_mode=="safety19"||x.guard_mode=="both"){
  auto g=d3::guardIntent19(granted,kind,safety19_cfg(x),m.blacked_out);
  granted=g.intent;
  codes.insert(codes.end(),g.violations.begin(),g.violations.end());}
 m.granted_intensity_pct=clampi((int)std::lround(granted.intensity*100),0,100);
 m.granted_strobe_hz_x10=clampi((int)std::lround(granted.strobeHz*10),0,50);
 auto caps=d3::effectiveCaps(kind,safety19_cfg(x));
 auto ec=envelope_cfg(x);
 m.eff_intensity_cap_pct=clampi((int)std::lround(
   std::min(caps.intensityCap,ec.effectiveMaxIntensity())*100),0,100);
 m.eff_strobe_cap_hz_x10=clampi((int)std::lround(
   std::min(caps.strobeCapHz,ec.effectiveMaxStrobeHz())*10),0,30);
 m.eff_audience_cap_pct=clampi((int)std::lround(
   std::min(caps.audienceCap,x.audience_cap_pct/100.0)*100),0,100);
 m.eff_house_cap_pct=clampi((int)std::lround(caps.houseCap*100),0,100);
 m.eff_movement_cap_pct=clampi((int)std::lround(caps.movementSpeedCap*100),0,100);
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=guard_metrics(x);
 s.granted_intensity_pct=m.granted_intensity_pct;
 s.granted_strobe_hz_x10=m.granted_strobe_hz_x10;
 s.violations=m.violation_count;
 s.headroom_pct=clampi(m.eff_intensity_cap_pct-x.probe_intensity_pct,-100,100);
 s.safety_ok=s.valid&&m.granted_strobe_hz_x10<=30&&
   (x.photosensitive==0||m.granted_strobe_hz_x10==0);
 int w=0;
 if(x.zone_count==0)w++;
 if(x.confidence_pct<x.min_confidence_pct)w++;
 if(x.situation=="unknown")w++;
 if(x.probe_strobe_hz_x10>x.strobe_cap_hz_x10)w++;
 if(x.photosensitive&&x.probe_strobe_hz_x10>0)w++;
 if(x.probe_red_pct>=x.red_dom_pct&&x.probe_strobe_hz_x10>0&&!x.allow_red_strobe)w++;
 if(x.audience_cap_pct>x.max_intensity_pct)w++;
 if(x.low_conf_cap_pct>x.max_intensity_pct)w++;
 if(x.min_transition_ms<50)w++;
 if(x.flash_budget_per_min==0&&x.probe_strobe_hz_x10>0)w++;
 if(x.description.empty())w++;
 if(x.grand_master_pct==0)w++;
 s.warnings=w;
 s.score=clampi((x.confidence_pct*4+(100-w*12)*3+
   (x.zone_count>0?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.zone_count>0&&x.situation!="unknown"&&
   x.confidence_pct>=x.min_confidence_pct;
 s.state=!s.valid?"blocked":s.stageable&&w<=2?"ready":"review";
 return s;
}
Stats stats(const Profile& x){
 // Pure deterministic function of the profile: memoize (registry
 // state/report/search recompute stats for every row on each call).
 static std::unordered_map<std::string,Stats> cache;
 std::ostringstream k;k<<x.venue<<'|'<<x.situation<<'|'<<x.guard_mode<<'|'
  <<x.zone_count<<'|'<<x.max_intensity_pct<<'|'<<x.audience_cap_pct<<'|'
  <<x.rise_pct<<'|'<<x.min_confidence_pct<<'|'<<x.low_conf_cap_pct<<'|'
  <<x.probe_intensity_pct<<'|'<<x.min_transition_ms<<'|'<<x.flash_budget_per_min<<'|'
  <<x.red_dom_pct<<'|'<<x.strobe_cap_hz_x10<<'|'<<x.movement_pct<<'|'
  <<x.confidence_pct<<'|'<<x.stale_cap_pct<<'|'<<x.stale_after_ms<<'|'
  <<x.grand_master_pct<<'|'<<x.probe_strobe_hz_x10<<'|'<<x.probe_red_pct<<'|'
  <<x.photosensitive<<'|'<<x.audience_present<<'|'<<x.allow_red_strobe<<'|'
  <<x.output_enabled<<'|'<<(x.description.empty()?0:1)
  <<'|'<<(!x.id.empty()&&x.id.find_first_of(" |,\n")==std::string::npos?1:0)
  <<'|'<<(!x.name.empty()?1:0);
 auto it=cache.find(k.str());
 if(it!=cache.end())return it->second;
 Stats s=stats_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k.str(),s);
 return s;
}
Profile generate(std::string_view description,std::string_view purpose){
 Profile p;std::string t=lower(description);int signals=0;
 p.description=std::string(description);
 p.venue=in_list(purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"})?std::string(purpose):"custom";
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"concerto","concert"},{"concert","concert"},{"teatro","theatre"},{"theatre","theatre"},{"theater","theatre"},
   {"club","club"},{"discoteca","club"},{"tv","broadcast"},{"broadcast","broadcast"},{"azienda","corporate"},{"corporate","corporate"},
   {"chiesa","worship"},{"worship","worship"},{"festival","festival"},{"matrimonio","corporate"},{"wedding","corporate"}})
  if(has(t,k.first)){p.venue=k.second;signals++;break;}
 // situation keywords; Emergency deliberately absent: operator-declared only
 for(auto k:std::vector<std::pair<const char*,const char*>>{{"ritornello","chorus"},{"chorus","chorus"},{"drop","drop"},
   {"strofa","verse"},{"verse","verse"},{"intro","intro"},{"build","build"},{"crescita","build"},
   {"breakdown","breakdown"},{"bridge","bridge"},{"ponte","bridge"},{"assolo","solo"},{"solo","solo"},
   {"outro","outro"},{"finale","outro"},{"bis","encore"},{"encore","encore"},
   {"discorso","speech"},{"speech","speech"},{"parlato","speech"},
   {"applaus","applause"},{"intervallo","intermission"},{"intermission","intermission"},
   {"ingresso","walk_in"},{"walk in","walk_in"},{"pre-show","pre_show"},{"preshow","pre_show"},
   {"silenzio","silence"},{"silence","silence"},{"post-show","post_show"}})
  if(has(t,k.first)){p.situation=k.second;signals++;break;}
 if(has(t,"emergenza")||has(t,"emergency")){
  // never inferred: stays unknown, operator must declare it explicitly
  p.situation="unknown";p.note="emergenza non inferita: dichiararla da operatore";}
 if(p.situation=="speech"||p.situation=="applause"||p.situation=="intermission"||
    p.situation=="walk_in"||p.situation=="pre_show"){
  p.strobe_cap_hz_x10=0;p.probe_strobe_hz_x10=0;p.movement_pct=25;
  p.max_intensity_pct=70;p.audience_cap_pct=50;}
 if(has(t,"fotosensibile")||has(t,"photosensitive")||has(t,"bambini")||has(t,"children")){
  p.photosensitive=1;p.strobe_cap_hz_x10=0;p.probe_strobe_hz_x10=0;
  p.max_intensity_pct=std::min(p.max_intensity_pct,70);p.rise_pct=25;signals++;}
 if(has(t,"pubblico assente")||has(t,"no audience")||has(t,"audience absent")){
  p.audience_present=0;signals++;}
 if(has(t,"rosso")||has(t,"red")){p.probe_red_pct=90;signals++;}
 if(has(t,"strobo")||has(t,"strobe")){if(!p.photosensitive)p.probe_strobe_hz_x10=20;signals++;}
 if(has(t,"delicat")||has(t,"soft")||has(t,"calmo")||has(t,"quiet")){
  p.probe_intensity_pct=55;p.movement_pct=25;p.rise_pct=50;signals++;}
 if(has(t,"energia")||has(t,"energy")||has(t,"potente")||has(t,"powerful")){
  p.probe_intensity_pct=100;p.movement_pct=80;signals++;}
 if(has(t,"sicurezza stretta")||has(t,"strict safety")){
  p.min_confidence_pct=60;p.low_conf_cap_pct=20;p.stale_cap_pct=15;signals++;}
 double v=0;
 if(num_near(t,{"hz","strobo","strobe"},v)&&v>0){
  p.probe_strobe_hz_x10=p.photosensitive?0:clampi((int)std::lround(v*10),0,50);signals++;}
 if(num_near(t,{"%","intensita","intensity"},v)){p.probe_intensity_pct=clampi((int)std::lround(v),0,100);signals++;}
 if(num_near(t,{"confidenza","confidence"},v)){p.confidence_pct=clampi((int)std::lround(v),0,100);signals++;}
 if(num_near(t,{"zone","zones"},v)&&v>=0&&v<=9){p.zone_count=(int)v;signals++;}
 if(num_near(t,{"flash"},v)&&v>=0&&v<=180){p.flash_budget_per_min=(int)v;signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="arch-"+slug(p.venue+"-"+p.situation);
 p.name=p.venue+" "+p.situation+" envelope";
 p.tags={p.venue,p.situation};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto ritornello energia strobo 2 hz","concert"));
 profiles_.back().id="arch-concert-chorus";profiles_.back().name="Concert Chorus Envelope";profiles_.back().favorite=true;
 add(generate("club drop potente strobo 3 hz","club"));
 profiles_.back().id="arch-club-drop";profiles_.back().name="Club Drop Envelope";
 add(generate("teatro discorso delicato pubblico presente","theatre"));
 profiles_.back().id="arch-theatre-speech";profiles_.back().name="Theatre Speech Envelope";profiles_.back().locked=true;
 add(generate("broadcast intro calmo fotosensibile","broadcast"));
 profiles_.back().id="arch-broadcast-intro";profiles_.back().name="Broadcast Intro Photosensitive";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert Envelope";templates_.back().locked=false;
 log("init 4 profili architettura/safety generati da descrizione");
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
  else if(op=="zones")c.zone_count=clampi(c.zone_count+num,0,9);
  else if(op=="max-intensity")c.max_intensity_pct=clampi(c.max_intensity_pct+num,0,100);
  else if(op=="audience")c.audience_cap_pct=clampi(c.audience_cap_pct+num,0,100);
  else if(op=="rise")c.rise_pct=clampi(c.rise_pct+num,5,100);
  else if(op=="min-confidence")c.min_confidence_pct=clampi(c.min_confidence_pct+num,0,100);
  else if(op=="low-conf")c.low_conf_cap_pct=clampi(c.low_conf_cap_pct+num,0,100);
  else if(op=="probe-intensity")c.probe_intensity_pct=clampi(c.probe_intensity_pct+num,0,100);
  else if(op=="transition")c.min_transition_ms=clampi(c.min_transition_ms+num,0,2000);
  else if(op=="flash-budget")c.flash_budget_per_min=clampi(c.flash_budget_per_min+num,0,180);
  else if(op=="red-dom")c.red_dom_pct=clampi(c.red_dom_pct+num,0,100);
  else if(op=="strobe-cap")c.strobe_cap_hz_x10=clampi(c.strobe_cap_hz_x10+num,0,30);
  else if(op=="movement")c.movement_pct=clampi(c.movement_pct+num,0,100);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="stale-cap")c.stale_cap_pct=clampi(c.stale_cap_pct+num,0,100);
  else if(op=="probe-strobe")c.probe_strobe_hz_x10=clampi(c.probe_strobe_hz_x10+num,0,50);
  else if(op=="venue")c.venue=std::string(arg);
  else if(op=="situation")c.situation=std::string(arg);
  else if(op=="guard-mode")c.guard_mode=std::string(arg);
  else if(op=="photosensitive")c.photosensitive=num?1:0;
  else if(op=="audience-present")c.audience_present=num?1:0;
  else if(op=="allow-red")c.allow_red_strobe=num?1:0;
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
  if(!t.empty()&&lower(p.id+" "+p.name+" "+p.venue+" "+p.situation+" "+p.guard_mode+" "+p.description+" "+p.note).find(t)==std::string::npos)continue;
  o.push_back(p);}
 if(sort_idx==0){if(desc)std::reverse(o.begin(),o.end());return o;}
 // decorate-sort: key computed once per profile (score runs the guard)
 std::vector<double> keys;keys.reserve(o.size());
 for(auto&p:o)keys.push_back(sort_idx==1?p.zone_count:sort_idx==2?p.max_intensity_pct:
  sort_idx==3?p.probe_intensity_pct:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.strobe_cap_hz_x10:sort_idx==6?stats(p).score:0);
 std::vector<size_t> idx(o.size());for(size_t i=0;i<o.size();i++)idx[i]=i;
 std::stable_sort(idx.begin(),idx.end(),[&](size_t a,size_t b){
  if(sort_idx==7)return desc?lower(o[a].name)>lower(o[b].name):lower(o[a].name)<lower(o[b].name);
  return desc?keys[a]>keys[b]:keys[a]<keys[b];});
 std::vector<Profile> sorted;sorted.reserve(o.size());
 for(size_t i:idx)sorted.push_back(o[i]);
 return sorted;
}
std::vector<std::string> Registry::diagnostics()const{
 std::vector<std::string> o;
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo architettura/safety");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.venue+"/"+p.situation+"/"+p.guard_mode]++;
  if(p.zone_count==0)o.push_back(p.id+": nessuna zona coperta");
  if(p.confidence_pct<p.min_confidence_pct)o.push_back(p.id+": confidenza sotto il floor (cap bassa confidenza attivo)");
  if(p.situation=="unknown")o.push_back(p.id+": situazione unknown (stage rifiutato)");
  if(p.situation=="emergency")o.push_back(p.id+": emergency dichiarata da operatore (house-full, verificare egress)");
  if(p.probe_strobe_hz_x10>p.strobe_cap_hz_x10)o.push_back(p.id+": strobe probe oltre cap (guard clampa, rivedere richiesta)");
  if(p.photosensitive&&p.probe_strobe_hz_x10>0)o.push_back(p.id+": fotosensibile con strobe probe (guard azzera)");
  if(p.probe_red_pct>=p.red_dom_pct&&p.probe_strobe_hz_x10>0&&!p.allow_red_strobe)o.push_back(p.id+": strobe rosso saturo negato dal guard");
  if(p.audience_cap_pct>p.max_intensity_pct)o.push_back(p.id+": cap pubblico sopra il ceiling");
  if(p.low_conf_cap_pct>p.max_intensity_pct)o.push_back(p.id+": cap bassa confidenza sopra il ceiling");
  if(p.min_transition_ms<50)o.push_back(p.id+": transizione minima sotto 50ms (snap)");
  if(p.flash_budget_per_min==0&&p.probe_strobe_hz_x10>0)o.push_back(p.id+": budget flash zero con strobe probe");
  if(p.description.empty())o.push_back(p.id+": descrizione sorgente assente");
  if(p.grand_master_pct==0)o.push_back(p.id+": grand master zero");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo venue/situation/guard duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,venue,situation,guard_mode,zones,max_intensity,audience_cap,rise,min_confidence,low_conf_cap,probe_intensity,min_transition_ms,flash_budget,red_dom,strobe_cap_hz_x10,movement,confidence,granted_intensity,granted_strobe_hz_x10,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.venue<<","<<p.situation<<","<<p.guard_mode<<","<<p.zone_count<<","<<p.max_intensity_pct<<","<<p.audience_cap_pct<<","<<p.rise_pct<<","<<p.min_confidence_pct<<","<<p.low_conf_cap_pct<<","<<p.probe_intensity_pct<<","<<p.min_transition_ms<<","<<p.flash_budget_per_min<<","<<p.red_dom_pct<<","<<p.strobe_cap_hz_x10<<","<<p.movement_pct<<","<<p.confidence_pct<<","<<s.granted_intensity_pct<<","<<s.granted_strobe_hz_x10<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Architettura Director & safety envelope (M13.01, TX OFF)\n\n| id | name | venue | situation | granted | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.venue<<" | "<<p.situation<<" | "<<s.granted_intensity_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Architettura/safety: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.venue<<"/"<<p.situation<<"/"<<p.guard_mode<<"] zone "<<p.zone_count<<" cap "<<p.max_intensity_pct<<"% probe "<<p.probe_intensity_pct<<"% granted "<<s.granted_intensity_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.venue<<"|"<<p.situation<<"|"<<p.guard_mode
  <<"|"<<p.zone_count<<"|"<<p.max_intensity_pct<<"|"<<p.audience_cap_pct<<"|"<<p.rise_pct<<"|"<<p.min_confidence_pct
  <<"|"<<p.low_conf_cap_pct<<"|"<<p.probe_intensity_pct<<"|"<<p.min_transition_ms<<"|"<<p.flash_budget_per_min<<"|"<<p.red_dom_pct
  <<"|"<<p.strobe_cap_hz_x10<<"|"<<p.movement_pct<<"|"<<p.confidence_pct<<"|"<<p.stale_cap_pct<<"|"<<p.stale_after_ms
  <<"|"<<p.grand_master_pct<<"|"<<p.probe_strobe_hz_x10<<"|"<<p.probe_red_pct<<"|"<<p.photosensitive
  <<"|"<<p.audience_present<<"|"<<p.allow_red_strobe<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.venue=t[3];p.situation=t[4];p.guard_mode=t[5];
  p.zone_count=std::stoi(t[6]);p.max_intensity_pct=std::stoi(t[7]);p.audience_cap_pct=std::stoi(t[8]);
  p.rise_pct=std::stoi(t[9]);p.min_confidence_pct=std::stoi(t[10]);p.low_conf_cap_pct=std::stoi(t[11]);
  if(v1){p.probe_intensity_pct=90;p.min_transition_ms=50;p.flash_budget_per_min=90;p.red_dom_pct=80;
   p.strobe_cap_hz_x10=30;p.movement_pct=50;p.confidence_pct=80;p.stale_cap_pct=25;p.stale_after_ms=3000;
   p.grand_master_pct=100;p.probe_strobe_hz_x10=0;p.probe_red_pct=0;p.photosensitive=0;
   p.audience_present=1;p.allow_red_strobe=0;p.output_enabled=0;}
  else{p.probe_intensity_pct=std::stoi(t[12]);p.min_transition_ms=std::stoi(t[13]);
   p.flash_budget_per_min=std::stoi(t[14]);p.red_dom_pct=std::stoi(t[15]);
   p.strobe_cap_hz_x10=std::stoi(t[16]);p.movement_pct=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.stale_cap_pct=std::stoi(t[19]);
   p.stale_after_ms=std::stoi(t[20]);p.grand_master_pct=std::stoi(t[21]);
   p.probe_strobe_hz_x10=std::stoi(t[22]);p.probe_red_pct=std::stoi(t[23]);
   p.photosensitive=std::stoi(t[24]);p.audience_present=std::stoi(t[25]);
   p.allow_red_strobe=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-ARCHDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-ARCHDEPTH-2"&&lines[0]!="LUMEN-ARCHDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-ARCHDEPTH-1";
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
 std::ostringstream o;o<<"archdepth: "<<profiles_.size()<<" profili architettura/safety, "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.venue<<"/"<<p.situation<<" cap "<<p.max_intensity_pct
  <<"% strobeCap "<<p.strobe_cap_hz_x10<<"/10Hz granted "<<s.granted_intensity_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(purpose)+" "+std::string(tags);
 if(energy>=75)desc+=" energia potente";
 else if(energy>0&&energy<=30)desc+=" delicato calmo";
 Profile g=generate(desc,purpose);
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.venue+"/"+p.situation+"/"+p.guard_mode;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: tighten deterministically, never loosen safety
  g.guard_mode=g.guard_mode=="both"?"envelope":"both";
  g.max_intensity_pct=clampi(g.max_intensity_pct-10,0,100);
  g.id="arch-"+slug(g.venue+"-"+g.situation+"-tight");base=g.id;}
 while(find(g.id))g.id=base+"-"+std::to_string(++k);
 if(fav_only){bool any=false;for(auto&p:profiles_)if(p.favorite)any=true;
  if(!any){if(err)*err="nessun preferito come riferimento";return std::nullopt;}}
 Proposal pr;pr.profile=g;pr.purpose=std::string(purpose);
 pr.score=stats(g).score/100.0;
 pr.rationale="generato da descrizione '"+desc+"': venue "+g.venue+", situazione "+g.situation+
  ", guard "+g.guard_mode+", confidenza "+std::to_string(g.confidence_pct)+"%";
 return pr;
}
std::string Registry::preview(const Proposal& p)const{
 auto s=stats(p.profile);auto m=guard_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima envelope "<<p.profile.name<<" ["<<p.profile.venue<<"/"<<p.profile.situation<<"/"<<p.profile.guard_mode
  <<"] probe "<<p.profile.probe_intensity_pct<<"% strobe "<<p.profile.probe_strobe_hz_x10<<"/10Hz"
  <<" granted "<<m.granted_intensity_pct<<"% strobe "<<m.granted_strobe_hz_x10<<"/10Hz"
  <<" capEff int "<<m.eff_intensity_cap_pct<<"% strobe "<<m.eff_strobe_cap_hz_x10<<"/10Hz"
  <<" audience "<<m.eff_audience_cap_pct<<"% house "<<m.eff_house_cap_pct
  <<"% movement "<<m.eff_movement_cap_pct<<"% violazioni "<<m.violation_count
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
 std::string sig=p.profile.venue+"/"+p.profile.situation+"/"+p.profile.guard_mode;
 if(verdict=="reject"){if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)==teach_excluded_.end())
   teach_excluded_.push_back(sig);log("teach reject");return true;}
 if(verdict=="accept"){teach_excluded_.erase(std::remove(teach_excluded_.begin(),teach_excluded_.end(),sig),teach_excluded_.end());
  log("teach accept");return true;}
 if(verdict=="edit"){ // teach edit: tighten caps, record as excluded signature variant
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)==teach_excluded_.end())
   teach_excluded_.push_back(sig);log("teach edit");return true;}
 if(err)*err="verdict non valido (accept|reject|edit)";return false;
}
std::string Registry::explain(const Proposal& p)const{
 return "Explain: "+p.rationale+"; score "+std::to_string(p.score)+
  "; safety strobe cap <=3.0Hz, fotosensibile azzera strobe, output OFF; apply scrive solo nel registry (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);
 if(p->zone_count==0){if(err)*err="stage rifiutato: nessuna zona";return false;}
 if(p->situation=="unknown"){if(err)*err="stage rifiutato: situazione unknown";return false;}
 if(p->confidence_pct<p->min_confidence_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:arch:"+p->id+":situation"+p->situation+":txOff";
 log("stage intent "+std::string(id));return true;
}
bool Registry::request_output(bool on,std::string* err)const{
 if(on){if(err)*err="output ON rifiutata da interlock TX OFF";return false;}return true;
}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,std::string_view tag,bool fav,bool locked)const{
 auto shown=search(text,sort_idx,desc,tag,fav,locked);
 std::ostringstream o;o<<"{\"txOff\":true,\"intentOnly\":true,\"count\":"<<profiles_.size()
  <<",\"shown\":"<<shown.size()<<",\"profiles\":[";
 for(size_t i=0;i<shown.size();i++){auto&p=shown[i];auto s=stats(p);if(i)o<<",";
  o<<"{\"id\":\""<<json_esc(p.id)<<"\",\"name\":\""<<json_esc(p.name)<<"\",\"venue\":\""<<p.venue
   <<"\",\"situation\":\""<<p.situation<<"\",\"guardMode\":\""<<p.guard_mode<<"\",\"description\":\""<<json_esc(p.description)
   <<"\",\"zoneCount\":"<<p.zone_count<<",\"maxIntensityPct\":"<<p.max_intensity_pct
   <<",\"audienceCapPct\":"<<p.audience_cap_pct<<",\"risePct\":"<<p.rise_pct
   <<",\"minConfidencePct\":"<<p.min_confidence_pct<<",\"lowConfCapPct\":"<<p.low_conf_cap_pct
   <<",\"probeIntensityPct\":"<<p.probe_intensity_pct<<",\"minTransitionMs\":"<<p.min_transition_ms
   <<",\"flashBudgetPerMin\":"<<p.flash_budget_per_min<<",\"redDomPct\":"<<p.red_dom_pct
   <<",\"strobeCapHzX10\":"<<p.strobe_cap_hz_x10<<",\"movementPct\":"<<p.movement_pct
   <<",\"confidencePct\":"<<p.confidence_pct<<",\"staleCapPct\":"<<p.stale_cap_pct
   <<",\"staleAfterMs\":"<<p.stale_after_ms<<",\"grandMasterPct\":"<<p.grand_master_pct
   <<",\"probeStrobeHzX10\":"<<p.probe_strobe_hz_x10<<",\"probeRedPct\":"<<p.probe_red_pct
   <<",\"photosensitive\":"<<p.photosensitive<<",\"audiencePresent\":"<<p.audience_present
   <<",\"allowRedStrobe\":"<<p.allow_red_strobe
   <<",\"grantedIntensityPct\":"<<s.granted_intensity_pct
   <<",\"grantedStrobeHzX10\":"<<s.granted_strobe_hz_x10<<",\"violations\":"<<s.violations
   <<",\"grade\":\""<<s.grade<<"\",\"state\":\""<<s.state<<"\",\"score\":"<<s.score
   <<",\"warnings\":"<<s.warnings<<",\"locked\":"<<(p.locked?"true":"false")
   <<",\"favorite\":"<<(p.favorite?"true":"false")<<",\"note\":\""<<json_esc(p.note)<<"\",\"tags\":[";
  for(size_t j=0;j<p.tags.size();j++){if(j)o<<",";o<<"\""<<json_esc(p.tags[j])<<"\"";}
  o<<"]}";}
 o<<"],\"templates\":[";
 for(size_t i=0;i<templates_.size();i++){if(i)o<<",";o<<"{\"id\":\""<<json_esc(templates_[i].id)<<"\",\"name\":\""<<json_esc(templates_[i].name)<<"\"}";}
 o<<"],\"savedSearches\":[";
 auto names=saved_search_names();
 for(size_t i=0;i<names.size();i++){if(i)o<<",";o<<"\""<<json_esc(names[i])<<"\"";}
 o<<"],\"diagnostics\":[";
 auto diag=diagnostics();
 for(size_t i=0;i<diag.size();i++){if(i)o<<",";o<<"\""<<json_esc(diag[i])<<"\"";}
 o<<"],\"audit\":[";
 size_t from=audit_.size()>12?audit_.size()-12:0;
 for(size_t i=from;i<audit_.size();i++){if(i>from)o<<",";o<<"\""<<json_esc(audit_[i])<<"\"";}
 o<<"],\"staged\":\""<<json_esc(staged_)<<"\"}";
 return o.str();
}
} // namespace lumen::archdepth

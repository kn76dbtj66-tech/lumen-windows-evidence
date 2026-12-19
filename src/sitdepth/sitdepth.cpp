#include "lumen/sitdepth/sitdepth.hpp"
#include "lumen/situation/situation.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::sitdepth {
namespace {
bool has(std::string_view h,std::string_view n){
 if(n.empty())return true;
 if(n.size()>h.size())return false;
 for(size_t i=0;i+n.size()<=h.size();i++){bool ok=true;
  for(size_t k=0;k<n.size();k++)
   if(std::tolower((unsigned char)h[i+k])!=std::tolower((unsigned char)n[k])){ok=false;break;}
  if(ok)return true;}
 return false;}
std::string esc(std::string_view s){std::string o;char b[4];for(unsigned char c:s){
 if(std::isalnum(c)||c=='-'||c=='_'||c=='.')o+=char(c);
 else{std::snprintf(b,sizeof b,"%%%02X",c);o+=b;}}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){
 if(s[i]=='%'&&i+2<s.size()){o+=char(std::stoi(std::string(s.substr(i+1,2)),nullptr,16));i+=2;}
 else o+=s[i];}return o;}
std::vector<std::string> split(std::string_view s,char d){std::vector<std::string>o;size_t a=0;
 while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));
 if(p==std::string_view::npos)break;
 a=p+1;}return o;}
void jappend(std::string&o,std::string_view s){o+='"';
 for(char c:s){if(c=='"'||c=='\\'){o+='\\';o+=c;}
  else if(c=='\n')o+="\\n";else o+=c;}o+='"';}
std::string join_csv(const std::vector<std::string>&v){std::string o;
 for(size_t i=0;i<v.size();i++){if(i)o+=",";o+=v[i];}return o;}
bool fail(std::string*e,const char*m){if(e)*e=m;return false;}
bool in_list(std::string_view k,std::initializer_list<const char*> l){
 for(auto*s:l){if(k==s)return true;}return false;}
bool kind_ok(std::string_view k){return in_list(k,{"concert","theatre","club",
 "broadcast","corporate","worship","festival","custom"});}
bool phase_ok(std::string_view k){return in_list(k,{"setup","doors","pre-show",
 "performance","intermission","encore","teardown","rehearsal"});}
bool section_ok(std::string_view k){return in_list(k,{"intro","verse","chorus",
 "bridge","breakdown","drop","outro","unknown"});}
bool venue_ok(std::string_view k){return k.empty()||in_list(k,{"theater",
 "theatre","club","nightclub","concert-hall","hall","festival","festival-site",
 "studio","ballroom","gallery","church","warehouse","arena","outdoor",
 "outdoors","indoor","indoors"});}
bool audience_ok(std::string_view k){return k.empty()||in_list(k,{"general",
 "general-audience","family","families","children","kids","adults","seated",
 "standing","intimate","small","small-crowd","large","large-crowd","vip"});}
bool mood_ok(std::string_view k){return k.empty()||in_list(k,{"energetic",
 "high-energy","calm","relaxed","dramatic","celebratory","intimate","tense",
 "playful","solemn","cinematic","warm","dreamy"});}
bool constraint_ok(std::string_view k){return in_list(k,{"no-strobe","no-flash",
 "no-haze","no-smoke","no-fog","low-noise","quiet","low-power","limited-rig",
 "no-blackout","low-brightness","no-flicker"});}
bool has_constraint(const std::vector<std::string>&canon,const char*c){
 // canon = situation::understand() canonical constraints
 // (aliases resolved there: no-flash -> no-strobe, quiet -> low-noise).
 return std::find(canon.begin(),canon.end(),c)!=canon.end();}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.kind)<<' '<<esc(x.phase)
  <<' '<<esc(x.venue)<<' '<<esc(x.audience)<<' '<<esc(x.mood)<<' '<<esc(x.section)
  <<' '<<x.fixtures<<' '<<x.universes<<' '<<x.executors<<' '<<x.energy
  <<' '<<x.cap_pct<<' '<<x.strobe_x10<<' '<<x.bpm<<' '<<x.audience_size
  <<' '<<x.age_s<<' '<<x.ttl_s<<' '<<x.confidence<<' '<<x.min_confidence
  <<' '<<x.output_enabled<<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(join_csv(x.constraints))<<' '<<esc(join_csv(x.tags))
  <<' '<<esc(x.note);return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:26u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.kind=unesc(t[i++]);
 x.phase=unesc(t[i++]);
 if(v1){x.fixtures=std::stoi(t[i++]);x.universes=std::stoi(t[i++]);
  x.executors=std::stoi(t[i++]);x.energy=std::stoi(t[i++]);return true;}
 x.venue=unesc(t[i++]);x.audience=unesc(t[i++]);x.mood=unesc(t[i++]);
 x.section=unesc(t[i++]);x.fixtures=std::stoi(t[i++]);
 x.universes=std::stoi(t[i++]);x.executors=std::stoi(t[i++]);
 x.energy=std::stoi(t[i++]);x.cap_pct=std::stoi(t[i++]);
 x.strobe_x10=std::stoi(t[i++]);x.bpm=std::stoi(t[i++]);
 x.audience_size=std::stoi(t[i++]);x.age_s=std::stoi(t[i++]);
 x.ttl_s=std::stoi(t[i++]);x.confidence=std::stoi(t[i++]);
 x.min_confidence=std::stoi(t[i++]);x.output_enabled=std::stoi(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto cs=unesc(t[i++]);
 x.constraints=cs.empty()?std::vector<std::string>{}:split(cs,',');
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.kind+"|"+x.phase
 +"|"+x.venue+"|"+std::to_string(x.fixtures)+"|"+std::to_string(x.energy);}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 std::string key;key.reserve(160);
 auto ks=[&](std::string_view v){key.append(v);key+='|';};
 auto ki=[&](int v){char nb[16];int n=std::snprintf(nb,sizeof nb,"%d|",v);
  key.append(nb,n);};
 ks(x.kind);ks(x.phase);ks(x.venue);ks(x.audience);ks(x.mood);ks(x.section);
 for(auto&c:x.constraints)ks(c);
 ki(x.fixtures);ki(x.universes);ki(x.executors);ki(x.energy);ki(x.cap_pct);
 ki(x.strobe_x10);ki(x.bpm);ki(x.audience_size);ki(x.age_s);ki(x.ttl_s);
 ki(x.confidence);ki(x.min_confidence);
 auto hit=cache.find(key);if(hit!=cache.end())return hit->second;
 Stats s;
 // Real lumen::situation extraction: declared slot tags in,
 // canonical Situation + completeness + clarifying questions out.
 std::vector<std::string> kw;
 if(!x.venue.empty())kw.push_back(x.venue);
 kw.push_back(x.phase);
 if(!x.audience.empty())kw.push_back(x.audience);
 if(!x.mood.empty())kw.push_back(x.mood);
 for(auto&c:x.constraints)kw.push_back(c);
 auto sit=situation::understand(kw);
 auto comp=situation::completeness(sit);
 auto qs=situation::clarifying_questions(sit);
 s.filled=(int)comp.filled_slots;
 s.completeness_pct=int(std::lround(comp.score*100));
 s.questions=(int)qs.size();
 for(size_t i=0;i<comp.missing_slots.size();i++){
  if(i)s.missing+=",";
  s.missing+=situation::slot_name(comp.missing_slots[i]);}
 s.complete=comp.missing_slots.empty();
 s.stale=x.age_s>x.ttl_s;
 // Confidence decay: declared confidence discounted by fact age/ttl.
 s.confidence_eff=int(std::lround(
  x.confidence*double(x.ttl_s)/double(x.ttl_s+x.age_s)));
 int contra=0;
 if(has_constraint(sit.constraints,"no-strobe")&&x.strobe_x10>0)contra++;
 if(has_constraint(sit.constraints,"no-flicker")&&x.strobe_x10>0)contra++;
 if(has_constraint(sit.constraints,"low-brightness")&&x.cap_pct>60)contra++;
 if(has_constraint(sit.constraints,"low-noise")&&x.energy>80)contra++;
 if(has_constraint(sit.constraints,"limited-rig")&&x.fixtures>256)contra++;
 if(has_constraint(sit.constraints,"low-power")&&x.universes>16)contra++;
 if((sit.audience=="children")&&x.strobe_x10>10)contra++;
 if(has_constraint(sit.constraints,"no-blackout")&&x.phase=="teardown")contra++;
 s.contradictions=contra;s.contradictory=contra>0;
 s.state=s.contradictory?"contradiction":(s.stale?"stale":
         (s.complete?"ready":"incomplete"));
 s.code=s.contradictory?"constraint-contradiction":(s.stale?"stale-facts":
        (s.complete?"ready":"missing-slots"));
 s.warnings=0;
 if(x.bpm==0)s.warnings++;
 if(x.executors==0&&(x.phase=="performance"||x.phase=="encore"))s.warnings++;
 if(x.audience_size==0)s.warnings++;
 if(x.ttl_s<60)s.warnings++;
 s.valid=s.complete&&!s.stale&&!s.contradictory
         &&s.confidence_eff>=x.min_confidence;
 double sc=100;
 sc-=(5-s.filled)*12;
 if(s.stale)sc-=25;
 sc-=std::min(40,contra*15);
 if(s.confidence_eff<x.min_confidence)sc-=15;
 sc-=std::max(0,x.min_confidence-s.confidence_eff)*0.3;
 if(x.cap_pct>90)sc-=8;
 if(x.strobe_x10>20)sc-=8;
 sc-=std::min(12,s.warnings*3);
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,s);return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!kind_ok(x.kind))return fail(e,"kind sconosciuta (concert/theatre/club/broadcast/corporate/worship/festival/custom)");
 if(!phase_ok(x.phase))return fail(e,"phase sconosciuta (setup/doors/pre-show/performance/intermission/encore/teardown/rehearsal)");
 if(!venue_ok(x.venue))return fail(e,"venue non e un alias situation noto (o vuoto=missing)");
 if(!audience_ok(x.audience))return fail(e,"audience non e un alias situation noto (o vuoto=missing)");
 if(!mood_ok(x.mood))return fail(e,"mood non e un alias situation noto (o vuoto=missing)");
 if(!section_ok(x.section))return fail(e,"section sconosciuta (intro/verse/chorus/bridge/breakdown/drop/outro/unknown)");
 if(x.fixtures<1||x.fixtures>512)return fail(e,"fixtures fuori range 1..512");
 if(x.universes<1||x.universes>64)return fail(e,"universes fuori range 1..64");
 if(x.executors<0||x.executors>256)return fail(e,"executors fuori range 0..256");
 if(x.energy<0||x.energy>100)return fail(e,"energy fuori range 0..100");
 if(x.cap_pct<0||x.cap_pct>100)return fail(e,"cap safety fuori range 0..100");
 if(x.strobe_x10<0||x.strobe_x10>30)return fail(e,"strobe fuori range 0..3.0Hz");
 if(x.bpm<0||x.bpm>300)return fail(e,"bpm fuori range 0..300");
 if(x.audience_size<0||x.audience_size>200000)return fail(e,"audience size fuori range 0..200000");
 if(x.age_s<0||x.age_s>86400)return fail(e,"fact age fuori range 0..86400s");
 if(x.ttl_s<10||x.ttl_s>86400)return fail(e,"fact ttl fuori range 10..86400s");
 if(x.confidence<0||x.confidence>100)return fail(e,"confidence fuori range 0..100");
 if(x.min_confidence<0||x.min_confidence>100)return fail(e,"min confidence fuori range 0..100");
 if(x.output_enabled!=0)return fail(e,"output_enabled deve restare 0 (TX OFF interlock)");
 if(x.constraints.size()>8)return fail(e,"troppi constraint (max 8)");
 for(auto&c:x.constraints)if(!constraint_ok(c))
  return fail(e,"constraint non e un alias situation noto");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="sit-concert-peak";a.name="Concerto peak chorus";
 a.kind="concert";a.phase="performance";a.venue="arena";
 a.audience="standing";a.mood="energetic";a.section="chorus";
 a.fixtures=96;a.universes=8;a.executors=24;a.energy=92;a.cap_pct=85;
 a.strobe_x10=15;a.bpm=128;a.audience_size=8000;a.age_s=20;a.ttl_s=300;
 a.confidence=95;a.constraints={"no-haze"};
 a.favorite=true;a.tags={"concert","peak"};
 a.note="seed etichettato demo, fatti dichiarati model only";
 Profile b;b.id="sit-theatre-doors";b.name="Teatro doors";
 b.kind="theatre";b.phase="doors";b.venue="theatre";b.audience="seated";
 b.mood="calm";b.section="intro";b.fixtures=64;b.universes=6;
 b.executors=8;b.energy=25;b.cap_pct=60;b.strobe_x10=0;b.bpm=0;
 b.audience_size=900;b.age_s=60;b.ttl_s=600;b.confidence=90;
 b.constraints={"no-strobe","low-brightness"};
 b.tags={"theatre","doors"};
 Profile c;c.id="sit-club-stale";c.name="Club stale incompleto";
 c.kind="club";c.phase="performance";c.venue="club";c.audience="standing";
 c.mood="";c.section="drop";c.fixtures=48;c.universes=4;c.executors=16;
 c.energy=95;c.cap_pct=90;c.strobe_x10=25;c.bpm=132;c.audience_size=1200;
 c.age_s=900;c.ttl_s=300;c.confidence=70;
 c.constraints={"low-noise"};c.tags={"club","stale"};
 profiles_={a,b,c};
 Profile t=a;t.id="tpl-concert";t.name="Concert situation";templates_.push_back(t);
 t=b;t.id="tpl-theatre";t.name="Theatre situation";templates_.push_back(t);
 t=c;t.id="tpl-club";t.name="Club situation";templates_.push_back(t);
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
  auto delta=[&](int&field,int lo,int hi){int v=std::clamp(field+num,lo,hi);
      ok=v!=field;field=v;};
  if(op=="delete")ok=remove(id);
  else if(op=="favorite")q->favorite=true;
  else if(op=="unfavorite")q->favorite=false;
  else if(op=="lock")q->locked=true;
  else if(op=="unlock")q->locked=false;
  else if(op=="add-tag"){if(std::find(q->tags.begin(),q->tags.end(),arg)==q->tags.end()
      &&q->tags.size()<16)q->tags.emplace_back(arg);else ok=false;}
  else if(op=="remove-tag"){auto it=std::find(q->tags.begin(),q->tags.end(),arg);
      if(it!=q->tags.end())q->tags.erase(it);else ok=false;}
  else if(op=="add-constraint"){ok=constraint_ok(arg)
      &&std::find(q->constraints.begin(),q->constraints.end(),arg)==q->constraints.end()
      &&q->constraints.size()<8;
      if(ok)q->constraints.emplace_back(arg);}
  else if(op=="remove-constraint"){
      auto it=std::find(q->constraints.begin(),q->constraints.end(),arg);
      if(it!=q->constraints.end())q->constraints.erase(it);else ok=false;}
  else if(op=="prefix-name")q->name=std::string(arg)+q->name;
  else if(op=="fixtures")delta(q->fixtures,1,512);
  else if(op=="universes")delta(q->universes,1,64);
  else if(op=="executors")delta(q->executors,0,256);
  else if(op=="energy")delta(q->energy,0,100);
  else if(op=="cap")delta(q->cap_pct,0,100);
  else if(op=="strobe")delta(q->strobe_x10,0,30);
  else if(op=="bpm")delta(q->bpm,0,300);
  else if(op=="age")delta(q->age_s,0,86400);
  else if(op=="ttl")delta(q->ttl_s,10,86400);
  else if(op=="confidence")delta(q->confidence,0,100);
  else if(op=="minconfidence")delta(q->min_confidence,0,100);
  else if(op=="kind"){ok=kind_ok(arg)&&q->kind!=arg;
      if(ok)q->kind=std::string(arg);}
  else if(op=="phase"){ok=phase_ok(arg)&&q->phase!=arg;
      if(ok)q->phase=std::string(arg);}
  else if(op=="venue"){ok=venue_ok(arg)&&q->venue!=arg;
      if(ok)q->venue=std::string(arg);}
  else if(op=="audience"){ok=audience_ok(arg)&&q->audience!=arg;
      if(ok)q->audience=std::string(arg);}
  else if(op=="mood"){ok=mood_ok(arg)&&q->mood!=arg;
      if(ok)q->mood=std::string(arg);}
  else if(op=="section"){ok=section_ok(arg)&&q->section!=arg;
      if(ok)q->section=std::string(arg);}
  else ok=false;
  if(ok)r.changed++;}
 log("batch "+std::string(op));return r;}
std::vector<Profile> Registry::search(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{std::vector<Profile>o;
 std::string needle(text);
 for(auto&x:profiles_){if(fav&&!x.favorite)continue;
  if(locked&&!x.locked)continue;
  if(!tag.empty()&&std::find(x.tags.begin(),x.tags.end(),tag)==x.tags.end())continue;
  if(!needle.empty()&&!has(x.id,needle)&&!has(x.name,needle)
     &&!has(x.kind,needle)&&!has(x.phase,needle)&&!has(x.venue,needle)
     &&!has(x.audience,needle)&&!has(x.mood,needle)&&!has(x.section,needle)
     &&!has(join_csv(x.constraints),needle)&&!has(join_csv(x.tags),needle)
     &&!has(x.note,needle))continue;
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].fixtures;break;case 2:k=st.filled;break;
    case 3:k=st.score;break;case 4:k=o[i].energy;break;
    case 5:k=o[i].age_s;break;default:k=0;}
   keys.emplace_back(k,i);}
  std::sort(keys.begin(),keys.end(),[&](auto&a,auto&b){
   return desc?a.first>b.first:a.first<b.first;});
  std::vector<Profile> sorted;sorted.reserve(o.size());
  for(auto&k:keys)sorted.push_back(o[k.second]);
  o=std::move(sorted);}
 else if(desc)std::reverse(o.begin(),o.end());
 return o;}
std::vector<std::string> Registry::diagnostics()const{std::vector<std::string>o;
 std::set<size_t> names;std::set<size_t> combos;
 auto hstr=[](std::string_view a,std::string_view b,std::string_view c){
  size_t h=1469598103934665603ull;
  for(auto v:{a,b,c}){for(unsigned char ch:v){
   h^=size_t(std::tolower(ch));h*=1099511628211ull;}h^=0xff;h*=1099511628211ull;}
  return h;};
 for(auto&x:profiles_){auto s=stats(x);
  if(!s.complete)o.push_back(x.id+": slot mancanti ("+s.missing
   +"), "+std::to_string(s.questions)+" domande chiarificatrici");
  if(s.stale)o.push_back(x.id+": fatti stale (age "+std::to_string(x.age_s)
   +"s > ttl "+std::to_string(x.ttl_s)+"s, scaduti)");
  if(s.contradictory)o.push_back(x.id+": "
   +std::to_string(s.contradictions)+" contraddizioni constraint/safety");
  if(s.confidence_eff<x.min_confidence)o.push_back(x.id
   +": confidence effettiva sotto floor");
  if(x.bpm==0)o.push_back(x.id+": bpm sconosciuto");
  if(x.executors==0&&(x.phase=="performance"||x.phase=="encore"))
   o.push_back(x.id+": nessun executor dichiarato in performance");
  if(x.ttl_s<60)o.push_back(x.id+": ttl fatti <60s");
  if(x.cap_pct>90)o.push_back(x.id+": cap safety >90%");
  if(x.strobe_x10>20)o.push_back(x.id+": strobe cap >2.0Hz");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(hstr(x.name,"","")).second)o.push_back(x.id+": nome duplicato");
  if(!combos.insert(hstr(x.kind,x.phase,x.venue)).second)
   o.push_back(x.id+": combo kind/phase/venue duplicata nel registry");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,kind,phase,venue,audience,mood,section,fixtures,universes,executors,energy,cap_pct,strobe_x10,state,missing,filled,completeness_pct,confidence_eff,stale,contradictions,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | kind | phase | state | grade |\n|---|---|---|---|---|---|\n";
 else o<<"SITUATION REPORT (registry, intent only, declared facts "
         "model only, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[1536];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%s,%s,%s,%s,%s,%d,%d,%d,%d,%d,%d,%s,%s,%d,%d,%d,%d,%d,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.kind.c_str(),x.phase.c_str(),
   x.venue.c_str(),x.audience.c_str(),x.mood.c_str(),x.section.c_str(),
   x.fixtures,x.universes,x.executors,x.energy,x.cap_pct,x.strobe_x10,
   s.state.c_str(),s.missing.c_str(),s.filled,s.completeness_pct,
   s.confidence_eff,s.stale?1:0,s.contradictions,s.score,s.grade.c_str(),
   x.locked?1:0,x.favorite?1:0,join_csv(x.tags).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %s | %s | %s |\n",
   x.id.c_str(),x.name.c_str(),x.kind.c_str(),x.phase.c_str(),
   s.state.c_str(),s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s kind=%s phase=%s venue=%s audience=%s mood=%s section=%s fixtures=%d universes=%d executors=%d energy=%d cap=%d strobeX10=%d state=%s filled=%d/5 completeness=%d%% confidenceEff=%d stale=%d contradictions=%d score=%d%s%s%s\n",
   x.id.c_str(),x.name.c_str(),x.kind.c_str(),x.phase.c_str(),
   x.venue.c_str(),x.audience.c_str(),x.mood.c_str(),x.section.c_str(),
   x.fixtures,x.universes,x.executors,x.energy,x.cap_pct,x.strobe_x10,
   s.state.c_str(),s.filled,s.completeness_pct,s.confidence_eff,
   s.stale?1:0,s.contradictions,s.score,s.grade.c_str(),
   x.locked?" locked":"",s.stale?" STALE":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-SIT-2\n";
 o<<"safety txOff=1 intentOnly=1 modelOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-SIT-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-SIT-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-SIT-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-SIT-2"))
  return fail(e,"header codec non riconosciuto");
 i++;Registry tmp;tmp.profiles_.clear();tmp.templates_.clear();tmp.saved_.clear();
 for(;i<lines.size();i++){auto&t=lines[i];
  if(t.empty()||t=="end")continue;
  auto tok=split(t,' ');
  if(tok[0]=="safety")continue;
  if(tok[0]=="profile"||tok[0]=="template"){Profile x;
   if(!parse_line(tok,x,v1)||!validate(x,e))return fail(e,"riga profilo non valida");
   (tok[0]=="profile"?tmp.profiles_:tmp.templates_).push_back(x);}
  else if(tok[0]=="saved"&&tok.size()>=3)tmp.saved_.emplace_back(unesc(tok[1]),unesc(tok[2]));
  else if(tok[0]=="teach-excluded"&&tok.size()>=2)tmp.teach_excluded_.push_back(unesc(tok[1]));
  else return fail(e,"riga codec sconosciuta");}
 std::set<std::string> ids;for(auto&x:tmp.profiles_)if(!ids.insert(x.id).second)
  return fail(e,"id duplicati nel codec");
 profiles_=tmp.profiles_;templates_=tmp.templates_;saved_=tmp.saved_;
 teach_excluded_=tmp.teach_excluded_;staged_.clear();log("decode");return true;}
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
  <<" modelOnly=1 txOff=1";
 for(auto&x:profiles_){auto s=stats(x);
  o<<"\n"<<x.id<<" kind "<<x.kind<<" phase "<<x.phase
   <<" state "<<s.state<<" filled "<<s.filled<<"/5"
   <<" completeness "<<s.completeness_pct<<"%"
   <<" confidenceEff "<<s.confidence_eff
   <<" grade "<<s.grade<<(s.stale?" stale":"")
   <<(s.complete?"":" missing="+s.missing);}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*phase,*venue,*audience,*mood,*section;
  int fixtures,universes,executors,cap,strobe;const char*constraint;};
 static const Base bases[]={
  {"concert","performance","arena","standing","energetic","chorus",96,8,24,85,15,"no-haze"},
  {"theatre","performance","theatre","seated","dramatic","verse",64,6,12,70,0,"no-strobe"},
  {"club","performance","club","standing","energetic","drop",48,4,16,90,25,"no-haze"},
  {"broadcast","performance","studio","general","cinematic","chorus",72,6,20,75,5,"no-haze"},
  {"corporate","doors","ballroom","general","warm","intro",32,3,8,60,0,"low-brightness"},
  {"worship","performance","church","seated","solemn","verse",40,4,10,65,0,"no-strobe"},
  {"festival","performance","festival","large-crowd","celebratory","chorus",160,12,32,90,20,"low-power"},
  {"custom","performance","indoor","general","warm","verse",48,4,12,80,10,"no-haze"}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" situation";x.kind=bs->name;
  x.phase=bs->phase;x.venue=bs->venue;x.audience=bs->audience;
  x.mood=bs->mood;x.section=bs->section;
  x.fixtures=std::clamp(bs->fixtures+variant*4,1,512);
  x.universes=bs->universes;x.executors=bs->executors;
  x.energy=std::clamp(energy,0,100);x.cap_pct=bs->cap;
  x.strobe_x10=bs->strobe;x.bpm=120;x.audience_size=1000;
  x.age_s=10+variant*5;x.ttl_s=300;x.confidence=92;
  if(bs->constraint[0]&&constraint_ok(bs->constraint))
   x.constraints={bs->constraint};
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, fatti dichiarati da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&t:x.tags)if(std::find(q.tags.begin(),q.tags.end(),t)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(!s.complete)score-=40;
  if(s.contradictory)score-=30;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "slot completi per scopo + tag preferiti + fit completezza/confidence"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.stale?" stale":"")
  <<" kind "<<p.profile.kind<<" phase "<<p.profile.phase
  <<" state "<<s.state<<" filled "<<s.filled<<"/5"
  <<" completeness "<<s.completeness_pct<<"%"
  <<" confidenceEff "<<s.confidence_eff
  <<" contradictions "<<s.contradictions
  <<" grade "<<s.grade<<" score "<<p.score
  <<" modelOnly=1 txOff=1";return o.str();}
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
  <<" envelope=slot situation venue/phase/audience/constraints/mood, "
    "fatti dichiarati con age/ttl/confidence (stale scadono), "
    "constraint safety verificati, intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(s.contradictory)return fail(e,"contraddizioni constraint/safety: intent rifiutato");
 if(s.stale)return fail(e,"fatti stale/scaduti: intent rifiutato");
 if(!s.complete)return fail(e,"slot situation mancanti: intent rifiutato");
 if(s.confidence_eff<q->min_confidence)
  return fail(e,"confidence effettiva sotto floor: intent rifiutato");
 staged_=std::string(id);log("stage-intent");return true;}
bool Registry::request_output(bool on,std::string*e)const{
 if(on)return fail(e,"output bloccato: demo mode, TX OFF (interlock)");
 return true;}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{
 auto rows=search(text,sort_idx,desc,tag,fav,locked);
 std::string o;o.reserve(256+rows.size()*640);
 char buf[512];
 o+="{\"txOff\":true,\"modelOnly\":true,\"count\":";
 o+=std::to_string(profiles_.size());
 o+=",\"shown\":";o+=std::to_string(rows.size());
 o+=",\"staged\":";jappend(o,staged_);o+=",\"profiles\":[";
 for(size_t i=0;i<rows.size();i++){auto&x=rows[i];auto s=stats(x);
  if(i)o+=',';
  o+="{\"id\":";jappend(o,x.id);
  o+=",\"name\":";jappend(o,x.name);
  o+=",\"kind\":";jappend(o,x.kind);
  o+=",\"phase\":";jappend(o,x.phase);
  o+=",\"venue\":";jappend(o,x.venue);
  o+=",\"audience\":";jappend(o,x.audience);
  o+=",\"mood\":";jappend(o,x.mood);
  o+=",\"section\":";jappend(o,x.section);
  std::snprintf(buf,sizeof buf,
   ",\"fixtures\":%d,\"universes\":%d,\"executors\":%d,\"energy\":%d,"
   "\"capPct\":%d,\"strobeX10\":%d,\"bpm\":%d,\"audienceSize\":%d,"
   "\"ageS\":%d,\"ttlS\":%d,\"confidence\":%d,\"minConfidence\":%d,"
   "\"outputEnabled\":%d,\"constraints\":[",
   x.fixtures,x.universes,x.executors,x.energy,x.cap_pct,x.strobe_x10,
   x.bpm,x.audience_size,x.age_s,x.ttl_s,x.confidence,x.min_confidence,
   x.output_enabled);
  o+=buf;
  for(size_t k=0;k<x.constraints.size();k++){if(k)o+=',';jappend(o,x.constraints[k]);}
  o+="],\"locked\":";o+=x.locked?"true":"false";
  o+=",\"favorite\":";o+=x.favorite?"true":"false";
  o+=",\"note\":";jappend(o,x.note);o+=",\"tags\":[";
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';jappend(o,x.tags[k]);}
  o+="],\"valid\":";o+=s.valid?"true":"false";
  o+=",\"state\":";jappend(o,s.state);
  o+=",\"missing\":";jappend(o,s.missing);
  o+=",\"code\":";jappend(o,s.code);
  std::snprintf(buf,sizeof buf,
   ",\"filled\":%d,\"completenessPct\":%d,\"questions\":%d,"
   "\"complete\":%s,\"stale\":%s,\"contradictory\":%s,"
   "\"contradictions\":%d,\"confidenceEff\":%d,\"warnings\":%d,"
   "\"score\":%d,\"grade\":\"%s\"}",
   s.filled,s.completeness_pct,s.questions,
   s.complete?"true":"false",s.stale?"true":"false",
   s.contradictory?"true":"false",s.contradictions,s.confidence_eff,
   s.warnings,s.score,s.grade.c_str());
  o+=buf;}
 o+="],\"templates\":[";
 for(size_t i=0;i<templates_.size();i++){if(i)o+=',';
  o+="{\"id\":";jappend(o,templates_[i].id);
  o+=",\"name\":";jappend(o,templates_[i].name);o+='}';}
 o+="],\"savedSearches\":[";
 for(size_t i=0;i<saved_.size();i++){if(i)o+=',';jappend(o,saved_[i].first);}
 o+="],\"diagnostics\":[";
 auto d=diagnostics();
 for(size_t i=0;i<d.size();i++){if(i)o+=',';jappend(o,d[i]);}
 o+="],\"audit\":[";
 size_t start=audit_.size()>8?audit_.size()-8:0;
 for(size_t i=start;i<audit_.size();i++){if(i>start)o+=',';jappend(o,audit_[i]);}
 o+="]}";return o;}
} // namespace lumen::sitdepth

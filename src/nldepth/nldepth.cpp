#include "lumen/nldepth/nldepth.hpp"
#include "lumen/copilot/copilot.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::nldepth {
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
bool expect_ok(std::string_view k){return in_list(k,{"group","cue","effect",
 "question","status","error","explain","any"});}
bool lang_ok(std::string_view k){return k.empty()||in_list(k,{"it","en","any"});}
bool safety_ok(std::string_view k){return in_list(k,{"standard","strict",
 "children","broadcast","quiet"});}
bool channel_ok(std::string_view k){return in_list(k,{"chat","voice",
 "command-line","touch","api"});}
bool guard_ok(std::string_view k){return in_list(k,{"no-strobe",
 "confirm-required","undo-required","known-fixtures-only","no-output",
 "preview-required","audit-required","low-brightness"});}
bool has_guard(const Profile&x,const char*c){
 return std::find(x.guards.begin(),x.guards.end(),c)!=x.guards.end();}
bool output_request(std::string_view text){
 return has(text,"enable output")||has(text,"physical output")
  ||has(text,"output on")||has(text,"accendi uscita")
  ||has(text,"attiva uscita")||has(text,"abilita uscita")
  ||has(text,"enable_output");}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.kind)<<' '<<esc(x.expect)
  <<' '<<esc(x.lang)<<' '<<esc(x.text)<<' '<<esc(x.safety)<<' '<<esc(x.channel)
  <<' '<<x.rig<<' '<<x.max_fixtures<<' '<<x.confirm_ttl<<' '<<x.percent_cap
  <<' '<<x.intensity_cap<<' '<<x.strobe_x10<<' '<<x.fade_max_x10<<' '<<x.corpus
  <<' '<<x.draft_age<<' '<<x.draft_ttl<<' '<<x.confidence<<' '<<x.min_confidence
  <<' '<<x.output_enabled<<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(join_csv(x.guards))<<' '<<esc(join_csv(x.tags))
  <<' '<<esc(x.note);return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:26u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.kind=unesc(t[i++]);
 x.expect=unesc(t[i++]);
 if(v1){x.rig=std::stoi(t[i++]);x.max_fixtures=std::stoi(t[i++]);
  x.confirm_ttl=std::stoi(t[i++]);x.percent_cap=std::stoi(t[i++]);return true;}
 x.lang=unesc(t[i++]);x.text=unesc(t[i++]);x.safety=unesc(t[i++]);
 x.channel=unesc(t[i++]);x.rig=std::stoi(t[i++]);
 x.max_fixtures=std::stoi(t[i++]);x.confirm_ttl=std::stoi(t[i++]);
 x.percent_cap=std::stoi(t[i++]);x.intensity_cap=std::stoi(t[i++]);
 x.strobe_x10=std::stoi(t[i++]);x.fade_max_x10=std::stoi(t[i++]);
 x.corpus=std::stoi(t[i++]);x.draft_age=std::stoi(t[i++]);
 x.draft_ttl=std::stoi(t[i++]);x.confidence=std::stoi(t[i++]);
 x.min_confidence=std::stoi(t[i++]);x.output_enabled=std::stoi(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto cs=unesc(t[i++]);
 x.guards=cs.empty()?std::vector<std::string>{}:split(cs,',');
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.kind+"|"+x.expect
 +"|"+x.lang+"|"+x.text+"|"+std::to_string(x.rig)+"|"+std::to_string(x.percent_cap);}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 std::string key;key.reserve(220);
 auto ks=[&](std::string_view v){key.append(v);key+='|';};
 auto ki=[&](int v){char nb[16];int n=std::snprintf(nb,sizeof nb,"%d|",v);
  key.append(nb,n);};
 ks(x.kind);ks(x.expect);ks(x.lang);ks(x.text);ks(x.safety);ks(x.channel);
 for(auto&c:x.guards)ks(c);
 ki(x.rig);ki(x.max_fixtures);ki(x.confirm_ttl);ki(x.percent_cap);ki(x.intensity_cap);
 ki(x.strobe_x10);ki(x.fade_max_x10);ki(x.corpus);ki(x.draft_age);ki(x.draft_ttl);
 ki(x.confidence);ki(x.min_confidence);
 auto hit=cache.find(key);if(hit!=cache.end())return hit->second;
 Stats s;
 // Real lumen::copilot parsing: understand() routing/entities +
 // parseIntent() grammar + validateIntent() vs known rig.
 auto u=copilot::understand(x.text);
 s.route=copilot::toString(u.route);s.language=u.language;
 auto intent=copilot::parseIntent(x.text);
 s.tool=intent?intent->tool:"";s.intent_name=intent?intent->name:"";
 s.fixture_count=intent?(int)intent->fixtureIds.size()
                       :(int)u.fixtureIds.size();
 for(int id:(intent?intent->fixtureIds:u.fixtureIds))
  if(id<1||id>x.rig)s.unknown_fixtures++;
 copilot::Validation val;
 if(intent){static std::unordered_map<int,std::set<int>> known_cache;
  auto kit=known_cache.find(x.rig);
  if(kit==known_cache.end()){std::set<int> known;
   for(int i=1;i<=x.rig;i++)known.insert(i);
   kit=known_cache.emplace(x.rig,std::move(known)).first;}
  val=copilot::validateIntent(*intent,kit->second);}
 s.validation_errors=(int)val.errors.size();
 s.validation_warnings=(int)val.warnings.size();
 for(size_t i=0;i<val.errors.size();i++){if(i)s.errors+="; ";
  s.errors+=val.errors[i];}
 int ent=0;std::vector<std::string> miss;
 if(!u.fixtureIds.empty())ent++;else miss.push_back("fixtures");
 if(u.cue||u.group)ent++;else if(x.expect=="cue"||x.expect=="group")
  miss.push_back("target");
 if(u.percent)ent++;else if(x.expect=="cue"||x.expect=="effect")
  miss.push_back("percent");
 if(u.hz)ent++;
 if(u.seconds)ent++;
 if(!u.colors.empty())ent++;else if(x.expect=="cue")miss.push_back("color");
 s.entities=std::min(5,ent);s.entity_pct=s.entities*20;
 for(size_t i=0;i<miss.size();i++){if(i)s.missing+=",";
  s.missing+=miss[i];}
 s.questions=(int)miss.size()+(intent?0:1);
 std::string want_tool=x.expect=="any"?"":"prepare_"+x.expect;
 bool route_match=x.expect=="any"
  ||(x.expect=="question"&&u.route==copilot::Route::Question)
  ||(x.expect=="status"&&u.route==copilot::Route::Status)
  ||(x.expect=="error"&&u.route==copilot::Route::Error)
  ||(x.expect=="explain"&&u.route==copilot::Route::ExplainDirector);
 s.matched=intent?(x.expect=="any"||s.tool==want_tool):route_match;
 if(!x.lang.empty()&&x.lang!="any"&&x.lang!=s.language)s.matched=false;
 s.stale=x.draft_age>x.draft_ttl;
 double base=intent?intent->confidence:u.confidence;
 s.confidence_eff=int(std::lround(std::min<double>(x.confidence,base*100)
  *double(x.draft_ttl)/double(x.draft_ttl+x.draft_age)));
 int contra=0;
 if(output_request(x.text))contra+=2;
 double strobe_hz=0,percent=u.percent.value_or(0),fade_s=0;
 if(intent){auto it=intent->numbers.find("strobe_hz");
  if(it!=intent->numbers.end())strobe_hz=it->second;
  it=intent->numbers.find("intensity");
  if(it!=intent->numbers.end()&&it->second*100>x.intensity_cap)contra++;
  it=intent->numbers.find("fade_in_s");
  if(it!=intent->numbers.end())fade_s=it->second;}
 if(strobe_hz*10>x.strobe_x10)contra++;
 if(has_guard(x,"no-strobe")&&strobe_hz>0)contra++;
 if(has_guard(x,"low-brightness")&&percent>60)contra++;
 if(percent>x.percent_cap)contra++;
 if(s.fixture_count>x.max_fixtures)contra++;
 if(s.unknown_fixtures>0&&has_guard(x,"known-fixtures-only"))contra++;
 if(x.safety=="children"&&strobe_hz>1.0)contra++;
 if(x.safety=="strict"&&percent>80)contra++;
 if(x.safety=="quiet"&&strobe_hz>0)contra++;
 if(x.fade_max_x10>0&&fade_s*10>x.fade_max_x10)contra++;
 if(has_guard(x,"confirm-required")
    &&(x.confirm_ttl==0||x.draft_ttl>x.confirm_ttl))contra++;
 s.guard_violations=contra;s.unsafe=contra>0;
 s.state=s.unsafe?"unsafe":(!intent?"no-intent":
  (s.validation_errors?"invalid":(!s.matched?"mismatch":
   (s.stale?"stale":"ready"))));
 s.code=s.unsafe?"guard-violation":(!intent?"no-intent-parsed":
  (s.validation_errors?"validation-errors":(!s.matched?"expect-mismatch":
   (s.stale?"stale-draft":"ready"))));
 s.warnings=s.validation_warnings;
 if(x.corpus==0)s.warnings++;
 if(x.channel=="voice"&&(x.lang.empty()||x.lang=="any"))s.warnings++;
 if(x.confirm_ttl>240)s.warnings++;
 if(x.text.size()<8)s.warnings++;
 if(x.draft_ttl<30)s.warnings++;
 s.valid=intent.has_value()&&val.ok&&s.matched&&!s.stale&&!s.unsafe
         &&s.unknown_fixtures==0
         &&s.confidence_eff>=x.min_confidence;
 double sc=100;
 if(!intent)sc-=45;
 sc-=std::min(30,s.validation_errors*15);
 sc-=std::min(40,contra*15);
 if(!s.matched)sc-=20;
 if(s.stale)sc-=20;
 sc-=(5-s.entities)*4;
 if(s.confidence_eff<x.min_confidence)sc-=15;
 sc-=std::min(12,s.warnings*3);
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,s);return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!kind_ok(x.kind))return fail(e,"kind sconosciuta (concert/theatre/club/broadcast/corporate/worship/festival/custom)");
 if(!expect_ok(x.expect))return fail(e,"expect sconosciuta (group/cue/effect/question/status/error/explain/any)");
 if(!lang_ok(x.lang))return fail(e,"lang sconosciuta (it/en/any o vuoto)");
 if(x.text.empty()||x.text.size()>280
    ||x.text.find('|')!=std::string::npos
    ||x.text.find('\n')!=std::string::npos)
  return fail(e,"testo comando vuoto/troppo lungo o con separatori");
 if(!safety_ok(x.safety))return fail(e,"safety sconosciuta (standard/strict/children/broadcast/quiet)");
 if(!channel_ok(x.channel))return fail(e,"channel sconosciuto (chat/voice/command-line/touch/api)");
 if(x.rig<1||x.rig>512)return fail(e,"rig fuori range 1..512");
 if(x.max_fixtures<1||x.max_fixtures>512)return fail(e,"max fixtures fuori range 1..512");
 if(x.confirm_ttl<0||x.confirm_ttl>256)return fail(e,"confirm ttl fuori range 0..256s");
 if(x.percent_cap<0||x.percent_cap>100)return fail(e,"percent cap fuori range 0..100");
 if(x.intensity_cap<0||x.intensity_cap>100)return fail(e,"intensity cap fuori range 0..100");
 if(x.strobe_x10<0||x.strobe_x10>30)return fail(e,"strobe fuori range 0..3.0Hz");
 if(x.fade_max_x10<0||x.fade_max_x10>300)return fail(e,"fade max fuori range 0..30.0s");
 if(x.corpus<0||x.corpus>200000)return fail(e,"corpus fuori range 0..200000");
 if(x.draft_age<0||x.draft_age>86400)return fail(e,"draft age fuori range 0..86400s");
 if(x.draft_ttl<10||x.draft_ttl>86400)return fail(e,"draft ttl fuori range 10..86400s");
 if(x.confidence<0||x.confidence>100)return fail(e,"confidence fuori range 0..100");
 if(x.min_confidence<0||x.min_confidence>100)return fail(e,"min confidence fuori range 0..100");
 if(x.output_enabled!=0)return fail(e,"output_enabled deve restare 0 (TX OFF interlock)");
 if(x.guards.size()>8)return fail(e,"troppi guard (max 8)");
 for(auto&c:x.guards)if(!guard_ok(c))
  return fail(e,"guard sconosciuto");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="nl-cue-it";a.name="Cue rosso IT";
 a.kind="concert";a.expect="cue";a.lang="it";
 a.text="crea cue 3 rosso al 80% fade 2 secondi fari 1-4";
 a.safety="standard";a.channel="chat";
 a.rig=96;a.max_fixtures=32;a.confirm_ttl=120;a.percent_cap=90;
 a.intensity_cap=85;a.strobe_x10=15;a.fade_max_x10=100;a.corpus=8000;
 a.draft_age=10;a.draft_ttl=120;a.confidence=95;
 a.favorite=true;a.tags={"concert","cue"};
 a.note="seed etichettato demo, comando dichiarato model only";
 Profile b;b.id="nl-group-en";b.name="Front wash group EN";
 b.kind="theatre";b.expect="group";b.lang="en";
 b.text="prepare a group with fixtures 1-8 called front wash";
 b.safety="standard";b.channel="chat";b.rig=64;b.max_fixtures=32;
 b.confirm_ttl=120;b.percent_cap=90;b.intensity_cap=80;b.strobe_x10=0;
 b.fade_max_x10=100;b.corpus=6000;b.draft_age=15;b.draft_ttl=120;
 b.confidence=92;b.guards={"confirm-required","undo-required",
  "known-fixtures-only","no-output","no-strobe"};
 b.tags={"theatre","group"};
 Profile c;c.id="nl-strobe-unsafe";c.name="Strobe unsafe stale";
 c.kind="club";c.expect="effect";c.lang="it";
 c.text="prepara effetto strobe 10hz fari 1-4";
 c.safety="children";c.channel="voice";c.rig=48;c.max_fixtures=32;
 c.confirm_ttl=120;c.percent_cap=95;c.intensity_cap=90;c.strobe_x10=10;
 c.fade_max_x10=50;c.corpus=1200;c.draft_age=900;c.draft_ttl=120;
 c.confidence=70;c.guards={"no-strobe","confirm-required","no-output"};
 c.tags={"club","unsafe"};
 profiles_={a,b,c};
 Profile t=a;t.id="tpl-cue";t.name="Cue NL IT";templates_.push_back(t);
 t=b;t.id="tpl-group";t.name="Group NL EN";templates_.push_back(t);
 t=c;t.id="tpl-effect";t.name="Effect NL guard";templates_.push_back(t);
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
  else if(op=="add-guard"){ok=guard_ok(arg)
      &&std::find(q->guards.begin(),q->guards.end(),arg)==q->guards.end()
      &&q->guards.size()<8;
      if(ok)q->guards.emplace_back(arg);}
  else if(op=="remove-guard"){
      auto it=std::find(q->guards.begin(),q->guards.end(),arg);
      if(it!=q->guards.end())q->guards.erase(it);else ok=false;}
  else if(op=="prefix-name")q->name=std::string(arg)+q->name;
  else if(op=="rig")delta(q->rig,1,512);
  else if(op=="max_fixtures")delta(q->max_fixtures,1,512);
  else if(op=="confirm_ttl")delta(q->confirm_ttl,0,256);
  else if(op=="percent_cap")delta(q->percent_cap,0,100);
  else if(op=="intensity_cap")delta(q->intensity_cap,0,100);
  else if(op=="strobe")delta(q->strobe_x10,0,30);
  else if(op=="fade")delta(q->fade_max_x10,0,300);
  else if(op=="age")delta(q->draft_age,0,86400);
  else if(op=="ttl")delta(q->draft_ttl,10,86400);
  else if(op=="confidence")delta(q->confidence,0,100);
  else if(op=="minconfidence")delta(q->min_confidence,0,100);
  else if(op=="kind"){ok=kind_ok(arg)&&q->kind!=arg;
      if(ok)q->kind=std::string(arg);}
  else if(op=="expect"){ok=expect_ok(arg)&&q->expect!=arg;
      if(ok)q->expect=std::string(arg);}
  else if(op=="lang"){ok=lang_ok(arg)&&q->lang!=arg;
      if(ok)q->lang=std::string(arg);}
  else if(op=="safety"){ok=safety_ok(arg)&&q->safety!=arg;
      if(ok)q->safety=std::string(arg);}
  else if(op=="channel"){ok=channel_ok(arg)&&q->channel!=arg;
      if(ok)q->channel=std::string(arg);}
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
     &&!has(x.kind,needle)&&!has(x.expect,needle)&&!has(x.lang,needle)
     &&!has(x.text,needle)&&!has(x.safety,needle)&&!has(x.channel,needle)
     &&!has(join_csv(x.guards),needle)&&!has(join_csv(x.tags),needle)
     &&!has(x.note,needle))continue;
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){double k=0;
   switch(sort_idx){case 1:k=o[i].rig;break;
    case 2:k=stats(o[i]).entities;break;
    case 3:k=stats(o[i]).score;break;case 4:k=o[i].percent_cap;break;
    case 5:k=o[i].draft_age;break;default:k=0;}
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
  if(s.tool.empty())o.push_back(x.id+": nessun intent parsato (route "
   +s.route+"), "+std::to_string(s.questions)+" domande chiarificatrici");
  if(!s.matched&&!s.tool.empty())o.push_back(x.id
   +": intent "+s.tool+" non corrisponde a expect "+x.expect
   +" o lingua "+x.lang+" (parsata "+s.language+")");
  if(s.validation_errors)o.push_back(x.id+": validazione intent fallita ("
   +s.errors+")");
  if(s.unknown_fixtures)o.push_back(x.id+": "
   +std::to_string(s.unknown_fixtures)+" fixture sconosciute vs rig 1.."
   +std::to_string(x.rig));
  if(s.unsafe)o.push_back(x.id+": "
   +std::to_string(s.guard_violations)+" violazioni guard/safety");
  if(s.stale)o.push_back(x.id+": draft stale (age "
   +std::to_string(x.draft_age)+"s > ttl "+std::to_string(x.draft_ttl)
   +"s, scaduto)");
  if(s.confidence_eff<x.min_confidence)o.push_back(x.id
   +": confidence effettiva sotto floor");
  if(x.corpus==0)o.push_back(x.id+": corpus RAG dichiarato vuoto");
  if(x.channel=="voice"&&(x.lang.empty()||x.lang=="any"))
   o.push_back(x.id+": canale voice senza lingua fissata");
  if(x.confirm_ttl==0)o.push_back(x.id+": confirm ttl 0 (nessuna conferma)");
  if(x.intensity_cap>90)o.push_back(x.id+": intensity cap >90%");
  if(x.strobe_x10>20)o.push_back(x.id+": strobe cap >2.0Hz");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(hstr(x.name,"","")).second)o.push_back(x.id+": nome duplicato");
  if(!combos.insert(hstr(x.kind,x.expect,x.text)).second)
   o.push_back(x.id+": combo kind/expect/testo duplicata nel registry");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,kind,expect,lang,text,safety,channel,rig,max_fixtures,confirm_ttl,percent_cap,intensity_cap,strobe_x10,state,missing,entities,entity_pct,confidence_eff,stale,guard_violations,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | kind | expect | state | grade |\n|---|---|---|---|---|---|\n";
 else o<<"NL INTENT REPORT (registry, intent only, declared command "
         "model only, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[1536];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%s,%s,%s,%s,%s,%d,%d,%d,%d,%d,%d,%s,%s,%d,%d,%d,%d,%d,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.kind.c_str(),x.expect.c_str(),
   x.lang.c_str(),x.text.c_str(),x.safety.c_str(),x.channel.c_str(),
   x.rig,x.max_fixtures,x.confirm_ttl,x.percent_cap,x.intensity_cap,x.strobe_x10,
   s.state.c_str(),s.missing.c_str(),s.entities,s.entity_pct,
   s.confidence_eff,s.stale?1:0,s.guard_violations,s.score,s.grade.c_str(),
   x.locked?1:0,x.favorite?1:0,join_csv(x.tags).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %s | %s | %s |\n",
   x.id.c_str(),x.name.c_str(),x.kind.c_str(),x.expect.c_str(),
   s.state.c_str(),s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s kind=%s expect=%s lang=%s text=%s safety=%s channel=%s rig=%d max_fixtures=%d confirm_ttl=%d percent_cap=%d intensityCap=%d strobeX10=%d state=%s entities=%d/5 entityPct=%d%% confidenceEff=%d stale=%d guard_violations=%d score=%d%s%s%s\n",
   x.id.c_str(),x.name.c_str(),x.kind.c_str(),x.expect.c_str(),
   x.lang.c_str(),x.text.c_str(),x.safety.c_str(),x.channel.c_str(),
   x.rig,x.max_fixtures,x.confirm_ttl,x.percent_cap,x.intensity_cap,x.strobe_x10,
   s.state.c_str(),s.entities,s.entity_pct,s.confidence_eff,
   s.stale?1:0,s.guard_violations,s.score,s.grade.c_str(),
   x.locked?" locked":"",s.stale?" STALE":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-NL-2\n";
 o<<"safety txOff=1 intentOnly=1 modelOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-NL-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-NL-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-NL-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-NL-2"))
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
  o<<"\n"<<x.id<<" kind "<<x.kind<<" expect "<<x.expect
   <<" state "<<s.state<<" entities "<<s.entities<<"/5"
   <<" entityPct "<<s.entity_pct<<"%"<<" route "<<s.route<<" tool "<<(s.tool.empty()?"-":s.tool)
   <<" confidenceEff "<<s.confidence_eff
   <<" grade "<<s.grade<<(s.stale?" stale":"")
   <<(s.matched?"":" missing="+s.missing);}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int percent_cap,std::string*e)const{
 struct Base{const char*name,*expect,*lang,*text,*safety,*channel;
  int rig,max_fixtures,confirm_ttl,cap,strobe;const char*guard;};
 static const Base bases[]={
  {"concert","cue","it","crea cue 5 blu al 85% fade 2 secondi fari 1-8","standard","chat",96,32,120,85,15,"confirm-required"},
  {"theatre","cue","it","crea cue 2 ambra al 60% fade 5 secondi fari 1-6","standard","chat",64,32,120,70,0,"no-strobe"},
  {"club","effect","it","prepara effetto sine 2hz fari 1-12","standard","chat",48,32,120,90,20,"confirm-required"},
  {"broadcast","group","en","prepare a group with fixtures 1-10 called key light","broadcast","chat",72,32,120,75,5,"confirm-required"},
  {"corporate","cue","en","create cue 1 white at 50% fade 3 seconds fixtures 1-4","quiet","chat",32,16,120,60,0,"low-brightness"},
  {"worship","cue","it","crea cue 4 bianco al 65% fade 4 secondi fari 1-8","quiet","chat",40,32,120,65,0,"no-strobe"},
  {"festival","effect","en","prepare effect triangle 1hz fixtures 1-16","standard","chat",160,64,120,90,20,"confirm-required"},
  {"custom","cue","it","crea cue 1 bianco al 70% fade 2 secondi fari 1-4","standard","chat",48,32,120,80,10,"confirm-required"}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" NL intent";x.kind=bs->name;
  x.expect=bs->expect;x.lang=bs->lang;x.text=bs->text;
  x.safety=bs->safety;x.channel=bs->channel;
  x.rig=std::clamp(bs->rig+variant*4,1,512);
  x.max_fixtures=bs->max_fixtures;x.confirm_ttl=bs->confirm_ttl;
  x.percent_cap=std::clamp(percent_cap,0,100);x.intensity_cap=bs->cap;
  x.strobe_x10=bs->strobe;x.fade_max_x10=100;x.corpus=5000;
  x.draft_age=10+variant*5;x.draft_ttl=120;x.confidence=92;
  x.guards={"confirm-required","undo-required","known-fixtures-only","no-output"};
  if(bs->guard[0]&&guard_ok(bs->guard)
     &&std::find(x.guards.begin(),x.guards.end(),bs->guard)==x.guards.end())
   x.guards.push_back(bs->guard);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, comando dichiarato da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(percent_cap-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&t:x.tags)if(std::find(q.tags.begin(),q.tags.end(),t)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(!s.valid)score-=40;
  if(s.unsafe)score-=30;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "intent valido per scopo + tag preferiti + fit entita/confidence"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.stale?" stale":"")
  <<" kind "<<p.profile.kind<<" expect "<<p.profile.expect
  <<" state "<<s.state<<" entities "<<s.entities<<"/5"
  <<" entityPct "<<s.entity_pct<<"%"<<" route "<<s.route<<" tool "<<(s.tool.empty()?"-":s.tool)
  <<" confidenceEff "<<s.confidence_eff
  <<" guard_violations "<<s.guard_violations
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
  <<" envelope=copilot understand/parseIntent/validateIntent, "
    "rig noto 1..N, strobe<=3Hz, guard confirm/undo/no-output, "
    "draft age/ttl/confidence (stale scadono), intent only, "
    "output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(s.unsafe)return fail(e,"violazioni guard/safety: intent rifiutato");
 if(s.stale)return fail(e,"draft stale/scaduto: intent rifiutato");
 if(s.tool.empty())return fail(e,"nessun intent parsato: intent rifiutato");
 if(s.validation_errors)return fail(e,"validazione intent fallita: intent rifiutato");
 if(!s.matched)return fail(e,"intent non corrisponde a expect/lingua: intent rifiutato");
 if(s.unknown_fixtures)return fail(e,"fixture sconosciute vs rig: intent rifiutato");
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
  o+=",\"expect\":";jappend(o,x.expect);
  o+=",\"lang\":";jappend(o,x.lang);
  o+=",\"text\":";jappend(o,x.text);
  o+=",\"safety\":";jappend(o,x.safety);
  o+=",\"channel\":";jappend(o,x.channel);
  std::snprintf(buf,sizeof buf,
   ",\"rig\":%d,\"max_fixtures\":%d,\"confirm_ttl\":%d,\"percent_cap\":%d,"
   "\"intensityCap\":%d,\"strobeX10\":%d,\"fade_max_x10\":%d,\"corpus\":%d,"
   "\"draftAge\":%d,\"draftTtl\":%d,\"confidence\":%d,\"minConfidence\":%d,"
   "\"outputEnabled\":%d,\"guards\":[",
   x.rig,x.max_fixtures,x.confirm_ttl,x.percent_cap,x.intensity_cap,x.strobe_x10,
   x.fade_max_x10,x.corpus,x.draft_age,x.draft_ttl,x.confidence,x.min_confidence,
   x.output_enabled);
  o+=buf;
  for(size_t k=0;k<x.guards.size();k++){if(k)o+=',';jappend(o,x.guards[k]);}
  o+="],\"locked\":";o+=x.locked?"true":"false";
  o+=",\"favorite\":";o+=x.favorite?"true":"false";
  o+=",\"note\":";jappend(o,x.note);o+=",\"tags\":[";
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';jappend(o,x.tags[k]);}
  o+="],\"valid\":";o+=s.valid?"true":"false";
  o+=",\"state\":";jappend(o,s.state);
  o+=",\"missing\":";jappend(o,s.missing);
  o+=",\"code\":";jappend(o,s.code);
  o+=",\"route\":";jappend(o,s.route);
  o+=",\"language\":";jappend(o,s.language);
  o+=",\"tool\":";jappend(o,s.tool);
  o+=",\"intentName\":";jappend(o,s.intent_name);
  o+=",\"errors\":";jappend(o,s.errors);
  std::snprintf(buf,sizeof buf,
   ",\"entities\":%d,\"entityPct\":%d,\"questions\":%d,"
   "\"matched\":%s,\"stale\":%s,\"unsafe\":%s,"
   "\"guard_violations\":%d,\"confidenceEff\":%d,\"warnings\":%d,"
   "\"fixtureCount\":%d,\"unknownFixtures\":%d,"
   "\"validationErrors\":%d,\"validationWarnings\":%d,"
   "\"score\":%d,\"grade\":\"%s\"}",
   s.entities,s.entity_pct,s.questions,
   s.matched?"true":"false",s.stale?"true":"false",
   s.unsafe?"true":"false",s.guard_violations,s.confidence_eff,
   s.warnings,s.fixture_count,s.unknown_fixtures,
   s.validation_errors,s.validation_warnings,s.score,s.grade.c_str());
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
} // namespace lumen::nldepth

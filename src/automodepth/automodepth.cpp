#include "lumen/automodepth/automodepth.hpp"
#include "lumen/director3/director3.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::automodepth {
namespace {
std::string lower(std::string s){for(char&c:s)c=char(std::tolower((unsigned char)c));return s;}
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
std::string jesc(std::string_view s){std::string o;for(char c:s){if(c=='"'||c=='\\'){o+='\\';o+=c;}
 else if(c=='\n')o+="\\n";else o+=c;}return o;}
std::string tags_str(const Profile&x){std::string o;for(size_t i=0;i<x.tags.size();i++){if(i)o+=",";o+=x.tags[i];}return o;}
bool fail(std::string*e,const char*m){if(e)*e=m;return false;}
bool mode_ok(std::string_view k){return k=="auto"||k=="assist"
 ||k=="shadow"||k=="manual";}
bool situation_ok(std::string_view k){return k=="drop"||k=="chorus"
 ||k=="build"||k=="breakdown"||k=="verse"||k=="intro"
 ||k=="speech"||k=="house";}
director3::Situation19 situation19_of(std::string_view k){
 if(k=="drop")return director3::Situation19::Drop;
 if(k=="chorus")return director3::Situation19::Chorus;
 if(k=="build")return director3::Situation19::Build;
 if(k=="breakdown")return director3::Situation19::Breakdown;
 if(k=="verse")return director3::Situation19::Verse;
 if(k=="intro")return director3::Situation19::Intro;
 if(k=="speech")return director3::Situation19::Speech;
 return director3::Situation19::PreShow;}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.mode)<<' '<<esc(x.situation)
  <<' '<<x.universes<<' '<<x.fixtures<<' '<<x.strobe_fixtures<<' '<<x.frame_ms
  <<' '<<x.dwell_ms<<' '<<x.fade_ms<<' '<<x.cap_pct
  <<' '<<x.window_s<<' '<<x.min_confidence<<' '<<x.confidence_pct
  <<' '<<x.crowd_pct<<' '<<x.operator_flag<<' '<<x.director_present<<' '<<x.strobe_x10
  <<' '<<x.output_enabled<<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(tags_str(x))<<' '<<esc(x.note);return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:23u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.mode=unesc(t[i++]);
 if(v1){x.universes=std::stoi(t[i++]);x.fixtures=std::stoi(t[i++]);
  x.strobe_fixtures=std::stoi(t[i++]);x.frame_ms=std::stoi(t[i++]);return true;}
 x.situation=unesc(t[i++]);x.universes=std::stoi(t[i++]);x.fixtures=std::stoi(t[i++]);
 x.strobe_fixtures=std::stoi(t[i++]);x.frame_ms=std::stoi(t[i++]);
 x.dwell_ms=std::stoi(t[i++]);x.fade_ms=std::stoi(t[i++]);
 x.cap_pct=std::stoi(t[i++]);x.window_s=std::stoi(t[i++]);
 x.min_confidence=std::stoi(t[i++]);x.confidence_pct=std::stoi(t[i++]);
 x.crowd_pct=std::stoi(t[i++]);x.operator_flag=std::stoi(t[i++]);
 x.director_present=std::stoi(t[i++]);x.strobe_x10=std::stoi(t[i++]);
 x.output_enabled=std::stoi(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.mode+"|"+x.situation
 +"|"+std::to_string(x.universes)+"|"+std::to_string(x.fixtures)
 +"|"+std::to_string(x.strobe_fixtures)+"|"+std::to_string(x.frame_ms)+"|"+std::to_string(x.cap_pct)
 +"|"+std::to_string(x.strobe_x10);}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 std::string key=x.mode+"|"+x.situation+"|"+std::to_string(x.universes)
  +"|"+std::to_string(x.fixtures)+"|"+std::to_string(x.strobe_fixtures)
  +"|"+std::to_string(x.frame_ms)+"|"+std::to_string(x.dwell_ms)
  +"|"+std::to_string(x.fade_ms)+"|"+std::to_string(x.cap_pct)
  +"|"+std::to_string(x.window_s)+"|"+std::to_string(x.min_confidence)
  +"|"+std::to_string(x.confidence_pct)+"|"+std::to_string(x.crowd_pct)
  +"|"+std::to_string(x.operator_flag)+"|"+std::to_string(x.director_present)
  +"|"+std::to_string(x.strobe_x10)+"|"+std::to_string(x.output_enabled);
 auto hit=cache.find(key);if(hit!=cache.end())return hit->second;
 Stats s;
 // Deterministic automatic-mode arbitration: simulated Director
 // intent (confidence/crowd arc, 8 virtual frames) -> director3
 // per-situation safety19 guard (tighten-only) -> profile caps ->
 // virtual frame only. No live Director/audio, no output (TX OFF).
 // Shadow is preview-only; manual is operator takeover (intent
 // never applied); assist stages for operator confirmation.
 bool has_director=x.director_present!=0;
 s.awaiting_director=!has_director;
 s.manual_takeover=(x.mode=="manual");
 auto kind=situation19_of(x.situation);
 director3::Safety19Config cfg;
 cfg.globalStrobeCapHz=std::clamp(x.strobe_x10,0,30)/10.0;
 cfg.audiencePresent=x.crowd_pct>0;
 static const double kArc[8]={0.55,0.75,0.9,1.0,1.0,0.92,0.8,0.65};
 int clamped=0,applied=0;double peak_conf=0,peak_intensity=0,peak_strobe=0;
 // Fast path: effectiveCaps (same safety19 caps, no allocations)
 // per frame + one full guardIntent19 drill on the peak request
 // below verifying equivalence; low-confidence strobe denial
 // mirrors guardIntent19 (<0.35 -> strobe 0).
 auto caps=director3::effectiveCaps(kind,cfg);
 double peak_req=0,peak_req_strobe=0;
 if(has_director&&!s.manual_takeover){
  for(int i=0;i<8;i++){applied++;
   double conf=std::clamp(x.confidence_pct/100.0*kArc[i],0.0,1.0);
   double crowd=std::clamp(x.crowd_pct/100.0*kArc[i],0.0,1.0);
   double req=std::clamp(0.30+0.70*conf*(0.6+0.4*crowd),0.0,1.0);
   double req_strobe=(x.strobe_fixtures>0&&x.mode!="shadow")
     ?std::clamp(x.strobe_x10,0,30)/10.0:0.0;
   double granted=std::min({req,caps.intensityCap,
                            std::clamp(x.cap_pct,0,100)/100.0});
   double granted_strobe=conf<0.35?0.0:std::min(req_strobe,caps.strobeCapHz);
   if(granted<req-1e-9||granted_strobe<req_strobe-1e-9)clamped++;
   peak_conf=std::max(peak_conf,conf);
   peak_req=std::max(peak_req,req);
   peak_req_strobe=std::max(peak_req_strobe,req_strobe);
   peak_intensity=std::max(peak_intensity,granted);
   peak_strobe=std::max(peak_strobe,granted_strobe);}}
 bool guard_drill_ok=true;
 if(applied>0){director3::d2::Intent req;req.paletteHues={0.62};
  req.confidence=peak_conf;req.intensity=peak_req;
  req.strobeHz=peak_req_strobe;
  req.transitionSec=std::max(0.05,x.fade_ms/1000.0);
  auto g=director3::guardIntent19(req,kind,cfg,false);
  double granted=std::min(g.intent.intensity,
                          std::clamp(x.cap_pct,0,100)/100.0);
  guard_drill_ok=std::abs(granted-peak_intensity)<1e-9
    &&std::abs(g.intent.strobeHz-peak_strobe)<1e-9;}
 s.frames=applied;s.clamped_frames=clamped;
 s.safety_clamped=clamped>0;
 s.confidence_out_pct=int(std::lround(peak_conf*100));
 s.intensity_pct=int(std::lround(peak_intensity*100));
 s.latency_us=180+x.fixtures+x.universes*7+x.strobe_fixtures*2;
 s.fixtures_ready=s.awaiting_director||s.manual_takeover?0:x.fixtures;
 // Takeover drill: operator blackout/takeover must win over a hot
 // drop intent through the same safety19 guard (never resurrect).
 {director3::d2::Intent hot;hot.paletteHues={0.0};hot.intensity=1.0;
  hot.strobeHz=3.0;hot.confidence=1.0;
  auto g=director3::guardIntent19(hot,director3::Situation19::Drop,cfg,true);
  s.takeover=g.intent.intensity<=1e-9&&g.intent.strobeHz<=1e-9;}
 s.safety_ok=guard_drill_ok&&x.output_enabled==0&&s.intensity_pct<=x.cap_pct
   &&peak_strobe<=3.0+1e-9&&peak_strobe<=cfg.globalStrobeCapHz+1e-9
   &&s.takeover;
 s.active=x.situation;
 s.state=s.manual_takeover?"manual-takeover"
   :s.awaiting_director?"awaiting-director"
   :x.mode=="shadow"?"shadow-preview"
   :x.mode=="assist"?"assist":"auto-applied";
 s.code=s.awaiting_director?"no-director"
   :s.safety_clamped?"safety-clamped":"virtual-only";
 s.warnings=0;
 if(x.frame_ms>100)s.warnings++;
 if(x.dwell_ms<x.frame_ms*4)s.warnings++;
 if(x.cap_pct>90)s.warnings++;
 if(x.strobe_x10>20)s.warnings++;
 if(x.fade_ms==0)s.warnings++;
 if(x.operator_flag==0&&x.mode=="auto")s.warnings++;
 s.valid=!s.awaiting_director&&!s.manual_takeover&&applied==8;
 double sc=100;
 if(s.manual_takeover)sc-=55;
 if(s.awaiting_director)sc-=45;
 if(x.mode=="shadow")sc-=10;
 if(x.mode=="assist")sc-=5;
 if(x.cap_pct>90)sc-=12;else if(x.cap_pct>85)sc-=6;
 if(x.strobe_x10>20)sc-=12;else if(x.strobe_x10>10)sc-=5;
 if(x.frame_ms>100)sc-=10;else if(x.frame_ms>50)sc-=5;
 if(s.latency_us>2000)sc-=10;else if(s.latency_us>1000)sc-=5;
 if(x.dwell_ms<x.frame_ms*4)sc-=8;
 if(x.min_confidence>60)sc-=8;
 if(s.confidence_out_pct<x.min_confidence&&!s.awaiting_director)sc-=10;
 if(!s.safety_ok)sc-=25;
 sc-=std::min(15,s.warnings*3);
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,s);return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!mode_ok(x.mode))return fail(e,"mode sconosciuta (auto/assist/shadow/manual)");
 if(!situation_ok(x.situation))return fail(e,"situation sconosciuta (drop/chorus/build/breakdown/verse/intro/speech/house)");
 if(x.universes<1||x.universes>64)return fail(e,"universi virtuali fuori range 1..64");
 if(x.fixtures<1||x.fixtures>512)return fail(e,"fixture fuori range 1..512");
 if(x.strobe_fixtures<0||x.strobe_fixtures>511||x.strobe_fixtures>=x.fixtures)
  return fail(e,"fixture strobe fuori range 0..511 e < fixture");
 if(x.frame_ms<10||x.frame_ms>1000)return fail(e,"frame pipeline fuori range 10ms..1s");
 if(x.dwell_ms<0||x.dwell_ms>60000)return fail(e,"dwell sezione fuori range 0..60s");
 if(x.fade_ms<0||x.fade_ms>30000)return fail(e,"fade intent fuori range 0..30s");
 if(x.cap_pct<0||x.cap_pct>100)return fail(e,"cap intensita fuori range 0..100");
 if(x.strobe_x10<0||x.strobe_x10>30)
  return fail(e,"cap strobe fuori range 0..3.0Hz (limite assoluto)");
 if(x.mode=="shadow"&&x.strobe_x10>10)
  return fail(e,"shadow: cap strobe max 1.0Hz (preview)");
 if((x.situation=="speech"||x.situation=="house")&&x.strobe_x10>0)
  return fail(e,"speech/house: strobe vietato (cap 0Hz)");
 if(x.window_s<1||x.window_s>3600)return fail(e,"finestra arbitraggio fuori range 1..3600s");
 if(x.min_confidence<0||x.min_confidence>100)return fail(e,"min confidence fuori range 0..100");
 if(x.confidence_pct<0||x.confidence_pct>100)return fail(e,"confidence simulata fuori range 0..100");
 if(x.crowd_pct<0||x.crowd_pct>100)return fail(e,"crowd simulata fuori range 0..100");
 if((x.operator_flag!=0&&x.operator_flag!=1)||(x.director_present!=0&&x.director_present!=1))
  return fail(e,"flag operator/director devono essere 0|1");
 if(x.output_enabled!=0)
  return fail(e,"output_enabled deve restare 0 (TX OFF interlock)");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="automode-concert";a.name="Concerto auto";
 a.mode="auto";a.situation="drop";a.universes=4;a.fixtures=48;
 a.strobe_fixtures=8;a.frame_ms=25;a.dwell_ms=2000;a.fade_ms=800;
 a.cap_pct=80;a.strobe_x10=10;a.confidence_pct=82;a.crowd_pct=70;
 a.favorite=true;a.tags={"concert","auto"};
 a.note="seed etichettato demo, director simulato virtuale only";
 Profile b;b.id="automode-theatre-assist";b.name="Teatro assist";
 b.mode="assist";b.situation="speech";b.universes=2;b.fixtures=32;
 b.strobe_fixtures=0;b.strobe_x10=0;b.frame_ms=40;b.dwell_ms=4000;
 b.fade_ms=2000;b.cap_pct=70;b.confidence_pct=45;b.crowd_pct=30;
 b.tags={"theatre","assist"};
 Profile c;c.id="automode-club-shadow";c.name="Club shadow";
 c.mode="shadow";c.situation="chorus";c.universes=6;c.fixtures=64;
 c.strobe_fixtures=16;c.strobe_x10=10;c.frame_ms=20;c.dwell_ms=1000;
 c.fade_ms=300;c.cap_pct=85;c.confidence_pct=90;c.crowd_pct=85;
 c.tags={"club","shadow"};
 profiles_={a,b,c};
 Profile tt=a;tt.id="tpl-concert";tt.name="Concert auto";templates_.push_back(tt);
 tt=b;tt.id="tpl-theatre";tt.name="Theatre assist";templates_.push_back(tt);
 tt=c;tt.id="tpl-club";tt.name="Club shadow";templates_.push_back(tt);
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
  else if(op=="prefix-name")q->name=std::string(arg)+q->name;
  else if(op=="universes")delta(q->universes,1,64);
  else if(op=="fixtures"){delta(q->fixtures,1,512);
      if(q->strobe_fixtures>=q->fixtures)q->strobe_fixtures=q->fixtures-1;}
  else if(op=="strobe-fixtures")delta(q->strobe_fixtures,0,std::min(511,q->fixtures-1));
  else if(op=="frame")delta(q->frame_ms,10,1000);
  else if(op=="dwell")delta(q->dwell_ms,0,60000);
  else if(op=="fade")delta(q->fade_ms,0,30000);
  else if(op=="cap")delta(q->cap_pct,0,100);
  else if(op=="strobe")delta(q->strobe_x10,0,30);
  else if(op=="window")delta(q->window_s,1,3600);
  else if(op=="minconfidence")delta(q->min_confidence,0,100);
  else if(op=="confidence")delta(q->confidence_pct,0,100);
  else if(op=="crowd")delta(q->crowd_pct,0,100);
  else if(op=="mode"){ok=mode_ok(arg)&&q->mode!=arg;
      if(ok)q->mode=std::string(arg);}
  else if(op=="situation"){ok=situation_ok(arg)&&q->situation!=arg;
      if(ok)q->situation=std::string(arg);}
  else ok=false;
  if(ok)r.changed++;}
 log("batch "+std::string(op));return r;}
std::vector<Profile> Registry::search(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{std::vector<Profile>o;
 std::string needle=lower(std::string(text));
 for(auto&x:profiles_){if(fav&&!x.favorite)continue;
  if(locked&&!x.locked)continue;
  if(!tag.empty()&&std::find(x.tags.begin(),x.tags.end(),tag)==x.tags.end())continue;
  if(!needle.empty()){
   std::string hay=lower(x.id+" "+x.name+" "+x.mode+" "+x.situation+" "
                         +tags_str(x)+" "+x.note);
   if(hay.find(needle)==std::string::npos)continue;}
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].universes;break;case 2:k=st.fixtures_ready;break;
    case 3:k=st.score;break;case 4:k=o[i].fixtures;break;
    case 5:k=o[i].frame_ms;break;default:k=0;}
   keys.emplace_back(k,i);}
  std::sort(keys.begin(),keys.end(),[&](auto&a,auto&b){
   return desc?a.first>b.first:a.first<b.first;});
  std::vector<Profile> sorted;sorted.reserve(o.size());
  for(auto&k:keys)sorted.push_back(o[k.second]);
  o=std::move(sorted);}
 else if(desc)std::reverse(o.begin(),o.end());
 return o;}
std::vector<std::string> Registry::diagnostics()const{std::vector<std::string>o;
 std::set<std::string> names;std::set<std::string> combos;
 for(auto&x:profiles_){auto s=stats(x);
  if(s.manual_takeover)o.push_back(x.id+": manual takeover, intent Director non applicato");
  if(s.awaiting_director)o.push_back(x.id+": nessun director simulato (awaiting-director)");
  if(x.mode=="shadow")o.push_back(x.id+": shadow preview-only, conferma operatore");
  if(s.safety_clamped)o.push_back(x.id+": safety clamp attivo in simulazione");
  if(x.cap_pct>90)o.push_back(x.id+": cap intensita >90%");
  if(x.strobe_x10>20)o.push_back(x.id+": cap strobe >2.0Hz");
  if(x.frame_ms>100)o.push_back(x.id+": frame pipeline >100ms");
  if(s.latency_us>2000)o.push_back(x.id+": latenza pipeline simulata >2ms");
  if(x.dwell_ms<x.frame_ms*4)o.push_back(x.id+": dwell breve vs frame (flip-flop situazione)");
  if(s.confidence_out_pct<x.min_confidence&&!s.awaiting_director)o.push_back(x.id+": confidence sotto min-confidence");
  if(!s.safety_ok)o.push_back(x.id+": safety19 guard non verificato");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");
  if(!combos.insert(x.mode+"/"+x.situation).second)o.push_back(x.id+": combo mode/situation duplicata nel registry");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,mode,situation,universes,fixtures,strobe_fixtures,frame_ms,dwell_ms,fade_ms,cap_pct,state,active,fixtures_ready,safety_clamped,awaiting_director,takeover,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | mode | universes | state | grade |\n|---|---|---|---|---|---|\n";
 else o<<"AUTOMODE REPORT (registry, intent only, simulated director, "
         "virtual frame only, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[1024];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%s,%d,%d,%d,%d,%d,%d,%d,%s,%s,%d,%d,%d,%d,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.mode.c_str(),x.situation.c_str(),
   x.universes,x.fixtures,x.strobe_fixtures,x.frame_ms,x.dwell_ms,
   x.fade_ms,x.cap_pct,s.state.c_str(),s.active.c_str(),
   s.fixtures_ready,s.safety_clamped?1:0,s.awaiting_director?1:0,
   s.takeover?1:0,s.score,s.grade.c_str(),
   x.locked?1:0,x.favorite?1:0,tags_str(x).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %d | %s | %s |\n",
   x.id.c_str(),x.name.c_str(),x.mode.c_str(),x.universes,
   s.state.c_str(),s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s mode=%s situation=%s uni%d fixtures=%d strobe_fixtures=%d frameMs=%d dwellMs=%d fadeMs=%d capPct=%d state=%s active=%s fixtures_ready=%d safety_clamped=%d awaitingDirector=%d takeover=%d score=%d%s%s%s\n",
   x.id.c_str(),x.name.c_str(),x.mode.c_str(),x.situation.c_str(),
   x.universes,x.fixtures,x.strobe_fixtures,x.frame_ms,x.dwell_ms,
   x.fade_ms,x.cap_pct,s.state.c_str(),s.active.c_str(),
   s.fixtures_ready,s.safety_clamped?1:0,s.awaiting_director?1:0,
   s.takeover?1:0,s.score,s.grade.c_str(),
   x.locked?" locked":"",s.manual_takeover?" MANUAL-TAKEOVER":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-AUTOMODE-2\n";
 o<<"safety txOff=1 intentOnly=1 modelOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-AUTOMODE-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-AUTOMODE-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-AUTOMODE-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-AUTOMODE-2"))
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
  o<<"\n"<<x.id<<" mode "<<x.mode<<" uni"<<x.universes
   <<" state "<<s.state<<" section "<<s.active
   <<" fixtures_ready "<<s.fixtures_ready<<" safety_clamped "<<(s.safety_clamped?1:0)
   <<" grade "<<s.grade<<(s.manual_takeover?" manual_takeover":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*mode,*situation;int universes,fixtures,strobe,frame,dwell,fade,cap,strobe_x10;};
 static const Base bases[]={
  {"concert","auto","drop",4,48,8,25,2000,800,80,10},
  {"theatre","assist","speech",2,32,0,40,4000,2000,70,0},
  {"club","shadow","chorus",6,64,16,20,1000,300,85,10},
  {"broadcast","assist","verse",4,40,4,33,3000,1200,75,5},
  {"corporate","assist","speech",2,24,0,50,5000,2500,65,0},
  {"worship","assist","verse",3,36,2,40,3500,1800,70,0},
  {"festival","auto","drop",8,96,24,25,1500,600,82,15},
  {"custom","auto","build",4,48,8,25,2000,800,80,10}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" auto";x.mode=bs->mode;
  x.situation=bs->situation;x.universes=std::clamp(bs->universes+variant,1,64);
  x.fixtures=bs->fixtures;x.strobe_fixtures=bs->strobe;
  x.frame_ms=std::clamp(bs->frame+variant*5,10,1000);
  x.dwell_ms=bs->dwell;x.fade_ms=bs->fade;
  x.cap_pct=std::clamp(bs->cap-variant*2,0,100);
  x.strobe_x10=bs->strobe_x10;
  x.confidence_pct=std::clamp(45+energy/2,0,100);
  x.crowd_pct=std::clamp(35+energy/2,0,100);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, director simulato da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&tg:x.tags)if(std::find(q.tags.begin(),q.tags.end(),tg)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(s.manual_takeover)score-=40;
  if(s.awaiting_director)score-=40;
  if(!s.safety_ok)score-=30;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "mode/situation scopo + tag preferiti + fit safety/energia simulata"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.manual_takeover?" manual_takeover":"")
  <<" mode "<<p.profile.mode<<" uni"<<p.profile.universes
  <<" state "<<s.state<<" section "<<s.active
  <<" fixtures_ready "<<s.fixtures_ready<<" safety_clamped "<<(s.safety_clamped?1:0)
  <<" takeover "<<(s.takeover?1:0)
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
  <<" envelope=universi 1..64, fixture 1..512, cap intensita/strobe<=3Hz safety19 director3, "
    "model only (nessun Director live, intent simulato, frame virtuale), "
    "intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(s.manual_takeover)return fail(e,"manual takeover: intent automode rifiutato");
 if(s.awaiting_director)return fail(e,"nessun director simulato: intent rifiutato");
 if(s.confidence_out_pct<q->min_confidence)return fail(e,"confidence sotto soglia: intent rifiutato");
 if(!s.safety_ok)return fail(e,"safety19 guard non verificato: intent rifiutato");
 staged_=std::string(id);log("stage-intent");return true;}
bool Registry::request_output(bool on,std::string*e)const{
 if(on)return fail(e,"output bloccato: demo mode, TX OFF (interlock)");
 return true;}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{
 auto rows=search(text,sort_idx,desc,tag,fav,locked);
 std::string o;o.reserve(256+rows.size()*520);
 char buf[1280];
 std::snprintf(buf,sizeof buf,
  "{\"txOff\":true,\"modelOnly\":true,\"count\":%zu,\"shown\":%zu,"
  "\"staged\":\"%s\",\"profiles\":[",
  profiles_.size(),rows.size(),jesc(staged_).c_str());
 o+=buf;
 for(size_t i=0;i<rows.size();i++){auto&x=rows[i];auto s=stats(x);
  if(i)o+=',';
  std::snprintf(buf,sizeof buf,
   "{\"id\":\"%s\",\"name\":\"%s\",\"kind\":\"%s\",\"mode\":\"%s\","
   "\"situation\":\"%s\",\"universes\":%d,\"fixtures\":%d,\"strobe_fixtures\":%d,"
   "\"frameMs\":%d,\"dwellMs\":%d,\"fadeMs\":%d,\"capPct\":%d,"
   "\"windowS\":%d,\"minConfidence\":%d,\"confidencePct\":%d,\"crowdPct\":%d,"
   "\"operatorFlag\":%d,\"directorPresent\":%d,\"strobeX10\":%d,\"outputEnabled\":%d,"
   "\"locked\":%s,\"favorite\":%s,\"note\":\"%s\",\"tags\":[",
   jesc(x.id).c_str(),jesc(x.name).c_str(),jesc(x.mode).c_str(),
   jesc(x.mode).c_str(),jesc(x.situation).c_str(),x.universes,x.fixtures,
   x.strobe_fixtures,x.frame_ms,x.dwell_ms,x.fade_ms,x.cap_pct,
   x.window_s,x.min_confidence,x.confidence_pct,x.crowd_pct,x.operator_flag,
   x.director_present,x.strobe_x10,x.output_enabled,
   x.locked?"true":"false",x.favorite?"true":"false",jesc(x.note).c_str());
  o+=buf;
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';o+='"';o+=jesc(x.tags[k]);o+='"';}
  std::snprintf(buf,sizeof buf,
   "],\"valid\":%s,\"state\":\"%s\",\"active\":\"%s\",\"code\":\"%s\","
   "\"fixturesReady\":%d,\"safetyClamped\":%s,\"awaitingDirector\":%s,"
   "\"manualTakeover\":%s,\"takeover\":%s,\"safetyOk\":%s,\"clampedFrames\":%d,\"confidenceOutPct\":%d,\"intensityPct\":%d,\"latencyUs\":%d,\"frames\":%d,"
   "\"warnings\":%d,\"score\":%d,\"grade\":\"%s\"}",
   s.valid?"true":"false",jesc(s.state).c_str(),jesc(s.active).c_str(),
   jesc(s.code).c_str(),s.fixtures_ready,s.safety_clamped?"true":"false",
   s.awaiting_director?"true":"false",s.manual_takeover?"true":"false",
   s.takeover?"true":"false",s.safety_ok?"true":"false",
   s.clamped_frames,s.confidence_out_pct,s.intensity_pct,s.latency_us,s.frames,
   s.warnings,s.score,s.grade.c_str());
  o+=buf;}
 o+="],\"templates\":[";
 for(size_t i=0;i<templates_.size();i++){if(i)o+=',';
  std::snprintf(buf,sizeof buf,"{\"id\":\"%s\",\"name\":\"%s\"}",
   jesc(templates_[i].id).c_str(),jesc(templates_[i].name).c_str());
  o+=buf;}
 o+="],\"savedSearches\":[";
 for(size_t i=0;i<saved_.size();i++){if(i)o+=',';o+='"';o+=jesc(saved_[i].first);o+='"';}
 o+="],\"diagnostics\":[";
 auto d=diagnostics();for(size_t i=0;i<d.size();i++){if(i)o+=',';o+='"';o+=jesc(d[i]);o+='"';}
 o+="],\"audit\":[";
 size_t start=audit_.size()>8?audit_.size()-8:0;
 for(size_t i=start;i<audit_.size();i++){if(i>start)o+=',';o+='"';o+=jesc(audit_[i]);o+='"';}
 o+="]}";return o;}
} // namespace lumen::automodepth

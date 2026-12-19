#include "lumen/binddepth/binddepth.hpp"
#include "lumen/convui/convui.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::binddepth {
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
bool binding_ok(std::string_view k){return k=="context"||k=="model"
 ||k=="signal"||k=="polling";}
bool page_ok(std::string_view k){return k=="live"||k=="programmer"
 ||k=="patch"||k=="audio"||k=="effects"||k=="stage"
 ||k=="console"||k=="settings";}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.binding)<<' '<<esc(x.page)
  <<' '<<x.models<<' '<<x.properties<<' '<<x.delegates<<' '<<x.refresh_ms
  <<' '<<x.debounce_ms<<' '<<x.batch_ms<<' '<<x.dirty_cap_pct
  <<' '<<x.history_s<<' '<<x.min_fresh_pct<<' '<<x.load_pct
  <<' '<<x.churn_pct<<' '<<x.frozen_flag<<' '<<x.source_present<<' '<<x.coalesce_x10
  <<' '<<x.output_enabled<<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(tags_str(x))<<' '<<esc(x.note);return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:23u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.binding=unesc(t[i++]);
 if(v1){x.models=std::stoi(t[i++]);x.properties=std::stoi(t[i++]);
  x.delegates=std::stoi(t[i++]);x.refresh_ms=std::stoi(t[i++]);return true;}
 x.page=unesc(t[i++]);x.models=std::stoi(t[i++]);x.properties=std::stoi(t[i++]);
 x.delegates=std::stoi(t[i++]);x.refresh_ms=std::stoi(t[i++]);
 x.debounce_ms=std::stoi(t[i++]);x.batch_ms=std::stoi(t[i++]);
 x.dirty_cap_pct=std::stoi(t[i++]);x.history_s=std::stoi(t[i++]);
 x.min_fresh_pct=std::stoi(t[i++]);x.load_pct=std::stoi(t[i++]);
 x.churn_pct=std::stoi(t[i++]);x.frozen_flag=std::stoi(t[i++]);
 x.source_present=std::stoi(t[i++]);x.coalesce_x10=std::stoi(t[i++]);
 x.output_enabled=std::stoi(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.binding+"|"+x.page
 +"|"+std::to_string(x.models)+"|"+std::to_string(x.properties)
 +"|"+std::to_string(x.delegates)+"|"+std::to_string(x.refresh_ms)+"|"+std::to_string(x.dirty_cap_pct)
 +"|"+std::to_string(x.coalesce_x10);}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 std::string key=x.binding+"|"+std::to_string(x.models)
  +"|"+std::to_string(x.properties)+"|"+std::to_string(x.delegates)
  +"|"+std::to_string(x.refresh_ms)+"|"+std::to_string(x.debounce_ms)
  +"|"+std::to_string(x.batch_ms)+"|"+std::to_string(x.dirty_cap_pct)
  +"|"+std::to_string(x.min_fresh_pct)
  +"|"+std::to_string(x.load_pct)+"|"+std::to_string(x.churn_pct)
  +"|"+std::to_string(x.frozen_flag)+"|"+std::to_string(x.source_present)
  +"|"+std::to_string(x.coalesce_x10)+"|"+std::to_string(x.output_enabled);
 auto hit=cache.find(key);if(hit!=cache.end())return hit->second;
 Stats s;
 // Deterministic binding simulation: 8 refresh ticks around the
 // simulated operating point (load/churn are simulated, no Qt
 // runtime measured here). Dirty share per tick is coalesced to
 // the dirty cap; latency is a budget estimate from models/
 // delegates/properties/batch. Frozen live values and a missing
 // core source make the profile not-ready; the convui diff guard
 // below must reject a staged change in those states.
 bool has_source=x.source_present!=0;
 s.awaiting_source=!has_source;
 s.frozen=(x.frozen_flag!=0);
 static const double kArc[8]={0.55,0.75,0.9,1.0,1.0,0.92,0.8,0.65};
 int coalesced_ticks=0,ticks=0;double peak_load=0,peak_dirty=0;
 if(has_source&&!s.frozen){
  for(int i=0;i<8;i++){ticks++;
   double load=std::clamp(x.load_pct*kArc[i],0.0,100.0);
   double churn=std::clamp(x.churn_pct*kArc[i],0.0,100.0);
   double raw_dirty=load*(0.6+churn/100.0);
   // Coalescing aggressiveness shrinks the effective dirty share.
   double eff_dirty=raw_dirty/(1.0+std::clamp(x.coalesce_x10,0,30)/50.0);
   double dirty=std::min(eff_dirty,double(std::clamp(x.dirty_cap_pct,0,100)));
   if(eff_dirty>x.dirty_cap_pct)coalesced_ticks++;
   peak_load=std::max(peak_load,load);
   peak_dirty=std::max(peak_dirty,dirty);}}
 s.frames=ticks;s.coalesced_frames=coalesced_ticks;
 s.coalesced=coalesced_ticks>0;
 s.load_peak_pct=int(std::lround(peak_load));
 s.dirty_peak_pct=int(std::lround(peak_dirty));
 s.latency_us=80+x.models*12+x.delegates*2+x.properties/4
             +x.batch_ms*10+x.debounce_ms;
 s.properties_ready=s.awaiting_source||s.frozen?0:x.properties;
 // Guard drill (convui diff card): a staged binding change is
 // accepted only when live and sourced; frozen/awaiting diffs
 // must be rejected, never silently accepted.
 {convui::Session sess(100);
  convui::DiffCard card;card.id=x.id.empty()?"profile":x.id;
  card.title="binding profile";card.summary=x.binding+"/"+x.page;
  card.before="current";card.after="staged";
  bool added=sess.add_diff(card);
  bool accept=!s.frozen&&has_source;
  bool resolved=added&&sess.resolve_diff(card.id,accept);
  bool state_ok=resolved&&sess.diffs().size()==1
    &&sess.diffs()[0].state==(accept?convui::DiffState::Accepted
                                     :convui::DiffState::Rejected);
  s.guard_ok=state_ok;}
 // Budget verified in simulation: dirty share never exceeds the
 // cap, estimated latency fits the refresh period, TX OFF.
 s.budget_ok=x.output_enabled==0&&s.dirty_peak_pct<=x.dirty_cap_pct
   &&s.latency_us<=x.refresh_ms*1000&&s.guard_ok;
 s.active=s.load_peak_pct>=75?"hot":s.load_peak_pct>=45?"warm"
   :s.load_peak_pct>=20?"cool":"idle";
 s.state=s.frozen?"frozen"
   :s.awaiting_source?"awaiting-source"
   :x.binding=="polling"?"polling":x.binding+"-bound";
 s.code=s.awaiting_source?"no-source"
   :s.coalesced?"coalesced":"live-values";
 s.warnings=0;
 if(x.refresh_ms>100)s.warnings++;
 if(x.debounce_ms<x.refresh_ms)s.warnings++;
 if(x.dirty_cap_pct>90)s.warnings++;
 if(x.coalesce_x10>20)s.warnings++;
 if(x.batch_ms==0)s.warnings++;
 s.valid=!s.awaiting_source&&!s.frozen&&ticks==8;
 double sc=100;
 if(s.frozen)sc-=55;
 if(s.awaiting_source)sc-=45;
 if(x.binding=="polling")sc-=10;  // periodic, not live
 if(x.binding=="context"&&x.models>32)sc-=5;
 if(x.dirty_cap_pct>90)sc-=12;else if(x.dirty_cap_pct>85)sc-=6;
 if(x.coalesce_x10>20)sc-=12;else if(x.coalesce_x10>10)sc-=5;
 if(x.refresh_ms>100)sc-=10;else if(x.refresh_ms>50)sc-=5;
 if(s.latency_us>2000)sc-=10;else if(s.latency_us>1000)sc-=5;
 if(x.debounce_ms<x.refresh_ms)sc-=8;
 if(x.min_fresh_pct>60)sc-=8;
 if(s.load_peak_pct<x.min_fresh_pct&&!s.awaiting_source)sc-=10;
 if(!s.budget_ok)sc-=25;
 sc-=std::min(15,s.warnings*3);
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,s);return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!binding_ok(x.binding))return fail(e,"binding sconosciuto (context/model/signal/polling)");
 if(!page_ok(x.page))return fail(e,"page sconosciuta (live/programmer/patch/audio/effects/stage/console/settings)");
 if(x.models<1||x.models>256)return fail(e,"modelli Qt fuori range 1..256");
 if(x.properties<1||x.properties>4096)return fail(e,"proprieta bound fuori range 1..4096");
 if(x.delegates<0||x.delegates>2047||x.delegates>=x.properties)
  return fail(e,"delegates fuori range 0..2047 e < proprieta");
 if(x.refresh_ms<16||x.refresh_ms>1000)return fail(e,"refresh fuori range 16ms..1s");
 if(x.debounce_ms<0||x.debounce_ms>5000)return fail(e,"debounce fuori range 0..5s");
 if(x.batch_ms<0||x.batch_ms>1000)return fail(e,"batch window fuori range 0..1s");
 if(x.dirty_cap_pct<0||x.dirty_cap_pct>100)return fail(e,"dirty cap fuori range 0..100");
 if(x.coalesce_x10<0||x.coalesce_x10>30)
  return fail(e,"coalescing fuori range 0..3.0");
 if(x.binding=="polling"&&x.refresh_ms<100)
  return fail(e,"polling: refresh minimo 100ms (niente polling a frame rate)");
 if(x.binding=="context"&&x.models>64)
  return fail(e,"context: max 64 context object (oltre usare model)");
 if(x.history_s<1||x.history_s>3600)return fail(e,"history live-value fuori range 1..3600s");
 if(x.min_fresh_pct<0||x.min_fresh_pct>100)return fail(e,"min freshness fuori range 0..100");
 if(x.load_pct<0||x.load_pct>100)return fail(e,"load simulato fuori range 0..100");
 if(x.churn_pct<0||x.churn_pct>100)return fail(e,"churn simulato fuori range 0..100");
 if((x.frozen_flag!=0&&x.frozen_flag!=1)||(x.source_present!=0&&x.source_present!=1))
  return fail(e,"flag frozen/source devono essere 0|1");
 if(x.output_enabled!=0)
  return fail(e,"output_enabled deve restare 0 (TX OFF interlock)");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="bind-live-context";a.name="Live context";
 a.binding="context";a.page="live";a.models=12;a.properties=240;
 a.delegates=80;a.refresh_ms=33;a.debounce_ms=50;a.batch_ms=16;
 a.dirty_cap_pct=80;a.coalesce_x10=10;a.load_pct=82;a.churn_pct=70;
 a.favorite=true;a.tags={"live","context"};
 a.note="seed etichettato demo, load/churn simulati";
 Profile b;b.id="bind-programmer-model";b.name="Programmer model";
 b.binding="model";b.page="programmer";b.models=24;b.properties=512;
 b.delegates=256;b.coalesce_x10=10;b.refresh_ms=50;b.debounce_ms=100;
 b.batch_ms=25;b.dirty_cap_pct=70;b.load_pct=55;b.churn_pct=40;
 b.tags={"programmer","model"};
 Profile c;c.id="bind-patch-polling";c.name="Patch polling";
 c.binding="polling";c.page="patch";c.models=8;c.properties=180;
 c.delegates=40;c.coalesce_x10=15;c.refresh_ms=250;c.debounce_ms=250;
 c.batch_ms=50;c.dirty_cap_pct=60;c.load_pct=35;c.churn_pct=20;
 c.tags={"patch","polling"};
 profiles_={a,b,c};
 Profile tt=a;tt.id="tpl-live";tt.name="Live context";templates_.push_back(tt);
 tt=b;tt.id="tpl-programmer";tt.name="Programmer model";templates_.push_back(tt);
 tt=c;tt.id="tpl-patch";tt.name="Patch polling";templates_.push_back(tt);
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
  else if(op=="models")delta(q->models,1,256);
  else if(op=="properties"){delta(q->properties,1,4096);
      if(q->delegates>=q->properties)q->delegates=q->properties-1;}
  else if(op=="delegates")delta(q->delegates,0,std::min(2047,q->properties-1));
  else if(op=="refresh")delta(q->refresh_ms,16,1000);
  else if(op=="debounce")delta(q->debounce_ms,0,5000);
  else if(op=="batch")delta(q->batch_ms,0,1000);
  else if(op=="dirtycap")delta(q->dirty_cap_pct,0,100);
  else if(op=="coalesce")delta(q->coalesce_x10,0,30);
  else if(op=="history")delta(q->history_s,1,3600);
  else if(op=="minfresh")delta(q->min_fresh_pct,0,100);
  else if(op=="load")delta(q->load_pct,0,100);
  else if(op=="churn")delta(q->churn_pct,0,100);
  else if(op=="binding"){ok=binding_ok(arg)&&q->binding!=arg;
      if(ok)q->binding=std::string(arg);}
  else if(op=="page"){ok=page_ok(arg)&&q->page!=arg;
      if(ok)q->page=std::string(arg);}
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
   std::string hay=lower(x.id+" "+x.name+" "+x.binding+" "+x.page+" "
                         +tags_str(x)+" "+x.note);
   if(hay.find(needle)==std::string::npos)continue;}
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].models;break;case 2:k=st.properties_ready;break;
    case 3:k=st.score;break;case 4:k=o[i].properties;break;
    case 5:k=o[i].refresh_ms;break;default:k=0;}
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
  if(s.frozen)o.push_back(x.id+": live values congelati (frozen), intent rifiutato");
  if(s.awaiting_source)o.push_back(x.id+": core source assente (awaiting-source)");
  if(x.binding=="polling")o.push_back(x.id+": polling periodico, non live");
  if(s.coalesced)o.push_back(x.id+": dirty coalescing attivo in simulazione");
  if(x.dirty_cap_pct>90)o.push_back(x.id+": dirty cap >90%");
  if(x.coalesce_x10>20)o.push_back(x.id+": coalescing >2.0 (valori live troppo appiattiti)");
  if(x.refresh_ms>100)o.push_back(x.id+": refresh >100ms");
  if(s.latency_us>2000)o.push_back(x.id+": latenza binding stimata >2ms");
  if(x.debounce_ms<x.refresh_ms)o.push_back(x.id+": debounce sotto refresh (notify storm)");
  if(s.load_peak_pct<x.min_fresh_pct&&!s.awaiting_source)o.push_back(x.id+": load sotto min-freshness");
  if(!s.budget_ok)o.push_back(x.id+": budget binding non verificato");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");
  if(!combos.insert(x.binding+"/"+x.page).second)o.push_back(x.id+": combo binding/page duplicata nel registry");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,binding,page,models,properties,delegates,refresh_ms,debounce_ms,batch_ms,dirty_cap_pct,state,active,properties_ready,coalesced,awaiting_source,guard_ok,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | binding | models | state | grade |\n|---|---|---|---|---|---|\n";
 else o<<"BIND REPORT (registry, intent only, simulated load/churn, "
         "live values model only, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[1024];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%s,%d,%d,%d,%d,%d,%d,%d,%s,%s,%d,%d,%d,%d,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.binding.c_str(),x.page.c_str(),
   x.models,x.properties,x.delegates,x.refresh_ms,x.debounce_ms,
   x.batch_ms,x.dirty_cap_pct,s.state.c_str(),s.active.c_str(),
   s.properties_ready,s.coalesced?1:0,s.awaiting_source?1:0,
   s.guard_ok?1:0,s.score,s.grade.c_str(),
   x.locked?1:0,x.favorite?1:0,tags_str(x).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %d | %s | %s |\n",
   x.id.c_str(),x.name.c_str(),x.binding.c_str(),x.models,
   s.state.c_str(),s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s binding=%s page=%s models%d properties=%d delegates=%d refreshMs=%d debounceMs=%d batchMs=%d dirtyCapPct=%d state=%s active=%s properties_ready=%d coalesced=%d awaitingSource=%d guard_ok=%d score=%d%s%s%s\n",
   x.id.c_str(),x.name.c_str(),x.binding.c_str(),x.page.c_str(),
   x.models,x.properties,x.delegates,x.refresh_ms,x.debounce_ms,
   x.batch_ms,x.dirty_cap_pct,s.state.c_str(),s.active.c_str(),
   s.properties_ready,s.coalesced?1:0,s.awaiting_source?1:0,
   s.guard_ok?1:0,s.score,s.grade.c_str(),
   x.locked?" locked":"",s.frozen?" FROZEN":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-BIND-2\n";
 o<<"safety txOff=1 intentOnly=1 modelOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-BIND-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-BIND-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-BIND-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-BIND-2"))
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
  o<<"\n"<<x.id<<" binding "<<x.binding<<" models"<<x.models
   <<" state "<<s.state<<" band "<<s.active
   <<" properties_ready "<<s.properties_ready<<" coalesced "<<(s.coalesced?1:0)
   <<" grade "<<s.grade<<(s.frozen?" frozen":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*binding,*page;int models,properties,delegates,refresh,debounce,batch,dirty,coalesce;};
 static const Base bases[]={
  {"live","context","live",12,240,80,33,50,16,80,10},
  {"programmer","model","programmer",24,512,256,50,100,25,70,10},
  {"patch","polling","patch",8,180,40,250,250,50,60,15},
  {"audio","signal","audio",16,320,96,33,40,16,75,10},
  {"effects","model","effects",20,448,192,40,80,20,75,12},
  {"stage","model","stage",18,384,160,50,100,25,70,10},
  {"console","context","console",10,200,64,33,50,16,80,10},
  {"settings","polling","settings",6,120,24,500,500,50,50,20}};
 const Base* bs=&bases[0];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" binding";x.binding=bs->binding;
  x.page=bs->page;x.models=std::clamp(bs->models+variant,1,256);
  x.properties=bs->properties;x.delegates=bs->delegates;
  x.refresh_ms=std::clamp(bs->refresh+variant*5,16,1000);
  x.debounce_ms=bs->debounce;x.batch_ms=bs->batch;
  x.dirty_cap_pct=std::clamp(bs->dirty-variant*2,0,100);
  x.coalesce_x10=bs->coalesce;
  x.load_pct=std::clamp(45+energy/2,0,100);
  x.churn_pct=std::clamp(35+energy/2,0,100);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, load/churn simulati da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&tg:x.tags)if(std::find(q.tags.begin(),q.tags.end(),tg)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(s.frozen)score-=40;
  if(s.awaiting_source)score-=40;
  if(!s.budget_ok)score-=30;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "binding/page scopo + tag preferiti + fit budget/load simulato"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.frozen?" frozen":"")
  <<" binding "<<p.profile.binding<<" models"<<p.profile.models
  <<" state "<<s.state<<" band "<<s.active
  <<" properties_ready "<<s.properties_ready<<" coalesced "<<(s.coalesced?1:0)
  <<" guard_ok "<<(s.guard_ok?1:0)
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
  <<" envelope=models 1..256, properties 1..4096, delegates<properties, "
    "dirty cap/coalescing, convui diff guard, model only (load/churn simulati, "
    "nessun Qt runtime misurato), intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(s.frozen)return fail(e,"live values frozen: intent binding rifiutato");
 if(s.awaiting_source)return fail(e,"core source assente: intent rifiutato");
 if(!s.budget_ok)return fail(e,"budget binding non verificato: intent rifiutato");
 staged_=std::string(id);log("stage-intent");return true;}
bool Registry::request_output(bool on,std::string*e)const{
 if(on)return fail(e,"output bloccato: demo binding, TX OFF (interlock)");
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
   "{\"id\":\"%s\",\"name\":\"%s\",\"kind\":\"%s\",\"binding\":\"%s\","
   "\"page\":\"%s\",\"models\":%d,\"properties\":%d,\"delegates\":%d,"
   "\"refreshMs\":%d,\"debounceMs\":%d,\"batchMs\":%d,\"dirtyCapPct\":%d,"
   "\"historyS\":%d,\"minFreshPct\":%d,\"loadPct\":%d,\"churnPct\":%d,"
   "\"frozenFlag\":%d,\"sourcePresent\":%d,\"coalesceX10\":%d,\"outputEnabled\":%d,"
   "\"locked\":%s,\"favorite\":%s,\"note\":\"%s\",\"tags\":[",
   jesc(x.id).c_str(),jesc(x.name).c_str(),jesc(x.binding).c_str(),
   jesc(x.binding).c_str(),jesc(x.page).c_str(),x.models,x.properties,
   x.delegates,x.refresh_ms,x.debounce_ms,x.batch_ms,x.dirty_cap_pct,
   x.history_s,x.min_fresh_pct,x.load_pct,x.churn_pct,x.frozen_flag,
   x.source_present,x.coalesce_x10,x.output_enabled,
   x.locked?"true":"false",x.favorite?"true":"false",jesc(x.note).c_str());
  o+=buf;
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';o+='"';o+=jesc(x.tags[k]);o+='"';}
  std::snprintf(buf,sizeof buf,
   "],\"valid\":%s,\"state\":\"%s\",\"active\":\"%s\",\"code\":\"%s\","
   "\"propertiesReady\":%d,\"coalesced\":%s,\"awaitingSource\":%s,"
   "\"frozen\":%s,\"guardOk\":%s,\"budgetOk\":%s,\"coalescedFrames\":%d,\"loadPeakPct\":%d,\"dirtyPeakPct\":%d,\"latencyUs\":%d,\"frames\":%d,"
   "\"warnings\":%d,\"score\":%d,\"grade\":\"%s\"}",
   s.valid?"true":"false",jesc(s.state).c_str(),jesc(s.active).c_str(),
   jesc(s.code).c_str(),s.properties_ready,s.coalesced?"true":"false",
   s.awaiting_source?"true":"false",s.frozen?"true":"false",
   s.guard_ok?"true":"false",s.budget_ok?"true":"false",
   s.coalesced_frames,s.load_peak_pct,s.dirty_peak_pct,s.latency_us,s.frames,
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
} // namespace lumen::binddepth

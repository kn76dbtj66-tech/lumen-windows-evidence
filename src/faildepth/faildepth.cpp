#include "lumen/faildepth/faildepth.hpp"
#include "lumen/hal4/failover.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::faildepth {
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
bool mode_ok(std::string_view k){return k=="revertive"||k=="nonrevertive"
 ||k=="pinned"||k=="manual";}
bool sync_ok(std::string_view k){return k=="make-before-break"
 ||k=="break-before-make";}
hal4::FailoverPolicy policy_of(const Profile&x){
 hal4::FailoverPolicy p;p.failAfterMs=x.fail_ms;
 p.immediateOnDisconnect=true;p.recoverAfterMs=x.recover_ms;
 p.cooldownMs=x.cooldown_ms;p.maxSwitchesPerWindow=x.max_switches;
 p.switchWindowMs=(std::int64_t)x.window_s*1000;
 p.revertive=(x.mode=="revertive"||x.mode=="pinned");
 p.minHealthScore=x.min_health;
 p.makeBeforeBreak=(x.sync=="make-before-break");return p;}
std::vector<hal4::FailoverCandidate> candidates_of(const Profile&x){
 std::vector<hal4::FailoverCandidate> c;
 for(int i=0;i<x.adapters;i++){hal4::FailoverCandidate k;
  k.adapterId="adapter-"+std::to_string(i);
  k.address=x.universe;
  k.role=(i==0)?hal2::RouteRole::Primary
    :(i<=x.backups)?hal2::RouteRole::Backup:hal2::RouteRole::Mirror;
  k.priority=x.adapters-i;k.routeEnabled=true;c.push_back(k);}
 return c;}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.mode)<<' '<<esc(x.sync)
  <<' '<<x.universe<<' '<<x.adapters<<' '<<x.backups<<' '<<x.fail_ms
  <<' '<<x.recover_ms<<' '<<x.cooldown_ms<<' '<<x.max_switches
  <<' '<<x.window_s<<' '<<x.min_health<<' '<<x.prim_health
  <<' '<<x.back_health<<' '<<x.prim_conn<<' '<<x.back_conn
  <<' '<<x.out_enabled<<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(tags_str(x))<<' '<<esc(x.note);return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:22u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.mode=unesc(t[i++]);
 if(v1){x.universe=std::stoi(t[i++]);x.adapters=std::stoi(t[i++]);
  x.backups=std::stoi(t[i++]);x.fail_ms=std::stoi(t[i++]);return true;}
 x.sync=unesc(t[i++]);x.universe=std::stoi(t[i++]);x.adapters=std::stoi(t[i++]);
 x.backups=std::stoi(t[i++]);x.fail_ms=std::stoi(t[i++]);
 x.recover_ms=std::stoi(t[i++]);x.cooldown_ms=std::stoi(t[i++]);
 x.max_switches=std::stoi(t[i++]);x.window_s=std::stoi(t[i++]);
 x.min_health=std::stoi(t[i++]);x.prim_health=std::stoi(t[i++]);
 x.back_health=std::stoi(t[i++]);x.prim_conn=std::stoi(t[i++]);
 x.back_conn=std::stoi(t[i++]);x.out_enabled=std::stoi(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.mode+"|"+x.sync
 +"|"+std::to_string(x.universe)+"|"+std::to_string(x.adapters)
 +"|"+std::to_string(x.backups)+"|"+std::to_string(x.fail_ms);}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 std::string key=x.mode+"|"+x.sync+"|"+std::to_string(x.universe)
  +"|"+std::to_string(x.adapters)+"|"+std::to_string(x.backups)
  +"|"+std::to_string(x.fail_ms)+"|"+std::to_string(x.recover_ms)
  +"|"+std::to_string(x.cooldown_ms)+"|"+std::to_string(x.max_switches)
  +"|"+std::to_string(x.window_s)+"|"+std::to_string(x.min_health)
  +"|"+std::to_string(x.prim_health)+"|"+std::to_string(x.back_health)
  +"|"+std::to_string(x.prim_conn)+"|"+std::to_string(x.back_conn)
  +"|"+std::to_string(x.out_enabled);
 auto hit=cache.find(key);if(hit!=cache.end())return hit->second;
 Stats s;auto pol=policy_of(x);auto cands=candidates_of(x);
 auto issues=hal4::validatePolicy(pol);
 auto cissues=hal4::validateCandidates(x.universe,cands);
 s.warnings=(int)issues.size()+(int)cissues.size();
 hal4::FailoverGroup g(x.universe,cands,pol);
 s.redundant=g.hasRedundancy();
 if(x.mode=="pinned")g.pin("adapter-0",0);
 auto obs=[&](bool prim_conn){
  std::map<std::string,hal4::CandidateObservation> m;
  for(int i=0;i<x.adapters;i++){hal4::CandidateObservation o;
   o.adapterId="adapter-"+std::to_string(i);
   o.connected=(i==0)?prim_conn:(x.back_conn!=0);
   o.outputEnabled=(x.out_enabled!=0);
   o.healthScore=(i==0)?x.prim_health:x.back_health;
   o.health=!o.connected?hal4::HealthState::Offline
     :(o.healthScore>=70?hal4::HealthState::Healthy
       :o.healthScore>=x.min_health?hal4::HealthState::Degraded
       :hal4::HealthState::Critical);
   m[o.adapterId]=o;}
  return m;};
 auto d=g.observe(obs(x.prim_conn!=0),0);
 // Deterministic failure drill: primary drops, emergency path must
 // land on an eligible backup (advisory decision only, TX OFF).
 if(x.prim_conn&&x.backups>0){
  auto d2=g.observe(obs(false),1000);
  s.emergency_switch=d2.switched&&d2.emergency;
  if(d2.activeAdapterId)s.active=*d2.activeAdapterId;
  s.switches=(int)g.switchCount();
  if(!s.emergency_switch&&d.activeAdapterId)s.active=*d.activeAdapterId;
 }else if(d.activeAdapterId)s.active=*d.activeAdapterId;
 s.state=hal4::failoverStateName(d.state);s.code=d.code;
 s.awaiting_enable=d.awaitingEnable;s.damped=d.damped;
 s.all_down=(d.state==hal4::FailoverState::AllDown
             ||d.state==hal4::FailoverState::NoCandidate);
 for(auto&v:d.verdicts)if(v.eligible)s.eligible++;
 s.valid=!s.all_down&&s.eligible>0;
 double sc=100;
 if(s.all_down)sc-=60;
 if(!s.redundant)sc-=25;
 if(x.backups==0)sc-=15;
 if(s.awaiting_enable)sc-=5;  // safe default, operator enable pending
 if(x.fail_ms>5000)sc-=10;else if(x.fail_ms>2000)sc-=5;
 if(x.cooldown_ms<1000)sc-=8;
 if(x.max_switches>16)sc-=8;
 if(x.min_health<20)sc-=8;
 if(x.prim_health<x.min_health)sc-=15;
 if(x.backups>0&&x.back_health<x.min_health)sc-=15;
 if(x.prim_conn&&x.backups>0&&!s.emergency_switch&&x.back_conn)sc-=15;
 sc-=std::min(15,s.warnings*3);
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,s);return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!mode_ok(x.mode))return fail(e,"mode sconosciuta (revertive/nonrevertive/pinned/manual)");
 if(!sync_ok(x.sync))return fail(e,"sync sconosciuta (make-before-break/break-before-make)");
 if(x.universe<1||x.universe>256)return fail(e,"universo fuori range 1..256");
 if(x.adapters<1||x.adapters>8)return fail(e,"adapter fuori range 1..8");
 if(x.backups<0||x.backups>7||x.backups>=x.adapters)
  return fail(e,"backup fuori range 0..7 e < adapter");
 if(x.fail_ms<0||x.fail_ms>60000)return fail(e,"fail debounce fuori range 0..60s");
 if(x.recover_ms<0||x.recover_ms>120000)return fail(e,"recover hold fuori range 0..120s");
 if(x.cooldown_ms<0||x.cooldown_ms>300000)return fail(e,"cooldown fuori range 0..300s");
 if(x.max_switches<1||x.max_switches>64)return fail(e,"max switch fuori range 1..64");
 if(x.window_s<1||x.window_s>3600)return fail(e,"finestra flap fuori range 1..3600s");
 if(x.min_health<0||x.min_health>100)return fail(e,"min health fuori range 0..100");
 if(x.prim_health<0||x.prim_health>100)return fail(e,"primary health fuori range 0..100");
 if(x.back_health<0||x.back_health>100)return fail(e,"backup health fuori range 0..100");
 if((x.prim_conn!=0&&x.prim_conn!=1)||(x.back_conn!=0&&x.back_conn!=1)
    ||(x.out_enabled!=0&&x.out_enabled!=1))
  return fail(e,"flag conn/enabled devono essere 0|1");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 auto issues=hal4::validatePolicy(policy_of(x));
 if(hal2::hasErrors(issues))return fail(e,"policy hal4 non valida");
 return true;}
Registry::Registry(){
 Profile a;a.id="fail-ab-concert";a.name="A/B concerto U1";
 a.mode="revertive";a.universe=1;a.adapters=2;a.backups=1;
 a.favorite=true;a.tags={"concert","ab"};
 a.note="seed etichettato demo, advisory only";
 Profile b;b.id="fail-theatre-pinned";b.name="Teatro pinned U2";
 b.mode="pinned";b.universe=2;b.adapters=3;b.backups=2;
 b.fail_ms=1000;b.recover_ms=10000;b.tags={"theatre","pinned"};
 Profile c;c.id="fail-club-manual";c.name="Club manual U3";
 c.mode="manual";c.sync="break-before-make";c.universe=3;
 c.adapters=2;c.backups=1;c.cooldown_ms=5000;c.tags={"club","manual"};
 profiles_={a,b,c};
 Profile t=a;t.id="tpl-concert";t.name="Concert A/B";templates_.push_back(t);
 t=b;t.id="tpl-theatre";t.name="Theatre pinned";templates_.push_back(t);
 t=c;t.id="tpl-club";t.name="Club manual";templates_.push_back(t);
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
  else if(op=="universe")delta(q->universe,1,256);
  else if(op=="adapters"){delta(q->adapters,1,8);
      if(q->backups>=q->adapters)q->backups=q->adapters-1;}
  else if(op=="backups")delta(q->backups,0,std::min(7,q->adapters-1));
  else if(op=="fail")delta(q->fail_ms,0,60000);
  else if(op=="recover")delta(q->recover_ms,0,120000);
  else if(op=="cooldown")delta(q->cooldown_ms,0,300000);
  else if(op=="switches")delta(q->max_switches,1,64);
  else if(op=="window")delta(q->window_s,1,3600);
  else if(op=="minhealth")delta(q->min_health,0,100);
  else if(op=="primhealth")delta(q->prim_health,0,100);
  else if(op=="backhealth")delta(q->back_health,0,100);
  else if(op=="mode"){ok=mode_ok(arg)&&q->mode!=arg;
      if(ok)q->mode=std::string(arg);}
  else if(op=="sync"){ok=sync_ok(arg)&&q->sync!=arg;
      if(ok)q->sync=std::string(arg);}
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
   std::string hay=lower(x.id+" "+x.name+" "+x.mode+" "+x.sync+" "
                         +tags_str(x)+" "+x.note);
   if(hay.find(needle)==std::string::npos)continue;}
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].universe;break;case 2:k=st.eligible;break;
    case 3:k=st.score;break;case 4:k=o[i].adapters;break;
    case 5:k=o[i].fail_ms;break;default:k=0;}
   keys.emplace_back(k,i);}
  std::sort(keys.begin(),keys.end(),[&](auto&a,auto&b){
   return desc?a.first>b.first:a.first<b.first;});
  std::vector<Profile> sorted;sorted.reserve(o.size());
  for(auto&k:keys)sorted.push_back(o[k.second]);
  o=std::move(sorted);}
 else if(desc)std::reverse(o.begin(),o.end());
 return o;}
std::vector<std::string> Registry::diagnostics()const{std::vector<std::string>o;
 std::set<std::string> names;std::set<int> universes;
 for(auto&x:profiles_){auto s=stats(x);
  if(s.all_down)o.push_back(x.id+": nessun carrier eleggibile (all-down)");
  if(!s.redundant)o.push_back(x.id+": nessuna ridondanza (single point of failure)");
  if(s.awaiting_enable)o.push_back(x.id+": carrier output OFF, awaiting operator enable");
  if(x.fail_ms>5000)o.push_back(x.id+": debounce fail >5s");
  if(x.cooldown_ms<1000)o.push_back(x.id+": cooldown <1s, rischio flap");
  if(x.max_switches>16)o.push_back(x.id+": budget switch alto, damping debole");
  if(x.prim_health<x.min_health)o.push_back(x.id+": primary sotto min health");
  if(x.backups>0&&x.back_health<x.min_health)o.push_back(x.id+": backup sotto min health");
  if(!x.prim_conn)o.push_back(x.id+": primary simulato disconnesso");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");
  if(!universes.insert(x.universe).second)o.push_back(x.id+": universo duplicato nel registry");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,mode,sync,universe,adapters,backups,fail_ms,recover_ms,cooldown_ms,max_switches,state,active,eligible,redundant,awaiting_enable,emergency_switch,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | mode | universe | state | grade |\n|---|---|---|---|---|---|\n";
 else o<<"FAILOVER REPORT (registry, intent only, advisory only "
         "no output enable claim, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[1024];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%s,%d,%d,%d,%d,%d,%d,%d,%s,%s,%d,%d,%d,%d,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.mode.c_str(),x.sync.c_str(),
   x.universe,x.adapters,x.backups,x.fail_ms,x.recover_ms,
   x.cooldown_ms,x.max_switches,s.state.c_str(),s.active.c_str(),
   s.eligible,s.redundant?1:0,s.awaiting_enable?1:0,
   s.emergency_switch?1:0,s.score,s.grade.c_str(),
   x.locked?1:0,x.favorite?1:0,tags_str(x).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %d | %s | %s |\n",
   x.id.c_str(),x.name.c_str(),x.mode.c_str(),x.universe,
   s.state.c_str(),s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s mode=%s sync=%s U%d adapters=%d backups=%d failMs=%d recoverMs=%d cooldownMs=%d maxSwitches=%d state=%s active=%s eligible=%d redundant=%d awaitingEnable=%d emergencySwitch=%d score=%d%s%s%s\n",
   x.id.c_str(),x.name.c_str(),x.mode.c_str(),x.sync.c_str(),
   x.universe,x.adapters,x.backups,x.fail_ms,x.recover_ms,
   x.cooldown_ms,x.max_switches,s.state.c_str(),s.active.c_str(),
   s.eligible,s.redundant?1:0,s.awaiting_enable?1:0,
   s.emergency_switch?1:0,s.score,s.grade.c_str(),
   x.locked?" locked":"",s.all_down?" ALL-DOWN":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-FAIL-2\n";
 o<<"safety txOff=1 intentOnly=1 advisoryOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-FAIL-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-FAIL-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-FAIL-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-FAIL-2"))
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
  <<" advisoryOnly=1 txOff=1";
 for(auto&x:profiles_){auto s=stats(x);
  o<<"\n"<<x.id<<" mode "<<x.mode<<" U"<<x.universe
   <<" state "<<s.state<<" active "<<s.active
   <<" eligible "<<s.eligible<<" redundant "<<(s.redundant?1:0)
   <<" grade "<<s.grade<<(s.all_down?" all-down":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*mode,*sync;int adapters,backups,fail,recover,cooldown;};
 static const Base bases[]={
  {"concert","revertive","make-before-break",2,1,500,5000,10000},
  {"theatre","pinned","make-before-break",3,2,1000,10000,15000},
  {"club","manual","break-before-make",2,1,300,3000,5000},
  {"broadcast","revertive","make-before-break",4,3,250,8000,20000},
  {"corporate","nonrevertive","make-before-break",2,1,1000,10000,30000},
  {"worship","revertive","make-before-break",2,1,750,6000,12000},
  {"festival","revertive","make-before-break",3,2,400,4000,8000},
  {"custom","revertive","make-before-break",2,1,500,5000,10000}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 int used_universe=1;
 for(auto&q:profiles_)used_universe=std::max(used_universe,q.universe+1);
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" failover";x.mode=bs->mode;
  x.sync=bs->sync;x.universe=std::clamp(used_universe+variant,1,256);
  x.adapters=bs->adapters;x.backups=bs->backups;
  x.fail_ms=std::clamp(bs->fail+variant*100,0,60000);
  x.recover_ms=bs->recover;x.cooldown_ms=bs->cooldown;
  x.prim_health=std::clamp(70+energy/3,0,100);
  x.back_health=std::clamp(65+energy/3,0,100);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, advisory da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&t:x.tags)if(std::find(q.tags.begin(),q.tags.end(),t)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(s.all_down)score-=40;
  if(!s.redundant)score-=20;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "mode/sync scopo + tag preferiti + fit ridondanza/health"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.all_down?" all-down":"")
  <<" mode "<<p.profile.mode<<" U"<<p.profile.universe
  <<" state "<<s.state<<" active "<<s.active
  <<" eligible "<<s.eligible<<" redundant "<<(s.redundant?1:0)
  <<" emergencySwitch "<<(s.emergency_switch?1:0)
  <<" grade "<<s.grade<<" score "<<p.score
  <<" advisoryOnly=1 txOff=1";return o.str();}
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
  <<" envelope=universo 1..256, adapter 1..8, debounce/cooldown policy hal4, "
    "advisory only (output mai abilitato qui), "
    "intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(s.all_down)return fail(e,"nessun carrier eleggibile: intent rifiutato");
 if(!s.redundant)return fail(e,"nessuna ridondanza: intent rifiutato");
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
  "{\"txOff\":true,\"advisoryOnly\":true,\"count\":%zu,\"shown\":%zu,"
  "\"staged\":\"%s\",\"profiles\":[",
  profiles_.size(),rows.size(),jesc(staged_).c_str());
 o+=buf;
 for(size_t i=0;i<rows.size();i++){auto&x=rows[i];auto s=stats(x);
  if(i)o+=',';
  std::snprintf(buf,sizeof buf,
   "{\"id\":\"%s\",\"name\":\"%s\",\"kind\":\"%s\",\"mode\":\"%s\","
   "\"sync\":\"%s\",\"universe\":%d,\"adapters\":%d,\"backups\":%d,"
   "\"failMs\":%d,\"recoverMs\":%d,\"cooldownMs\":%d,\"maxSwitches\":%d,"
   "\"windowS\":%d,\"minHealth\":%d,\"primHealth\":%d,\"backHealth\":%d,"
   "\"primConn\":%d,\"backConn\":%d,\"outEnabled\":%d,"
   "\"locked\":%s,\"favorite\":%s,\"note\":\"%s\",\"tags\":[",
   jesc(x.id).c_str(),jesc(x.name).c_str(),jesc(x.mode).c_str(),
   jesc(x.mode).c_str(),jesc(x.sync).c_str(),x.universe,x.adapters,
   x.backups,x.fail_ms,x.recover_ms,x.cooldown_ms,x.max_switches,
   x.window_s,x.min_health,x.prim_health,x.back_health,x.prim_conn,
   x.back_conn,x.out_enabled,
   x.locked?"true":"false",x.favorite?"true":"false",jesc(x.note).c_str());
  o+=buf;
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';o+='"';o+=jesc(x.tags[k]);o+='"';}
  std::snprintf(buf,sizeof buf,
   "],\"valid\":%s,\"state\":\"%s\",\"active\":\"%s\",\"code\":\"%s\","
   "\"eligible\":%d,\"redundant\":%s,\"awaitingEnable\":%s,"
   "\"allDown\":%s,\"emergencySwitch\":%s,\"damped\":%s,\"switches\":%d,"
   "\"warnings\":%d,\"score\":%d,\"grade\":\"%s\"}",
   s.valid?"true":"false",jesc(s.state).c_str(),jesc(s.active).c_str(),
   jesc(s.code).c_str(),s.eligible,s.redundant?"true":"false",
   s.awaiting_enable?"true":"false",s.all_down?"true":"false",
   s.emergency_switch?"true":"false",s.damped?"true":"false",
   s.switches,s.warnings,s.score,s.grade.c_str());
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
} // namespace lumen::faildepth

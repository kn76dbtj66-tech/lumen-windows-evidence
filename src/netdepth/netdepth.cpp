#include "lumen/netdepth/netdepth.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::netdepth {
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
bool topology_ok(std::string_view k){return k=="star"||k=="mesh"
 ||k=="ring"||k=="chain";}
bool policy_ok(std::string_view k){return k=="reject"||k=="last-writer"
 ||k=="merge"||k=="queue";}
const int kHeartbeat[]={250,500,1000,2000,5000,10000,15000,30000};
bool heartbeat_ok(int r){for(int v:kHeartbeat)if(v==r)return true;return false;}
int snap_heartbeat(int r,int steps){int i=2;for(int k=0;k<8;k++)if(kHeartbeat[k]==r)i=k;
 return kHeartbeat[std::clamp(i+steps,0,7)];}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.topology)<<' '<<esc(x.conflict_policy)
  <<' '<<x.operators<<' '<<x.heartbeat_ms<<' '<<x.lock_ttl_s<<' '<<x.redundancy
  <<' '<<x.retry_max<<' '<<x.backoff_max_s<<' '<<x.sync_interval_s
  <<' '<<x.admins<<' '<<x.loss_pct<<' '<<x.bandwidth_pct
  <<' '<<x.link_quality_pct<<' '<<x.auth_flag<<' '<<x.transport_present
  <<' '<<x.encryption_flag<<' '<<x.output_enabled
  <<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(tags_str(x))<<' '<<esc(x.note);return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:23u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.topology=unesc(t[i++]);
 if(v1){x.operators=std::stoi(t[i++]);x.heartbeat_ms=std::stoi(t[i++]);
  x.lock_ttl_s=std::stoi(t[i++]);x.redundancy=std::stoi(t[i++]);return true;}
 x.conflict_policy=unesc(t[i++]);x.operators=std::stoi(t[i++]);
 x.heartbeat_ms=std::stoi(t[i++]);x.lock_ttl_s=std::stoi(t[i++]);
 x.redundancy=std::stoi(t[i++]);x.retry_max=std::stoi(t[i++]);
 x.backoff_max_s=std::stoi(t[i++]);x.sync_interval_s=std::stoi(t[i++]);
 x.admins=std::stoi(t[i++]);x.loss_pct=std::stoi(t[i++]);
 x.bandwidth_pct=std::stoi(t[i++]);x.link_quality_pct=std::stoi(t[i++]);
 x.auth_flag=std::stoi(t[i++]);x.transport_present=std::stoi(t[i++]);
 x.encryption_flag=std::stoi(t[i++]);x.output_enabled=std::stoi(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.topology+"|"+x.conflict_policy
 +"|"+std::to_string(x.operators)+"|"+std::to_string(x.heartbeat_ms)
 +"|"+std::to_string(x.lock_ttl_s)+"|"+std::to_string(x.redundancy)
 +"|"+std::to_string(x.encryption_flag);}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 std::string key=x.topology+"|"+x.conflict_policy+"|"+std::to_string(x.operators)
  +"|"+std::to_string(x.heartbeat_ms)+"|"+std::to_string(x.lock_ttl_s)
  +"|"+std::to_string(x.redundancy)+"|"+std::to_string(x.retry_max)
  +"|"+std::to_string(x.backoff_max_s)+"|"+std::to_string(x.sync_interval_s)
  +"|"+std::to_string(x.admins)+"|"+std::to_string(x.loss_pct)
  +"|"+std::to_string(x.bandwidth_pct)+"|"+std::to_string(x.link_quality_pct)
  +"|"+std::to_string(x.auth_flag)+"|"+std::to_string(x.transport_present)
  +"|"+std::to_string(x.encryption_flag)+"|"+std::to_string(x.output_enabled);
 auto hit=cache.find(key);if(hit!=cache.end())return hit->second;
 Stats s;
 // Deterministic session model over the declared profile only: no
 // socket opened, no operator joined, no auth/crypto performed, no
 // live state read. Quorum: star hub decides alone (1), mesh/ring
 // majority, chain needs every operator. Presence coverage from
 // heartbeat detections inside the lock TTL window.
 bool has_transport=x.transport_present!=0;
 s.awaiting_transport=!has_transport;
 s.unauth_blocked=(x.auth_flag==0&&x.operators>1);
 if(x.topology=="star")s.quorum=1;
 else if(x.topology=="chain")s.quorum=std::max(0,x.operators);
 else s.quorum=std::max(0,x.operators)/2+1;
 s.effective_operators=int(std::lround(
   std::max(0,x.operators)*(100-std::clamp(x.loss_pct,0,100))/100.0));
 s.lock_capacity=std::max(0,x.operators)*(std::max(0,x.admins)+1)*8;
 s.active=x.conflict_policy;
 double detections=x.heartbeat_ms>0
   ?double(x.lock_ttl_s)*1000.0/x.heartbeat_ms:0;
 s.presence_pct=int(std::clamp(std::lround(detections*10.0),0L,100L));
 // degraded = simulated loss/presence below quorum needs.
 s.degraded=x.loss_pct>10||s.effective_operators<s.quorum
   ||s.presence_pct<50;
 // Message estimate: presence heartbeats + redundant state sync.
 double msgs=std::max(0,x.operators)*1000.0/std::max(1,x.heartbeat_ms)
   +double(std::max(0,x.operators))*std::max(1,x.redundancy)
     *60.0/std::max(1,x.sync_interval_s);
 s.msgs_per_s=int(std::lround(msgs));
 s.bandwidth_kbps=int(std::lround(msgs*(x.encryption_flag?2.0:1.0)
   *(x.topology=="mesh"?std::max(1,x.operators/2):1)));
 double base_us=x.topology=="star"?800:x.topology=="mesh"?1500
   :x.topology=="ring"?300.0*std::max(1,x.operators)
   :500.0*std::max(1,x.operators);
 s.sync_latency_us=int(std::lround(base_us
   *(100+2*std::clamp(x.loss_pct,0,100)+std::clamp(x.bandwidth_pct,0,100))/100.0
   +x.retry_max*50));
 s.state_kb=std::max(0,x.operators)*4+s.lock_capacity/8;
 s.load_pct=std::clamp(x.bandwidth_pct+x.operators/2
   +(s.sync_latency_us>10000?10:0),0,100);
 s.session_ok=has_transport&&!s.unauth_blocked&&x.operators>=1;
 s.safety_ok=s.session_ok&&x.output_enabled==0&&x.admins>=1
   &&x.link_quality_pct>=50&&s.sync_latency_us<=10000;
 s.state=s.unauth_blocked?"unauth-blocked"
   :s.awaiting_transport?"awaiting-transport"
   :s.degraded?"degraded":"ready";
 s.code=s.awaiting_transport?"no-transport"
   :s.unauth_blocked?"unauth"
   :s.degraded?"session-degraded":"simulated-only";
 s.warnings=0;
 if(s.degraded)s.warnings++;
 if(x.heartbeat_ms>5000)s.warnings++;
 if(s.sync_latency_us>10000)s.warnings++;
 if(s.presence_pct<50)s.warnings++;
 if(x.bandwidth_pct>85)s.warnings++;
 if(x.admins==0)s.warnings++;
 if(x.loss_pct>20)s.warnings++;
 if(x.encryption_flag==0&&x.operators>1)s.warnings++;
 if(x.conflict_policy=="last-writer")s.warnings++;
 if(x.redundancy==1&&x.operators>4)s.warnings++;
 s.valid=s.session_ok;
 double sc=100;
 if(s.unauth_blocked)sc-=55;
 if(s.awaiting_transport)sc-=45;
 if(s.degraded)sc-=10;
 if(s.presence_pct<50)sc-=10;else if(s.presence_pct<80)sc-=5;
 if(s.sync_latency_us>10000)sc-=15;else if(s.sync_latency_us>5000)sc-=5;
 if(x.link_quality_pct<50)sc-=12;
 if(x.bandwidth_pct>85)sc-=10;else if(x.bandwidth_pct>70)sc-=5;
 if(x.admins==0)sc-=4;
 if(!s.safety_ok)sc-=20;
 sc-=std::min(15,s.warnings*3);
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,s);return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!topology_ok(x.topology))return fail(e,"topology sconosciuta (star/mesh/ring/chain)");
 if(!policy_ok(x.conflict_policy))
  return fail(e,"policy sconosciuta (reject/merge/queue/last-writer)");
 if(x.operators<1||x.operators>64)return fail(e,"operatori fuori range 1..64");
 if(!heartbeat_ok(x.heartbeat_ms))
  return fail(e,"heartbeat fuori set dichiarato (250,500,1000,2000,5000,10000,15000,30000 ms)");
 if(x.lock_ttl_s<5||x.lock_ttl_s>300)
  return fail(e,"lock TTL fuori range 5..300 s");
 if(x.redundancy<1||x.redundancy>4)return fail(e,"ridondanza fuori range 1..4");
 if(x.retry_max<0||x.retry_max>7)return fail(e,"retry fuori range 0..7");
 if(x.backoff_max_s<1||x.backoff_max_s>64
    ||(x.backoff_max_s&(x.backoff_max_s-1))!=0)
  return fail(e,"backoff max fuori range 1..64 o non potenza di due");
 if(x.sync_interval_s<1||x.sync_interval_s>60)return fail(e,"sync interval fuori range 1..60 s");
 if(x.admins<0||x.admins>8)return fail(e,"admin fuori range 0..8");
 if(x.admins>x.operators)return fail(e,"admin > operatori nel modello registry");
 if(x.loss_pct<0||x.loss_pct>80)return fail(e,"loss simulata fuori range 0..80");
 if(x.bandwidth_pct<0||x.bandwidth_pct>100)return fail(e,"carico link simulato fuori range 0..100");
 if(x.link_quality_pct<0||x.link_quality_pct>100)
  return fail(e,"qualita link simulata fuori range 0..100");
 if((x.auth_flag!=0&&x.auth_flag!=1)
    ||(x.transport_present!=0&&x.transport_present!=1)
    ||(x.encryption_flag!=0&&x.encryption_flag!=1))
  return fail(e,"flag auth/transport/encryption devono essere 0|1");
 if(x.topology=="mesh"&&x.operators>16)
  return fail(e,"mesh: max 16 operatori nel modello registry");
 if((x.topology=="chain"||x.topology=="ring")&&x.redundancy>2)
  return fail(e,"chain/ring: ridondanza max 2 nel modello registry");
 if(x.conflict_policy=="last-writer"&&x.operators>4)
  return fail(e,"last-writer: max 4 operatori nel modello registry");
 if(x.encryption_flag==1&&x.auth_flag==0)
  return fail(e,"encryption dichiarata richiede auth nel modello registry");
 if(x.output_enabled!=0)
  return fail(e,"output_enabled deve restare 0 (TX OFF interlock)");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="net-star-concert";a.name="Concerto star 4 op";
 a.topology="star";a.conflict_policy="reject";a.operators=4;a.heartbeat_ms=1000;
 a.lock_ttl_s=30;a.redundancy=2;a.retry_max=3;a.backoff_max_s=8;
 a.sync_interval_s=5;a.admins=1;a.loss_pct=2;
 a.bandwidth_pct=35;a.link_quality_pct=90;
 a.favorite=true;a.tags={"concert","star"};
 a.note="seed etichettato demo, sessione simulata nessun trasporto reale";
 Profile b;b.id="net-mesh-theatre";b.name="Teatro mesh 8 op";
 b.topology="mesh";b.conflict_policy="merge";b.operators=8;b.heartbeat_ms=500;
 b.lock_ttl_s=60;b.redundancy=3;b.retry_max=4;b.backoff_max_s=16;
 b.sync_interval_s=3;b.admins=2;b.loss_pct=3;
 b.bandwidth_pct=45;b.link_quality_pct=88;
 b.tags={"theatre","mesh"};
 Profile c;c.id="net-chain-club";c.name="Club chain 3 op";
 c.topology="chain";c.conflict_policy="last-writer";c.operators=3;c.heartbeat_ms=2000;
 c.lock_ttl_s=15;c.redundancy=1;c.retry_max=2;c.backoff_max_s=4;
 c.sync_interval_s=10;c.admins=1;c.loss_pct=8;
 c.encryption_flag=0;c.bandwidth_pct=55;c.link_quality_pct=70;
 c.tags={"club","chain"};
 profiles_={a,b,c};
 Profile tt=a;tt.id="tpl-concert";tt.name="Concert session";templates_.push_back(tt);
 tt=b;tt.id="tpl-theatre";tt.name="Theatre session";templates_.push_back(tt);
 tt=c;tt.id="tpl-club";tt.name="Club session";templates_.push_back(tt);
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
  else if(op=="operators")delta(q->operators,1,64);
  else if(op=="heartbeat"){int v=snap_heartbeat(q->heartbeat_ms,num);
      ok=v!=q->heartbeat_ms;q->heartbeat_ms=v;}
  else if(op=="lockttl")delta(q->lock_ttl_s,5,300);
  else if(op=="redundancy")delta(q->redundancy,1,4);
  else if(op=="retries")delta(q->retry_max,0,7);
  else if(op=="backoff"){int v=q->backoff_max_s;for(int k=0;k<num;k++)v*=2;for(int k=0;k<-num;k++)v/=2;v=std::clamp(v,1,64);ok=v!=q->backoff_max_s;q->backoff_max_s=v;}
  else if(op=="sync")delta(q->sync_interval_s,1,60);
  else if(op=="admins")delta(q->admins,0,8);
  else if(op=="loss")delta(q->loss_pct,0,80);
  else if(op=="bandwidth")delta(q->bandwidth_pct,0,100);
  else if(op=="linkquality")delta(q->link_quality_pct,0,100);
  else if(op=="topology"){Profile cand=*q;cand.topology=std::string(arg);
      ok=topology_ok(arg)&&q->topology!=arg&&validate(cand);
      if(ok)q->topology=std::string(arg);}
  else if(op=="policy"){Profile cand=*q;cand.conflict_policy=std::string(arg);
      ok=policy_ok(arg)&&q->conflict_policy!=arg&&validate(cand);
      if(ok)q->conflict_policy=std::string(arg);}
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
   std::string hay=lower(x.id+" "+x.name+" "+x.topology+" "+x.conflict_policy+" "
                         +tags_str(x)+" "+x.note);
   if(hay.find(needle)==std::string::npos)continue;}
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].operators;break;case 2:k=st.quorum;break;
    case 3:k=st.score;break;case 4:k=o[i].heartbeat_ms;break;
    case 5:k=st.sync_latency_us;break;default:k=0;}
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
  if(s.unauth_blocked)o.push_back(x.id+": auth non dichiarata con >1 operatore (intent bloccato)");
  if(s.awaiting_transport)o.push_back(x.id+": nessun trasporto simulato (awaiting-transport)");
  if(s.degraded)o.push_back(x.id+": sessione degradata (loss/presence/quorum simulati)");
  if(x.heartbeat_ms>5000)o.push_back(x.id+": heartbeat >5s (presence lenta)");
  if(s.sync_latency_us>10000)o.push_back(x.id+": latenza sync stimata >10ms");
  if(s.presence_pct<50)o.push_back(x.id+": presence coverage <50%");
  if(x.bandwidth_pct>85)o.push_back(x.id+": carico link simulato >85%");
  if(x.admins==0)o.push_back(x.id+": nessun admin dichiarato");
  if(x.link_quality_pct<50)o.push_back(x.id+": qualita link <50% (stage bloccato)");
  if(!s.safety_ok)o.push_back(x.id+": safety gate sessione non verificato");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");
  if(!combos.insert(x.topology+"/"+x.conflict_policy+"/"+std::to_string(x.operators)).second)
   o.push_back(x.id+": combo topology/policy/operatori duplicata nel registry");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,topology,policy,operators,heartbeat_ms,lock_ttl_s,redundancy,retry_max,backoff_max_s,state,active,quorum,degraded,awaiting_transport,session_ok,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | topology | operators | state | grade |\n|---|---|---|---|---|---|\n";
 else o<<"NETDEPTH REPORT (registry, intent only, simulated session, "
         "no transport, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[1024];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%s,%d,%d,%d,%d,%d,%d,%s,%s,%d,%d,%d,%d,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.topology.c_str(),x.conflict_policy.c_str(),
   x.operators,x.heartbeat_ms,x.lock_ttl_s,x.redundancy,x.retry_max,
   x.backoff_max_s,s.state.c_str(),s.active.c_str(),
   s.quorum,s.degraded?1:0,s.awaiting_transport?1:0,
   s.session_ok?1:0,s.score,s.grade.c_str(),
   x.locked?1:0,x.favorite?1:0,tags_str(x).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %d | %s | %s |\n",
   x.id.c_str(),x.name.c_str(),x.topology.c_str(),x.operators,
   s.state.c_str(),s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s topology=%s policy=%s ops%d heartbeat=%d lockttl=%d redundancy=%d retries=%d backoff=%d state=%s active=%s quorum=%d degraded=%d awaitingTransport=%d sessionOk=%d score=%d%s%s%s\n",
   x.id.c_str(),x.name.c_str(),x.topology.c_str(),x.conflict_policy.c_str(),
   x.operators,x.heartbeat_ms,x.lock_ttl_s,x.redundancy,x.retry_max,
   x.backoff_max_s,s.state.c_str(),s.active.c_str(),
   s.quorum,s.degraded?1:0,s.awaiting_transport?1:0,
   s.session_ok?1:0,s.score,s.grade.c_str(),
   x.locked?" locked":"",s.unauth_blocked?" UNAUTH-BLOCKED":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-NETDEPTH-2\n";
 o<<"safety txOff=1 intentOnly=1 simulatedOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-NETDEPTH-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-NETDEPTH-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-NETDEPTH-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-NETDEPTH-2"))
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
  <<" simulatedOnly=1 txOff=1";
 for(auto&x:profiles_){auto s=stats(x);
  o<<"\n"<<x.id<<" topology "<<x.topology<<" ops"<<x.operators
   <<" state "<<s.state<<" conflict_policy "<<s.active
   <<" quorum "<<s.quorum<<" degraded "<<(s.degraded?1:0)
   <<" grade "<<s.grade<<(s.unauth_blocked?" unauth_blocked":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*topology,*policy;int operators,heartbeat,lockttl,redundancy;};
 static const Base bases[]={
  {"concert","star","reject",4,1000,30,2},
  {"theatre","mesh","merge",8,500,60,3},
  {"club","chain","last-writer",3,2000,15,1},
  {"broadcast","star","queue",6,500,45,3},
  {"corporate","star","reject",2,2000,30,1},
  {"worship","mesh","merge",6,1000,45,2},
  {"festival","ring","queue",12,500,60,2},
  {"custom","star","reject",4,1000,30,2}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" session";x.topology=bs->topology;
  x.conflict_policy=bs->policy;x.operators=bs->operators;
  x.heartbeat_ms=bs->heartbeat;
  x.lock_ttl_s=std::clamp(bs->lockttl+(variant%3)*5,5,300);
  x.redundancy=bs->redundancy;
  x.bandwidth_pct=std::clamp(25+energy/2,0,100);
  x.link_quality_pct=std::clamp(50+energy/3,0,100);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, sessione simulata da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&tg:x.tags)if(std::find(q.tags.begin(),q.tags.end(),tg)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(s.unauth_blocked)score-=40;
  if(s.awaiting_transport)score-=40;
  if(s.degraded)score-=15;
  if(!s.safety_ok)score-=30;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "topology/policy scopo + tag preferiti + fit presence/latenza stimata"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.unauth_blocked?" unauth_blocked":"")
  <<" topology "<<p.profile.topology<<" ops"<<p.profile.operators
  <<" state "<<s.state<<" conflict_policy "<<s.active
  <<" quorum "<<s.quorum<<" degraded "<<(s.degraded?1:0)
  <<" session_ok "<<(s.session_ok?1:0)
  <<" grade "<<s.grade<<" score "<<p.score
  <<" simulatedOnly=1 txOff=1";return o.str();}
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
  <<" envelope=operatori 1..64, heartbeat set dichiarato, lock TTL 5..300, "
    "quorum/presence su profilo dichiarato, "
    "simulated only (nessun trasporto/auth reale, sessione simulata), "
    "intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(s.unauth_blocked)return fail(e,"auth non dichiarata: intent sessione rifiutato");
 if(s.awaiting_transport)return fail(e,"nessun trasporto simulato: intent rifiutato");
 if(s.sync_latency_us>10000)return fail(e,"latenza sync stimata >10ms: intent rifiutato, correggi profilo");
 if(q->link_quality_pct<50)return fail(e,"qualita link <50%: intent rifiutato");
 if(!s.safety_ok)return fail(e,"safety gate sessione non verificato: intent rifiutato");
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
  "{\"txOff\":true,\"simulatedOnly\":true,\"count\":%zu,\"shown\":%zu,"
  "\"staged\":\"%s\",\"profiles\":[",
  profiles_.size(),rows.size(),jesc(staged_).c_str());
 o+=buf;
 for(size_t i=0;i<rows.size();i++){auto&x=rows[i];auto s=stats(x);
  if(i)o+=',';
  std::snprintf(buf,sizeof buf,
   "{\"id\":\"%s\",\"name\":\"%s\",\"kind\":\"%s\",\"topology\":\"%s\","
   "\"conflict_policy\":\"%s\",\"operators\":%d,\"heartbeatMs\":%d,\"lockTtlS\":%d,"
   "\"redundancy\":%d,\"retry_max\":%d,\"backoffMaxS\":%d,"
   "\"syncIntervalS\":%d,\"admins\":%d,\"lossPct\":%d,\"bandwidthPct\":%d,\"linkQualityPct\":%d,"
   "\"authFlag\":%d,\"transportPresent\":%d,\"encryptionFlag\":%d,\"outputEnabled\":%d,"
   "\"locked\":%s,\"favorite\":%s,\"note\":\"%s\",\"tags\":[",
   jesc(x.id).c_str(),jesc(x.name).c_str(),jesc(x.topology).c_str(),
   jesc(x.topology).c_str(),jesc(x.conflict_policy).c_str(),x.operators,x.heartbeat_ms,
   x.lock_ttl_s,x.redundancy,x.retry_max,x.backoff_max_s,
   x.sync_interval_s,x.admins,x.loss_pct,x.bandwidth_pct,
   x.link_quality_pct,x.auth_flag,x.transport_present,x.encryption_flag,
   x.output_enabled,
   x.locked?"true":"false",x.favorite?"true":"false",jesc(x.note).c_str());
  o+=buf;
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';o+='"';o+=jesc(x.tags[k]);o+='"';}
  std::snprintf(buf,sizeof buf,
   "],\"valid\":%s,\"state\":\"%s\",\"active\":\"%s\",\"code\":\"%s\","
   "\"quorum\":%d,\"degraded\":%s,\"awaitingTransport\":%s,"
   "\"unauthBlocked\":%s,\"sessionOk\":%s,\"safetyOk\":%s,\"paramsK\":%d,\"presencePct\":%d,\"loadPct\":%d,\"syncLatencyUs\":%d,\"bandwidth_kbps\":%d,\"effectiveOperators\":%d,\"lockCapacity\":%d,\"stateKb\":%d,"
   "\"warnings\":%d,\"score\":%d,\"grade\":\"%s\"}",
   s.valid?"true":"false",jesc(s.state).c_str(),jesc(s.active).c_str(),
   jesc(s.code).c_str(),s.quorum,s.degraded?"true":"false",
   s.awaiting_transport?"true":"false",
   s.unauth_blocked?"true":"false",s.session_ok?"true":"false",
   s.safety_ok?"true":"false",
   s.msgs_per_s,s.presence_pct,s.load_pct,s.sync_latency_us,s.bandwidth_kbps,
   s.effective_operators,s.lock_capacity,s.state_kb,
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
} // namespace lumen::netdepth

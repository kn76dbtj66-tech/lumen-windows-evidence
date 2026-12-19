#include "lumen/artrxdepth/artrxdepth.hpp"
#include "lumen/net2/net2.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::artrxdepth {
namespace {
namespace n2 = lumen::net2;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"artrx":o;}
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
 int v[]={x.universes,x.accept_target_pct,x.loss_tolerance_pct,x.event_history,
  x.confidence_floor_pct,x.sources,x.probe_frames,x.ingest_budget_ms,
  x.malformed_budget,x.primary_share_pct,x.tick_steps,x.monitor_cache,
  x.confidence_pct,x.drop_cap_pct,x.discovery_ttl_s,x.sample_pct,
  x.min_headroom_pct,x.drop_cap,x.strict_sequence,x.confirm_required,
  x.allow_discovery,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}))return bad("purpose non valido");
 if(!in_list(x.policy,{"latest","htp","strict","monitor"}))return bad("policy non valida (latest|htp|strict|monitor)");
 if(!in_list(x.scope,{"full","dmx","discovery","mixed"}))return bad("scope non valido (full|dmx|discovery|mixed)");
 if(x.universes<1||x.universes>16)return bad("universes 1..16");
 if(x.accept_target_pct<30||x.accept_target_pct>95)return bad("accept-target 30..95");
 if(x.loss_tolerance_pct<5||x.loss_tolerance_pct>60)return bad("loss tolerance 5..60");
 if(x.event_history<1||x.event_history>32)return bad("event history 1..32");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.sources<0||x.sources>8)return bad("sources 0..8");
 if(x.probe_frames<1||x.probe_frames>32)return bad("probe frames 1..32");
 if(x.ingest_budget_ms<10||x.ingest_budget_ms>2000)return bad("ingest budget 10..2000ms");
 if(x.malformed_budget<0||x.malformed_budget>64)return bad("malformed budget 0..64");
 if(x.primary_share_pct<0||x.primary_share_pct>100)return bad("primary share 0..100");
 if(x.tick_steps<0||x.tick_steps>3)return bad("tick steps 0..3");
 if(x.monitor_cache<0||x.monitor_cache>128)return bad("monitor cache 0..128");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.drop_cap_pct<0||x.drop_cap_pct>100)return bad("drop cap pct 0..100");
 if(x.discovery_ttl_s<0||x.discovery_ttl_s>86400)return bad("discovery TTL 0..86400s");
 if(x.sample_pct<0||x.sample_pct>100)return bad("sample 0..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.drop_cap<0||x.drop_cap>16)return bad("drop cap 0..16");
 if((x.strict_sequence!=0&&x.strict_sequence!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_discovery!=0&&x.allow_discovery!=1))return bad("flag receive 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, listen-only)");
 return true;
}
namespace {
std::vector<std::uint8_t> art_dmx(std::uint8_t seq,std::uint16_t pa15,
                                  std::vector<std::uint8_t> slots){
 std::vector<std::uint8_t> d(18+slots.size(),0);
 std::memcpy(d.data(),"Art-Net\0",8);
 d[8]=0x00;d[9]=0x50;  // OpDmx LE
 d[10]=0;d[11]=14;     // ProtVer BE
 d[12]=seq;d[13]=0;
 d[14]=std::uint8_t(pa15&0xFF);d[15]=std::uint8_t((pa15>>8)&0x7F);
 d[16]=std::uint8_t(slots.size()>>8);d[17]=std::uint8_t(slots.size()&0xFF);
 std::copy(slots.begin(),slots.end(),d.begin()+18);
 return d;}
std::vector<std::uint8_t> art_poll_reply(){
 std::vector<std::uint8_t> d(239,0);
 std::memcpy(d.data(),"Art-Net\0",8);
 d[8]=0x00;d[9]=0x21;  // OpPollReply LE
 d[10]=127;d[11]=0;d[12]=0;d[13]=1;
 d[14]=std::uint8_t(6454&0xFF);d[15]=std::uint8_t(6454>>8);
 d[16]=0x01;d[17]=0x02;
 d[18]=0;d[19]=0;
 auto name=[&](size_t o,size_t len,const char* s){
  for(size_t i=0;i<len&&s[i];i++)d[o+i]=std::uint8_t(s[i]);};
 name(26,18,"ProbeNode");name(44,64,"Synthetic Probe Node");name(108,64,"OK");
 d[172]=0;d[173]=2;
 d[174]=0xC0;d[175]=0x80;
 d[186]=0x00;d[190]=0x00;d[191]=0x01;
 std::uint8_t macb[6]={0x02,0x00,0x4C,0x55,0x4D,0x02};
 std::copy(macb,macb+6,d.begin()+201);
 d[207]=127;d[210]=1;d[211]=1;
 return d;}
n2::Ipv4 loop_ip(int s){n2::Ipv4 v;v.octets={127,0,0,std::uint8_t(s+1)};return v;}
} // namespace
RxMetrics rx_metrics_uncached(const Profile& x){
 RxMetrics m;
 // Real net2 probe: synthetic ArtDmx/ArtPollReply datagrams (labelled,
 // loopback IPs, no socket) -> ReceiveEngine ingest/tick, monitor only.
 int want=clampi(x.universes,1,16);
 int used=x.scope=="discovery"?1:x.scope=="mixed"?(want+1)/2:want;
 int srcs=std::max(1,x.sources);
 int frames=std::max(1,x.probe_frames*clampi(x.sample_pct,0,100)/100);
 n2::ReceiverConfig cfg;
 cfg.artNetMerge=x.policy=="htp"?n2::ArtNetMergeMode::Htp
                                :n2::ArtNetMergeMode::Latest;
 cfg.sourceTimeoutMs=2500;
 cfg.maxUniverses=(std::size_t)std::max(1,x.monitor_cache);
 cfg.maxSourcesPerUniverse=8;
 n2::ReceiveEngine eng(cfg);
 std::int64_t now=1000;
 int valid=0;
 auto slots_for=[&](int u,int s,int f){
  std::vector<std::uint8_t> sl(8);
  for(int i=0;i<8;i++)
   sl[i]=std::uint8_t((u*40+s*70+f*3+i*11+
     (s==0?x.primary_share_pct:0))%256);
  return sl;};
 for(int f=0;f<frames;f++)
  for(int u=0;u<used;u++)
   for(int s=0;s<srcs;s++){
    auto d=art_dmx(std::uint8_t(f+1),std::uint16_t(u),slots_for(u,s,f));
    auto parsed=n2::parseArtNet(d);
    if(parsed&&std::holds_alternative<n2::ArtDmxPacket>(parsed.packet))
     m.changed+=0;  // parse verified; changed slots counted below
    eng.ingest(d,loop_ip(s),6454,now+=10);valid++;}
 // duplicate (same seq as last frame, source 0) + out-of-order (seq 1)
 eng.ingest(art_dmx(std::uint8_t(frames),0,slots_for(0,0,frames-1)),
            loop_ip(0),6454,now+=10);
 if(frames>=2&&x.strict_sequence)
  eng.ingest(art_dmx(1,0,slots_for(0,0,0)),loop_ip(0),6454,now+=10);
 // malformed: unknown magic + odd ArtDmx length (spec: even)
 eng.ingest(std::vector<std::uint8_t>{1,2,3},loop_ip(0),6454,now+=10);
 eng.ingest(art_dmx(9,0,{1,2,3}),loop_ip(0),6454,now+=10);
 // discovery probe (ArtPollReply) unless scope is dmx-only
 if(x.scope!="dmx")
  eng.ingest(art_poll_reply(),loop_ip(0),6454,now+=10);
 auto st=eng.stats();
 m.universes_used=used;
 m.datagrams_total=(int)st.datagrams;
 m.applied=(int)st.framesApplied;
 m.shadowed=(int)st.framesShadowed;
 m.duplicates=(int)st.duplicates;
 m.out_of_order=(int)st.outOfOrder;
 m.malformed=(int)st.malformed;
 m.dropped=m.duplicates+m.out_of_order+m.malformed;
 m.discovery_nodes=(int)eng.discovery().size();
 auto mons=eng.monitors();
 m.monitors=(int)mons.size();
 unsigned long long h=1469598103934665603ULL;
 for(auto& mon:mons){
  for(unsigned char c:mon.key){h^=c;h*=1099511628211ULL;}
  m.changed+=(int)mon.lastChangedSlots;
  m.sources_seen+=(int)eng.sources(mon.key).size();
  for(int i=0;i<mon.slotCount;i++){h^=mon.slot((std::size_t)i);h*=1099511628211ULL;}}
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",h);m.checksum=buf;
 m.monitor_ok=m.monitors==used&&m.applied>0;
 m.coverage_pct=clampi((int)std::lround(100.0*m.applied/std::max(1,valid)),0,100);
 m.eff_coverage_pct=m.coverage_pct;
 m.eff_accept_target_pct=x.accept_target_pct;m.eff_sources=x.sources;
 m.eff_loss_tolerance_pct=x.loss_tolerance_pct;
 m.merge_name=x.policy;m.scope_kind=x.scope;
 // source-loss tick steps (injected clock, no socket/timer)
 for(int i=0;i<x.tick_steps;i++){
  auto ev=eng.tick(now+3000*(i+1));
  for(auto& e:ev)if(e.kind==n2::ReceiveEventKind::SourceLost)m.stale_sources++;}
 m.events=(int)eng.drainEvents().size();
 // declared cost model: 0.02ms/datagram (probe scale, packet <1ms)
 double cost=m.datagrams_total*0.02;
 m.eff_headroom_pct=x.ingest_budget_ms>0
  ?clampi((int)std::lround(100.0*(x.ingest_budget_ms-cost)/x.ingest_budget_ms),-100,100):0;
 m.within_budget=m.monitor_ok&&x.sources>0&&m.dropped<=x.drop_cap&&
  m.coverage_pct>=x.accept_target_pct&&cost<=x.ingest_budget_ms;
 std::vector<std::string> codes;
 if(m.malformed>x.malformed_budget&&x.malformed_budget>0)codes.push_back("malformed-over-budget");
 if(x.malformed_budget==0&&m.malformed>0)codes.push_back("malformed-budget-zero");
 if(m.dropped>x.drop_cap)codes.push_back("dropped-over-cap");
 if(m.datagrams_total>0&&100*m.dropped/m.datagrams_total>x.drop_cap_pct)
  codes.push_back("dropped-pct-over-cap");
 if(valid>0&&100*(m.duplicates+m.out_of_order)/valid>x.loss_tolerance_pct)
  codes.push_back("loss-pct-over-tolerance");
 if(m.coverage_pct<x.accept_target_pct)codes.push_back("accept-below-target");
 if(m.discovery_nodes>0&&!x.allow_discovery)codes.push_back("discovery-not-allowed");
 if(x.sources==0)codes.push_back("no-source");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.monitor_ok)codes.push_back("monitor-incomplete");
 if(x.tick_steps>0&&m.stale_sources==0)codes.push_back("stale-not-observed");
 if(m.dropped>0)codes.push_back("dropped-present");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}
RxMetrics rx_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,RxMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 RxMetrics m=rx_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=rx_metrics(x);
 s.coverage_pct=m.coverage_pct;
 s.monitors=m.monitors;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&(m.discovery_nodes==0||x.allow_discovery==1);
 int w=0;
 if(x.event_history>x.monitor_cache&&x.monitor_cache>0)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.coverage_pct<x.accept_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.dropped>x.drop_cap)w++;
 if(x.sources==0)w++;
 if(x.malformed_budget==0)w++;
 if(x.discovery_ttl_s==0)w++;
 if(x.monitor_cache==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.ingest_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.coverage_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.dropped<=x.drop_cap&&m.within_budget&&m.coverage_pct>=x.accept_target_pct&&x.sources>0&&
   (m.discovery_nodes==0||x.allow_discovery==1);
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
 // merge policy keywords; transmit is never inferred (listen-only)
 if(has(t,"htp")||has(t,"highest")){p.policy="htp";signals++;}
 else if(has(t,"rigoroso")||has(t,"strict")||has(t,"severo")){p.policy="strict";p.strict_sequence=1;signals++;}
 else if(has(t,"monitor")||has(t,"ascolto")||has(t,"listen")){p.policy="monitor";signals++;}
 else if(has(t,"latest")||has(t,"ultimo")||has(t,"ultima")){p.policy="latest";signals++;}
 if(has(t,"discovery")||has(t,"pollreply")||has(t,"poll reply")||has(t,"nodi")){p.scope="discovery";signals++;}
 else if(has(t,"dmx")){p.scope="dmx";signals++;}
 else if(has(t,"misto")||has(t,"mixed")){p.scope="mixed";signals++;}
 else if(has(t,"completo")||has(t,"full")||has(t,"intero")){p.scope="full";signals++;}
 if(has(t,"accendi")||has(t,"trasmetti")||has(t,"output fisico")||
    has(t,"physical output")||has(t,"dmx out")||has(t,"artnet out")||
    has(t,"art-net out")||has(t,"invia dmx")||has(t,"send dmx")){
  p.policy="monitor";p.note="trasmissione non inferita: TX OFF, ricezione listen-only nel monitor";signals++;}
 if(has(t,"senza discovery")||has(t,"no discovery")||has(t,"niente discovery")){
  p.allow_discovery=0;signals++;}
 if(has(t,"sequenza rigorosa")||has(t,"strict sequence")||has(t,"controllo sequenza")){
  p.strict_sequence=1;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"leggero")||has(t,"lightweight")||has(t,"rapido")||has(t,"quick")){
  p.universes=2;p.sources=1;p.probe_frames=3;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.accept_target_pct=90;p.loss_tolerance_pct=10;p.strict_sequence=1;signals++;}
 if(has(t,"tour")||has(t,"multi-operatore")||has(t,"multi operator")){
  p.sources=3;p.event_history=12;signals++;}
 double v=0;
 if(num_near(t,{"universi","universes"},v)&&v>=1&&v<=16){p.universes=(int)v;signals++;}
 if(num_near(t,{"sorgenti","sources"},v)&&v>=0&&v<=8){p.sources=(int)v;signals++;}
 if(num_near(t,{"frame","frames"},v)&&v>=1&&v<=32){p.probe_frames=(int)v;signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="artrx-"+slug(p.purpose+"-"+p.policy+"-"+p.scope);
 p.name=p.purpose+" "+p.policy+" "+p.scope+" artnet-rx";
 p.tags={p.purpose,p.policy,p.scope};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto tour art-net htp completo 3 sorgenti, chiedimi prima","concert"));
 profiles_.back().id="artrx-concert-htp";profiles_.back().name="Concert HTP Receive";profiles_.back().favorite=true;
 add(generate("DJ club art-net latest dmx rapido","club"));
 profiles_.back().id="artrx-club-latest";profiles_.back().name="Club Latest DMX";
 add(generate("spettacolo teatrale art-net monitor discovery preciso accurato","theatre"));
 profiles_.back().id="artrx-theatre-monitor";profiles_.back().name="Theatre Monitor Discovery";profiles_.back().locked=true;
 add(generate("broadcast studio art-net rigoroso strict misto controllo sequenza","broadcast"));
 profiles_.back().id="artrx-broadcast-strict";profiles_.back().name="Broadcast Strict Mixed";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert Receive";templates_.back().locked=false;
 log("init 4 profili receive generati da descrizione");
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
  else if(op=="universes")c.universes=clampi(c.universes+num,1,16);
  else if(op=="accept-target")c.accept_target_pct=clampi(c.accept_target_pct+num,30,95);
  else if(op=="loss-tolerance")c.loss_tolerance_pct=clampi(c.loss_tolerance_pct+num,5,60);
  else if(op=="event-history")c.event_history=clampi(c.event_history+num,1,32);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="sources")c.sources=clampi(c.sources+num,0,8);
  else if(op=="probe-frames")c.probe_frames=clampi(c.probe_frames+num,1,32);
  else if(op=="ingest-budget")c.ingest_budget_ms=clampi(c.ingest_budget_ms+num,10,2000);
  else if(op=="malformed-budget")c.malformed_budget=clampi(c.malformed_budget+num,0,64);
  else if(op=="primary-share")c.primary_share_pct=clampi(c.primary_share_pct+num,0,100);
  else if(op=="tick-steps")c.tick_steps=clampi(c.tick_steps+num,0,3);
  else if(op=="monitor-cache")c.monitor_cache=clampi(c.monitor_cache+num,0,128);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="drop-cap-pct")c.drop_cap_pct=clampi(c.drop_cap_pct+num,0,100);
  else if(op=="discovery-ttl")c.discovery_ttl_s=clampi(c.discovery_ttl_s+num,0,86400);
  else if(op=="sample")c.sample_pct=clampi(c.sample_pct+num,0,100);
  else if(op=="drop-cap")c.drop_cap=clampi(c.drop_cap+num,0,16);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="policy")c.policy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="strict-sequence")c.strict_sequence=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-discovery")c.allow_discovery=num?1:0;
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
 for(auto&p:o)keys.push_back(sort_idx==1?p.universes:sort_idx==2?p.accept_target_pct:
  sort_idx==3?p.probe_frames:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.tick_steps:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo receive");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.purpose+"/"+p.policy+"/"+p.scope]++;
  auto m=rx_metrics(p);
  if(p.event_history>p.monitor_cache&&p.monitor_cache>0)o.push_back(p.id+": event history oltre monitor cache");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.coverage_pct<p.accept_target_pct)o.push_back(p.id+": coverage receive sotto accept-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom ingest sotto il minimo");
  if(m.dropped>p.drop_cap)o.push_back(p.id+": datagrammi dropped oltre cap");
  if(p.sources==0)o.push_back(p.id+": nessuna sorgente dichiarata");
  if(p.malformed_budget==0&&m.monitors>0)o.push_back(p.id+": malformed budget zero con malformed nel probe");
  if(m.discovery_nodes>0)o.push_back(p.id+": nodi discovery nel probe sintetico");
  if(p.discovery_ttl_s==0)o.push_back(p.id+": discovery TTL zero (discovery effimera)");
  if(p.monitor_cache==0)o.push_back(p.id+": monitor cache zero");
  if(p.description.empty())o.push_back(p.id+": descrizione sorgente assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.ingest_budget_ms>100)o.push_back(p.id+": ingest budget oltre 100ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo purpose/policy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,purpose,policy,scope,universes,accept_target,loss_tolerance,event_history,confidence_floor,sources,probe_frames,ingest_budget_ms,malformed_budget,primary_share,tick_steps,monitor_cache,confidence,coverage,monitors,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.policy<<","<<p.scope<<","<<p.universes<<","<<p.accept_target_pct<<","<<p.loss_tolerance_pct<<","<<p.event_history<<","<<p.confidence_floor_pct<<","<<p.sources<<","<<p.probe_frames<<","<<p.ingest_budget_ms<<","<<p.malformed_budget<<","<<p.primary_share_pct<<","<<p.tick_steps<<","<<p.monitor_cache<<","<<p.confidence_pct<<","<<s.coverage_pct<<","<<s.monitors<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Art-Net receive (S24.01, listen-only, TX OFF, probe sintetico)\n\n| id | name | purpose | policy | coverage | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.policy<<" | "<<s.coverage_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili receive: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.policy<<"/"<<p.scope<<" ] universes "<<p.universes<<" acceptTarget "<<p.accept_target_pct<<"% probeFrames "<<p.probe_frames<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.policy<<"|"<<p.scope
  <<"|"<<p.universes<<"|"<<p.accept_target_pct<<"|"<<p.loss_tolerance_pct<<"|"<<p.event_history<<"|"<<p.confidence_floor_pct
  <<"|"<<p.sources<<"|"<<p.probe_frames<<"|"<<p.ingest_budget_ms<<"|"<<p.malformed_budget<<"|"<<p.primary_share_pct
  <<"|"<<p.tick_steps<<"|"<<p.monitor_cache<<"|"<<p.confidence_pct<<"|"<<p.drop_cap_pct<<"|"<<p.discovery_ttl_s
  <<"|"<<p.sample_pct<<"|"<<p.min_headroom_pct<<"|"<<p.drop_cap<<"|"<<p.strict_sequence
  <<"|"<<p.confirm_required<<"|"<<p.allow_discovery<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.policy=t[4];p.scope=t[5];
  p.universes=std::stoi(t[6]);p.accept_target_pct=std::stoi(t[7]);p.loss_tolerance_pct=std::stoi(t[8]);
  p.event_history=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.sources=std::stoi(t[11]);
  if(v1){p.probe_frames=6;p.ingest_budget_ms=16;p.malformed_budget=24;p.primary_share_pct=55;
   p.tick_steps=1;p.monitor_cache=32;p.confidence_pct=80;p.drop_cap_pct=10;p.discovery_ttl_s=3600;
   p.sample_pct=100;p.min_headroom_pct=10;p.drop_cap=4;p.strict_sequence=1;
   p.confirm_required=1;p.allow_discovery=1;p.output_enabled=0;}
  else{p.probe_frames=std::stoi(t[12]);p.ingest_budget_ms=std::stoi(t[13]);
   p.malformed_budget=std::stoi(t[14]);p.primary_share_pct=std::stoi(t[15]);
   p.tick_steps=std::stoi(t[16]);p.monitor_cache=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.drop_cap_pct=std::stoi(t[19]);
   p.discovery_ttl_s=std::stoi(t[20]);p.sample_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.drop_cap=std::stoi(t[23]);
   p.strict_sequence=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_discovery=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-ARTRXDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\nlistenOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-ARTRXDEPTH-2"&&lines[0]!="LUMEN-ARTRXDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-ARTRXDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("modelOnly=",0)==0||l.rfind("listenOnly=",0)==0)continue;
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
 std::ostringstream o;o<<"artrxdepth: "<<profiles_.size()<<" profili receive (probe sintetico net2, nessun socket/nodo reale), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.purpose<<"/"<<p.policy<<" acceptTarget "<<p.accept_target_pct
  <<"% sources "<<p.sources<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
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
  g.accept_target_pct=clampi(g.accept_target_pct+10,30,95);
  g.id="artrx-"+slug(g.purpose+"-"+g.policy+"-tight");base=g.id;}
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
 auto s=stats(p.profile);auto m=rx_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima receive "<<p.profile.name<<" ["<<p.profile.purpose<<"/"<<p.profile.policy<<"/"<<p.profile.scope
  <<"] probeFrames "<<p.profile.probe_frames<<" universes "<<p.profile.universes
  <<" coverage "<<m.coverage_pct<<"% monitors "<<m.monitors
  <<" discoveryNodes "<<m.discovery_nodes<<" dropped "<<m.dropped
  <<" universesUsed "<<m.universes_used<<" headroom "<<m.eff_headroom_pct
  <<"% malformed "<<m.malformed<<" policy "<<m.merge_name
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
  "; probe sintetico etichettato, strict sequence, confirm richiesto, output OFF; apply scrive solo nel registry, ricezione listen-only nel monitor (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=rx_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.dropped>p->drop_cap){if(err)*err="stage rifiutato: datagrammi dropped oltre cap";return false;}
 if(m.discovery_nodes>0&&!p->allow_discovery){if(err)*err="stage rifiutato: discovery non consentita";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/monitor/accept-target";return false;}
 if(m.coverage_pct<p->accept_target_pct){if(err)*err="stage rifiutato: coverage receive sotto accept-target";return false;}
 if(p->sources==0){if(err)*err="stage rifiutato: nessuna sorgente dichiarata";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:artrx:"+p->id+":scope"+p->scope+":txOff";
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
   "\",\"universes\":%d,\"acceptTargetPct\":%d,\"lossTolerancePct\":%d,\"eventHistory\":%d,"
   "\"confidenceFloorPct\":%d,\"sources\":%d,\"probeFrames\":%d,\"ingestBudgetMs\":%d,"
   "\"malformedBudget\":%d,\"primarySharePct\":%d,\"tickSteps\":%d,\"monitorCache\":%d,"
   "\"confidencePct\":%d,\"dropCapPct\":%d,\"discoveryTtlS\":%d,\"samplePct\":%d,"
   "\"minHeadroomPct\":%d,\"dropCap\":%d,\"strictSequence\":%d,\"confirmRequired\":%d,"
   "\"allowDiscovery\":%d,\"coveragePct\":%d,\"monitors\":%d,\"violations\":%d,",
   p.universes,p.accept_target_pct,p.loss_tolerance_pct,p.event_history,
   p.confidence_floor_pct,p.sources,p.probe_frames,p.ingest_budget_ms,
   p.malformed_budget,p.primary_share_pct,p.tick_steps,p.monitor_cache,
   p.confidence_pct,p.drop_cap_pct,p.discovery_ttl_s,p.sample_pct,
   p.min_headroom_pct,p.drop_cap,p.strict_sequence,p.confirm_required,
   p.allow_discovery,s.coverage_pct,s.monitors,s.violations);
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
} // namespace lumen::artrxdepth

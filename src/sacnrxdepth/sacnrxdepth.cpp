#include "lumen/sacnrxdepth/sacnrxdepth.hpp"
#include "lumen/sacnrx/sacnrx.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::sacnrxdepth {
namespace {
namespace sx = lumen::sacnrx;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"sacnrx":o;}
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
  x.malformed_budget,x.base_priority,x.expire_steps,x.receiver_cache,
  x.confidence_pct,x.drop_cap_pct,x.source_timeout_ms,x.sample_pct,
  x.min_headroom_pct,x.drop_cap,x.strict_sequence,x.confirm_required,
  x.allow_expire,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}))return bad("purpose non valido");
 if(!in_list(x.policy,{"priority","htp","strict","monitor"}))return bad("policy non valida (priority|htp|strict|monitor)");
 if(!in_list(x.scope,{"full","merge","sequence","mixed"}))return bad("scope non valido (full|merge|sequence|mixed)");
 if(x.universes<1||x.universes>16)return bad("universes 1..16");
 if(x.accept_target_pct<30||x.accept_target_pct>95)return bad("accept-target 30..95");
 if(x.loss_tolerance_pct<5||x.loss_tolerance_pct>60)return bad("loss tolerance 5..60");
 if(x.event_history<1||x.event_history>32)return bad("event history 1..32");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.sources<0||x.sources>8)return bad("sources 0..8");
 if(x.probe_frames<1||x.probe_frames>32)return bad("probe frames 1..32");
 if(x.ingest_budget_ms<10||x.ingest_budget_ms>2000)return bad("ingest budget 10..2000ms");
 if(x.malformed_budget<0||x.malformed_budget>64)return bad("malformed budget 0..64");
 if(x.base_priority<0||x.base_priority>200)return bad("base priority 0..200");
 if(x.expire_steps<0||x.expire_steps>3)return bad("tick steps 0..3");
 if(x.receiver_cache<0||x.receiver_cache>128)return bad("monitor cache 0..128");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.drop_cap_pct<0||x.drop_cap_pct>100)return bad("drop cap pct 0..100");
 if(x.source_timeout_ms<250||x.source_timeout_ms>10000)return bad("source timeout 250..10000ms");
 if(x.sample_pct<0||x.sample_pct>100)return bad("sample 0..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.drop_cap<0||x.drop_cap>16)return bad("drop cap 0..16");
 if((x.strict_sequence!=0&&x.strict_sequence!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_expire!=0&&x.allow_expire!=1))return bad("flag receive 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, listen-only)");
 return true;
}
namespace {
void put_be16(std::vector<std::uint8_t>& d,size_t o,std::uint16_t v){
 d[o]=std::uint8_t(v>>8);d[o+1]=std::uint8_t(v&0xFF);}
void put_be32(std::vector<std::uint8_t>& d,size_t o,std::uint32_t v){
 d[o]=std::uint8_t(v>>24);d[o+1]=std::uint8_t((v>>16)&0xFF);
 d[o+2]=std::uint8_t((v>>8)&0xFF);d[o+3]=std::uint8_t(v&0xFF);}
void put_pdu(std::vector<std::uint8_t>& d,size_t o,size_t len){
 put_be16(d,o,std::uint16_t(0x7000U|(unsigned)len));}
// Deterministic synthetic E1.31 data packet (labelled CID, sync=0,
// options=0; no socket/multicast, never transmitted).
std::vector<std::uint8_t> e131(int source,std::uint16_t universe,
    int priority,std::uint8_t seq,std::vector<std::uint8_t> slots){
 size_t pc=slots.size()+1,total=125+pc;
 std::vector<std::uint8_t> d(total,0);
 d[1]=0x10;
 const char* id="ASC-E1.17";
 for(size_t i=0;i<9;i++)d[4+i]=std::uint8_t(id[i]);
 put_pdu(d,16,total-16);put_be32(d,18,4);
 for(int i=0;i<16;i++)d[22+i]=std::uint8_t(0x4C+i);
 d[37]=std::uint8_t(source+1);  // synthetic CID tail per source
 put_pdu(d,38,total-38);put_be32(d,40,2);
 const char* nm="LUMEN probe";
 for(size_t i=0;nm[i];i++)d[44+i]=std::uint8_t(nm[i]);
 d[108]=std::uint8_t(priority);d[111]=seq;
 put_be16(d,113,universe);
 put_pdu(d,115,total-115);d[117]=0x02;d[118]=0xA1;
 put_be16(d,121,1);put_be16(d,123,std::uint16_t(pc));
 d[125]=0;
 std::copy(slots.begin(),slots.end(),d.begin()+126);
 return d;}
} // namespace
RxMetrics rx_metrics_uncached(const Profile& x){
 RxMetrics m;
 // Real sacnrx probe: synthetic E1.31 packets -> parse_data_packet +
 // Receiver ingest/merged/expire, in-memory only (listen-only).
 int want=clampi(x.universes,1,16);
 int used=x.scope=="sequence"?1:x.scope=="mixed"?(want+1)/2:want;
 int srcs=std::max(1,x.sources);
 int frames=std::max(1,x.probe_frames*clampi(x.sample_pct,0,100)/100);
 sx::Receiver rx;
 std::uint64_t now=1000;
 int valid=0;
 auto slots_for=[&](int u,int s,int f){
  std::vector<std::uint8_t> sl(8);
  for(int i=0;i<8;i++)
   sl[i]=std::uint8_t((u*40+s*70+f*3+i*11)%256);
  return sl;};
 auto priority_for=[&](int s){
  if(x.policy=="htp")return clampi(x.base_priority,0,200);
  return clampi(x.base_priority-s*10,0,200);};
 auto ingest_wire=[&](const std::vector<std::uint8_t>& d){
  auto parsed=sx::parse_data_packet(d);
  if(!parsed.ok()){m.malformed++;return;}
  auto r=rx.ingest(parsed.packet,now+=10);
  m.missing_sequences+=(int)r.missing_sequences;
  if(r.status==sx::IngestStatus::accepted)m.applied++;
  else if(r.status==sx::IngestStatus::duplicate)m.duplicates++;
  else if(r.status==sx::IngestStatus::out_of_order)m.out_of_order++;
  else m.malformed++;};
 for(int f=0;f<frames;f++)
  for(int u=0;u<used;u++)
   for(int s=0;s<srcs;s++){
    ingest_wire(e131(s,std::uint16_t(u+1),priority_for(s),
                     std::uint8_t(f+1),slots_for(u,s,f)));
    valid++;}
 // sequence gap on source 0/universe 1: seq jumps by 3 (2 missing)
 ingest_wire(e131(0,1,priority_for(0),std::uint8_t(frames+3),
                  slots_for(0,0,frames)));valid++;
 // duplicate (same seq) + out-of-order (old seq, strict accounting)
 ingest_wire(e131(0,1,priority_for(0),std::uint8_t(frames+3),
                  slots_for(0,0,frames)));
 if(frames>=2&&x.strict_sequence)
  ingest_wire(e131(0,1,priority_for(0),1,slots_for(0,0,0)));
 // malformed: truncated packet + priority 201 (E1.31 max 200)
 ingest_wire(std::vector<std::uint8_t>{0,0x10,0,0});
 ingest_wire(e131(0,1,201,std::uint8_t(frames+4),slots_for(0,0,0)));
 m.universes_used=used;
 m.datagrams_total=valid+m.duplicates+m.out_of_order+m.malformed;
 m.dropped=m.duplicates+m.out_of_order+m.malformed;
 m.sources_seen=(int)rx.source_count();
 unsigned long long h=1469598103934665603ULL;
 for(int u=0;u<used;u++){
  auto merged=rx.merged(std::uint16_t(u+1));
  if(merged.priority&&!merged.slots.empty())m.merged_universes++;
  if(merged.priority)m.winning_priority=std::max(m.winning_priority,(int)*merged.priority);
  h^=(unsigned)(u+1);h*=1099511628211ULL;
  h^=merged.priority?*merged.priority:0;h*=1099511628211ULL;
  for(auto v:merged.slots){h^=v;h*=1099511628211ULL;if(v)m.changed++;}}
 // winning vs lower-priority sources, measured on the Receiver state
 for(int u=0;u<used;u++){
  auto merged=rx.merged(std::uint16_t(u+1));
  for(int s=0;s<srcs;s++){
   sx::Cid cid{};for(int i=0;i<16;i++)cid[i]=std::uint8_t(0x4C+i);
   cid[15]=std::uint8_t(s+1);
   auto st=rx.source(std::uint16_t(u+1),cid);
   if(!st)continue;
   if(merged.priority&&st->priority==*merged.priority)m.winning_sources++;
   else m.lower_priority++;}}
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",h);m.checksum=buf;
 bool cache_ok=x.receiver_cache==0||used<=x.receiver_cache;
 m.merge_ok=m.merged_universes==used&&m.applied>0&&cache_ok;
 m.coverage_pct=clampi((int)std::lround(100.0*m.applied/std::max(1,valid)),0,100);
 m.eff_coverage_pct=m.coverage_pct;
 m.eff_accept_target_pct=x.accept_target_pct;m.eff_sources=x.sources;
 m.eff_loss_tolerance_pct=x.loss_tolerance_pct;
 m.merge_name=x.policy;m.scope_kind=x.scope;
 // source expire steps (injected clock, no socket/timer)
 if(x.allow_expire)
  for(int i=0;i<x.expire_steps;i++)
   m.expired_sources+=(int)rx.expire(
       now+(std::uint64_t)x.source_timeout_ms*(i+1)+10,
       (std::uint64_t)x.source_timeout_ms);
 m.events=m.applied+m.dropped;
 // declared cost model: 0.02ms/datagram (probe scale, packet <1ms)
 double cost=m.datagrams_total*0.02;
 m.eff_headroom_pct=x.ingest_budget_ms>0
  ?clampi((int)std::lround(100.0*(x.ingest_budget_ms-cost)/x.ingest_budget_ms),-100,100):0;
 m.within_budget=m.merge_ok&&x.sources>0&&m.dropped<=x.drop_cap&&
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
 if(m.expired_sources>0&&!x.allow_expire)codes.push_back("expire-not-allowed");
 if(x.sources==0)codes.push_back("no-source");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.merge_ok)codes.push_back("merge-incomplete");
 if(!cache_ok)codes.push_back("receiver-cache-over");
 if(x.expire_steps>0&&x.allow_expire&&m.expired_sources==0)codes.push_back("expire-not-observed");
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
 s.merged_universes=m.merged_universes;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&(m.expired_sources==0||x.allow_expire==1);
 int w=0;
 if(x.event_history>x.receiver_cache&&x.receiver_cache>0)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.coverage_pct<x.accept_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.dropped>x.drop_cap)w++;
 if(x.sources==0)w++;
 if(x.malformed_budget==0)w++;
 if(x.source_timeout_ms<=250)w++;
 if(x.receiver_cache==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.ingest_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.coverage_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.dropped<=x.drop_cap&&m.within_budget&&m.coverage_pct>=x.accept_target_pct&&x.sources>0&&
   (m.expired_sources==0||x.allow_expire==1);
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
 else if(has(t,"priorita")||has(t,"priority")||has(t,"vincente")){p.policy="priority";signals++;}
 if(has(t,"misto")||has(t,"mixed")){p.scope="mixed";signals++;}
 else if(has(t,"completo")||has(t,"full")||has(t,"intero")){p.scope="full";signals++;}
 else if(has(t,"merge")||has(t,"fusione")){p.scope="merge";signals++;}
 else if(has(t,"sequenza")||has(t,"sequence")){p.scope="sequence";signals++;}
 if(has(t,"accendi")||has(t,"trasmetti")||has(t,"output fisico")||
    has(t,"physical output")||has(t,"dmx out")||has(t,"sacn out")||has(t,"e1.31 out")||
    has(t,"sacn out")||has(t,"invia dmx")||has(t,"send dmx")){
  p.policy="monitor";p.note="trasmissione non inferita: TX OFF, ricezione listen-only nel monitor";signals++;}
 if(has(t,"senza scadenza")||has(t,"no expire")||has(t,"senza expire")){
  p.allow_expire=0;p.expire_steps=0;signals++;}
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
 if(num_near(t,{"priorita","priority"},v)&&v>=0&&v<=200){p.base_priority=(int)v;signals++;}
 if(num_near(t,{"frame","frames"},v)&&v>=1&&v<=32){p.probe_frames=(int)v;signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="sacnrx-"+slug(p.purpose+"-"+p.policy+"-"+p.scope);
 p.name=p.purpose+" "+p.policy+" "+p.scope+" sacn-rx";
 p.tags={p.purpose,p.policy,p.scope};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto tour sacn htp completo 3 sorgenti, chiedimi prima","concert"));
 profiles_.back().id="sacnrx-concert-htp";profiles_.back().name="Concert HTP Receive";profiles_.back().favorite=true;
 add(generate("DJ club sacn priorita sequenza rapido","club"));
 profiles_.back().id="sacnrx-club-priority";profiles_.back().name="Club Priority Sequence";
 add(generate("spettacolo teatrale sacn monitor merge preciso accurato","theatre"));
 profiles_.back().id="sacnrx-theatre-monitor";profiles_.back().name="Theatre Monitor Merge";profiles_.back().locked=true;
 add(generate("broadcast studio sacn rigoroso strict misto controllo sequenza","broadcast"));
 profiles_.back().id="sacnrx-broadcast-strict";profiles_.back().name="Broadcast Strict Mixed";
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
  else if(op=="base-priority")c.base_priority=clampi(c.base_priority+num,0,200);
  else if(op=="expire-steps")c.expire_steps=clampi(c.expire_steps+num,0,3);
  else if(op=="receiver-cache")c.receiver_cache=clampi(c.receiver_cache+num,0,128);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="drop-cap-pct")c.drop_cap_pct=clampi(c.drop_cap_pct+num,0,100);
  else if(op=="source-timeout")c.source_timeout_ms=clampi(c.source_timeout_ms+num,250,10000);
  else if(op=="sample")c.sample_pct=clampi(c.sample_pct+num,0,100);
  else if(op=="drop-cap")c.drop_cap=clampi(c.drop_cap+num,0,16);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="policy")c.policy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="strict-sequence")c.strict_sequence=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-expire")c.allow_expire=num?1:0;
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
  sort_idx==5?p.expire_steps:sort_idx==6?stats(p).score:0);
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
  if(p.event_history>p.receiver_cache&&p.receiver_cache>0)o.push_back(p.id+": event history oltre monitor cache");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.coverage_pct<p.accept_target_pct)o.push_back(p.id+": coverage receive sotto accept-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom ingest sotto il minimo");
  if(m.dropped>p.drop_cap)o.push_back(p.id+": datagrammi dropped oltre cap");
  if(p.sources==0)o.push_back(p.id+": nessuna sorgente dichiarata");
  if(p.malformed_budget==0&&m.merged_universes>0)o.push_back(p.id+": malformed budget zero con malformed nel probe");
  if(m.lower_priority>0)o.push_back(p.id+": sorgenti a priorita inferiore nel probe sintetico");
  if(p.source_timeout_ms<=250)o.push_back(p.id+": source timeout al minimo (expire rapido)");
  if(p.receiver_cache==0)o.push_back(p.id+": receiver cache zero");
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
 if(fmt==1){o<<"id,name,purpose,policy,scope,universes,accept_target,loss_tolerance,event_history,confidence_floor,sources,probe_frames,ingest_budget_ms,malformed_budget,base_priority,expire_steps,receiver_cache,confidence,coverage,merged_universes,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.policy<<","<<p.scope<<","<<p.universes<<","<<p.accept_target_pct<<","<<p.loss_tolerance_pct<<","<<p.event_history<<","<<p.confidence_floor_pct<<","<<p.sources<<","<<p.probe_frames<<","<<p.ingest_budget_ms<<","<<p.malformed_budget<<","<<p.base_priority<<","<<p.expire_steps<<","<<p.receiver_cache<<","<<p.confidence_pct<<","<<s.coverage_pct<<","<<s.merged_universes<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# sACN receive (S24.02, listen-only, TX OFF, probe sintetico)\n\n| id | name | purpose | policy | coverage | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.policy<<" | "<<s.coverage_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili receive: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.policy<<"/"<<p.scope<<" ] universes "<<p.universes<<" acceptTarget "<<p.accept_target_pct<<"% probeFrames "<<p.probe_frames<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.policy<<"|"<<p.scope
  <<"|"<<p.universes<<"|"<<p.accept_target_pct<<"|"<<p.loss_tolerance_pct<<"|"<<p.event_history<<"|"<<p.confidence_floor_pct
  <<"|"<<p.sources<<"|"<<p.probe_frames<<"|"<<p.ingest_budget_ms<<"|"<<p.malformed_budget<<"|"<<p.base_priority
  <<"|"<<p.expire_steps<<"|"<<p.receiver_cache<<"|"<<p.confidence_pct<<"|"<<p.drop_cap_pct<<"|"<<p.source_timeout_ms
  <<"|"<<p.sample_pct<<"|"<<p.min_headroom_pct<<"|"<<p.drop_cap<<"|"<<p.strict_sequence
  <<"|"<<p.confirm_required<<"|"<<p.allow_expire<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.policy=t[4];p.scope=t[5];
  p.universes=std::stoi(t[6]);p.accept_target_pct=std::stoi(t[7]);p.loss_tolerance_pct=std::stoi(t[8]);
  p.event_history=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.sources=std::stoi(t[11]);
  if(v1){p.probe_frames=6;p.ingest_budget_ms=16;p.malformed_budget=24;p.base_priority=100;
   p.expire_steps=1;p.receiver_cache=32;p.confidence_pct=80;p.drop_cap_pct=10;p.source_timeout_ms=2500;
   p.sample_pct=100;p.min_headroom_pct=10;p.drop_cap=4;p.strict_sequence=1;
   p.confirm_required=1;p.allow_expire=1;p.output_enabled=0;}
  else{p.probe_frames=std::stoi(t[12]);p.ingest_budget_ms=std::stoi(t[13]);
   p.malformed_budget=std::stoi(t[14]);p.base_priority=std::stoi(t[15]);
   p.expire_steps=std::stoi(t[16]);p.receiver_cache=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.drop_cap_pct=std::stoi(t[19]);
   p.source_timeout_ms=std::stoi(t[20]);p.sample_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.drop_cap=std::stoi(t[23]);
   p.strict_sequence=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_expire=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-SACNRXDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\nlistenOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-SACNRXDEPTH-2"&&lines[0]!="LUMEN-SACNRXDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-SACNRXDEPTH-1";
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
 std::ostringstream o;o<<"sacnrxdepth: "<<profiles_.size()<<" profili receive (probe sintetico sacnrx, nessun socket/sorgente reale), "<<templates_.size()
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
  g.id="sacnrx-"+slug(g.purpose+"-"+g.policy+"-tight");base=g.id;}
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
  <<" coverage "<<m.coverage_pct<<"% mergedUniverses "<<m.merged_universes
  <<" winningSources "<<m.winning_sources<<" dropped "<<m.dropped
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
 if(m.expired_sources>0&&!p->allow_expire){if(err)*err="stage rifiutato: expire non consentito";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/merge/accept-target";return false;}
 if(m.coverage_pct<p->accept_target_pct){if(err)*err="stage rifiutato: coverage receive sotto accept-target";return false;}
 if(p->sources==0){if(err)*err="stage rifiutato: nessuna sorgente dichiarata";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:sacnrx:"+p->id+":scope"+p->scope+":txOff";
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
   "\"malformedBudget\":%d,\"basePriority\":%d,\"expireSteps\":%d,\"receiverCache\":%d,"
   "\"confidencePct\":%d,\"dropCapPct\":%d,\"sourceTimeoutMs\":%d,\"samplePct\":%d,"
   "\"minHeadroomPct\":%d,\"dropCap\":%d,\"strictSequence\":%d,\"confirmRequired\":%d,"
   "\"allowExpire\":%d,\"coveragePct\":%d,\"mergedUniverses\":%d,\"violations\":%d,",
   p.universes,p.accept_target_pct,p.loss_tolerance_pct,p.event_history,
   p.confidence_floor_pct,p.sources,p.probe_frames,p.ingest_budget_ms,
   p.malformed_budget,p.base_priority,p.expire_steps,p.receiver_cache,
   p.confidence_pct,p.drop_cap_pct,p.source_timeout_ms,p.sample_pct,
   p.min_headroom_pct,p.drop_cap,p.strict_sequence,p.confirm_required,
   p.allow_expire,s.coverage_pct,s.merged_universes,s.violations);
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
} // namespace lumen::sacnrxdepth

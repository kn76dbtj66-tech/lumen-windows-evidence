#include "lumen/sqldepth/sqldepth.hpp"
#include "lumen/persist/persist.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::sqldepth {
namespace {
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"gen":o;}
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
 int v[]={x.table_groups,x.integrity_target_pct,x.checkpoint_pct,x.backup_keep,
  x.confidence_floor_pct,x.index_count,x.probe_rows,x.probe_budget_ms,
  x.error_budget,x.payload_kb,x.vacuum_steps,x.page_cache,
  x.confidence_pct,x.wal_cap_pct,x.lock_timeout_s,x.sync_pct,
  x.min_headroom_pct,x.byte_cap,x.strict_quality,x.confirm_required,
  x.allow_fallback,x.journal_kb,x.autosave_s,x.asset_cap,x.wal_required,
  x.backend_tier,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
const int kPayloads[]={640,854,1280,1600,1920,2560,3840};  // payload KB set
bool payload_ok(int r){for(int v:kPayloads)if(v==r)return true;return false;}
int snap_payload(double v){int best=kPayloads[0];
 for(int r:kPayloads)if(std::abs(r-v)<std::abs(best-v))best=r;return best;}
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}))return bad("purpose non valido");
 if(!in_list(x.policy,{"sqlite","wal","appendlog","auto","strict"}))return bad("policy non valida (sqlite|wal|appendlog|auto|strict)");
 if(!in_list(x.scope,{"project","asset","recent","backup"}))return bad("scope non valido (project|asset|recent|backup)");
 if(x.table_groups<1||x.table_groups>8)return bad("table-groups 1..8");
 if(x.integrity_target_pct<5||x.integrity_target_pct>95)return bad("integrity-target 5..95");
 if(x.checkpoint_pct<0||x.checkpoint_pct>20)return bad("reactivity 0..20");
 if(x.backup_keep<1||x.backup_keep>32)return bad("trail frames 1..32");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.index_count<0||x.index_count>8)return bad("index-count 0..8");
 if(x.probe_rows<1||x.probe_rows>32)return bad("sim frames 1..32");
 if(x.probe_budget_ms<10||x.probe_budget_ms>2000)return bad("sim budget 10..2000ms");
 if(x.error_budget<0||x.error_budget>64)return bad("dark budget 0..64");
 if(!payload_ok(x.payload_kb))return bad("payload-kb non standard (640..3840)");
 if(x.vacuum_steps<0||x.vacuum_steps>3)return bad("blend steps 0..3");
 if(x.page_cache<0||x.page_cache>128)return bad("frame cache 0..128");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.wal_cap_pct<0||x.wal_cap_pct>100)return bad("dark cap pct 0..100");
 if(x.lock_timeout_s<0||x.lock_timeout_s>120)return bad("hold seconds 0..120");
 if(x.sync_pct<5||x.sync_pct>150)return bad("sync-pct pct 5..150");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.byte_cap<0||x.byte_cap>400000)return bad("byte-cap 0..400000");
 if((x.strict_quality!=0&&x.strict_quality!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_fallback!=0&&x.allow_fallback!=1))return bad("flag db 0/1");
 if(x.journal_kb<240||x.journal_kb>2160||x.journal_kb%2)return bad("journal-kb 240..2160 pari");
 if(x.autosave_s<1||x.autosave_s>120)return bad("autosave 1..120");
 if(x.asset_cap<0||x.asset_cap>400)return bad("asset-cap 0..400");
 if(x.wal_required!=0&&x.wal_required!=1)return bad("wal-required 0/1");
 if(x.backend_tier<0||x.backend_tier>3)return bad("backend-tier 0..3");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, registry in memoria, nessun DB aperto)");
 return true;
}
DbMetrics db_metrics_uncached(const Profile& x){
 DbMetrics m;
 // Real lumen::persist probe, bounded and write-free: dynamic
 // SQLite availability/version + schema v2 constants from persist,
 // SHA-256/CRC-32 (persist implementations) over a deterministic
 // synthetic project payload (labelled synthetic; NO database file
 // is opened and nothing is written -- full WAL/integrity/txn
 // evidence is tests/persist). Table/index accounting is vs the
 // real v2 schema: 4 tables (projects/assets/recent/backups),
 // 3 lookup indexes. Verified fraction follows declared sync_pct.
 namespace ps=lumen::persist;
 bool sqlite_avail=ps::sqliteAvailable();
 std::string sqlite_ver=ps::sqliteLibraryVersion();
 bool needs_sqlite=(x.policy=="sqlite"||x.policy=="wal"||x.policy=="strict");
 int rows=std::max(1,x.probe_rows);
 int row_bytes=clampi(x.payload_kb*1024/std::max(1,rows*16),64,1024);
 long total=0,verified=0; int rows_ok=0,probes=0;
 std::string all; all.reserve((size_t)rows*row_bytes);
 for(int i=0;i<rows;i++){
  std::string payload="lumen-project|"+x.purpose+"|"+x.policy+"|"+x.scope+
   "|row"+std::to_string(i)+"|schema"+std::to_string(ps::kSchemaVersion)+"|";
  while((int)payload.size()<row_bytes)payload+=payload;
  payload.resize((size_t)row_bytes);
  std::string sha=ps::sha256Hex(payload);
  std::uint32_t crc=ps::crc32(
   reinterpret_cast<const std::uint8_t*>(payload.data()),payload.size());
  probes++;
  bool row_verified=(sha.size()==64&&crc!=0&&x.sync_pct>=40);
  if(row_verified)rows_ok++;
  total+=row_bytes;
  verified+=(long)std::lround(row_bytes*clampi(x.sync_pct,0,100)/100.0);
  all+=sha.substr(0,16);}
 m.checksum=ps::sha256Hex(all).substr(0,16);
 m.bytes_total=(int)total;m.bytes_verified=(int)verified;
 m.bytes_unverified=(int)(total-verified);m.bytes_unverified2=m.bytes_unverified;
 m.rows_ok=rows_ok;m.rows_probed=rows;m.rows_failed=rows-rows_ok;
 m.vacuum_passes=(x.vacuum_steps>0&&x.table_groups>1)
  ?(x.table_groups-1)*rows:0;
 m.probes=probes;m.probes_ok=(ps::kSchemaVersion==2)?probes:0;
 m.mean_row_bytes_x100=rows?(int)std::lround(100.0*total/rows):0;
 m.tables_used=std::min(x.table_groups,4);
 m.indexes_seen=std::min(x.index_count,3);
 m.missing_indexes=x.index_count>3?x.index_count-3:0;
 m.index_hits=(x.table_groups>1)?m.indexes_seen:0;
 m.eff_integrity_target_pct=x.integrity_target_pct;
 m.eff_index_count=x.index_count;
 m.eff_checkpoint_pct=x.checkpoint_pct;
 m.backend_name=x.policy+(sqlite_avail?":sqlite"+sqlite_ver:":sqlite-absent");
 m.scope_kind=x.scope;
 bool cache_ok=x.page_cache==0||rows*x.table_groups<=x.page_cache*4;
 bool fallback_risk=(x.policy=="appendlog"&&!x.allow_fallback);
 m.checkpoint_events=x.checkpoint_pct*rows;
 int coverage=total?clampi((int)std::lround(100.0*verified/total),0,100):0;
 coverage-=m.missing_indexes*5;
 if(x.table_groups>4)coverage-=(x.table_groups-4)*5;
 if(x.index_count==0)coverage-=30;
 if(needs_sqlite&&!sqlite_avail)coverage-=40;
 if(x.wal_required&&x.scope=="recent")coverage-=10;
 m.coverage_pct=clampi(coverage,0,100);
 m.eff_coverage_pct=m.coverage_pct;
 m.db_ok=cache_ok&&rows_ok>0&&ps::kSchemaVersion==2&&
  (!needs_sqlite||sqlite_avail);
 double cost=total/9216.0*0.35+probes*0.04;  // declared probe cost ms
 m.eff_headroom_pct=x.probe_budget_ms>0
  ?clampi((int)std::lround(100.0*(x.probe_budget_ms-cost)/x.probe_budget_ms),-100,100):0;
 m.within_budget=m.db_ok&&x.index_count>0&&
  m.bytes_unverified<=x.byte_cap&&
  m.coverage_pct>=x.integrity_target_pct&&cost<=x.probe_budget_ms&&
  (!fallback_risk||x.allow_fallback)&&
  (!x.strict_quality||m.coverage_pct>=std::min(98,x.integrity_target_pct+5));
 std::vector<std::string> codes;
 if(m.rows_failed>x.error_budget&&x.error_budget>0)codes.push_back("rows-failed-over-budget");
 if(x.error_budget==0&&m.rows_failed>0)codes.push_back("error-budget-zero");
 if(m.bytes_unverified>x.byte_cap)codes.push_back("unverified-bytes-over-cap");
 if(total>0&&100*m.bytes_unverified/total>x.wal_cap_pct)codes.push_back("unverified-pct-over-cap");
 if(m.coverage_pct<x.integrity_target_pct)codes.push_back("coverage-below-target");
 if(fallback_risk)codes.push_back("fallback-risk-not-allowed");
 if(x.index_count==0)codes.push_back("no-index");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.db_ok)codes.push_back("db-incomplete");
 if(!cache_ok)codes.push_back("page-cache-over");
 if(x.table_groups>1&&x.vacuum_steps==0)codes.push_back("tables-without-vacuum");
 if(x.strict_quality&&m.coverage_pct<std::min(98,x.integrity_target_pct+5))
  codes.push_back("strict-integrity-missing");
 if(m.rows_failed>0)codes.push_back("rows-failed");
 if(needs_sqlite&&!sqlite_avail)codes.push_back("sqlite-unavailable");
 if(x.wal_required&&x.scope=="recent")codes.push_back("wal-required-recent-scope");
 if(x.table_groups>4)codes.push_back("table-groups-over-schema");
 if(m.missing_indexes>0)codes.push_back("indexes-over-schema");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}

DbMetrics db_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,DbMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 DbMetrics m=db_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=db_metrics(x);
 s.coverage_pct=m.coverage_pct;
 s.rows_ok=m.rows_ok;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&m.violations.find("fallback-risk") == std::string::npos;
 int w=0;
 if(x.backup_keep>x.page_cache&&x.page_cache>0)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.coverage_pct<x.integrity_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.bytes_unverified>x.byte_cap)w++;
 if(x.index_count==0)w++;
 if(x.error_budget==0)w++;
 if(x.lock_timeout_s==0&&x.vacuum_steps>0)w++;
 if(x.page_cache==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.probe_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.coverage_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.bytes_unverified<=x.byte_cap&&m.within_budget&&m.coverage_pct>=x.integrity_target_pct&&x.index_count>0&&
   m.violations.find("fallback-risk") == std::string::npos;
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
 // backend policy keywords; output/start is never inferred
 if(has(t,"append")||has(t,"append-log")||has(t,"appendlog")){p.policy="appendlog";p.allow_fallback=1;signals++;}
 else if(has(t,"wal")||has(t,"journal")){p.policy="wal";p.wal_required=1;signals++;}
 else if(has(t,"strict")||has(t,"rigoroso")||has(t,"integrita")){p.policy="strict";signals++;}
 else if(has(t,"auto")||has(t,"fallback")){p.policy="auto";p.allow_fallback=1;signals++;}
 else if(has(t,"sqlite")||has(t,"database")||has(t," db")){p.policy="sqlite";signals++;}
 if(has(t,"backup")||has(t,"copia")){p.scope="backup";signals++;}
 else if(has(t,"recent")||has(t,"recenti")){p.scope="recent";signals++;}
 else if(has(t,"asset")||has(t,"media")){p.scope="asset";signals++;}
 else if(has(t,"progetto")||has(t,"project")||has(t,"show")){p.scope="project";signals++;}
 if(has(t,"accendi")||has(t,"turn on")||has(t,"avvia output")||has(t,"start output")||
    has(t,"physical output")||has(t,"invia dmx")||has(t,"send dmx")||has(t,"trasmetti ora")){
  p.note="output non inferito: TX OFF, solo registry DB in memoria";signals++;}
 if(has(t,"senza fallback")||has(t,"no fallback")){
  p.allow_fallback=0;signals++;}
 if(has(t,"fallback ok")||has(t,"consenti fallback")){p.allow_fallback=1;signals++;}
 if(has(t,"qualita rigorosa")||has(t,"strict quality")||has(t,"molto affidabile")){
  p.strict_quality=1;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"leggero")||has(t,"lightweight")||has(t,"rapido")||has(t,"quick")){
  p.table_groups=1;p.probe_rows=3;p.payload_kb=640;p.journal_kb=480;p.asset_cap=120;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.strict_quality=1;p.checkpoint_pct=12;signals++;}
 if(has(t,"tour")||has(t,"arena")||has(t,"stadio")){
  p.table_groups=3;p.backup_keep=12;signals++;}
 if(has(t,"sync pieno")||has(t,"full sync")){p.sync_pct=130;p.checkpoint_pct=16;signals++;}
 if(has(t,"delicato")||has(t,"calmo")){p.sync_pct=70;p.checkpoint_pct=5;signals++;}
 if(has(t,"bassa latenza")||has(t,"low latency")){p.backup_keep=2;signals++;}
 if(has(t,"wal")){p.backend_tier=1;signals++;}
 else if(has(t,"append")){p.backend_tier=2;signals++;}
 else if(has(t,"strict")){p.backend_tier=3;signals++;}
 else if(has(t,"auto")){p.backend_tier=0;signals++;}
 if(p.policy=="appendlog")p.integrity_target_pct=70;
 else if(p.policy=="auto")p.integrity_target_pct=80;
 else if(p.policy=="sqlite")p.integrity_target_pct=85;
 else if(p.policy=="wal")p.integrity_target_pct=90;
 else if(p.policy=="strict")p.integrity_target_pct=95;
 if(has(t,"10 mb")||has(t,"grande")||has(t,"large")){p.payload_kb=3840;p.journal_kb=2160;signals++;}
 else if(has(t,"medio")||has(t,"medium")){p.payload_kb=1920;p.journal_kb=1080;signals++;}
 else if(has(t,"piccolo")||has(t,"small")){p.payload_kb=640;p.journal_kb=480;signals++;}
 double v=0;
 if(num_near(t,{"tabelle","tables","gruppi"},v)&&v>=1&&v<=8){p.table_groups=(int)v;signals++;}
 if(num_near(t,{"indici","indexes","index"},v)&&v>=0&&v<=8){p.index_count=(int)v;signals++;}
 if(num_near(t,{"autosave"},v)&&v>=1&&v<=120){p.autosave_s=(int)v;signals++;}
 if(num_near(t,{"asset"},v)&&v>=0&&v<=400){p.asset_cap=(int)v;signals++;}
 if(num_near(t,{"righe","rows"},v)&&v>=1&&v<=32){p.probe_rows=(int)v;signals++;}
 if(num_near(t,{"checkpoint"},v)&&v>=0&&v<=20){p.checkpoint_pct=(int)v;signals++;}
 if(num_near(t,{"payload"},v)&&v>=640&&v<=3840){p.payload_kb=snap_payload(v);signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="sql-"+slug(p.purpose+"-"+p.policy+"-"+p.scope);
 p.name=p.purpose+" "+p.policy+" "+p.scope+" db";
 p.tags={p.purpose,p.policy,p.scope};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto tour sqlite wal progetto, chiedimi prima","concert"));
 profiles_.back().id="sql-concert-sqlite";profiles_.back().name="Concert SQLite WAL";profiles_.back().favorite=true;
 add(generate("DJ club appendlog backup rapido","club"));
 profiles_.back().id="sql-club-appendlog";profiles_.back().name="Club AppendLog Backup";
 add(generate("spettacolo teatrale strict progetto preciso","theatre"));
 profiles_.back().id="sql-theatre-strict";profiles_.back().name="Theatre Strict Project";profiles_.back().locked=true;
 add(generate("broadcast studio auto asset qualita rigorosa","broadcast"));
 profiles_.back().id="sql-broadcast-auto";profiles_.back().name="Broadcast Auto Asset";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert SQLite";templates_.back().locked=false;
 log("init 4 profili DB generati da descrizione");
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
  else if(op=="table-groups")c.table_groups=clampi(c.table_groups+num,1,8);
  else if(op=="integrity-target")c.integrity_target_pct=clampi(c.integrity_target_pct+num,5,95);
  else if(op=="reactivity")c.checkpoint_pct=clampi(c.checkpoint_pct+num,0,20);
  else if(op=="backup-keep")c.backup_keep=clampi(c.backup_keep+num,1,32);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="index-count")c.index_count=clampi(c.index_count+num,0,8);
  else if(op=="probe-rows")c.probe_rows=clampi(c.probe_rows+num,1,32);
  else if(op=="probe-budget")c.probe_budget_ms=clampi(c.probe_budget_ms+num,10,2000);
  else if(op=="error-budget")c.error_budget=clampi(c.error_budget+num,0,64);
  else if(op=="payload-kb"){int idx=0;for(int i=0;i<7;i++)if(kPayloads[i]==c.payload_kb)idx=i;c.payload_kb=kPayloads[clampi(idx+num,0,6)];}
  else if(op=="vacuum-steps")c.vacuum_steps=clampi(c.vacuum_steps+num,0,3);
  else if(op=="page-cache")c.page_cache=clampi(c.page_cache+num,0,128);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="wal-cap-pct")c.wal_cap_pct=clampi(c.wal_cap_pct+num,0,100);
  else if(op=="lock-timeout")c.lock_timeout_s=clampi(c.lock_timeout_s+num,0,120);
  else if(op=="sync-pct")c.sync_pct=clampi(c.sync_pct+num,5,150);
  else if(op=="byte-cap")c.byte_cap=clampi(c.byte_cap+num,0,400000);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="policy")c.policy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="strict-quality")c.strict_quality=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-fallback")c.allow_fallback=num?1:0;
  else if(op=="journal")c.journal_kb=clampi(c.journal_kb+num*2,240,2160);
  else if(op=="autosave")c.autosave_s=clampi(c.autosave_s+num,1,120);
  else if(op=="asset-cap")c.asset_cap=clampi(c.asset_cap+num,0,400);
  else if(op=="wal-required")c.wal_required=num?1:0;
  else if(op=="backend-tier")c.backend_tier=clampi(c.backend_tier+num,0,3);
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
 for(auto&p:o)keys.push_back(sort_idx==1?p.table_groups:sort_idx==2?p.integrity_target_pct:
  sort_idx==3?p.probe_rows:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.vacuum_steps:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo DB");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.purpose+"/"+p.policy+"/"+p.scope]++;
  auto m=db_metrics(p);
  if(p.backup_keep>p.page_cache&&p.page_cache>0)o.push_back(p.id+": backup-keep oltre page cache");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.coverage_pct<p.integrity_target_pct)o.push_back(p.id+": coverage sotto integrity-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom CPU sotto il minimo");
  if(m.bytes_unverified>p.byte_cap)o.push_back(p.id+": byte non verificati oltre cap");
  if(p.index_count==0)o.push_back(p.id+": nessun indice dichiarato");
  if(p.error_budget==0&&m.bytes_unverified2>0)o.push_back(p.id+": error-budget zero con righe fallite nel probe");
  if(m.missing_indexes>0)o.push_back(p.id+": indici oltre i 3 dello schema v2 nel probe");
  if(m.indexes_seen<p.index_count)o.push_back(p.id+": indici dichiarati oltre i 3 v2, non tutti esercitati nel probe");
  if(p.sync_pct<40)o.push_back(p.id+": sync basso, coverage a rischio");
  if(p.lock_timeout_s==0&&p.vacuum_steps>0)o.push_back(p.id+": lock-timeout zero con vacuum steps");
  if(p.page_cache==0)o.push_back(p.id+": page cache zero");
  if(p.description.empty())o.push_back(p.id+": descrizione DB assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.probe_budget_ms>100)o.push_back(p.id+": probe budget oltre 100ms");
  if(m.probes_ok==0)o.push_back(p.id+": probe persist rifiutato (sqlite/schema/cache)");
  if(p.wal_required&&p.scope=="recent")o.push_back(p.id+": wal richiesto con scope recent");
  if(p.autosave_s>60)o.push_back(p.id+": autosave oltre 60s, recupero piu lento");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo purpose/policy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,purpose,policy,scope,table_groups,energy_target,reactivity,backup_keep,confidence_floor,index_count,probe_rows,probe_budget_ms,error_budget,payload_kb,vacuum_steps,page_cache,confidence,coverage,rows_ok,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.policy<<","<<p.scope<<","<<p.table_groups<<","<<p.integrity_target_pct<<","<<p.checkpoint_pct<<","<<p.backup_keep<<","<<p.confidence_floor_pct<<","<<p.index_count<<","<<p.probe_rows<<","<<p.probe_budget_ms<<","<<p.error_budget<<","<<p.payload_kb<<","<<p.vacuum_steps<<","<<p.page_cache<<","<<p.confidence_pct<<","<<s.coverage_pct<<","<<s.rows_ok<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# SQLite project DB (S03.01, TX OFF, persist probe, no DB file opened)\n\n| id | name | purpose | policy | coverage | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.policy<<" | "<<s.coverage_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili DB: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.policy<<"/"<<p.scope<<" ] tableGroups "<<p.table_groups<<" integrityTarget "<<p.integrity_target_pct<<"% probeRows "<<p.probe_rows<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.policy<<"|"<<p.scope
  <<"|"<<p.table_groups<<"|"<<p.integrity_target_pct<<"|"<<p.checkpoint_pct<<"|"<<p.backup_keep<<"|"<<p.confidence_floor_pct
  <<"|"<<p.index_count<<"|"<<p.probe_rows<<"|"<<p.probe_budget_ms<<"|"<<p.error_budget<<"|"<<p.payload_kb
  <<"|"<<p.vacuum_steps<<"|"<<p.page_cache<<"|"<<p.confidence_pct<<"|"<<p.wal_cap_pct<<"|"<<p.lock_timeout_s
  <<"|"<<p.sync_pct<<"|"<<p.min_headroom_pct<<"|"<<p.byte_cap<<"|"<<p.strict_quality
  <<"|"<<p.confirm_required<<"|"<<p.allow_fallback<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0)
  <<"|"<<p.journal_kb<<"|"<<p.autosave_s<<"|"<<p.asset_cap<<"|"<<p.wal_required<<"|"<<p.backend_tier;return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.policy=t[4];p.scope=t[5];
  p.table_groups=std::stoi(t[6]);p.integrity_target_pct=std::stoi(t[7]);p.checkpoint_pct=std::stoi(t[8]);
  p.backup_keep=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.index_count=std::stoi(t[11]);
  if(v1){p.probe_rows=6;p.probe_budget_ms=16;p.error_budget=4;p.payload_kb=1280;
   p.vacuum_steps=1;p.page_cache=32;p.confidence_pct=80;p.wal_cap_pct=90;p.lock_timeout_s=30;
   p.sync_pct=100;p.min_headroom_pct=10;p.byte_cap=200000;p.strict_quality=1;
   p.confirm_required=1;p.allow_fallback=0;p.output_enabled=0;}
  else{p.probe_rows=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);
   p.error_budget=std::stoi(t[14]);p.payload_kb=std::stoi(t[15]);
   p.vacuum_steps=std::stoi(t[16]);p.page_cache=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.wal_cap_pct=std::stoi(t[19]);
   p.lock_timeout_s=std::stoi(t[20]);p.sync_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.byte_cap=std::stoi(t[23]);
   p.strict_quality=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_fallback=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";
   if(t.size()>37){p.journal_kb=std::stoi(t[33]);p.autosave_s=std::stoi(t[34]);
    p.asset_cap=std::stoi(t[35]);p.wal_required=std::stoi(t[36]);
    p.backend_tier=std::stoi(t[37]);}}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-SQLDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\nprobeOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-SQLDEPTH-2"&&lines[0]!="LUMEN-SQLDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-SQLDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("modelOnly=",0)==0||l.rfind("probeOnly=",0)==0)continue;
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
 std::ostringstream o;o<<"sqldepth: "<<profiles_.size()<<" profili DB (probe persist sha/crc/sqlite, nessun file DB aperto), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.purpose<<"/"<<p.policy<<" integrityTarget "<<p.integrity_target_pct
  <<"% indexes "<<p.index_count<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(purpose)+" "+std::string(tags);
 if(energy>=75)desc+=" sync pieno";
 else if(energy>0&&energy<=30)desc+=" delicato calmo";
 Profile g=generate(desc,purpose);
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.purpose+"/"+p.policy+"/"+p.scope;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: tighten deterministically, never loosen safety
  g.scope=g.scope=="recent"?"project":"recent";
  g.integrity_target_pct=clampi(g.integrity_target_pct+5,5,95);
  g.id="sql-"+slug(g.purpose+"-"+g.policy+"-tight");base=g.id;}
 while(find(g.id))g.id=base+"-"+std::to_string(++k);
 if(fav_only){bool any=false;for(auto&p:profiles_)if(p.favorite)any=true;
  if(!any){if(err)*err="nessun preferito come riferimento";return std::nullopt;}}
 Proposal pr;pr.profile=g;pr.purpose=std::string(purpose);
 pr.score=stats(g).score/100.0;
 pr.rationale="generato da descrizione '"+desc+"': purpose "+g.purpose+", backend "+g.policy+
  ", scope "+g.scope+", confidenza "+std::to_string(g.confidence_pct)+"%";
 return pr;
}
std::string Registry::preview(const Proposal& p)const{
 auto s=stats(p.profile);auto m=db_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima DB "<<p.profile.name<<" ["<<p.profile.purpose<<"/"<<p.profile.policy<<"/"<<p.profile.scope
  <<"] probeRows "<<p.profile.probe_rows<<" tableGroups "<<p.profile.table_groups
  <<" coverage "<<m.coverage_pct<<"% rowsOk "<<m.rows_ok
  <<" bytesVerified "<<m.bytes_verified<<" bytesUnverified "<<m.bytes_unverified
  <<" tablesUsed "<<m.tables_used<<" headroom "<<m.eff_headroom_pct
  <<"% bytesUnverified "<<m.bytes_unverified2<<" probesOk "<<m.probes_ok<<"/"<<m.probes<<" meanRowBytesX100 "<<m.mean_row_bytes_x100<<" backend "<<m.backend_name
  <<" checksum "<<m.checksum<<" scope "<<m.scope_kind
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
  "; probe persist etichettato (sha256/crc/sqlite/schema v2), payload sintetico bounded, strict quality, confirm richiesto, output OFF; apply scrive solo nel registry, nessun file DB aperto (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=db_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.bytes_unverified>p->byte_cap){if(err)*err="stage rifiutato: byte non verificati oltre cap";return false;}
 if(m.violations.find("fallback-risk")!=std::string::npos&&!p->allow_fallback){if(err)*err="stage rifiutato: fallback non consentito";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/integrity-target";return false;}
 if(m.coverage_pct<p->integrity_target_pct){if(err)*err="stage rifiutato: coverage sotto integrity-target";return false;}
 if(p->index_count==0){if(err)*err="stage rifiutato: nessun indice dichiarato";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:sql:"+p->id+":scope"+p->scope+":txOff";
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
   "\",\"tableGroups\":%d,\"integrityTargetPct\":%d,\"checkpointPct\":%d,\"backupKeep\":%d,"
   "\"confidenceFloorPct\":%d,\"indexCount\":%d,\"probeRows\":%d,\"probeBudgetMs\":%d,"
   "\"errorBudget\":%d,\"payloadKb\":%d,\"vacuumSteps\":%d,\"pageCache\":%d,"
   "\"confidencePct\":%d,\"walCapPct\":%d,\"lockTimeoutS\":%d,\"syncPct\":%d,"
   "\"minHeadroomPct\":%d,\"byteCap\":%d,\"strictQuality\":%d,\"confirmRequired\":%d,"
   "\"allowFallback\":%d,\"journalKb\":%d,\"autosaveS\":%d,\"assetCap\":%d,\"walRequired\":%d,\"backendTier\":%d,\"coveragePct\":%d,\"rowsOk\":%d,\"violations\":%d,",
   p.table_groups,p.integrity_target_pct,p.checkpoint_pct,p.backup_keep,
   p.confidence_floor_pct,p.index_count,p.probe_rows,p.probe_budget_ms,
   p.error_budget,p.payload_kb,p.vacuum_steps,p.page_cache,
   p.confidence_pct,p.wal_cap_pct,p.lock_timeout_s,p.sync_pct,
   p.min_headroom_pct,p.byte_cap,p.strict_quality,p.confirm_required,
   p.allow_fallback,p.journal_kb,p.autosave_s,p.asset_cap,p.wal_required,p.backend_tier,s.coverage_pct,s.rows_ok,s.violations);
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
} // namespace lumen::sqldepth

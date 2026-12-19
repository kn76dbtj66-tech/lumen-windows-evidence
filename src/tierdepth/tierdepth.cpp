#include "lumen/tierdepth/tierdepth.hpp"
#include "lumen/converse3/converse3.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <functional>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::tierdepth {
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
int hexv(char c){return c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;}
std::string unesc(std::string_view s){std::string o;o.reserve(s.size());
 for(size_t i=0;i<s.size();i++){
 if(s[i]=='%'&&i+2<s.size()&&hexv(s[i+1])>=0&&hexv(s[i+2])>=0){
  o+=char(hexv(s[i+1])*16+hexv(s[i+2]));i+=2;}
 else o+=s[i];}return o;}
void esc_into(std::string&o,std::string_view s){char b[4];
 for(unsigned char c:s){if(std::isalnum(c)||c=='-'||c=='_'||c=='.')o+=char(c);
 else{std::snprintf(b,sizeof b,"%%%02X",c);o+=b;}}}
void jesc_into(std::string&o,std::string_view s){char b[8];
 for(unsigned char c:s){if(c=='"'||c=='\\'){o+='\\';o+=char(c);}
 else if(c=='\n')o+="\\n";else if(c=='\t')o+="\\t";else if(c=='\r')o+="\\r";
 else if(c<0x20){std::snprintf(b,sizeof b,"\\u%04x",c);o+=b;}else o+=char(c);}}
std::vector<std::string> split(std::string_view s,char d){std::vector<std::string>o;size_t a=0;
 while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));
 if(p==std::string_view::npos)break;
 a=p+1;}return o;}
std::string jesc(std::string_view s){std::string o;char b[8];for(unsigned char c:s){
 if(c=='"'||c=='\\'){o+='\\';o+=char(c);}
 else if(c=='\n')o+="\\n";else if(c=='\t')o+="\\t";else if(c=='\r')o+="\\r";
 else if(c<0x20){std::snprintf(b,sizeof b,"\\u%04x",c);o+=b;}else o+=char(c);}return o;}
std::string tags_str(const Profile&x){std::string o;for(size_t i=0;i<x.tags.size();i++){if(i)o+=",";o+=x.tags[i];}return o;}
bool fail(std::string*e,const char*m){if(e)*e=m;return false;}
bool tier_ok_fn(std::string_view k){return k=="tiny"||k=="small"
 ||k=="medium"||k=="rules";}
int tier_params_x10(std::string_view k){return k=="tiny"?5:k=="small"?15:k=="medium"?30:0;}
converse3::AiTier ai_tier(std::string_view k){return k=="tiny"?converse3::AiTier::Tiny
 :k=="small"?converse3::AiTier::Small:k=="medium"?converse3::AiTier::Medium
 :converse3::AiTier::RulesOnly;}
bool install_ok(std::string_view k){return k=="verified-only"||k=="locked-down"
 ||k=="offline-manual"||k=="rules-fallback";}
const int kRamBudget[]={256,512,1024,2048,4096,8192,16384,32768};
bool ram_budget_ok(int r){for(int v:kRamBudget)if(v==r)return true;return false;}
int snap_ram_budget(int r,int steps){int i=3;for(int k=0;k<8;k++)if(kRamBudget[k]==r)i=k;
 return kRamBudget[std::clamp(i+steps,0,7)];}
std::string line_of(const Profile&x){std::string o;o.reserve(160+x.models.size());
 o+="profile ";esc_into(o,x.id);o+=' ';esc_into(o,x.name);o+=' ';
 esc_into(o,x.tier);o+=' ';esc_into(o,x.install_policy);
 auto num=[&](int v){o+=' ';o+=std::to_string(v);};
 num(x.model_cap);num(x.ram_budget_mb);num(x.timeout_ms);num(x.threads);
 num(x.unverified_cap);num(x.context_cap_k);num(x.reply_cap);
 num(x.quant_count);num(x.cpu_load_pct);num(x.complexity_pct);
 num(x.confidence_pct);num(x.license_flag);num(x.backend_present);
 num(x.streaming_flag);num(x.output_enabled);
 num(x.locked?1:0);num(x.favorite?1:0);
 o+=' ';esc_into(o,tags_str(x));o+=' ';esc_into(o,x.note);
 o+=' ';esc_into(o,x.models);return o;}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:23u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.tier=unesc(t[i++]);
 if(v1){x.model_cap=std::stoi(t[i++]);x.ram_budget_mb=std::stoi(t[i++]);
  x.timeout_ms=std::stoi(t[i++]);x.threads=std::stoi(t[i++]);return true;}
 x.install_policy=unesc(t[i++]);x.model_cap=std::stoi(t[i++]);
 x.ram_budget_mb=std::stoi(t[i++]);x.timeout_ms=std::stoi(t[i++]);
 x.threads=std::stoi(t[i++]);x.unverified_cap=std::stoi(t[i++]);
 x.context_cap_k=std::stoi(t[i++]);x.reply_cap=std::stoi(t[i++]);
 x.quant_count=std::stoi(t[i++]);x.cpu_load_pct=std::stoi(t[i++]);
 x.complexity_pct=std::stoi(t[i++]);x.confidence_pct=std::stoi(t[i++]);
 x.license_flag=std::stoi(t[i++]);x.backend_present=std::stoi(t[i++]);
 x.streaming_flag=std::stoi(t[i++]);x.output_enabled=std::stoi(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);if(i<t.size())x.models=unesc(t[i++]);return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.tier+"|"+x.install_policy
 +"|"+std::to_string(x.model_cap)+"|"+std::to_string(x.ram_budget_mb)
 +"|"+std::to_string(x.timeout_ms)+"|"+std::to_string(x.threads)
 +"|"+std::to_string(x.streaming_flag)+"|"+x.models;}
} // namespace
Stats stats(const Profile&x){
 // Cache by full relevant profile: bench state_json over 1000
 // profiles must stay <16ms; derivation is deterministic.
 static std::unordered_map<std::string,Stats> cache;
 std::string key=x.tier+"|"+x.install_policy+"|"+std::to_string(x.model_cap)
  +"|"+std::to_string(x.ram_budget_mb)+"|"+std::to_string(x.timeout_ms)
  +"|"+std::to_string(x.threads)+"|"+std::to_string(x.unverified_cap)
  +"|"+std::to_string(x.context_cap_k)+"|"+std::to_string(x.reply_cap)
  +"|"+std::to_string(x.quant_count)+"|"+std::to_string(x.cpu_load_pct)
  +"|"+std::to_string(x.complexity_pct)+"|"+std::to_string(x.confidence_pct)
  +"|"+std::to_string(x.license_flag)+"|"+std::to_string(x.backend_present)
  +"|"+std::to_string(x.streaming_flag)+"|"+std::to_string(x.output_enabled)
  +"|"+x.models;
 auto hit=cache.find(key);if(hit!=cache.end())return hit->second;
 Stats st;st.active=x.install_policy;st.models_bytes=int(x.models.size());
 st.awaiting_backend=x.tier!="rules"&&x.backend_present==0;
 // Real converse3 derivation from declared models (registry only:
 // no file opened/downloaded, no inference, TX OFF).
 std::vector<converse3::ModelDescriptor> descs;
 std::set<std::string> quants,ids;int parse_errors=0,params_sum=0,max_ctx=0;
 double resident_sum=0;
 if(!x.models.empty())for(auto&tok:split(x.models,';')){
  if(tok.empty())continue;
  auto f=split(tok,':');
  if(f.size()<8){parse_errors++;continue;}
  converse3::ModelDescriptor d;d.id=f[0];d.name=f[0];
  auto q=converse3::quantFromString(f[2]);
  if(!q||*q==converse3::QuantFormat::None){parse_errors++;continue;}
  d.quant=*q;
  try{int px10=std::stoi(f[1]);d.paramsB=px10/10.0;
   d.contextTokens=size_t(std::stoi(f[3]));d.fileSizeMb=std::stod(f[4]);
   d.verified=f[5]=="1";d.license=f[6]=="1"?"declared":"";
   d.languages={f[7]};if(f.size()>8)d.sha256=f[8];
   if(px10<=0||px10>200||d.contextTokens<512){parse_errors++;continue;}
   params_sum+=px10;
  }catch(...){parse_errors++;continue;}
  d.localPath="declared/"+d.id;  // declared only, never probed
  d.instructionTuned=true;
  if(!ids.insert(d.id).second)st.descriptor_errors++;
  quants.insert(converse3::toString(d.quant));
  max_ctx=std::max(max_ctx,int(d.contextTokens));
  resident_sum+=converse3::estimateResidentMb(d.paramsB,d.quant,d.contextTokens);
  auto v=converse3::validateDescriptor(d);
  if(!v.ok)st.descriptor_errors+=int(v.errors.size());
  if(d.verified&&v.ok)st.verified_count++;
  descs.push_back(d);}
 st.model_count=int(descs.size());
 st.unverified_count=st.model_count-st.verified_count;
 st.unique_quants=int(quants.size());
 st.params_mean_x10=st.model_count?params_sum/st.model_count:0;
 st.resident_mb=int(std::lround(resident_sum));
 for(auto&t:converse3::catalogTemplates())
  if(int(std::lround(t.paramsB*10))<=tier_params_x10(x.tier))st.catalog_hits++;
 // Tier-capped verified selection via real selectModel: declared
 // RAM budget is the free-RAM ceiling, complexity is thermal proxy.
 std::vector<converse3::ModelDescriptor> eligible;
 for(auto&d:descs)if(int(std::lround(d.paramsB*10))<=tier_params_x10(x.tier)
    &&int(d.contextTokens)<=x.context_cap_k*1024)eligible.push_back(d);
 converse3::HardwareInfo hw;hw.logicalCores=std::max(2,x.threads*2);
 hw.ramGB=x.ram_budget_mb/1024.0+8.0;hw.ramAvailableGB=x.ram_budget_mb/1024.0;
 auto sel=converse3::selectModel(eligible,hw,converse3::PowerMode::Balanced,
                                 std::clamp(x.complexity_pct,0,100)/200.0);
 auto plan=converse3::planForTier(ai_tier(x.tier),hw.logicalCores);
 converse3::PowerState pw;pw.cpuLoad01=std::clamp(x.cpu_load_pct,0,100)/100.0;
 pw.thermal01=std::clamp(x.complexity_pct,0,100)/200.0;
 pw.freeRamMb=x.ram_budget_mb;pw.logicalCores=hw.logicalCores;
 auto deg=converse3::evaluateDegrade(plan,pw);
 st.degrade_level=converse3::toString(deg.level);
 st.plan_context_tokens=int(sel.plan.contextTokens);
 if(sel.model&&x.tier!="rules"){
  st.selected_id=sel.model->id;
  st.selected_params_x10=int(std::lround(sel.model->paramsB*10));
  st.selected_resident_mb=int(std::lround(converse3::estimateResidentMb(
   sel.model->paramsB,sel.model->quant,
   std::min(sel.model->contextTokens,size_t(x.context_cap_k*1024)))));
 }else{st.rules_fallback=true;st.selected_resident_mb=16;}
 bool caps_ok=st.model_count<=x.model_cap
  &&st.unverified_count<=x.unverified_cap
  &&max_ctx<=x.context_cap_k*1024
  &&(x.quant_count==0||st.unique_quants<=x.quant_count)
  &&st.selected_resident_mb<=x.ram_budget_mb&&parse_errors==0;
 st.budget_pct=x.ram_budget_mb>0?int(std::clamp(std::lround(
  100.0*st.selected_resident_mb/x.ram_budget_mb),0L,100L)):100;
 st.license_blocked=st.model_count>0&&x.license_flag==0;
 st.degraded=parse_errors>0||st.descriptor_errors>0||!caps_ok
  ||st.budget_pct>80||x.cpu_load_pct>65
  ||(x.tier!="rules"&&st.model_count==0)
  ||(x.tier!="rules"&&st.rules_fallback)
  ||deg.level==converse3::DegradeLevel::Minimal
  ||deg.level==converse3::DegradeLevel::RulesOnly
  ||deg.level==converse3::DegradeLevel::Emergency;
 int sel_px=st.selected_params_x10?st.selected_params_x10:tier_params_x10(x.tier);
 st.est_latency_us=x.tier=="rules"?200:int(std::lround(
  (200.0+sel_px*300.0/std::max(1,x.threads))
  *(100+std::clamp(x.cpu_load_pct,0,100)+std::clamp(x.complexity_pct,0,100))/100.0));
 st.load_pct=std::clamp(x.cpu_load_pct+st.budget_pct/4
  +(st.est_latency_us>10000?10:0),0,100);
 st.valid=st.tier_ok=parse_errors==0&&!st.awaiting_backend
  &&!st.license_blocked&&caps_ok
  &&(x.tier=="rules"||!st.rules_fallback);
 st.safety_ok=st.tier_ok&&x.output_enabled==0&&x.license_flag!=0
  &&x.quant_count>=1&&x.confidence_pct>=50&&st.est_latency_us<=10000
  &&x.tier!="rules"&&x.install_policy!="locked-down"
  &&st.unverified_count==0&&st.descriptor_errors==0&&!st.rules_fallback;
 st.state=st.license_blocked?"license-blocked"
  :st.awaiting_backend?"awaiting-backend"
  :parse_errors>0?"parse-error"
  :st.rules_fallback?"rules-fallback"
  :st.degraded?"degraded":"ready";
 st.code=st.awaiting_backend?"no-backend"
  :st.license_blocked?"no-license"
  :parse_errors>0?"parse-error"
  :st.rules_fallback?"rules-only"
  :st.degraded?"caps-exceeded":"registry-only";
 st.warnings=parse_errors+st.descriptor_errors;
 if(st.degraded)st.warnings++;
 if(st.budget_pct>80)st.warnings++;
 if(st.est_latency_us>10000)st.warnings++;
 if(x.complexity_pct>85)st.warnings++;
 if(x.quant_count==0)st.warnings++;
 if(x.cpu_load_pct>65)st.warnings++;
 if(x.streaming_flag==0&&x.tier!="rules")st.warnings++;
 if(x.install_policy=="locked-down")st.warnings++;
 if(st.unverified_count>0)st.warnings++;
 if(st.model_count==0&&x.tier!="rules")st.warnings++;
 double sc=100;
 if(st.license_blocked)sc-=55;
 if(st.awaiting_backend)sc-=45;
 if(parse_errors>0)sc-=40;
 if(st.descriptor_errors>0)sc-=std::min(30,st.descriptor_errors*10);
 if(st.degraded)sc-=10;
 if(st.budget_pct>80)sc-=10;else if(st.budget_pct>50)sc-=5;
 if(st.est_latency_us>10000)sc-=15;else if(st.est_latency_us>5000)sc-=5;
 if(x.confidence_pct<50)sc-=12;
 if(x.complexity_pct>85)sc-=10;else if(x.complexity_pct>70)sc-=5;
 if(x.quant_count==0)sc-=4;
 if(!st.safety_ok)sc-=20;
 sc-=std::min(15,st.warnings*3);
 st.score=int(std::clamp(std::lround(sc),0L,100L));
 st.grade=st.score>=90?"A":st.score>=75?"B":st.score>=60?"C":st.score>=40?"D":"F";
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,st);return st;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!tier_ok_fn(x.tier))return fail(e,"tier sconosciuto (tiny/small/medium/rules)");
 if(!install_ok(x.install_policy))
  return fail(e,"install sconosciuta (verified-only/offline-manual/rules-fallback/locked-down)");
 if(x.model_cap<1||x.model_cap>16)return fail(e,"model cap fuori range 1..16");
 if(!ram_budget_ok(x.ram_budget_mb))
  return fail(e,"ram budget fuori set dichiarato (256,512,1024,2048,4096,8192,16384,32768)");
 if(x.timeout_ms<0||x.timeout_ms>30000)
  return fail(e,"timeout fuori range 0..30000 ms");
 if(x.threads<1||x.threads>16)return fail(e,"threads fuori range 1..16");
 if(x.unverified_cap<0||x.unverified_cap>7)return fail(e,"unverified cap fuori range 0..7");
 if(x.context_cap_k<1||x.context_cap_k>64
    ||(x.context_cap_k&(x.context_cap_k-1))!=0)
  return fail(e,"context cap fuori range 1..64k o non potenza di due");
 if(x.reply_cap<1||x.reply_cap>60)return fail(e,"reply cap fuori range 1..60 (x16 token)");
 if(x.quant_count<0||x.quant_count>8)return fail(e,"quant count fuori range 0..8");
 if(x.models.size()>8192)return fail(e,"models oltre 8192 caratteri nel modello registry");
 if(x.cpu_load_pct<0||x.cpu_load_pct>80)return fail(e,"carico cpu simulato fuori range 0..80");
 if(x.complexity_pct<0||x.complexity_pct>100)return fail(e,"complessita dichiarata fuori range 0..100");
 if(x.confidence_pct<0||x.confidence_pct>100)
  return fail(e,"confidenza dichiarata fuori range 0..100");
 if((x.license_flag!=0&&x.license_flag!=1)
    ||(x.backend_present!=0&&x.backend_present!=1)
    ||(x.streaming_flag!=0&&x.streaming_flag!=1))
  return fail(e,"flag license/backend/streaming devono essere 0|1");
 if(x.tier=="rules"&&x.install_policy!="rules-fallback"
    &&x.install_policy!="locked-down")
  return fail(e,"tier rules richiede install rules-fallback o locked-down");
 if(x.tier=="medium"&&x.ram_budget_mb<2048)
  return fail(e,"tier medium richiede ram budget >=2048MB nel modello registry");
 if(x.tier=="rules"&&x.threads>2)
  return fail(e,"rules: threads max 2 nel modello registry");
 if(x.tier=="rules"&&x.timeout_ms!=0)
  return fail(e,"rules: timeout deve essere 0 (nessuna generazione LM)");
 if(x.install_policy=="locked-down"&&x.model_cap>4)
  return fail(e,"locked-down: model cap max 4 nel modello registry");
 if(x.streaming_flag==1&&x.backend_present==0&&x.tier!="rules")
  return fail(e,"streaming dichiarato richiede backend nel modello registry");
 if(x.output_enabled!=0)
  return fail(e,"output_enabled deve restare 0 (TX OFF interlock)");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="tier-small-live";a.name="Live small verificato";
 a.tier="small";a.install_policy="verified-only";a.model_cap=8;a.ram_budget_mb=2048;
 a.timeout_ms=12000;a.threads=4;a.unverified_cap=2;a.context_cap_k=8;
 a.reply_cap=20;a.quant_count=3;a.cpu_load_pct=2;
 a.complexity_pct=35;a.confidence_pct=90;
 a.models="small15:15:Q4_K_M:8192:900:1:1:it:aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa;tiny05:5:Q4_K_M:4096:300:1:1:it:bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb;small15q8:15:Q8_0:8192:1594:1:1:en:cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc";
 a.favorite=true;a.tags={"concert","small"};
 a.note="seed demo, sha placeholder dichiarati, nessun file/inferenza";
 Profile b;b.id="tier-tiny-theatre";b.name="Teatro tiny offline";
 b.tier="tiny";b.install_policy="offline-manual";b.model_cap=8;b.ram_budget_mb=1024;
 b.timeout_ms=8000;b.threads=2;b.unverified_cap=3;b.context_cap_k=4;
 b.reply_cap=12;b.quant_count=2;b.cpu_load_pct=3;
 b.complexity_pct=45;b.confidence_pct=88;
 b.models="tiny05:5:Q4_K_M:4096:300:1:1:it:bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb;tiny05q8:5:Q8_0:4096:531:0:1:en:dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd";
 b.tags={"theatre","tiny"};
 Profile c;c.id="tier-rules-club";c.name="Club rules locked";
 c.tier="rules";c.install_policy="locked-down";c.model_cap=4;c.ram_budget_mb=256;
 c.timeout_ms=0;c.threads=1;c.unverified_cap=0;c.context_cap_k=4;
 c.reply_cap=12;c.quant_count=1;c.cpu_load_pct=8;
 c.streaming_flag=0;c.complexity_pct=55;c.confidence_pct=70;
 c.models="";
 c.tags={"club","rules"};
 profiles_={a,b,c};
 Profile tt=a;tt.id="tpl-small";tt.name="Small tier";templates_.push_back(tt);
 tt=b;tt.id="tpl-tiny";tt.name="Tiny tier";templates_.push_back(tt);
 tt=c;tt.id="tpl-rules";tt.name="Rules tier";templates_.push_back(tt);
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
  auto delta=[&](int&field,int lo,int hi){int old=field;
      int v=std::clamp(field+num,lo,hi);field=v;
      ok=v!=old&&validate(*q);if(!ok)field=old;};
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
  else if(op=="modelcap")delta(q->model_cap,1,16);
  else if(op=="rambudget"){int old=q->ram_budget_mb;
      int v=snap_ram_budget(old,num);q->ram_budget_mb=v;
      ok=v!=old&&validate(*q);if(!ok)q->ram_budget_mb=old;}
  else if(op=="timeout")delta(q->timeout_ms,0,30000);
  else if(op=="threads")delta(q->threads,1,16);
  else if(op=="unverifiedcap")delta(q->unverified_cap,0,7);
  else if(op=="contextcap"){int old=q->context_cap_k;int v=old;for(int k=0;k<num;k++)v*=2;for(int k=0;k<-num;k++)v/=2;v=std::clamp(v,1,64);q->context_cap_k=v;ok=v!=old&&validate(*q);if(!ok)q->context_cap_k=old;}
  else if(op=="replycap")delta(q->reply_cap,1,60);
  else if(op=="quants")delta(q->quant_count,0,8);
  else if(op=="cpuload")delta(q->cpu_load_pct,0,80);
  else if(op=="complexity")delta(q->complexity_pct,0,100);
  else if(op=="confidence")delta(q->confidence_pct,0,100);
  else if(op=="tier"){Profile cand=*q;cand.tier=std::string(arg);
      ok=tier_ok_fn(arg)&&q->tier!=arg&&validate(cand);
      if(ok)q->tier=std::string(arg);}
  else if(op=="install"){Profile cand=*q;cand.install_policy=std::string(arg);
      ok=install_ok(arg)&&q->install_policy!=arg&&validate(cand);
      if(ok)q->install_policy=std::string(arg);}
  else ok=false;
  if(ok)r.changed++;}
 log("batch "+std::string(op));return r;}
std::vector<Profile> Registry::search(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{std::vector<Profile>o;
 std::string needle=lower(std::string(text));
 for(auto&x:profiles_){if(fav&&!x.favorite)continue;
  if(locked&&!x.locked)continue;
  if(!tag.empty()&&std::find(x.tags.begin(),x.tags.end(),tag)==x.tags.end())continue;
  if(!needle.empty()&&!has(x.id,needle)&&!has(x.name,needle)
     &&!has(x.tier,needle)&&!has(x.install_policy,needle)
     &&!has(tags_str(x),needle)&&!has(x.note,needle)
     &&!has(x.models,needle))continue;
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].model_cap;break;case 2:k=st.model_count;break;
    case 3:k=st.score;break;case 4:k=o[i].ram_budget_mb;break;
    case 5:k=st.est_latency_us;break;default:k=0;}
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
  if(s.license_blocked)o.push_back(x.id+": licenza non dichiarata (intent bloccato)");
  if(s.awaiting_backend)o.push_back(x.id+": nessun backend LM dichiarato (awaiting-backend)");
  if(s.degraded)o.push_back(x.id+": tier degradato (parse/descriptor/caps/budget RAM)");
  if(s.unverified_count>0)o.push_back(x.id+": modelli unverified/invalid nel registry");
  if(x.ram_budget_mb>8192)o.push_back(x.id+": ram budget >8192MB (tier pesante)");
  if(s.descriptor_errors>0)o.push_back(x.id+": descriptor converse3 invalidi (sha/licenza/file-size)");
  if(s.rules_fallback&&x.tier!="rules")o.push_back(x.id+": nessun modello verificato selezionato, fallback rules");
  if(x.models.empty())o.push_back(x.id+": models vuoti");
  if(s.model_count==0&&x.tier!="rules")o.push_back(x.id+": nessun modello dichiarato per il tier");
  if(s.est_latency_us>10000)o.push_back(x.id+": latenza stimata >10ms (dichiarata, non misurata)");
  if(s.budget_pct>80)o.push_back(x.id+": ram budget usato >80%");
  if(x.complexity_pct>85)o.push_back(x.id+": complessita dichiarata >85%");
  if(x.quant_count==0)o.push_back(x.id+": nessun quant dichiarato");
  if(x.confidence_pct<50)o.push_back(x.id+": confidenza <50% (stage bloccato)");
  if(!s.safety_ok)o.push_back(x.id+": safety gate tier non verificato");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");
  if(!combos.insert(x.tier+"/"+x.install_policy+"/"+std::to_string(x.model_cap)).second)
   o.push_back(x.id+": combo tier/install/model-cap duplicata nel registry");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::string o;
 o.reserve(128+profiles_.size()*160);
 if(fmt==1)o+="id,name,tier,install,model_cap,ram_budget_mb,timeout_ms,threads,unverified_cap,context_cap_k,state,active,model_count,degraded,awaiting_backend,tier_ok,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o+="| id | name | tier | model_cap | state | grade |\n|---|---|---|---|---|---|\n";
 else o+="TIERDEPTH REPORT (registry, intent only, converse3 descriptor/select/degrade reali, no output, TX OFF)\n";
 for(auto&x:profiles_){auto st=stats(x);
  if(fmt==1){o+=x.id;o+=',';o+=x.name;o+=',';o+=x.tier;o+=',';
   o+=x.install_policy;
   auto num=[&](int v){o+=',';o+=std::to_string(v);};
   num(x.model_cap);num(x.ram_budget_mb);num(x.timeout_ms);num(x.threads);
   num(x.unverified_cap);num(x.context_cap_k);
   o+=',';o+=st.state;o+=',';o+=st.active;
   num(st.model_count);num(st.degraded?1:0);num(st.awaiting_backend?1:0);
   num(st.tier_ok?1:0);num(st.score);
   o+=',';o+=st.grade;num(x.locked?1:0);num(x.favorite?1:0);
   o+=',';o+=tags_str(x);o+='\n';}
  else if(fmt==2){o+="| ";o+=x.id;o+=" | ";o+=x.name;o+=" | ";o+=x.tier;
   o+=" | ";o+=std::to_string(x.model_cap);o+=" | ";o+=st.state;
   o+=" | ";o+=st.grade;o+=" |\n";}
  else{o+=x.id;o+=' ';o+=x.name;o+=" tier=";o+=x.tier;
   o+=" install=";o+=x.install_policy;
   o+=" modelcap";o+=std::to_string(x.model_cap);
   o+=" rambudget=";o+=std::to_string(x.ram_budget_mb);
   o+=" timeout=";o+=std::to_string(x.timeout_ms);
   o+=" threads=";o+=std::to_string(x.threads);
   o+=" unverifiedcap=";o+=std::to_string(x.unverified_cap);
   o+=" contextcap=";o+=std::to_string(x.context_cap_k);
   o+=" state=";o+=st.state;o+=" active=";o+=st.active;
   o+=" model_count=";o+=std::to_string(st.model_count);
   o+=" degraded=";o+=std::to_string(st.degraded?1:0);
   o+=" awaitingBackend=";o+=std::to_string(st.awaiting_backend?1:0);
   o+=" tierOk=";o+=std::to_string(st.tier_ok?1:0);
   o+=" score=";o+=std::to_string(st.score);o+=st.grade;
   if(x.locked)o+=" locked";
   if(st.license_blocked)o+=" LICENSE-BLOCKED";
   o+='\n';}}
 return o;}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-TIERDEPTH-2\n";
 o<<"safety txOff=1 intentOnly=1 registryOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-TIERDEPTH-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-TIERDEPTH-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-TIERDEPTH-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-TIERDEPTH-2"))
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
  <<" registryOnly=1 txOff=1";
 for(auto&x:profiles_){auto s=stats(x);
  o<<"\n"<<x.id<<" tier "<<x.tier<<" modelcap"<<x.model_cap
   <<" state "<<s.state<<" install_policy "<<s.active
   <<" model_count "<<s.model_count<<" degraded "<<(s.degraded?1:0)
   <<" grade "<<s.grade<<(s.license_blocked?" license_blocked":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*tier,*policy;int model_cap,ram,timeout,threads,ctxk,reply;};
 static const Base bases[]={
  {"concert","small","verified-only",8,2048,12000,4,8,20},
  {"theatre","tiny","offline-manual",8,1024,8000,2,4,12},
  {"club","rules","locked-down",4,256,0,1,4,12},
  {"broadcast","medium","verified-only",8,4096,15000,4,16,32},
  {"corporate","tiny","verified-only",8,1024,8000,2,4,12},
  {"worship","small","offline-manual",8,2048,12000,4,8,20},
  {"festival","medium","offline-manual",8,4096,15000,4,16,32},
  {"custom","small","verified-only",8,2048,12000,4,8,20}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" tier";x.tier=bs->tier;
  x.install_policy=bs->policy;x.model_cap=bs->model_cap;
  x.ram_budget_mb=bs->ram;
  x.reply_cap=bs->reply;x.quant_count=3;x.context_cap_k=bs->ctxk;
  x.timeout_ms=bs->timeout==0?0:std::clamp(bs->timeout+(variant%3)*1000,0,30000);
  x.threads=bs->threads;
  x.complexity_pct=std::clamp(25+energy/2,0,100);
  x.confidence_pct=std::clamp(50+energy/3,0,100);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  std::string sha(64,char('a'+variant));
  if(x.tier=="tiny")x.models="ai-tiny05:5:Q4_K_M:4096:300:1:1:it:"+sha;
  else if(x.tier=="small")x.models="ai-small15:15:Q4_K_M:8192:900:1:1:it:"+sha+";ai-tiny05:5:Q4_K_M:4096:300:1:1:it:"+sha;
  else if(x.tier=="medium")x.models="ai-medium30:30:Q4_K_M:16384:1800:1:1:it:"+sha+";ai-small15:15:Q4_K_M:8192:900:1:1:it:"+sha;
  else x.models="";
  x.streaming_flag=x.tier=="rules"?0:1;
  x.note="proposta AI deterministica, sha placeholder dichiarato da verificare offline";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&tg:x.tags)if(std::find(q.tags.begin(),q.tags.end(),tg)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(s.license_blocked)score-=40;
  if(s.awaiting_backend)score-=40;
  if(s.degraded)score-=15;
  if(!s.safety_ok)score-=30;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "tier/install scopo + tag preferiti + fit RAM/latenza stimata"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.license_blocked?" license_blocked":"")
  <<" tier "<<p.profile.tier<<" modelcap"<<p.profile.model_cap
  <<" state "<<s.state<<" install_policy "<<s.active
  <<" model_count "<<s.model_count<<" degraded "<<(s.degraded?1:0)
  <<" tier_ok "<<(s.tier_ok?1:0)
  <<" grade "<<s.grade<<" score "<<p.score
  <<" registryOnly=1 txOff=1";return o.str();}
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
  <<" envelope=model cap 1..16, ram budget set dichiarato, timeout 0..30000ms, "
    "descriptor/select/degrade su converse3 reali (validateDescriptor/catalogTemplates/estimateResidentMb/planForTier/selectModel/evaluateDegrade), "
    "registry only (nessun file aperto/scaricato/installato, nessuna inferenza LM, fallback rules completo), "
    "intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(s.license_blocked)return fail(e,"licenza non dichiarata: intent rifiutato");
 if(s.awaiting_backend)return fail(e,"nessun backend LM dichiarato: intent rifiutato");
 if(s.est_latency_us>10000)return fail(e,"latenza stimata >10ms (dichiarata, non misurata): intent rifiutato, correggi profilo");
 if(q->confidence_pct<50)return fail(e,"confidenza <50%: intent rifiutato");
 if(q->tier=="rules"||s.rules_fallback)return fail(e,"tier rules/fallback: stage intent LM rifiutato");
 if(s.descriptor_errors>0)return fail(e,"descriptor converse3 invalidi: intent rifiutato");
 if(!s.safety_ok)return fail(e,"safety gate tier non verificato: intent rifiutato");
 staged_=std::string(id);log("stage-intent");return true;}
bool Registry::request_output(bool on,std::string*e)const{
 if(on)return fail(e,"output bloccato: demo mode, TX OFF (interlock)");
 return true;}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{
 auto rows=search(text,sort_idx,desc,tag,fav,locked);
 std::string o;o.reserve(256+rows.size()*760);
 auto num=[&](long long v){o+=std::to_string(v);};
 auto str=[&](std::string_view v){o+='"';jesc_into(o,v);o+='"';};
 auto boolean=[&](bool v){o+=v?"true":"false";};
 o+="{\"txOff\":true,\"registryOnly\":true,\"count\":";
 num((long long)profiles_.size());o+=",\"shown\":";
 num((long long)rows.size());o+=",\"staged\":";str(staged_);
 o+=",\"profilesReturned\":";num((long long)std::min<size_t>(rows.size(),64));o+=",\"profiles\":[";
 size_t rcap=std::min<size_t>(rows.size(),64);
 for(size_t i=0;i<rcap;i++){auto&x=rows[i];auto st=stats(x);
  if(i)o+=',';
  o+="{\"id\":";str(x.id);o+=",\"name\":";str(x.name);
  o+=",\"kind\":";str(x.tier);o+=",\"tier\":";str(x.tier);
  o+=",\"install_policy\":";str(x.install_policy);
  o+=",\"model_cap\":";num(x.model_cap);
  o+=",\"ramBudgetMb\":";num(x.ram_budget_mb);
  o+=",\"timeoutMs\":";num(x.timeout_ms);
  o+=",\"threads\":";num(x.threads);
  o+=",\"unverified_cap\":";num(x.unverified_cap);
  o+=",\"contextCapK\":";num(x.context_cap_k);
  o+=",\"replyCap\":";num(x.reply_cap);
  o+=",\"quant_count\":";num(x.quant_count);
  o+=",\"cpuLoadPct\":";num(x.cpu_load_pct);
  o+=",\"complexityPct\":";num(x.complexity_pct);
  o+=",\"confidencePct\":";num(x.confidence_pct);
  o+=",\"licenseFlag\":";num(x.license_flag);
  o+=",\"backendPresent\":";num(x.backend_present);
  o+=",\"streamingFlag\":";num(x.streaming_flag);
  o+=",\"outputEnabled\":";num(x.output_enabled);
  o+=",\"locked\":";boolean(x.locked);
  o+=",\"favorite\":";boolean(x.favorite);
  o+=",\"note\":";str(x.note);o+=",\"models\":";str(x.models);
  o+=",\"tags\":[";
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';str(x.tags[k]);}
  o+="],\"valid\":";boolean(st.valid);
  o+=",\"state\":";str(st.state);o+=",\"active\":";str(st.active);
  o+=",\"code\":";str(st.code);
  o+=",\"model_count\":";num(st.model_count);
  o+=",\"degraded\":";boolean(st.degraded);
  o+=",\"awaitingBackend\":";boolean(st.awaiting_backend);
  o+=",\"licenseBlocked\":";boolean(st.license_blocked);
  o+=",\"tierOk\":";boolean(st.tier_ok);
  o+=",\"safetyOk\":";boolean(st.safety_ok);
  o+=",\"residentMb\":";num(st.resident_mb);
  o+=",\"budgetPct\":";num(st.budget_pct);
  o+=",\"loadPct\":";num(st.load_pct);
  o+=",\"estLatencyUs\":";num(st.est_latency_us);
  o+=",\"modelsBytes\":";num(st.models_bytes);
  o+=",\"verifiedCount\":";num(st.verified_count);
  o+=",\"catalogHits\":";num(st.catalog_hits);
  o+=",\"uniqueQuants\":";num(st.unique_quants);
  o+=",\"unverifiedCount\":";num(st.unverified_count);
  o+=",\"selectedResidentMb\":";num(st.selected_resident_mb);
  o+=",\"descriptorErrors\":";num(st.descriptor_errors);
  o+=",\"selectedId\":";str(st.selected_id);
  o+=",\"degradeLevel\":";str(st.degrade_level);
  o+=",\"rulesFallback\":";boolean(st.rules_fallback);
  o+=",\"selectedParamsX10\":";num(st.selected_params_x10);
  o+=",\"planContextTokens\":";num(st.plan_context_tokens);
  o+=",\"paramsMeanX10\":";num(st.params_mean_x10);
  o+=",\"warnings\":";num(st.warnings);
  o+=",\"score\":";num(st.score);
  o+=",\"grade\":";str(st.grade);o+='}';}
 o+="],\"templates\":[";
 for(size_t i=0;i<templates_.size();i++){if(i)o+=',';
  o+="{\"id\":";str(templates_[i].id);
  o+=",\"name\":";str(templates_[i].name);o+='}';}
 o+="],\"savedSearches\":[";
 for(size_t i=0;i<saved_.size();i++){if(i)o+=',';str(saved_[i].first);}
 auto d=diagnostics();
 o+="],\"diagnosticsTotal\":";num((long long)d.size());
 o+=",\"diagnostics\":[";
 size_t dcap=std::min<size_t>(d.size(),32);
 for(size_t i=0;i<dcap;i++){if(i)o+=',';str(d[i]);}
 o+="],\"audit\":[";
 size_t start=audit_.size()>8?audit_.size()-8:0;
 for(size_t i=start;i<audit_.size();i++){if(i>start)o+=',';str(audit_[i]);}
 o+="]}";return o;}
} // namespace lumen::tierdepth

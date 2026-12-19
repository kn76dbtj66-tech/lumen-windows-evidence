#include "lumen/mvrdepth/mvrdepth.hpp"
#include "lumen/persist/mvr.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <charconv>
#include <functional>
#include <set>
#include <sstream>
#include <unordered_map>
#include <array>
#include <cstdint>
#include <map>
namespace lumen::mvrdepth {
namespace {
std::string lower(std::string s){for(char&c:s)c=char(std::tolower((unsigned char)c));return s;}
bool has(std::string_view h,std::string_view n){
 if(n.empty())return true;
 if(n.size()>h.size())return false;
 char first=char(std::tolower((unsigned char)n[0]));
 for(size_t i=0;i+n.size()<=h.size();i++){
  if(std::tolower((unsigned char)h[i])!=first)continue;
  bool ok=true;
  for(size_t k=1;k<n.size();k++)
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
void esc_into(std::string&o,std::string_view s){
 static const char* hex="0123456789ABCDEF";
 for(unsigned char c:s){if(std::isalnum(c)||c=='-'||c=='_'||c=='.')o+=char(c);
 else{o+='%';o+=hex[c>>4];o+=hex[c&15];}}}
void jesc_into(std::string&o,std::string_view s){char b[8];
 for(unsigned char c:s){if(c=='"'||c=='\\'){o+='\\';o+=char(c);}
 else if(c=='\n')o+="\\n";else if(c=='\t')o+="\\t";else if(c=='\r')o+="\\r";
 else if(c<0x20){std::snprintf(b,sizeof b,"\\u%04x",c);o+=b;}else o+=char(c);}}
std::vector<std::string> split(std::string_view s,char d){std::vector<std::string>o;size_t a=0;
 while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));
 if(p==std::string_view::npos)break;
 a=p+1;}return o;}
std::vector<std::string_view> split_sv(std::string_view s,char d){
 std::vector<std::string_view>o;size_t a=0;
 while(true){size_t p=s.find(d,a);o.push_back(s.substr(a,p==std::string_view::npos?p:p-a));
  if(p==std::string_view::npos)break;
  a=p+1;}return o;}
int stoi_sv(std::string_view v){int out=0;
 auto r=std::from_chars(v.data(),v.data()+v.size(),out);
 if(r.ec!=std::errc())throw std::invalid_argument("int");
 return out;}
std::string tags_str(const Profile&x){std::string o;for(size_t i=0;i<x.tags.size();i++){if(i)o+=",";o+=x.tags[i];}return o;}
bool fail(std::string*e,const char*m){if(e)*e=m;return false;}
bool mode_ok_fn(std::string_view k){return k=="inspect"||k=="import"
 ||k=="validate"||k=="repair";}
bool policy_ok(std::string_view k){return k=="strict"||k=="locked-down"
 ||k=="identity-strict"||k=="lenient";}
std::uint64_t fnv(std::string_view s,std::uint64_t h=1469598103934665603ULL){
 for(unsigned char c:s){h^=c;h*=1099511628211ULL;}return h;}
std::string hex64(std::uint64_t h){char b[17];
 std::snprintf(b,sizeof b,"%016llx",(unsigned long long)h);return b;}
const int kAddressCap[]={16,32,64,128,256,512,1024,2048};
bool address_ok(int r){for(int v:kAddressCap)if(v==r)return true;return false;}
int snap_address(int r,int steps){int i=3;for(int k=0;k<8;k++)if(kAddressCap[k]==r)i=k;
 return kAddressCap[std::clamp(i+steps,0,7)];}
std::string line_of(const Profile&x){std::string o;o.reserve(160+x.stream.size());
 o+="profile ";esc_into(o,x.id);o+=' ';esc_into(o,x.name);o+=' ';
 esc_into(o,x.mode);o+=' ';esc_into(o,x.policy);
 auto num=[&](int v){o+=' ';o+=std::to_string(v);};
 num(x.fixture_cap);num(x.address_cap);num(x.parse_budget_ms);num(x.break_cap);
 num(x.duplicate_tol);num(x.layer_cap);num(x.object_cap);
 num(x.object_count);num(x.missing_pct);num(x.unpatched_pct);
 num(x.confidence_pct);num(x.provider_flag);num(x.container_present);
 num(x.import_flag);num(x.output_enabled);
 num(x.locked?1:0);num(x.favorite?1:0);
 o+=' ';esc_into(o,tags_str(x));o+=' ';esc_into(o,x.note);
 o+=' ';esc_into(o,x.stream);
 num(x.seed);return o;}
bool parse_line(const std::vector<std::string_view>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:23u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.mode=unesc(t[i++]);
 if(v1){x.fixture_cap=stoi_sv(t[i++]);x.address_cap=stoi_sv(t[i++]);
  x.parse_budget_ms=stoi_sv(t[i++]);x.break_cap=stoi_sv(t[i++]);return true;}
 x.policy=unesc(t[i++]);x.fixture_cap=stoi_sv(t[i++]);
 x.address_cap=stoi_sv(t[i++]);x.parse_budget_ms=stoi_sv(t[i++]);
 x.break_cap=stoi_sv(t[i++]);x.duplicate_tol=stoi_sv(t[i++]);
 x.layer_cap=stoi_sv(t[i++]);x.object_cap=stoi_sv(t[i++]);
 x.object_count=stoi_sv(t[i++]);x.missing_pct=stoi_sv(t[i++]);
 x.unpatched_pct=stoi_sv(t[i++]);x.confidence_pct=stoi_sv(t[i++]);
 x.provider_flag=stoi_sv(t[i++]);x.container_present=stoi_sv(t[i++]);
 x.import_flag=stoi_sv(t[i++]);x.output_enabled=stoi_sv(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);if(i<t.size())x.stream=unesc(t[i++]);
 if(i<t.size())x.seed=stoi_sv(t[i++]);
 return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.mode+"|"+x.policy
 +"|"+std::to_string(x.fixture_cap)+"|"+std::to_string(x.address_cap)
 +"|"+std::to_string(x.parse_budget_ms)+"|"+std::to_string(x.break_cap)
 +"|"+std::to_string(x.import_flag)+"|"+std::to_string(x.seed)+"|"+x.stream;}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 // Cache key excludes cheap post-adjusted fields (deadline/
 // break_cap/noise/shift/confidence): derivation is the real
 // MVR parse probe, finish() recomputes est/load/warnings/
 // score/safety from declared fields.
 std::string key=x.mode+"|"+x.policy+"|"+std::to_string(x.fixture_cap)
  +"|"+std::to_string(x.address_cap)
  +"|"+std::to_string(x.duplicate_tol)
  +"|"+std::to_string(x.layer_cap)+"|"+std::to_string(x.object_cap)
  +"|"+std::to_string(x.object_count)+"|"+std::to_string(x.seed)
  +"|"+std::to_string(x.provider_flag)+"|"+std::to_string(x.container_present)
  +"|"+std::to_string(x.import_flag)+"|"+std::to_string(x.output_enabled)
  +"|"+x.stream;
 auto finish=[&](Stats st){
  st.degraded=st.parse_errors>0||st.duplicate_addresses>0||!st.caps_ok
   ||st.budget_pct>80||x.missing_pct>65||st.gap_alarm||st.incomplete
   ||(x.mode!="repair"&&st.declared_fixtures==0);
  st.est_parse_us=x.mode=="repair"?50:int(std::lround(
   (60.0+double(st.fixture_count)*std::max(1,st.layer_count)*8.0
     /std::max(1,x.break_cap))
   *(100+std::clamp(x.missing_pct,0,80)+std::clamp(x.unpatched_pct,0,100))/100.0));
  st.load_pct=std::clamp(x.missing_pct+st.budget_pct/4
   +(st.est_parse_us>10000?10:0),0,100);
  st.valid=st.mode_ok=st.parse_errors==0&&!st.awaiting_container
   &&!st.identity_blocked&&st.caps_ok&&st.declared_fixtures>0
   &&(x.mode=="repair"||st.layer_count>0);
  st.safety_ok=st.mode_ok&&x.output_enabled==0&&x.provider_flag!=0
   &&x.object_count>=1&&x.confidence_pct>=50&&st.est_parse_us<=10000
   &&x.mode!="repair"&&x.policy!="locked-down"
   &&st.address_conflicts==0&&st.duplicate_addresses==0&&!st.incomplete
   &&st.patched_count>0&&st.fixture_count>0;
  if(!st.gap_alarm)st.parse_state=x.unpatched_pct>70?"unpatched-watch":"strict";
  st.state=st.identity_blocked?"identity-blocked"
   :st.awaiting_container?"awaiting-container"
   :st.parse_errors>0?"parse-error"
   :x.mode=="repair"?"repair"
   :st.incomplete?"incomplete"
   :st.degraded?"degraded":"ready";
  st.code=st.awaiting_container?"no-container"
   :st.identity_blocked?"no-identity"
   :st.parse_errors>0?"parse-error"
   :x.mode=="repair"?"repair"
   :st.degraded?"quality-caps":"registry-only";
  st.warnings=st.parse_errors+st.duplicate_addresses;
  if(st.degraded)st.warnings++;
  if(st.budget_pct>80)st.warnings++;
  if(st.est_parse_us>10000)st.warnings++;
  if(x.unpatched_pct>85)st.warnings++;
  if(x.object_count==0)st.warnings++;
  if(x.missing_pct>65)st.warnings++;
  if(x.import_flag==0&&x.mode!="repair")st.warnings++;
  if(x.policy=="locked-down")st.warnings++;
  if(st.address_conflicts>0)st.warnings++;
  if(st.declared_fixtures==0&&x.mode!="repair")st.warnings++;
  if(st.patched_count==0&&st.declared_fixtures>0)st.warnings++;
  double sc=100;
  if(st.identity_blocked)sc-=55;
  if(st.awaiting_container)sc-=45;
  if(st.parse_errors>0)sc-=40;
  if(st.duplicate_addresses>0)sc-=std::min(30,st.duplicate_addresses*10);
  if(st.degraded)sc-=10;
  if(st.budget_pct>80)sc-=10;else if(st.budget_pct>50)sc-=5;
  if(st.est_parse_us>10000)sc-=15;else if(st.est_parse_us>5000)sc-=5;
  if(x.confidence_pct<50)sc-=12;
  if(x.unpatched_pct>85)sc-=10;else if(x.unpatched_pct>70)sc-=5;
  if(x.object_count==0)sc-=4;
  if(!st.safety_ok)sc-=20;
  sc-=std::min(15,st.warnings*3);
  st.score=int(std::clamp(std::lround(sc),0L,100L));
  st.grade=st.score>=90?"A":st.score>=75?"B":st.score>=60?"C":st.score>=40?"D":"F";
  return st;};
 auto hit=cache.find(key);if(hit!=cache.end())return finish(hit->second);
 Stats st;st.active=x.policy;st.stream_bytes=int(x.stream.size());
 st.awaiting_container=x.mode!="repair"&&x.container_present==0;
 // Real MVR derivation: declared fixture stream
 // (Name:GDTFSpec:GDTFMode:absoluteAddress:break:layer, ';'-sep)
 // -> deterministic GeneralSceneDescription.xml -> real reader
 // lumen::persist::mvr::parseXml. Registry/model only: stream
 // declared/synthetic, no .mvr file read, nothing patched.
 struct Decl{std::string name,spec,mode,layer;int addr=0,brk=1;};
 std::vector<Decl> decl;int parse_errors=0;
 if(!x.stream.empty())for(auto&tok:split(x.stream,';')){
  if(tok.empty())continue;
  auto f=split(tok,':');
  if(f.size()<4||f[0].empty()){parse_errors++;continue;}
  try{Decl d;d.name=f[0];d.spec=f[1];d.mode=f[2];d.addr=stoi_sv(f[3]);
   if(f.size()>4)d.brk=stoi_sv(f[4]);
   d.layer=f.size()>5&&!f[5].empty()?f[5]:"Main";
   if(d.addr<0||d.addr>100000||d.brk<1||d.brk>16){
    parse_errors++;continue;}
   decl.push_back(d);}catch(...){parse_errors++;}}
 st.declared_fixtures=int(decl.size());
 st.parse_errors=parse_errors;
 auto xml_esc=[](std::string_view v){std::string o;
  for(char c:v){if(c=='&')o+="&amp;";else if(c=='<')o+="&lt;";
   else if(c=='>')o+="&gt;";else if(c=='"')o+="&quot;";else o+=c;}
  return o;};
 std::vector<std::string> layers;std::set<std::string> specs;
 for(auto&d:decl){if(std::find(layers.begin(),layers.end(),d.layer)==layers.end())
   layers.push_back(d.layer);
  if(!d.spec.empty())specs.insert(d.spec);}
 if(layers.empty())layers.push_back("Main");
 int objects=std::min(x.object_cap,x.object_count);
 std::string xml;xml.reserve(1024+decl.size()*320);
 xml+="<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
      "<GeneralSceneDescription verMajor=\"1\" verMinor=\"5\" provider=\"";
 xml+=x.provider_flag?"DeclaredProvider":"";
 xml+="\" providerVersion=\"";
 xml+=x.provider_flag?"1.0":"";
 xml+="\"><Scene><Layers>";
 int idx=0;
 for(auto&layer:layers){
  xml+="<Layer name=\""+xml_esc(layer)+"\" uuid=\"{00000000-0000-4000-8000-"
       +std::to_string(100000000000LL+idx)+"}\"><ChildList>";
  if(layer==layers.front())for(int i=0;i<objects;i++)
   xml+="<Truss name=\"Truss"+std::to_string(i+1)
        +"\" uuid=\"{00000000-0000-4000-8000-"
        +std::to_string(200000000000LL+i)+"}\"/>";
  for(auto&d:decl){if(d.layer!=layer)continue;idx++;
   xml+="<Fixture name=\""+xml_esc(d.name)
        +"\" uuid=\"{00000000-0000-4000-8000-"
        +std::to_string(300000000000LL+idx)+"}\">"
        "<FixtureID>"+std::to_string(idx)+"</FixtureID>"
        "<GDTFSpec>"+xml_esc(d.spec)+"</GDTFSpec>"
        "<GDTFMode>"+xml_esc(d.mode)+"</GDTFMode>";
   if(d.addr>0)xml+="<Addresses><Address break=\""
        +std::to_string(d.brk)+"\">"+std::to_string(d.addr)
        +"</Address></Addresses>";
   xml+="<Matrix>{1,0,0}{0,1,0}{0,0,1}{"
        +std::to_string(idx)+",0,5}</Matrix></Fixture>";}
  xml+="</ChildList></Layer>";}
 xml+="</Layers></Scene></GeneralSceneDescription>";
 auto parsed=persist::mvr::parseXml(xml);
 int max_addr=0,fixtures=0,patched=0,breaks=0,missing=0,matrix=0;
 std::set<int> occupied;std::map<int,std::string> first_spec;
 int dups=0,conflicts=0;
 if(parsed.ok){
  fixtures=int(parsed.scene.fixtures.size());
  for(auto&fx:parsed.scene.fixtures){
   breaks=std::max(breaks,fx.dmxBreak);
   if(fx.hasMatrix)matrix++;
   if(fx.gdtfSpec.empty()||fx.gdtfMode.empty())missing++;
   if(fx.absoluteAddress>0){patched++;
    max_addr=std::max(max_addr,fx.absoluteAddress);
    if(!occupied.insert(fx.absoluteAddress).second){dups++;
     if(first_spec[fx.absoluteAddress]!=fx.gdtfSpec)conflicts++;}
    else first_spec[fx.absoluteAddress]=fx.gdtfSpec;}}
 }else parse_errors++;
 st.parse_errors=parse_errors;
 st.layer_count=parsed.ok?int(parsed.scene.layers.size()):0;
 st.unique_layers=st.layer_count;
 st.fixture_count=fixtures;
 st.patched_count=patched;
 st.objects_parsed=parsed.ok?int(parsed.scene.objects.size()):0;
 st.duplicate_addresses=dups;
 st.address_conflicts=conflicts;
 st.address_used=max_addr;
 st.address_x1000=max_addr*1000;
 st.coverage_pct=fixtures>0?int(std::clamp(std::lround(
  100.0*double(patched)/double(fixtures)),0L,100L)):0;
 st.coverage_x1000=st.coverage_pct*10;
 st.issue_x1000=decl.empty()?0:int(std::lround(
  1000.0*(missing+dups+parse_errors)/double(decl.size())));
 st.spec_norm_x100=fixtures>0?int(std::lround(
  100.0*double(specs.size())/double(fixtures))):0;
 st.incomplete=!parsed.ok||fixtures<4||patched==0
  ||max_addr>x.address_cap||missing>0||matrix<fixtures;
 st.repair_applied=x.mode=="repair"&&(dups>0||missing>0);
 st.gap_alarm=x.unpatched_pct>85
  ||(fixtures>0&&st.coverage_pct<35&&st.declared_fixtures>0);
 st.layer_state=st.layer_count>=3?"multi-layer"
  :st.layer_count==2?"dual-layer":"single-layer";
 st.parse_state=!parsed.ok?"parse-failed"
  :st.gap_alarm?"unpatched-alarm":missing>0?"missing-spec":"clean";
 std::uint64_t rh=fnv(std::to_string(x.seed)+"|"+x.mode+"|"+x.policy
  +"|"+x.stream+"|"+std::to_string(max_addr)
  +"|"+std::to_string(fixtures)+"|"+std::to_string(patched));
 st.import_hash=hex64(rh);
 st.caps_ok=st.declared_fixtures<=x.fixture_cap
  &&dups<=x.duplicate_tol&&st.layer_count<=x.layer_cap
  &&max_addr<=x.address_cap&&breaks<=x.break_cap
  &&st.objects_parsed<=x.object_cap&&parse_errors==0;
 st.budget_pct=x.address_cap>0?int(std::clamp(std::lround(
  100.0*max_addr/x.address_cap),0L,100L)):100;
 st.identity_blocked=st.declared_fixtures>0&&x.provider_flag==0
  &&x.policy!="lenient";
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,st);return finish(st);}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!mode_ok_fn(x.mode))return fail(e,"mode sconosciuto (inspect/import/validate/repair)");
 if(!policy_ok(x.policy))
  return fail(e,"policy sconosciuta (strict/identity-strict/lenient/locked-down)");
 if(x.fixture_cap<8||x.fixture_cap>512)return fail(e,"fixture cap fuori range 8..512");
 if(!address_ok(x.address_cap))
  return fail(e,"address cap fuori set dichiarato (16,32,64,128,256,512,1024,2048) indirizzi assoluti");
 if(x.parse_budget_ms<0||x.parse_budget_ms>30000)
  return fail(e,"parse budget fuori range 0..30000 ms");
 if(x.break_cap<1||x.break_cap>16)return fail(e,"break cap fuori range 1..16");
 if(x.duplicate_tol<0||x.duplicate_tol>7)return fail(e,"duplicate tol fuori range 0..7");
 if(x.layer_cap<1||x.layer_cap>64
    ||(x.layer_cap&(x.layer_cap-1))!=0)
  return fail(e,"layer cap fuori range 1..64 o non potenza di due");
 if(x.object_cap<1||x.object_cap>60)return fail(e,"object cap fuori range 1..60");
 if(x.object_count<0||x.object_count>8)return fail(e,"object count fuori range 0..8");
 if(x.seed<0||x.seed>99999)return fail(e,"seed fuori range 0..99999");
 if(x.stream.size()>8192)return fail(e,"stream oltre 8192 caratteri nel modello registry");
 if(x.missing_pct<0||x.missing_pct>80)return fail(e,"missing dichiarato fuori range 0..80");
 if(x.unpatched_pct<0||x.unpatched_pct>100)return fail(e,"unpatched dichiarato fuori range 0..100");
 if(x.confidence_pct<0||x.confidence_pct>100)
  return fail(e,"confidenza dichiarata fuori range 0..100");
 if((x.provider_flag!=0&&x.provider_flag!=1)
    ||(x.container_present!=0&&x.container_present!=1)
    ||(x.import_flag!=0&&x.import_flag!=1))
  return fail(e,"flag provider/container/import devono essere 0|1");
 if(x.mode=="repair"&&x.import_flag!=0)
  return fail(e,"repair: import deve essere 0 nel modello registry");
 if((x.mode=="import"||x.mode=="validate")&&x.layer_cap<4)
  return fail(e,"import/validate richiede layer cap >=4");
 if(x.mode=="validate"&&x.parse_budget_ms==0)
  return fail(e,"validate: parse budget deve essere >0 nel modello registry");
 if(x.policy=="locked-down"&&(x.fixture_cap>64||x.object_cap>10))
  return fail(e,"locked-down: fixture cap max 64, object max 10 nel modello registry");
 if(x.policy=="identity-strict"&&x.provider_flag==0)
  return fail(e,"identity-strict richiede provider dichiarato nel modello registry");
 if(x.import_flag==1&&x.container_present==0&&x.mode!="repair")
  return fail(e,"import dichiarato richiede container .mvr nel modello registry");
 if(x.output_enabled!=0)
  return fail(e,"output_enabled deve restare 0 (TX OFF interlock)");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="mvr-wash-import";a.name="Scena wash import";
 a.mode="import";a.policy="strict";a.fixture_cap=128;a.address_cap=256;
 a.parse_budget_ms=8000;a.break_cap=2;a.duplicate_tol=0;a.layer_cap=16;
 a.object_cap=8;a.object_count=3;a.missing_pct=2;
 a.unpatched_pct=10;a.confidence_pct=90;a.seed=7;
 a.stream="Wash1:Wash.gdtf:Full:1:1:Main;Wash2:Wash.gdtf:Full:17:1:Main;Wash3:Wash.gdtf:Full:33:1:Main;Wash4:Wash.gdtf:Full:49:1:Main;Beam1:Beam.gdtf:Full:65:1:Back;Beam2:Beam.gdtf:Full:81:1:Back;Beam3:Beam.gdtf:Full:97:1:Back;Beam4:Beam.gdtf:Full:113:1:Back;Spot1:Spot.gdtf:Basic:129:1:Front;Spot2:Spot.gdtf:Basic:145:1:Front;Led1:LedBar.gdtf:Full:161:1:Front;Led2:LedBar.gdtf:Full:177:1:Front";
 a.favorite=true;a.tags={"wash","import"};
 a.note="seed demo, fixture dichiarate/sintetiche, niente patch in ShowEngine";
 Profile b;b.id="mvr-beam-validate";b.name="Beam teatro validate";
 b.mode="validate";b.policy="identity-strict";b.fixture_cap=128;b.address_cap=128;
 b.parse_budget_ms=8000;b.break_cap=2;b.duplicate_tol=0;b.layer_cap=8;
 b.object_cap=10;b.object_count=3;b.missing_pct=3;
 b.unpatched_pct=20;b.confidence_pct=88;b.seed=13;
 b.stream="Beam1:Beam.gdtf:Full:1:1:Back;Beam2:Beam.gdtf:Full:17:1:Back;Beam3:Beam.gdtf:Full:33:1:Back;Beam4:Beam.gdtf:Full:49:1:Back;Wash1:Wash.gdtf:Full:65:1:Main;Wash2:Wash.gdtf:Full:81:1:Main;Wash3:Wash.gdtf:Full:97:1:Main;Wash4:Wash.gdtf:Full:113:1:Main";
 b.tags={"theatre","validate"};
 Profile c;c.id="mvr-repair-club";c.name="Club repair locked";
 c.mode="repair";c.policy="locked-down";c.fixture_cap=64;c.address_cap=64;
 c.parse_budget_ms=0;c.break_cap=1;c.duplicate_tol=2;c.layer_cap=4;
 c.object_cap=5;c.object_count=1;c.missing_pct=8;
 c.import_flag=0;c.unpatched_pct=55;c.confidence_pct=70;c.seed=11;
 c.stream="Wash1:Wash.gdtf:Full:1:1:Main;Wash2:Wash.gdtf:Full:1:1:Main;Beam1::Full:17:1:Main;Led1:LedBar.gdtf:Full:0:1:Main";
 c.tags={"club","repair"};
 profiles_={a,b,c};
 Profile tt=a;tt.id="tpl-import";tt.name="Import MVR";templates_.push_back(tt);
 tt=b;tt.id="tpl-validate";tt.name="Validate MVR";templates_.push_back(tt);
 tt=c;tt.id="tpl-repair";tt.name="Repair MVR";templates_.push_back(tt);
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
  else if(op=="fixturecap")delta(q->fixture_cap,8,512);
  else if(op=="addresscap"){int old=q->address_cap;
      int v=snap_address(old,num);q->address_cap=v;
      ok=v!=old&&validate(*q);if(!ok)q->address_cap=old;}
  else if(op=="parsebudget")delta(q->parse_budget_ms,0,30000);
  else if(op=="breakcap")delta(q->break_cap,1,16);
  else if(op=="duplicatetol")delta(q->duplicate_tol,0,7);
  else if(op=="layercap"){int old=q->layer_cap;int v=old;for(int k=0;k<num;k++)v*=2;for(int k=0;k<-num;k++)v/=2;v=std::clamp(v,1,64);q->layer_cap=v;ok=v!=old&&validate(*q);if(!ok)q->layer_cap=old;}
  else if(op=="objectcap")delta(q->object_cap,1,60);
  else if(op=="objects")delta(q->object_count,0,8);
  else if(op=="unknown")delta(q->missing_pct,0,80);
  else if(op=="gap")delta(q->unpatched_pct,0,100);
  else if(op=="seed")delta(q->seed,0,99999);
  else if(op=="confidence")delta(q->confidence_pct,0,100);
  else if(op=="mode"){Profile cand=*q;cand.mode=std::string(arg);
      ok=mode_ok_fn(arg)&&q->mode!=arg&&validate(cand);
      if(ok)q->mode=std::string(arg);}
  else if(op=="policy"){Profile cand=*q;cand.policy=std::string(arg);
      ok=policy_ok(arg)&&q->policy!=arg&&validate(cand);
      if(ok)q->policy=std::string(arg);}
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
     &&!has(x.mode,needle)&&!has(x.policy,needle)
     &&!has(tags_str(x),needle)&&!has(x.note,needle)
     &&!has(x.stream,needle))continue;
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].fixture_cap;break;case 2:k=st.declared_fixtures;break;
    case 3:k=st.score;break;case 4:k=o[i].address_cap;break;
    case 5:k=st.est_parse_us;break;default:k=0;}
   keys.emplace_back(k,i);}
  std::sort(keys.begin(),keys.end(),[&](auto&a,auto&b){
   return desc?a.first>b.first:a.first<b.first;});
  std::vector<Profile> sorted;sorted.reserve(o.size());
  for(auto&k:keys)sorted.push_back(std::move(o[k.second]));
  o=std::move(sorted);}
 else if(desc)std::reverse(o.begin(),o.end());
 return o;}
std::vector<std::string> Registry::diagnostics()const{std::vector<std::string>o;
 std::set<std::string> names;std::set<std::string> combos;
 for(auto&x:profiles_){auto s=stats(x);
  if(s.identity_blocked)o.push_back(x.id+": provider non dichiarato (intent bloccato)");
  if(s.awaiting_container)o.push_back(x.id+": nessun container .mvr dichiarato (awaiting-container)");
  if(s.degraded)o.push_back(x.id+": import degradato (parse/duplicati/caps/indirizzi/incomplete)");
  if(s.duplicate_addresses>0)o.push_back(x.id+": indirizzi assoluti duplicati o in conflitto");
  if(x.address_cap>512)o.push_back(x.id+": address cap >512 (oltre primo universo)");
  if(s.incomplete&&x.mode!="repair")o.push_back(x.id+": incomplete (fixture <4, nessuna patchata, spec mancanti o indirizzo oltre cap)");
  if(x.stream.empty())o.push_back(x.id+": stream fixture vuoto");
  if(s.declared_fixtures==0&&x.mode!="repair")o.push_back(x.id+": nessuna fixture dichiarata per il mode");
  if(s.patched_count==0&&s.declared_fixtures>0)o.push_back(x.id+": nessuna fixture patchata parsata");
  if(s.fixture_count==0&&s.declared_fixtures>0)o.push_back(x.id+": nessuna fixture nella scena parsata");
  if(s.est_parse_us>10000)o.push_back(x.id+": parse stimato >10ms (dichiarato, non misurato)");
  if(s.budget_pct>80)o.push_back(x.id+": address cap usato >80%");
  if(x.unpatched_pct>85)o.push_back(x.id+": unpatched dichiarato >85%");
  if(x.object_count==0)o.push_back(x.id+": nessun oggetto scena dichiarato");
  if(x.confidence_pct<50)o.push_back(x.id+": confidenza <50% (stage bloccato)");
  if(!s.safety_ok)o.push_back(x.id+": safety gate import non verificato");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");
  if(!combos.insert(x.mode+"/"+x.policy+"/"+std::to_string(x.fixture_cap)).second)
   o.push_back(x.id+": combo mode/policy/fixture-cap duplicata nel registry");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::string o;
 o.reserve(128+profiles_.size()*160);
 if(fmt==1)o+="id,name,mode,policy,fixture_cap,address_cap,parse_budget_ms,break_cap,duplicate_tol,layer_cap,state,active,declared_fixtures,degraded,awaiting_container,mode_ok,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o+="| id | name | mode | fixture_cap | state | grade |\n|---|---|---|---|---|---|\n";
 else o+="MVRDEPTH REPORT (registry, intent only, GeneralSceneDescription.xml deterministica parsata dal reader MVR reale su fixture dichiarate, hash import, no output, TX OFF)\n";
 for(auto&x:profiles_){auto st=stats(x);
  if(fmt==1){o+=x.id;o+=',';o+=x.name;o+=',';o+=x.mode;o+=',';
   o+=x.policy;
   auto num=[&](int v){o+=',';o+=std::to_string(v);};
   num(x.fixture_cap);num(x.address_cap);num(x.parse_budget_ms);num(x.break_cap);
   num(x.duplicate_tol);num(x.layer_cap);
   o+=',';o+=st.state;o+=',';o+=st.active;
   num(st.declared_fixtures);num(st.degraded?1:0);num(st.awaiting_container?1:0);
   num(st.mode_ok?1:0);num(st.score);
   o+=',';o+=st.grade;num(x.locked?1:0);num(x.favorite?1:0);
   o+=',';o+=tags_str(x);o+='\n';}
  else if(fmt==2){o+="| ";o+=x.id;o+=" | ";o+=x.name;o+=" | ";o+=x.mode;
   o+=" | ";o+=std::to_string(x.fixture_cap);o+=" | ";o+=st.state;
   o+=" | ";o+=st.grade;o+=" |\n";}
  else{o+=x.id;o+=' ';o+=x.name;o+=" mode=";o+=x.mode;
   o+=" policy=";o+=x.policy;
   o+=" fixturecap=";o+=std::to_string(x.fixture_cap);
   o+=" addresscap=";o+=std::to_string(x.address_cap);
   o+=" parsebudget=";o+=std::to_string(x.parse_budget_ms);
   o+=" breakcap=";o+=std::to_string(x.break_cap);
   o+=" duplicatetol=";o+=std::to_string(x.duplicate_tol);
   o+=" layercap=";o+=std::to_string(x.layer_cap);
   o+=" state=";o+=st.state;o+=" active=";o+=st.active;
   o+=" declared_fixtures=";o+=std::to_string(st.declared_fixtures);
   o+=" degraded=";o+=std::to_string(st.degraded?1:0);
   o+=" awaitingContainer=";o+=std::to_string(st.awaiting_container?1:0);
   o+=" modeOk=";o+=std::to_string(st.mode_ok?1:0);
   o+=" address=";o+=std::to_string(st.address_x1000);
   o+=" coverage=";o+=std::to_string(st.coverage_x1000);
   o+=" importHash=";o+=st.import_hash;
   o+=" score=";o+=std::to_string(st.score);o+=st.grade;
   if(x.locked)o+=" locked";
   if(st.identity_blocked)o+=" IDENTITY-BLOCKED";
   o+='\n';}}
 return o;}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-MVRDEPTH-2\n";
 o<<"safety txOff=1 intentOnly=1 registryOnly=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-MVRDEPTH-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split_sv(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-MVRDEPTH-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-MVRDEPTH-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-MVRDEPTH-2"))
  return fail(e,"header codec non riconosciuto");
 i++;Registry tmp;tmp.profiles_.clear();tmp.templates_.clear();tmp.saved_.clear();
 for(;i<lines.size();i++){auto&t=lines[i];
  if(t.empty()||t=="end")continue;
  auto tok=split_sv(t,' ');
  if(tok[0]=="safety")continue;
  if(tok[0]=="profile"||tok[0]=="template"){Profile x;
   if(!parse_line(tok,x,v1)||!validate(x,e))return fail(e,"riga profilo non valida");
   (tok[0]=="profile"?tmp.profiles_:tmp.templates_).push_back(std::move(x));}
  else if(tok[0]=="saved"&&tok.size()>=3)tmp.saved_.emplace_back(unesc(tok[1]),unesc(tok[2]));
  else if(tok[0]=="teach-excluded"&&tok.size()>=2)tmp.teach_excluded_.push_back(unesc(tok[1]));
  else return fail(e,"riga codec sconosciuta");}
 std::set<std::string> ids;for(auto&x:tmp.profiles_)if(!ids.insert(x.id).second)
  return fail(e,"id duplicati nel codec");
 profiles_=std::move(tmp.profiles_);templates_=std::move(tmp.templates_);
 saved_=std::move(tmp.saved_);
 teach_excluded_=std::move(tmp.teach_excluded_);
 staged_.clear();log("decode");return true;}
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
  o<<"\n"<<x.id<<" mode "<<x.mode<<" fixturecap="<<x.fixture_cap
   <<" state "<<s.state<<" policy "<<s.active
   <<" declared_fixtures "<<s.declared_fixtures<<" address "<<s.address_x1000
   <<" baseline "<<s.coverage_x1000<<" hash "<<s.import_hash
   <<" degraded "<<(s.degraded?1:0)
   <<" grade "<<s.grade<<(s.identity_blocked?" identity_blocked":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*mode,*policy;int fixture_cap,address,parse_budget,breaks,grp,objects;};
 static const Base bases[]={
  {"wash","import","strict",128,256,8000,2,16,8},
  {"beam","validate","identity-strict",128,128,8000,2,8,10},
  {"club","repair","locked-down",64,64,0,1,4,5},
  {"spot","import","strict",256,256,10000,2,16,10},
  {"ledbar","inspect","identity-strict",128,128,8000,1,8,4},
  {"theatre","import","strict",128,256,8000,2,16,8},
  {"festival","validate","lenient",256,512,10000,4,16,12},
  {"custom","import","strict",128,256,8000,2,16,8}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" MVR";x.mode=bs->mode;
  x.policy=bs->policy;x.fixture_cap=bs->fixture_cap;
  x.address_cap=bs->address;
  x.object_cap=bs->objects;x.object_count=3;x.layer_cap=bs->grp;
  x.parse_budget_ms=bs->parse_budget==0?0:std::clamp(bs->parse_budget+(variant%3)*1000,0,30000);
  x.break_cap=bs->breaks;x.seed=7+variant;
  x.unpatched_pct=std::clamp(10+energy/4,0,100);
  x.confidence_pct=std::clamp(50+energy/3,0,100);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  const char* specs[]={"Wash.gdtf","Beam.gdtf","Spot.gdtf","LedBar.gdtf"};
  const char* layers[]={"Main","Back","Front"};
  int nfx=std::clamp(8+energy/8+variant,8,16);
  x.stream.clear();
  for(int i=0;i<nfx;i++){
   if(!x.stream.empty())x.stream+=';';
   x.stream+="Fx"+std::to_string(i+1)+":"+specs[i%4]+":Full:"
    +std::to_string(1+i*16)+":1:"+layers[i%3];}
  if(x.mode=="repair")x.stream=x.stream.substr(0,x.stream.find(';',x.stream.find(';')+1));
  x.import_flag=x.mode=="repair"?0:1;
  x.note="proposta AI deterministica, fixture dichiarate/sintetiche da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&tg:x.tags)if(std::find(q.tags.begin(),q.tags.end(),tg)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(s.identity_blocked)score-=40;
  if(s.awaiting_container)score-=40;
  if(s.degraded)score-=15;
  if(!s.safety_ok)score-=30;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "mode/policy scopo + tag preferiti + fit indirizzi/coverage/parse stimato"};have=true;}}
  if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.identity_blocked?" identity_blocked":"")
  <<" mode "<<p.profile.mode<<" fixturecap="<<p.profile.fixture_cap
  <<" state "<<s.state<<" policy "<<s.active
  <<" declared_fixtures "<<s.declared_fixtures<<" address "<<s.address_x1000
   <<" baseline "<<s.coverage_x1000<<" hash "<<s.import_hash
   <<" degraded "<<(s.degraded?1:0)
  <<" mode_ok "<<(s.mode_ok?1:0)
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
  <<" envelope=break cap 1..16, address cap set dichiarato, parse budget 0..30000ms, "
    "GeneralSceneDescription.xml deterministica parsata dal reader MVR reale (persist::mvr) con layer/fixture/oggetti/indirizzi duplicati/coverage e hash import, "
    "registry only (fixture dichiarate/sintetiche, nessun file .mvr letto, niente patch in ShowEngine, cap sicurezza mai allentati), "
    "intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(s.identity_blocked)return fail(e,"provider non dichiarato: intent rifiutato");
 if(s.awaiting_container)return fail(e,"nessun container .mvr dichiarato: intent rifiutato");
 if(s.est_parse_us>10000)return fail(e,"parse stimato >10ms (dichiarato, non misurato): intent rifiutato, correggi profilo");
 if(q->confidence_pct<50)return fail(e,"confidenza <50%: intent rifiutato");
 if(q->mode=="repair"||s.incomplete)return fail(e,"mode repair/incomplete: stage intent import rifiutato");
 if(s.duplicate_addresses>0)return fail(e,"indirizzi assoluti duplicati o in conflitto: intent rifiutato");
 if(!s.safety_ok)return fail(e,"safety gate import non verificato: intent rifiutato");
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
  o+=",\"kind\":";str(x.mode);o+=",\"mode\":";str(x.mode);
  o+=",\"policy\":";str(x.policy);
  o+=",\"fixture_cap\":";num(x.fixture_cap);
  o+=",\"addressCap\":";num(x.address_cap);
  o+=",\"parseBudgetMs\":";num(x.parse_budget_ms);
  o+=",\"break_cap\":";num(x.break_cap);
  o+=",\"duplicate_tol\":";num(x.duplicate_tol);
  o+=",\"layerCap\":";num(x.layer_cap);
  o+=",\"objectCap\":";num(x.object_cap);
  o+=",\"object_count\":";num(x.object_count);
  o+=",\"missingPct\":";num(x.missing_pct);
  o+=",\"unpatchedPct\":";num(x.unpatched_pct);
  o+=",\"confidencePct\":";num(x.confidence_pct);
  o+=",\"providerFlag\":";num(x.provider_flag);
  o+=",\"containerPresent\":";num(x.container_present);
  o+=",\"importFlag\":";num(x.import_flag);
  o+=",\"seed\":";num(x.seed);
  o+=",\"outputEnabled\":";num(x.output_enabled);
  o+=",\"locked\":";boolean(x.locked);
  o+=",\"favorite\":";boolean(x.favorite);
  o+=",\"note\":";str(x.note);o+=",\"stream\":";str(x.stream);
  o+=",\"tags\":[";
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';str(x.tags[k]);}
  o+="],\"valid\":";boolean(st.valid);
  o+=",\"state\":";str(st.state);o+=",\"active\":";str(st.active);
  o+=",\"code\":";str(st.code);
  o+=",\"declared_fixtures\":";num(st.declared_fixtures);
  o+=",\"degraded\":";boolean(st.degraded);
  o+=",\"awaitingContainer\":";boolean(st.awaiting_container);
  o+=",\"identityBlocked\":";boolean(st.identity_blocked);
  o+=",\"modeOk\":";boolean(st.mode_ok);
  o+=",\"safetyOk\":";boolean(st.safety_ok);
  o+=",\"addressUsed\":";num(st.address_used);
  o+=",\"budgetPct\":";num(st.budget_pct);
  o+=",\"loadPct\":";num(st.load_pct);
  o+=",\"estParseUs\":";num(st.est_parse_us);
  o+=",\"streamBytes\":";num(st.stream_bytes);
  o+=",\"layerCount\":";num(st.layer_count);
  o+=",\"objectsParsed\":";num(st.objects_parsed);
  o+=",\"uniqueLayers\":";num(st.unique_layers);
  o+=",\"patchedCount\":";num(st.patched_count);
  o+=",\"fixtureCount\":";num(st.fixture_count);
  o+=",\"duplicateAddresses\":";num(st.duplicate_addresses);
  o+=",\"layerState\":";str(st.layer_state);
  o+=",\"importHash\":";str(st.import_hash);
  o+=",\"addressX1000\":";num(st.address_x1000);
  o+=",\"coverageX1000\":";num(st.coverage_x1000);
  o+=",\"repairApplied\":";boolean(st.repair_applied);
  o+=",\"parseState\":";str(st.parse_state);
  o+=",\"incomplete\":";boolean(st.incomplete);
  o+=",\"issueX1000\":";num(st.issue_x1000);
  o+=",\"specNormX100\":";num(st.spec_norm_x100);
  o+=",\"coveragePct\":";num(st.coverage_pct);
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
} // namespace lumen::mvrdepth

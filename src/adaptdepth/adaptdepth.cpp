#include "lumen/adaptdepth/adaptdepth.hpp"
#include "lumen/hal/hal.hpp"
#include "lumen/hal2/profiles.hpp"
#include "lumen/hal3/usb_profiles.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::adaptdepth {
namespace {
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"adapt":o;}
bool num_near(const std::string& t,const std::vector<std::string>& marks,double& out){
 // number before keyword first: "8 universi", "512 slot", "40 hz"
 for(auto&m:marks){size_t p=t.find(m);if(p==std::string::npos||p==0)continue;
  size_t b=p;while(b>0&&t[b-1]==' ')b--;
  size_t a=b;bool dot=false;
  while(a>0&&(std::isdigit((unsigned char)t[a-1])||(t[a-1]=='.'&&!dot))){if(t[a-1]=='.')dot=true;a--;}
  if(a<b){try{out=std::stod(t.substr(a,b-a));return true;}catch(...){}}}
 for(auto&m:marks){size_t p=t.find(m);if(p==std::string::npos)continue;
  size_t a=p+m.size();while(a<t.size()&&!(std::isdigit((unsigned char)t[a])||t[a]=='.')){if(a-p>m.size()+4)break;a++;}
  if(a>=t.size()||a-p>m.size()+4)continue;
  size_t b=a;bool dot=false;
  while(b<t.size()&&(std::isdigit((unsigned char)t[b])||(t[b]=='.'&&!dot))){if(t[b]=='.')dot=true;b++;}
  try{out=std::stod(t.substr(a,b-a));return true;}catch(...){}}
 return false;}
unsigned long long profile_hash(const Profile& x){
 unsigned long long h=1469598103934665603ULL;
 auto mix=[&](unsigned long long v){h^=v+0x9e3779b97f4a7c15ULL;h*=1099511628211ULL;};
 for(unsigned char c:x.id+x.purpose+x.kind+x.transport+x.description){h^=c;h*=1099511628211ULL;}
 mix((unsigned)x.probe_devices);mix((unsigned)x.match_target_pct);mix((unsigned)x.ambiguous_cap_pct);
 mix((unsigned)x.ports);mix((unsigned)x.confidence_floor_pct);mix((unsigned)x.refresh_hz);
 mix((unsigned)x.slots);mix((unsigned)x.probe_budget_ms);mix((unsigned)x.ops_budget);
 mix((unsigned)x.latency_cap_ms_x10);mix((unsigned)x.unknown_cap_x10);mix((unsigned)x.universes);
 mix((unsigned)x.confidence_pct);mix((unsigned)x.unmatched_cap_pct);mix((unsigned)x.break_us);
 mix((unsigned)x.sample_pct);mix((unsigned)x.min_headroom_pct);mix((unsigned)x.untested_cap);
 mix((unsigned)x.manual_confirm);mix((unsigned)x.confirm_required);mix((unsigned)x.allow_export);
 return h;}
unsigned long long metrics_hash(const Profile& x){
 Profile c=x;c.id="";c.name="";c.description="";c.note="";c.tags.clear();
 c.locked=c.favorite=false;return profile_hash(c);}
hal::AdapterKind kind_of(const std::string& k){
 if(k=="virtual")return hal::AdapterKind::VirtualDemo;
 if(k=="enttec-open")return hal::AdapterKind::EnttecOpen;
 if(k=="enttec-pro")return hal::AdapterKind::EnttecPro;
 if(k=="enttec-pro-mk2")return hal::AdapterKind::EnttecProMk2;
 if(k=="udmx")return hal::AdapterKind::Udmx;
 if(k=="ftdi")return hal::AdapterKind::FtdiGeneric;
 if(k=="artnet")return hal::AdapterKind::ArtNet;
 if(k=="sacn")return hal::AdapterKind::Sacn;
 return hal::AdapterKind::GenericSerial;}
bool serial_kind(const std::string& k){return in_list(k,{"enttec-open","enttec-pro","enttec-pro-mk2","udmx","generic-serial","ftdi"});}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.id.size()>64)return bad("id non valido");
 for(char c:x.id)if(!(std::islower((unsigned char)c)||std::isdigit((unsigned char)c)||c=='-'||c=='_'))return bad("id: solo minuscole/cifre/-/_");
 if(x.name.empty())return bad("nome vuoto");
 if(!in_list(x.purpose,{"theatre","concert","club","touring","install","broadcast","studio","custom"}))return bad("purpose non valido");
 if(!in_list(x.kind,{"virtual","enttec-open","enttec-pro","enttec-pro-mk2","udmx","generic-serial","ftdi","artnet","sacn"}))return bad("kind non valido");
 if(!in_list(x.transport,{"virtual","ftdi-vcp","cdc-acm","vendor-control","vendor-bulk","network","unknown"}))return bad("transport non valido");
 if(x.probe_devices<6||x.probe_devices>64)return bad("probe_devices 6..64");
 if(x.match_target_pct<10||x.match_target_pct>100)return bad("match_target 10..100");
 if(x.ambiguous_cap_pct<0||x.ambiguous_cap_pct>100)return bad("ambiguous_cap 0..100");
 if(x.ports<1||x.ports>8)return bad("ports 1..8");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence_floor 0..100");
 if(x.refresh_hz<1||x.refresh_hz>44)return bad("refresh_hz 1..44");
 if(x.slots<1||x.slots>512)return bad("slots 1..512");
 if(x.probe_budget_ms<10||x.probe_budget_ms>2000)return bad("probe_budget 10..2000");
 if(x.ops_budget<0||x.ops_budget>8192)return bad("ops_budget 0..8192");
 if(x.latency_cap_ms_x10<10||x.latency_cap_ms_x10>1000)return bad("latency_cap_x10 10..1000");
 if(x.unknown_cap_x10<0||x.unknown_cap_x10>30)return bad("unknown_cap_x10 0..30");
 if(x.universes<0||x.universes>64)return bad("universes 0..64");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidence 0..100");
 if(x.unmatched_cap_pct<0||x.unmatched_cap_pct>100)return bad("unmatched_cap 0..100");
 if(x.break_us<0||x.break_us>300)return bad("break_us 0..300");
 if(x.sample_pct<0||x.sample_pct>100)return bad("sample 0..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min_headroom 0..100");
 if(x.untested_cap<0||x.untested_cap>64)return bad("untested_cap 0..64");
 if(x.manual_confirm<0||x.manual_confirm>1||x.confirm_required<0||x.confirm_required>1||x.allow_export<0||x.allow_export>1)return bad("flag 0/1");
 if(x.output_enabled!=0)return bad("output_enabled deve restare 0 (TX OFF)");
 return true;}
namespace {
AdaptMetrics adapt_metrics_uncached(const Profile& x){
 AdaptMetrics m;m.kind_name=x.kind;m.transport_kind=x.transport;
 m.devices_total=x.probe_devices;
 m.eff_match_target_pct=x.match_target_pct;m.eff_ports=x.ports;
 m.eff_ambiguous_cap_pct=x.ambiguous_cap_pct;
 auto builtins=hal2::builtinProfiles();m.builtin_count=(int)builtins.size();
 auto catalog=hal3::usbAdapterCatalog();m.usb_catalog_count=(int)catalog.size();
 auto kind=kind_of(x.kind);
 auto base=hal2::builtinProfileFor(kind);
 if(!base){m.probe_errors++;m.violations="no-builtin-profile";m.violation_count=1;return m;}
 hal2::AdapterProfile ap=*base;
 ap.universeCount=std::max(1,x.universes);ap.refreshHz=x.refresh_hz;
 ap.slots=x.slots;ap.breakUs=x.break_us;ap.rdmEnabled=false;  // RDM BLOCKED
 auto issues=hal2::validateProfile(ap);
 for(auto&i:issues){if(i.severity==hal2::Severity::Error)m.compat_errors++;
  else if(i.severity==hal2::Severity::Warning)m.compat_warnings++;}
 double frame_ms=hal2::estimatedFrameMs(ap);
 m.frame_ms_x10=(int)std::llround(frame_ms*10.0);
 m.sustainable_hz_x10=(int)std::llround(hal2::maxSustainableHz(ap)*10.0);
 // Synthetic mock enumeration: cycle the real hal3 catalog for
 // serial kinds (known truth), inject unknown share; network /
 // virtual kinds use synthetic descriptors matched by hal2
 // compatibility only (no socket, no enumeration).
 int sampled=std::max(1,(int)std::llround(x.probe_devices*x.sample_pct/100.0));
 if(x.sample_pct==0)sampled=0;
 m.sampled_devices=sampled;m.devices_used=sampled;
 int unknown_n=(int)std::llround(sampled*x.unknown_cap_x10/100.0);
 auto for_kind_pool=hal3::usbProfilesForKind(kind);
 std::vector<hal3::MockUsbDevice> before,after;
 std::set<std::string> kinds;
 long score_sum=0,conf_sum=0;int matched=0,ambiguous=0,unmatched=0,false_m=0;
 for(int i=0;i<sampled;i++){
  bool unknown=i<unknown_n;
  hal3::MockUsbDevice d;
  std::string truth_kind;
  if(serial_kind(x.kind)&&!catalog.empty()&&!unknown){
   // Prefer catalog entries of the declared kind, else cycle all.
   const auto& pool=for_kind_pool.empty()?catalog:for_kind_pool;
   const auto& cp=pool[(size_t)i%pool.size()];
   d.vid=cp.vid?cp.vid:(std::uint16_t)0x0403;d.pid=cp.pid?cp.pid:(std::uint16_t)0x6001;
   d.manufacturer=cp.manufacturerHints.empty()?"mock":cp.manufacturerHints[0];
   d.product=cp.productHints.empty()?cp.name:cp.productHints[0];
   d.serial="MOCK"+std::to_string(1000+i);d.path="/dev/ttyUSB"+std::to_string(i%8);
   d.bus=1;d.address=2+i;truth_kind=hal2::adapterKindKey(cp.kind);
  }else if(unknown){
   d.vid=0x1234;d.pid=(std::uint16_t)(0x5000+i);d.manufacturer="unknown";
   d.product="unknown widget";d.serial="UNK"+std::to_string(i);
   d.path="/dev/ttyUSB"+std::to_string(i%8);d.bus=1;d.address=40+i;truth_kind="unknown";
  }else{  // virtual / artnet / sacn synthetic descriptor
   d.vid=0;d.pid=0;d.manufacturer="lumen-mock";d.product=x.kind+" node";
   d.serial="NET"+std::to_string(i);d.path="";d.bus=-1;d.address=-1;truth_kind=x.kind;
  }
  before.push_back(d);
  int score=0;bool amb=false;std::string best_kind;
  if(serial_kind(x.kind)||unknown){
   auto matches=hal3::matchUsbProfiles(d);
   amb=hal3::usbMatchIsAmbiguous(matches);
   if(!matches.empty()){score=matches[0].score;best_kind=hal2::adapterKindKey(matches[0].kind);}
   auto ident=hal::identifyDevice(d.vid,d.pid,d.product);
   conf_sum+=(int)std::llround(ident.confidence*100.0);
   if(i==0)m.identify_confidence_pct=(int)std::llround(ident.confidence*100.0);
  }else{
   hal::DeviceDescriptor desc;desc.id=x.kind+":mock"+std::to_string(i);
   desc.kind=kind;desc.name=d.product;desc.universeCount=std::max(1,x.universes);
   desc.supportsRdm=false;
   auto compat=hal2::checkCompatibility(ap,desc);
   int errs=0;for(auto&c:compat)if(c.severity==hal2::Severity::Error)errs++;
   score=errs?0:95;best_kind=x.kind;conf_sum+=95;
   if(i==0)m.identify_confidence_pct=95;
  }
  score_sum+=score;
  if(!best_kind.empty())kinds.insert(best_kind);
  bool is_matched=score>=x.confidence_floor_pct&&score>0;
  if(is_matched){matched++;
   if(!unknown&&truth_kind!="unknown"&&best_kind!=truth_kind&&serial_kind(x.kind))false_m++;}
  else unmatched++;
  if(amb)ambiguous++;
 }
 // Hot-plug diff probe: after = before minus last, plus one new,
 // first moved path (changed). Pure data, output never survives.
 after=before;
 if(after.size()>1)after.pop_back();
 if(!after.empty())after[0].path="/dev/ttyUSB9";
 {hal3::MockUsbDevice nd;nd.vid=0x0403;nd.pid=0x6001;nd.product="enttec dmx usb pro";
  nd.serial="MOCKNEW";nd.path="/dev/ttyUSB7";nd.bus=1;nd.address=99;after.push_back(nd);}
 auto diff=hal3::diffUsbEnumerations(before,after);
 m.hotplug_added=(int)diff.added.size();m.hotplug_removed=(int)diff.removed.size();
 m.hotplug_changed=(int)diff.changed.size();
 m.devices_checked=sampled;m.eval_total=sampled;m.eval_checks=sampled*4;
 m.adapt_checks=sampled*4+(int)builtins.size()+(int)catalog.size();
 m.ops_generated=m.adapt_checks;
 m.matched_clean=matched;m.catalog_matched=matched;m.catalog_total=sampled;
 m.unmatched_count=unmatched;m.ambiguous_count=ambiguous;m.false_matched=false_m;
 m.kinds_seen=(int)kinds.size();
 m.matched_pct=sampled?(int)std::llround(100.0*matched/sampled):0;
 m.eff_matched_pct=m.matched_pct;
 m.mean_score_pct=sampled?(int)std::llround((double)score_sum/sampled):0;
 m.mean_confidence_pct=sampled?(int)std::llround((double)conf_sum/sampled):0;
 m.mean_ambiguous_pct=sampled?(int)std::llround(100.0*ambiguous/sampled):0;
 m.untested_pct=x.probe_devices?(int)std::llround(100.0*(x.probe_devices-sampled)/x.probe_devices):0;
 m.granted_pct=m.matched_pct;
 m.frame_breach_us=std::max(0,(int)std::llround(frame_ms*1000.0)-x.latency_cap_ms_x10*100);
 int budget=std::max(1,x.ops_budget);
 m.eff_headroom_pct=x.ops_budget==0?0:clampi((int)std::llround(100.0*(budget-m.ops_generated)/budget),0,100);
 m.within_budget=m.ops_generated<=x.ops_budget&&frame_ms*10.0<=x.latency_cap_ms_x10;
 std::vector<std::string> v;
 if(m.matched_pct<x.match_target_pct)v.push_back("matched-below-target");
 if(m.mean_ambiguous_pct>x.ambiguous_cap_pct)v.push_back("ambiguous-over-cap");
 if(sampled&&100.0*unmatched/sampled>x.unmatched_cap_pct)v.push_back("unmatched-over-cap");
 if(m.frame_breach_us>0)v.push_back("frame-over-latency-cap");
 if(m.compat_errors>0)v.push_back("hal2-profile-errors");
 if(x.refresh_hz*10>m.sustainable_hz_x10&&serial_kind(x.kind))v.push_back("refresh-over-sustainable");
 if(x.universes==0)v.push_back("no-universes");
 if(x.ports>std::max(1,x.universes)&&serial_kind(x.kind))v.push_back("ports-over-universes");
 if(!x.manual_confirm&&serial_kind(x.kind))v.push_back("manual-confirm-off");
 if(m.untested_pct>x.untested_cap)v.push_back("untested-over-cap");
 if(m.eff_headroom_pct<x.min_headroom_pct)v.push_back("headroom-below-min");
 if(false_m>0)v.push_back("false-matched");
 m.violation_count=(int)v.size();
 for(size_t i=0;i<v.size();i++){if(i)m.violations+=",";m.violations+=v[i];}
 m.adapt_ok=m.compat_errors==0&&m.matched_pct>=x.match_target_pct;
 unsigned long long h=profile_hash(x);
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",h);m.checksum=buf;
 return m;}
} // namespace
AdaptMetrics adapt_metrics(const Profile& x){
 static std::unordered_map<unsigned long long,AdaptMetrics> cache;
 unsigned long long h=metrics_hash(x);
 auto it=cache.find(h);if(it!=cache.end())return it->second;
 auto m=adapt_metrics_uncached(x);
 if(cache.size()>8192)cache.clear();
 cache.emplace(h,m);return m;}
namespace {
Stats stats_uncached(const Profile& x){
 Stats s;std::string e;s.valid=validate(x,&e);
 auto m=adapt_metrics(x);
 s.adapt_ok=m.adapt_ok;s.matched_pct=m.matched_pct;s.ops_generated=m.ops_generated;
 s.violations=m.violation_count;s.headroom_pct=m.eff_headroom_pct;
 s.warnings=m.compat_warnings+(x.confidence_pct<x.confidence_floor_pct?1:0)
  +(x.description.empty()?1:0)+(!x.confirm_required?1:0);
 int score=m.matched_pct;
 score-=m.violation_count*6;score-=m.false_matched*4;
 score-=std::max(0,m.mean_ambiguous_pct-x.ambiguous_cap_pct)/2;
 if(x.confidence_pct<x.confidence_floor_pct)score-=10;
 if(!s.valid)score=0;
 s.score=clampi(score,0,100);
 s.grade=s.score>=90?"A":s.score>=80?"B":s.score>=70?"C":s.score>=55?"D":s.score>=40?"E":"F";
 s.stageable=s.valid&&m.adapt_ok&&x.confidence_pct>=x.confidence_floor_pct
  &&m.eff_headroom_pct>=x.min_headroom_pct&&x.universes>0;
 s.state=!s.valid||m.compat_errors>0?"blocked":s.stageable?"ready":"review";
 return s;}
} // namespace
Stats stats(const Profile& x){
 static std::unordered_map<unsigned long long,Stats> cache;
 unsigned long long h=metrics_hash(x)^0xada97ULL;
 auto it=cache.find(h);if(it!=cache.end())return it->second;
 auto s=stats_uncached(x);
 if(cache.size()>8192)cache.clear();
 cache.emplace(h,s);return s;}
Profile generate(std::string_view description,std::string_view purpose){
 Profile x;std::string t=lower(description);
 x.purpose=in_list(purpose,{"theatre","concert","club","touring","install","broadcast","studio","custom"})?std::string(purpose):"custom";
 if(has(t,"teatro")||has(t,"theatre")||has(t,"theater"))x.purpose="theatre";
 else if(has(t,"concerto")||has(t,"concert")||has(t,"live"))x.purpose="concert";
 else if(has(t,"club")||has(t,"disco"))x.purpose="club";
 else if(has(t,"tour")||has(t,"tournée")||has(t,"tournee"))x.purpose="touring";
 else if(has(t,"install")||has(t,"fisso")||has(t,"museum")||has(t,"museo"))x.purpose="install";
 else if(has(t,"broadcast")||has(t,"tv")||has(t,"studio tv"))x.purpose="broadcast";
 else if(has(t,"studio"))x.purpose="studio";
 // kind: most specific first; output words never enable output.
 if(has(t,"mk2")||has(t,"mk ii")||has(t,"due porte")||has(t,"2 porte")){x.kind="enttec-pro-mk2";x.ports=2;x.universes=2;}
 else if(has(t,"enttec pro")||has(t,"dmx usb pro")||has(t,"usb pro"))x.kind="enttec-pro";
 else if(has(t,"enttec open")||has(t,"open dmx"))x.kind="enttec-open";
 else if(has(t,"udmx")){x.kind="udmx";x.transport="vendor-control";x.refresh_hz=30;}
 else if(has(t,"art-net")||has(t,"artnet")){x.kind="artnet";x.transport="network";x.universes=4;}
 else if(has(t,"sacn")||has(t,"e1.31")){x.kind="sacn";x.transport="network";x.universes=4;}
 else if(has(t,"ftdi"))x.kind="ftdi";
 else if(has(t,"seriale")||has(t,"serial")||has(t,"rs-485")||has(t,"rs485")){x.kind="generic-serial";x.transport="cdc-acm";}
 else if(has(t,"virtuale")||has(t,"virtual")||has(t,"demo")){x.kind="virtual";x.transport="virtual";x.universes=16;}
 if(has(t,"cdc")||has(t,"acm"))x.transport="cdc-acm";
 if(has(t,"vendor"))x.transport="vendor-bulk";
 double n=0;
 if(num_near(t,{"universi","universes","universe","u="},n))x.universes=clampi((int)std::llround(n),0,64);
 if(num_near(t,{"porte","ports","port="},n))x.ports=clampi((int)std::llround(n),1,8);
 if(num_near(t,{"hz","refresh","fps"},n))x.refresh_hz=clampi((int)std::llround(n),1,44);
 if(num_near(t,{"slot","canali","channels"},n))x.slots=clampi((int)std::llround(n),1,512);
 if(num_near(t,{"dispositivi","devices","probe"},n))x.probe_devices=clampi((int)std::llround(n),6,64);
 if(has(t,"preciso")||has(t,"precise")||has(t,"affidabile")||has(t,"reliable")){x.match_target_pct=90;x.confidence_floor_pct=50;x.confidence_pct=90;}
 if(has(t,"economico")||has(t,"budget")||has(t,"cheap")){x.match_target_pct=70;x.confidence_pct=70;}
 if(has(t,"chiedimi")||has(t,"conferma")||has(t,"confirm")||has(t,"manuale")||has(t,"manual")){x.confirm_required=1;x.manual_confirm=1;}
 if(has(t,"senza conferma")||has(t,"no confirm"))x.confirm_required=0;
 // Tighten-only safety: output/RDM/transmit words lock export
 // and force manual confirm; output stays OFF always.
 if(has(t,"output")||has(t,"uscita")||has(t,"trasmetti")||has(t,"transmit")||has(t,"rdm")||has(t,"accendi")){
  x.allow_export=0;x.manual_confirm=1;x.confirm_required=1;}
 x.output_enabled=0;
 x.description=std::string(description);
 x.id=slug(x.purpose+"-"+x.kind+"-"+std::string(description));
 x.name=x.purpose+" "+x.kind+" adapter";
 x.tags={x.purpose,x.kind};
 return x;}
Registry::Registry(){
 Profile a;a.id="theatre-enttec-pro";a.name="Theatre Enttec Pro";
 a.purpose="theatre";a.kind="enttec-pro";a.transport="ftdi-vcp";
 a.description="teatro enttec pro 1 universo 40hz conferma manuale";
 a.tags={"theatre","enttec-pro"};a.favorite=true;
 Profile b;b.id="touring-mk2";b.name="Touring Pro Mk2 dual";
 b.purpose="touring";b.kind="enttec-pro-mk2";b.transport="ftdi-vcp";
 b.ports=2;b.universes=2;b.description="touring mk2 due porte 2 universi";
 b.tags={"touring","enttec-pro-mk2"};
 Profile c;c.id="install-artnet";c.name="Install Art-Net node";
 c.purpose="install";c.kind="artnet";c.transport="network";c.universes=4;
 c.description="installazione artnet 4 universi (solo registry, TX OFF)";
 c.tags={"install","artnet"};
 Profile d;d.id="studio-virtual";d.name="Studio virtual demo";
 d.purpose="studio";d.kind="virtual";d.transport="virtual";d.universes=16;
 d.description="studio virtuale demo sicuro";
 d.tags={"studio","virtual"};
 profiles_={a,b,c,d};
 Profile t=a;t.id="tpl-theatre-pro";t.name="Template theatre Pro";t.favorite=false;
 templates_={t};
 saved_={{"teatro","theatre"},{"rete","artnet"}};
}
const Profile* Registry::find(std::string_view id)const{for(auto&p:profiles_)if(p.id==id)return&p;return nullptr;}
Profile* Registry::find_mut(std::string_view id){for(auto&p:profiles_)if(p.id==id)return&p;return nullptr;}
bool Registry::upsert(Profile x,std::string* err){
 if(!validate(x,err))return false;
 if(auto*p=find_mut(x.id)){if(p->locked){if(err)*err="profilo bloccato";
 return false;}
  x.locked=p->locked;x.favorite=p->favorite;*p=std::move(x);}
 else profiles_.push_back(std::move(x));
 log("upsert");return true;}
bool Registry::remove(std::string_view id,std::string* err){
 auto*p=find_mut(id);if(!p){if(err)*err="non trovato";
 return false;}
 if(p->locked){if(err)*err="profilo bloccato";
 return false;}
 profiles_.erase(std::remove_if(profiles_.begin(),profiles_.end(),[&](auto&q){return q.id==id;}),profiles_.end());
 log("remove");return true;}
bool Registry::duplicate(std::string_view id,std::string nid,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";
 return false;}
 if(find(nid)){if(err)*err="id gia esistente";
 return false;}
 Profile c=*p;c.id=nid;c.name=p->name+" copy";c.locked=false;
 if(!validate(c,err))return false;
 profiles_.push_back(std::move(c));log("duplicate");return true;}
bool Registry::rename(std::string_view id,std::string name,std::string* err){
 auto*p=find_mut(id);if(!p){if(err)*err="non trovato";
 return false;}
 if(p->locked){if(err)*err="profilo bloccato";
 return false;}
 if(name.empty()){if(err)*err="nome vuoto";
 return false;}
 p->name=std::move(name);log("rename");return true;}
bool Registry::move(std::string_view id,int delta,std::string* err){
 int idx=-1;for(int i=0;i<(int)profiles_.size();i++)if(profiles_[i].id==id)idx=i;
 if(idx<0){if(err)*err="non trovato";
 return false;}
 int to=clampi(idx+delta,0,(int)profiles_.size()-1);
 if(to==idx)return true;
 Profile c=profiles_[idx];profiles_.erase(profiles_.begin()+idx);
 profiles_.insert(profiles_.begin()+to,std::move(c));log("move");return true;}
bool Registry::set_locked(std::string_view id,bool v,std::string* err){auto*p=find_mut(id);if(!p){if(err)*err="non trovato";
 return false;}p->locked=v;log("lock");return true;}
bool Registry::set_favorite(std::string_view id,bool v,std::string* err){auto*p=find_mut(id);if(!p){if(err)*err="non trovato";
 return false;}p->favorite=v;log("favorite");return true;}
bool Registry::set_note(std::string_view id,std::string note,std::string* err){auto*p=find_mut(id);if(!p){if(err)*err="non trovato";
 return false;}if(p->locked){if(err)*err="profilo bloccato";
 return false;}p->note=std::move(note);log("note");return true;}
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
  else if(op=="probe-devices")c.probe_devices=clampi(c.probe_devices+num,6,64);
  else if(op=="match-target")c.match_target_pct=clampi(c.match_target_pct+num,10,100);
  else if(op=="ambiguous-cap")c.ambiguous_cap_pct=clampi(c.ambiguous_cap_pct+num,0,100);
  else if(op=="ports")c.ports=clampi(c.ports+num,1,8);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="refresh")c.refresh_hz=clampi(c.refresh_hz+num,1,44);
  else if(op=="slots")c.slots=clampi(c.slots+num,1,512);
  else if(op=="probe-budget")c.probe_budget_ms=clampi(c.probe_budget_ms+num,10,2000);
  else if(op=="ops-budget")c.ops_budget=clampi(c.ops_budget+num,0,8192);
  else if(op=="latency-cap")c.latency_cap_ms_x10=clampi(c.latency_cap_ms_x10+num,10,1000);
  else if(op=="unknown-cap")c.unknown_cap_x10=clampi(c.unknown_cap_x10+num,0,30);
  else if(op=="universes")c.universes=clampi(c.universes+num,0,64);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="unmatched-cap")c.unmatched_cap_pct=clampi(c.unmatched_cap_pct+num,0,100);
  else if(op=="break-us")c.break_us=clampi(c.break_us+num,0,300);
  else if(op=="sample")c.sample_pct=clampi(c.sample_pct+num,0,100);
  else if(op=="untested-cap")c.untested_cap=clampi(c.untested_cap+num,0,64);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="kind")c.kind=std::string(arg);
  else if(op=="transport")c.transport=std::string(arg);
  else if(op=="manual-confirm")c.manual_confirm=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-export")c.allow_export=num?1:0;
  else done=false;
  if(done&&validate(c)&&!(c==*p)){*p=std::move(c);r.changed++;}
 }
 log("batch "+std::string(op));return r;}
std::vector<Profile> Registry::search(std::string_view text,int sort_idx,bool desc,std::string_view tag,bool fav,bool locked)const{
 std::vector<Profile> o;std::string t=lower(text);
 for(auto&p:profiles_){
  if(fav&&!p.favorite)continue;
  if(locked&&!p.locked)continue;
  if(!tag.empty()&&std::find(p.tags.begin(),p.tags.end(),tag)==p.tags.end())continue;
  if(!t.empty()&&lower(p.id+" "+p.name+" "+p.purpose+" "+p.kind+" "+p.transport+" "+p.description+" "+p.note).find(t)==std::string::npos)continue;
  o.push_back(p);}
 if(sort_idx==0){if(desc)std::reverse(o.begin(),o.end());return o;}
 std::vector<double> keys;keys.reserve(o.size());
 for(auto&p:o)keys.push_back(sort_idx==1?p.probe_devices:sort_idx==2?p.match_target_pct:
  sort_idx==3?p.slots:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.unknown_cap_x10:sort_idx==6?stats(p).score:0);
 std::vector<size_t> idx(o.size());for(size_t i=0;i<o.size();i++)idx[i]=i;
 std::stable_sort(idx.begin(),idx.end(),[&](size_t a,size_t b){
  if(sort_idx==7)return desc?lower(o[a].name)>lower(o[b].name):lower(o[a].name)<lower(o[b].name);
  return desc?keys[a]>keys[b]:keys[a]<keys[b];});
 std::vector<Profile> sorted;sorted.reserve(o.size());
 for(size_t i:idx)sorted.push_back(o[i]);
 return sorted;}
std::vector<std::string> Registry::diagnostics()const{
 static std::unordered_map<unsigned long long,std::vector<std::string>> cache;
 unsigned long long h=1469598103934665603ULL;
 for(auto&p:profiles_){h^=profile_hash(p);h*=1099511628211ULL;
  for(unsigned char c:p.name){h^=c;h*=1099511628211ULL;}
  for(auto&t:p.tags)for(unsigned char c:t){h^=c;h*=1099511628211ULL;}}
 auto it=cache.find(h);if(it!=cache.end())return it->second;
 auto o=diagnostics_uncached();
 if(cache.size()>4096)cache.clear();
 cache.emplace(h,o);return o;}
std::vector<std::string> Registry::diagnostics_uncached()const{
 std::vector<std::string> o;
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo adapter");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.purpose+"/"+p.kind+"/"+p.transport]++;
  auto m=adapt_metrics(p);
  if(p.universes==0)o.push_back(p.id+": nessun universo dichiarato (stage rifiutato)");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.matched_pct<p.match_target_pct)o.push_back(p.id+": matched sotto match-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom probe sotto il minimo");
  if(m.untested_pct>p.untested_cap)o.push_back(p.id+": scoperto oltre cap");
  if(p.ops_budget==0&&m.ops_generated>0)o.push_back(p.id+": ops budget zero con dispositivi nel probe");
  if(m.unmatched_count>0)o.push_back(p.id+": dispositivi mock non riconosciuti nel probe");
  if(m.ambiguous_count>0)o.push_back(p.id+": match ambiguo (conferma manuale, es. FTDI Open vs Pro)");
  if(p.refresh_hz>40)o.push_back(p.id+": refresh oltre 40Hz (jitter seriale)");
  if(p.unknown_cap_x10>10)o.push_back(p.id+": unknown share oltre 10%");
  if(p.latency_cap_ms_x10>500)o.push_back(p.id+": latency-cap oltre 50ms");
  if(serial_kind(p.kind)&&p.break_us<88)o.push_back(p.id+": break sotto 88us (minimo DMX512)");
  if(p.slots<512)o.push_back(p.id+": frame parziale sotto 512 slot");
  if(p.description.empty())o.push_back(p.id+": descrizione adapter assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(!p.manual_confirm&&serial_kind(p.kind))o.push_back(p.id+": conferma manuale off su kind seriale");
  if(p.probe_budget_ms>100)o.push_back(p.id+": probe budget oltre 100ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo purpose/kind/transport duplicata: "+n);
 return o;}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,purpose,kind,transport,probe_devices,match_target,ambiguous_cap,ports,confidence_floor,refresh_hz,slots,probe_budget_ms,ops_budget,latency_cap_x10,unknown_cap_x10,universes,confidence,matched,ops_generated,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.kind<<","<<p.transport<<","<<p.probe_devices<<","<<p.match_target_pct<<","<<p.ambiguous_cap_pct<<","<<p.ports<<","<<p.confidence_floor_pct<<","<<p.refresh_hz<<","<<p.slots<<","<<p.probe_budget_ms<<","<<p.ops_budget<<","<<p.latency_cap_ms_x10<<","<<p.unknown_cap_x10<<","<<p.universes<<","<<p.confidence_pct<<","<<s.matched_pct<<","<<s.ops_generated<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Adapter registry (S39.01, mock enumeration, TX OFF)\n\n| id | name | purpose | kind | matched | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.kind<<" | "<<s.matched_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili adapter: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.kind<<"/"<<p.transport<<"] probeDevices "<<p.probe_devices<<" matchTarget "<<p.match_target_pct<<"% unknownCapX10 "<<p.unknown_cap_x10<<" matched "<<s.matched_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.kind<<"|"<<p.transport
  <<"|"<<p.probe_devices<<"|"<<p.match_target_pct<<"|"<<p.ambiguous_cap_pct<<"|"<<p.ports<<"|"<<p.confidence_floor_pct
  <<"|"<<p.refresh_hz<<"|"<<p.slots<<"|"<<p.probe_budget_ms<<"|"<<p.ops_budget<<"|"<<p.latency_cap_ms_x10
  <<"|"<<p.unknown_cap_x10<<"|"<<p.universes<<"|"<<p.confidence_pct<<"|"<<p.unmatched_cap_pct<<"|"<<p.break_us
  <<"|"<<p.sample_pct<<"|"<<p.min_headroom_pct<<"|"<<p.untested_cap<<"|"<<p.manual_confirm
  <<"|"<<p.confirm_required<<"|"<<p.allow_export<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.kind=t[4];p.transport=t[5];
  p.probe_devices=std::stoi(t[6]);p.match_target_pct=std::stoi(t[7]);p.ambiguous_cap_pct=std::stoi(t[8]);
  p.ports=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.refresh_hz=std::stoi(t[11]);
  if(v1){p.slots=512;p.probe_budget_ms=16;p.ops_budget=4096;p.latency_cap_ms_x10=250;
   p.unknown_cap_x10=0;p.universes=1;p.confidence_pct=80;p.unmatched_cap_pct=20;p.break_us=120;
   p.sample_pct=100;p.min_headroom_pct=10;p.untested_cap=16;p.manual_confirm=1;
   p.confirm_required=1;p.allow_export=1;p.output_enabled=0;}
  else{p.slots=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);
   p.ops_budget=std::stoi(t[14]);p.latency_cap_ms_x10=std::stoi(t[15]);
   p.unknown_cap_x10=std::stoi(t[16]);p.universes=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.unmatched_cap_pct=std::stoi(t[19]);
   p.break_us=std::stoi(t[20]);p.sample_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.untested_cap=std::stoi(t[23]);
   p.manual_confirm=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_export=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-ADAPTDEPTH-2\ntxOff=1\nintentOnly=1\nregistryOnly=1\nmodelOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-ADAPTDEPTH-2"&&lines[0]!="LUMEN-ADAPTDEPTH-1")){
  if(err)*err="header codec non valido";
 return false;
 }
 bool v1=lines[0]=="LUMEN-ADAPTDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";
 return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";
 return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("registryOnly=",0)==0||l.rfind("modelOnly=",0)==0)continue;
  if(l.rfind("P|",0)==0){Profile p;if(!parse_line(l,p,v1)){if(err)*err="riga profilo corrotta";
 return false;}np.push_back(std::move(p));}
  else if(l.rfind("T|",0)==0){Profile p;if(!parse_line("P"+l.substr(1),p,v1)){if(err)*err="riga template corrotta";
 return false;}nt.push_back(std::move(p));}
  else if(l.rfind("S|",0)==0){auto t=split_raw(l,'|');if(t.size()<3){if(err)*err="saved search corrotta";
 return false;}ns.emplace_back(unesc(t[1]),unesc(t[2]));}
  else if(l.rfind("X|",0)==0)nx.push_back(unesc(l.substr(2)));
  else{if(err)*err="riga sconosciuta nel codec";
 return false;}}
 profiles_=std::move(np);templates_=std::move(nt);saved_=std::move(ns);teach_excluded_=std::move(nx);
 log("decode");return true;}
bool Registry::import_strategy(std::string_view data,int strategy,std::string* err,BatchResult* counts){
 Registry tmp;if(!tmp.decode(data,err))return false;
 BatchResult r;
 for(auto&p:tmp.profiles_){
  auto* e=find_mut(p.id);
  if(!e){profiles_.push_back(p);r.changed++;continue;}
  if(strategy==0){r.missing++;continue;}
  if(strategy==1){r.missing++;continue;}
  if(strategy==2){if(e->locked){r.skipped_locked++;continue;}*e=p;r.changed++;}
  else if(strategy==3){Profile c=p;c.id=p.id+"-imp";int k=2;while(find(c.id))c.id=p.id+"-imp"+std::to_string(k++);
   c.locked=false;profiles_.push_back(std::move(c));r.changed++;}
  else{if(err)*err="layout non valida";
 return false;}}
 if(counts)*counts=r;
 log("import strategy "+std::to_string(strategy));return true;}
bool Registry::add_template_from(std::string_view pid,std::string tid,std::string name,std::string* err){
 auto*p=find(pid);if(!p){if(err)*err="non trovato";
 return false;}
 for(auto&t:templates_)if(t.id==tid){if(err)*err="template gia esistente";
 return false;}
 Profile c=*p;c.id=tid;c.name=name.empty()?p->name:name;c.locked=false;
 if(!validate(c,err))return false;
 templates_.push_back(std::move(c));log("tpl-add");return true;}
bool Registry::rename_template(std::string_view tid,std::string name,std::string* err){
 for(auto&t:templates_)if(t.id==tid){if(name.empty()){if(err)*err="nome vuoto";
 return false;}t.name=std::move(name);log("tpl-rename");return true;}
 if(err)*err="template non trovato";
 return false;
}
bool Registry::remove_template(std::string_view tid,std::string* err){
 size_t n=templates_.size();
 templates_.erase(std::remove_if(templates_.begin(),templates_.end(),[&](auto&t){return t.id==tid;}),templates_.end());
 if(templates_.size()==n){if(err)*err="template non trovato";
 return false;}log("tpl-remove");return true;}
bool Registry::instantiate_template(std::string_view tid,std::string id,std::string name,std::string* err){
 for(auto&t:templates_)if(t.id==tid){if(find(id)){if(err)*err="id gia esistente";
 return false;}
  Profile c=t;c.id=id;c.name=name.empty()?t.name:name;c.locked=false;
  if(!validate(c,err))return false;
 profiles_.push_back(std::move(c));log("tpl-inst");return true;}
 if(err)*err="template non trovato";
 return false;
}
bool Registry::save_search(std::string name,std::string query,std::string* err){
 if(name.empty()){if(err)*err="nome ricerca vuoto";
 return false;}
 for(auto&[n,q]:saved_)if(n==name){q=query;log("saved-save");return true;}
 saved_.emplace_back(std::move(name),std::move(query));log("saved-save");return true;}
std::optional<std::string> Registry::saved_search(std::string_view name)const{
 for(auto&[n,q]:saved_)if(n==name)return q;
 return std::nullopt;}
bool Registry::delete_saved_search(std::string_view name){
 size_t n=saved_.size();saved_.erase(std::remove_if(saved_.begin(),saved_.end(),[&](auto&s){return s.first==name;}),saved_.end());
 return saved_.size()!=n;}
std::vector<std::string> Registry::saved_search_names()const{
 std::vector<std::string>o;for(auto&[n,q]:saved_)o.push_back(n);return o;}
std::string Registry::ai_read()const{
 std::ostringstream o;o<<"adaptdepth: "<<profiles_.size()<<" profili adapter (probe hal identify + hal2 builtin/validate/frame + hal3 catalog/match/hotplug, mock enumeration), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.purpose<<"/"<<p.kind<<" matchTarget "<<p.match_target_pct
  <<"% matched "<<s.matched_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string want=in_list(purpose,{"theatre","concert","club","touring","install","broadcast","studio","custom"})?std::string(purpose):"custom";
 std::vector<std::string> want_tags=tags.empty()?std::vector<std::string>{}:split_raw(std::string(tags),',');
 const Profile* best=nullptr;double best_score=-1;
 for(auto&p:profiles_){
  if(fav_only&&!p.favorite)continue;
  std::string sig=p.id+"|"+p.purpose+"|"+p.kind;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end())continue;
  double sc=stats(p).score;
  if(p.purpose==want)sc+=25;
  for(auto&t:want_tags)if(std::find(p.tags.begin(),p.tags.end(),t)!=p.tags.end())sc+=8;
  sc-=std::abs(p.confidence_pct-clampi(energy,0,100))*0.1;
  if(sc>best_score){best_score=sc;best=&p;}}
 if(!best){if(err)*err="nessun profilo proponibile (teach/filtri)";
 return std::nullopt;}
 Proposal pr;pr.profile=*best;pr.score=best_score;pr.purpose=want;
 pr.rationale="purpose "+want+" kind "+best->kind+" matched "+std::to_string(stats(*best).matched_pct)+"%";
 // Variant: new id, tightened only (manual confirm on, export as-is).
 pr.profile.id=best->id+"-ai";int k=2;while(find(pr.profile.id))pr.profile.id=best->id+"-ai"+std::to_string(k++);
 pr.profile.name=best->name+" (AI)";
 pr.profile.manual_confirm=1;pr.profile.locked=false;
 return pr;}
std::string Registry::preview(const Proposal& p)const{
 auto s=stats(p.profile);auto m=adapt_metrics(p.profile);
 std::ostringstream o;o<<"preview "<<p.profile.id<<" "<<p.profile.purpose<<"/"<<p.profile.kind<<"/"<<p.profile.transport
  <<" matched "<<s.matched_pct<<"% ambiguous "<<m.mean_ambiguous_pct<<"% frameMsX10 "<<m.frame_ms_x10
  <<" grade "<<s.grade<<" "<<s.state<<" violations "<<m.violations<<" TX OFF intent only";
 return o.str();}
bool Registry::apply_proposal(const Proposal& p,std::string* err){
 Profile c=p.profile;c.output_enabled=0;
 if(!validate(c,err))return false;
 if(find(c.id)){if(err)*err="id proposta gia esistente";
 return false;}
 profiles_.push_back(std::move(c));log("ai-apply");return true;}
bool Registry::teach(std::string_view verdict,const Proposal& p,std::string* err){
 // Signature excludes the -ai variant suffix so reject blocks the source.
 std::string base=p.profile.id;
 auto pos=base.rfind("-ai");if(pos!=std::string::npos)base=base.substr(0,pos);
 std::string sig=base+"|"+p.profile.purpose+"|"+p.profile.kind;
 if(verdict=="reject"){
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)==teach_excluded_.end())
   teach_excluded_.push_back(sig);
  log("teach-reject");return true;}
 if(verdict=="accept"||verdict=="edit"){log("teach-"+std::string(verdict));return true;}
 if(err)*err="verdict teach non valido";
 return false;
}
std::string Registry::explain(const Proposal& p)const{
 std::ostringstream o;o<<"explain: "<<p.rationale<<" score "<<(int)std::llround(p.score)
  <<", probe hal/hal2/hal3 su mock sintetici, registry-only, stage solo intent, output mai abilitato, TX OFF";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";
 return false;}
 auto s=stats(*p);auto m=adapt_metrics(*p);
 if(p->universes==0){if(err)*err="stage rifiutato: nessun universo dichiarato";
 return false;}
 if(m.matched_pct<p->match_target_pct){if(err)*err="stage rifiutato: matched sotto match-target";
 return false;}
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto floor";
 return false;}
 if(m.compat_errors>0){if(err)*err="stage rifiutato: errori profilo hal2";
 return false;}
 if(!s.stageable){if(err)*err="stage rifiutato: profilo non ready ("+s.state+")";return false;}
 staged_=std::string(id);log("stage-intent "+staged_);return true;}
bool Registry::request_output(bool on,std::string* err)const{
 if(on){if(err)*err="output ON rifiutato: interlock demo, TX OFF (TX/RDM/laser BLOCKED)";
 return false;}
 return true;}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,std::string_view tag,bool fav,bool locked)const{
 std::vector<Profile> owned;std::vector<const Profile*> shown;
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
  o+="\",\"purpose\":\"";o+=p.purpose;o+="\",\"kind\":\"";o+=p.kind;
  o+="\",\"transport\":\"";o+=p.transport;o+="\",\"description\":\"";json_esc_into(o,p.description);
  int n=std::snprintf(buf,sizeof(buf),
   "\",\"probeDevices\":%d,\"matchTargetPct\":%d,\"ambiguousCapPct\":%d,\"ports\":%d,"
   "\"confidenceFloorPct\":%d,\"refreshHz\":%d,\"slots\":%d,\"probeBudgetMs\":%d,"
   "\"opsBudget\":%d,\"latencyCapMsX10\":%d,\"unknownCapX10\":%d,\"universes\":%d,"
   "\"confidencePct\":%d,\"unmatchedCapPct\":%d,\"breakUs\":%d,\"samplePct\":%d,"
   "\"minHeadroomPct\":%d,\"untestedCap\":%d,\"manualConfirm\":%d,\"confirmRequired\":%d,"
   "\"allowExport\":%d,\"matchedPct\":%d,\"opsGenerated\":%d,\"violations\":%d,",
   p.probe_devices,p.match_target_pct,p.ambiguous_cap_pct,p.ports,
   p.confidence_floor_pct,p.refresh_hz,p.slots,p.probe_budget_ms,
   p.ops_budget,p.latency_cap_ms_x10,p.unknown_cap_x10,p.universes,
   p.confidence_pct,p.unmatched_cap_pct,p.break_us,p.sample_pct,
   p.min_headroom_pct,p.untested_cap,p.manual_confirm,p.confirm_required,
   p.allow_export,s.matched_pct,s.ops_generated,s.violations);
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
 return o;}
} // namespace lumen::adaptdepth

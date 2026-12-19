#include "lumen/modeldepth/modeldepth.hpp"
#include "lumen/fixmodel/fixmodel.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::modeldepth {
namespace {
namespace fm = lumen::fixmodel;
std::string lower(std::string_view s){std::string o;for(char c:s)o+=(char)std::tolower((unsigned char)c);return o;}
bool has(std::string_view h,std::string_view n){return lower(h).find(lower(n))!=std::string::npos;}
std::string esc(std::string_view s){std::string o;for(char c:s){if(c=='\\')o+="\\\\";else if(c=='|')o+="\\p";else if(c=='\n')o+="\\n";else if(c==',')o+="\\c";else o+=c;}return o;}
std::string unesc(std::string_view s){std::string o;for(size_t i=0;i<s.size();i++){if(s[i]=='\\'&&i+1<s.size()){char n=s[++i];o+=(n=='p'?'|':n=='n'?'\n':n=='c'?',':'\\');}else o+=s[i];}return o;}
std::vector<std::string> split_raw(std::string_view s,char d){std::vector<std::string>o;size_t a=0;while(true){size_t p=s.find(d,a);o.emplace_back(s.substr(a,p==std::string_view::npos?p:p-a));if(p==std::string_view::npos)break;a=p+1;}return o;}
void json_esc_into(std::string& o,std::string_view s){for(char c:s){if(c=='"')o+="\\\"";else if(c=='\\')o+="\\\\";else if(c=='\n')o+="\\n";else if((unsigned char)c<0x20)o+=' ';else o+=c;}}
int clampi(int v,int lo,int hi){return std::max(lo,std::min(hi,v));}
bool in_list(std::string_view v,std::initializer_list<const char*> l){for(auto x:l)if(v==x)return true;return false;}
std::string slug(std::string_view s){std::string o;for(char c:lower(s)){if(std::isalnum((unsigned char)c))o+=c;else if(!o.empty()&&o.back()!='-')o+='-';}while(!o.empty()&&o.back()=='-')o.pop_back();if(o.size()>40)o=o.substr(0,40);return o.empty()?"model":o;}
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
 int v[]={x.families,x.valid_target_pct,x.face_loss_tolerance_pct,x.history_depth,
  x.confidence_floor_pct,x.variants,x.probe_steps,x.probe_budget_ms,
  x.decimation_budget,x.cell_mm,x.alias_steps,x.vertex_window,
  x.confidence_pct,x.invalid_cap_pct,x.reload_ms,x.sample_pct,
  x.min_headroom_pct,x.uncovered_cap,x.auto_lod,x.confirm_required,
  x.allow_decimation,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}))return bad("purpose non valido");
 if(!in_list(x.policy,{"high-lod","low-lod","decimated","manual"}))return bad("policy non valida (high-lod|low-lod|decimated|manual)");
 if(!in_list(x.scope,{"full","geometry","parts","mixed"}))return bad("scope non valido (full|geometry|parts|mixed)");
 if(x.families<1||x.families>16)return bad("families 1..16");
 if(x.valid_target_pct<30||x.valid_target_pct>95)return bad("valid-target 30..95");
 if(x.face_loss_tolerance_pct<5||x.face_loss_tolerance_pct>60)return bad("face-loss tolerance 5..60");
 if(x.history_depth<1||x.history_depth>32)return bad("history depth 1..32");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.variants<0||x.variants>8)return bad("variants 0..8");
 if(x.probe_steps<1||x.probe_steps>32)return bad("probe steps 1..32");
 if(x.probe_budget_ms<10||x.probe_budget_ms>2000)return bad("render budget 10..2000ms");
 if(x.decimation_budget<0||x.decimation_budget>256)return bad("decimation budget 0..256");
 if(x.cell_mm<0||x.cell_mm>200)return bad("cell mm 0..200");
 if(x.alias_steps<0||x.alias_steps>3)return bad("alias steps 0..3");
 if(x.vertex_window<0||x.vertex_window>512)return bad("vertex window 0..512");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.invalid_cap_pct<0||x.invalid_cap_pct>100)return bad("invalid cap pct 0..100");
 if(x.reload_ms<250||x.reload_ms>10000)return bad("reload 250..10000ms");
 if(x.sample_pct<0||x.sample_pct>100)return bad("sample 0..100");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.uncovered_cap<0||x.uncovered_cap>64)return bad("uncovered cap 0..64");
 if((x.auto_lod!=0&&x.auto_lod!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_decimation!=0&&x.allow_decimation!=1))return bad("flag model 0/1");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, virtual only)");
 return true;
}
ModelMetrics model_metrics_uncached(const Profile& x){
 ModelMetrics m;
 // Real fixmodel probe: procedural catalog families generated at
 // the declared LOD policy, validated, decimated, alias-resolved
 // and JSON round-tripped with lumen::fixmodel. No GPU/vendor
 // model/patched fixture/ShowEngine/output touched.
 auto catalog=fm::families();
 int want=clampi(x.families,1,16);
 int distinct=std::min(want,(int)catalog.size());
 int checked=clampi((int)std::lround(distinct*clampi(x.sample_pct,0,100)/100.0),0,distinct);
 if(x.sample_pct>0&&checked==0&&distinct>0)checked=1;
 int variants=clampi(x.variants,0,8);
 int probe_variants=std::min(variants,4);
 bool decimate_on=x.allow_decimation!=0&&(x.policy=="decimated"||x.scope=="mixed"||x.auto_lod!=0);
 double cell=clampi(x.cell_mm,0,200)/1000.0;
 long faces_high=0,faces_low=0,faces_dec=0; int dec_families=0;
 unsigned long long hh=1469598103934665603ULL;
 auto mix=[&](unsigned long long v){hh^=v+1000;hh*=1099511628211ULL;};
 static const char* aliases[]={"moving-head","rgbw","par64","led-bar","profile","blinder","strobe","beam"};
 for(int i=0;i<checked;i++){
  auto hi=fm::generate(catalog[i],fm::Lod::High);
  auto lo=fm::generate(catalog[i],fm::Lod::Low);
  faces_high+=(long)hi.faceCount();faces_low+=(long)lo.faceCount();
  m.vertices_max=std::max(m.vertices_max,(int)hi.vertexCount());
  if(x.scope!="geometry")m.parts_total+=(int)hi.parts.size();
  for(int a=0;a<clampi(x.alias_steps,0,3);a++)
   if(!fm::resolveFamily(aliases[(i+a)%8]).empty())m.alias_resolved++;
  // variant ladder: 1 primary LOD, 2 other LOD, 3 decimated(cell),
  // 4 decimated(cell/2); policy picks the primary.
  std::vector<fm::FixtureModel> vars;
  if(probe_variants>=1)vars.push_back(x.policy=="low-lod"?lo:hi);
  if(probe_variants>=2)vars.push_back(x.policy=="low-lod"?hi:lo);
  if(probe_variants>=3&&decimate_on&&cell>0){
   vars.push_back(fm::decimate(hi,cell));dec_families++;
   faces_dec+=(long)vars.back().faceCount();m.decimated_models++;}
  if(probe_variants>=4&&decimate_on&&cell>0){
   vars.push_back(fm::decimate(hi,cell/2));m.decimated_models++;}
  for(auto&v:vars){
   m.samples_total++;m.models_generated++;
   bool ok=fm::isValid(v)&&!v.parts.empty()&&v.faceCount()>0;
   if(x.scope=="parts"||x.scope=="full"||x.scope=="mixed"){
    for(auto&part:v.parts)if(part.name.empty()||part.role.empty()||
      part.vertices.empty()||part.faces.empty())ok=false;}
   if(ok){m.valid_models++;m.valid_samples++;}else m.invalid_models++;
   mix(fm::modelHash(v));}
  // JSON round-trip on the high model (full/mixed scope)
  if(x.scope=="full"||x.scope=="mixed"){
   fm::FixtureModel back;std::string e;
   if(fm::fromJson(fm::toJson(hi),back,e)){
    double d=std::fabs(back.dimensionsM.x-hi.dimensionsM.x)+
             std::fabs(back.dimensionsM.y-hi.dimensionsM.y)+
             std::fabs(back.dimensionsM.z-hi.dimensionsM.z);
    m.roundtrip_error_x1000=std::max(m.roundtrip_error_x1000,
      (int)std::lround(d*1000.0));
    if(back.faceCount()!=hi.faceCount())m.invalid_models++;
   }else m.invalid_models++;}
 }
 m.families_used=want;m.changed=m.models_generated;
 m.decimated_families=dec_families;m.variants_seen=probe_variants;
 m.uncovered_pct=want>0?clampi((int)std::lround(100.0*(want-checked)/want),0,100):100;
 m.valid_pct=m.samples_total>0?clampi((int)std::lround(
   100.0*m.valid_models/m.samples_total),0,100):0;
 int invalid_pct=m.samples_total>0?(int)std::lround(
   100.0*m.invalid_models/m.samples_total):100;
 m.face_retention_pct=(faces_dec>0&&faces_high>0)?(int)std::lround(
   100.0*faces_dec/faces_high):100;
 int face_loss_pct=faces_dec>0?100-m.face_retention_pct:0;
 m.lod_retention_pct=faces_high>0?(int)std::lround(
   100.0*faces_low/faces_high):0;
 mix((unsigned long long)m.valid_models);mix((unsigned long long)m.decimated_models);
 mix((unsigned long long)m.uncovered_pct);mix((unsigned long long)want);
 mix((unsigned long long)probe_variants);mix((unsigned long long)m.parts_total);
 char buf[32];std::snprintf(buf,sizeof(buf),"%016llx",hh);m.checksum=buf;
 bool window_ok=x.vertex_window==0||m.vertices_max<=x.vertex_window;
 m.model_ok=m.models_generated>0&&m.invalid_models==0&&variants>0&&
            checked>0&&window_ok;
 m.eff_valid_pct=m.valid_pct;m.eff_valid_target_pct=x.valid_target_pct;
 m.eff_variants=variants;m.eff_face_loss_tolerance_pct=x.face_loss_tolerance_pct;
 m.policy_name=x.policy;m.scope_kind=x.scope;
 // declared cost model: 0.02ms/model + 0.25ms/family (probe scale)
 double cost=m.samples_total*0.02+want*0.25;
 m.eff_headroom_pct=x.probe_budget_ms>0?clampi((int)std::lround(
   100.0*(x.probe_budget_ms-cost)/x.probe_budget_ms),-100,100):0;
 m.within_budget=m.model_ok&&m.uncovered_pct<=x.uncovered_cap&&
  m.valid_pct>=x.valid_target_pct&&cost<=x.probe_budget_ms&&
  m.decimated_models<=x.decimation_budget&&
  face_loss_pct<=x.face_loss_tolerance_pct&&invalid_pct<=x.invalid_cap_pct;
 std::vector<std::string> codes;
 if(m.decimated_models>x.decimation_budget&&x.decimation_budget>0)codes.push_back("decimation-over-budget");
 if(x.decimation_budget==0&&m.decimated_models>0)codes.push_back("decimation-budget-zero");
 if(m.uncovered_pct>x.uncovered_cap)codes.push_back("uncovered-over-cap");
 if(invalid_pct>x.invalid_cap_pct)codes.push_back("invalid-pct-over-cap");
 if(face_loss_pct>x.face_loss_tolerance_pct)codes.push_back("face-loss-over-tolerance");
 if(m.valid_pct<x.valid_target_pct)codes.push_back("valid-below-target");
 if(m.decimated_families>0&&!x.allow_decimation)codes.push_back("decimation-not-allowed");
 if(variants==0)codes.push_back("no-variant");
 if(variants==1&&x.policy=="low-lod")codes.push_back("single-variant-low-lod");
 if(variants>4)codes.push_back("variants-over-probe-cap");
 if(want>(int)catalog.size())codes.push_back("families-over-catalog");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.model_ok)codes.push_back("model-incomplete");
 if(!window_ok)codes.push_back("vertex-window-over");
 if(x.policy=="decimated"&&m.decimated_families==0)codes.push_back("decimation-not-observed");
 if(m.uncovered_pct>0)codes.push_back("uncovered-present");
 if(m.roundtrip_error_x1000>5)codes.push_back("roundtrip-error-high");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}
ModelMetrics model_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,ModelMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 ModelMetrics m=model_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=model_metrics(x);
 s.valid_pct=m.valid_pct;
 s.models_generated=m.models_generated;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&(m.decimated_families==0||x.allow_decimation==1);
 int w=0;
 if(x.history_depth>x.vertex_window&&x.vertex_window>0)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.valid_pct<x.valid_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.uncovered_pct>x.uncovered_cap)w++;
 if(x.variants<1)w++;
 if(x.decimation_budget==0)w++;
 if(x.reload_ms<=250)w++;
 if(x.vertex_window==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.probe_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.valid_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.uncovered_pct<=x.uncovered_cap&&m.within_budget&&m.valid_pct>=x.valid_target_pct&&x.variants>=1&&
   (m.decimated_families==0||x.allow_decimation==1);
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
 // LOD policy keywords; physical output is never inferred
 if(has(t,"decimazione")||has(t,"decimated")||has(t,"semplifica")||has(t,"simplify")){p.policy="decimated";p.variants=4;signals++;}
 else if(has(t,"leggero")||has(t,"low lod")||has(t,"low-lod")||has(t,"rapido")||has(t,"quick")){p.policy="low-lod";p.probe_steps=4;signals++;}
 else if(has(t,"manuale")||has(t,"manual")){p.policy="manual";p.auto_lod=0;signals++;}
 else if(has(t,"alta definizione")||has(t,"high lod")||has(t,"high-lod")||has(t,"dettaglio")||has(t,"detail")){p.policy="high-lod";signals++;}
 if(has(t,"misto")||has(t,"mixed")){p.scope="mixed";signals++;}
 else if(has(t,"completo")||has(t,"full")||has(t,"intero")){p.scope="full";signals++;}
 else if(has(t,"geometria")||has(t,"geometry")){p.scope="geometry";signals++;}
 else if(has(t,"parti")||has(t,"parts")){p.scope="parts";signals++;}
 if(has(t,"accendi")||has(t,"output fisico")||has(t,"physical output")||
    has(t,"dmx out")||has(t,"invia dmx")||has(t,"send dmx")){
  p.policy="manual";p.auto_lod=0;
  p.note="output non inferito: TX OFF, modelli solo nel monitor";signals++;}
 if(has(t,"senza decimazione")||has(t,"no decimation")||has(t,"niente decimazione")){
  p.allow_decimation=0;if(p.policy=="decimated")p.policy="high-lod";signals++;}
 if(has(t,"automatico")||has(t,"automatic")||has(t,"auto lod")){
  p.auto_lod=1;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.valid_target_pct=90;p.face_loss_tolerance_pct=35;p.cell_mm=25;signals++;}
 if(has(t,"tour")||has(t,"multi-operatore")||has(t,"multi operator")){
  p.families=8;p.history_depth=12;signals++;}
 double v=0;
 if(num_near(t,{"famiglie","families"},v)&&v>=1&&v<=16){p.families=(int)v;signals++;}
 if(num_near(t,{"varianti","variants"},v)&&v>=0&&v<=8){p.variants=(int)v;signals++;}
 if(num_near(t,{"cella","cell"},v)&&v>=0&&v<=200){p.cell_mm=(int)v;signals++;}
 if(num_near(t,{"passi","steps"},v)&&v>=1&&v<=32){p.probe_steps=(int)v;signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="model-"+slug(p.purpose+"-"+p.policy+"-"+p.scope);
 p.name=p.purpose+" "+p.policy+" "+p.scope+" model";
 p.tags={p.purpose,p.policy,p.scope};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto tour alta definizione completo, chiedimi prima","concert"));
 profiles_.back().id="model-concert-high-lod";profiles_.back().name="Concert High LOD";profiles_.back().favorite=true;
 add(generate("DJ club leggero rapido","club"));
 profiles_.back().id="model-club-low-lod";profiles_.back().name="Club Low LOD";
 add(generate("spettacolo teatrale geometria preciso accurato","theatre"));
 profiles_.back().id="model-theatre-geometry";profiles_.back().name="Theatre Geometry";profiles_.back().locked=true;
 add(generate("broadcast studio manuale misto automatico","broadcast"));
 profiles_.back().id="model-broadcast-manual";profiles_.back().name="Broadcast Manual Mixed";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert High LOD";templates_.back().locked=false;
 log("init 4 profili model generati da descrizione");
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
  else if(op=="families")c.families=clampi(c.families+num,1,16);
  else if(op=="valid-target")c.valid_target_pct=clampi(c.valid_target_pct+num,30,95);
  else if(op=="face-loss-tolerance")c.face_loss_tolerance_pct=clampi(c.face_loss_tolerance_pct+num,5,60);
  else if(op=="history-depth")c.history_depth=clampi(c.history_depth+num,1,32);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="variants")c.variants=clampi(c.variants+num,0,8);
  else if(op=="probe-steps")c.probe_steps=clampi(c.probe_steps+num,1,32);
  else if(op=="probe-budget")c.probe_budget_ms=clampi(c.probe_budget_ms+num,10,2000);
  else if(op=="decimation-budget")c.decimation_budget=clampi(c.decimation_budget+num,0,256);
  else if(op=="cell")c.cell_mm=clampi(c.cell_mm+num,0,200);
  else if(op=="alias-steps")c.alias_steps=clampi(c.alias_steps+num,0,3);
  else if(op=="vertex-window")c.vertex_window=clampi(c.vertex_window+num,0,512);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="invalid-cap-pct")c.invalid_cap_pct=clampi(c.invalid_cap_pct+num,0,100);
  else if(op=="reload")c.reload_ms=clampi(c.reload_ms+num,250,10000);
  else if(op=="sample")c.sample_pct=clampi(c.sample_pct+num,0,100);
  else if(op=="uncovered-cap")c.uncovered_cap=clampi(c.uncovered_cap+num,0,64);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="policy")c.policy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="auto-lod")c.auto_lod=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-decimation")c.allow_decimation=num?1:0;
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
 for(auto&p:o)keys.push_back(sort_idx==1?p.families:sort_idx==2?p.valid_target_pct:
  sort_idx==3?p.probe_steps:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.alias_steps:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo model");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.purpose+"/"+p.policy+"/"+p.scope]++;
  auto m=model_metrics(p);
  if(p.history_depth>p.vertex_window&&p.vertex_window>0)o.push_back(p.id+": history depth oltre vertex window");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.valid_pct<p.valid_target_pct)o.push_back(p.id+": valid sotto valid-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom render sotto il minimo");
  if(m.uncovered_pct>p.uncovered_cap)o.push_back(p.id+": scoperto oltre cap");
  if(p.variants==0)o.push_back(p.id+": nessuna variante dichiarata");
  if(p.decimation_budget==0&&m.models_generated>0)o.push_back(p.id+": decimation budget zero con decimazione nel probe");
  if(m.invalid_models>0)o.push_back(p.id+": modelli non validi nel probe");
  if(p.reload_ms<=250)o.push_back(p.id+": reload al minimo (catalogo debole)");
  if(p.vertex_window==0)o.push_back(p.id+": vertex window zero");
  if(p.description.empty())o.push_back(p.id+": descrizione modello assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.probe_budget_ms>100)o.push_back(p.id+": render budget oltre 100ms");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo purpose/policy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,purpose,policy,scope,families,valid_target,face_loss_tolerance,history_depth,confidence_floor,variants,probe_steps,probe_budget_ms,decimation_budget,cell_mm,alias_steps,vertex_window,confidence,valid,models_generated,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.policy<<","<<p.scope<<","<<p.families<<","<<p.valid_target_pct<<","<<p.face_loss_tolerance_pct<<","<<p.history_depth<<","<<p.confidence_floor_pct<<","<<p.variants<<","<<p.probe_steps<<","<<p.probe_budget_ms<<","<<p.decimation_budget<<","<<p.cell_mm<<","<<p.alias_steps<<","<<p.vertex_window<<","<<p.confidence_pct<<","<<s.valid_pct<<","<<s.models_generated<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Fixture 3D model library (S17.02, original low-poly, TX OFF)\n\n| id | name | purpose | policy | valid | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.policy<<" | "<<s.valid_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili model: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.policy<<"/"<<p.scope<<" ] families "<<p.families<<" validTarget "<<p.valid_target_pct<<"% probeSteps "<<p.probe_steps<<" valid "<<s.valid_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.policy<<"|"<<p.scope
  <<"|"<<p.families<<"|"<<p.valid_target_pct<<"|"<<p.face_loss_tolerance_pct<<"|"<<p.history_depth<<"|"<<p.confidence_floor_pct
  <<"|"<<p.variants<<"|"<<p.probe_steps<<"|"<<p.probe_budget_ms<<"|"<<p.decimation_budget<<"|"<<p.cell_mm
  <<"|"<<p.alias_steps<<"|"<<p.vertex_window<<"|"<<p.confidence_pct<<"|"<<p.invalid_cap_pct<<"|"<<p.reload_ms
  <<"|"<<p.sample_pct<<"|"<<p.min_headroom_pct<<"|"<<p.uncovered_cap<<"|"<<p.auto_lod
  <<"|"<<p.confirm_required<<"|"<<p.allow_decimation<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0);return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.policy=t[4];p.scope=t[5];
  p.families=std::stoi(t[6]);p.valid_target_pct=std::stoi(t[7]);p.face_loss_tolerance_pct=std::stoi(t[8]);
  p.history_depth=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.variants=std::stoi(t[11]);
  if(v1){p.probe_steps=8;p.probe_budget_ms=16;p.decimation_budget=128;p.cell_mm=50;
   p.alias_steps=1;p.vertex_window=512;p.confidence_pct=80;p.invalid_cap_pct=10;p.reload_ms=2000;
   p.sample_pct=100;p.min_headroom_pct=10;p.uncovered_cap=16;p.auto_lod=1;
   p.confirm_required=1;p.allow_decimation=1;p.output_enabled=0;}
  else{p.probe_steps=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);
   p.decimation_budget=std::stoi(t[14]);p.cell_mm=std::stoi(t[15]);
   p.alias_steps=std::stoi(t[16]);p.vertex_window=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.invalid_cap_pct=std::stoi(t[19]);
   p.reload_ms=std::stoi(t[20]);p.sample_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.uncovered_cap=std::stoi(t[23]);
   p.auto_lod=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_decimation=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-MODELDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\nsimOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-MODELDEPTH-2"&&lines[0]!="LUMEN-MODELDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-MODELDEPTH-1";
 if(!v1){bool tx=false,intent=false;
  for(auto&l:lines){if(l=="txOff=1")tx=true;if(l=="txOff=0"){if(err)*err="txOff=false rifiutato";return false;}
   if(l=="intentOnly=1")intent=true;}
  if(!tx||!intent){if(err)*err="safety header mancante";return false;}}
 std::vector<Profile> np,nt;std::vector<std::pair<std::string,std::string>> ns;std::vector<std::string> nx;
 for(size_t i=1;i<lines.size();i++){auto&l=lines[i];if(l.empty()||l=="END"||l.rfind("txOff=",0)==0||l.rfind("intentOnly=",0)==0||l.rfind("modelOnly=",0)==0||l.rfind("simOnly=",0)==0)continue;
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
 std::ostringstream o;o<<"modeldepth: "<<profiles_.size()<<" profili model (probe fixmodel, nessun modello vendor/GPU), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.purpose<<"/"<<p.policy<<" validTarget "<<p.valid_target_pct
  <<"% variants "<<p.variants<<" valid "<<s.valid_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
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
  g.valid_target_pct=clampi(g.valid_target_pct+10,30,95);
  g.id="model-"+slug(g.purpose+"-"+g.policy+"-tight");base=g.id;}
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
 auto s=stats(p.profile);auto m=model_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima model "<<p.profile.name<<" ["<<p.profile.purpose<<"/"<<p.profile.policy<<"/"<<p.profile.scope
  <<"] probeSteps "<<p.profile.probe_steps<<" families "<<p.profile.families
  <<" valid "<<m.valid_pct<<"% modelsGenerated "<<m.models_generated
  <<" validModels "<<m.valid_models<<" uncovered_pct "<<m.uncovered_pct
  <<" familiesUsed "<<m.families_used<<" headroom "<<m.eff_headroom_pct
  <<"% alias_resolved "<<m.alias_resolved<<" policy "<<m.policy_name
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
  "; probe fixmodel etichettato, auto LOD, confirm richiesto, output OFF; apply scrive solo nel registry, modelli nel monitor (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=model_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.uncovered_pct>p->uncovered_cap){if(err)*err="stage rifiutato: scoperto oltre cap";return false;}
 if(m.decimated_families>0&&!p->allow_decimation){if(err)*err="stage rifiutato: decimazione non consentita";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/model/valid-target";return false;}
 if(m.valid_pct<p->valid_target_pct){if(err)*err="stage rifiutato: valid sotto valid-target";return false;}
 if(p->variants<1){if(err)*err="stage rifiutato: nessuna variante dichiarata";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:model:"+p->id+":scope"+p->scope+":txOff";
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
   "\",\"families\":%d,\"validTargetPct\":%d,\"faceLossTolerancePct\":%d,\"historyDepth\":%d,"
   "\"confidenceFloorPct\":%d,\"variants\":%d,\"probeSteps\":%d,\"probeBudgetMs\":%d,"
   "\"decimationBudget\":%d,\"cellMm\":%d,\"aliasSteps\":%d,\"vertexWindow\":%d,"
   "\"confidencePct\":%d,\"invalidCapPct\":%d,\"reloadMs\":%d,\"samplePct\":%d,"
   "\"minHeadroomPct\":%d,\"uncoveredCap\":%d,\"autoLod\":%d,\"confirmRequired\":%d,"
   "\"allowDecimation\":%d,\"validPct\":%d,\"modelsGenerated\":%d,\"violations\":%d,",
   p.families,p.valid_target_pct,p.face_loss_tolerance_pct,p.history_depth,
   p.confidence_floor_pct,p.variants,p.probe_steps,p.probe_budget_ms,
   p.decimation_budget,p.cell_mm,p.alias_steps,p.vertex_window,
   p.confidence_pct,p.invalid_cap_pct,p.reload_ms,p.sample_pct,
   p.min_headroom_pct,p.uncovered_cap,p.auto_lod,p.confirm_required,
   p.allow_decimation,s.valid_pct,s.models_generated,s.violations);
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
} // namespace lumen::modeldepth

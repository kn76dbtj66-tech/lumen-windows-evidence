#include "lumen/griddepth/griddepth.hpp"
#include "lumen/patch2/spreadsheet.hpp"
#include "lumen/patch2/conflicts.hpp"
#include <cstring>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::griddepth {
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
 int v[]={x.universe_count,x.fill_target_pct,x.gap_slots,x.spare_rows,
  x.confidence_floor_pct,x.column_count,x.probe_fixtures,x.probe_budget_ms,
  x.error_budget,x.span_slots,x.fill_passes,x.row_cache,
  x.confidence_pct,x.free_cap_pct,x.lock_timeout_s,x.fill_pct,
  x.min_headroom_pct,x.slot_cap,x.strict_quality,x.confirm_required,
  x.allow_wrap,x.reserve_slots,x.autosave_s,x.fixture_cap,x.wrap_required,
  x.fill_tier,x.output_enabled};
 for(int n:v){h^=(unsigned int)n;h*=1099511628211ULL;}
 return h;}
} // namespace
const int kSpans[]={640,854,1280,1600,1920,2560,3840};  // address span set
bool span_ok(int r){for(int v:kSpans)if(v==r)return true;return false;}
int snap_span(double v){int best=kSpans[0];
 for(int r:kSpans)if(std::abs(r-v)<std::abs(best-v))best=r;return best;}
bool validate(const Profile& x,std::string* err){
 auto bad=[&](const char* m){if(err)*err=m;return false;};
 if(x.id.empty()||x.name.empty())return bad("id/nome vuoti");
 if(x.id.find_first_of(" |,\n")!=std::string::npos)return bad("id non valido");
 if(!in_list(x.purpose,{"concert","theatre","club","broadcast","corporate","worship","festival","custom"}))return bad("purpose non valido");
 if(!in_list(x.policy,{"sequential","aligned","bestfit","balanced","strict"}))return bad("policy non valida (sequential|aligned|bestfit|balanced|strict)");
 if(!in_list(x.scope,{"universe","group","rig","sheet"}))return bad("scope non valido (universe|group|rig|sheet)");
 if(x.universe_count<1||x.universe_count>8)return bad("universe-count 1..8");
 if(x.fill_target_pct<5||x.fill_target_pct>95)return bad("fill-target 5..95");
 if(x.gap_slots<0||x.gap_slots>20)return bad("gap-slots 0..20");
 if(x.spare_rows<1||x.spare_rows>32)return bad("spare-rows 1..32");
 if(x.confidence_floor_pct<0||x.confidence_floor_pct>100)return bad("confidence floor 0..100");
 if(x.column_count<0||x.column_count>8)return bad("column-count 0..8");
 if(x.probe_fixtures<1||x.probe_fixtures>32)return bad("probe-fixtures 1..32");
 if(x.probe_budget_ms<10||x.probe_budget_ms>2000)return bad("probe budget 10..2000ms");
 if(x.error_budget<0||x.error_budget>64)return bad("error budget 0..64");
 if(!span_ok(x.span_slots))return bad("span-slots non standard (640..3840)");
 if(x.fill_passes<0||x.fill_passes>3)return bad("fill-passes 0..3");
 if(x.row_cache<0||x.row_cache>128)return bad("row cache 0..128");
 if(x.confidence_pct<0||x.confidence_pct>100)return bad("confidenza 0..100");
 if(x.free_cap_pct<0||x.free_cap_pct>100)return bad("free cap pct 0..100");
 if(x.lock_timeout_s<0||x.lock_timeout_s>120)return bad("lock timeout 0..120");
 if(x.fill_pct<5||x.fill_pct>150)return bad("fill-pct pct 5..150");
 if(x.min_headroom_pct<0||x.min_headroom_pct>100)return bad("min headroom 0..100");
 if(x.slot_cap<0||x.slot_cap>8192)return bad("slot-cap 0..8192");
 if((x.strict_quality!=0&&x.strict_quality!=1)||(x.confirm_required!=0&&x.confirm_required!=1)||
    (x.allow_wrap!=0&&x.allow_wrap!=1))return bad("flag grid 0/1");
 if(x.reserve_slots<240||x.reserve_slots>2160||x.reserve_slots%2)return bad("reserve-slots 240..2160 pari");
 if(x.autosave_s<1||x.autosave_s>120)return bad("autosave 1..120");
 if(x.fixture_cap<0||x.fixture_cap>400)return bad("fixture-cap 0..400");
 if(x.wrap_required!=0&&x.wrap_required!=1)return bad("wrap-required 0/1");
 if(x.fill_tier<0||x.fill_tier>3)return bad("fill-tier 0..3");
 if(x.output_enabled!=0)return bad("output deve restare OFF (TX OFF, registry in memoria, nessun patch applicato)");
 return true;
}
GridMetrics grid_metrics_uncached(const Profile& x){
 GridMetrics m;
 // Real lumen::patch2 probe, bounded and in-memory: synthetic
 // fixtures (labelled synthetic; NO show patch read/applied, no
 // output) patched into a fresh core::PatchManager, then the real
 // PatchSpreadsheet measures rows/occupancy/conflicts, a refused
 // validateCell overlap, fillAddresses/fillNames and an exact CSV
 // export/import round-trip into a second manager. Aligned policy
 // aligns starts to 16 slots; other policies fill sequentially
 // (declared policy label, spreadsheet fill is the measured path).
 namespace p2=lumen::patch2; namespace core=lumen::core;
 auto make_manager=[]{
  core::PatchManager mgr;
  mgr.addProfile(core::makeDimmerProfile());
  mgr.addProfile(core::makeRgbwProfile());
  mgr.addProfile(core::makeMovingHeadProfile());
  return mgr;};
 int fixtures=std::max(1,x.probe_fixtures);
 struct Kind{const char* profile;const char* mode;int footprint;};
 Kind kind=(x.scope=="group")?Kind{"generic-rgbw","5ch",5}
   :(x.scope=="rig")?Kind{"generic-dimmer","1ch",1}
   :Kind{"generic-spot","standard",11};
 core::PatchManager mgr=make_manager();
 int universe=1,address=1,fixtures_ok=0,placed=0;
 std::vector<int> ids; std::set<int> universes;
 for(int i=0;i<fixtures;i++){
  if(x.policy=="aligned")address=((address-1+15)/16)*16+1;
  if(address+kind.footprint-1>512){
   if((x.allow_wrap||x.wrap_required)&&universe<x.universe_count){
    universe++;address=1;
    if(x.policy=="aligned")address=1;
   }else break;
  }
  std::string name="Grid "+x.policy+" "+std::to_string(i+1);
  auto r=mgr.patch({i+1,name,kind.profile,kind.mode,universe,address});
  if(!r.ok)break;
  ids.push_back(i+1);universes.insert(universe);
  fixtures_ok++;placed+=kind.footprint;
  address+=kind.footprint+x.gap_slots;
 }
 int total=fixtures*kind.footprint;
 p2::PatchSpreadsheet sheet(mgr);
 auto conflicts=sheet.conflicts();
 int occupied=0;
 for(int u:universes){auto occ=sheet.occupancy(u);
  for(int v:occ)if(v!=0)occupied++;}
 bool validate_refused=true;
 if(ids.size()>=2){
  auto row=sheet.row(ids[0]);
  if(row&&!row->breaks.empty())
   validate_refused=!sheet.validateCell({ids[1],1,p2::SheetColumn::Address,
     std::to_string(row->breaks[0].address)}).empty();
 }
 bool fill_ok=true;
 if(!ids.empty()){
  fill_ok=sheet.fillAddresses(ids,1,1,x.gap_slots,
    x.allow_wrap||x.wrap_required).ok;
  if(fill_ok)fill_ok=sheet.fillNames(ids,"Grid {n}").ok;
 }
 std::string csv=sheet.exportCsv();
 core::PatchManager mgr2=make_manager();
 p2::PatchSpreadsheet sheet2(mgr2);
 bool csv_ok=sheet2.importCsv(csv).ok&&sheet2.exportCsv()==csv&&
   sheet2.rows().size()==sheet.rows().size();
 bool attr_ok=true;
 if(!ids.empty()&&x.scope!="rig"&&x.scope!="group")
  attr_ok=sheet.attributeAddress(ids[0],"DIMMER").has_value();
 unsigned long long h=1469598103934665603ULL;
 for(unsigned char c:csv+x.policy+x.scope){h^=c;h*=1099511628211ULL;}
 char hexbuf[17];std::snprintf(hexbuf,sizeof(hexbuf),"%016llx",h);
 m.checksum=hexbuf;
 m.slots_total=total;m.slots_placed=placed;
 m.slots_unplaced=total-placed;m.slots_conflict=m.slots_unplaced;
 m.fixtures_ok=fixtures_ok;m.fixtures_probed=fixtures;
 m.fixtures_failed=fixtures-fixtures_ok;
 m.repair_passes=(x.fill_passes>0&&x.universe_count>1)
  ?(x.universe_count-1)*fixtures:0;
 m.probes=fixtures+4;
 m.probes_ok=(conflicts.clean()&&csv_ok&&validate_refused&&attr_ok)
  ?m.probes:fixtures_ok;
 m.mean_footprint_x100=fixtures?(int)std::lround(100.0*total/fixtures):0;
 m.universes_used=(int)universes.size();
 m.columns_seen=std::min(x.column_count,5);
 m.missing_columns=x.column_count>5?x.column_count-5:0;
 m.column_hits=(x.universe_count>1)?m.columns_seen:0;
 m.eff_fill_target_pct=x.fill_target_pct;
 m.eff_column_count=x.column_count;
 m.eff_gap_slots=x.gap_slots;
 m.policy_name=x.policy+":patch2-spreadsheet";
 m.scope_kind=x.scope;
 bool cache_ok=x.row_cache==0||fixtures*x.universe_count<=x.row_cache*4;
 bool wrap_risk=(x.policy=="bestfit"&&!x.allow_wrap);
 m.gap_events=x.gap_slots*fixtures;
 int coverage=total?clampi((int)std::lround(100.0*placed/total),0,100):0;
 coverage-=m.missing_columns*5;
 if(x.column_count==0)coverage-=30;
 if(x.wrap_required&&x.scope=="rig")coverage-=10;
 if(!csv_ok)coverage-=20;
 if(!fill_ok)coverage-=10;
 m.coverage_pct=clampi(coverage,0,100);
 m.eff_coverage_pct=m.coverage_pct;
 m.grid_ok=cache_ok&&fixtures_ok>0&&conflicts.clean()&&csv_ok&&
  validate_refused&&occupied==placed;
 double cost=fixtures*0.08+occupied/512.0;  // declared probe cost ms
 m.eff_headroom_pct=x.probe_budget_ms>0
  ?clampi((int)std::lround(100.0*(x.probe_budget_ms-cost)/x.probe_budget_ms),-100,100):0;
 m.within_budget=m.grid_ok&&x.column_count>0&&
  m.slots_unplaced<=x.slot_cap&&
  m.coverage_pct>=x.fill_target_pct&&cost<=x.probe_budget_ms&&
  (!wrap_risk||x.allow_wrap)&&
  (!x.strict_quality||m.coverage_pct>=std::min(98,x.fill_target_pct+5));
 std::vector<std::string> codes;
 if(m.fixtures_failed>x.error_budget&&x.error_budget>0)codes.push_back("fixtures-failed-over-budget");
 if(x.error_budget==0&&m.fixtures_failed>0)codes.push_back("error-budget-zero");
 if(m.slots_unplaced>x.slot_cap)codes.push_back("unplaced-slots-over-cap");
 if(total>0&&100*m.slots_unplaced/total>x.free_cap_pct)codes.push_back("unplaced-pct-over-cap");
 if(m.coverage_pct<x.fill_target_pct)codes.push_back("coverage-below-target");
 if(wrap_risk)codes.push_back("wrap-risk-not-allowed");
 if(x.column_count==0)codes.push_back("no-column");
 if(m.eff_headroom_pct<x.min_headroom_pct)codes.push_back("headroom-below-min");
 if(!m.grid_ok)codes.push_back("grid-incomplete");
 if(!cache_ok)codes.push_back("row-cache-over");
 if(x.universe_count>1&&x.fill_passes==0)codes.push_back("universes-without-fill");
 if(x.strict_quality&&m.coverage_pct<std::min(98,x.fill_target_pct+5))
  codes.push_back("strict-fill-missing");
 if(m.fixtures_failed>0)codes.push_back("fixtures-failed");
 if(x.wrap_required&&x.scope=="rig")codes.push_back("wrap-required-rig-scope");
 if(m.missing_columns>0)codes.push_back("columns-over-grid");
 if(!csv_ok)codes.push_back("csv-roundtrip-failed");
 if(!fill_ok)codes.push_back("fill-failed");
 m.violation_count=(int)codes.size();
 for(size_t i=0;i<codes.size();i++){if(i)m.violations+=",";m.violations+=codes[i];}
 return m;
}

GridMetrics grid_metrics(const Profile& x){
 // Pure deterministic function of the profile: memoize (diagnostics/
 // state/report recompute metrics for every row on each call).
 static std::unordered_map<unsigned long long,GridMetrics> cache;
 unsigned long long k=profile_hash(x);
 auto it=cache.find(k);
 if(it!=cache.end())return it->second;
 GridMetrics m=grid_metrics_uncached(x);
 if(cache.size()>20000)cache.clear();
 cache.emplace(k,m);
 return m;
}
Stats stats_uncached(const Profile& x){
 Stats s;s.valid=validate(x);
 auto m=grid_metrics(x);
 s.coverage_pct=m.coverage_pct;
 s.fixtures_ok=m.fixtures_ok;
 s.violations=m.violation_count;
 s.headroom_pct=m.eff_headroom_pct;
 s.safety_ok=s.valid&&x.output_enabled==0&&m.violations.find("wrap-risk") == std::string::npos;
 int w=0;
 if(x.spare_rows>x.row_cache&&x.row_cache>0)w++;
 if(x.confidence_pct<x.confidence_floor_pct)w++;
 if(m.coverage_pct<x.fill_target_pct)w++;
 if(m.eff_headroom_pct<x.min_headroom_pct)w++;
 if(m.slots_unplaced>x.slot_cap)w++;
 if(x.column_count==0)w++;
 if(x.error_budget==0)w++;
 if(x.lock_timeout_s==0&&x.fill_passes>0)w++;
 if(x.row_cache==0)w++;
 if(x.description.empty())w++;
 if(!x.confirm_required)w++;
 if(x.probe_budget_ms>100)w++;
 s.warnings=w;
 s.score=clampi((m.coverage_pct*4+x.confidence_pct*2+(100-w*12)*2+
   (m.within_budget?100:0)+(s.safety_ok?100:0))/10,0,100);
 s.grade=s.score>=85?"A":s.score>=70?"B":s.score>=55?"C":s.score>=40?"D":"F";
 s.stageable=s.valid&&x.confidence_pct>=x.confidence_floor_pct&&
   m.slots_unplaced<=x.slot_cap&&m.within_budget&&m.coverage_pct>=x.fill_target_pct&&x.column_count>0&&
   m.violations.find("wrap-risk") == std::string::npos;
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
 // fill policy keywords; output/start is never inferred
 if(has(t,"bestfit")||has(t,"best-fit")||has(t,"compatto")){p.policy="bestfit";p.allow_wrap=1;signals++;}
 else if(has(t,"aligned")||has(t,"allineato")||has(t,"allineamento")){p.policy="aligned";p.wrap_required=1;signals++;}
 else if(has(t,"strict")||has(t,"rigoroso")){p.policy="strict";signals++;}
 else if(has(t,"balanced")||has(t,"bilanciato")||has(t,"auto")){p.policy="balanced";p.allow_wrap=1;signals++;}
 else if(has(t,"sequential")||has(t,"sequenziale")||has(t,"griglia")||has(t,"patch")){p.policy="sequential";signals++;}
 if(has(t,"foglio")||has(t,"sheet")||has(t,"spreadsheet")){p.scope="sheet";signals++;}
 else if(has(t,"rig")){p.scope="rig";signals++;}
 else if(has(t,"gruppo")||has(t,"group")){p.scope="group";signals++;}
 else if(has(t,"universo")||has(t,"universe")){p.scope="universe";signals++;}
 if(has(t,"accendi")||has(t,"turn on")||has(t,"avvia output")||has(t,"start output")||
    has(t,"physical output")||has(t,"invia dmx")||has(t,"send dmx")||has(t,"trasmetti ora")){
  p.note="output non inferito: TX OFF, solo registry griglia in memoria";signals++;}
 if(has(t,"senza wrap")||has(t,"no wrap")){
  p.allow_wrap=0;signals++;}
 if(has(t,"wrap ok")||has(t,"consenti wrap")){p.allow_wrap=1;signals++;}
 if(has(t,"qualita rigorosa")||has(t,"strict quality")||has(t,"molto affidabile")){
  p.strict_quality=1;signals++;}
 if(has(t,"chiedimi")||has(t,"ask me")||has(t,"conferma")||has(t,"confirm")){
  p.confirm_required=1;signals++;}
 if(has(t,"leggero")||has(t,"lightweight")||has(t,"rapido")||has(t,"quick")){
  p.universe_count=1;p.probe_fixtures=3;p.span_slots=640;p.reserve_slots=480;p.fixture_cap=120;signals++;}
 if(has(t,"preciso")||has(t,"precise")||has(t,"accurato")||has(t,"accurate")){
  p.strict_quality=1;p.gap_slots=2;signals++;}
 if(has(t,"tour")||has(t,"arena")||has(t,"stadio")){
  p.universe_count=3;p.spare_rows=12;signals++;}
 if(has(t,"fill pieno")||has(t,"full fill")){p.fill_pct=130;p.gap_slots=16;signals++;}
 if(has(t,"delicato")||has(t,"calmo")){p.fill_pct=70;p.gap_slots=5;signals++;}
 if(has(t,"bassa latenza")||has(t,"low latency")){p.spare_rows=2;signals++;}
 if(has(t,"aligned")||has(t,"allineato")){p.fill_tier=1;signals++;}
 else if(has(t,"bestfit")||has(t,"best-fit")){p.fill_tier=2;signals++;}
 else if(has(t,"strict")){p.fill_tier=3;signals++;}
 else if(has(t,"balanced")||has(t,"bilanciato")){p.fill_tier=0;signals++;}
 if(p.policy=="bestfit")p.fill_target_pct=70;
 else if(p.policy=="balanced")p.fill_target_pct=80;
 else if(p.policy=="sequential")p.fill_target_pct=85;
 else if(p.policy=="aligned")p.fill_target_pct=90;
 else if(p.policy=="strict")p.fill_target_pct=95;
 if(has(t,"10 mb")||has(t,"grande")||has(t,"large")){p.span_slots=3840;p.reserve_slots=2160;signals++;}
 else if(has(t,"medio")||has(t,"medium")){p.span_slots=1920;p.reserve_slots=1080;signals++;}
 else if(has(t,"piccolo")||has(t,"small")){p.span_slots=640;p.reserve_slots=480;signals++;}
 double v=0;
 if(num_near(t,{"universi","universes","gruppi"},v)&&v>=1&&v<=8){p.universe_count=(int)v;signals++;}
 if(num_near(t,{"colonne","columns","column"},v)&&v>=0&&v<=8){p.column_count=(int)v;signals++;}
 if(num_near(t,{"autosave"},v)&&v>=1&&v<=120){p.autosave_s=(int)v;signals++;}
 if(num_near(t,{"fixture cap","cap fixture"},v)&&v>=0&&v<=400){p.fixture_cap=(int)v;signals++;}
 if(num_near(t,{"righe","rows","fixture probe"},v)&&v>=1&&v<=32){p.probe_fixtures=(int)v;signals++;}
 if(num_near(t,{"gap"},v)&&v>=0&&v<=20){p.gap_slots=(int)v;signals++;}
 if(num_near(t,{"span"},v)&&v>=640&&v<=3840){p.span_slots=snap_span(v);signals++;}
 p.confidence_pct=clampi(45+signals*8,5,97);
 if(num_near(t,{"confidenza","confidence"},v))p.confidence_pct=clampi((int)std::lround(v),0,100);
 p.id="grid-"+slug(p.purpose+"-"+p.policy+"-"+p.scope);
 p.name=p.purpose+" "+p.policy+" "+p.scope+" grid";
 p.tags={p.purpose,p.policy,p.scope};
 return p;
}
Registry::Registry(){
 auto add=[&](Profile p){profiles_.push_back(std::move(p));};
 add(generate("concerto tour sequential universo, chiedimi prima","concert"));
 profiles_.back().id="grid-concert-sequential";profiles_.back().name="Concert Sequential Universe";profiles_.back().favorite=true;
 add(generate("DJ club bestfit gruppo rapido","club"));
 profiles_.back().id="grid-club-bestfit";profiles_.back().name="Club Bestfit Group";
 add(generate("spettacolo teatrale strict foglio preciso","theatre"));
 profiles_.back().id="grid-theatre-strict";profiles_.back().name="Theatre Strict Sheet";profiles_.back().locked=true;
 add(generate("broadcast studio balanced rig qualita rigorosa","broadcast"));
 profiles_.back().id="grid-broadcast-balanced";profiles_.back().name="Broadcast Balanced Rig";
 templates_.push_back(profiles_[0]);templates_.back().id="tpl-concert";templates_.back().name="Template Concert Sequential";templates_.back().locked=false;
 log("init 4 profili griglia generati da descrizione");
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
  else if(op=="universe-count")c.universe_count=clampi(c.universe_count+num,1,8);
  else if(op=="fill-target")c.fill_target_pct=clampi(c.fill_target_pct+num,5,95);
  else if(op=="gap-slots")c.gap_slots=clampi(c.gap_slots+num,0,20);
  else if(op=="spare-rows")c.spare_rows=clampi(c.spare_rows+num,1,32);
  else if(op=="confidence-floor")c.confidence_floor_pct=clampi(c.confidence_floor_pct+num,0,100);
  else if(op=="column-count")c.column_count=clampi(c.column_count+num,0,8);
  else if(op=="probe-fixtures")c.probe_fixtures=clampi(c.probe_fixtures+num,1,32);
  else if(op=="probe-budget")c.probe_budget_ms=clampi(c.probe_budget_ms+num,10,2000);
  else if(op=="error-budget")c.error_budget=clampi(c.error_budget+num,0,64);
  else if(op=="span-slots"){int idx=0;for(int i=0;i<7;i++)if(kSpans[i]==c.span_slots)idx=i;c.span_slots=kSpans[clampi(idx+num,0,6)];}
  else if(op=="fill-passes")c.fill_passes=clampi(c.fill_passes+num,0,3);
  else if(op=="row-cache")c.row_cache=clampi(c.row_cache+num,0,128);
  else if(op=="confidence")c.confidence_pct=clampi(c.confidence_pct+num,0,100);
  else if(op=="free-cap-pct")c.free_cap_pct=clampi(c.free_cap_pct+num,0,100);
  else if(op=="lock-timeout")c.lock_timeout_s=clampi(c.lock_timeout_s+num,0,120);
  else if(op=="fill-pct")c.fill_pct=clampi(c.fill_pct+num,5,150);
  else if(op=="slot-cap")c.slot_cap=clampi(c.slot_cap+num,0,8192);
  else if(op=="min-headroom")c.min_headroom_pct=clampi(c.min_headroom_pct+num,0,100);
  else if(op=="purpose")c.purpose=std::string(arg);
  else if(op=="policy")c.policy=std::string(arg);
  else if(op=="scope")c.scope=std::string(arg);
  else if(op=="strict-quality")c.strict_quality=num?1:0;
  else if(op=="confirm-required")c.confirm_required=num?1:0;
  else if(op=="allow-wrap")c.allow_wrap=num?1:0;
  else if(op=="reserve-slots")c.reserve_slots=clampi(c.reserve_slots+num*2,240,2160);
  else if(op=="autosave")c.autosave_s=clampi(c.autosave_s+num,1,120);
  else if(op=="fixture-cap")c.fixture_cap=clampi(c.fixture_cap+num,0,400);
  else if(op=="wrap-required")c.wrap_required=num?1:0;
  else if(op=="fill-tier")c.fill_tier=clampi(c.fill_tier+num,0,3);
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
 for(auto&p:o)keys.push_back(sort_idx==1?p.universe_count:sort_idx==2?p.fill_target_pct:
  sort_idx==3?p.probe_fixtures:sort_idx==4?p.confidence_pct:
  sort_idx==5?p.fill_passes:sort_idx==6?stats(p).score:0);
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
 if(profiles_.empty())o.push_back("registry vuoto: nessun profilo griglia");
 std::map<std::string,int> names,combos;
 for(auto&p:profiles_){names[lower(p.name)]++;combos[p.purpose+"/"+p.policy+"/"+p.scope]++;
  auto m=grid_metrics(p);
  if(p.spare_rows>p.row_cache&&p.row_cache>0)o.push_back(p.id+": spare-rows oltre row cache");
  if(p.confidence_pct<p.confidence_floor_pct)o.push_back(p.id+": confidenza sotto il floor");
  if(m.coverage_pct<p.fill_target_pct)o.push_back(p.id+": coverage sotto fill-target (stage rifiutato)");
  if(m.eff_headroom_pct<p.min_headroom_pct)o.push_back(p.id+": headroom CPU sotto il minimo");
  if(m.slots_unplaced>p.slot_cap)o.push_back(p.id+": slot non piazzati oltre cap");
  if(p.column_count==0)o.push_back(p.id+": nessuna colonna dichiarata");
  if(p.error_budget==0&&m.slots_conflict>0)o.push_back(p.id+": error-budget zero con fixture fallite nel probe");
  if(m.missing_columns>0)o.push_back(p.id+": colonne oltre le 5 della griglia nel probe");
  if(m.columns_seen<p.column_count)o.push_back(p.id+": colonne dichiarate oltre le 5, non tutte esercitate nel probe");
  if(p.fill_pct<40)o.push_back(p.id+": fill basso, coverage a rischio");
  if(p.lock_timeout_s==0&&p.fill_passes>0)o.push_back(p.id+": lock-timeout zero con fill passes");
  if(p.row_cache==0)o.push_back(p.id+": row cache zero");
  if(p.description.empty())o.push_back(p.id+": descrizione griglia assente");
  if(!p.confirm_required)o.push_back(p.id+": confirm non richiesto");
  if(p.probe_budget_ms>100)o.push_back(p.id+": probe budget oltre 100ms");
  if(m.probes_ok==0)o.push_back(p.id+": probe patch2 rifiutato (spreadsheet/csv/cache)");
  if(p.wrap_required&&p.scope=="rig")o.push_back(p.id+": wrap richiesto con scope rig");
  if(p.autosave_s>60)o.push_back(p.id+": autosave oltre 60s, recupero piu lento");
  if(p.tags.empty())o.push_back(p.id+": senza tag");}
 for(auto&[n,c]:names)if(c>1)o.push_back("nome duplicato: "+n);
 for(auto&[n,c]:combos)if(c>1)o.push_back("combo purpose/policy/scope duplicata: "+n);
 return o;
}
std::string Registry::report(int fmt)const{
 std::ostringstream o;
 if(fmt==1){o<<"id,name,purpose,policy,scope,universe_count,fill_target,gap_slots,spare_rows,confidence_floor,column_count,probe_fixtures,probe_budget_ms,error_budget,span_slots,fill_passes,row_cache,confidence,coverage,fixtures_ok,violations,grade,state\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<",\""<<p.name<<"\","<<p.purpose<<","<<p.policy<<","<<p.scope<<","<<p.universe_count<<","<<p.fill_target_pct<<","<<p.gap_slots<<","<<p.spare_rows<<","<<p.confidence_floor_pct<<","<<p.column_count<<","<<p.probe_fixtures<<","<<p.probe_budget_ms<<","<<p.error_budget<<","<<p.span_slots<<","<<p.fill_passes<<","<<p.row_cache<<","<<p.confidence_pct<<","<<s.coverage_pct<<","<<s.fixtures_ok<<","<<s.violations<<","<<s.grade<<","<<s.state<<"\n";}}
 else if(fmt==2){o<<"# Patch grid (S07.01, TX OFF, patch2 spreadsheet probe, synthetic patch only)\n\n| id | name | purpose | policy | coverage | grade | state |\n|---|---|---|---|---|---|---|\n";
  for(auto&p:profiles_){auto s=stats(p);o<<"| "<<p.id<<" | "<<p.name<<" | "<<p.purpose<<" | "<<p.policy<<" | "<<s.coverage_pct<<"% | "<<s.grade<<" | "<<s.state<<" |\n";}}
 else{o<<"Profili griglia: "<<profiles_.size()<<" profili, TX OFF\n";
  for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.name<<" ["<<p.purpose<<"/"<<p.policy<<"/"<<p.scope<<" ] universeCount "<<p.universe_count<<" fillTarget "<<p.fill_target_pct<<"% probeFixtures "<<p.probe_fixtures<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}}
 return o.str();
}
namespace {
std::string profile_line(const Profile&p){
 std::ostringstream o;o<<"P|"<<esc(p.id)<<"|"<<esc(p.name)<<"|"<<p.purpose<<"|"<<p.policy<<"|"<<p.scope
  <<"|"<<p.universe_count<<"|"<<p.fill_target_pct<<"|"<<p.gap_slots<<"|"<<p.spare_rows<<"|"<<p.confidence_floor_pct
  <<"|"<<p.column_count<<"|"<<p.probe_fixtures<<"|"<<p.probe_budget_ms<<"|"<<p.error_budget<<"|"<<p.span_slots
  <<"|"<<p.fill_passes<<"|"<<p.row_cache<<"|"<<p.confidence_pct<<"|"<<p.free_cap_pct<<"|"<<p.lock_timeout_s
  <<"|"<<p.fill_pct<<"|"<<p.min_headroom_pct<<"|"<<p.slot_cap<<"|"<<p.strict_quality
  <<"|"<<p.confirm_required<<"|"<<p.allow_wrap<<"|"<<p.output_enabled<<"|"<<esc(p.description)<<"|";
 for(size_t i=0;i<p.tags.size();i++){if(i)o<<",";o<<esc(p.tags[i]);}
 o<<"|"<<esc(p.note)<<"|"<<(p.locked?1:0)<<"|"<<(p.favorite?1:0)
  <<"|"<<p.reserve_slots<<"|"<<p.autosave_s<<"|"<<p.fixture_cap<<"|"<<p.wrap_required<<"|"<<p.fill_tier;return o.str();}
bool parse_line(const std::string& line,Profile&p,bool v1){
 auto t=split_raw(line,'|');if(t.size()<(v1?12u:32u)||t[0]!="P")return false;
 try{p.id=unesc(t[1]);p.name=unesc(t[2]);p.purpose=t[3];p.policy=t[4];p.scope=t[5];
  p.universe_count=std::stoi(t[6]);p.fill_target_pct=std::stoi(t[7]);p.gap_slots=std::stoi(t[8]);
  p.spare_rows=std::stoi(t[9]);p.confidence_floor_pct=std::stoi(t[10]);p.column_count=std::stoi(t[11]);
  if(v1){p.probe_fixtures=6;p.probe_budget_ms=16;p.error_budget=4;p.span_slots=1280;
   p.fill_passes=1;p.row_cache=32;p.confidence_pct=80;p.free_cap_pct=90;p.lock_timeout_s=30;
   p.fill_pct=100;p.min_headroom_pct=10;p.slot_cap=4096;p.strict_quality=1;
   p.confirm_required=1;p.allow_wrap=0;p.output_enabled=0;}
  else{p.probe_fixtures=std::stoi(t[12]);p.probe_budget_ms=std::stoi(t[13]);
   p.error_budget=std::stoi(t[14]);p.span_slots=std::stoi(t[15]);
   p.fill_passes=std::stoi(t[16]);p.row_cache=std::stoi(t[17]);
   p.confidence_pct=std::stoi(t[18]);p.free_cap_pct=std::stoi(t[19]);
   p.lock_timeout_s=std::stoi(t[20]);p.fill_pct=std::stoi(t[21]);
   p.min_headroom_pct=std::stoi(t[22]);p.slot_cap=std::stoi(t[23]);
   p.strict_quality=std::stoi(t[24]);p.confirm_required=std::stoi(t[25]);
   p.allow_wrap=std::stoi(t[26]);p.output_enabled=std::stoi(t[27]);
   p.description=unesc(t[28]);
   p.tags=t[29].empty()?std::vector<std::string>{}:split_raw(t[29],',');
   for(auto&x:p.tags)x=unesc(x);
   p.note=unesc(t[30]);p.locked=t[31]=="1";if(t.size()>32)p.favorite=t[32]=="1";
   if(t.size()>37){p.reserve_slots=std::stoi(t[33]);p.autosave_s=std::stoi(t[34]);
    p.fixture_cap=std::stoi(t[35]);p.wrap_required=std::stoi(t[36]);
    p.fill_tier=std::stoi(t[37]);}}
  return validate(p);}catch(...){return false;}}
} // namespace
std::string Registry::encode()const{
 std::ostringstream o;o<<"LUMEN-GRIDDEPTH-2\ntxOff=1\nintentOnly=1\nmodelOnly=1\nprobeOnly=1\n";
 for(auto&p:profiles_)o<<profile_line(p)<<"\n";
 for(auto&p:templates_)o<<"T"<<profile_line(p).substr(1)<<"\n";
 for(auto&[n,q]:saved_)o<<"S|"<<esc(n)<<"|"<<esc(q)<<"\n";
 for(auto&x:teach_excluded_)o<<"X|"<<esc(x)<<"\n";
 o<<"END\n";return o.str();
}
std::string Registry::snapshot()const{return encode();}
bool Registry::decode(std::string_view data,std::string* err){
 auto lines=split_raw(std::string(data),'\n');
 if(lines.empty()||(lines[0]!="LUMEN-GRIDDEPTH-2"&&lines[0]!="LUMEN-GRIDDEPTH-1")){
  if(err)*err="header codec non valido";return false;}
 bool v1=lines[0]=="LUMEN-GRIDDEPTH-1";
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
 std::ostringstream o;o<<"griddepth: "<<profiles_.size()<<" profili griglia (probe patch2 spreadsheet/occupancy/csv, patch sintetico), "<<templates_.size()
  <<" template, diagnostica "<<diagnostics().size()<<", TX OFF, intent only\n";
 for(auto&p:profiles_){auto s=stats(p);o<<p.id<<" "<<p.purpose<<"/"<<p.policy<<" fillTarget "<<p.fill_target_pct
  <<"% columns "<<p.column_count<<" coverage "<<s.coverage_pct<<"% grade "<<s.grade<<" "<<s.state<<"\n";}
 return o.str();
}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,bool fav_only,int energy,std::string* err)const{
 std::string desc=std::string(purpose)+" "+std::string(tags);
 if(energy>=75)desc+=" fill pieno";
 else if(energy>0&&energy<=30)desc+=" delicato calmo";
 Profile g=generate(desc,purpose);
 std::string base=g.id;int k=1;
 auto excluded=[&](const Profile&p){std::string sig=p.purpose+"/"+p.policy+"/"+p.scope;
  return std::find(teach_excluded_.begin(),teach_excluded_.end(),sig)!=teach_excluded_.end();};
 if(excluded(g)){ // variant edit: tighten deterministically, never loosen safety
  g.scope=g.scope=="rig"?"universe":"rig";
  g.fill_target_pct=clampi(g.fill_target_pct+5,5,95);
  g.id="grid-"+slug(g.purpose+"-"+g.policy+"-tight");base=g.id;}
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
 auto s=stats(p.profile);auto m=grid_metrics(p.profile);std::ostringstream o;
 o<<"Anteprima griglia "<<p.profile.name<<" ["<<p.profile.purpose<<"/"<<p.profile.policy<<"/"<<p.profile.scope
  <<"] probeFixtures "<<p.profile.probe_fixtures<<" universeCount "<<p.profile.universe_count
  <<" coverage "<<m.coverage_pct<<"% fixturesOk "<<m.fixtures_ok
  <<" slotsPlaced "<<m.slots_placed<<" slotsUnplaced "<<m.slots_unplaced
  <<" universesUsed "<<m.universes_used<<" headroom "<<m.eff_headroom_pct
  <<"% slotsUnplaced "<<m.slots_conflict<<" probesOk "<<m.probes_ok<<"/"<<m.probes<<" meanFootprintX100 "<<m.mean_footprint_x100<<" policy "<<m.policy_name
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
  "; probe patch2 etichettato (spreadsheet occupancy/conflicts/csv round-trip), patch sintetico bounded, strict quality, confirm richiesto, output OFF; apply scrive solo nel registry, nessun patch live applicato (annullabile via undo bridge).";
}
bool Registry::stage_intent(std::string_view id,std::string* err){
 auto*p=find(id);if(!p){if(err)*err="non trovato";return false;}
 auto s=stats(*p);auto m=grid_metrics(*p);
 if(p->confidence_pct<p->confidence_floor_pct){if(err)*err="stage rifiutato: confidenza sotto il floor";return false;}
 if(m.slots_unplaced>p->slot_cap){if(err)*err="stage rifiutato: slot non piazzati oltre cap";return false;}
 if(m.violations.find("wrap-risk")!=std::string::npos&&!p->allow_wrap){if(err)*err="stage rifiutato: wrap non consentito";return false;}
 if(!m.within_budget){if(err)*err="stage rifiutato: probe fuori budget/fill-target";return false;}
 if(m.coverage_pct<p->fill_target_pct){if(err)*err="stage rifiutato: coverage sotto fill-target";return false;}
 if(p->column_count==0){if(err)*err="stage rifiutato: nessuna colonna dichiarata";return false;}
 if(!s.valid){if(err)*err="stage rifiutato: profilo non valido";return false;}
 staged_="intent:grid:"+p->id+":scope"+p->scope+":txOff";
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
   "\",\"universeCount\":%d,\"fillTargetPct\":%d,\"gapSlots\":%d,\"spareRows\":%d,"
   "\"confidenceFloorPct\":%d,\"columnCount\":%d,\"probeFixtures\":%d,\"probeBudgetMs\":%d,"
   "\"errorBudget\":%d,\"spanSlots\":%d,\"fillPasses\":%d,\"rowCache\":%d,"
   "\"confidencePct\":%d,\"freeCapPct\":%d,\"lockTimeoutS\":%d,\"fillPct\":%d,"
   "\"minHeadroomPct\":%d,\"slotCap\":%d,\"strictQuality\":%d,\"confirmRequired\":%d,"
   "\"allowWrap\":%d,\"reserveSlots\":%d,\"autosaveS\":%d,\"fixtureCap\":%d,\"wrapRequired\":%d,\"fillTier\":%d,\"coveragePct\":%d,\"fixturesOk\":%d,\"violations\":%d,",
   p.universe_count,p.fill_target_pct,p.gap_slots,p.spare_rows,
   p.confidence_floor_pct,p.column_count,p.probe_fixtures,p.probe_budget_ms,
   p.error_budget,p.span_slots,p.fill_passes,p.row_cache,
   p.confidence_pct,p.free_cap_pct,p.lock_timeout_s,p.fill_pct,
   p.min_headroom_pct,p.slot_cap,p.strict_quality,p.confirm_required,
   p.allow_wrap,p.reserve_slots,p.autosave_s,p.fixture_cap,p.wrap_required,p.fill_tier,s.coverage_pct,s.fixtures_ok,s.violations);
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
} // namespace lumen::griddepth

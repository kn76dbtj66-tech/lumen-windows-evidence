#include "lumen/optdepth/optdepth.hpp"
#include "lumen/opt3/optics.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::optdepth {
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
bool shape_ok(std::string_view k){return k=="twopoint"||k=="gaussian"
 ||k=="cospower"||k=="flattop"||k=="batwing";}
bool chain_ok(std::string_view k){return k=="none"||k=="frost"||k=="iris"
 ||k=="gobo"||k=="prism"||k=="full";}
opt3::Profile shape_of(const Profile&x){
 return x.shape=="gaussian"?opt3::Profile::Gaussian
  :x.shape=="cospower"?opt3::Profile::CosPower
  :x.shape=="flattop"?opt3::Profile::FlatTop
  :x.shape=="batwing"?opt3::Profile::Batwing
  :opt3::Profile::TwoPoint;}
opt3::FixturePhotometry fixture_of(const Profile&x){
 opt3::FixturePhotometry f;
 f.beamAngleDeg=x.beam_x10/10.0;f.fieldAngleDeg=x.field_x10/10.0;
 f.profile=shape_of(x);
 f.peakCandela=x.peak_kcd_x10*100.0;   // kcd x10 -> cd
 f.totalLumens=x.lumens_klm_x10*100.0; // klm x10 -> lm
 f.powerW=x.power_w;f.lensDiameterM=x.lens_mm/1000.0;f.name=x.name;
 return f;}
opt3::OpticalChain chain_of(const Profile&x){
 opt3::OpticalChain c;c.dimmer01=x.dimmer_pct/100.0;
 c.iris01=x.iris_pct/100.0;c.focus.focus01=x.focus_pct/100.0;
 c.frost.insertion01=x.frost_pct/100.0;
 c.gelTransmission=x.gel_pct/100.0;
 if(x.chain=="frost"&&c.frost.insertion01<=0)c.frost.insertion01=1.0;
 if(x.chain=="iris"&&c.iris01>=1.0)c.iris01=0.5;
 if(x.chain=="gobo"||x.chain=="full")c.gobo.pattern=opt3::GoboPattern::Breakup;
 if(x.chain=="prism"||x.chain=="full")c.prism.kind=opt3::PrismKind::Facet6;
 if(x.chain=="full"&&c.frost.insertion01<=0)c.frost.insertion01=0.5;
 return c;}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.shape)<<' '<<esc(x.chain)
  <<' '<<x.throw_mm<<' '<<x.beam_x10<<' '<<x.field_x10<<' '<<x.dimmer_pct
  <<' '<<x.peak_kcd_x10<<' '<<x.lumens_klm_x10<<' '<<x.power_w
  <<' '<<x.lens_mm<<' '<<x.frost_pct<<' '<<x.iris_pct<<' '<<x.gel_pct
  <<' '<<x.focus_pct<<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(tags_str(x))<<' '<<esc(x.note);return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:21u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.shape=unesc(t[i++]);
 if(v1){x.throw_mm=std::stoi(t[i++]);x.beam_x10=std::stoi(t[i++]);
  x.field_x10=std::stoi(t[i++]);x.dimmer_pct=std::stoi(t[i++]);
  if(t.size()>8)x.peak_kcd_x10=std::stoi(t[8]);
  return true;}
 x.chain=unesc(t[i++]);x.throw_mm=std::stoi(t[i++]);x.beam_x10=std::stoi(t[i++]);
 x.field_x10=std::stoi(t[i++]);x.dimmer_pct=std::stoi(t[i++]);
 x.peak_kcd_x10=std::stoi(t[i++]);x.lumens_klm_x10=std::stoi(t[i++]);
 x.power_w=std::stoi(t[i++]);x.lens_mm=std::stoi(t[i++]);
 x.frost_pct=std::stoi(t[i++]);x.iris_pct=std::stoi(t[i++]);
 x.gel_pct=std::stoi(t[i++]);x.focus_pct=std::stoi(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.shape+"|"+x.chain
 +"|"+std::to_string(x.throw_mm)+"|"+std::to_string(x.beam_x10)
 +"|"+std::to_string(x.field_x10)+"|"+std::to_string(x.dimmer_pct);}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 std::string key=x.shape+"|"+x.chain+"|"+std::to_string(x.throw_mm)
  +"|"+std::to_string(x.beam_x10)+"|"+std::to_string(x.field_x10)
  +"|"+std::to_string(x.dimmer_pct)+"|"+std::to_string(x.peak_kcd_x10)
  +"|"+std::to_string(x.lumens_klm_x10)+"|"+std::to_string(x.power_w)
  +"|"+std::to_string(x.lens_mm)+"|"+std::to_string(x.frost_pct)
  +"|"+std::to_string(x.iris_pct)+"|"+std::to_string(x.gel_pct)
  +"|"+std::to_string(x.focus_pct);
 auto hit=cache.find(key);if(hit!=cache.end())return hit->second;
 Stats s;s.throw_m=x.throw_mm/1000.0;
 auto f=fixture_of(x);
 auto ch=chain_of(x);
 // Manual opt3 chain (same order/factors as evaluateChain) with
 // cached gobo coverage: evaluateChain recomputes the 64x64
 // coverage grid per profile, which dominates registry stats.
 double flux_in=std::max(opt3::resolvedLumens(f),1e-9);
 auto cur=opt3::attenuated(f,opt3::dimmerLevel(ch.dimmerCurve,ch.dimmer01));
 cur=opt3::applyIris(cur,ch.iris01);
 double softness=std::clamp(ch.gobo.softness01
   +opt3::defocusBlurDeg(ch.focus)/6.0
   +std::clamp(ch.frost.insertion01,0.0,1.0)*0.8,0.0,1.0);
 double gobo_factor=1.0;
 if(ch.gobo.pattern!=opt3::GoboPattern::Open){
  static std::unordered_map<std::string,double> cov_cache;
  std::string ck=std::to_string((int)ch.gobo.pattern)+"|"
   +std::to_string(std::lround(softness*1000));
  auto hit=cov_cache.find(ck);
  if(hit!=cov_cache.end())gobo_factor=hit->second;
  else{auto g=ch.gobo;g.softness01=softness;
   gobo_factor=opt3::goboCoverage(g,64);
   if(cov_cache.size()>4096)cov_cache.clear();
   cov_cache.emplace(ck,gobo_factor);}}
 s.gobo_contrast=opt3::goboContrastAfterFrost(ch.frost)
   *(1.0-std::clamp(ch.gobo.softness01,0.0,1.0)*0.6);
 cur=opt3::attenuated(cur,gobo_factor);
 double prism_factor=opt3::prismFacetCount(ch.prism.kind)>0
   ?std::clamp(ch.prism.transmission,0.0,1.0):1.0;
 cur=opt3::applyFrost(cur,ch.frost);
 cur=opt3::applyFocus(cur,ch.focus);
 cur=opt3::attenuated(cur,std::clamp(ch.gelTransmission,0.0,1.0),ch.gelTint);
 auto&e=cur;
 s.transmission=opt3::resolvedLumens(e)/flux_in*prism_factor;
 s.eff_peak_cd=opt3::resolvedPeakCandela(e);
 s.eff_lumens=opt3::resolvedLumens(e);
 s.valid=s.eff_peak_cd>0&&s.throw_m>0;
 // Centre lux accounts for prism facet split (facets off-axis).
 s.center_lux=opt3::prismFacetCount(ch.prism.kind)>0
   ?opt3::prismCenterCandela(e,ch.prism)/(s.throw_m*s.throw_m)
   :opt3::luxAt(e,s.throw_m);
 s.beam_diam_m=opt3::beamDiameterAt(e,s.throw_m);
 s.field_diam_m=opt3::fieldDiameterAt(e,s.throw_m);
 s.uniformity=opt3::beamUniformity(e);
 s.efficacy=opt3::efficacyLmPerW(e);
 {static std::unordered_map<std::string,double> flux_cache;
  std::string fk=x.shape+"|"+std::to_string(std::lround(e.beamAngleDeg*10))
   +"|"+std::to_string(std::lround(e.fieldAngleDeg*10));
  auto hit=flux_cache.find(fk);
  if(hit!=flux_cache.end())s.flux_beam_frac=hit->second;
  else{s.flux_beam_frac=opt3::fluxFractionWithin(e,e.beamAngleDeg);
   if(flux_cache.size()>8192)flux_cache.clear();
   flux_cache.emplace(fk,s.flux_beam_frac);}}
 {double r=s.beam_diam_m*0.5;const double pi=3.141592653589793;
  s.avg_lux=r>0?s.eff_lumens*s.flux_beam_frac/(pi*r*r):0;}
 s.warnings=0;
 if(ch.gobo.pattern!=opt3::GoboPattern::Open&&s.gobo_contrast<0.25)s.warnings++;
 if(opt3::prismFacetCount(ch.prism.kind)>0&&ch.frost.insertion01>0.5)s.warnings++;
 if(ch.iris01<0.15&&ch.iris01>0)s.warnings++;
 if(opt3::prismFacetCount(ch.prism.kind)>0)s.warnings++;
 if(s.transmission<0.02&&ch.dimmer01>0.5)s.warnings++;
 { // opt3 diagnose() severity>=1, cached by shape/angles/rating:
   // peak-lumens mismatch, profile-field mismatch, efficacy hints.
  static std::unordered_map<std::string,bool> diag_cache;
  std::string dk=x.shape+"|"+std::to_string(x.beam_x10)+"|"
   +std::to_string(x.field_x10)+"|"+std::to_string(x.peak_kcd_x10)
   +"|"+std::to_string(x.lumens_klm_x10)+"|"+std::to_string(x.power_w);
  auto hit=diag_cache.find(dk);
  if(hit!=diag_cache.end())s.mismatch=hit->second;
  else{
   if(f.peakCandela>0&&f.totalLumens>0){
    double ratio=f.peakCandela*opt3::shapeFluxFactor(f)/f.totalLumens;
    if(ratio<0.8||ratio>1.25)s.mismatch=true;}
   double eff=opt3::efficacyLmPerW(f);
   if(eff>220||(eff>0&&eff<8))s.mismatch=true;
   if(f.profile!=opt3::Profile::TwoPoint&&f.fieldAngleDeg>0){
    double implied=opt3::impliedFieldAngleDeg(f);
    if(std::abs(implied-f.fieldAngleDeg)/f.fieldAngleDeg>0.07)
     s.mismatch=true;}
   if(diag_cache.size()>8192)diag_cache.clear();
   diag_cache.emplace(dk,s.mismatch);}}
 s.dim=s.valid&&s.center_lux<50;
 s.lossy=s.transmission<0.35;
 double sc=100;
 if(!s.valid)sc=0;
 if(s.dim)sc-=25;else if(s.center_lux<200)sc-=10;
 if(s.center_lux>20000)sc-=15;else if(s.center_lux>8000)sc-=6;
 if(s.lossy)sc-=15;else if(s.transmission<0.6)sc-=6;
 if(s.mismatch)sc-=12;
 if(s.uniformity<0.3)sc-=8;
 if(x.power_w>0&&s.efficacy>0&&s.efficacy<40)sc-=8;
 if(s.gobo_contrast<0.2&&(x.chain=="gobo"||x.chain=="full"))sc-=10;
 sc-=std::min(12,s.warnings*4);
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,s);return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!shape_ok(x.shape))return fail(e,"shape sconosciuto (twopoint/gaussian/cospower/flattop/batwing)");
 if(!chain_ok(x.chain))return fail(e,"chain sconosciuto (none/frost/iris/gobo/prism/full)");
 if(x.throw_mm<500||x.throw_mm>60000)return fail(e,"throw fuori range 0.5..60m");
 if(x.beam_x10<10||x.beam_x10>1700)return fail(e,"beam angle fuori range 1..170deg");
 if(x.field_x10<10||x.field_x10>1750)return fail(e,"field angle fuori range 1..175deg");
 if(x.field_x10<x.beam_x10)return fail(e,"field angle < beam angle");
 if(x.dimmer_pct<0||x.dimmer_pct>100)return fail(e,"dimmer fuori range 0..100%");
 if(x.peak_kcd_x10<0||x.peak_kcd_x10>20000)return fail(e,"peak fuori range 0..2000kcd");
 if(x.lumens_klm_x10<0||x.lumens_klm_x10>20000)return fail(e,"lumens fuori range 0..2000klm");
 if(x.peak_kcd_x10==0&&x.lumens_klm_x10==0)
  return fail(e,"serve peak candela o lumens rated (modello analitico)");
 if(x.power_w<0||x.power_w>5000)return fail(e,"potenza fuori range 0..5000W");
 if(x.lens_mm<10||x.lens_mm>1000)return fail(e,"lente fuori range 10..1000mm");
 if(x.frost_pct<0||x.frost_pct>100)return fail(e,"frost fuori range 0..100%");
 if(x.iris_pct<0||x.iris_pct>100||x.gel_pct<0||x.gel_pct>100||x.focus_pct<0||x.focus_pct>100)
  return fail(e,"iris/gel/focus fuori range 0..100%");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="opt-spot-concert";a.name="Spot concerto 15deg";
 a.shape="twopoint";a.chain="none";a.throw_mm=12000;a.beam_x10=150;
 a.field_x10=240;a.dimmer_pct=100;a.peak_kcd_x10=2500;
 a.lumens_klm_x10=180;a.power_w=450;a.lens_mm=150;
 a.favorite=true;a.tags={"concert","spot"};
 a.note="seed etichettato demo, dati rated analitici";
 Profile b;b.id="opt-wash-theatre";b.name="Wash teatro frost";
 b.shape="batwing";b.chain="frost";b.throw_mm=8000;b.beam_x10=350;
 b.field_x10=520;b.dimmer_pct=90;b.lumens_klm_x10=120;
 b.power_w=300;b.lens_mm=200;b.frost_pct=60;
 b.tags={"theatre","wash"};
 Profile c;c.id="opt-beam-club";c.name="Beam club stretto";
 c.shape="gaussian";c.chain="prism";c.throw_mm=10000;c.beam_x10=60;
 c.field_x10=110;c.dimmer_pct=100;c.peak_kcd_x10=12000;
 c.power_w=350;c.lens_mm=130;c.tags={"club","beam"};
 profiles_={a,b,c};
 Profile t=a;t.id="tpl-concert";t.name="Concert spot";templates_.push_back(t);
 t=b;t.id="tpl-theatre";t.name="Theatre wash";templates_.push_back(t);
 t=c;t.id="tpl-club";t.name="Club beam";templates_.push_back(t);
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
  else if(op=="throw"){int v=std::clamp(q->throw_mm+num,500,60000);
      ok=v!=q->throw_mm;q->throw_mm=v;}
  else if(op=="beam"){int v=std::clamp(q->beam_x10+num,10,1700);
      if(v>q->field_x10)v=q->field_x10;
      ok=v!=q->beam_x10;q->beam_x10=v;}
  else if(op=="field"){int v=std::clamp(q->field_x10+num,10,1750);
      if(v<q->beam_x10)v=q->beam_x10;
      ok=v!=q->field_x10;q->field_x10=v;}
  else if(op=="dimmer"){int v=std::clamp(q->dimmer_pct+num,0,100);
      ok=v!=q->dimmer_pct;q->dimmer_pct=v;}
  else if(op=="peak"){int v=std::clamp(q->peak_kcd_x10+num,0,20000);
      ok=v!=q->peak_kcd_x10;q->peak_kcd_x10=v;}
  else if(op=="power"){int v=std::clamp(q->power_w+num,0,5000);
      ok=v!=q->power_w;q->power_w=v;}
  else if(op=="frost"){int v=std::clamp(q->frost_pct+num,0,100);
      ok=v!=q->frost_pct;q->frost_pct=v;}
  else if(op=="iris"){int v=std::clamp(q->iris_pct+num,0,100);
      ok=v!=q->iris_pct;q->iris_pct=v;}
  else if(op=="gel"){int v=std::clamp(q->gel_pct+num,0,100);
      ok=v!=q->gel_pct;q->gel_pct=v;}
  else if(op=="shape"){ok=shape_ok(arg)&&q->shape!=arg;
      if(ok)q->shape=std::string(arg);}
  else if(op=="chain"){ok=chain_ok(arg)&&q->chain!=arg;
      if(ok)q->chain=std::string(arg);}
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
   std::string hay=lower(x.id+" "+x.name+" "+x.shape+" "+x.chain+" "
                         +tags_str(x)+" "+x.note);
   if(hay.find(needle)==std::string::npos)continue;}
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){Stats st;if(sort_idx!=1)st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].throw_mm;break;case 2:k=st.center_lux;break;
    case 3:k=st.score;break;case 4:k=st.transmission;break;
    case 5:k=st.beam_diam_m;break;default:k=0;}
   keys.emplace_back(k,i);}
  std::sort(keys.begin(),keys.end(),[&](auto&a,auto&b){
   return desc?a.first>b.first:a.first<b.first;});
  std::vector<Profile> sorted;sorted.reserve(o.size());
  for(auto&k:keys)sorted.push_back(o[k.second]);
  o=std::move(sorted);}
 else if(desc)std::reverse(o.begin(),o.end());
 return o;}
std::vector<std::string> Registry::diagnostics()const{std::vector<std::string>o;
 std::set<std::string> names;
 for(auto&x:profiles_){auto s=stats(x);
  if(!s.valid)o.push_back(x.id+": nessun peak/lumens efficace (dimmer/chain azzerano)");
  if(s.dim)o.push_back(x.id+": lux centro <50 al throw (hint)");
  if(s.center_lux>20000)o.push_back(x.id+": lux centro >20000, abbagliamento (hint)");
  if(s.lossy)o.push_back(x.id+": trasmissione chain <35% (perdite alte)");
  if(s.mismatch)o.push_back(x.id+": peak/lumens rated incoerenti (opt3 diagnose)");
  if(s.gobo_contrast<0.2&&(x.chain=="gobo"||x.chain=="full"))
   o.push_back(x.id+": frost uccide contrasto gobo (<20%)");
  if(x.power_w>0&&s.efficacy>0&&s.efficacy<40)
   o.push_back(x.id+": efficacia <40 lm/W (hint)");
  if(x.dimmer_pct==0)o.push_back(x.id+": dimmer 0%");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,shape,chain,throw_m,beam_deg,field_deg,dimmer_pct,peak_kcd,lumens_klm,power_w,center_lux,avg_lux,beam_diam_m,field_diam_m,uniformity,eff_peak_cd,eff_lumens,efficacy_lm_w,transmission,flux_beam_frac,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | shape | chain | throw m | center lux | grade |\n|---|---|---|---|---|---|---|\n";
 else o<<"OPTICAL ENGINE REPORT (registry, intent only, analytic "
         "rated-data model not measured photometry/IES, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[1024];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%s,%.2f,%.1f,%.1f,%d,%.1f,%.1f,%d,%.1f,%.1f,%.2f,%.2f,%.3f,%.0f,%.0f,%.1f,%.3f,%.3f,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.shape.c_str(),x.chain.c_str(),
   x.throw_mm/1000.0,x.beam_x10/10.0,x.field_x10/10.0,x.dimmer_pct,
   x.peak_kcd_x10/10.0,x.lumens_klm_x10/10.0,x.power_w,
   s.center_lux,s.avg_lux,s.beam_diam_m,s.field_diam_m,s.uniformity,
   s.eff_peak_cd,s.eff_lumens,s.efficacy,s.transmission,
   s.flux_beam_frac,s.score,s.grade.c_str(),
   x.locked?1:0,x.favorite?1:0,tags_str(x).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %s | %.1f | %.0f | %s |\n",
   x.id.c_str(),x.name.c_str(),x.shape.c_str(),x.chain.c_str(),
   s.throw_m,s.center_lux,s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s shape=%s chain=%s throw=%.1fm beam=%.1f field=%.1f dimmer=%d centerLux=%.0f avgLux=%.0f beamDiam=%.2fm fieldDiam=%.2fm uniformity=%.2f effPeakCd=%.0f effLumens=%.0f efficacy=%.0f transmission=%.2f fluxBeam=%.2f score=%d%s%s%s\n",
   x.id.c_str(),x.name.c_str(),x.shape.c_str(),x.chain.c_str(),
   x.throw_mm/1000.0,x.beam_x10/10.0,x.field_x10/10.0,x.dimmer_pct,
   s.center_lux,s.avg_lux,s.beam_diam_m,s.field_diam_m,s.uniformity,
   s.eff_peak_cd,s.eff_lumens,s.efficacy,s.transmission,
   s.flux_beam_frac,s.score,s.grade.c_str(),x.locked?" locked":"",
   s.dim?" DIM":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-OPT-2\n";
 o<<"safety txOff=1 intentOnly=1 analyticRated=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-OPT-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-OPT-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-OPT-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-OPT-2"))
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
  <<" analyticRated=1 txOff=1";
 for(auto&x:profiles_){auto s=stats(x);
  o<<"\n"<<x.id<<" shape "<<x.shape<<" chain "<<x.chain
   <<" throw "<<s.throw_m<<"m centerLux "<<s.center_lux
   <<" transmission "<<s.transmission<<" grade "<<s.grade
   <<(s.dim?" dim":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*shape,*chain;int throw_mm,beam,field,peak,lumens,power,frost;};
 static const Base bases[]={
  {"concert","twopoint","none",12000,150,240,2500,180,450,0},
  {"theatre","batwing","frost",8000,350,520,0,120,300,60},
  {"club","gaussian","prism",10000,60,110,12000,0,350,0},
  {"broadcast","flattop","none",9000,250,380,0,200,500,20},
  {"corporate","flattop","frost",7000,400,600,0,100,250,80},
  {"worship","batwing","none",10000,300,460,0,140,320,30},
  {"festival","twopoint","full",20000,100,170,8000,0,600,0},
  {"custom","twopoint","none",10000,150,240,2000,0,400,0}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" optical";x.shape=bs->shape;
  x.chain=bs->chain;
  x.throw_mm=std::clamp(bs->throw_mm+variant*500,500,60000);
  x.beam_x10=std::clamp(bs->beam+variant*10,10,1700);
  x.field_x10=std::clamp(bs->field+variant*10,x.beam_x10,1750);
  x.dimmer_pct=std::clamp(40+energy,0,100);
  x.peak_kcd_x10=bs->peak;
  x.lumens_klm_x10=bs->lumens;
  x.power_w=bs->power;x.frost_pct=bs->frost;
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, dati rated analitici da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&t:x.tags)if(std::find(q.tags.begin(),q.tags.end(),t)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(!s.valid)score-=40;
  if(s.dim)score-=15;
  if(s.lossy)score-=10;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "shape/chain scopo + tag preferiti + fit lux/throw/trasmissione"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.dim?" dim":"")
  <<" shape "<<p.profile.shape<<" chain "<<p.profile.chain
  <<" throw "<<s.throw_m<<"m centerLux "<<s.center_lux
  <<" beamDiam "<<s.beam_diam_m<<"m fieldDiam "<<s.field_diam_m
  <<"m transmission "<<s.transmission<<" effPeakCd "<<s.eff_peak_cd
  <<" grade "<<s.grade<<" score "<<p.score
  <<" analyticRated=1 txOff=1";return o.str();}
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
  <<" envelope=beam 1..170deg, field>=beam, throw 0.5..60m, modello "
    "analitico rated (non fotometria misurata/IES), intent only, "
    "output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(!s.valid)return fail(e,"nessun output efficace: intent rifiutato");
 if(s.center_lux>20000.0)
  return fail(e,"lux centro >20000 (abbagliamento): intent rifiutato");
 staged_=std::string(id);log("stage-intent");return true;}
bool Registry::request_output(bool on,std::string*e)const{
 if(on)return fail(e,"output bloccato: demo mode, TX OFF (interlock)");
 return true;}
std::string Registry::state_json(std::string_view text,int sort_idx,bool desc,
    std::string_view tag,bool fav,bool locked)const{
 auto rows=search(text,sort_idx,desc,tag,fav,locked);
 std::string o;o.reserve(256+rows.size()*420);
 char buf[1024];
 std::snprintf(buf,sizeof buf,
  "{\"txOff\":true,\"analyticRated\":true,\"count\":%zu,\"shown\":%zu,"
  "\"staged\":\"%s\",\"profiles\":[",
  profiles_.size(),rows.size(),jesc(staged_).c_str());
 o+=buf;
 for(size_t i=0;i<rows.size();i++){auto&x=rows[i];auto s=stats(x);
  if(i)o+=',';
  std::snprintf(buf,sizeof buf,
   "{\"id\":\"%s\",\"name\":\"%s\",\"kind\":\"%s\",\"shape\":\"%s\","
   "\"chain\":\"%s\",\"throwMm\":%d,\"beamX10\":%d,\"fieldX10\":%d,"
   "\"dimmerPct\":%d,\"peakKcdX10\":%d,\"lumensKlmX10\":%d,\"powerW\":%d,"
   "\"lensMm\":%d,\"frostPct\":%d,\"irisPct\":%d,\"gelPct\":%d,"
   "\"focusPct\":%d,\"locked\":%s,\"favorite\":%s,\"note\":\"%s\",\"tags\":[",
   jesc(x.id).c_str(),jesc(x.name).c_str(),jesc(x.shape).c_str(),
   jesc(x.shape).c_str(),jesc(x.chain).c_str(),x.throw_mm,x.beam_x10,
   x.field_x10,x.dimmer_pct,x.peak_kcd_x10,x.lumens_klm_x10,x.power_w,
   x.lens_mm,x.frost_pct,x.iris_pct,x.gel_pct,x.focus_pct,
   x.locked?"true":"false",x.favorite?"true":"false",jesc(x.note).c_str());
  o+=buf;
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';o+='"';o+=jesc(x.tags[k]);o+='"';}
  std::snprintf(buf,sizeof buf,
   "],\"valid\":%s,\"throwM\":%.3f,\"beamDiamM\":%.3f,\"fieldDiamM\":%.3f,"
   "\"centerLux\":%.2f,\"avgLux\":%.2f,\"uniformity\":%.4f,\"effPeakCd\":%.1f,"
   "\"transmission\":%.4f,\"effLumens\":%.1f,\"efficacy\":%.2f,\"score\":%d,"
   "\"grade\":\"%s\",\"dim\":%s,\"lossy\":%s,\"mismatch\":%s}",
   s.valid?"true":"false",s.throw_m,s.beam_diam_m,s.field_diam_m,
   s.center_lux,s.avg_lux,s.uniformity,s.eff_peak_cd,s.transmission,
   s.eff_lumens,s.efficacy,s.score,s.grade.c_str(),
   s.dim?"true":"false",s.lossy?"true":"false",
   s.mismatch?"true":"false");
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
} // namespace lumen::optdepth

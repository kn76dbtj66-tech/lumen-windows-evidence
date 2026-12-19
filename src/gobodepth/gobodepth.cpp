#include "lumen/gobodepth/gobodepth.hpp"
#include "lumen/gobo/gobo.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>
#include <sstream>
#include <unordered_map>
namespace lumen::gobodepth {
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
bool pattern_ok(std::string_view k){return k=="open"||k=="breakup"||k=="dots"
 ||k=="bars"||k=="radial"||k=="leaf"||k=="geometric";}
bool plane_ok(std::string_view k){return k=="floor"||k=="wall";}
gobo::Pattern pattern_of(const Profile&x){
 return x.pattern=="open"?gobo::Pattern::Open
  :x.pattern=="dots"?gobo::Pattern::Dots
  :x.pattern=="bars"?gobo::Pattern::Bars
  :x.pattern=="radial"?gobo::Pattern::Radial
  :x.pattern=="leaf"?gobo::Pattern::Leaf
  :x.pattern=="geometric"?gobo::Pattern::Geometric
  :gobo::Pattern::Breakup;}
std::string line_of(const Profile&x){std::ostringstream o;
 o<<"profile "<<esc(x.id)<<' '<<esc(x.name)<<' '<<esc(x.pattern)<<' '<<esc(x.plane)
  <<' '<<x.height_mm<<' '<<x.tilt_x10<<' '<<x.beam_half_x10<<' '<<x.focus_pct
  <<' '<<x.intensity_x100<<' '<<x.rotation_deg<<' '<<x.spin_x10
  <<' '<<x.shake_amp_x10<<' '<<x.shake_hz_x10<<' '<<x.tint_r<<' '<<x.tint_g
  <<' '<<x.tint_b<<' '<<(x.locked?1:0)<<' '<<(x.favorite?1:0)
  <<' '<<esc(tags_str(x))<<' '<<esc(x.note);return o.str();}
bool parse_line(const std::vector<std::string>&t,Profile&x,bool v1){
 if(t.size()<(v1?8u:21u))return false;
 try{size_t i=1;x.id=unesc(t[i++]);x.name=unesc(t[i++]);x.pattern=unesc(t[i++]);
 if(v1){x.height_mm=std::stoi(t[i++]);x.tilt_x10=std::stoi(t[i++]);
  x.beam_half_x10=std::stoi(t[i++]);x.focus_pct=std::stoi(t[i++]);return true;}
 x.plane=unesc(t[i++]);x.height_mm=std::stoi(t[i++]);x.tilt_x10=std::stoi(t[i++]);
 x.beam_half_x10=std::stoi(t[i++]);x.focus_pct=std::stoi(t[i++]);
 x.intensity_x100=std::stoi(t[i++]);x.rotation_deg=std::stoi(t[i++]);
 x.spin_x10=std::stoi(t[i++]);x.shake_amp_x10=std::stoi(t[i++]);
 x.shake_hz_x10=std::stoi(t[i++]);x.tint_r=std::stoi(t[i++]);
 x.tint_g=std::stoi(t[i++]);x.tint_b=std::stoi(t[i++]);
 x.locked=t[i++]!="0";x.favorite=t[i++]!="0";
 auto tg=unesc(t[i++]);x.tags=tg.empty()?std::vector<std::string>{}:split(tg,',');
 x.note=unesc(t[i++]);return true;}catch(...){return false;}}
std::string signature(const Profile&x){return x.id+"|"+x.pattern+"|"+x.plane
 +"|"+std::to_string(x.height_mm)+"|"+std::to_string(x.tilt_x10)
 +"|"+std::to_string(x.beam_half_x10)+"|"+std::to_string(x.focus_pct);}
} // namespace
Stats stats(const Profile&x){
 static std::unordered_map<std::string,Stats> cache;
 std::string key=x.pattern+"|"+x.plane+"|"+std::to_string(x.height_mm)
  +"|"+std::to_string(x.tilt_x10)+"|"+std::to_string(x.beam_half_x10)
  +"|"+std::to_string(x.focus_pct)+"|"+std::to_string(x.intensity_x100)
  +"|"+std::to_string(x.spin_x10)+"|"+std::to_string(x.shake_amp_x10);
 auto hit=cache.find(key);if(hit!=cache.end())return hit->second;
 Stats s;const double pi=3.141592653589793;
 double h=x.height_mm/1000.0, tilt=x.tilt_x10/10.0*pi/180.0;
 gobo::Beam beam;gobo::Plane plane;
 if(x.plane=="wall"){beam.origin={0,h,0};
  beam.direction={0,-std::sin(tilt),std::cos(tilt)};
  plane.point={0,h,h};plane.normal={0,0,-1};}
 else{beam.origin={0,h,0};
  beam.direction={0,-std::cos(tilt),std::sin(tilt)};
  plane.point={0,0,0};plane.normal={0,1,0};}
 beam.halfAngleDeg=x.beam_half_x10/10.0;
 beam.focus=x.focus_pct/100.0;
 beam.intensity=x.intensity_x100/100.0;
 beam.tintR=x.tint_r/100.0;beam.tintG=x.tint_g/100.0;beam.tintB=x.tint_b/100.0;
 {static double tc[7]={-1,-1,-1,-1,-1,-1,-1};
  int pi2=(int)pattern_of(x);
  if(tc[pi2]<0)tc[pi2]=gobo::meanTransmission(pattern_of(x));
  s.transmission=tc[pi2];}
 auto fp=gobo::projectFootprint(beam,plane);
 if(!fp){s.grade="F";s.grazing=true;
  if(cache.size()>20000)cache.clear();
  cache.emplace(key,s);return s;}
 s.valid=true;s.throw_m=fp->throwM;s.semi_major_m=fp->semiMajorM;
 s.semi_minor_m=fp->semiMinorM;s.keystone=fp->keystone;
 s.incidence_deg=fp->incidenceDeg;s.blur_m=fp->blurRadiusM;
 s.peak=fp->peakIntensity;s.eff_peak=s.peak*s.transmission;
 s.area_m2=pi*s.semi_major_m*s.semi_minor_m;
 s.center_offset_m=std::sqrt(fp->center.x*fp->center.x
  +fp->center.z*fp->center.z);
 s.grazing=s.incidence_deg>70.0;
 s.soft_focus=x.focus_pct<40||s.blur_m>0.5;
 s.dim=s.eff_peak<0.005&&x.intensity_x100>0;
 double sc=100;
 if(s.grazing)sc-=35;else if(s.incidence_deg>55)sc-=12;
 if(s.keystone>2.5)sc-=15;else if(s.keystone>1.8)sc-=7;
 if(s.soft_focus)sc-=12;
 if(s.dim)sc-=15;
 if(s.transmission<0.2)sc-=8;
 if(std::abs(x.spin_x10)>3600)sc-=10;
 if(x.shake_amp_x10>200)sc-=8;
 if(s.area_m2>200)sc-=8;
 s.score=int(std::clamp(std::lround(sc),0L,100L));
 s.grade=s.score>=90?"A":s.score>=75?"B":s.score>=60?"C":s.score>=40?"D":"F";
 if(cache.size()>20000)cache.clear();
 cache.emplace(key,s);return s;}
bool validate(const Profile&x,std::string*e){
 if(x.id.empty()||x.name.empty())return fail(e,"id/nome vuoti");
 if(!pattern_ok(x.pattern))return fail(e,"pattern sconosciuto (open/breakup/dots/bars/radial/leaf/geometric)");
 if(!plane_ok(x.plane))return fail(e,"plane sconosciuto (floor/wall)");
 if(x.height_mm<500||x.height_mm>30000)return fail(e,"altezza/distanza fuori range 0.5..30m");
 if(x.tilt_x10<0||x.tilt_x10>800)return fail(e,"tilt fuori range 0..80deg");
 if(x.beam_half_x10<10||x.beam_half_x10>790)return fail(e,"beam half-angle fuori range 1..79deg");
 if(x.focus_pct<0||x.focus_pct>100)return fail(e,"focus fuori range 0..100%");
 if(x.intensity_x100<0||x.intensity_x100>1000)return fail(e,"intensita relativa fuori range 0..10");
 if(x.rotation_deg<0||x.rotation_deg>359)return fail(e,"rotazione fuori range 0..359");
 if(x.spin_x10<-7200||x.spin_x10>7200)return fail(e,"spin fuori range +-720deg/s");
 if(x.shake_amp_x10<0||x.shake_amp_x10>450)return fail(e,"shake amp fuori range 0..45deg");
 if(x.shake_hz_x10<1||x.shake_hz_x10>200)return fail(e,"shake hz fuori range 0.1..20");
 if(x.tint_r<0||x.tint_r>100||x.tint_g<0||x.tint_g>100||x.tint_b<0||x.tint_b>100)
  return fail(e,"tint fuori range 0..100%");
 if(x.tags.size()>16)return fail(e,"troppi tag (max 16)");
 return true;}
Registry::Registry(){
 Profile a;a.id="gobo-breakup-floor";a.name="Breakup pavimento concerto";
 a.pattern="breakup";a.plane="floor";a.height_mm=7000;a.tilt_x10=250;
 a.beam_half_x10=180;a.focus_pct=80;a.spin_x10=300;
 a.favorite=true;a.tags={"concert","breakup"};
 a.note="seed etichettato demo, intensita relativa";
 Profile b;b.id="gobo-leaf-wall";b.name="Leaf parete teatro";
 b.pattern="leaf";b.plane="wall";b.height_mm=9000;b.tilt_x10=100;
 b.beam_half_x10=140;b.focus_pct=90;b.tags={"theatre","leaf"};
 Profile c;c.id="gobo-radial-club";c.name="Radial club spin";
 c.pattern="radial";c.plane="floor";c.height_mm=5500;c.tilt_x10=150;
 c.beam_half_x10=220;c.focus_pct=70;c.spin_x10=900;
 c.tags={"club","radial"};
 profiles_={a,b,c};
 Profile t=a;t.id="tpl-concert";t.name="Concert breakup";templates_.push_back(t);
 t=b;t.id="tpl-theatre";t.name="Theatre leaf";templates_.push_back(t);
 t=c;t.id="tpl-club";t.name="Club radial";templates_.push_back(t);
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
  else if(op=="height"){int v=std::clamp(q->height_mm+num,500,30000);
      ok=v!=q->height_mm;q->height_mm=v;}
  else if(op=="tilt"){int v=std::clamp(q->tilt_x10+num,0,800);
      ok=v!=q->tilt_x10;q->tilt_x10=v;}
  else if(op=="beam"){int v=std::clamp(q->beam_half_x10+num,10,790);
      ok=v!=q->beam_half_x10;q->beam_half_x10=v;}
  else if(op=="focus"){int v=std::clamp(q->focus_pct+num,0,100);
      ok=v!=q->focus_pct;q->focus_pct=v;}
  else if(op=="intensity"){int v=std::clamp(q->intensity_x100+num,0,1000);
      ok=v!=q->intensity_x100;q->intensity_x100=v;}
  else if(op=="spin"){int v=std::clamp(q->spin_x10+num,-7200,7200);
      ok=v!=q->spin_x10;q->spin_x10=v;}
  else if(op=="pattern"){ok=pattern_ok(arg)&&q->pattern!=arg;
      if(ok)q->pattern=std::string(arg);}
  else if(op=="plane"){ok=plane_ok(arg)&&q->plane!=arg;
      if(ok)q->plane=std::string(arg);}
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
   std::string hay=lower(x.id+" "+x.name+" "+x.pattern+" "+x.plane+" "
                         +tags_str(x)+" "+x.note);
   if(hay.find(needle)==std::string::npos)continue;}
  o.push_back(x);}
 if(sort_idx==6)std::sort(o.begin(),o.end(),[&](auto&a,auto&b){
  return desc?a.name>b.name:a.name<b.name;});
 else if(sort_idx>0){
  std::vector<std::pair<double,size_t>> keys;keys.reserve(o.size());
  for(size_t i=0;i<o.size();i++){auto st=stats(o[i]);double k=0;
   switch(sort_idx){case 1:k=o[i].height_mm;break;case 2:k=st.area_m2;break;
    case 3:k=st.score;break;case 4:k=st.keystone;break;
    case 5:k=st.throw_m;break;default:k=0;}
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
  if(!s.valid)o.push_back(x.id+": footprint non calcolabile (raggio radente/manca piano)");
  if(s.grazing&&s.valid)o.push_back(x.id+": incidenza >70deg, keystone forte");
  if(s.keystone>2.5)o.push_back(x.id+": keystone >2.5, pattern molto deformato");
  if(s.soft_focus)o.push_back(x.id+": focus morbido/blur >0.5m");
  if(s.dim)o.push_back(x.id+": picco efficace relativo molto basso (hint)");
  if(s.transmission<0.2)o.push_back(x.id+": trasmissione maschera <20%");
  if(std::abs(x.spin_x10)>3600)o.push_back(x.id+": spin >360deg/s (hint sicurezza visiva)");
  if(x.shake_amp_x10>200)o.push_back(x.id+": shake >20deg");
  if(x.intensity_x100==0)o.push_back(x.id+": intensita relativa 0");
  if(x.tags.empty())o.push_back(x.id+": nessun tag");
  if(!names.insert(lower(x.name)).second)o.push_back(x.id+": nome duplicato");}
 if(profiles_.empty())o.push_back("registro vuoto");
 return o;}
std::string Registry::report(int fmt)const{std::ostringstream o;
 if(fmt==1)o<<"id,name,pattern,plane,height_m,tilt_deg,beam_half_deg,focus_pct,throw_m,semi_major_m,semi_minor_m,keystone,incidence_deg,blur_m,transmission,eff_peak_rel,area_m2,score,grade,locked,favorite,tags\n";
 else if(fmt==2)o<<"| id | name | pattern | plane | throw m | keystone | grade |\n|---|---|---|---|---|---|---|\n";
 else o<<"GOBO PROJECTION REPORT (registry, intent only, relative "
         "intensity no photometric claim, TX OFF)\n";
 for(auto&x:profiles_){auto s=stats(x);char buf[1024];
  if(fmt==1)std::snprintf(buf,sizeof buf,"%s,%s,%s,%s,%.2f,%.1f,%.1f,%d,%.2f,%.2f,%.2f,%.2f,%.1f,%.3f,%.3f,%.5f,%.2f,%d,%s,%d,%d,%s\n",
   x.id.c_str(),x.name.c_str(),x.pattern.c_str(),x.plane.c_str(),
   x.height_mm/1000.0,x.tilt_x10/10.0,x.beam_half_x10/10.0,x.focus_pct,
   s.throw_m,s.semi_major_m,s.semi_minor_m,s.keystone,s.incidence_deg,
   s.blur_m,s.transmission,s.eff_peak,s.area_m2,s.score,s.grade.c_str(),
   x.locked?1:0,x.favorite?1:0,tags_str(x).c_str());
  else if(fmt==2)std::snprintf(buf,sizeof buf,"| %s | %s | %s | %s | %.1f | %.2f | %s |\n",
   x.id.c_str(),x.name.c_str(),x.pattern.c_str(),x.plane.c_str(),
   s.throw_m,s.keystone,s.grade.c_str());
  else std::snprintf(buf,sizeof buf,"%s %s pattern=%s plane=%s h=%.1fm tilt=%.1f beamHalf=%.1f focus=%d throw=%.1fm footprint=%.2fx%.2fm keystone=%.2f incidence=%.1f blur=%.3fm transmission=%.2f effPeakRel=%.5f area=%.1fm2 score=%d%s%s%s\n",
   x.id.c_str(),x.name.c_str(),x.pattern.c_str(),x.plane.c_str(),
   x.height_mm/1000.0,x.tilt_x10/10.0,x.beam_half_x10/10.0,x.focus_pct,
   s.throw_m,s.semi_major_m*2,s.semi_minor_m*2,s.keystone,
   s.incidence_deg,s.blur_m,s.transmission,s.eff_peak,s.area_m2,
   s.score,s.grade.c_str(),x.locked?" locked":"",
   s.grazing?" GRAZING":"");
  o<<buf;}
 return o.str();}
std::string Registry::encode()const{std::ostringstream o;o<<"LUMEN-GOBO-2\n";
 o<<"safety txOff=1 intentOnly=1 relativeIntensity=1\n";
 for(auto&x:profiles_)o<<line_of(x)<<"\n";
 for(auto&t:templates_)o<<"template "<<line_of(t).substr(8)<<"\n";
 for(auto&s:saved_)o<<"saved "<<esc(s.first)<<' '<<esc(s.second)<<"\n";
 for(auto&s:teach_excluded_)o<<"teach-excluded "<<esc(s)<<"\n";
 o<<"end\n";return o.str();}
std::string Registry::snapshot()const{return "LUMEN-GOBO-SNAPSHOT-1\n"+encode();}
bool Registry::decode(std::string_view data,std::string*e){
 if(has(data,"txOff=0")||has(data,"txOff=false"))return fail(e,"payload txOff false rifiutato");
 auto lines=split(data,'\n');size_t i=0;
 if(i<lines.size()&&lines[i]=="LUMEN-GOBO-SNAPSHOT-1")i++;
 bool v1=false;
 if(i<lines.size()&&lines[i]=="LUMEN-GOBO-1")v1=true;
 else if(!(i<lines.size()&&lines[i]=="LUMEN-GOBO-2"))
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
  <<" relativeIntensity=1 txOff=1";
 for(auto&x:profiles_){auto s=stats(x);
  o<<"\n"<<x.id<<" pattern "<<x.pattern<<" plane "<<x.plane
   <<" throw "<<s.throw_m<<"m keystone "<<s.keystone
   <<" transmission "<<s.transmission<<" grade "<<s.grade
   <<(s.grazing?" grazing":"");}
 return o.str();}
std::optional<Proposal> Registry::propose(std::string_view purpose,std::string_view tags,
    bool fav_only,int energy,std::string*e)const{
 struct Base{const char*name,*pattern,*plane;int height,tilt,beam,focus,spin;};
 static const Base bases[]={
  {"concert","breakup","floor",7000,250,180,80,300},
  {"theatre","leaf","wall",9000,100,140,90,0},
  {"club","radial","floor",5500,150,220,70,900},
  {"broadcast","geometric","wall",10000,80,120,95,0},
  {"corporate","dots","wall",8000,60,160,85,0},
  {"worship","bars","floor",8000,200,150,85,100},
  {"festival","breakup","floor",9000,300,240,75,500},
  {"custom","breakup","floor",6000,200,150,85,0}};
 const Base* bs=&bases[7];for(auto&b:bases)if(purpose==b.name)bs=&b;
 auto want=tags.empty()?std::vector<std::string>{}:split(tags,',');
 Proposal best;bool have=false;
 for(int variant=0;variant<8;variant++){Profile x;
  x.id="ai-"+std::string(bs->name)+(variant?"-"+std::to_string(variant):"");
  x.name="AI "+std::string(bs->name)+" gobo";x.pattern=bs->pattern;
  x.plane=bs->plane;
  x.height_mm=std::clamp(bs->height+variant*250,500,30000);
  x.tilt_x10=std::clamp(bs->tilt+variant*25,0,800);
  x.beam_half_x10=std::clamp(bs->beam+variant*10,10,790);
  x.focus_pct=bs->focus;
  x.intensity_x100=std::clamp(50+energy,0,1000);
  x.spin_x10=std::clamp(bs->spin+energy*2,-7200,7200);
  x.tags={std::string(bs->name)};x.tags.insert(x.tags.end(),want.begin(),want.end());
  x.note="proposta AI deterministica, intensita relativa da verificare";
  if(find(x.id))continue;
  if(std::find(teach_excluded_.begin(),teach_excluded_.end(),signature(x))!=teach_excluded_.end())continue;
  double score=50-std::abs(energy-50)*0.2-variant*2;
  for(auto&q:profiles_){if(fav_only&&!q.favorite)continue;
   for(auto&t:x.tags)if(std::find(q.tags.begin(),q.tags.end(),t)!=q.tags.end())score+=4;
   if(q.favorite)score+=2;}
  auto s=stats(x);
  if(!s.valid)score-=40;
  if(s.grazing)score-=20;
  score+=(s.score-70)*0.1;
  if(!have||score>best.score){best={x,score,std::string(bs->name),
   "pattern/piano scopo + tag preferiti + fit footprint/keystone"};have=true;}}
 if(!have){if(e)*e="nessuna proposta (id/teach esclusi)";return std::nullopt;}
 return best;}
std::string Registry::preview(const Proposal&p)const{std::string e;auto s=stats(p.profile);
 std::ostringstream o;o<<(validate(p.profile,&e)?"valid":"invalid: "+e)
  <<(find(p.profile.id)?" duplicate-id":"")<<(s.grazing?" grazing":"")
  <<" pattern "<<p.profile.pattern<<" plane "<<p.profile.plane
  <<" throw "<<s.throw_m<<"m footprint "<<s.semi_major_m*2<<"x"
  <<s.semi_minor_m*2<<"m keystone "<<s.keystone
  <<" transmission "<<s.transmission<<" effPeakRel "<<s.eff_peak
  <<" grade "<<s.grade<<" score "<<p.score
  <<" relativeIntensity=1 txOff=1";return o.str();}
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
  <<" envelope=tilt 0..80deg, beam half 1..79deg, intensita relativa "
    "(nessuna pretesa fotometrica), intent only, output bloccato (TX OFF)";
 return o.str();}
bool Registry::stage_intent(std::string_view id,std::string*e){
 auto*q=find(id);if(!q)return fail(e,"profilo non trovato");
 if(!validate(*q,e))return false;
 auto s=stats(*q);
 if(!s.valid)return fail(e,"footprint non calcolabile: intent rifiutato");
 if(s.incidence_deg>75.0)
  return fail(e,"incidenza >75deg: intent rifiutato");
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
  "{\"txOff\":true,\"relativeIntensity\":true,\"count\":%zu,\"shown\":%zu,"
  "\"staged\":\"%s\",\"profiles\":[",
  profiles_.size(),rows.size(),jesc(staged_).c_str());
 o+=buf;
 for(size_t i=0;i<rows.size();i++){auto&x=rows[i];auto s=stats(x);
  if(i)o+=',';
  std::snprintf(buf,sizeof buf,
   "{\"id\":\"%s\",\"name\":\"%s\",\"kind\":\"%s\",\"pattern\":\"%s\","
   "\"plane\":\"%s\",\"heightMm\":%d,\"tiltX10\":%d,\"beamHalfX10\":%d,"
   "\"focusPct\":%d,\"intensityX100\":%d,\"rotationDeg\":%d,\"spinX10\":%d,"
   "\"shakeAmpX10\":%d,\"shakeHzX10\":%d,\"tintR\":%d,\"tintG\":%d,"
   "\"tintB\":%d,\"locked\":%s,\"favorite\":%s,\"note\":\"%s\",\"tags\":[",
   jesc(x.id).c_str(),jesc(x.name).c_str(),jesc(x.pattern).c_str(),
   jesc(x.pattern).c_str(),jesc(x.plane).c_str(),x.height_mm,x.tilt_x10,
   x.beam_half_x10,x.focus_pct,x.intensity_x100,x.rotation_deg,x.spin_x10,
   x.shake_amp_x10,x.shake_hz_x10,x.tint_r,x.tint_g,x.tint_b,
   x.locked?"true":"false",x.favorite?"true":"false",jesc(x.note).c_str());
  o+=buf;
  for(size_t k=0;k<x.tags.size();k++){if(k)o+=',';o+='"';o+=jesc(x.tags[k]);o+='"';}
  std::snprintf(buf,sizeof buf,
   "],\"valid\":%s,\"throwM\":%.3f,\"semiMajorM\":%.3f,\"semiMinorM\":%.3f,"
   "\"keystone\":%.3f,\"incidenceDeg\":%.2f,\"blurM\":%.4f,\"peak\":%.6f,"
   "\"transmission\":%.4f,\"effPeak\":%.6f,\"areaM2\":%.3f,\"score\":%d,"
   "\"grade\":\"%s\",\"grazing\":%s,\"softFocus\":%s}",
   s.valid?"true":"false",s.throw_m,s.semi_major_m,s.semi_minor_m,
   s.keystone,s.incidence_deg,s.blur_m,s.peak,s.transmission,s.eff_peak,
   s.area_m2,s.score,s.grade.c_str(),s.grazing?"true":"false",
   s.soft_focus?"true":"false");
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
} // namespace lumen::gobodepth
